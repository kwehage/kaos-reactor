#pragma once

#include <array>
#include <memory>
#include <vector>

namespace kaos::reactor {

// Motion of a camera standing next to the speakers, derived from the song's own
// low-frequency waveform. Being a pure function of song time, it is the same when
// playing, scrubbing and exporting.
class ShakeTrack {
public:
    using Offset = std::array<float, 2>;   // along / across the shake direction, about [-1, 1]

    static std::shared_ptr<const ShakeTrack> build(const std::vector<float>& mono, int sample_rate);

    // resonance: 0 = follows the low end evenly, 1 = rings hard on certain notes.
    Offset at(double seconds, float resonance) const;

private:
    double              rate_{0.0};
    std::vector<Offset> even_;
    std::vector<Offset> ringing_;
};

} // namespace kaos::reactor
