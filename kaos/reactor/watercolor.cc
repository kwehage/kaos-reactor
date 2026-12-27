#include "kaos/reactor/watercolor.h"

#include <QFile>
#include <rhi/qrhi.h>
#include <rhi/qshader.h>

#include <algorithm>
#include <cmath>

namespace kaos::reactor {

namespace {

constexpr int   kPaintHeight = 720;     // the paint is soft; only the paper needs full detail
constexpr float kDropLife    = 2.2f;

QShader load(const char* name) {
    QFile file(QString(":/shaders/") + name);
    if (!file.open(QIODevice::ReadOnly))
        qFatal("Cannot open shader resource: %s", name);
    return QShader::fromSerialized(file.readAll());
}

template <class T> void drop(T*& p) { delete p; p = nullptr; }

} // namespace

void Watercolor::start_over() {
    fresh_     = true;
    time_      = 0.f;
    last_pulse_ = 0.f;
    swell_      = 0.f;
    next_drop_ = 0;
    drops_     = {};
    rng_.seed(11);
}

void Watercolor::release_frame_resources() {
    drop(seed_pipe_);
    drop(flow_pipe_);
    drop(paper_pipe_);
    drop(seed_srb_);
    for (int i = 0; i < 2; ++i) {
        drop(flow_srb_[i]);
        drop(paper_srb_[i]);
        drop(paint_[i].rt);
        drop(paint_[i].tex);
    }
    drop(seed_.rt);
    drop(seed_.tex);
    drop(paint_rp_);
    drop(out_bindings_);
    drop(out_rt_);
    drop(out_rp_);
    drop(out_tex_);
    drop(ubo_);
    size_     = {};
    scene_id_ = 0;
    fresh_    = true;
}

void Watercolor::release() {
    release_frame_resources();
    drop(sampler_);
    rhi_ = nullptr;
}

void Watercolor::init_frame(const Frame& frame) {
    using B = QRhiShaderResourceBinding;
    const auto FS = B::FragmentStage;

    auto pipeline = [&](const char* frag, QRhiShaderResourceBindings* srb,
                        QRhiRenderPassDescriptor* rp) {
        auto* p = rhi_->newGraphicsPipeline();
        p->setShaderStages({{QRhiShaderStage::Vertex, load("image.vert.qsb")},
                            {QRhiShaderStage::Fragment, load(frag)}});
        p->setVertexInputLayout({});
        p->setShaderResourceBindings(srb);
        p->setRenderPassDescriptor(rp);
        p->create();
        return p;
    };

    const double height_px = frame.region.height() * frame.size.height();
    const double width_px  = frame.region.width() * frame.size.width();
    const double scale     = std::min(1.0, kPaintHeight / std::max(1.0, height_px));
    const QSize  paint_size(std::max(1, int(std::lround(width_px * scale))),
                            std::max(1, int(std::lround(height_px * scale))));

    if (size_ != frame.size || paint_size_ != paint_size) {
        release_frame_resources();
        size_       = frame.size;
        paint_size_ = paint_size;
        ubo_ = rhi_->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, sizeof(Ubo));
        ubo_->create();
        for (Target* t : {&seed_, &paint_[0], &paint_[1]}) {
            t->tex = rhi_->newTexture(QRhiTexture::RGBA16F, paint_size_, 1, QRhiTexture::RenderTarget);
            t->tex->create();
            t->rt = rhi_->newTextureRenderTarget({QRhiColorAttachment(t->tex)});
            if (!paint_rp_) paint_rp_ = t->rt->newCompatibleRenderPassDescriptor();
            t->rt->setRenderPassDescriptor(paint_rp_);
            t->rt->create();
        }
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
        for (int i = 0; i < 2; ++i) {
            flow_srb_[i] = rhi_->newShaderResourceBindings();
            flow_srb_[i]->setBindings({B::uniformBuffer(0, FS, ubo_),
                                       B::sampledTexture(1, FS, paint_[i].tex, sampler_),
                                       B::sampledTexture(2, FS, seed_.tex, sampler_)});
            flow_srb_[i]->create();
            paper_srb_[i] = rhi_->newShaderResourceBindings();
            paper_srb_[i]->setBindings({B::uniformBuffer(0, FS, ubo_),
                                        B::sampledTexture(1, FS, paint_[i].tex, sampler_)});
            paper_srb_[i]->create();
        }
        flow_pipe_  = pipeline("watercolor_flow.frag.qsb", flow_srb_[0], paint_rp_);
        paper_pipe_ = pipeline("watercolor_paper.frag.qsb", paper_srb_[0], out_rp_);
    }

    drop(seed_pipe_);
    drop(seed_srb_);
    scene_id_      = frame.scene->globalResourceId();
    background_id_ = frame.background->globalResourceId();
    seed_srb_ = rhi_->newShaderResourceBindings();
    seed_srb_->setBindings({B::uniformBuffer(0, FS, ubo_),
                            B::sampledTexture(1, FS, frame.scene, sampler_),
                            B::sampledTexture(2, FS, frame.background, sampler_)});
    seed_srb_->create();
    seed_pipe_ = pipeline("watercolor_seed.frag.qsb", seed_srb_, paint_rp_);
}

