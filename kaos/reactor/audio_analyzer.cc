#include "kaos/reactor/audio_analyzer.h"

#include <algorithm>
#include <cmath>
#include <deque>
#include <numbers>
#include <fftw3.h>
#include <numeric>

namespace kaos::reactor {

namespace {

std::vector<float> make_hann_window(int n) {
    std::vector<float> w(n);
    const float twopi_over_nm1 = 2.f * std::numbers::pi_v<float> / (n - 1);
    for (int i = 0; i < n; ++i)
        w[i] = 0.5f * (1.f - std::cos(twopi_over_nm1 * i));
    return w;
}

int freq_to_bin(float freq, int sr, int fft_size) {
    int bin = static_cast<int>(std::round(freq * fft_size / sr));
    return std::clamp(bin, 0, fft_size / 2);
}

float band_energy(const float* mag, int lo, int hi) {
    float e = 0.f;
    for (int i = lo; i <= hi; ++i)
        e += mag[i] * mag[i];
    return e;
}

} // namespace

// Band envelope of the signal, one value per analysis frame: a band-pass (two 2nd-order
// Butterworth sections), then a peak follower with a fast attack, maximum over each hop.
std::vector<float> AudioAnalyzer::BandEnvelope(const std::vector<float>& samples, int sr,
                                               int hop, int n_frames, float lo, float hi) {
    struct Biquad {
        double b0, b1, b2, a1, a2, z1{0.0}, z2{0.0};
        float run(float x) {
            const double y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return float(y);
        }
    };
    auto design = [sr](double f, bool high) {
        const double w = 2.0 * std::numbers::pi * f / sr, c = std::cos(w);
        const double alpha = std::sin(w) / std::numbers::sqrt2;   // Q = 1/sqrt(2)
        const double a0 = 1.0 + alpha;
        Biquad q{};
        if (high) { q.b0 = (1.0 + c) / 2.0; q.b1 = -(1.0 + c); q.b2 = (1.0 + c) / 2.0; }
        else      { q.b0 = (1.0 - c) / 2.0; q.b1 = 1.0 - c;    q.b2 = (1.0 - c) / 2.0; }
        q.b0 /= a0; q.b1 /= a0; q.b2 /= a0;
        q.a1 = -2.0 * c / a0;
        q.a2 = (1.0 - alpha) / a0;
        return q;
    };
    Biquad hp = design(lo, true), lp = design(hi, false);
    const float attack  = std::exp(-1.f / (0.002f * float(sr)));
    const float release = std::exp(-1.f / (0.05f * float(sr)));
    std::vector<float> env(size_t(n_frames), 0.f);
    float v = 0.f;
    for (size_t i = 0; i < samples.size(); ++i) {
        const float y = std::abs(lp.run(hp.run(samples[i])));
        const float k = y > v ? attack : release;
        v = k * v + (1.f - k) * y;
        const size_t f = i / size_t(hop);
        if (f < env.size()) env[f] = std::max(env[f], v);
    }
    return env;
}

// Onset strength of an envelope: its rise in log level over two frames.
std::vector<float> AudioAnalyzer::RiseStrength(const std::vector<float>& env) {
    std::vector<float> o(env.size(), 0.f);
    for (size_t f = 2; f < env.size(); ++f)
        o[f] = std::max(0.f, std::log(1e-4f + env[f]) - std::log(1e-4f + env[f - 2]));
    return o;
}

// Rhythmic transients: peaks of `rise` that reach `rel` of the strongest one in the
// surrounding ±`win` frames, at least `gap` frames apart, where the band is not silent.
std::vector<int> AudioAnalyzer::PickPulses(const std::vector<float>& rise, const std::vector<float>& env,
                                           float env_max, int win, int gap) {
    std::vector<int> picks;
    const int n = int(rise.size());
    for (int f = 2; f + 2 < n; ++f) {
        float local = 0.f, near = 0.f;
        for (int k = std::max(0, f - win); k < std::min(n, f + win); ++k) local = std::max(local, rise[size_t(k)]);
        for (int k = f - 2; k <= f + 2; ++k) near = std::max(near, rise[size_t(k)]);
        const float r = rise[size_t(f)];
        if (r < std::max(0.45f * local, 0.06f) || r < near) continue;
        if (env[size_t(f)] < 0.03f * env_max) continue;
        if (!picks.empty() && f - picks.back() < gap) continue;
        picks.push_back(f);
    }
    return picks;
}

void AudioAnalyzer::DetectTransients(const std::vector<float>& samples, int sr, int hop,
                                     std::vector<FrameData>& frames) {
    const int n = int(frames.size());
    if (n < 8) return;
    const std::vector<float> low  = BandEnvelope(samples, sr, hop, n, 40.f, 110.f);
    const std::vector<float> lmid = BandEnvelope(samples, sr, hop, n, 150.f, 700.f);
    const std::vector<float> kick = RiseStrength(low);
    const std::vector<float> chug = RiseStrength(lmid);
    const float low_max  = *std::max_element(low.begin(), low.end());
    const float lmid_max = *std::max_element(lmid.begin(), lmid.end());
    const float fps = float(sr) / float(hop);
    const int   gap = std::max(1, int(std::lround(0.066f * fps)));   // 66 ms
    const int pulse_win = std::max(4, int(std::lround(0.66f * fps)));
    // Strengths relative to the 90th percentile of the picked pulses, so a typical kick is
    // around one half rather than lost under the track's single loudest one.
    auto scale_of = [](const std::vector<float>& rise, const std::vector<int>& picks) {
        if (picks.empty()) return 1.f;
        std::vector<float> v;
        for (int f : picks) v.push_back(rise[size_t(f)]);
        const size_t k = std::min(v.size() - 1, size_t(0.9 * double(v.size())));
        std::nth_element(v.begin(), v.begin() + std::ptrdiff_t(k), v.end());
        return std::max(1e-6f, v[k]);
    };
    const std::vector<int> kicks = PickPulses(kick, low, low_max, pulse_win, gap);
    const std::vector<int> chugs = PickPulses(chug, lmid, lmid_max, pulse_win, gap);
    const float kick_scale = scale_of(kick, kicks), chug_scale = scale_of(chug, chugs);
    for (int f : kicks) {
        frames[size_t(f)].kick = true;
        frames[size_t(f)].kick_strength = std::min(1.f, kick[size_t(f)] / kick_scale);
    }
    for (int f : chugs) {
        frames[size_t(f)].chug = true;
        frames[size_t(f)].chug_strength = std::min(1.f, chug[size_t(f)] / chug_scale);
    }
    // Hits: a low-band rise far above its neighbourhood, e.g. the band coming back in
    // after a stop.
    const int win = std::max(2, int(std::lround(0.33f * fps)));
    int last = -1000;
    for (int f = 2; f + 2 < n; ++f) {
        double sum = 0.0, sq = 0.0;
        int    m = 0;
        for (int k = std::max(0, f - win); k < std::min(n, f + win); ++k, ++m) {
            sum += kick[size_t(k)];
            sq  += double(kick[size_t(k)]) * kick[size_t(k)];
        }
        const double mean = sum / m, sd = std::sqrt(std::max(0.0, sq / m - mean * mean));
        float near = 0.f;
        for (int k = f - 2; k <= f + 2; ++k) near = std::max(near, kick[size_t(k)]);
        if (kick[size_t(f)] >= near && kick[size_t(f)] > mean + 1.5 * sd + 0.8 &&
            low[size_t(f)] > 0.01f * low_max && f - last >= int(0.25f * fps)) {
            frames[size_t(f)].hit = true;
            last = f;
        }
    }
}

AudioAnalysis AudioAnalyzer::analyze(const AudioFile& file) {
    return analyze(file, Config{});
}

AudioAnalysis AudioAnalyzer::analyze(const AudioFile& file, Config cfg) {
    const auto& samples  = file.mono_samples();
    const int   sr       = file.sample_rate();
    const int   hop      = std::max(1, static_cast<int>(sr / cfg.fps));
    const int   n_frames = static_cast<int>(samples.size()) / hop;
    const int   n_bins   = cfg.fft_size / 2 + 1;

    AudioAnalysis out;
    out.fps         = cfg.fps;
    out.duration    = static_cast<float>(file.duration());
    out.sample_rate = sr;
    out.fft_size    = cfg.fft_size;

    if (n_frames <= 0)
        return out;

    out.shake = ShakeTrack::build(samples, sr);

    out.frames.resize(n_frames);

    float*         fft_in  = fftwf_alloc_real(cfg.fft_size);
    fftwf_complex* fft_out = fftwf_alloc_complex(n_bins);
    fftwf_plan     plan    = fftwf_plan_dft_r2c_1d(cfg.fft_size, fft_in, fft_out, FFTW_ESTIMATE);

    const auto hann = make_hann_window(cfg.fft_size);
    const int  half = cfg.fft_size / 2;

    const int bass_lo   = freq_to_bin(20.f,    sr, cfg.fft_size);
    const int bass_hi   = freq_to_bin(250.f,   sr, cfg.fft_size);
    const int mid_lo    = freq_to_bin(250.f,   sr, cfg.fft_size);
    const int mid_hi    = freq_to_bin(4000.f,  sr, cfg.fft_size);
    const int treble_lo = freq_to_bin(4000.f,  sr, cfg.fft_size);
    const int treble_hi = freq_to_bin(20000.f, sr, cfg.fft_size);

    std::vector<float> mag(n_bins);
    std::vector<float> prev_mag(n_bins, 0.f);

    // ── Pass 1: FFT and feature extraction ───────────────────────────────
    for (int f = 0; f < n_frames; ++f) {
        const int center = f * hop;
        const int start  = center - half;

        for (int i = 0; i < cfg.fft_size; ++i) {
            int idx    = start + i;
            float s    = (idx >= 0 && idx < static_cast<int>(samples.size()))
                         ? samples[idx] : 0.f;
            fft_in[i]  = s * hann[i];
        }

        fftwf_execute(plan);

        const float norm = 1.f / cfg.fft_size;
        for (int i = 0; i < n_bins; ++i)
            mag[i] = std::hypot(fft_out[i][0], fft_out[i][1]) * norm;

        FrameData& fd = out.frames[f];
        fd.spectrum.assign(mag.begin(), mag.end());

        // RMS over hop window
        {
            float sum = 0.f;
            int   n   = 0;
            for (int i = center; i < center + hop && i < static_cast<int>(samples.size()); ++i, ++n)
                sum += samples[i] * samples[i];
            fd.rms = n > 0 ? std::sqrt(sum / n) : 0.f;
        }

        // Band energy (sqrt brings to perceptually linear scale)
        fd.bass   = std::sqrt(band_energy(mag.data(), bass_lo,   bass_hi));
        fd.mid    = std::sqrt(band_energy(mag.data(), mid_lo,    mid_hi));
        fd.treble = std::sqrt(band_energy(mag.data(), treble_lo, treble_hi));

        // Spectral centroid
        {
            float num = 0.f, den = 0.f;
            for (int i = 1; i < n_bins; ++i) {
                float freq = static_cast<float>(i * sr) / cfg.fft_size;
                num += freq * mag[i];
                den += mag[i];
            }
            fd.spectral_centroid = den > 1e-8f ? num / den : 0.f;
        }

        // Spectral flux: sum of positive magnitude increases
        {
            float flux = 0.f;
            for (int i = 0; i < n_bins; ++i) {
                float d = mag[i] - prev_mag[i];
                if (d > 0.f) flux += d;
            }
            fd.spectral_flux = flux;
        }
        prev_mag = mag;
    }

    fftwf_destroy_plan(plan);
    fftwf_free(fft_out);
    fftwf_free(fft_in);

    // ── Pass 2: Normalize scalar features to [0, 1] ───────────────────
    {
        float max_rms = 0, max_bass = 0, max_mid = 0, max_treble = 0;
        float max_cent = 0, max_flux = 0;
        for (const auto& fd : out.frames) {
            max_rms    = std::max(max_rms,    fd.rms);
            max_bass   = std::max(max_bass,   fd.bass);
            max_mid    = std::max(max_mid,    fd.mid);
            max_treble = std::max(max_treble, fd.treble);
            max_cent   = std::max(max_cent,   fd.spectral_centroid);
            max_flux   = std::max(max_flux,   fd.spectral_flux);
        }
        auto div = [](float v, float m) { return m > 1e-8f ? v / m : 0.f; };
        for (auto& fd : out.frames) {
            fd.rms               = div(fd.rms,               max_rms);
            fd.bass              = div(fd.bass,              max_bass);
            fd.mid               = div(fd.mid,               max_mid);
            fd.treble            = div(fd.treble,            max_treble);
            fd.spectral_centroid = div(fd.spectral_centroid, max_cent);
            fd.spectral_flux     = div(fd.spectral_flux,     max_flux);
        }
    }

    // ── Pass 3: Beat detection on normalized RMS ──────────────────────
    {
        std::deque<float> history;
        const int min_gap  = std::max(1, static_cast<int>(cfg.fps * 0.25f));
        int       last_beat = -min_gap;

        for (int f = 0; f < n_frames; ++f) {
            float e = out.frames[f].rms;
            history.push_back(e);
            if (static_cast<int>(history.size()) > cfg.beat_history)
                history.pop_front();

            float mean = std::accumulate(history.begin(), history.end(), 0.f)
                         / static_cast<float>(history.size());

            if (e > 0.1f && e > cfg.beat_sensitivity * mean && (f - last_beat) >= min_gap) {
                out.frames[f].beat = true;
                last_beat = f;
            }
        }
    }

    // ── Pass 5: Kicks, chugs and hits ──────────────────────────────────
    DetectTransients(samples, sr, hop, out.frames);

    // ── Pass 4: Onset detection on normalized spectral flux ───────────
    {
        const int min_gap   = std::max(1, static_cast<int>(cfg.fps * 0.05f));
        int       last_onset = -min_gap;

        for (int f = 0; f < n_frames; ++f) {
            if (out.frames[f].spectral_flux > cfg.onset_threshold
                && (f - last_onset) >= min_gap)
            {
                out.frames[f].onset = true;
                last_onset = f;
            }
        }
    }

    return out;
}

} // namespace kaos::reactor
