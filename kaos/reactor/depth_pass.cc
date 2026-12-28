#include "kaos/reactor/depth_pass.h"

#include "kaos/reactor/depth_model.h"
#include "kaos/reactor/layer_decoder.h"
#include "kaos/reactor/onnx_runtime.h"

#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QSaveFile>
#include <QStandardPaths>
#include <QThread>

#include <algorithm>
#include <cmath>
#include <vector>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/imgutils.h>
}

namespace kaos::reactor {

// Writes grey depth maps as a lossless FFV1 video in Matroska, with
// millisecond timestamps.
class DepthVideoWriter {
public:
    ~DepthVideoWriter() { close(); }

    bool open(const QString& path, int w, int h, QString* error) {
        const QByteArray p = QFile::encodeName(path);
        if (avformat_alloc_output_context2(&fmt_, nullptr, "matroska", p.constData()) < 0 || !fmt_) {
            *error = "cannot create " + path;
            return false;
        }
        const AVCodec* codec = avcodec_find_encoder(AV_CODEC_ID_FFV1);
        if (!codec) {
            *error = "this FFmpeg has no FFV1 encoder";
            return false;
        }
        stream_ = avformat_new_stream(fmt_, nullptr);
        enc_    = avcodec_alloc_context3(codec);
        enc_->width     = w;
        enc_->height    = h;
        enc_->pix_fmt   = AV_PIX_FMT_GRAY8;
        enc_->time_base = AVRational{1, 1000};
        enc_->thread_count = 1;   // the same bytes on every machine
        if (fmt_->oformat->flags & AVFMT_GLOBALHEADER) enc_->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
        if (avcodec_open2(enc_, codec, nullptr) < 0 ||
            avcodec_parameters_from_context(stream_->codecpar, enc_) < 0) {
            *error = "cannot open the FFV1 encoder";
            return false;
        }
        stream_->time_base = enc_->time_base;
        if (!(fmt_->oformat->flags & AVFMT_NOFILE) &&
            avio_open(&fmt_->pb, p.constData(), AVIO_FLAG_WRITE) < 0) {
            *error = "cannot write " + path;
            return false;
        }
        if (avformat_write_header(fmt_, nullptr) < 0) {
            *error = "cannot write the header of " + path;
            return false;
        }
        frame_ = av_frame_alloc();
        frame_->format = AV_PIX_FMT_GRAY8;
        frame_->width  = w;
        frame_->height = h;
        av_frame_get_buffer(frame_, 0);
        pkt_ = av_packet_alloc();
        return true;
    }

    bool write(const std::vector<float>& depth, int w, int h, int64_t pts_ms) {
        if (pts_ms <= last_pts_) pts_ms = last_pts_ + 1;   // strictly increasing
        last_pts_ = pts_ms;
        av_frame_make_writable(frame_);
        for (int y = 0; y < h; ++y) {
            uint8_t* row = frame_->data[0] + size_t(y) * frame_->linesize[0];
            for (int x = 0; x < w; ++x)
                row[x] = uint8_t(std::lround(std::clamp(depth[size_t(y) * w + x], 0.f, 1.f) * 255.f));
        }
        frame_->pts = pts_ms;
        return send(frame_);
    }

    bool finish() {
        const bool ok = send(nullptr) && av_write_trailer(fmt_) >= 0;
        close();
        return ok;
    }

private:
    bool send(AVFrame* f) {
        if (avcodec_send_frame(enc_, f) < 0) return false;
        for (;;) {
            const int r = avcodec_receive_packet(enc_, pkt_);
            if (r == AVERROR(EAGAIN) || r == AVERROR_EOF) return true;
            if (r < 0) return false;
            av_packet_rescale_ts(pkt_, enc_->time_base, stream_->time_base);
            pkt_->stream_index = stream_->index;
            if (av_interleaved_write_frame(fmt_, pkt_) < 0) return false;
        }
    }

    void close() {
        if (pkt_)   av_packet_free(&pkt_);
        if (frame_) av_frame_free(&frame_);
        if (enc_)   avcodec_free_context(&enc_);
        if (fmt_) {
            if (fmt_->pb && !(fmt_->oformat->flags & AVFMT_NOFILE)) avio_closep(&fmt_->pb);
            avformat_free_context(fmt_);
            fmt_ = nullptr;
        }
    }

