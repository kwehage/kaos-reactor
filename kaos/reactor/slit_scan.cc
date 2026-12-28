#include "kaos/reactor/slit_scan.h"

#include <QFile>
#include <rhi/qrhi.h>
#include <rhi/qshader.h>

#include <algorithm>
#include <cmath>

namespace kaos::reactor {

static constexpr int kScanWorkHeight = 540;   // the history is kept at this height

static QShader LoadScanShader(const char* name) {
    QFile file(QString(":/shaders/") + name);
    if (!file.open(QIODevice::ReadOnly))
        qFatal("Cannot open shader resource: %s", name);
    return QShader::fromSerialized(file.readAll());
}

template <class T> static void DropScan(T*& p) {
    delete p;
    p = nullptr;
}

void SlitScan::start_over() {
    fresh_ = true;
    time_  = 0.f;
    swell_ = 0.f;
}

void SlitScan::release_frame_resources() {
    DropScan(import_pipe_);
    DropScan(out_pipe_);
    DropScan(import_srb_);
    DropScan(out_srb_);
    DropScan(out_bindings_);
    DropScan(cur_rt_);
    DropScan(cur_rp_);
    DropScan(cur_tex_);
    DropScan(hist_);
    DropScan(out_rt_);
    DropScan(out_rp_);
    DropScan(out_tex_);
    DropScan(ubo_);
    size_      = {};
    work_size_ = {};
    scene_id_  = 0;
    fresh_     = true;
}

void SlitScan::release() {
    release_frame_resources();
    DropScan(sampler_);
    rhi_ = nullptr;
}

void SlitScan::init_frame(const Frame& frame, const QSize& work) {
    using B = QRhiShaderResourceBinding;
    const auto FS = B::FragmentStage;

    auto pipeline = [&](const char* frag, QRhiShaderResourceBindings* srb,
                        QRhiRenderPassDescriptor* rp) {
        auto* p = rhi_->newGraphicsPipeline();
        p->setShaderStages({{QRhiShaderStage::Vertex, LoadScanShader("image.vert.qsb")},
                            {QRhiShaderStage::Fragment, LoadScanShader(frag)}});
        p->setVertexInputLayout({});
        p->setShaderResourceBindings(srb);
        p->setRenderPassDescriptor(rp);
        p->create();
        return p;
    };

    if (size_ != frame.size || work_size_ != work) {
        release_frame_resources();
        size_      = frame.size;
        work_size_ = work;
        ubo_ = rhi_->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, sizeof(Ubo));
        ubo_->create();
        cur_tex_ = rhi_->newTexture(QRhiTexture::RGBA8, work_size_, 1,
                                    QRhiTexture::RenderTarget | QRhiTexture::UsedAsTransferSource);
        cur_tex_->create();
        cur_rt_ = rhi_->newTextureRenderTarget({QRhiColorAttachment(cur_tex_)});
        cur_rp_ = cur_rt_->newCompatibleRenderPassDescriptor();
        cur_rt_->setRenderPassDescriptor(cur_rp_);
        cur_rt_->create();
        hist_ = rhi_->newTextureArray(QRhiTexture::RGBA8, kSlices, work_size_);
        hist_->create();
        out_tex_ = rhi_->newTexture(QRhiTexture::RGBA8, size_, 1,
                                    QRhiTexture::RenderTarget | QRhiTexture::UsedAsTransferSource);
        out_tex_->create();
        out_rt_ = rhi_->newTextureRenderTarget({QRhiColorAttachment(out_tex_)});
        out_rp_ = out_rt_->newCompatibleRenderPassDescriptor();
        out_rt_->setRenderPassDescriptor(out_rp_);
        out_rt_->create();
        out_bindings_ = rhi_->newShaderResourceBindings();
        out_bindings_->setBindings({B::sampledTexture(0, FS, out_tex_, sampler_),
                                    B::sampledTexture(1, FS, out_tex_, sampler_)});
        out_bindings_->create();
    }
    // The output pass reads the depth map too, which can change on its own.
    DropScan(out_pipe_);
    DropScan(out_srb_);
    depth_id_ = frame.depth.map->globalResourceId();
    out_srb_ = rhi_->newShaderResourceBindings();
    out_srb_->setBindings({B::uniformBuffer(0, FS, ubo_),
                           B::sampledTexture(1, FS, hist_, sampler_),
                           B::sampledTexture(2, FS, frame.depth.map, sampler_)});
    out_srb_->create();
    out_pipe_ = pipeline("slit_scan_out.frag.qsb", out_srb_, out_rp_);

