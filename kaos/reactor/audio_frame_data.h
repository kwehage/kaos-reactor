#pragma once

#include "kaos/reactor/audio_pick.h"

#include <vector>

namespace kaos::reactor {

// One analysis frame. Per AudioSource: its level, and whether a hit or an accent
// starts on this frame (see AudioAnalyzer).
struct FrameData {
    float level[kAudioSourceCount]{};      // normalized [0, 1]
    bool  hit[kAudioSourceCount]{};
    bool  accent[kAudioSourceCount]{};
    float strength[kAudioSourceCount]{};   // of the hit on this frame, normalized [0, 1]
    std::vector<float> spectrum;           // FFT magnitudes, fft_size/2+1 bins (raw, not normalized)
};

} // namespace kaos::reactor
