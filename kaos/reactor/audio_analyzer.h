#pragma once

#include "kaos/reactor/audio_analysis.h"
#include "kaos/reactor/audio_file.h"

namespace kaos::reactor {

class AudioAnalyzer {
public:
    struct Config {
        float fps              = 60.f;
        int   fft_size         = 2048;
        AudioBandSettings bands;
    };

    static AudioAnalysis analyze(const AudioFile& file);
    static AudioAnalysis analyze(const AudioFile& file, Config cfg);
    // Mono samples at `sr` Hz.
    static AudioAnalysis analyze(const std::vector<float>& samples, int sr, Config cfg);

private:
    static std::vector<float> BandEnvelope(const std::vector<float>& samples, int sr, int hop,
                                           int n_frames, float lo, float hi);
    static std::vector<float> RiseStrength(const std::vector<float>& env);
    static std::vector<int>   PickPulses(const std::vector<float>& rise, const std::vector<float>& env,
                                         float env_max, int win, int gap, float sensitivity);
    static std::vector<int>   PickAccents(const std::vector<float>& rise, const std::vector<float>& env,
                                          float env_max, int win, int gap);
    static void DetectEvents(const std::vector<float>& samples, int sr, int hop,
                             const AudioBandSettings& bands, std::vector<FrameData>& frames);
};

} // namespace kaos::reactor
