#include "kaos/reactor/stained_glass.h"

#include <QFile>
#include <rhi/qrhi.h>
#include <rhi/qshader.h>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

namespace kaos::reactor {

namespace {

QShader load(const char* name) {
    QFile file(QString(":/shaders/") + name);
    if (!file.open(QIODevice::ReadOnly))
        qFatal("Cannot open shader resource: %s", name);
    return QShader::fromSerialized(file.readAll());
}

template <class T> void drop(T*& p) { delete p; p = nullptr; }

constexpr float kDomainHeight = 1.24f;   // smoke extends past the frame so its edges don't show
constexpr float kDomainDepth  = 0.85f;
constexpr float kCameraZ      = 1.6f;
constexpr float kWarmupStep   = 1.f / 30.f;
constexpr int   kWarmupReps   = 11;      // × kSlots steps ≈ 6 s, enough to fill the frame

float rad(float deg) { return deg * std::numbers::pi_v<float> / 180.f; }

} // namespace

void StainedGlass::release_frame_resources() {
    drop(glass_pipe_); drop(rays_pipe_); drop(comp_pipe_);
    drop(glass_srb_);  drop(rays_srb_);  drop(comp_srb_);  drop(out_bindings_);
    drop(glass_rt_);   drop(rays_rt_);   drop(out_rt_);
    drop(glass_rp_);   drop(rays_rp_);   drop(out_rp_);
    drop(glass_tex_);  drop(rays_tex_);  drop(out_tex_);
    drop(draw_ubo_);
    scene_ = nullptr;
    size_  = {};
}

void StainedGlass::release_smoke() {
    for (int i = 0; i < kPassCount; ++i) { drop(pipe_[i]); drop(srb_[i]); }
    for (auto*& t : vel_) drop(t);
    for (auto*& t : prs_) drop(t);
    for (auto*& t : den_) drop(t);
    drop(curl_); drop(shadow_); drop(sim_ubo_);
    sim_detail_  = -1;
    needs_reset_ = true;
}

void StainedGlass::release() {
    release_frame_resources();
    release_smoke();
    drop(linear_); drop(mip_); drop(nearest_);
    rhi_ = nullptr;
}

void StainedGlass::init_smoke(float aspect, int detail) {
    // The rays' bindings reference the smoke textures.
    release_frame_resources();
    release_smoke();
    sim_aspect_ = aspect;
    sim_detail_ = detail;

    static constexpr int kRows[3] = {36, 52, 72};
    const float want[3] = {aspect + 0.24f, kDomainHeight, kDomainDepth};
    vdim_[1] = kRows[std::clamp(detail, 0, 2)];
    cell_    = kDomainHeight / float(vdim_[1]);
    vdim_[0] = std::clamp(int(std::ceil(want[0] / cell_)), 8, 256);
    vdim_[2] = std::max(8, int(std::ceil(want[2] / cell_)));
    for (int i = 0; i < 3; ++i) {
        ddim_[i]     = vdim_[i] * 2;
        dom_size_[i] = float(vdim_[i]) * cell_;
    }
    dom_min_[0] = -0.5f * dom_size_[0];
    dom_min_[1] = -0.5f * dom_size_[1];
    dom_min_[2] = 0.f;

    auto volume = [&](QRhiTexture::Format f, const int d[3]) {
        auto* t = rhi_->newTexture(f, d[0], d[1], d[2], 1,
                                   QRhiTexture::ThreeDimensional | QRhiTexture::UsedWithLoadStore);
        t->create();
        return t;
    };
    for (auto*& t : vel_) t = volume(QRhiTexture::RGBA16F, vdim_);
    for (auto*& t : prs_) t = volume(QRhiTexture::RGBA32F, vdim_);
    for (auto*& t : den_) t = volume(QRhiTexture::RGBA16F, ddim_);
    curl_   = volume(QRhiTexture::RGBA16F, vdim_);
    shadow_ = volume(QRhiTexture::RGBA16F, vdim_);

    slot_stride_ = rhi_->ubufAligned(sizeof(Ubo));
    sim_ubo_ = rhi_->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer,
                               slot_stride_ * (kSlots + 1));
    sim_ubo_->create();