    AVFormatContext* fmt_{nullptr};
    AVCodecContext*  enc_{nullptr};
    AVStream*        stream_{nullptr};
    AVFrame*         frame_{nullptr};
    AVPacket*        pkt_{nullptr};
    int64_t          last_pts_{-1};
};

// Turns the model's raw output into depth in 0..1 (0 near), with the range and
// the maps smoothed over time.
class DepthNormalizer {
public:
    explicit DepthNormalizer(float smoothing)
        : map_alpha_(1.f - 0.85f * std::clamp(smoothing, 0.f, 1.f)) {}

    void apply(const std::vector<float>& raw, int w, int h, std::vector<float>* out) {
        // Percentiles from every 7th value.
        std::vector<float> sample;
        sample.reserve(raw.size() / 7 + 1);
        for (size_t i = 0; i < raw.size(); i += 7) sample.push_back(raw[i]);
        const size_t lo_i = sample.size() * 2 / 100, hi_i = sample.size() * 98 / 100;
        std::nth_element(sample.begin(), sample.begin() + lo_i, sample.end());
        const float lo = sample[lo_i];
        std::nth_element(sample.begin(), sample.begin() + hi_i, sample.end());
        const float hi = sample[hi_i];
        if (!started_ || w != w_ || h != h_) {
            lo_ = lo;
            hi_ = hi;
        } else {
            lo_ += kRangeAlpha * (lo - lo_);
            hi_ += kRangeAlpha * (hi - hi_);
        }
        const float span = std::max(hi_ - lo_, 1e-6f);
        out->resize(raw.size());
        // The model's output is inverse depth (larger is nearer): flip it.
        for (size_t i = 0; i < raw.size(); ++i)
            (*out)[i] = 1.f - std::clamp((raw[i] - lo_) / span, 0.f, 1.f);
        if (started_ && w == w_ && h == h_) {
            for (size_t i = 0; i < out->size(); ++i)
                (*out)[i] = last_[i] + map_alpha_ * ((*out)[i] - last_[i]);
        }
        last_    = *out;
        w_       = w;
        h_       = h;
        started_ = true;
    }

private:
    static constexpr float kRangeAlpha = 0.2f;
    float              map_alpha_;
    bool               started_{false};
    int                w_{0}, h_{0};
    float              lo_{0.f}, hi_{1.f};
    std::vector<float> last_;
};

QString DepthPass::CachePath(const QString& media_path, bool is_video, const DepthSettings& s) {
    const QFileInfo info(media_path);
    const QString   canonical = info.canonicalFilePath();
    QCryptographicHash h(QCryptographicHash::Sha1);
    h.addData((canonical.isEmpty() ? info.absoluteFilePath() : canonical).toUtf8());
    h.addData(QByteArray::number(info.size()));
    h.addData(QByteArray::number(info.lastModified().toMSecsSinceEpoch()));
    h.addData(QByteArray(DepthModelInfo::Sha256()));
    h.addData(QString("v1 %1 %2 %3").arg(s.short_side).arg(s.rate).arg(double(s.smoothing), 0, 'f', 3)
                  .toUtf8());
    return QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/depth/" +
           info.completeBaseName() + "-" + QString::fromLatin1(h.result().toHex().left(16)) +
           (is_video ? ".mkv" : ".png");
}

QString DepthPass::DeviceName(const QString& provider) {
    if (provider == "CPU")
        return QString("CPU (%1 threads)").arg(std::max(1, QThread::idealThreadCount() - 1));
    if (provider.isEmpty()) return QString();
    QString gpu;
#ifdef __linux__
    // The NVIDIA driver names its GPUs here; other GPUs go unnamed.
    for (const QString& dir : QDir("/proc/driver/nvidia/gpus").entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        QFile f("/proc/driver/nvidia/gpus/" + dir + "/information");
        if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) continue;
        for (const QString& line : QString::fromUtf8(f.readAll()).split('\n'))
            if (line.startsWith("Model:")) gpu = line.mid(6).trimmed();
        if (!gpu.isEmpty()) break;
    }
#endif
    return gpu.isEmpty() ? QString("GPU (%1)").arg(provider) : QString("GPU (%1, %2)").arg(provider, gpu);
}

