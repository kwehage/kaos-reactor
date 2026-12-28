#pragma once

#include "kaos/reactor/depth_input.h"
#include "kaos/reactor/effect_params.h"

#include <QRectF>
#include <QSize>

class QRhi;
class QRhiBuffer;
class QRhiCommandBuffer;
class QRhiGraphicsPipeline;
class QRhiRenderPassDescriptor;
class QRhiSampler;
class QRhiShaderResourceBindings;
class QRhiTexture;
class QRhiTextureRenderTarget;

namespace kaos::reactor {

// Slit-scan (time displacement): each part of the picture shows it a different time
// ago, so anything that moves bends, stretches and drags across the frame. The delay
// grows from top to bottom, left to right, from the centre out, with brightness, or
// in moving bands; the Swell and Pulse inputs deepen it. Keeps the last second or so of
// frames in a ring.
class SlitScan {
public:
    struct Frame {
        QRhiTexture* scene;
        QRhiTexture* background;   // shows through where `scene` is transparent
        QRectF       region;       // part of `scene` that is the picture (uv)
        QSize        size;
        float        dt;           // seconds since the last frame; 0 = paused
        DepthInput   depth;        // for the Depth delay
    };
    struct Music { float swell{0.f}, pulse{0.f}; };   // a level and a hit envelope

    void render(QRhi* rhi, QRhiCommandBuffer* cb, const Frame& frame,
                const EffectParams& params, const Music& music);
    void start_over();   // the history restarts from the next frame

    QRhiShaderResourceBindings* output_bindings() const { return out_bindings_; }
    QRhiTexture* output_texture() const { return out_tex_; }

    void release_frame_resources();
    void release();

    static constexpr int   kSlices   = 64;
    static constexpr float kMaxDelay = 1.f;   // seconds, at Delay 100

private:
    struct alignas(16) Ubo {   // mirrors slit_scan_common.glsl
        float rect[4];
        float hist[4];
        float shape[4];
        float music[4];
        float depth_xf[4];
        float depth_xf2[4];
        float depth_cfg[4];
    };
    static_assert(sizeof(Ubo) == 112);

    void init_frame(const Frame& frame, const QSize& work);

    QRhi*                       rhi_{nullptr};
    quint64                     scene_id_{0}, background_id_{0}, depth_id_{0};
    QSize                       size_{}, work_size_{};
    QRhiSampler*                sampler_{nullptr};
    QRhiBuffer*                 ubo_{nullptr};
    QRhiTexture*                cur_tex_{nullptr};
    QRhiTextureRenderTarget*    cur_rt_{nullptr};
    QRhiRenderPassDescriptor*   cur_rp_{nullptr};
    QRhiTexture*                hist_{nullptr};
    QRhiTexture*                out_tex_{nullptr};
    QRhiTextureRenderTarget*    out_rt_{nullptr};
    QRhiRenderPassDescriptor*   out_rp_{nullptr};
    QRhiShaderResourceBindings* import_srb_{nullptr};
    QRhiShaderResourceBindings* out_srb_{nullptr};
    QRhiShaderResourceBindings* out_bindings_{nullptr};
    QRhiGraphicsPipeline*       import_pipe_{nullptr};
    QRhiGraphicsPipeline*       out_pipe_{nullptr};

    int   head_{0};          // newest slice
    bool  fresh_{true};
    float frame_dt_{1.f / 60.f};   // smoothed time between frames
    float time_{0.f}, swell_{0.f};
};

} // namespace kaos::reactor