    using B = QRhiShaderResourceBinding;
    const auto CS  = B::ComputeStage;
    const auto ubo = B::uniformBufferWithDynamicOffset(0, CS, sim_ubo_, sizeof(Ubo));
    auto tex = [&](int b, QRhiTexture* t, QRhiSampler* s) { return B::sampledTexture(b, CS, t, s); };
    auto out = [&](int b, QRhiTexture* t) { return B::imageStore(b, CS, t, 0); };

    auto pass = [&](Pass id, const char* shader, std::initializer_list<B> bindings) {
        srb_[id] = rhi_->newShaderResourceBindings();
        srb_[id]->setBindings(bindings);
        srb_[id]->create();
        pipe_[id] = rhi_->newComputePipeline();
        pipe_[id]->setShaderStage({QRhiShaderStage::Compute, load(shader)});
        pipe_[id]->setShaderResourceBindings(srb_[id]);
        pipe_[id]->create();
    };
    pass(kCurl,       "smoke_curl.comp.qsb",       {ubo, tex(1, vel_[0], linear_), out(2, curl_)});
    pass(kForce,      "smoke_force.comp.qsb",      {ubo, tex(1, vel_[0], linear_), tex(2, curl_, linear_),
                                                    tex(3, den_[0], linear_), out(4, vel_[1])});
    pass(kDivergence, "smoke_divergence.comp.qsb", {ubo, tex(1, vel_[1], linear_), out(2, prs_[0])});
    pass(kJacobiA,    "smoke_jacobi.comp.qsb",     {B::imageLoad(0, CS, prs_[0], 0), out(1, prs_[1])});
    pass(kJacobiB,    "smoke_jacobi.comp.qsb",     {B::imageLoad(0, CS, prs_[1], 0), out(1, prs_[0])});
    pass(kProject,    "smoke_project.comp.qsb",    {ubo, tex(1, vel_[1], linear_), tex(2, prs_[0], nearest_),
                                                    out(3, vel_[0])});
    pass(kAdvect,     "smoke_advect.comp.qsb",     {ubo, tex(1, den_[0], linear_), tex(2, vel_[0], linear_),
                                                    out(3, den_[1])});
    pass(kCorrect,    "smoke_correct.comp.qsb",    {ubo, tex(1, den_[0], linear_), tex(2, den_[1], linear_),
                                                    tex(3, vel_[0], linear_), out(4, den_[2])});
    pass(kEmit,       "smoke_emit.comp.qsb",       {ubo, tex(1, den_[2], linear_), out(2, den_[0])});
    pass(kShadow,     "smoke_shadow.comp.qsb",     {ubo, tex(1, den_[0], linear_), out(2, shadow_)});
}

