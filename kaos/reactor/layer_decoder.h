#pragma once

#include <QImage>
#include <QString>

struct AVCodecContext;
struct AVFormatContext;
struct AVFrame;
struct AVPacket;
struct SwsContext;

namespace kaos::reactor {

// Decodes the frames of one video for an overlay layer, by source time, on the
// calling thread. Asking for the next frame decodes forward; a jump back, or more
// than a second ahead, seeks to the keyframe before it first. The same time always
// gives the same frame, so exports are reproducible.
class LayerDecoder {
public:
    LayerDecoder() = default;
    ~LayerDecoder();
    LayerDecoder(const LayerDecoder&) = delete;
    LayerDecoder& operator=(const LayerDecoder&) = delete;

    // Opens `path`; frames come out no wider than `max_width`. False if the file
    // has no video stream that can be decoded.
    bool open(const QString& path, int max_width = 1920);
    void close();

    const QString& path() const { return path_; }
    bool   is_open() const { return codec_ != nullptr; }
    double duration_ms() const { return duration_ms_; }

    // The frame showing at `ms` (the last one starting at or before it). Null if
    // nothing could be decoded. `changed` is set when it differs from the last one
    // returned.
    QImage frame_at(double ms, bool* changed = nullptr);

    // For reading a whole video once, in order (not mixed with frame_at): the
    // next frame and its start time. False at the end of the stream.
    bool read_next(QImage* image, double* ms);

private:
    bool   seek(double ms);
    // Decodes the next frame into frame_; its start time into *pts_ms. False at
    // the end of the stream.
    bool   decode_next(double* pts_ms);
    QImage convert_frame();

    QString          path_;
    AVFormatContext* format_{nullptr};
    AVCodecContext*  codec_{nullptr};
    AVFrame*         frame_{nullptr};
    AVPacket*        packet_{nullptr};
    SwsContext*      sws_{nullptr};
    int              stream_{-1};
    double           time_base_ms_{0.0};
    double           start_ms_{0.0};
    double           duration_ms_{0.0};
    int              max_width_{1920};
    bool             draining_{false};

    QImage current_;            // last frame returned
    double current_ms_{-1e300}; // its start time
    QImage next_;               // decoded ahead: the first frame after current_
    double next_ms_{-1e300};
    bool   have_next_{false};
};

} // namespace kaos::reactor
