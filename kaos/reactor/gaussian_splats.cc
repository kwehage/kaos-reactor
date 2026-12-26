#include "kaos/reactor/gaussian_splats.h"

#include <QFile>
#include <rhi/qrhi.h>
#include <rhi/qshader.h>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace kaos::reactor {

static QShader load_splat_shader(const char* name) {
    QFile file(QString(":/shaders/") + name);
    if (!file.open(QIODevice::ReadOnly))
        qFatal("Cannot open shader resource: %s", name);
    const QShader shader = QShader::fromSerialized(file.readAll());
    if (!shader.isValid())
        qFatal("Invalid shader resource: %s", name);
    return shader;
}

template <class T> static void drop(T*& p) { delete p; p = nullptr; }

static void copy_matrix(float* dst, const QMatrix4x4& m) {
    const float* d = m.constData();
    std::copy(d, d + 16, dst);
}

// ── Scene bookkeeping ────────────────────────────────────────────────────────

void GaussianSplats::add(int object_id, std::shared_ptr<const SplatCloud> cloud) {
    remove(object_id);
    if (!cloud || cloud->empty()) return;
    Object o;
    o.id    = object_id;
    o.cloud = std::move(cloud);
    objects_.push_back(std::move(o));
}

void GaussianSplats::remove(int object_id) {
    for (auto it = objects_.begin(); it != objects_.end(); ++it) {
        if (it->id != object_id) continue;
        if (layout_id_ == object_id) release_pipelines();
        release_object(*it);
        objects_.erase(it);
        return;
    }
}

void GaussianSplats::clear() {
    release_pipelines();
    for (Object& o : objects_) release_object(o);
    objects_.clear();
}

bool GaussianSplats::contains(int object_id) const {
    return std::any_of(objects_.begin(), objects_.end(),
                       [object_id](const Object& o) { return o.id == object_id; });
}

void GaussianSplats::set_transform(int object_id, const Transform3D& t) {
    for (Object& o : objects_)
        if (o.id == object_id) o.transform = t;
}

void GaussianSplats::set_visible(int object_id, bool visible) {
    for (Object& o : objects_)
        if (o.id == object_id) o.visible = visible;
}

void GaussianSplats::set_params(int object_id, const SplatEffectParams& params) {
    for (Object& o : objects_)
        if (o.id == object_id) o.fx = params;
}

void GaussianSplats::set_audio(const Audio& audio) {
    audio_ = audio;
    // 32 log-spaced bands over the spectrum; each falls back slowly so the motion is smooth.
    const int bins = audio.fft ? int(audio.fft->size()) : 0;
    for (int b = 0; b < kBands; ++b) {
        float v = 0.f;
        if (bins > 1) {
            const float lo_f = std::pow(float(bins), float(b) / kBands);
            const float hi_f = std::pow(float(bins), float(b + 1) / kBands);
            const int lo = std::clamp(int(lo_f), 1, bins - 1);
            const int hi = std::clamp(int(std::ceil(hi_f)), lo + 1, bins);
            for (int i = lo; i < hi; ++i) v = std::max(v, (*audio.fft)[size_t(i)]);
        }
        bands_[b] = std::max(std::clamp(v, 0.f, 1.f), bands_[b] * 0.85f);
    }
}

bool GaussianSplats::active() const {
    return std::any_of(objects_.begin(), objects_.end(),
                       [](const Object& o) { return o.visible && o.cloud; });
}

QMatrix4x4 GaussianSplats::model_matrix(const Object& o) const {
    // Same order as the meshes (PreviewWidget::upload_mesh_ubos).
    QMatrix4x4 m;
    m.translate(o.transform.position);
    m.rotate(o.transform.yaw,   0.f, 1.f, 0.f);
    m.rotate(o.transform.pitch, 1.f, 0.f, 0.f);
    m.rotate(o.transform.roll,  0.f, 0.f, 1.f);
    m.scale(o.transform.scale);
    return m;
}

float GaussianSplats::far_distance(const QVector3D& eye) const {
    float far_d = 0.f;
    for (const Object& o : objects_) {
        if (!o.visible || !o.cloud) continue;
        const QVector3D c = model_matrix(o).map(o.cloud->center);
        // Scattered Gaussians fly up to ~0.35 extent beyond their place.
        const float r = (o.cloud->radius + 0.5f * o.cloud->extent) * o.transform.scale;
        far_d = std::max(far_d, (c - eye).length() + r);
    }
    return far_d;
}

