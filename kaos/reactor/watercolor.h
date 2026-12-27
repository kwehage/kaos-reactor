#pragma once

#include "kaos/reactor/effect_params.h"

#include <QRectF>
#include <QSize>

#include <array>
#include <random>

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

// Repaints the picture in watercolour. Each frame is simplified into washes that seed
// wet pigment, which flows, bleeds and gets pushed about by drops of water on each Pulse hit.
class Watercolor {
public:
    struct Frame {
        QRhiTexture* scene;
        QRhiTexture* background;   // shows through where `scene` is transparent
        QRectF       region;       // part of `scene` that is the picture (uv)
        QSize        size;
        float        dt;
    };
    struct Music { float swell{0.f}, pulse{0.f}; };   // a level and a hit envelope

    void render(QRhi* rhi, QRhiCommandBuffer* cb, const Frame& frame,
                const EffectParams& params, const Music& music);
    void start_over();   // next frame starts from a freshly painted picture

    QRhiShaderResourceBindings* output_bindings() const { return out_bindings_; }
    QRhiTexture* output_texture() const { return out_tex_; }

    void release_frame_resources();
    void release();

private:
    static constexpr int kMaxDrops = 8;

    struct alignas(16) Ubo {   // mirrors watercolor_common.glsl
        float rect[4];
        float frame[4];
        float paint[4];
        float look[4];
        float sizes[4];
        float extra[4];
        float drops[kMaxDrops][4];
        float inks[kMaxDrops][4];
    };
    static_assert(sizeof(Ubo) == 96 + kMaxDrops * 32);

    struct Drop { float x, y, radius, strength, age, ink_x, ink_y; bool coloured; };
    struct Target {
        QRhiTexture*              tex{nullptr};
        QRhiTextureRenderTarget*  rt{nullptr};
    };

    void init_frame(const Frame& frame);
    void update_drops(float dt, float aspect, float amount, const Music& music);

    QRhi*                       rhi_{nullptr};
    quint64                     scene_id_{0}, background_id_{0};
    QSize                       size_{}, paint_size_{};
    QRhiSampler*                sampler_{nullptr};
    QRhiBuffer*                 ubo_{nullptr};
    QRhiRenderPassDescriptor*   paint_rp_{nullptr};
    QRhiRenderPassDescriptor*   out_rp_{nullptr};
    Target                      seed_{}, paint_[2]{};
    QRhiTexture*                out_tex_{nullptr};
    QRhiTextureRenderTarget*    out_rt_{nullptr};
    QRhiShaderResourceBindings* seed_srb_{nullptr};
    QRhiShaderResourceBindings* flow_srb_[2]{};    // [i] reads paint_[i]
    QRhiShaderResourceBindings* paper_srb_[2]{};
    QRhiShaderResourceBindings* out_bindings_{nullptr};
    QRhiGraphicsPipeline*       seed_pipe_{nullptr};
    QRhiGraphicsPipeline*       flow_pipe_{nullptr};
    QRhiGraphicsPipeline*       paper_pipe_{nullptr};

    int                         current_{0};
    bool                        fresh_{true};
    float                       time_{0.f}, last_pulse_{0.f}, swell_{0.f};
    std::array<Drop, kMaxDrops> drops_{};
    int                         next_drop_{0};
    std::mt19937                rng_{11};
};

} // namespace kaos::reactor
