#include "kaos/reactor/audio_analyzer.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <fftw3.h>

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
        f = std::clamp(f, 1.0, 0.45 * sr);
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

// Rise of an envelope: its increase in log level over two frames.
std::vector<float> AudioAnalyzer::RiseStrength(const std::vector<float>& env) {
    std::vector<float> o(env.size(), 0.f);
    for (size_t f = 2; f < env.size(); ++f)
        o[f] = std::max(0.f, std::log(1e-4f + env[f]) - std::log(1e-4f + env[f - 2]));
    return o;
}

// Rhythmic transients: peaks of `rise` that reach `sensitivity` of the strongest one in
// the surrounding ±`win` frames, at least `gap` frames apart, where the band is not silent.
std::vector<int> AudioAnalyzer::PickPulses(const std::vector<float>& rise, const std::vector<float>& env,
                                           float env_max, int win, int gap, float sensitivity) {
    std::vector<int> picks;
    const int n = int(rise.size());
    for (int f = 2; f + 2 < n; ++f) {
        float local = 0.f, near = 0.f;
        for (int k = std::max(0, f - win); k < std::min(n, f + win); ++k) local = std::max(local, rise[size_t(k)]);
        for (int k = f - 2; k <= f + 2; ++k) near = std::max(near, rise[size_t(k)]);
        const float r = rise[size_t(f)];
        if (r < std::max(sensitivity * local, 0.06f) || r < near) continue;
        if (env[size_t(f)] < 0.03f * env_max) continue;
        if (!picks.empty() && f - picks.back() < gap) continue;
        picks.push_back(f);
    }
    return picks;
}

// Accents: rises far above their ±`win` neighbourhood (mean + 1.5 standard deviations,
// plus a margin), e.g. the band coming back in after a stop, at least `gap` frames apart.
std::vector<int> AudioAnalyzer::PickAccents(const std::vector<float>& rise, const std::vector<float>& env,
                                            float env_max, int win, int gap) {
    std::vector<int> picks;
    const int n = int(rise.size());
    int last = -1000000;
    for (int f = 2; f + 2 < n; ++f) {
        double sum = 0.0, sq = 0.0;
        int    m = 0;
        for (int k = std::max(0, f - win); k < std::min(n, f + win); ++k, ++m) {
            sum += rise[size_t(k)];
            sq  += double(rise[size_t(k)]) * rise[size_t(k)];
        }
        const double mean = sum / m, sd = std::sqrt(std::max(0.0, sq / m - mean * mean));
        float near = 0.f;
        for (int k = f - 2; k <= f + 2; ++k) near = std::max(near, rise[size_t(k)]);
        if (rise[size_t(f)] >= near && rise[size_t(f)] > mean + 1.5 * sd + 0.8 &&
            env[size_t(f)] > 0.01f * env_max && f - last >= gap) {
            picks.push_back(f);
            last = f;
        }
    }
    return picks;
}

// Hits and accents of every source, by one detector: the rise of the source's envelope
// (a band-passed peak follower for the bands and the full spectrum, the level itself for
// Brightness and Change).
void AudioAnalyzer::DetectEvents(const std::vector<float>& samples, int sr, int hop,
                                 const AudioBandSettings& bands, std::vector<FrameData>& frames) {
    const int n = int(frames.size());
    if (n < 8) return;
    const float fps       = float(sr) / float(hop);
    const int   pulse_win = std::max(4, int(std::lround(0.66f * fps)));
    const int   accent_win = std::max(2, int(std::lround(0.33f * fps)));
    const int   accent_gap = std::max(1, int(std::lround(0.25f * fps)));
    // Strengths relative to the 90th percentile of the picked pulses, so a typical hit is
    // around one half rather than lost under the track's single loudest one.
    auto scale_of = [](const std::vector<float>& rise, const std::vector<int>& picks) {
        if (picks.empty()) return 1.f;
        std::vector<float> v;
        for (int f : picks) v.push_back(rise[size_t(f)]);
        const size_t k = std::min(v.size() - 1, size_t(0.9 * double(v.size())));
        std::nth_element(v.begin(), v.begin() + std::ptrdiff_t(k), v.end());
        return std::max(1e-6f, v[k]);
    };
    for (int s = 0; s < kAudioSourceCount; ++s) {
        std::vector<float> env;
        if (s < kSpectrumBands)
            env = BandEnvelope(samples, sr, hop, n, bands.edges[s], bands.edges[s + 1]);
        else if (s == kSourceFull)
            env = BandEnvelope(samples, sr, hop, n, bands.edges[0], bands.edges[kSpectrumBands]);
        else
            for (const FrameData& fd : frames) env.push_back(fd.level[s]);
        const std::vector<float> rise = RiseStrength(env);
        const float env_max = std::max(1e-9f, *std::max_element(env.begin(), env.end()));
        const int   gap = std::max(1, int(std::lround(std::max(0.f, bands.hit_gap[s]) * fps)));
        const std::vector<int> hits =
            PickPulses(rise, env, env_max, pulse_win, gap, std::clamp(bands.hit_sensitivity[s], 0.f, 1.f));
        const float scale = scale_of(rise, hits);
        for (int f : hits) {
            frames[size_t(f)].hit[s]      = true;
            frames[size_t(f)].strength[s] = std::min(1.f, rise[size_t(f)] / scale);
        }
        for (int f : PickAccents(rise, env, env_max, accent_win, accent_gap)) {
            frames[size_t(f)].accent[s] = true;
            if (!frames[size_t(f)].hit[s])
                frames[size_t(f)].strength[s] = std::min(1.f, rise[size_t(f)] / scale);
        }
    }
}