void StainedGlass::init_frame(const Frame& frame) {
    release_frame_resources();
    scene_ = frame.scene;
    size_  = frame.size;

    draw_ubo_ = rhi_->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, sizeof(Ubo));
    draw_ubo_->create();

    glass_size_ = QSize(std::max(16, int(kGlassHeight * sim_aspect_)), kGlassHeight);
    glass_tex_ = rhi_->newTexture(QRhiTexture::RGBA16F, glass_size_, 1,
                                  QRhiTexture::RenderTarget | QRhiTexture::MipMapped |
                                  QRhiTexture::UsedWithGenerateMips);
    rays_tex_  = rhi_->newTexture(QRhiTexture::RGBA16F,
                                  QSize((size_.width() + 1) / 2, (size_.height() + 1) / 2), 1,
                                  QRhiTexture::RenderTarget);
    out_tex_   = rhi_->newTexture(QRhiTexture::RGBA8, size_, 1,
                                  QRhiTexture::RenderTarget | QRhiTexture::UsedAsTransferSource);

    auto target = [&](QRhiTexture* t, QRhiTextureRenderTarget*& rt, QRhiRenderPassDescriptor*& rp) {
        t->create();
        rt = rhi_->newTextureRenderTarget({QRhiColorAttachment(t)});
        rp = rt->newCompatibleRenderPassDescriptor();
        rt->setRenderPassDescriptor(rp);
        rt->create();
    };
    target(glass_tex_, glass_rt_, glass_rp_);
    target(rays_tex_,  rays_rt_,  rays_rp_);
    target(out_tex_,   out_rt_,   out_rp_);

    using B = QRhiShaderResourceBinding;
    const auto FS  = B::FragmentStage;
    const auto ubo = B::uniformBuffer(0, FS, draw_ubo_);
    auto srb = [&](std::initializer_list<B> b) {
        auto* s = rhi_->newShaderResourceBindings();
        s->setBindings(b);
        s->create();
        return s;
    };
    glass_srb_ = srb({ubo, B::sampledTexture(1, FS, scene_, linear_)});
    rays_srb_  = srb({ubo, B::sampledTexture(1, FS, glass_tex_, mip_),
                      B::sampledTexture(2, FS, den_[0], linear_),
                      B::sampledTexture(3, FS, shadow_, linear_)});
    comp_srb_  = srb({ubo, B::sampledTexture(1, FS, scene_, linear_),
                      B::sampledTexture(2, FS, rays_tex_, linear_),
                      B::sampledTexture(3, FS, glass_tex_, mip_)});
    out_bindings_ = srb({B::sampledTexture(0, FS, out_tex_, linear_),
                         B::sampledTexture(1, FS, out_tex_, linear_)});

    auto pipe = [&](const char* frag, QRhiShaderResourceBindings* s, QRhiRenderPassDescriptor* rp) {
        auto* p = rhi_->newGraphicsPipeline();
        p->setShaderStages({{QRhiShaderStage::Vertex, load("image.vert.qsb")},
                            {QRhiShaderStage::Fragment, load(frag)}});
        p->setVertexInputLayout({});
        p->setShaderResourceBindings(s);
        p->setRenderPassDescriptor(rp);
        p->create();
        return p;
    };
    glass_pipe_ = pipe("glass_transmit.frag.qsb",  glass_srb_, glass_rp_);
    rays_pipe_  = pipe("glass_rays.frag.qsb",      rays_srb_,  rays_rp_);
    comp_pipe_  = pipe("glass_composite.frag.qsb", comp_srb_,  out_rp_);
}

// Each stage gets its own compute pass: a texture written by one stage is sampled
// by the next, and QRhi only transitions textures between passes.
void StainedGlass::run(QRhiCommandBuffer* cb, QRhiComputePipeline* pipe,
                       QRhiShaderResourceBindings* srb, const int d[3], int slot) {
    cb->beginComputePass();
    cb->setComputePipeline(pipe);
    const QRhiCommandBuffer::DynamicOffset offset{0, quint32(slot * slot_stride_)};
    cb->setShaderResources(srb, 1, &offset);
    cb->dispatch((d[0] + 3) / 4, (d[1] + 3) / 4, (d[2] + 3) / 4);
    cb->endComputePass();
}

void StainedGlass::simulate(QRhiCommandBuffer* cb, int slot) {
    auto stage = [&](Pass p, const int d[3]) { run(cb, pipe_[p], srb_[p], d, slot); };
    stage(kCurl, vdim_);
    stage(kForce, vdim_);
    stage(kDivergence, vdim_);

    cb->beginComputePass();
    for (int i = 0; i < kJacobiIters; ++i) {
        const Pass p = i % 2 ? kJacobiB : kJacobiA;
        cb->setComputePipeline(pipe_[p]);
        cb->setShaderResources(srb_[p]);
        cb->dispatch((vdim_[0] + 3) / 4, (vdim_[1] + 3) / 4, (vdim_[2] + 3) / 4);
    }
    cb->endComputePass();

    stage(kProject, vdim_);
    stage(kAdvect, ddim_);
    stage(kCorrect, ddim_);
    stage(kEmit, ddim_);
}

