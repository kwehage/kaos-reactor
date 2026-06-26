#pragma once

#include <QString>
#include <memory>

class QImage;

struct AVFormatContext;
struct AVCodecContext;
struct AVStream;
struct AVFrame;
struct AVPacket;
struct SwsContext;
struct SwrContext;
struct AVAudioFifo;

namespace kaos::reactor {

class VideoEncoder {
public:
    struct Config {
        QString output_path;
        QString audio_path;
        int width;
        int height;
        int fps;
        int crf;
        int audio_bitrate_kbps;
    };

    ~VideoEncoder();

    static std::unique_ptr<VideoEncoder> create(const Config& config, QString& error);
    bool write_frame(const QImage& image, QString& error);
    bool finish(QString& error);

private:
    VideoEncoder() = default;
    bool advance_audio(double target_sec, QString& error);

    AVFormatContext* fmt_ctx_{nullptr};
    AVCodecContext*  video_enc_ctx_{nullptr};
    AVStream*        video_stream_{nullptr};
    AVFrame*         video_frame_{nullptr};
    SwsContext*      sws_ctx_{nullptr};

    AVFormatContext* audio_input_ctx_{nullptr};
    AVCodecContext*  audio_dec_ctx_{nullptr};
    AVCodecContext*  audio_enc_ctx_{nullptr};
    AVStream*        audio_stream_{nullptr};
    int              audio_stream_idx_{-1};
    SwrContext*      swr_ctx_{nullptr};
    AVAudioFifo*     audio_fifo_{nullptr};

    AVPacket*        pkt_{nullptr};

    int64_t          video_pts_{0};
    int64_t          audio_pts_{0};
    bool             audio_input_eof_{false};
    int              fps_{0};
};

} // namespace kaos::reactor
