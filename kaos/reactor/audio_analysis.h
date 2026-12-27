#pragma once

#include "kaos/reactor/audio_frame_data.h"
#include "kaos/reactor/shake_track.h"

#include <vector>

namespace kaos::reactor {

struct AudioAnalysis {
    std::vector<FrameData> frames;
    float fps{60.f};
    float duration{0.f};
    int   sample_rate{0};
    int   fft_size{2048};
    AudioBandSettings bands;
    std::shared_ptr<const ShakeTrack> shake;
    // Per source, hits (index 0) and accents (index 1): the frame of the last event at or
    // before each frame (-1 before the first), and the events up to and including it.
    std::vector<int> last_event[kAudioSourceCount][2];
    std::vector<int> event_count[kAudioSourceCount][2];

    bool empty() const { return frames.empty(); }

    int frame_for_time(float t) const {
        if (frames.empty()) return 0;
        int idx = static_cast<int>(t * fps);
        if (idx < 0) return 0;
        if (idx >= static_cast<int>(frames.size()))
            return static_cast<int>(frames.size()) - 1;
        return idx;
    }

    // Fills last_event and event_count from the frames' hits and accents.
    void index_events();
};

} // namespace kaos::reactor
