#pragma once

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace kaos::reactor {

class AudioFile {
public:
    // Reads via libsndfile, falling back to libav for containers sndfile cannot
    // open (mp4/mkv/... — i.e. the audio track of a video clip).
    static std::optional<AudioFile> load(const std::filesystem::path& path);

    // Decodes the best audio stream of any container libav can open.
    // out_rate / out_channels convert the result; 0 keeps the source's own.
    static std::optional<AudioFile> load_from_media(const std::filesystem::path& path,
                                                    int out_rate = 0, int out_channels = 0);

    // Length of a media file in ms without decoding it; 0 if unreadable.
    static int64_t media_duration_ms(const std::filesystem::path& path);

    // True if the container holds at least one audio stream.
    static bool media_has_audio(const std::filesystem::path& path);

    // One source placed on a soundtrack. Times in ms.
    struct Segment {
        std::shared_ptr<const AudioFile> source;  // at kMixRate / kMixChannels
        double start_ms{0.0};
        double duration_ms{0.0};
        double trim_ms{0.0};      // source time at start_ms
        double fade_in_ms{0.0};
        double fade_out_ms{0.0};
    };
    static constexpr int kMixRate     = 48000;
    static constexpr int kMixChannels = 2;
    static AudioFile mix(const std::vector<Segment>& segments, double total_ms);

    bool write_wav(const std::filesystem::path& path) const;

    const std::vector<float>& samples()      const { return samples_; }
    const std::vector<float>& mono_samples() const { return mono_; }
    int    sample_rate() const { return sample_rate_; }
    int    channels()    const { return channels_; }
    double duration()    const { return duration_; }
    // Where the first sample sits on the container's clock, and the container's
    // full length. A video's audio track can start late or end early.
    double start_offset()       const { return start_offset_; }
    double container_duration() const { return container_duration_; }
    const std::string& error() const { return error_; }

private:
    AudioFile() = default;
    void mix_to_mono();

    std::vector<float> samples_;   // interleaved, all channels
    std::vector<float> mono_;      // mixed to mono, used for analysis
    int         sample_rate_{0};
    int         channels_{0};
    double      duration_{0.0};
    double      start_offset_{0.0};
    double      container_duration_{0.0};
    std::string error_;
};

// Gain of a clip `local_ms` after its start, given linear fades at its ends.
double fade_gain(double local_ms, double duration_ms, double fade_in_ms, double fade_out_ms);

} // namespace kaos::reactor