// ── GPU resources ────────────────────────────────────────────────────────────

void GaussianSplats::create_object(Object& o, QRhiResourceUpdateBatch* batch) {
    const SplatCloud& c = *o.cloud;
    const quint32 n = quint32(c.count);
    auto storage = [this](QRhiBuffer::Type type, quint32 bytes) {
        QRhiBuffer* b = rhi_->newBuffer(type, QRhiBuffer::StorageBuffer, std::max(bytes, 16u));
        b->create();
        return b;
    };
    o.geom      = storage(QRhiBuffer::Immutable, n * SplatCloud::kGeomWords * 4u);
    o.sh        = storage(QRhiBuffer::Immutable, n * quint32(c.sh_words) * 4u);
    o.projected = storage(QRhiBuffer::Static, n * 32u);
    for (int i = 0; i < 2; ++i) {
        o.keys[i] = storage(QRhiBuffer::Static, n * 4u);
        o.vals[i] = storage(QRhiBuffer::Static, n * 4u);
    }
    const quint32 blocks = (n + kSortBlock - 1) / kSortBlock;
    o.hist = storage(QRhiBuffer::Static, blocks * 16u * 4u);
    batch->uploadStaticBuffer(o.geom, c.geom.data());
    batch->uploadStaticBuffer(o.sh, c.sh.data());

    o.pre_ubo = rhi_->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer,
                                sizeof(PreprocessUbo));
    o.pre_ubo->create();
    for (int p = 0; p < kPasses; ++p) {
        o.sort_ubo[p] = rhi_->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer,
                                        sizeof(SortUbo));
        o.sort_ubo[p]->create();
        const SortUbo su{n, uint32_t(4 * p), blocks, 0u};
        batch->updateDynamicBuffer(o.sort_ubo[p], 0, sizeof(SortUbo), &su);
    }

    using B = QRhiShaderResourceBinding;
    const auto cs = B::ComputeStage;
    o.pre_srb = rhi_->newShaderResourceBindings();
    o.pre_srb->setBindings({
        B::uniformBuffer(0, cs, o.pre_ubo),
        B::bufferLoad(1, cs, o.geom),
        B::bufferLoad(2, cs, o.sh),
        B::bufferStore(3, cs, o.projected),
        B::bufferStore(4, cs, o.keys[0]),
        B::bufferStore(5, cs, o.vals[0]),
    });
    o.pre_srb->create();
    for (int p = 0; p < kPasses; ++p) {
        const int in = p & 1, out = in ^ 1;
        o.hist_srb[p] = rhi_->newShaderResourceBindings();
        o.hist_srb[p]->setBindings({
            B::uniformBuffer(0, cs, o.sort_ubo[p]),
            B::bufferLoad(1, cs, o.keys[in]),
            B::bufferStore(2, cs, o.hist),
        });
        o.hist_srb[p]->create();
        o.scan_srb[p] = rhi_->newShaderResourceBindings();
        o.scan_srb[p]->setBindings({
            B::uniformBuffer(0, cs, o.sort_ubo[p]),
            B::bufferLoadStore(1, cs, o.hist),
        });
        o.scan_srb[p]->create();
        o.scatter_srb[p] = rhi_->newShaderResourceBindings();
        o.scatter_srb[p]->setBindings({
            B::uniformBuffer(0, cs, o.sort_ubo[p]),
            B::bufferLoad(1, cs, o.keys[in]),
            B::bufferLoad(2, cs, o.vals[in]),
            B::bufferStore(3, cs, o.keys[out]),
            B::bufferStore(4, cs, o.vals[out]),
            B::bufferLoad(5, cs, o.hist),
        });
        o.scatter_srb[p]->create();
    }
    // kPasses is even, so the sorted order ends up back in vals[0].
    static_assert(kPasses % 2 == 0);
    o.draw_srb = rhi_->newShaderResourceBindings();
    o.draw_srb->setBindings({
        B::bufferLoad(0, B::VertexStage, o.projected),
        B::bufferLoad(1, B::VertexStage, o.vals[0]),
    });
    o.draw_srb->create();
}

