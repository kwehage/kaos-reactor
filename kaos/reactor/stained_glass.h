#pragma once

#include "kaos/reactor/effect_params.h"
#include "kaos/reactor/stained_glass_params.h"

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

// Treats the 2D frame as a stained-glass window lit from behind: a lamp
// shines through its light regions into a simulated volume of smoke in front of it.
//
// The smoke is an incompressible gas solver on a 3D grid (buoyancy, vorticity
// confinement, Jacobi pressure projection, MacCormack smoke advection at twice the
// velocity resolution). The beams are ray-marched single scattering: every sample
// looks up the pane its light crossed and the smoke that shadows it.
class StainedGlass {
public:
    struct Audio { float loudness, swell, shimmer, pulse; };   // levels and a hit envelope

    struct Frame {
        QRhiTexture* scene;      // the 2D frame so far
        QRectF       region;     // part of `scene` that is the picture (uv)
        QSize        size;
        bool         y_up;       // uv.y = 0 is the bottom of the picture
        float        dt;         // seconds of smoke to simulate; 0 holds it still
    };

    void render(QRhi* rhi, QRhiCommandBuffer* cb, const Frame& frame,
                const EffectParams& params, const StainedGlassSetup& setup, const Audio& audio);

    // Layout-compatible with composite.frag, sampling this stage's output.
    QRhiShaderResourceBindings* output_bindings() const { return out_bindings_; }

    QRhiTexture* output_texture() const { return out_tex_; }

    void reset_smoke() { needs_reset_ = true; }
    void release_frame_resources();   // everything that depends on the frame's size
    void release();

private:
    static constexpr int kSlots        = 16;   // simulation steps with their own uniforms (+1 to clear)
    static constexpr int kJacobiIters  = 40;   // even, so the result lands in prs_[0]
    static constexpr int kGlassHeight  = 720;

    struct alignas(16) Ubo {   // mirrors glass_common.glsl
        float dom_min[4], dom_size[4], step[4], phys[4], source[4];
        float light_pos[4], light_dir[4], light_col[4], smoke_col[4];
        float glass[4], view[4], rect[4], misc[4];
    };
    static_assert(sizeof(Ubo) == 13 * 16);

    void init_smoke(float aspect, int detail);
    void init_frame(const Frame& frame);
    void release_smoke();
    void simulate(QRhiCommandBuffer* cb, int slot);
    void run(QRhiCommandBuffer* cb, QRhiComputePipeline* pipe, QRhiShaderResourceBindings* srb,
             const int dims[3], int slot);

    QRhi*  rhi_{nullptr};
    bool   needs_reset_{true};
    float  time_{0.f};
    float  loud_{0.f}, swell_{0.f}, shimmer_{0.f};   // smoothed audio
    int    frame_index_{0};

    // Smoke
    float  sim_aspect_{0.f};
    int    sim_detail_{-1};
    int    vdim_[3]{}, ddim_[3]{};
    float  dom_min_[3]{}, dom_size_[3]{}, cell_{0.f};
    int    slot_stride_{0};
    QRhiBuffer*   sim_ubo_{nullptr};
    QRhiSampler*  linear_{nullptr};
    QRhiSampler*  mip_{nullptr};
    QRhiSampler*  nearest_{nullptr};
    QRhiTexture*  vel_[2]{};
    QRhiTexture*  curl_{nullptr};
    QRhiTexture*  prs_[2]{};
    QRhiTexture*  den_[3]{};          // 0 = current, 1 = forward advected, 2 = corrected
    QRhiTexture*  shadow_{nullptr};

    enum Pass { kCurl, kForce, kDivergence, kJacobiA, kJacobiB, kProject,
                kAdvect, kCorrect, kEmit, kShadow, kPassCount };
    QRhiShaderResourceBindings* srb_[kPassCount]{};
    QRhiComputePipeline*        pipe_[kPassCount]{};

    // Frame-sized
    QRhiTexture*                scene_{nullptr};
    QSize                       size_{};
    QSize                       glass_size_{};
    QRhiBuffer*                 draw_ubo_{nullptr};
    QRhiTexture*                glass_tex_{nullptr};
    QRhiTexture*                rays_tex_{nullptr};
    QRhiTexture*                out_tex_{nullptr};
    QRhiTextureRenderTarget*    glass_rt_{nullptr};
    QRhiTextureRenderTarget*    rays_rt_{nullptr};
    QRhiTextureRenderTarget*    out_rt_{nullptr};
    QRhiRenderPassDescriptor*   glass_rp_{nullptr};
    QRhiRenderPassDescriptor*   rays_rp_{nullptr};
    QRhiRenderPassDescriptor*   out_rp_{nullptr};
    QRhiShaderResourceBindings* glass_srb_{nullptr};
    QRhiShaderResourceBindings* rays_srb_{nullptr};
    QRhiShaderResourceBindings* comp_srb_{nullptr};
    QRhiShaderResourceBindings* out_bindings_{nullptr};
    QRhiGraphicsPipeline*       glass_pipe_{nullptr};
    QRhiGraphicsPipeline*       rays_pipe_{nullptr};
    QRhiGraphicsPipeline*       comp_pipe_{nullptr};
};

} // namespace kaos::reactor