void StainedGlass::render(QRhi* rhi, QRhiCommandBuffer* cb, const Frame& frame,
                          const EffectParams& p, const StainedGlassSetup& setup,
                          const Audio& audio) {
    if (rhi_ && rhi_ != rhi) release();
    rhi_ = rhi;
    if (!linear_) {
        auto sampler = [&](QRhiSampler::Filter f, QRhiSampler::Filter mip) {
            auto* s = rhi_->newSampler(f, f, mip, QRhiSampler::ClampToEdge,
                                       QRhiSampler::ClampToEdge, QRhiSampler::ClampToEdge);
            s->create();
            return s;
        };
        linear_  = sampler(QRhiSampler::Linear,  QRhiSampler::None);
        mip_     = sampler(QRhiSampler::Linear,  QRhiSampler::Linear);
        nearest_ = sampler(QRhiSampler::Nearest, QRhiSampler::None);
    }

    const float aspect = float(frame.region.width()  * frame.size.width()) /
                         float(frame.region.height() * frame.size.height());
    if (std::abs(aspect - sim_aspect_) > 0.02f || setup.detail != sim_detail_)
        init_smoke(aspect, setup.detail);
    if (scene_ != frame.scene || size_ != frame.size)
        init_frame(frame);

    // Loudness is eased so the lamp swells with the music; hits stay sharp.
    const bool  reset = std::exchange(needs_reset_, false);
    const float ease  = reset ? 1.f : 1.f - std::exp(-frame.dt / 0.07f);
    loud_    += (audio.loudness - loud_)    * ease;
    swell_   += (audio.swell    - swell_)   * ease;
    shimmer_ += (audio.shimmer  - shimmer_) * ease;
    if (reset) time_ = 0.f;

    const float lr    = p.glass_light_react;
    const float drive = 0.75f * loud_ + 0.45f * swell_ + 0.8f * audio.pulse;
    const float light = 4.0f * p.glass_light * ((1.f - lr) + lr * drive);
    const float sr    = p.glass_smoke_react;

    Ubo u{};
    std::copy_n(dom_min_, 3, u.dom_min);    u.dom_min[3]  = cell_;
    std::copy_n(dom_size_, 3, u.dom_size);
    u.phys[0] = 1.15f * std::pow(std::max(p.glass_rise, 0.f), 0.65f) * (1.f + 0.9f * sr * (loud_ - 0.3f));
    u.phys[1] = std::min(7.f * p.glass_turbulence, 6.f);   // eddies grow without bound past ~0.2/dt
    u.phys[2] = 0.45f * p.glass_turbulence * ((1.f - 0.6f * sr) + 2.f * sr * shimmer_);
    u.phys[3] = 0.35f * p.glass_wind;
    u.source[0] = 2.4f * p.glass_density * ((1.f - 0.7f * sr) + 1.8f * sr * swell_);
    u.source[1] = 0.04f + 0.9f * p.glass_fade * p.glass_fade;
    u.source[2] = 0.45f;
    u.source[3] = 2.2f * sr * audio.pulse;

    // Pan/tilt of 0 points straight out of the window at the viewer.
    const float pan  = rad(std::clamp(p.glass_pan,  -75.f, 75.f));
    const float tilt = rad(std::clamp(p.glass_tilt, -75.f, 75.f));
    const float cone = rad(p.glass_cone);
    u.light_pos[0] = p.glass_x;
    u.light_pos[1] = p.glass_y;
    u.light_pos[2] = -std::max(0.1f, p.glass_distance);
    u.light_pos[3] = float(setup.light_type);
    u.light_dir[0] = std::sin(pan) * std::cos(tilt);
    u.light_dir[1] = std::sin(tilt);
    u.light_dir[2] = std::cos(pan) * std::cos(tilt);
    u.light_dir[3] = std::cos(cone);
    u.light_col[3] = std::cos(cone * 0.6f);
    for (int i = 0; i < 3; ++i) {
        u.light_col[i] = setup.light_color[i] * light;
        u.smoke_col[i] = setup.smoke_color[i];
    }
    u.smoke_col[3] = 6.f;

    u.glass[0] = p.glass_threshold;
    u.glass[1] = 0.12f;
    u.glass[2] = p.glass_saturation;
    u.glass[3] = p.glass_backlight;
    u.view[0]  = kCameraZ;
    u.view[1]  = aspect;
    u.view[2]  = frame.y_up ? 1.f : 0.f;
    u.view[3]  = 1.1f * p.glass_haze;
    u.rect[0]  = float(frame.region.x());
    u.rect[1]  = float(frame.region.y());
    u.rect[2]  = float(frame.region.width());
    u.rect[3]  = float(frame.region.height());
    u.misc[0]  = 0.6f * p.glass_ambient;
    u.misc[1]  = 0.12f * p.glass_softness * p.glass_softness;
    u.misc[2]  = float(kGlassHeight);
    u.misc[3]  = float(frame_index_++);

    // ── Smoke ────────────────────────────────────────────────────────────────
    const int   steps = reset ? kSlots
                      : frame.dt <= 0.f ? 0
                      : std::clamp(int(std::ceil(frame.dt / 0.025f)), 1, kSlots);
    const int   reps  = reset ? kWarmupReps : 1;
    const float dt    = reset ? kWarmupStep : steps ? frame.dt / float(steps) : 0.f;

    auto* batch = rhi_->nextResourceUpdateBatch();
    const int used = std::max(1, steps);   // slot 0 also feeds the shadow pass
    for (int s = 0; s < used; ++s) {
        Ubo v = u;
        time_ += dt * float(reps);
        v.step[0] = dt;
        v.step[1] = time_;
        if (reset) v.source[3] = 0.f;
        batch->updateDynamicBuffer(sim_ubo_, s * slot_stride_, sizeof(Ubo), &v);
    }
    if (reset) {
        Ubo v = u;
        v.step[2] = 1.f;
        batch->updateDynamicBuffer(sim_ubo_, kSlots * slot_stride_, sizeof(Ubo), &v);
    }
    batch->updateDynamicBuffer(draw_ubo_, 0, sizeof(Ubo), &u);
    cb->resourceUpdate(batch);

    if (reset) simulate(cb, kSlots);   // the extra slot's flag zeroes the grids
    for (int s = 0; s < steps; ++s)
        for (int r = 0; r < reps; ++r)
            simulate(cb, s);
    run(cb, pipe_[kShadow], srb_[kShadow], vdim_, 0);

    // ── Light ────────────────────────────────────────────────────────────────
    auto draw = [&](QRhiTextureRenderTarget* rt, QRhiGraphicsPipeline* pipe,
                    QRhiShaderResourceBindings* srb) {
        const QSize sz = rt->pixelSize();
        cb->beginPass(rt, Qt::black, {1.f, 0});
        cb->setGraphicsPipeline(pipe);
        cb->setViewport({0.f, 0.f, float(sz.width()), float(sz.height())});
        cb->setShaderResources(srb);
        cb->draw(6);
        cb->endPass();
    };
    draw(glass_rt_, glass_pipe_, glass_srb_);
    auto* mips = rhi_->nextResourceUpdateBatch();
    mips->generateMips(glass_tex_);
    cb->resourceUpdate(mips);
    draw(rays_rt_, rays_pipe_, rays_srb_);
    draw(out_rt_,  comp_pipe_, comp_srb_);
}

} // namespace kaos::reactor