void GaussianSplats::release_object(Object& o) {
    drop(o.pre_srb);
    drop(o.draw_srb);
    for (int p = 0; p < kPasses; ++p) {
        drop(o.hist_srb[p]);
        drop(o.scan_srb[p]);
        drop(o.scatter_srb[p]);
        drop(o.sort_ubo[p]);
    }
    drop(o.pre_ubo);
    drop(o.geom);
    drop(o.sh);
    drop(o.projected);
    for (int i = 0; i < 2; ++i) { drop(o.keys[i]); drop(o.vals[i]); }
    drop(o.hist);
    o.prepared = false;
}

void GaussianSplats::create_pipelines(const Object& o, QRhiRenderPassDescriptor* rp) {
    auto compute = [this](const char* shader, QRhiShaderResourceBindings* srb) {
        QRhiComputePipeline* p = rhi_->newComputePipeline();
        p->setShaderStage({QRhiShaderStage::Compute, load_splat_shader(shader)});
        p->setShaderResourceBindings(srb);
        p->create();
        return p;
    };
    if (!pre_pipe_) {
        pre_pipe_     = compute("splat_preprocess.comp.qsb",   o.pre_srb);
        hist_pipe_    = compute("splat_sort_hist.comp.qsb",    o.hist_srb[0]);
        scan_pipe_    = compute("splat_sort_scan.comp.qsb",    o.scan_srb[0]);
        scatter_pipe_ = compute("splat_sort_scatter.comp.qsb", o.scatter_srb[0]);
        layout_id_    = o.id;
    }
    if (!draw_pipe_ || rp_ != rp) {
        drop(draw_pipe_);
        drop(depth_pipe_);
        rp_ = rp;
        auto graphics = [&](const char* frag, bool color, bool depth_write) {
            QRhiGraphicsPipeline* p = rhi_->newGraphicsPipeline();
            p->setShaderStages({
                {QRhiShaderStage::Vertex,   load_splat_shader("splat.vert.qsb")},
                {QRhiShaderStage::Fragment, load_splat_shader(frag)},
            });
            p->setVertexInputLayout({});
            p->setShaderResourceBindings(o.draw_srb);
            p->setRenderPassDescriptor(rp);
            p->setTopology(QRhiGraphicsPipeline::TriangleStrip);
            p->setCullMode(QRhiGraphicsPipeline::None);
            p->setDepthTest(true);
            p->setDepthWrite(depth_write);
            p->setDepthOp(QRhiGraphicsPipeline::LessOrEqual);
            QRhiGraphicsPipeline::TargetBlend blend;
            if (color) {
                blend.enable   = true;
                blend.srcColor = QRhiGraphicsPipeline::SrcAlpha;
                blend.dstColor = QRhiGraphicsPipeline::OneMinusSrcAlpha;
                blend.srcAlpha = QRhiGraphicsPipeline::One;
                blend.dstAlpha = QRhiGraphicsPipeline::OneMinusSrcAlpha;
            } else {
                blend.colorWrite = {};
            }
            p->setTargetBlends({blend});
            p->create();
            return p;
        };
        draw_pipe_  = graphics("splat.frag.qsb", true, false);
        depth_pipe_ = graphics("splat_depth.frag.qsb", false, true);
    }
}

void GaussianSplats::release_pipelines() {
    drop(pre_pipe_);
    drop(hist_pipe_);
    drop(scan_pipe_);
    drop(scatter_pipe_);
    release_graphics();
    layout_id_ = -1;
}

void GaussianSplats::release_graphics() {
    drop(draw_pipe_);
    drop(depth_pipe_);
    rp_ = nullptr;
}

void GaussianSplats::release() {
    release_pipelines();
    for (Object& o : objects_) release_object(o);
    rhi_ = nullptr;
}

// ── Per frame ────────────────────────────────────────────────────────────────

