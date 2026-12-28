#pragma once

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

// Datamoshing: the picture played back by a video decoder that has lost its keyframes.
// Every frame is encoded as a P-frame against the last one (macroblock motion vectors
// plus a quantised residual) and decoded onto a picture that is no longer refreshed:
//
//   I-frame drop  the old picture is carried along by the new motion and melts into it.
//   P-frame hold  one P-frame is repeated, so its vectors smear the picture further on
//                 every frame ("bloom").
//
// Hits of the picked sources drop an I-frame or hold a P-frame; a cut between media items is
// moshed as a transition, the new picture arriving block by block. A clean keyframe
// ends every episode.
class Datamosh {
public:
    struct Frame {
        QRhiTexture* scene;
        QRhiTexture* background;   // shows through where `scene` is transparent
        QRectF       region;       // part of `scene` that is the picture (uv)
        QSize        size;
        float        dt;
    };
    // Events are frame numbers of the analysis (or of the media cut), so realtime and
    // export trigger on exactly the same ones; -1 = none yet.
    struct Music {
        float loudness{0.f}, push{0.f};   // levels, 0-1
        int   trigger{-1}, trigger2{-1}, cut{-1};
        int   frame{0};             // analysis frame now
        float fps{60.f};
        int   tempo{-1};            // the last Tempo hit
        int   tempo_count{0};       // Tempo hits so far; every fourth starts a bar
        float tempo_period{0.5f};   // seconds between the last two
        int   surge{-1};            // Motion Surge hit
        float surge_strength{0.f}, surge_period{0.5f};
        int   slam{-1};             // Slam accent
        int   jitter{-1};           // Block Jitter hit
        float jitter_strength{0.f};
    };
    // What the last frame did, for tests.
    struct Debug {
        int   state{0};
        float gain{0.f}, push{0.f}, reveal{0.f}, residual{0.f};
        bool  started{false};
    };
    const Debug& debug() const { return debug_; }

    void render(QRhi* rhi, QRhiCommandBuffer* cb, const Frame& frame,
                const EffectParams& params, const Music& music);
    void start_over();   // next frame is a clean keyframe, events re-armed
    void refresh();      // a clean keyframe now

    QRhiShaderResourceBindings* output_bindings() const { return out_bindings_; }
    QRhiTexture* output_texture() const { return out_tex_; }

    void release_frame_resources();
    void release();

private:
    enum State { kClean = 0, kDrop = 1, kHold = 2 };
    enum Style { kMelt = 0, kPull, kWipe, kBlocks, kGlitch, kStyleCount };

    struct alignas(16) Ubo {   // mirrors datamosh_common.glsl
        float rect[4];
        float sizes[4];
        float frame[4];
        float mosh[4];
        float push[4];
        float reveal[4];
        float extra[4];
        float grid[4];
        float cut[4];   // 1 = cut frame, block jitter, accent shove (px)
    };
    static_assert(sizeof(Ubo) == 144);

    struct Target {
        QRhiTexture*             tex{nullptr};
        QRhiTextureRenderTarget* rt{nullptr};
    };
    struct Episode {
        State state{kClean};
        int   style{kMelt};
        bool  transition{false};
        float t{0.f};          // 0 -> 1 over the episode
        float duration{1.f};   // seconds
        int   hits{0};         // > 0: lasts this many Tempo hits instead
        int   start_hit{0};    // Tempo hit count when it started
        float gain{1.f};
        int   block{16};
        float seed{0.f};
        float push_time{0.f};  // held P-frames keep the field they were coded with
        float push_amount{0.f};
        float centre[2]{0.5f, 0.5f};
        float wipe[2]{1.f, 0.f};
        bool  capture{false};  // copy this frame's P-frame for holding
        bool  cut{false};      // this frame is the cut that started the transition
    };

    static float Hash(int id, int salt);
    static int   RoundBlock(float px);

    void init_frame(const Frame& frame);
    void handle_events(const EffectParams& p, const Music& music, float height);
    void begin(State state, int style, bool transition, int id, const EffectParams& p,
               const Music& music, float height);
    float reveal_progress(const EffectParams& p) const;

    QRhi*                       rhi_{nullptr};
    quint64                     scene_id_{0}, background_id_{0};
    QSize                       size_{}, work_size_{}, grid_size_{};
    QRhiSampler*                sampler_{nullptr};
    QRhiSampler*                mip_sampler_{nullptr};
    QRhiBuffer*                 ubo_{nullptr};
    QRhiRenderPassDescriptor*   work_rp_{nullptr};
    QRhiRenderPassDescriptor*   grid_rp_{nullptr};
    QRhiRenderPassDescriptor*   out_rp_{nullptr};
    Target                      src_[2]{}, dec_[2]{}, mv_[2]{};
    QRhiTexture*                hold_src_[2]{};
    QRhiTexture*                hold_mv_{nullptr};
    QRhiTexture*                out_tex_{nullptr};
    QRhiTextureRenderTarget*    out_rt_{nullptr};
    QRhiShaderResourceBindings* import_srb_{nullptr};
    QRhiShaderResourceBindings* motion_srb_[2]{};          // [i] codes src_[i] against src_[1-i]
    QRhiShaderResourceBindings* decode_srb_[2][2][2]{};    // [source][decoded][held]
    QRhiShaderResourceBindings* out_srb_[2]{};
    QRhiShaderResourceBindings* out_bindings_{nullptr};
    QRhiGraphicsPipeline*       import_pipe_{nullptr};
    QRhiGraphicsPipeline*       motion_pipe_{nullptr};
    QRhiGraphicsPipeline*       decode_pipe_{nullptr};
    QRhiGraphicsPipeline*       out_pipe_{nullptr};

    int     src_cur_{0}, dec_cur_{0};
    bool    fresh_{true};
    bool    armed_{false};   // events seen once, so enabling mid-song doesn't fire
    Music   last_{};
    Episode ep_{};
    float   time_{0.f}, push_{0.f}, loud_{0.f};
    Debug   debug_{};
};

} // namespace kaos::reactor
