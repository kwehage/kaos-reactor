#include "kaos/reactor/pixel_sort.h"

#include <QFile>
#include <rhi/qrhi.h>
#include <rhi/qshader.h>

#include <algorithm>
#include <cmath>

namespace kaos::reactor {

static constexpr int kSortWorkHeight = 1080;   // taller pictures are sorted scaled down

static QShader LoadSortShader(const char* name) {
    QFile file(QString(":/shaders/") + name);
    if (!file.open(QIODevice::ReadOnly))
        qFatal("Cannot open shader resource: %s", name);
    return QShader::fromSerialized(file.readAll());
}

template <class T> static void DropSort(T*& p) {
    delete p;
    p = nullptr;
}

void PixelSort::release_frame_resources() {
    DropSort(import_pipe_);
    DropSort(sort_pipe_);
    DropSort(out_pipe_);
    DropSort(import_srb_);
    DropSort(sort_srb_);
    DropSort(out_srb_);
    DropSort(out_bindings_);
    DropSort(src_rt_);
    DropSort(src_rp_);
    DropSort(src_tex_);
    DropSort(sorted_tex_);
    DropSort(out_rt_);
    DropSort(out_rp_);
    DropSort(out_tex_);
    DropSort(ubo_);
    size_      = {};
    work_size_ = {};
    scene_id_  = 0;
}

void PixelSort::release() {
    release_frame_resources();
    DropSort(sampler_);
    DropSort(nearest_);
    rhi_ = nullptr;
}

void PixelSort::init_frame(const Frame& frame, const QSize& work) {
    using B = QRhiShaderResourceBinding;
    const auto FS = B::FragmentStage;
    const auto CS = B::ComputeStage;

    auto pipeline = [&](const char* frag, QRhiShaderResourceBindings* srb,
                        QRhiRenderPassDescriptor* rp) {
        auto* p = rhi_->newGraphicsPipeline();
        p->setShaderStages({{QRhiShaderStage::Vertex, LoadSortShader("image.vert.qsb")},
                            {QRhiShaderStage::Fragment, LoadSortShader(frag)}});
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
        src_tex_ = rhi_->newTexture(QRhiTexture::RGBA8, work_size_, 1, QRhiTexture::RenderTarget);
        src_tex_->create();
        src_rt_ = rhi_->newTextureRenderTarget({QRhiColorAttachment(src_tex_)});
        src_rp_ = src_rt_->newCompatibleRenderPassDescriptor();
        src_rt_->setRenderPassDescriptor(src_rp_);
        src_rt_->create();
        sorted_tex_ = rhi_->newTexture(QRhiTexture::RGBA8, work_size_, 1,
                                       QRhiTexture::UsedWithLoadStore);
        sorted_tex_->create();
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

        if (compute_) {
            sort_srb_ = rhi_->newShaderResourceBindings();
            sort_srb_->setBindings({B::uniformBuffer(0, CS, ubo_),
                                    B::sampledTexture(1, CS, src_tex_, nearest_),
                                    B::imageStore(2, CS, sorted_tex_, 0)});
            sort_srb_->create();
            sort_pipe_ = rhi_->newComputePipeline();
            sort_pipe_->setShaderStage({QRhiShaderStage::Compute,
                                        LoadSortShader("pixel_sort.comp.qsb")});
            sort_pipe_->setShaderResourceBindings(sort_srb_);
            sort_pipe_->create();
        }
        out_srb_ = rhi_->newShaderResourceBindings();
        out_srb_->setBindings({B::uniformBuffer(0, FS, ubo_),
                               B::sampledTexture(1, FS, src_tex_, sampler_),
                               B::sampledTexture(2, FS, compute_ ? sorted_tex_ : src_tex_,
                                                 sampler_)});
        out_srb_->create();
        out_pipe_ = pipeline("pixel_sort_out.frag.qsb", out_srb_, out_rp_);
    }

    DropSort(import_pipe_);
    DropSort(import_srb_);
    scene_id_      = frame.scene->globalResourceId();
    background_id_ = frame.background->globalResourceId();
    import_srb_ = rhi_->newShaderResourceBindings();
    depth_id_      = frame.depth.map->globalResourceId();
    import_srb_->setBindings({B::uniformBuffer(0, FS, ubo_),
                              B::sampledTexture(1, FS, frame.scene, sampler_),
                              B::sampledTexture(2, FS, frame.background, sampler_),
                              B::sampledTexture(3, FS, frame.depth.map, sampler_)});
    import_srb_->create();
    import_pipe_ = pipeline("pixel_sort_import.frag.qsb", import_srb_, src_rp_);
}

void PixelSort::render(QRhi* rhi, QRhiCommandBuffer* cb, const Frame& frame,
                       const EffectParams& p, const Music& music) {
    if (rhi_ && rhi_ != rhi) release();
    rhi_ = rhi;
    if (!sampler_) {
        sampler_ = rhi_->newSampler(QRhiSampler::Linear, QRhiSampler::Linear, QRhiSampler::None,
                                    QRhiSampler::ClampToEdge, QRhiSampler::ClampToEdge);
        sampler_->create();
        nearest_ = rhi_->newSampler(QRhiSampler::Nearest, QRhiSampler::Nearest, QRhiSampler::None,
                                    QRhiSampler::ClampToEdge, QRhiSampler::ClampToEdge);
        nearest_->create();
        compute_ = rhi_->isFeatureSupported(QRhi::Compute);
    }

    const bool  vertical  = p.sort_direction > 0.5f;
    const float w = float(frame.size.width()), h = float(frame.size.height());
    const float width_px  = float(frame.region.width()) * w;
    const float height_px = float(frame.region.height()) * h;
    // The sorted lines must fit one workgroup.
    const float along = vertical ? height_px : width_px;
    const double scale = std::min({1.0, double(kSortWorkHeight) / std::max(1.0, double(height_px)),
                                   double(kMaxLine) / std::max(1.0, double(along))});
    const QSize work(std::max(1, int(std::floor(double(width_px) * scale))),
                     std::max(1, int(std::floor(double(height_px) * scale))));
    if (size_ != frame.size || work_size_ != work || scene_id_ != frame.scene->globalResourceId() ||
        background_id_ != frame.background->globalResourceId() ||
        depth_id_ != frame.depth.map->globalResourceId())
        init_frame(frame, work);

    // The music widens the range and lengthens the runs; each Break hit breaks them anew.
    const float react = std::clamp(p.sort_react, 0.f, 1.f);
    const float push  = react * (0.6f * music.swell + 0.4f * music.pulse);
    const float lo    = std::clamp(p.sort_low - 0.3f * push, 0.f, 1.f);
    const float hi    = std::clamp(p.sort_high + 0.3f * push, 0.f, 1.f);
    const int   line  = vertical ? work_size_.height() : work_size_.width();
    const float span  = std::max(2.f, float(line) * std::clamp(p.sort_length, 0.f, 1.f)
                                          * (1.f + 1.5f * react * music.pulse));

    Ubo u{};
    u.rect[0]  = float(frame.region.x());
    u.rect[1]  = float(frame.region.y());
    u.rect[2]  = float(frame.region.width());
    u.rect[3]  = float(frame.region.height());
    u.range[0] = lo;
    u.range[1] = hi;
    u.range[2] = p.sort_key;
    // On OpenGL the work texture's first row is the bottom of the picture: flip the
    // order of a column sort so it reads the same from the top on every backend.
    const bool flip = vertical && rhi_->isYUpInNDC();
    u.range[3] = (p.sort_reverse > 0.5f) != flip ? 1.f : 0.f;
    u.lines[0] = float(line);
    u.lines[1] = float(vertical ? work_size_.width() : work_size_.height());
    u.lines[2] = vertical ? 1.f : 0.f;
    u.lines[3] = span;
    u.look[0]  = std::clamp(p.sort_amount, 0.f, 1.f);
    u.look[1]  = react > 0.f ? float(music.breaks % 65536) : 0.f;
    u.look[2]  = frame.depth.present ? 1.f : 0.f;
    std::copy_n(frame.depth.xf, 4, u.depth_xf);
    std::copy_n(frame.depth.xf2, 4, u.depth_xf2);

    auto* batch = rhi_->nextResourceUpdateBatch();
    batch->updateDynamicBuffer(ubo_, 0, sizeof(Ubo), &u);
    cb->beginPass(src_rt_, QColor(0, 0, 0), {1.0f, 0}, batch);
    cb->setGraphicsPipeline(import_pipe_);
    cb->setViewport({0.f, 0.f, float(work_size_.width()), float(work_size_.height())});
    cb->setShaderResources(import_srb_);
    cb->draw(6);
    cb->endPass();

    if (compute_ && sort_pipe_) {
        cb->beginComputePass();
        cb->setComputePipeline(sort_pipe_);
        cb->setShaderResources(sort_srb_);
        cb->dispatch(int(u.lines[1]), 1, 1);
        cb->endComputePass();
    }

    cb->beginPass(out_rt_, QColor(0, 0, 0), {1.0f, 0}, nullptr);
    cb->setGraphicsPipeline(out_pipe_);
    cb->setViewport({float(frame.region.x()) * w, float(frame.region.y()) * h, width_px, height_px});
    cb->setShaderResources(out_srb_);
    cb->draw(6);
    cb->endPass();
}

} // namespace kaos::reactor