void GaussianSplats::prepare(QRhi* rhi, QRhiCommandBuffer* cb, QRhiRenderPassDescriptor* rp,
                             const QMatrix4x4& view, const QMatrix4x4& proj, QSize size,
                             float near_plane, float far_plane) {
    for (Object& o : objects_) o.prepared = false;
    if (!active() || !rhi->isFeatureSupported(QRhi::Compute)) return;
    if (rhi_ != rhi) {
        release();
        rhi_ = rhi;
    }

    QRhiResourceUpdateBatch* batch = rhi_->nextResourceUpdateBatch();
    for (Object& o : objects_)
        if (o.visible && !o.geom) create_object(o, batch);
    for (const Object& o : objects_)
        if (o.visible && o.geom) { create_pipelines(o, rp); break; }

    const QVector3D eye = view.inverted().map(QVector3D(0.f, 0.f, 0.f));
    const float pi = std::numbers::pi_v<float>;
    for (Object& o : objects_) {
        if (!o.visible || !o.geom) continue;
        const SplatCloud& c = *o.cloud;
        const QMatrix4x4 model = model_matrix(o);
        PreprocessUbo ubo{};
        copy_matrix(ubo.model, model);
        copy_matrix(ubo.view, view);
        copy_matrix(ubo.proj, proj);
        const QVector3D cam = model.inverted().map(eye);
        ubo.cam_obj[0] = cam.x(); ubo.cam_obj[1] = cam.y(); ubo.cam_obj[2] = cam.z();
        ubo.viewport[0] = float(size.width());
        ubo.viewport[1] = float(size.height());
        ubo.viewport[2] = near_plane;
        ubo.viewport[3] = far_plane;

        const SplatEffectParams& fx = o.fx;
        const float loud = std::clamp(0.2f + 1.2f * audio_.rms, 0.f, 1.2f);
        ubo.react0[0] = 1.f + fx.scale_pulse * (0.35f * audio_.bass + 0.5f * audio_.beat_env);
        ubo.react0[1] = fx.opacity * (1.f + fx.opacity_react * (loud - 1.f));
        ubo.react0[2] = fx.breathing;
        ubo.react0[3] = fx.scatter * audio_.scatter_env;
        ubo.react1[0] = fx.color_shift * (audio_.centroid - 0.3f) * pi;
        ubo.react1[1] = 1.f + fx.color_shift * 0.6f * audio_.beat_env;
        ubo.react1[2] = c.extent;
        std::copy(bands_, bands_ + kBands, ubo.bands);

        const uint32_t groups = uint32_t((c.count + kGroup - 1) / kGroup);
        ubo.counts[0] = uint32_t(c.count);
        ubo.counts[1] = uint32_t(c.sh_words);
        ubo.counts[2] = uint32_t(c.sh_coeffs);
        ubo.counts[3] = std::min<uint32_t>(groups, kGroupsRow);
        batch->updateDynamicBuffer(o.pre_ubo, 0, sizeof(PreprocessUbo), &ubo);
    }

    cb->beginComputePass(batch);
    for (Object& o : objects_) {
        if (!o.visible || !o.geom) continue;
        const int n      = o.cloud->count;
        const int groups = (n + kGroup - 1) / kGroup;
        const int gx     = std::min(groups, kGroupsRow);
        const int gy     = (groups + gx - 1) / gx;
        const int blocks = (n + kSortBlock - 1) / kSortBlock;
        cb->setComputePipeline(pre_pipe_);
        cb->setShaderResources(o.pre_srb);
        cb->dispatch(gx, gy, 1);
        for (int p = 0; p < kPasses; ++p) {
            cb->setComputePipeline(hist_pipe_);
            cb->setShaderResources(o.hist_srb[p]);
            cb->dispatch(blocks, 1, 1);
            cb->setComputePipeline(scan_pipe_);
            cb->setShaderResources(o.scan_srb[p]);
            cb->dispatch(1, 1, 1);
            cb->setComputePipeline(scatter_pipe_);
            cb->setShaderResources(o.scatter_srb[p]);
            cb->dispatch(blocks, 1, 1);
        }
        o.prepared = true;
    }
    cb->endComputePass();
}

void GaussianSplats::draw_with(QRhiCommandBuffer* cb, QSize size, QRhiGraphicsPipeline* pipe) {
    if (!pipe) return;
    bool bound = false;
    for (const Object& o : objects_) {
        if (!o.prepared) continue;
        if (!bound) {
            cb->setGraphicsPipeline(pipe);
            cb->setViewport({0.f, 0.f, float(size.width()), float(size.height())});
            bound = true;
        }
        cb->setShaderResources(o.draw_srb);
        cb->draw(4, quint32(o.cloud->count));
    }
}

void GaussianSplats::draw(QRhiCommandBuffer* cb, QSize size) {
    draw_with(cb, size, draw_pipe_);
}

void GaussianSplats::draw_depth(QRhiCommandBuffer* cb, QSize size) {
    draw_with(cb, size, depth_pipe_);
}

} // namespace kaos::reactor
