#pragma once

#include "kaos/reactor/scene_3d.h"
#include "kaos/reactor/splat_cloud.h"
#include "kaos/reactor/splat_params.h"

#include <QMatrix4x4>
#include <QSize>

#include <memory>
#include <vector>

class QRhi;
class QRhiBuffer;
class QRhiCommandBuffer;
class QRhiComputePipeline;
class QRhiGraphicsPipeline;
class QRhiRenderPassDescriptor;
class QRhiResourceUpdateBatch;
class QRhiShaderResourceBindings;

namespace kaos::reactor {

// Draws 3D Gaussian splat scenes (Kerbl et al. 2023) into the 3D scene pass.
//
// Every frame a compute pass projects each Gaussian to a screen-space ellipse (EWA,
// Zwicker et al. 2001) and evaluates its spherical-harmonic colour, a GPU radix sort
// orders them by depth, and they are drawn back to front as instanced quads with
// "over" blending. They are depth tested against the meshes already in the pass but
// do not write depth, except in draw_depth(), which marks their mostly opaque parts
// so that particles drawn afterwards are hidden behind them.
class GaussianSplats {
public:
    struct Audio {
        float loudness{0.f};
        float swell{0.f};
        float colour{0.f};        // turns the colours
        float pulse{0.f};         // short envelope, 1 at a hit
        float scatter{0.f};       // longer envelope for the scatter
        const std::vector<float>* fft{nullptr};   // spectrum normalized to its peak
    };

    void add(int object_id, std::shared_ptr<const SplatCloud> cloud);
    void remove(int object_id);
    void clear();
    bool contains(int object_id) const;
    void set_transform(int object_id, const Transform3D& t);
    void set_visible(int object_id, bool visible);
    void set_params(int object_id, const SplatEffectParams& params);
    void set_audio(const Audio& audio);

    bool active() const;   // something to draw
    // Distance from `eye` beyond which no visible Gaussian lies.
    float far_distance(const QVector3D& eye) const;

    // Projection and sort; call outside any pass, before the scene pass begins.
    void prepare(QRhi* rhi, QRhiCommandBuffer* cb, QRhiRenderPassDescriptor* rp,
                 const QMatrix4x4& view, const QMatrix4x4& proj, QSize size,
                 float near_plane, float far_plane);
    // Inside the scene pass (the one `rp` describes), after the meshes.
    void draw(QRhiCommandBuffer* cb, QSize size);
    void draw_depth(QRhiCommandBuffer* cb, QSize size);

    void release_graphics();   // the render pass descriptor is going away
    void release();            // all GPU resources; the clouds stay for re-upload

private:
    static constexpr int kPasses     = 6;     // 24-bit keys, 4 bits per pass
    static constexpr int kGroup      = 256;   // threads per workgroup
    static constexpr int kSortBlock  = 256 * 8;
    static constexpr int kBands      = 32;
    static constexpr int kGroupsRow  = 4096;  // workgroups per row of a 2D dispatch

    struct alignas(16) PreprocessUbo {   // mirrors splat_common.glsl
        float    model[16];
        float    view[16];
        float    proj[16];
        float    cam_obj[4];
        float    viewport[4];
        float    react0[4];
        float    react1[4];
        float    bands[kBands];
        uint32_t counts[4];
    };
    static_assert(sizeof(PreprocessUbo) == 400);

    struct alignas(16) SortUbo {
        uint32_t count, shift, blocks, pad;
    };

    struct Object {
        int                               id{-1};
        std::shared_ptr<const SplatCloud> cloud;
        Transform3D                       transform{};
        SplatEffectParams                 fx{};
        bool                              visible{true};
        bool                              prepared{false};   // sorted this frame

        QRhiBuffer* geom{nullptr};
        QRhiBuffer* sh{nullptr};
        QRhiBuffer* projected{nullptr};
        QRhiBuffer* keys[2]{};
        QRhiBuffer* vals[2]{};
        QRhiBuffer* hist{nullptr};
        QRhiBuffer* pre_ubo{nullptr};
        QRhiBuffer* sort_ubo[kPasses]{};

        QRhiShaderResourceBindings* pre_srb{nullptr};
        QRhiShaderResourceBindings* hist_srb[kPasses]{};
        QRhiShaderResourceBindings* scan_srb[kPasses]{};
        QRhiShaderResourceBindings* scatter_srb[kPasses]{};
        QRhiShaderResourceBindings* draw_srb{nullptr};
    };

    void create_object(Object& o, QRhiResourceUpdateBatch* batch);
    void release_object(Object& o);
    void create_pipelines(const Object& o, QRhiRenderPassDescriptor* rp);
    void release_pipelines();
    QMatrix4x4 model_matrix(const Object& o) const;
    void draw_with(QRhiCommandBuffer* cb, QSize size, QRhiGraphicsPipeline* pipe);

    QRhi*                     rhi_{nullptr};
    QRhiRenderPassDescriptor* rp_{nullptr};
    std::vector<Object>       objects_;
    Audio                     audio_{};
    float                     bands_[kBands]{};

    int                   layout_id_{-1};   // object whose bindings the pipelines were made with
    QRhiComputePipeline*  pre_pipe_{nullptr};
    QRhiComputePipeline*  hist_pipe_{nullptr};
    QRhiComputePipeline*  scan_pipe_{nullptr};
    QRhiComputePipeline*  scatter_pipe_{nullptr};
    QRhiGraphicsPipeline* draw_pipe_{nullptr};
    QRhiGraphicsPipeline* depth_pipe_{nullptr};
};

} // namespace kaos::reactor
