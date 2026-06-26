#include "kaos/reactor/video_encoder.h"

#include <QImage>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/audio_fifo.h>
#include <libavutil/channel_layout.h>
#include <libavutil/opt.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>
}

#include <algorithm>

namespace kaos::reactor {

VideoEncoder::~VideoEncoder() {
    if (audio_fifo_) av_audio_fifo_free(audio_fifo_);
    if (swr_ctx_) swr_free(&swr_ctx_);
    if (audio_dec_ctx_) avcodec_free_context(&audio_dec_ctx_);
    if (audio_enc_ctx_) avcodec_free_context(&audio_enc_ctx_);
    if (audio_input_ctx_) avformat_close_input(&audio_input_ctx_);
    if (sws_ctx_) sws_freeContext(sws_ctx_);
    if (video_frame_) av_frame_free(&video_frame_);
    if (video_enc_ctx_) avcodec_free_context(&video_enc_ctx_);
    if (pkt_) av_packet_free(&pkt_);
    if (fmt_ctx_) {
        if (fmt_ctx_->pb && !(fmt_ctx_->oformat->flags & AVFMT_NOFILE))
            avio_closep(&fmt_ctx_->pb);
        avformat_free_context(fmt_ctx_);
    }
}

std::unique_ptr<VideoEncoder> VideoEncoder::create(const Config& cfg, QString& error) {
    auto enc = std::unique_ptr<VideoEncoder>(new VideoEncoder());
    enc->fps_ = cfg.fps;
    enc->pkt_ = av_packet_alloc();

    if (avformat_alloc_output_context2(&enc->fmt_ctx_, nullptr, nullptr,
            cfg.output_path.toUtf8().constData()) < 0) {
        error = "Could not create output format context";
        return nullptr;
    }

    const AVCodec* vcodec = avcodec_find_encoder(AV_CODEC_ID_H264);
    if (!vcodec) { error = "H.264 encoder not found"; return nullptr; }

    enc->video_stream_ = avformat_new_stream(enc->fmt_ctx_, nullptr);
    enc->video_enc_ctx_ = avcodec_alloc_context3(vcodec);
    auto* vc = enc->video_enc_ctx_;
    vc->width     = cfg.width;
    vc->height    = cfg.height;
    vc->time_base = {1, cfg.fps};
    vc->framerate = {cfg.fps, 1};
    vc->pix_fmt   = AV_PIX_FMT_YUV420P;
    vc->gop_size  = 12;
    av_opt_set_int(vc->priv_data, "crf", cfg.crf, 0);
    av_opt_set(vc->priv_data, "preset", "slow", 0);
    av_opt_set(vc->priv_data, "tune", "animation", 0);

    if (enc->fmt_ctx_->oformat->flags & AVFMT_GLOBALHEADER)
        vc->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;

    if (avcodec_open2(vc, vcodec, nullptr) < 0) {
        error = "Could not open H.264 encoder";
        return nullptr;
    }
    avcodec_parameters_from_context(enc->video_stream_->codecpar, vc);
    enc->video_stream_->time_base = vc->time_base;

    enc->video_frame_ = av_frame_alloc();
    enc->video_frame_->format = AV_PIX_FMT_YUV420P;
    enc->video_frame_->width  = cfg.width;
    enc->video_frame_->height = cfg.height;
    av_frame_get_buffer(enc->video_frame_, 0);

    enc->sws_ctx_ = sws_getContext(cfg.width, cfg.height, AV_PIX_FMT_RGBA,
                                    cfg.width, cfg.height, AV_PIX_FMT_YUV420P,
                                    SWS_BILINEAR, nullptr, nullptr, nullptr);
    if (!enc->sws_ctx_) {
        error = "Could not create pixel format converter";
        return nullptr;
    }

    if (!cfg.audio_path.isEmpty()) {
        if (avformat_open_input(&enc->audio_input_ctx_,
                cfg.audio_path.toUtf8().constData(), nullptr, nullptr) < 0) {
            error = "Could not open audio input";
            return nullptr;
        }
        avformat_find_stream_info(enc->audio_input_ctx_, nullptr);
        enc->audio_stream_idx_ = av_find_best_stream(
            enc->audio_input_ctx_, AVMEDIA_TYPE_AUDIO, -1, -1, nullptr, 0);
        if (enc->audio_stream_idx_ < 0) {
            error = "No audio stream found in input";
            return nullptr;
        }

        auto* in_par = enc->audio_input_ctx_->streams[enc->audio_stream_idx_]->codecpar;
        const AVCodec* adec = avcodec_find_decoder(in_par->codec_id);
        if (!adec) { error = "Audio decoder not found"; return nullptr; }
        enc->audio_dec_ctx_ = avcodec_alloc_context3(adec);
        avcodec_parameters_to_context(enc->audio_dec_ctx_, in_par);
        if (avcodec_open2(enc->audio_dec_ctx_, adec, nullptr) < 0) {
            error = "Could not open audio decoder";
            return nullptr;
        }

        const AVCodec* aenc = avcodec_find_encoder(AV_CODEC_ID_AAC);
        if (!aenc) { error = "AAC encoder not found"; return nullptr; }

        enc->audio_stream_ = avformat_new_stream(enc->fmt_ctx_, nullptr);
        enc->audio_enc_ctx_ = avcodec_alloc_context3(aenc);
        auto* ac = enc->audio_enc_ctx_;
        ac->sample_rate = enc->audio_dec_ctx_->sample_rate;
        ac->sample_fmt  = AV_SAMPLE_FMT_FLTP;
        AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
        av_channel_layout_copy(&ac->ch_layout, &stereo);
        ac->bit_rate  = cfg.audio_bitrate_kbps * 1000;
        ac->time_base = {1, ac->sample_rate};

        if (enc->fmt_ctx_->oformat->flags & AVFMT_GLOBALHEADER)
            ac->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;

        if (avcodec_open2(ac, aenc, nullptr) < 0) {
            error = "Could not open AAC encoder";
            return nullptr;
        }
        avcodec_parameters_from_context(enc->audio_stream_->codecpar, ac);
        enc->audio_stream_->time_base = ac->time_base;

        if (swr_alloc_set_opts2(&enc->swr_ctx_,
                &ac->ch_layout, ac->sample_fmt, ac->sample_rate,
                &enc->audio_dec_ctx_->ch_layout, enc->audio_dec_ctx_->sample_fmt,
                enc->audio_dec_ctx_->sample_rate, 0, nullptr) < 0 ||
            swr_init(enc->swr_ctx_) < 0) {
            error = "Could not initialize audio resampler";
            return nullptr;
        }

        enc->audio_fifo_ = av_audio_fifo_alloc(
            ac->sample_fmt, ac->ch_layout.nb_channels, ac->frame_size * 4);
        if (!enc->audio_fifo_) {
            error = "Could not create audio FIFO";
            return nullptr;
        }
    }

    if (!(enc->fmt_ctx_->oformat->flags & AVFMT_NOFILE)) {
        if (avio_open(&enc->fmt_ctx_->pb,
                cfg.output_path.toUtf8().constData(), AVIO_FLAG_WRITE) < 0) {
            error = "Could not open output file for writing";
            return nullptr;
        }
    }

    if (avformat_write_header(enc->fmt_ctx_, nullptr) < 0) {
        error = "Could not write container header";
        return nullptr;
    }

    return enc;
}

bool VideoEncoder::write_frame(const QImage& image, QString& error) {
    QImage rgba = image.convertToFormat(QImage::Format_RGBA8888);
    av_frame_make_writable(video_frame_);

    const uint8_t* src[1] = {rgba.constBits()};
    int stride[1] = {static_cast<int>(rgba.bytesPerLine())};
    sws_scale(sws_ctx_, src, stride, 0, video_frame_->height,
              video_frame_->data, video_frame_->linesize);

    video_frame_->pts = video_pts_++;

    int ret = avcodec_send_frame(video_enc_ctx_, video_frame_);
    if (ret < 0) { error = "Error encoding video frame"; return false; }

    while (true) {
        ret = avcodec_receive_packet(video_enc_ctx_, pkt_);
        if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF) break;
        if (ret < 0) { error = "Error receiving encoded video packet"; return false; }
        av_packet_rescale_ts(pkt_, video_enc_ctx_->time_base, video_stream_->time_base);
        pkt_->stream_index = video_stream_->index;
        av_interleaved_write_frame(fmt_ctx_, pkt_);
    }

