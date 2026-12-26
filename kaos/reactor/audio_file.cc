#include "kaos/reactor/audio_file.h"

#include <sndfile.h>

#include <algorithm>
#include <cmath>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libavutil/samplefmt.h>
#include <libswresample/swresample.h>
}

namespace kaos::reactor {
namespace {

struct FormatGuard {
    AVFormatContext* p{nullptr};
    ~FormatGuard() { if (p) avformat_close_input(&p); }
};
struct CodecGuard {
    AVCodecContext* p{nullptr};
    ~CodecGuard() { if (p) avcodec_free_context(&p); }
};
struct SwrGuard {
    SwrContext* p{nullptr};
    ~SwrGuard() { if (p) swr_free(&p); }
};
struct FrameGuard {
    AVFrame* p{nullptr};
    ~FrameGuard() { if (p) av_frame_free(&p); }
};
struct PacketGuard {
    AVPacket* p{nullptr};
    ~PacketGuard() { if (p) av_packet_free(&p); }
};

// libav takes UTF-8 filenames on every platform; std::filesystem::string() is
// the native narrow encoding, which is not UTF-8 on Windows.
std::string av_filename(const std::filesystem::path& path) {
    const auto u8 = path.u8string();
    return std::string(reinterpret_cast<const char*>(u8.c_str()), u8.size());
}

// Opens `path` and locates its best audio stream. Returns -1 on failure.
int open_audio_stream(const std::filesystem::path& path, FormatGuard& fmt) {
    if (avformat_open_input(&fmt.p, av_filename(path).c_str(), nullptr, nullptr) < 0)
        return -1;
    if (avformat_find_stream_info(fmt.p, nullptr) < 0)
        return -1;
    return av_find_best_stream(fmt.p, AVMEDIA_TYPE_AUDIO, -1, -1, nullptr, 0);
}

} // namespace

std::optional<AudioFile> AudioFile::load(const std::filesystem::path& path) {
    SF_INFO info{};
#ifdef _WIN32
    SNDFILE* sf = sf_wchar_open(path.c_str(), SFM_READ, &info);
#else
    SNDFILE* sf = sf_open(path.c_str(), SFM_READ, &info);
#endif
    if (!sf)
        return load_from_media(path);

    AudioFile file;
    file.sample_rate_ = info.samplerate;
    file.channels_    = info.channels;
    file.duration_    = static_cast<double>(info.frames) / info.samplerate;
    file.container_duration_ = file.duration_;

    file.samples_.resize(static_cast<size_t>(info.frames) * info.channels);
    sf_count_t read = sf_readf_float(sf, file.samples_.data(), info.frames);
    sf_close(sf);

    if (read <= 0)
        return std::nullopt;

    file.samples_.resize(static_cast<size_t>(read) * info.channels);
    file.mix_to_mono();
    return file;
}

bool AudioFile::media_has_audio(const std::filesystem::path& path) {
    FormatGuard fmt;
    return open_audio_stream(path, fmt) >= 0;
}

std::optional<AudioFile> AudioFile::load_from_media(const std::filesystem::path& path,
                                                    int out_rate, int out_channels) {
    FormatGuard fmt;
    const int stream_idx = open_audio_stream(path, fmt);
    if (stream_idx < 0)
        return std::nullopt;

    AVStream*      stream = fmt.p->streams[stream_idx];
    const AVCodec* dec    = avcodec_find_decoder(stream->codecpar->codec_id);
    if (!dec)
        return std::nullopt;

    CodecGuard dec_ctx{avcodec_alloc_context3(dec)};
    if (!dec_ctx.p)
        return std::nullopt;
    if (avcodec_parameters_to_context(dec_ctx.p, stream->codecpar) < 0)
        return std::nullopt;
    if (avcodec_open2(dec_ctx.p, dec, nullptr) < 0)
        return std::nullopt;

    const int in_rate = dec_ctx.p->sample_rate;
    if (dec_ctx.p->ch_layout.nb_channels <= 0 || in_rate <= 0)
        return std::nullopt;
    const int rate     = out_rate > 0 ? out_rate : in_rate;
    const int channels = out_channels > 0 ? out_channels : dec_ctx.p->ch_layout.nb_channels;
    AVChannelLayout out_layout{};
    if (out_channels > 0) av_channel_layout_default(&out_layout, out_channels);
    else                  av_channel_layout_copy(&out_layout, &dec_ctx.p->ch_layout);

    // Converts to interleaved float, matching what the sndfile path produces, and
    // to the requested rate / channel count.
    SwrGuard swr;
    if (swr_alloc_set_opts2(&swr.p,
                            &out_layout, AV_SAMPLE_FMT_FLT, rate,
                            &dec_ctx.p->ch_layout, dec_ctx.p->sample_fmt, in_rate,
                            0, nullptr) < 0 ||
        swr_init(swr.p) < 0)
        return std::nullopt;

    FrameGuard  frame{av_frame_alloc()};
    PacketGuard pkt{av_packet_alloc()};
    if (!frame.p || !pkt.p)
        return std::nullopt;

    AudioFile file;
    file.sample_rate_ = rate;
    file.channels_    = channels;

    std::vector<float> conv;
    auto resample = [&](const AVFrame* f) {
        const int in_count = f ? f->nb_samples : 0;
        const int max_out  =
            std::max(0, swr_get_out_samples(swr.p, in_count)) + 256;
        conv.resize(static_cast<size_t>(max_out) * channels);

        uint8_t*        out[1] = {reinterpret_cast<uint8_t*>(conv.data())};
        const uint8_t** in     = f ? const_cast<const uint8_t**>(f->extended_data)
                                   : nullptr;
        const int got = swr_convert(swr.p, out, max_out, in, in_count);
        if (got > 0)
            file.samples_.insert(
                file.samples_.end(), conv.begin(),
                conv.begin() + static_cast<size_t>(got) * channels);
    };

    auto drain_decoder = [&]() {
        while (avcodec_receive_frame(dec_ctx.p, frame.p) >= 0) {
            if (file.samples_.empty() && frame.p->best_effort_timestamp != AV_NOPTS_VALUE) {
                double at = double(frame.p->best_effort_timestamp) * av_q2d(stream->time_base);
                if (fmt.p->start_time != AV_NOPTS_VALUE)
                    at -= double(fmt.p->start_time) / AV_TIME_BASE;
                file.start_offset_ = std::max(0.0, at);
            }
            resample(frame.p);
            av_frame_unref(frame.p);
        }
    };

    while (av_read_frame(fmt.p, pkt.p) >= 0) {
        if (pkt.p->stream_index == stream_idx &&
            avcodec_send_packet(dec_ctx.p, pkt.p) >= 0)
            drain_decoder();
        av_packet_unref(pkt.p);
    }
    avcodec_send_packet(dec_ctx.p, nullptr);
    drain_decoder();
    resample(nullptr);  // flush the resampler

    if (file.samples_.empty())
        return std::nullopt;

    const size_t frames = file.samples_.size() / static_cast<size_t>(channels);
    file.duration_      = static_cast<double>(frames) / rate;
    file.container_duration_ = fmt.p->duration > 0
        ? double(fmt.p->duration) / AV_TIME_BASE
        : file.start_offset_ + file.duration_;
    file.mix_to_mono();
    return file;
}

double fade_gain(double local_ms, double duration_ms, double fade_in_ms, double fade_out_ms) {
    double g = 1.0;
    if (fade_in_ms > 0.0)  g = std::min(g, local_ms / fade_in_ms);
    if (fade_out_ms > 0.0) g = std::min(g, (duration_ms - local_ms) / fade_out_ms);
    return std::clamp(g, 0.0, 1.0);
}

AudioFile AudioFile::mix(const std::vector<Segment>& segments, double total_ms) {
    constexpr double kPerMs = kMixRate / 1000.0;
    AudioFile out;
    out.sample_rate_ = kMixRate;
    out.channels_    = kMixChannels;
    const int64_t total = std::max<int64_t>(1, std::llround(total_ms * kPerMs));
    out.samples_.assign(static_cast<size_t>(total * kMixChannels), 0.f);

    for (const Segment& seg : segments) {
        if (!seg.source) continue;
        const std::vector<float>& src = seg.source->samples_;
        const int64_t avail = static_cast<int64_t>(src.size()) / kMixChannels;
        const int64_t start = std::llround(seg.start_ms * kPerMs);
        const int64_t stop  = std::llround((seg.start_ms + seg.duration_ms) * kPerMs);
        // Output frame that source frame 0 lands on.
        const int64_t shift = std::llround(
            (seg.start_ms - seg.trim_ms + seg.source->start_offset_ * 1000.0) * kPerMs);
        const int64_t begin = std::max({int64_t{0}, start, shift});
        const int64_t end   = std::min({total, stop, avail + shift});
        for (int64_t i = begin; i < end; ++i) {
            const float g = static_cast<float>(fade_gain(
                double(i - start) / kPerMs, seg.duration_ms, seg.fade_in_ms, seg.fade_out_ms));
            for (int c = 0; c < kMixChannels; ++c)
                out.samples_[i * kMixChannels + c] += g * src[(i - shift) * kMixChannels + c];
        }
    }

    out.duration_ = out.container_duration_ = double(total) / kMixRate;
    out.mix_to_mono();
    return out;
}

int64_t AudioFile::media_duration_ms(const std::filesystem::path& path) {
    FormatGuard fmt;
    if (avformat_open_input(&fmt.p, av_filename(path).c_str(), nullptr, nullptr) < 0 ||
        avformat_find_stream_info(fmt.p, nullptr) < 0 || fmt.p->duration <= 0)
        return 0;
    return fmt.p->duration / (AV_TIME_BASE / 1000);
}

bool AudioFile::write_wav(const std::filesystem::path& path) const {
    SF_INFO info{};
    info.samplerate = sample_rate_;
    info.channels   = channels_;
    info.format     = SF_FORMAT_WAV | SF_FORMAT_PCM_16;
#ifdef _WIN32
    SNDFILE* sf = sf_wchar_open(path.c_str(), SFM_WRITE, &info);
#else
    SNDFILE* sf = sf_open(path.c_str(), SFM_WRITE, &info);
#endif
    if (!sf) return false;
    // Decoded lossy audio can exceed full scale, which would otherwise wrap.
    sf_command(sf, SFC_SET_CLIPPING, nullptr, SF_TRUE);
    const sf_count_t frames = static_cast<sf_count_t>(samples_.size()) / channels_;
    const bool ok = sf_writef_float(sf, samples_.data(), frames) == frames;
    return sf_close(sf) == 0 && ok;
}

void AudioFile::mix_to_mono() {
    const size_t n_frames = samples_.size() / channels_;
    mono_.resize(n_frames);

    if (channels_ == 1) {
        mono_ = samples_;
        return;
    }

    const float scale = 1.f / channels_;
    for (size_t i = 0; i < n_frames; ++i) {
        float sum = 0.f;
        for (int c = 0; c < channels_; ++c)
            sum += samples_[i * channels_ + c];
        mono_[i] = sum * scale;
    }
}

} // namespace kaos::reactor
