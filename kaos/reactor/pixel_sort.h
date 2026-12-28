#pragma once

#include "kaos/reactor/depth_input.h"
#include "kaos/reactor/effect_params.h"

#include <QRectF>
#include <QSize>

class QRhi;
class QRhiBuffer;
class QRhiCommandBuffer;
class QRhiComputePipeline;
class QRhiGraphicsPipeline;
class QRhiRenderPassDescriptor;
class QRhiSampler;
class QRhiShaderResourceBindings;
class QRhiTexture;
class QRhiTextureRenderTarget;

namespace kaos::reactor {

// Pixel sorting: along every row (or column), runs of pixels whose brightness, hue or
// saturation lies in a range are sorted by it, so they streak into smooth ramps while
// the rest of the picture stays put. The Swell and Pulse inputs widen the range and lengthen
// the runs; every Break hit breaks them up anew. Needs compute shaders; without them the
// picture passes through unsorted.
class PixelSort {
public:
    struct Frame {
        QRhiTexture* scene;
        QRhiTexture* background;   // shows through where `scene` is transparent
        QRectF       region;       // part of `scene` that is the picture (uv)
        QSize        size;
        DepthInput   depth;        // for the Depth key
    };
    struct Music {
        float swell{0.f}, pulse{0.f};   // 0-1: a level and a hit envelope
        int   breaks{0};             // Break hits so far
    };

    void render(QRhi* rhi, QRhiCommandBuffer* cb, const Frame& frame,
                const EffectParams& params, const Music& music);

    QRhiShaderResourceBindings* output_bindings() const { return out_bindings_; }
    QRhiTexture* output_texture() const { return out_tex_; }

    void release_frame_resources();
    void release();

private:
    static constexpr int kMaxLine = 2048;   // the longest line one workgroup sorts

    struct alignas(16) Ubo {   // mirrors pixel_sort_common.glsl
        float rect[4];
        float range[4];
        float lines[4];
        float look[4];
        float depth_xf[4];
        float depth_xf2[4];
    };
    static_assert(sizeof(Ubo) == 96);

    void init_frame(const Frame& frame, const QSize& work);

    QRhi*                       rhi_{nullptr};
    quint64                     scene_id_{0}, background_id_{0}, depth_id_{0};
    QSize                       size_{}, work_size_{};
    QRhiSampler*                sampler_{nullptr};
    QRhiSampler*                nearest_{nullptr};
    QRhiBuffer*                 ubo_{nullptr};
    QRhiTexture*                src_tex_{nullptr};
    QRhiTextureRenderTarget*    src_rt_{nullptr};
    QRhiRenderPassDescriptor*   src_rp_{nullptr};
    QRhiTexture*                sorted_tex_{nullptr};
    QRhiTexture*                out_tex_{nullptr};
    QRhiTextureRenderTarget*    out_rt_{nullptr};
    QRhiRenderPassDescriptor*   out_rp_{nullptr};
    QRhiShaderResourceBindings* import_srb_{nullptr};
    QRhiShaderResourceBindings* sort_srb_{nullptr};
    QRhiShaderResourceBindings* out_srb_{nullptr};
    QRhiShaderResourceBindings* out_bindings_{nullptr};
    QRhiGraphicsPipeline*       import_pipe_{nullptr};
    QRhiComputePipeline*        sort_pipe_{nullptr};
    QRhiGraphicsPipeline*       out_pipe_{nullptr};
    bool                        compute_{false};
};

} // namespace kaos::reactor