void AudioAnalysis::index_events() {
    const size_t n = frames.size();
    for (int s = 0; s < kAudioSourceCount; ++s)
        for (int k = 0; k < 2; ++k) {
            last_event[s][k].assign(n, -1);
            event_count[s][k].assign(n, 0);
            int last = -1, count = 0;
            for (size_t f = 0; f < n; ++f) {
                if (k == 0 ? frames[f].hit[s] : frames[f].accent[s]) {
                    last = int(f);
                    ++count;
                }
                last_event[s][k][f]  = last;
                event_count[s][k][f] = count;
            }
        }
}

AudioAnalysis AudioAnalyzer::analyze(const AudioFile& file) {
    return analyze(file, Config{});
}

AudioAnalysis AudioAnalyzer::analyze(const AudioFile& file, Config cfg) {
    AudioAnalysis out = analyze(file.mono_samples(), file.sample_rate(), cfg);
    out.duration = static_cast<float>(file.duration());
    return out;
}

AudioAnalysis AudioAnalyzer::analyze(const std::vector<float>& samples, int sr, Config cfg) {
    const int   hop      = std::max(1, static_cast<int>(sr / cfg.fps));
    const int   n_frames = static_cast<int>(samples.size()) / hop;
    const int   n_bins   = cfg.fft_size / 2 + 1;

    AudioAnalysis out;
    out.fps         = cfg.fps;
    out.duration    = sr > 0 ? float(samples.size()) / float(sr) : 0.f;
    out.sample_rate = sr;
    out.fft_size    = cfg.fft_size;
    out.bands       = cfg.bands;

    if (n_frames <= 0)
        return out;

    out.shake = ShakeTrack::build(samples, sr);

    out.frames.resize(n_frames);

    float*         fft_in  = fftwf_alloc_real(cfg.fft_size);
    fftwf_complex* fft_out = fftwf_alloc_complex(n_bins);
    fftwf_plan     plan    = fftwf_plan_dft_r2c_1d(cfg.fft_size, fft_in, fft_out, FFTW_ESTIMATE);

    const auto hann = make_hann_window(cfg.fft_size);
    const int  half = cfg.fft_size / 2;

    // FFT bins of each band, edge to edge: a bin on an edge belongs to the band above.
    int band_lo[kSpectrumBands], band_hi[kSpectrumBands];
    for (int b = 0; b < kSpectrumBands; ++b) {
        band_lo[b] = freq_to_bin(cfg.bands.edges[b], sr, cfg.fft_size);
        band_hi[b] = std::max(band_lo[b],
                              freq_to_bin(cfg.bands.edges[b + 1], sr, cfg.fft_size) - (b + 1 < kSpectrumBands ? 1 : 0));
    }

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

        // Loudness: RMS over the hop window.
        {
            float sum = 0.f;
            int   n   = 0;
            for (int i = center; i < center + hop && i < static_cast<int>(samples.size()); ++i, ++n)
                sum += samples[i] * samples[i];
            fd.level[kSourceFull] = n > 0 ? std::sqrt(sum / n) : 0.f;
        }

        // Band energy (sqrt brings to perceptually linear scale)
        for (int b = 0; b < kSpectrumBands; ++b)
            fd.level[b] = std::sqrt(band_energy(mag.data(), band_lo[b], band_hi[b]));

        // Spectral centroid
        {
            float num = 0.f, den = 0.f;
            for (int i = 1; i < n_bins; ++i) {
                float freq = static_cast<float>(i * sr) / cfg.fft_size;
                num += freq * mag[i];
                den += mag[i];
            }
            fd.level[kSourceBrightness] = den > 1e-8f ? num / den : 0.f;
        }

        // Spectral flux: sum of positive magnitude increases
        {
            float flux = 0.f;
            for (int i = 0; i < n_bins; ++i) {
                float d = mag[i] - prev_mag[i];
                if (d > 0.f) flux += d;
            }
            fd.level[kSourceChange] = flux;
        }
        prev_mag = mag;
    }

    fftwf_destroy_plan(plan);
    fftwf_free(fft_out);
    fftwf_free(fft_in);

    // ── Pass 2: Normalize the levels to [0, 1] ─────────────────────────
    for (int s = 0; s < kAudioSourceCount; ++s) {
        float peak = 0.f;
        for (const auto& fd : out.frames) peak = std::max(peak, fd.level[s]);
        for (auto& fd : out.frames) fd.level[s] = peak > 1e-8f ? fd.level[s] / peak : 0.f;
    }

    // ── Pass 3: Hits and accents of every source ──────────────────────
    DetectEvents(samples, sr, hop, cfg.bands, out.frames);
    out.index_events();
    return out;
}

} // namespace kaos::reactor