void Watercolor::update_drops(float dt, float aspect, float amount, const Music& music) {
    for (Drop& d : drops_) {
        if (d.strength <= 0.f) continue;
        d.age += dt;
        if (d.age > kDropLife) d.strength = 0.f;
    }
    const bool hit = music.pulse > last_pulse_ + 0.15f;
    last_pulse_ = music.pulse;
    if (!hit || amount <= 0.f) return;
    auto uniform = [this]() { return float(rng_()) * (1.f / 4294967296.f); };
    const int count = 1 + int(music.pulse * amount * 2.5f);
    for (int i = 0; i < count; ++i) {
        Drop& d = drops_[size_t(next_drop_)];
        next_drop_ = (next_drop_ + 1) % kMaxDrops;
        d = {uniform() * aspect, uniform(),
             (0.10f + 0.22f * uniform()) * (0.6f + 0.6f * amount), music.pulse * amount, 0.f,
             uniform(), uniform(), uniform() < 0.65f};
    }
}

void Watercolor::render(QRhi* rhi, QRhiCommandBuffer* cb, const Frame& frame,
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
    const double scale = std::min(1.0, kPaintHeight / std::max(1.0, double(height_px)));
    const bool resized = size_ != frame.size ||
        paint_size_ != QSize(std::max(1, int(std::lround(double(width_px) * scale))),
                             std::max(1, int(std::lround(double(height_px) * scale))));
    if (resized || scene_id_ != frame.scene->globalResourceId() ||
        background_id_ != frame.background->globalResourceId())
        init_frame(frame);

    const float aspect = width_px / std::max(1.f, height_px);
    const float react  = std::clamp(p.paint_react, 0.f, 1.f);
    time_ += frame.dt;
    swell_ += (music.swell - swell_) * (1.f - std::exp(-frame.dt * 6.f));
    update_drops(frame.dt, aspect, react, music);

    Ubo u{};
    u.rect[0] = float(frame.region.x());
    u.rect[1] = float(frame.region.y());
    u.rect[2] = float(frame.region.width());
    u.rect[3] = float(frame.region.height());
    u.frame[0] = aspect;
    u.frame[1] = frame.dt;
    u.frame[2] = time_;
    u.frame[3] = fresh_ ? 1.f : 0.f;
    u.paint[0] = p.paint_wetness * 2.f;
    u.paint[1] = 0.15f * std::pow(80.f, std::clamp(p.paint_follow, 0.f, 1.f));   // per second
    u.paint[2] = p.paint_coverage;
    u.paint[3] = 0.004f + 0.030f * p.paint_brush;
    u.look[0] = p.paint_edges;
    u.look[1] = p.paint_paper;
    u.look[2] = p.paint_pigment;
    u.look[3] = swell_ * react;
    u.sizes[0] = float(paint_size_.width());
    u.sizes[1] = float(paint_size_.height());
    u.sizes[2] = width_px;
    u.sizes[3] = height_px;
    u.extra[0] = p.paint_blooms;
    for (int i = 0; i < kMaxDrops; ++i) {
        const Drop& d = drops_[size_t(i)];
        u.drops[i][0] = d.x;
        u.drops[i][1] = d.y;
        u.drops[i][2] = d.radius * (1.f - std::exp(-d.age * 3.5f));
        u.drops[i][3] = d.strength * std::exp(-d.age * 1.8f);
        u.inks[i][0]  = d.ink_x;
        u.inks[i][1]  = d.ink_y;
        u.inks[i][2]  = d.coloured ? 1.f : 0.f;
    }

    auto draw = [&](QRhiTextureRenderTarget* rt, QRhiGraphicsPipeline* pipe,
                    QRhiShaderResourceBindings* srb, const QRhiViewport& vp,
                    QRhiResourceUpdateBatch* batch) {
        cb->beginPass(rt, QColor(0, 0, 0), {1.0f, 0}, batch);
        cb->setGraphicsPipeline(pipe);
        cb->setViewport(vp);
        cb->setShaderResources(srb);
        cb->draw(6);
        cb->endPass();
    };

    auto* batch = rhi_->nextResourceUpdateBatch();
    batch->updateDynamicBuffer(ubo_, 0, sizeof(Ubo), &u);
    const QRhiViewport paint_vp(0.f, 0.f, u.sizes[0], u.sizes[1]);
    draw(seed_.rt, seed_pipe_, seed_srb_, paint_vp, batch);
    if (frame.dt > 0.f || fresh_) {
        draw(paint_[1 - current_].rt, flow_pipe_, flow_srb_[current_], paint_vp, nullptr);
        current_ = 1 - current_;
        fresh_   = false;
    }
    draw(out_rt_, paper_pipe_, paper_srb_[current_],
         {float(frame.region.x()) * w, float(frame.region.y()) * h, width_px, height_px}, nullptr);
}

} // namespace kaos::reactor