    if (audio_enc_ctx_ && !audio_input_eof_) {
        double target = double(video_pts_) / double(fps_);
        if (!advance_audio(target, error)) return false;
    }

    return true;
}

bool VideoEncoder::finish(QString& error) {
    if (audio_enc_ctx_ && !audio_input_eof_) {
        if (!advance_audio(1e18, error)) return false;
    }

    avcodec_send_frame(video_enc_ctx_, nullptr);
    while (true) {
        int ret = avcodec_receive_packet(video_enc_ctx_, pkt_);
        if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF) break;
        if (ret < 0) break;
        av_packet_rescale_ts(pkt_, video_enc_ctx_->time_base, video_stream_->time_base);
        pkt_->stream_index = video_stream_->index;
        av_interleaved_write_frame(fmt_ctx_, pkt_);
    }

    if (audio_enc_ctx_) {
        avcodec_send_frame(audio_enc_ctx_, nullptr);
        while (true) {
            int ret = avcodec_receive_packet(audio_enc_ctx_, pkt_);
            if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF) break;
            if (ret < 0) break;
            av_packet_rescale_ts(pkt_, audio_enc_ctx_->time_base, audio_stream_->time_base);
            pkt_->stream_index = audio_stream_->index;
            av_interleaved_write_frame(fmt_ctx_, pkt_);
        }
    }

    if (av_write_trailer(fmt_ctx_) < 0) {
        error = "Error writing container trailer";
        return false;
    }
    return true;
}