    DropScan(import_pipe_);
    DropScan(import_srb_);
    scene_id_      = frame.scene->globalResourceId();
    background_id_ = frame.background->globalResourceId();
    import_srb_ = rhi_->newShaderResourceBindings();
    import_srb_->setBindings({B::uniformBuffer(0, FS, ubo_),
                              B::sampledTexture(1, FS, frame.scene, sampler_),
                              B::sampledTexture(2, FS, frame.background, sampler_)});
    import_srb_->create();
    import_pipe_ = pipeline("slit_scan_import.frag.qsb", import_srb_, cur_rp_);
}

void SlitScan::render(QRhi* rhi, QRhiCommandBuffer* cb, const Frame& frame,
                      const EffectParams& p, const Music& music) {
    if (rhi_ && rhi_ != rhi) release();
    rhi_ = rhi;
    if (!sampler_) {
        sampler_ = rhi_->newSampler(QRhiSampler::Linear, QRhiSampler::Linear, QRhiSampler::None,
                                    QRhiSampler::ClampToEdge, QRhiSampler::ClampToEdge);
        sampler_->create();
    }

    const float w = float(frame.size.width()), h = float(frame.size.height());
    const float width_px  = float(frame.region.width()) * w;
    const float height_px = float(frame.region.height()) * h;
    const double scale = std::min(1.0, double(kScanWorkHeight) / std::max(1.0, double(height_px)));
    const QSize work(std::max(1, int(std::lround(double(width_px) * scale))),
                     std::max(1, int(std::lround(double(height_px) * scale))));
    if (size_ != frame.size || work_size_ != work || scene_id_ != frame.scene->globalResourceId() ||
        background_id_ != frame.background->globalResourceId() ||
        depth_id_ != frame.depth.map->globalResourceId())
        init_frame(frame, work);

    const bool advance = frame.dt > 0.f || fresh_;
    if (frame.dt > 0.f) {
        frame_dt_ += (std::clamp(frame.dt, 1.f / 240.f, 0.25f) - frame_dt_) * 0.1f;
        time_ += frame.dt;
        swell_ += (music.swell - swell_) * (1.f - std::exp(-frame.dt * 8.f));
    }
    if (advance && !fresh_) head_ = (head_ + 1) % kSlices;

    // How far back the far end reaches, in slices.
    const float react  = std::clamp(p.scan_react, 0.f, 1.f);
    const float delay  = std::clamp(p.scan_delay, 0.f, 1.f) * kMaxDelay
                       * (1.f + react * (1.2f * swell_ + 0.8f * music.pulse));
    const float slices = std::clamp(delay / frame_dt_, 0.f, float(kSlices - 1) - 0.001f);

    Ubo u{};
    u.rect[0]  = float(frame.region.x());
    u.rect[1]  = float(frame.region.y());
    u.rect[2]  = float(frame.region.width());
    u.rect[3]  = float(frame.region.height());
    u.hist[0]  = float(head_);
    u.hist[1]  = float(kSlices);
    u.hist[2]  = slices;
    u.hist[3]  = std::clamp(p.scan_amount, 0.f, 1.f);
    u.shape[0] = p.scan_mode;
    u.shape[1] = p.scan_reverse;
    u.shape[2] = width_px / std::max(1.f, height_px);
    u.shape[3] = time_;
    u.music[0] = swell_;
    u.music[1] = music.pulse;
    u.music[2] = 1.f + 8.f * std::clamp(p.scan_waves, 0.f, 1.f);
    u.music[3] = rhi_->isYUpInNDC() ? 1.f : 0.f;
    std::copy_n(frame.depth.xf, 4, u.depth_xf);
    std::copy_n(frame.depth.xf2, 4, u.depth_xf2);
    u.depth_cfg[0] = frame.depth.present ? 1.f : 0.f;

    auto* batch = rhi_->nextResourceUpdateBatch();
    batch->updateDynamicBuffer(ubo_, 0, sizeof(Ubo), &u);
    if (advance) {
        cb->beginPass(cur_rt_, QColor(0, 0, 0), {1.0f, 0}, batch);
        cb->setGraphicsPipeline(import_pipe_);
        cb->setViewport({0.f, 0.f, float(work_size_.width()), float(work_size_.height())});
        cb->setShaderResources(import_srb_);
        cb->draw(6);
        cb->endPass();
        batch = rhi_->nextResourceUpdateBatch();
        // A fresh history is all the current frame.
        for (int i = fresh_ ? 0 : head_; i < (fresh_ ? kSlices : head_ + 1); ++i) {
            QRhiTextureCopyDescription copy;
            copy.setDestinationLayer(i);
            batch->copyTexture(hist_, cur_tex_, copy);
        }
        fresh_ = false;
    }
    cb->beginPass(out_rt_, QColor(0, 0, 0), {1.0f, 0}, batch);
    cb->setGraphicsPipeline(out_pipe_);
    cb->setViewport({float(frame.region.x()) * w, float(frame.region.y()) * h, width_px, height_px});
    cb->setShaderResources(out_srb_);
    cb->draw(6);
    cb->endPass();
}

} // namespace kaos::reactor
