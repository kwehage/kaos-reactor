#include "kaos/reactor/layer_decoder.h"

#include <algorithm>
#include <cmath>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/imgutils.h>
#include <libswscale/swscale.h>
}

namespace kaos::reactor {

LayerDecoder::~LayerDecoder() { close(); }

void LayerDecoder::close() {
    if (sws_)    { sws_freeContext(sws_); sws_ = nullptr; }
    if (packet_) av_packet_free(&packet_);
    if (frame_)  av_frame_free(&frame_);
    if (codec_)  avcodec_free_context(&codec_);
    if (format_) avformat_close_input(&format_);
    path_.clear();
    stream_      = -1;
    duration_ms_ = 0.0;
    draining_    = false;
    current_     = QImage();
    current_ms_  = -1e300;
    next_        = QImage();
    have_next_   = false;
}

bool LayerDecoder::open(const QString& path, int max_width) {
    close();
    max_width_ = std::max(16, max_width);
    const QByteArray utf8 = path.toUtf8();
    if (avformat_open_input(&format_, utf8.constData(), nullptr, nullptr) < 0) {
        format_ = nullptr;
        return false;
    }
    if (avformat_find_stream_info(format_, nullptr) < 0) { close(); return false; }
    const AVCodec* dec = nullptr;
    stream_ = av_find_best_stream(format_, AVMEDIA_TYPE_VIDEO, -1, -1, &dec, 0);
    if (stream_ < 0 || !dec) { close(); return false; }
    AVStream* st = format_->streams[stream_];
    codec_ = avcodec_alloc_context3(dec);
    if (!codec_ || avcodec_parameters_to_context(codec_, st->codecpar) < 0) { close(); return false; }
    codec_->thread_count = 0;  // as many decoding threads as libav likes
    if (avcodec_open2(codec_, dec, nullptr) < 0) { close(); return false; }
    frame_  = av_frame_alloc();
    packet_ = av_packet_alloc();
    time_base_ms_ = av_q2d(st->time_base) * 1000.0;
    start_ms_     = st->start_time != AV_NOPTS_VALUE ? double(st->start_time) * time_base_ms_ : 0.0;
    if (st->duration != AV_NOPTS_VALUE)       duration_ms_ = double(st->duration) * time_base_ms_;
    else if (format_->duration != AV_NOPTS_VALUE) duration_ms_ = double(format_->duration) / 1000.0;
    path_ = path;
    return true;
}

bool LayerDecoder::seek(double ms) {
    const int64_t ts = int64_t((ms + start_ms_) / time_base_ms_);
    if (av_seek_frame(format_, stream_, ts, AVSEEK_FLAG_BACKWARD) < 0 &&
        av_seek_frame(format_, stream_, 0, AVSEEK_FLAG_BACKWARD) < 0)
        return false;
    avcodec_flush_buffers(codec_);
    draining_   = false;
    current_    = QImage();
    current_ms_ = -1e300;
    have_next_  = false;
    return true;
}

bool LayerDecoder::decode_next(double* pts_ms) {
    for (;;) {
        const int r = avcodec_receive_frame(codec_, frame_);
        if (r == 0) {
            const int64_t pts = frame_->best_effort_timestamp != AV_NOPTS_VALUE
                ? frame_->best_effort_timestamp : frame_->pts;
            *pts_ms = pts != AV_NOPTS_VALUE ? double(pts) * time_base_ms_ - start_ms_ : 0.0;
            return true;
        }
        if (r == AVERROR_EOF) return false;
        if (r != AVERROR(EAGAIN)) return false;
        if (draining_) return false;
        // Feed the decoder the next packet of the video stream.
        for (;;) {
            const int rr = av_read_frame(format_, packet_);
            if (rr < 0) {
                avcodec_send_packet(codec_, nullptr);  // flush the frames still inside
                draining_ = true;
                break;
            }
            const bool ours = packet_->stream_index == stream_;
            if (ours) avcodec_send_packet(codec_, packet_);
            av_packet_unref(packet_);
            if (ours) break;
        }
    }
}

QImage LayerDecoder::convert_frame() {
    const int sw = frame_->width, sh = frame_->height;
    if (sw <= 0 || sh <= 0) return {};
    int dw = sw, dh = sh;
    if (dw > max_width_) {
        dh = std::max(2, int(std::lround(double(sh) * max_width_ / sw)));
        dw = max_width_;
    }
    sws_ = sws_getCachedContext(sws_, sw, sh, AVPixelFormat(frame_->format), dw, dh,
                                AV_PIX_FMT_RGBA, SWS_BILINEAR, nullptr, nullptr, nullptr);
    if (!sws_) return {};
    QImage out(dw, dh, QImage::Format_RGBA8888);
    uint8_t* dst[4]   = {out.bits(), nullptr, nullptr, nullptr};
    int      pitch[4] = {int(out.bytesPerLine()), 0, 0, 0};
    sws_scale(sws_, frame_->data, frame_->linesize, 0, sh, dst, pitch);
    return out;
}

bool LayerDecoder::read_next(QImage* image, double* ms) {
    if (!codec_) return false;
    for (;;) {
        if (!decode_next(ms)) return false;
        *image = convert_frame();
        if (!image->isNull()) return true;
    }
}

QImage LayerDecoder::frame_at(double ms, bool* changed) {
    if (changed) *changed = false;
    if (!codec_) return {};
    if (duration_ms_ > 0.0) ms = std::clamp(ms, 0.0, std::max(0.0, duration_ms_ - 1.0));

    // Behind the current frame, or far ahead of it: start again from a keyframe.
    if (current_.isNull() || ms < current_ms_ - 0.5 || ms > current_ms_ + 1000.0) {
        if (!seek(ms)) return current_;
    }
    bool moved = false;
    for (;;) {
        if (!have_next_) {
            double pts = 0.0;
            if (!decode_next(&pts)) break;  // end of the stream: hold the last frame
            next_      = convert_frame();
            next_ms_   = pts;
            have_next_ = !next_.isNull();
            if (!have_next_) continue;
        }
        // The decoded-ahead frame is still in the future (and there is a frame to show).
        if (next_ms_ > ms + 0.5 && !current_.isNull()) break;
        current_    = std::move(next_);
        current_ms_ = next_ms_;
        have_next_  = false;
        moved       = true;
    }
    if (changed) *changed = moved;
    return current_;
}

} // namespace kaos::reactor
