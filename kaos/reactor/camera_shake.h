#pragma once

#include "kaos/reactor/effect_params.h"
#include "kaos/reactor/shake_track.h"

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

// Films the picture with a camera rattled by the music. As on a phone, rows are
// exposed one after another from the top, so a vibration faster than the frame bends
// the picture instead of moving it, and each row smears along the path it took.
class CameraShake {
public:
    struct Frame {
        QRhiTexture* scene;
        QRhiTexture* background;   // shows through where `scene` is transparent
        QRectF       region;       // part of `scene` that is the picture (uv)
        QSize        size;
        bool         y_up;         // uv.y = 0 is the bottom of the picture
    };

    void render(QRhi* rhi, QRhiCommandBuffer* cb, const Frame& frame,
                const EffectParams& params, const ShakeTrack& track, double seconds);

    // Layout-compatible with composite.frag, sampling this stage's output.
    QRhiShaderResourceBindings* output_bindings() const { return out_bindings_; }
    QRhiTexture* output_texture() const { return out_tex_; }

    void release_frame_resources();
    void release();

private:
    static constexpr int kPathPoints = 128;
    static constexpr int kMaxTaps    = 64;

    struct alignas(16) Ubo {   // mirrors camera_shake.frag
        float rect[4];
        float timing[4];                  // path points per frame height, per exposure, taps, y_up
        float path[kPathPoints][2];       // uv offsets, two points per vec4
    };
    static_assert(sizeof(Ubo) == 32 + kPathPoints * 8);

    void init_frame(const Frame& frame);

    QRhi*                       rhi_{nullptr};
    quint64                     scene_id_{0}, background_id_{0};
    QSize                       size_{};
    QRhiSampler*                sampler_{nullptr};
    QRhiBuffer*                 ubo_{nullptr};
    QRhiTexture*                out_tex_{nullptr};
    QRhiTextureRenderTarget*    out_rt_{nullptr};
    QRhiRenderPassDescriptor*   out_rp_{nullptr};
    QRhiShaderResourceBindings* srb_{nullptr};
    QRhiShaderResourceBindings* out_bindings_{nullptr};
    QRhiGraphicsPipeline*       pipe_{nullptr};
};

} // namespace kaos::reactor
