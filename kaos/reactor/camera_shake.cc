#include "kaos/reactor/camera_shake.h"

#include <QFile>
#include <rhi/qrhi.h>
#include <rhi/qshader.h>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace kaos::reactor {

namespace {

constexpr float kMaxOffset   = 0.08f;    // picture heights
constexpr float kMaxReadout  = 0.050f;   // seconds from the first row to the last
constexpr float kMaxExposure = 0.020f;

QShader load(const char* name) {
    QFile file(QString(":/shaders/") + name);
    if (!file.open(QIODevice::ReadOnly))
        qFatal("Cannot open shader resource: %s", name);
    return QShader::fromSerialized(file.readAll());
}

template <class T> void drop(T*& p) { delete p; p = nullptr; }

} // namespace

void CameraShake::release_frame_resources() {
    drop(pipe_);
    drop(srb_);
    drop(out_bindings_);
    drop(out_rt_);
    drop(out_rp_);
    drop(out_tex_);
    drop(ubo_);
    size_ = {};
}

void CameraShake::release() {
    release_frame_resources();
    drop(sampler_);
    rhi_ = nullptr;
}

void CameraShake::init_frame(const Frame& frame) {
    using B = QRhiShaderResourceBinding;
    const auto FS = B::FragmentStage;

    if (size_ != frame.size) {
        release_frame_resources();
        size_ = frame.size;
        ubo_ = rhi_->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, sizeof(Ubo));
        ubo_->create();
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

    drop(pipe_);
    drop(srb_);
    scene_id_      = frame.scene->globalResourceId();
    background_id_ = frame.background->globalResourceId();
    srb_ = rhi_->newShaderResourceBindings();
    srb_->setBindings({B::uniformBuffer(0, FS, ubo_),
                       B::sampledTexture(1, FS, frame.scene, sampler_),
                       B::sampledTexture(2, FS, frame.background, sampler_)});
    srb_->create();
    pipe_ = rhi_->newGraphicsPipeline();
    pipe_->setShaderStages({{QRhiShaderStage::Vertex, load("image.vert.qsb")},
                            {QRhiShaderStage::Fragment, load("camera_shake.frag.qsb")}});
    pipe_->setVertexInputLayout({});
    pipe_->setShaderResourceBindings(srb_);
    pipe_->setRenderPassDescriptor(out_rp_);
    pipe_->create();
}

void CameraShake::render(QRhi* rhi, QRhiCommandBuffer* cb, const Frame& frame,
                         const EffectParams& p, const ShakeTrack& track, double seconds) {
    if (rhi_ && rhi_ != rhi) release();
    rhi_ = rhi;
    if (!sampler_) {
        sampler_ = rhi_->newSampler(QRhiSampler::Linear, QRhiSampler::Linear, QRhiSampler::None,
                                    QRhiSampler::ClampToEdge, QRhiSampler::ClampToEdge);
        sampler_->create();
    }
    if (size_ != frame.size || scene_id_ != frame.scene->globalResourceId() ||
        background_id_ != frame.background->globalResourceId())
        init_frame(frame);

    const float width_px  = float(frame.region.width())  * float(frame.size.width());
    const float height_px = float(frame.region.height()) * float(frame.size.height());
    const float readout   = kMaxReadout  * std::clamp(p.shake_ripple, 0.f, 1.f);
    const float exposure  = kMaxExposure * std::clamp(p.shake_blur, 0.f, 1.f);
    const float span      = std::max(readout + exposure, 1e-4f);
    const float amount    = kMaxOffset * p.shake_intensity;
    const float angle     = p.shake_angle * std::numbers::pi_v<float> / 180.f;
    const float ax = std::cos(angle) * amount, ay = std::sin(angle) * amount;

    Ubo u{};
    u.rect[0] = float(frame.region.x());
    u.rect[1] = float(frame.region.y());
    u.rect[2] = float(frame.region.width());
    u.rect[3] = float(frame.region.height());

    std::array<float, kPathPoints> travel{};   // pixels travelled since the first point
    float px = 0.f, py = 0.f;
    for (int i = 0; i < kPathPoints; ++i) {
        const double t = seconds + double(span) * i / (kPathPoints - 1);
        const auto   o = track.at(t, std::clamp(p.shake_resonance, 0.f, 1.f));
        const float  x = o[0] * ax - o[1] * ay;   // picture heights, y down
        const float  y = o[0] * ay + o[1] * ax;
        if (i) travel[i] = travel[i - 1] + std::hypot(x - px, y - py) * height_px;
        px = x;
        py = y;
        u.path[i][0] = x * height_px / width_px;
        u.path[i][1] = y;
    }

    const float window = exposure / span * (kPathPoints - 1);
    float longest = 0.f;
    for (int i = 0; i < kPathPoints; ++i) {
        const int end = std::min(kPathPoints - 1, i + int(std::ceil(window)));
        longest = std::max(longest, travel[end] - travel[i]);
    }
    u.timing[0] = readout / span * (kPathPoints - 1);
    u.timing[1] = window;
    u.timing[2] = std::clamp(std::ceil(longest / 1.5f), 1.f, float(kMaxTaps));
    u.timing[3] = frame.y_up ? 1.f : 0.f;

    auto* batch = rhi_->nextResourceUpdateBatch();
    batch->updateDynamicBuffer(ubo_, 0, sizeof(Ubo), &u);
    cb->beginPass(out_rt_, QColor(0, 0, 0), {1.0f, 0}, batch);
    cb->setGraphicsPipeline(pipe_);
    const float w = float(size_.width()), h = float(size_.height());
    cb->setViewport({float(frame.region.x()) * w, float(frame.region.y()) * h, width_px, height_px});
    cb->setShaderResources(srb_);
    cb->draw(6);
    cb->endPass();
}

} // namespace kaos::reactor