DepthPass::Result DepthPass::Run(const QString& media_path, bool is_video, const DepthSettings& s,
                                 const QString& model_path, const std::atomic<bool>* cancel,
                                 const std::function<void(const Progress&)>& progress) {
    Result r;
    QElapsedTimer total;
    total.start();
    const QString out_path = CachePath(media_path, is_video, s);
    r.out_path = out_path;
    QDir().mkpath(QFileInfo(out_path).absolutePath());
    Progress pr;
    const auto report = [&](const QString& stage) {
        pr.stage = stage;
        if (progress) progress(pr);
    };

    report("Loading ONNX Runtime");   // on first use; at once after that
    DepthModel model;
    QString message;
    if (!OnnxRuntime::Instance().loaded()) {
        r.message = OnnxRuntime::Instance().load_message();
        return r;
    }
    report("Loading the model");
    if (!model.open(model_path, s.allow_gpu, &message)) {
        r.message = message;
        return r;
    }
    qInfo("%s", qPrintable(message));
    r.provider = model.provider();
    pr.device  = QString("ONNX Runtime %1 on %2").arg(OnnxRuntime::Instance().version(), DeviceName(r.provider));
    if (s.allow_gpu && r.provider == "CPU") {
        const int colon = message.indexOf("): ");
        pr.fallback = colon >= 0 ? message.mid(colon + 3) : message;
    }
    report("Warming up (the first run sets up the device)");
    DepthNormalizer norm(s.smoothing);
    QElapsedTimer model_timer;
    double model_ms = 0.0, run_ms = 0.0;
    std::vector<float> raw, depth;
    int w = 0, h = 0;
    QString error;

    const auto infer = [&](const QImage& img) {
        model_timer.start();
        const bool ok = model.infer(img, s.short_side, &raw, &w, &h, &error);
        const double ms = double(model_timer.nsecsElapsed()) * 1e-6;
        // The first run includes the provider's set-up (cuDNN picks its kernels).
        if (r.model_runs == 0) {
            r.first_run_ms = ms;
        } else {
            model_ms += ms;
            run_ms   += model.last_run_ms();
        }
        ++r.model_runs;
        if (ok) norm.apply(raw, w, h, &depth);
        if (r.model_runs == 1) {
            pr.width  = w;
            pr.height = h;
            if (model.provider() != r.provider) {   // the GPU failed at its first run
                pr.fallback = model.provider() == "CPU" ? r.provider + " failed at its first run" : QString();
                r.provider  = model.provider();
                pr.device   = QString("ONNX Runtime %1 on %2").arg(OnnxRuntime::Instance().version(),
                                                                  DeviceName(r.provider));
            }
        }
        return ok;
    };

    if (!is_video) {
        const QImage img(media_path);
        if (img.isNull()) {
            r.message = "cannot read " + media_path;
            return r;
        }
        if (!infer(img)) {
            r.message = error;
            return r;
        }
        QImage out(w, h, QImage::Format_Grayscale8);
        for (int y = 0; y < h; ++y) {
            uchar* row = out.scanLine(y);
            for (int x = 0; x < w; ++x)
                row[x] = uchar(std::lround(std::clamp(depth[size_t(y) * w + x], 0.f, 1.f) * 255.f));
        }
        if (!out.save(out_path, "PNG")) {
            r.message = "cannot write " + out_path;
            return r;
        }
        r.ok = true;
        r.frames = 1;
        pr.frame = pr.frames = 1;
    } else {
        LayerDecoder dec;
        if (!dec.open(media_path, 1920)) {
            r.message = "cannot decode " + media_path;
            return r;
        }
        const QString part = out_path + ".part";
        DepthVideoWriter writer;
        bool   writer_open = false;
        const double step_ms = s.rate > 0 ? 1000.0 / s.rate : 0.0;
        double next_key_ms = -1e300;
        // The depth map at the last model run, and the frames seen since.
        std::vector<float> key_depth;
        double             key_ms = 0.0;
        std::vector<double> pending;      // start times of frames waiting for the next key
        QImage             last_img;
        double             last_ms = 0.0;
        std::vector<float> mixed;

        const auto emit_key = [&](double ms) -> bool {
            if (!writer_open) {
                if (!writer.open(part, w, h, &error)) return false;
                writer_open = true;
            }
            // The frames between the last key and this one: blended.
            for (double pm : pending) {
                const float t = key_depth.empty() || ms <= key_ms
                    ? 1.f : float((pm - key_ms) / (ms - key_ms));
                mixed.resize(depth.size());
                for (size_t i = 0; i < depth.size(); ++i)
                    mixed[i] = key_depth.empty() ? depth[i] : key_depth[i] + t * (depth[i] - key_depth[i]);
                if (!writer.write(mixed, w, h, std::llround(pm))) {
                    error = "cannot encode the depth video";
                    return false;
                }
                ++r.frames;
            }
            pending.clear();
            if (!writer.write(depth, w, h, std::llround(ms))) {
                error = "cannot encode the depth video";
                return false;
            }
            ++r.frames;
            key_depth = depth;
            key_ms    = ms;
            return true;
        };

        QImage img;
        double ms = 0.0;
        bool   have_last = false;   // last_img is a frame not yet written
        while (dec.read_next(&img, &ms)) {
            if (cancel && cancel->load()) {
                r.cancelled = true;
                r.message   = "cancelled";
                break;
            }
            const bool key = step_ms <= 0.0 || ms >= next_key_ms;
            if (key) {
                if (!infer(img) || !emit_key(ms)) {
                    r.message = error;
                    break;
                }
                next_key_ms = (next_key_ms < -1e299 ? ms : next_key_ms) + step_ms;
                while (step_ms > 0.0 && next_key_ms <= ms) next_key_ms += step_ms;
                have_last = false;
            } else {
                pending.push_back(ms);
                last_img  = img;
                last_ms   = ms;
                have_last = true;
            }
            ++pr.frame;
            if (dec.duration_ms() > 0.0) {
                pr.fraction = std::clamp(ms / dec.duration_ms(), 0.0, 1.0);
                // Frames in the clip, from the spacing of the frames so far.
                if (pr.frame > 1 && ms > 0.0)
                    pr.frames = std::max(pr.frame, int(std::lround(dec.duration_ms() / (ms / (pr.frame - 1)))));
            }
            pr.ms_per_frame = double(total.nsecsElapsed()) * 1e-6 / pr.frame;
            report("Computing");
        }
        // The last frame closes the final blend.
        if (r.message.isEmpty() && have_last) {
            pending.pop_back();
            if (!infer(last_img) || !emit_key(last_ms)) r.message = error;
        }
        const bool finished = writer_open && writer.finish();
        if (r.message.isEmpty() && finished) {
            QFile::remove(out_path);
            if (QFile::rename(part, out_path)) r.ok = true;
            else r.message = "cannot write " + out_path;
        } else {
            QFile::remove(part);
            if (r.message.isEmpty()) r.message = "no frames could be decoded from " + media_path;
        }
    }
    r.model_ms = r.model_runs > 1 ? model_ms / (r.model_runs - 1) : r.first_run_ms;
    r.run_ms   = r.model_runs > 1 ? run_ms / (r.model_runs - 1) : model.last_run_ms();
    r.total_s  = double(total.nsecsElapsed()) * 1e-9;
    r.provider = model.provider();   // a GPU that failed at the first run fell back
    r.device   = DeviceName(r.provider);
    r.width    = w;
    r.height   = h;
    if (r.ok) {
        r.message = QString("Model Depth of %1: %2 frames, %3 model runs on %4, %5 ms per run "
                            "in ONNX Runtime and %6 ms with resizing (the first %7 ms), %8 s in all")
                        .arg(QFileInfo(media_path).fileName()).arg(r.frames).arg(r.model_runs)
                        .arg(r.provider).arg(r.run_ms, 0, 'f', 1).arg(r.model_ms, 0, 'f', 1)
                        .arg(r.first_run_ms, 0, 'f', 0).arg(r.total_s, 0, 'f', 1);
        qInfo("%s", qPrintable(r.message));
    }
    pr.fraction = 1.0;
    report(r.ok ? "Done" : "Stopped");
    return r;
}

} // namespace kaos::reactor