bool VideoEncoder::advance_audio(double target_sec, QString& error) {
    int frame_size = audio_enc_ctx_->frame_size;

    auto encode_fifo = [&](bool flush) -> bool {
        int min_samples = flush ? 1 : frame_size;
        while (av_audio_fifo_size(audio_fifo_) >= min_samples) {
            int n = std::min(frame_size, av_audio_fifo_size(audio_fifo_));
            AVFrame* f = av_frame_alloc();
            f->nb_samples  = n;
            f->format      = audio_enc_ctx_->sample_fmt;
            f->sample_rate = audio_enc_ctx_->sample_rate;
            av_channel_layout_copy(&f->ch_layout, &audio_enc_ctx_->ch_layout);
            av_frame_get_buffer(f, 0);
            av_audio_fifo_read(audio_fifo_, (void**)f->data, n);
            f->pts = audio_pts_;
            audio_pts_ += n;

            avcodec_send_frame(audio_enc_ctx_, f);
            av_frame_free(&f);

            while (true) {
                int ret = avcodec_receive_packet(audio_enc_ctx_, pkt_);
                if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF) break;
                if (ret < 0) { error = "Audio encode error"; return false; }
                av_packet_rescale_ts(pkt_, audio_enc_ctx_->time_base,
                                     audio_stream_->time_base);
                pkt_->stream_index = audio_stream_->index;
                av_interleaved_write_frame(fmt_ctx_, pkt_);
            }
        }
        return true;
    };

    auto resample_decoded = [&]() {
        AVFrame* dec = av_frame_alloc();
        while (avcodec_receive_frame(audio_dec_ctx_, dec) >= 0) {
            int max_out = swr_get_out_samples(swr_ctx_, dec->nb_samples);
            if (max_out > 0) {
                AVFrame* res = av_frame_alloc();
                res->nb_samples  = max_out;
                res->format      = audio_enc_ctx_->sample_fmt;
                res->sample_rate = audio_enc_ctx_->sample_rate;
                av_channel_layout_copy(&res->ch_layout, &audio_enc_ctx_->ch_layout);
                av_frame_get_buffer(res, 0);
                int converted = swr_convert(swr_ctx_, res->data, max_out,
                    const_cast<const uint8_t**>(dec->data), dec->nb_samples);
                if (converted > 0)
                    av_audio_fifo_write(audio_fifo_, (void**)res->data, converted);
                av_frame_free(&res);
            }
            av_frame_unref(dec);
        }
        av_frame_free(&dec);
    };

    auto flush_resampler = [&]() {
        while (true) {
            AVFrame* res = av_frame_alloc();
            res->nb_samples  = frame_size;
            res->format      = audio_enc_ctx_->sample_fmt;
            res->sample_rate = audio_enc_ctx_->sample_rate;
            av_channel_layout_copy(&res->ch_layout, &audio_enc_ctx_->ch_layout);
            av_frame_get_buffer(res, 0);
            int converted = swr_convert(swr_ctx_, res->data, frame_size, nullptr, 0);
            if (converted > 0)
                av_audio_fifo_write(audio_fifo_, (void**)res->data, converted);
            av_frame_free(&res);
            if (converted <= 0) break;
        }
    };

    while (!audio_input_eof_) {
        if (!encode_fifo(false)) return false;
        if (double(audio_pts_) / double(audio_enc_ctx_->sample_rate) >= target_sec)
            break;

        AVPacket* apkt = av_packet_alloc();
        int rd = av_read_frame(audio_input_ctx_, apkt);
        if (rd < 0) {
            av_packet_free(&apkt);
            avcodec_send_packet(audio_dec_ctx_, nullptr);
            resample_decoded();
            flush_resampler();
            encode_fifo(true);
            audio_input_eof_ = true;
            break;
        }

        if (apkt->stream_index != audio_stream_idx_) {
            av_packet_unref(apkt);
            av_packet_free(&apkt);
            continue;
        }

        avcodec_send_packet(audio_dec_ctx_, apkt);
        av_packet_unref(apkt);
        av_packet_free(&apkt);
        resample_decoded();
    }

    return true;
}

} // namespace kaos::reactor
