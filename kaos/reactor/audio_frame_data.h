#pragma once

#include <vector>

namespace kaos::reactor {

struct FrameData {
    float rms{0.f};               // normalized loudness [0, 1]
    float bass{0.f};              // normalized 20–250 Hz energy [0, 1]
    float mid{0.f};               // normalized 250–4000 Hz energy [0, 1]
    float treble{0.f};            // normalized 4000–20000 Hz energy [0, 1]
    float spectral_centroid{0.f}; // normalized brightness [0, 1]
    float spectral_flux{0.f};     // normalized rate of spectral change [0, 1]
    bool  beat{false};
    bool  onset{false};
    // Drum and riff transients for dense music, where beat and onset detection see only a
    // wall of sound: a rise in the low band (kick), in the low mids (palm-muted chugs),
    // and big accents after quieter passages (hits). Strengths are normalized [0, 1].
    bool  kick{false};
    bool  chug{false};
    bool  hit{false};
    float kick_strength{0.f};
    float chug_strength{0.f};
    std::vector<float> spectrum;  // FFT magnitudes, fft_size/2+1 bins (raw, not normalized)
};

} // namespace kaos::reactor
