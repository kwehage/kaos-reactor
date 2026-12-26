#include "kaos/reactor/shake_track.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace kaos::reactor {

namespace {

constexpr double kTrackRate = 2400.0;

struct Biquad {
    double b0, b1, b2, a1, a2;
    double z1{0.0}, z2{0.0};

    static Biquad lowpass(double hz, double q, double rate)  { return make(hz, q, rate, false); }
    static Biquad highpass(double hz, double q, double rate) { return make(hz, q, rate, true); }

    double operator()(double x) {
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }

private:
    static Biquad make(double hz, double q, double rate, bool high) {
        const double w = 2.0 * std::numbers::pi * std::min(hz / rate, 0.45);
        const double c = std::cos(w), alpha = std::sin(w) / (2.0 * q), a0 = 1.0 + alpha;
        const double b = (high ? 1.0 + c : 1.0 - c) / a0;
        return {0.5 * b, high ? -b : b, 0.5 * b, -2.0 * c / a0, (1.0 - alpha) / a0};
    }
};

// Scales the loudest moments to about 1 and squeezes the rest upward a little, as a
// camera mount does when it runs out of travel.
void normalize(std::vector<ShakeTrack::Offset>& v) {
    std::vector<float> mag(v.size());
    std::transform(v.begin(), v.end(), mag.begin(),
                   [](const auto& o) { return std::hypot(o[0], o[1]); });
    if (mag.empty()) return;
    const auto nth = mag.begin() + std::ptrdiff_t(double(mag.size() - 1) * 0.995);
    std::nth_element(mag.begin(), nth, mag.end());
    const float peak = *nth;
    if (peak < 1e-5f) {   // silence: don't blow noise up into a shake
        std::fill(v.begin(), v.end(), ShakeTrack::Offset{});
        return;
    }
    for (auto& o : v) {
        const float m = std::hypot(o[0], o[1]) * 1.5f / peak;
        const float k = m > 1e-6f ? std::tanh(m) / m * 1.5f / peak : 0.f;
        o[0] *= k;
        o[1] *= k;
    }
}

} // namespace

std::shared_ptr<const ShakeTrack> ShakeTrack::build(const std::vector<float>& mono, int sample_rate) {
    if (mono.empty() || sample_rate <= 0) return nullptr;
    auto track = std::make_shared<ShakeTrack>();
    const int step = std::max(1, int(std::lround(sample_rate / kTrackRate)));
    const double rate = double(sample_rate) / step;
    track->rate_ = rate;
    track->even_.reserve(mono.size() / step + 1);
    track->ringing_.reserve(mono.size() / step + 1);

    Biquad anti_alias[] = {Biquad::lowpass(300.0, 0.54, sample_rate),
                           Biquad::lowpass(300.0, 1.31, sample_rate)};
    auto rumble = Biquad::highpass(25.0, 0.7, rate);
    auto even_x = Biquad::lowpass(80.0, 0.6, rate);
    auto even_y = Biquad::lowpass(50.0, 0.6, rate);

    // A mount rings at a handful of frequencies, and at different ones along and
    // across, so its path is a tilted ellipse that changes from note to note.
    struct Mode { Biquad f; int axis; double gain; };
    Mode modes[] = {{Biquad::lowpass(44.0,  6.0, rate), 0, 0.17},
                    {Biquad::lowpass(71.0,  8.0, rate), 0, 0.14},
                    {Biquad::lowpass(108.0, 8.0, rate), 0, 0.09},
                    {Biquad::lowpass(57.0,  7.0, rate), 1, 0.07},
                    {Biquad::lowpass(89.0,  8.0, rate), 1, 0.05}};

    for (size_t i = 0; i < mono.size(); ++i) {
        const double x = anti_alias[1](anti_alias[0](mono[i]));
        if (i % size_t(step)) continue;
        const double s = rumble(x);
        track->even_.push_back({float(even_x(s)), float(0.45 * even_y(s))});
        double ring[2]{};
        for (Mode& m : modes) ring[m.axis] += m.gain * m.f(s);
        track->ringing_.push_back({float(ring[0]), float(ring[1])});
    }
    normalize(track->even_);
    normalize(track->ringing_);
    return track;
}

ShakeTrack::Offset ShakeTrack::at(double seconds, float resonance) const {
    const double pos = seconds * rate_;
    if (pos < 0.0 || pos + 1.0 >= double(even_.size())) return {};
    const size_t i = size_t(pos);
    const float  f = float(pos - double(i));
    Offset out;
    for (int a = 0; a < 2; ++a)
        out[a] = std::lerp(std::lerp(even_[i][a],    even_[i + 1][a],    f),
                           std::lerp(ringing_[i][a], ringing_[i + 1][a], f), resonance);
    return out;
}

} // namespace kaos::reactor
