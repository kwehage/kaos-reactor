#pragma once

#include "kaos/reactor/audio_analysis.h"
#include "kaos/reactor/audio_frame_data.h"
#include "kaos/reactor/camera_controller.h"
#include "kaos/reactor/branch_grower.h"
#include "kaos/reactor/camera_shake.h"
#include "kaos/reactor/effect_3d_params.h"
#include "kaos/reactor/effect_params.h"
#include "kaos/reactor/environment_params.h"
#include "kaos/reactor/gaussian_splats.h"
#include "kaos/reactor/particle_params.h"
#include "kaos/reactor/scene_3d.h"
#include "kaos/reactor/stained_glass.h"
#include "kaos/reactor/watercolor.h"
#include "kaos/reactor/datamosh.h"
#include "kaos/reactor/hud.h"
#include "kaos/reactor/pixel_sort.h"
#include "kaos/reactor/slit_scan.h"

#include <QElapsedTimer>
#include <QImage>
#include <QPoint>
#include <QRhiWidget>
#include <QTimer>
#include <qopengl.h>
#include <array>
#include <deque>
#include <iterator>
#include <memory>
#include <vector>

class QRhiBuffer;
class QRhiComputePipeline;
class QRhiGraphicsPipeline;
class QRhiRenderBuffer;
class QRhiRenderPassDescriptor;
class QRhiResourceUpdateBatch;
class QRhiViewport;
class QRhiSampler;
class QRhiShaderResourceBindings;
class QRhiTexture;
class QRhiTextureRenderTarget;

namespace kaos::reactor {

// GPU BVH node (32 bytes, matches GLSL std430 BvhNode layout).
// tri_count == -1: interior node; right_or_first = right child index;
//                  left child is always at node_index + 1 (DFS preorder).
// tri_count >= 0:  leaf node;     right_or_first = first triangle index.
struct BvhNode {
    float mn[3];
    int   right_or_first;
    float mx[3];
    int   tri_count;
};
static_assert(sizeof(BvhNode) == 32);

class PreviewWidget : public QRhiWidget {
    Q_OBJECT
public:
    explicit PreviewWidget(QWidget* parent = nullptr);

    void set_image(const QImage& image);
    void set_image_b(const QImage& image);   // second crossfade source
    // 3D colour LUT for the LUT effect: size^3 RGBA texels in .cube order (red
    // fastest); size 0 clears it.
    void set_lut(std::vector<float> rgba, int size);
    // Overlay layer i's current picture; a null image hides the layer.
    void set_layer_image(int i, const QImage& image);
    void set_depth_image(const QImage& image);
    void set_crossfade(float alpha);         // 0 = image A only, 1 = image B only
    void set_source_dim(float dim);          // fade to black: 0 = none, 1 = black
    void set_image_b_position(float pan_x, float pan_y, float zoom);  // source B framing
    // The analysis frame and parameters at song time `t` (params.audio evaluated there).
    void set_frame_data(const FrameData& frame, const EffectParams& params, float t);
    // The analysis the particle systems read their own audio inputs from (owned by App).
    void set_audio_analysis(const AudioAnalysis* analysis) { analysis_ = analysis; }
    void set_exporting(bool exporting, float fps = 60.f);
    void set_stained_glass(const StainedGlassSetup& setup);
    void set_amp_shake(bool enabled);
    void set_watercolor(bool enabled);
    void set_datamosh(bool enabled);
    void refresh_datamosh();   // a clean keyframe now
    void set_pixel_sort(bool enabled);
    void set_slit_scan(bool enabled);
    void set_depth_of_field(bool enabled);
    // While on, a left click on the picture reports the Model Depth under it
    // (depth_picked) instead of moving the camera.
    void set_depth_pick(bool on) { depth_pick_ = on; setCursor(on ? Qt::CrossCursor : Qt::ArrowCursor); }
    void set_hud(const HudSetup& setup);
    void set_media_cut(int id);  // which media item is shown; a change is a cut
    void set_shake_track(std::shared_ptr<const ShakeTrack> track);
    // Song time of the current frame. While `running`, frames drawn before the next
    // call advance with the wall clock: the player reports its position too rarely.
    void set_song_time(double seconds, bool running);
    void set_export_resolution(QSize res);
    void set_cinematic(float zoom, float pan_x, float pan_y);
    void set_image_position(float pan_x, float pan_y, float zoom);
    void set_effect_order(const std::vector<int>& order);

    enum class RenderMode { k2D, k3D, kRaytraced };
    void set_render_mode(RenderMode mode);

    enum class ViewMode { kCamera1, kWorld };
    void set_view_mode(ViewMode mode);
    void set_frustum_depth(float depth);
    void set_camera1_fov(float fov_y);

    void set_scene(Scene3D scene);
    void add_scene_object(const Scene3D& scene, int object_id);
    void remove_scene_object(int object_id);
    void clear_all_objects();
    void set_selected_object(int object_id);
    void set_scene_visible(bool visible);
    void set_object_visible(int object_id, bool visible);
    void set_selected_light(int idx);
    void set_effect_3d_params(const Effect3DParams& p);
    void set_object_transform(const Transform3D& t);
    void set_mesh_material(int idx, const Material3D& mat);
    void set_mesh_flat_shading(int object_id, bool flat);
    void set_particle_effects(const std::vector<ParticleParams>& effects);
    void set_key_light(const Light3D& light);
    void set_fill_light(const Light3D& light);
    void set_ambient_light(QVector3D color, float intensity);
    void update_2d_params(const EffectParams& params);
    void set_environment(const EnvironmentParams& env);
    void clear_environment();

    // Gaussian splat scenes share the object ids, visibility and transform of meshes.
    void add_splat_object(std::shared_ptr<const SplatCloud> cloud, int object_id);
    void set_splat_params(int object_id, const SplatEffectParams& params);

    const Camera3D& camera_3d() const { return scene_3d_.camera; }
    void set_camera_3d(const Camera3D& camera);

    // Prints the GPU time of the 3D frame and of the splat projection + sort every
    // 120 frames. Waits for the GPU between steps, so only for measuring.
    void set_profiling(bool on) { profiling_ = on; }

    void begin_grab();
    void end_grab();
    bool has_image() const { return !source_image_.isNull(); }

signals:
    void image_dropped(const QString& path);
    void audio_dropped(const QString& path);
    void video_dropped(const QString& path);
    void asset_3d_dropped(const QString& path);
    void depth_picked(float depth);   // 0 near, 1 far

protected:
    void initialize(QRhiCommandBuffer* cb) override;
    void render(QRhiCommandBuffer* cb) override;
    void releaseResources() override;

    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;

private:
    void cleanup();

    // Use instead of update(): holds the next frame back while the GPU is behind.
    void request_frame();
    void pump_frame();
    bool gpu_is_behind();
    void release_fences();
    static constexpr size_t kMaxFramesInFlight = 3;
    QTimer             frame_timer_;
    QElapsedTimer      last_frame_;
    std::deque<GLsync> gpu_fences_;
    void prepare_upload();
    void upload_image_b_if_dirty(QRhiResourceUpdateBatch* batch);
    void rebuild_bindings();
    void rebuild_pipeline();
    void rebuild_composite_bindings();
    void rebuild_composite_pipeline();
    void rebuild_hud_pipeline();
    QRhiResourceUpdateBatch* prepare_hud(const QRhiViewport& vp);
    void draw_hud(QRhiCommandBuffer* cb, const QRhiViewport& vp);
    Hud                         hud_;
    HudSetup                    hud_setup_;
    QRhiTexture*                hud_texture_{nullptr};
    QRhiShaderResourceBindings* hud_srb_{nullptr};
    QRhiGraphicsPipeline*       hud_pipeline_{nullptr};
    qint64                      hud_uploaded_key_{0};
    bool                        hud_visible_{false};
    void init_3d_resources(QRhiCommandBuffer* cb);
    void cleanup_3d();
    void cleanup_gpu_meshes();
    void rebuild_3d_bindings();
    void rebuild_3d_pipeline();
    void rebuild_3d_fx_bindings();
    void render_3d(QRhiCommandBuffer* cb, const QSize& scene_size, const QSize& rt_size);
    void upload_mesh_ubos(QRhiResourceUpdateBatch* batch,
                          const QMatrix4x4& view, const QMatrix4x4& proj,
                          const QVector3D& cam_pos);
    void init_particle_resources(QRhiCommandBuffer* cb);
    void init_particle_slot(int slot, QRhiCommandBuffer* cb);
    void cleanup_particle_slot(int slot);
    void rebuild_particle_slot_bindings(int slot);
    void rebuild_fluid_slot_bindings(int slot);
    void resize_particle_buffers(QRhiCommandBuffer* cb);
    void cleanup_particle_resources();
    void apply_pending_particle_effects(QRhiCommandBuffer* cb);

public:
    // Particle SSBO budget in bytes (64 B / particle). Snapped to a multiple of
    // kParticleGroup * 64 on the render thread. Default 64 MB ≈ 1,048,576.
    void set_particle_budget_bytes(qint64 bytes);

private:

    // Image + effect resources
    QRhi*                       rhi_{nullptr};
    QRhiTexture*                texture_{nullptr};
    QRhiTexture*                texture_b_{nullptr};  // second crossfade source
    QRhiSampler*                sampler_{nullptr};
    QRhiBuffer*                 uniform_buffer_{nullptr};
    QRhiBuffer*                 uniform_buffer_3d_fx_{nullptr}; // pan/zoom-free UBO for 3D FX pass
    QRhiShaderResourceBindings* bindings_{nullptr};
    QRhiGraphicsPipeline*       pipeline_{nullptr};

    // Feedback / two-pass resources
    QRhiTexture*                scene_texture_{nullptr};   // current frame rendered here
    QRhiTexture*                feedback_texture_{nullptr}; // previous frame, fed back into shader
    QRhiTexture*                bg_texture_{nullptr};       // letterboxed background image
    QRhiTextureRenderTarget*    scene_rt_{nullptr};
    QRhiRenderPassDescriptor*   scene_rp_desc_{nullptr};
    QRhiShaderResourceBindings* composite_bindings_{nullptr};
    QRhiGraphicsPipeline*       composite_pipeline_{nullptr};

    QImage    source_image_{};
    QImage    pending_image_{};  // possibly Y-flipped for current backend
    QImage    source_image_b_{};
    QImage    pending_image_b_{}; // second crossfade source, Y-flipped as needed
    bool      image_b_dirty_{false};
    QSize     export_resolution_{};
    float     image_ar_{1.f};
    float     viewport_ar_{1.f};
    float     pan_x_{0.f};
    float     pan_y_{0.f};
    float     zoom_scale_{1.f};
    bool      y_up_in_ndc_{false};
    bool      image_dirty_{false};
    bool      exporting_{false};
    void      advance_effect_time();
    bool      grab_in_progress_{false};
    float     export_dt_{1.f / 60.f};

    StainedGlass      stained_glass_;
    StainedGlassSetup glass_setup_{};
    EffectParams      stage_params_{};
    QElapsedTimer     glass_clock_;        // wall time between preview frames
    QElapsedTimer     frame_data_clock_;   // time since the music last advanced

    Watercolor    watercolor_;
    bool          watercolor_enabled_{false};
    QElapsedTimer watercolor_clock_;

    Datamosh      datamosh_;
    bool          datamosh_enabled_{false};
    QElapsedTimer datamosh_clock_;
    PixelSort     pixel_sort_;
    bool          pixel_sort_enabled_{false};
    SlitScan      slit_scan_;
    bool          slit_scan_enabled_{false};
    bool          dof_enabled_{false};
    bool          depth_pick_{false};
    QImage        depth_shown_;   // the depth map as uploaded, for picking
    QElapsedTimer slit_scan_clock_;
    int           media_cut_id_{-1};

    CameraShake                       camera_shake_;
    bool                              shake_enabled_{false};
    std::shared_ptr<const ShakeTrack> shake_track_;
    double                            song_time_{0.0};
    bool                              song_running_{false};
    QElapsedTimer                     song_clock_;

    // The effect order cut at each active stage: `stage` runs on the picture so far
    // (0 for the main pass, which renders it), then `effects` in one image.frag pass.
    struct Segment {
        int              stage{0};
        std::vector<int> effects;
    };
    std::vector<Segment> segments() const;
    std::vector<int>     effect_order_;   // including the stages

    // Effects after a stage keep their own feedback history: sharing one would feed
    // the stage's output back through it, e.g. making the rays brighter every frame.
    // A stage pass of image.frag (StagePass): the stage's mask composite, or Depth
    // of Field. Draws into its own texture.
    struct StagePass {
        QRhiBuffer*                 ubo{nullptr};
        QRhiShaderResourceBindings* bindings{nullptr};      // image.frag over source, pre
        quint64                     source_id{0}, pre_id{0}, depth_id{0};
        QRhiTexture*                out{nullptr};
        QRhiTextureRenderTarget*    rt{nullptr};
        QRhiRenderPassDescriptor*   rp{nullptr};
        QRhiShaderResourceBindings* out_bindings{nullptr};  // composite.frag of out
        void release();
    };
    struct AfterStage {
        QRhiBuffer*                 ubo{nullptr};
        QRhiTexture*                feedback{nullptr};
        QRhiShaderResourceBindings* bindings{nullptr};
        quint64                     source_id{0};
        bool                        was_active{false};
        StagePass                   pass;
    };
    AfterStage after_stage_[std::size(kStageEffects)];
    StagePass  scene_comp_;      // the 3D scene over the picture behind it
    StagePass  luma_depth_;      // Luma Depth of the picture before Depth of Field
    QRhiTexture* stage_pre_{nullptr};   // the picture before a masked stage
    void draw_after_stage(QRhiCommandBuffer* cb, AfterStage& after, QRhiTexture* source,
                          const std::vector<int>& effects, const QRectF& region);
    // ubo_data_ for a pass over the whole frame (a stage, or the effects after one).
    EffectUBO frame_pass_ubo(const QRectF& region) const;
    // Mode 1: blends `source` (a stage's result) over `pre` with compositing row `row`.
    // Mode 2: Depth of Field over `source`, blended over it with that row.
    // Mode 3: the Luma Depth of `source`, at a quarter of the size.
    // `cinematic` is false when the picture has not had the cinematic move yet;
    // `depth`, when given, is read as the depth map in place of Model Depth.
    QRhiTexture* draw_stage_pass(QRhiCommandBuffer* cb, StagePass& st, int mode, int row,
                                 QRhiTexture* source, QRhiTexture* pre, const QRectF& region,
                                 bool cinematic = true, QRhiTexture* depth = nullptr);
    // Depth of Field over `source` (mode 2 above). With Luma Depth, the depth is
    // drawn once at a quarter size first, so the blur's taps read it instead of
    // each averaging the picture around it.
    QRhiTexture* draw_depth_of_field(QRhiCommandBuffer* cb, StagePass& st, int row,
                                     QRhiTexture* source, const QRectF& region);
    bool comp_active(int row) const;
    DepthInput depth_input() const;   // for Pixel Sort and Slit-Scan

    // ubo_data_ restricted to the effects that run before the first active stage.
    EffectUBO main_pass_ubo() const;
    // Source framing and crossfade only, no effects.
    EffectUBO background_ubo() const;

    // Runs the active stages and the effects ordered after them on scene_texture_, and
    // returns the bindings the final blit should sample.
    QRhiShaderResourceBindings* finish_scene(QRhiCommandBuffer* cb, const QRectF& region);
    EffectUBO ubo_data_{};
    float     time_{0.f};
    void pack_compositing(const EffectParams& params);
    void upload_lut_if_dirty(QRhiCommandBuffer* cb);
    void upload_layers_if_dirty(QRhiCommandBuffer* cb);
    QRhiTexture* layer_texture_[kOverlayLayers]{};
    QRhiTexture* depth_texture_{nullptr};
    QImage       pending_depth_;
    bool         depth_dirty_{false};
    QImage       pending_layer_[kOverlayLayers]{};
    bool         layer_dirty_[kOverlayLayers]{};
    float        layer_present_[kOverlayLayers]{};
    float        layer_ar_[kOverlayLayers]{1.f, 1.f};
    QRhiTexture*       lut_texture_{nullptr};
    std::vector<float> pending_lut_;
    int                pending_lut_size_{0};
    int                lut_size_{0};
    bool               lut_dirty_{false};

    RenderMode mode_{RenderMode::k2D};
    ViewMode   view_mode_{ViewMode::kCamera1};
    float      frustum_depth_{5.f};
    float      camera1_fov_{45.f};

    Camera3D         camera2_{
        {0.f, 0.f, 0.f},
        12.f,
        60.f,
        QQuaternion::fromAxisAndAngle(1.f, 0.f, 0.f, -30.f)
    };
    CameraController camera2_ctrl_{};

    // 3D effect runtime state
    Effect3DParams effect_3d_{};
    float          pulse_smooth_{0.f};
    float          last_shake_event_{-1.f};
    const AudioAnalysis* analysis_{nullptr};
    float          audio_time_{0.f};
    float          hud_levels_[kSpectrumBands + 1]{};
    float          shake_x_{0.f};
    float          shake_y_{0.f};

    struct GpuMesh {
        QRhiBuffer* vbuf{nullptr};
        QRhiBuffer* ibuf{nullptr};
        int         index_count{0};
        Material3D  material;
        Transform3D transform{};
        int         object_id{-1};
        bool        flat_shading{false};
        bool        visible{true};
        std::vector<Vertex3D>  vertices;  // CPU copy (always holds smooth normals)
        std::vector<uint32_t>  indices;
    };

    struct PendingOp {
        enum class Type { Add, Remove, Clear };
        Type    type;
        int     object_id{-1};
        Scene3D scene;
    };
    std::vector<PendingOp> pending_ops_;
    int selected_object_id_{-1};
    int selected_light_idx_{-1};

    QRhiBuffer*                 uniform_buffer_3d_{nullptr};
    QRhiBuffer*                 fft_ssbo_{nullptr};
    QRhiTexture*                scene_3d_cap_{nullptr};
    QRhiShaderResourceBindings* bindings_3d_fx_{nullptr};
    QRhiRenderBuffer*           depth_buf_{nullptr};
    QRhiTextureRenderTarget*    scene_3d_rt_{nullptr};
    QRhiRenderPassDescriptor*   scene_3d_rp_desc_{nullptr};
    QRhiShaderResourceBindings* bindings_3d_{nullptr};
    QRhiGraphicsPipeline*       pipeline_3d_{nullptr};
    Scene3DUBO           ubo_3d_{};
    Scene3D              scene_3d_{};
    bool                 scene_3d_dirty_{false};
    bool                 scene_3d_visible_{true};
    std::vector<GpuMesh> gpu_meshes_;
    quint32              ubo_stride_3d_{0};
    std::vector<float>   fft_data_;
    CameraController     camera_ctrl_{};
    Transform3D          object_transform_{};
    Light3D              fill_light_base_{
        QVector3D{-0.577f, 0.577f, -0.577f}, QVector3D{1.f, 1.f, 1.f}, 1.f};

    // ── Frustum overlay (world view mode) ────────────────────────────────────
    struct alignas(16) FrustumUBO {
        float mvp[16];    // 64 bytes
        float color[4];   // 16 bytes
    };
    static_assert(sizeof(FrustumUBO) == 80);

    QRhiBuffer*                 frustum_vbuf_{nullptr};
    QRhiBuffer*                 frustum_ubo_{nullptr};
    QRhiShaderResourceBindings* frustum_line_bindings_{nullptr};
    QRhiShaderResourceBindings* frustum_img_bindings_{nullptr};
    QRhiShaderResourceBindings* bg_blit_bindings_{nullptr}; // samples bg_texture_ for Camera view bg fill
    QRhiGraphicsPipeline*       frustum_line_pipeline_{nullptr};
    QRhiGraphicsPipeline*       frustum_img_pipeline_{nullptr};
    QRhiBuffer*                 light_arrow_ubo_[2]{nullptr, nullptr};
    QRhiShaderResourceBindings* light_arrow_bindings_[2]{nullptr, nullptr};

    void init_frustum_resources();
    void cleanup_frustum_resources();
    void rebuild_frustum_bindings();

    // ── Particle system ───────────────────────────────────────────────────────
    static constexpr int kParticleGroup      = 256;
    static constexpr int kMaxParticleEffects = 10;
    // Runtime-configurable particle count per effect (always a multiple of kParticleGroup).
    // 1<<18 = 256K × 64 B = 16 MB default per effect.
    int                  max_particles_{1 << 18};
    int                  pending_max_particles_{0};  // 0 = no resize queued

    struct alignas(16) ParticleComputeUBO {
        float    emitter_pos[4];
        float    emitter_dir[4];
        float    color_a[4];
        float    color_b[4];
        float    timing[4];
        float    speed[4];
        float    audio[4];
        float    field[4];
        float    camera_pos[4];
        uint32_t write_head;
        uint32_t spawn_count;
        uint32_t mode;
        uint32_t max_particles;
        float    fluid0[4];   // x=H, y=rest_density, z=viscosity, w=relax_eps
        float    fluid1[4];   // x=tilt_gain, y=impulse_gain, z=boundary_inset, w=stiffness
    };
    static_assert(sizeof(ParticleComputeUBO) == 12 * 16);

    struct alignas(16) ParticleRenderUBO {
        float view[16];
        float proj[16];
        float stretch;
        float _pad[3];
    };
    static_assert(sizeof(ParticleRenderUBO) == 144);

    // Per-effect GPU resources (one set per active effect slot).
    QRhiBuffer*                 particle_ssbos_[kMaxParticleEffects]{};
    QRhiBuffer*                 particle_compute_ubos_[kMaxParticleEffects]{};
    QRhiBuffer*                 particle_render_ubos_[kMaxParticleEffects]{};
    QRhiShaderResourceBindings* particle_compute_bindings_arr_[kMaxParticleEffects]{};
    QRhiShaderResourceBindings* particle_render_bindings_arr_[kMaxParticleEffects]{};
    uint32_t                    particle_write_heads_[kMaxParticleEffects]{};
    float                       particle_elapsed_arr_[kMaxParticleEffects]{};
    int                         last_particle_modes_[kMaxParticleEffects]{};
    ParticleComputeUBO          particle_cubos_[kMaxParticleEffects]{};

    // Mode 28: the CPU grows the tree and hands each frame's new growth to the GPU,
    // which scatters points along it. They live in the slot's ordinary particle buffer.
    struct Branches {
        BranchGrower                grower;
        QElapsedTimer               clock;
        QRhiBuffer*                 segments{nullptr};
        QRhiShaderResourceBindings* bindings{nullptr};
    };
    Branches              branches_[kMaxParticleEffects];
    QRhiComputePipeline*  branches_compute_{nullptr};
    QRhiGraphicsPipeline* branches_pipeline_{nullptr};
    void rebuild_branch_bindings(int slot);
    // Fills in the growth part of `c`; `restart` starts from a bare root.
    void grow_branches(int slot, ParticleComputeUBO& c, bool restart, QRhiResourceUpdateBatch* batch);
    bool is_branches(int slot) const {
        return particle_effects_[slot].mode == kParticleModeBranches && branches_compute_;
    }

    // Time covered by this frame for a simulation stepped once per frame.
    float step_seconds(QElapsedTimer& clock) const;
    bool  music_is_live() const;
    float music_value(int row, int slot) const;   // stage_params_.audio
    std::array<float, 4> particle_music(const ParticleParams& pp) const;
    BranchGrower::Music  branch_music(const ParticleParams& pp) const;
    Datamosh::Music      mosh_music(bool live) const;

    // Shared pipelines (reused for all effect slots with compatible binding layout).
    QRhiComputePipeline*        particle_compute_{nullptr};
    QRhiGraphicsPipeline*       particle_pipeline_{nullptr};

    // Active effects (synced from UI thread via set_particle_effects).
    ParticleParams              particle_effects_[kMaxParticleEffects]{};
    int                         particle_effect_count_{0};

    // Pending update from the UI thread.
    std::vector<ParticleParams> pending_particle_effects_;
    bool                        pending_particle_effects_valid_{false};

    // Mode-27 oil billboard: separate pipeline (premultiplied alpha) + extra UBO.
    struct alignas(16) FluidBillboardUBO {
        float color_a[4];
        float color_b[4];
    };
    static_assert(sizeof(FluidBillboardUBO) == 32);
    QRhiBuffer*                 fluid_billboard_ubo_{nullptr};
    QRhiShaderResourceBindings* fluid_billboard_bindings_{nullptr};
    QRhiGraphicsPipeline*       fluid_billboard_pipeline_{nullptr};

    int                         fluid_effect_slot_{-1};   // slot index that has mode 27 (-1 = none)
    bool                        particles_supported_{false};

    // ── PBF liquid solver (mode 27) ─────────────────────────────────────────
    static constexpr int kFluidGrid     = 32;                  // cells per axis
    static constexpr int kFluidCells    = kFluidGrid * kFluidGrid * kFluidGrid;
    static constexpr int kFluidMaxPer   = 96;                  // particles / cell
    static constexpr int kFluidIters    = 5;                   // PBF solve iterations
    void init_fluid_resources();
    void cleanup_fluid_resources();

    // ── Screen-space fluid surface rendering (mode 27) ─────────────────────
    struct alignas(16) FluidBlurUBO {
        float step[4];  // xy = texel step direction (1/width,0) or (0,1/height)
    };
    static_assert(sizeof(FluidBlurUBO) == 16);

    struct alignas(16) FluidSurfaceUBO {
        float inv_proj[16];  // inverse projection matrix
        float inv_view[16];  // inverse view matrix (eye→world) for dye color mixing
        float color_a[4];    // dye A
        float color_b[4];    // dye B
        float params[4];     // x=refract_strength, y=unused, z=F0, w=H (tank half-size)
    };
    static_assert(sizeof(FluidSurfaceUBO) == 11 * 16);

    void init_fluid_surface_resources(QRhiCommandBuffer* cb);
    void cleanup_fluid_surface_resources();
    void rebuild_fluid_surface_bindings();

    QRhiTexture*                fsurf_depth_tex_{nullptr};    // R32F eye-space Z
    QRhiTexture*                fsurf_blur_a_tex_{nullptr};   // R32F blur ping-pong A
    QRhiTexture*                fsurf_blur_b_tex_{nullptr};   // R32F blur ping-pong B
    QRhiRenderBuffer*           fsurf_depth_buf_{nullptr};    // depth buffer for sphere pass
    QRhiTextureRenderTarget*    fsurf_depth_rt_{nullptr};     // MRT: depth_tex + dye_tex
    QRhiRenderPassDescriptor*   fsurf_depth_rp_{nullptr};
    QRhiTextureRenderTarget*    fsurf_blur_a_rt_{nullptr};
    QRhiRenderPassDescriptor*   fsurf_blur_a_rp_{nullptr};
    QRhiTextureRenderTarget*    fsurf_blur_b_rt_{nullptr};
    QRhiRenderPassDescriptor*   fsurf_blur_b_rp_{nullptr};

    QRhiBuffer*                 fsurf_blur_x_ubo_{nullptr};   // step=(1/w,0)
    QRhiBuffer*                 fsurf_blur_y_ubo_{nullptr};   // step=(0,1/h)
    QRhiBuffer*                 fsurf_ubo_{nullptr};          // inv_proj + colors + params

    QRhiShaderResourceBindings* fsurf_depth_bindings_{nullptr};
    QRhiShaderResourceBindings* fsurf_blur_x_bindings_{nullptr};
    QRhiShaderResourceBindings* fsurf_blur_y_bindings_{nullptr};
    QRhiShaderResourceBindings* fsurf_blur_x2_bindings_{nullptr};  // round 2: blur_b → blur_a
    QRhiShaderResourceBindings* fsurf_blur_y2_bindings_{nullptr};  // round 2: blur_a → blur_b
    QRhiShaderResourceBindings* fsurf_bindings_{nullptr};

    QRhiGraphicsPipeline*       fsurf_depth_pipeline_{nullptr};
    QRhiGraphicsPipeline*       fsurf_blur_pipeline_{nullptr};
    QRhiGraphicsPipeline*       fsurf_pipeline_{nullptr};

    FluidSurfaceUBO             fsurf_ubo_data_{};

    QRhiBuffer*                 fluid_pred_{nullptr};       // vec4/particle: p* + λ
    QRhiBuffer*                 fluid_delta_{nullptr};      // vec4/particle: Δp
    QRhiBuffer*                 fluid_grid_count_{nullptr}; // uint/cell
    QRhiBuffer*                 fluid_grid_items_{nullptr}; // uint/(cell·slot)
    QRhiShaderResourceBindings* fluid_bindings_{nullptr};
    QRhiComputePipeline*        fluid_predict_{nullptr};
    QRhiComputePipeline*        fluid_grid_clear_{nullptr};
    QRhiComputePipeline*        fluid_grid_insert_{nullptr};
    QRhiComputePipeline*        fluid_density_{nullptr};
    QRhiComputePipeline*        fluid_correct_{nullptr};
    QRhiComputePipeline*        fluid_apply_{nullptr};
    QRhiComputePipeline*        fluid_finalize_{nullptr};
    int                         fluid_fill_remaining_{0};   // particles left to seed (fluid slot)

    // ── Raytracing (compute path tracer) ─────────────────────────────────────

    struct alignas(16) RtTriangle {
        float v0[4], v1[4], v2[4];   // vertex positions
        float n0[4], n1[4], n2[4];   // vertex normals
        float albedo[4];              // rgb + unused
        float material[4];            // x=metallic, y=roughness, z=emissive
    };
    static_assert(sizeof(RtTriangle) == 128);

    struct alignas(16) RtUBO {
        float    inv_view[16];
        float    inv_proj[16];
        float    cam_pos[4];
        float    light1_dir[4];
        float    light1_col[4];   // w=intensity
        float    light2_dir[4];
        float    light2_col[4];
        float    ambient[4];      // w=intensity
        int32_t  ctrl[4];         // x=max_bounces, y=tri_count, z=frame_index
        float    sky_col[4];      // fallback flat sky
        // Environment (active when env_flags[0] > 0)
        int32_t  env_flags[4];    // x=env_enabled, y=floor_enabled, z=cloud_enabled
        float    sun_dir[4];      // xyz=sun direction (world), w=sun_intensity
        float    sky_params[4];   // x=turbidity, y=ground_albedo, z=exposure, w=cos(disk_angle)
        float    sky_zenith[4];   // rgb=zenith tint
        float    sky_horizon[4];  // rgb=horizon tint
        float    cloud_params[4]; // x=coverage, y=density, z=absorption, w=anisotropy_g
        float    cloud_alt[4];    // x=base_y, y=top_y, z=noise_scale, w=cloud_color.b
        float    cloud_wind[4];   // x=accum_offset_x, y=accum_offset_y, z=cloud_color.r, w=cloud_color.g
        float    floor_params[4]; // x=y_pos, y=tile_scale, z=roughness, w=metallic
        float    floor_albedo[4]; // rgb=albedo color
    };
    static_assert(sizeof(RtUBO) == 416);

    QRhiBuffer*                 rt_ubo_{nullptr};
    QRhiBuffer*                 rt_tri_ssbo_{nullptr};
    QRhiBuffer*                 rt_bvh_ssbo_{nullptr};
    QRhiTexture*                rt_output_tex_{nullptr};
    QRhiTexture*                rt_accum_tex_{nullptr};  // RGBA32F progressive accumulation
    QRhiShaderResourceBindings* rt_bindings_{nullptr};
    QRhiComputePipeline*        rt_pipeline_{nullptr};
    QRhiGraphicsPipeline*       rt_blit_pipeline_{nullptr};
    QRhiGraphicsPipeline*       rt_blit_blend_pipeline_{nullptr}; // rt_blit with src-alpha blending
    QRhiShaderResourceBindings* rt_blit_bindings_{nullptr};
    // Post-composite texture: holds RT+background composite before screen-space effects.
    QRhiTexture*                rt_post_tex_{nullptr};
    QRhiTextureRenderTarget*    rt_post_rt_{nullptr};
    QRhiRenderPassDescriptor*   rt_post_rp_desc_{nullptr};
    QRhiGraphicsPipeline*       rt_post_composite_pipeline_{nullptr};
    QRhiShaderResourceBindings* rt_post_effects_bindings_{nullptr};
    RtUBO                       rt_ubo_data_{};
    int                         rt_frame_{0};
    float                       rt_prev_inv_view_[16]{};  // camera change detection
    bool                        rt_scene_dirty_{true};
    std::vector<RtTriangle>     rt_triangles_;
    std::vector<BvhNode>        bvh_nodes_;

    static constexpr int kRtMaxBounces = 1;
    static constexpr int kRtStride     = 1;

    // ── Gaussian splats ───────────────────────────────────────────────────────
    GaussianSplats splats_;
    // Far plane that keeps every visible splat in view.
    float far_plane(float cam_dist, const QVector3D& cam_pos) const;
    void  prepare_splats(QRhiCommandBuffer* cb, const QMatrix4x4& view, const QMatrix4x4& proj,
                         const QSize& size, float near_plane, float far_plane);

    bool          profiling_{false};
    QElapsedTimer profile_clock_;
    double        profile_frame_ms_{0.0};
    double        profile_splat_ms_{0.0};
    int           profile_frames_{0};
    void          profile_begin();
    void          profile_end();

    // ── Environment ───────────────────────────────────────────────────────────
    EnvironmentParams env_params_{};
    bool              env_dirty_{false};
    float             cloud_time_{0.f};   // elapsed seconds (kept for legacy)
    float             cloud_off_x_{0.f}; // accumulated noise-space wind offset X
    float             cloud_off_y_{0.f}; // accumulated noise-space wind offset Y

    // Dedicated floor depth mesh — renders the floor into the raster depth
    // buffer so particles are correctly occluded by the floor plane.
    QRhiBuffer*                 floor_vbuf_{nullptr};
    QRhiBuffer*                 floor_ibuf_{nullptr};
    QRhiBuffer*                 floor_mesh_ubo_{nullptr};
    QRhiShaderResourceBindings* floor_bindings_3d_{nullptr};
    bool                        floor_mesh_valid_{false};
    float                       floor_mesh_y_{0.f};  // Y position when last built

    void init_floor_mesh(QRhiCommandBuffer* cb);
    void rebuild_floor_mesh(float y_pos);
    void cleanup_floor_mesh();

    void init_raytrace_resources(QRhiCommandBuffer* cb);
    void cleanup_raytrace_resources();
    void rebuild_raytrace_bindings();
    void rebuild_rt_post_bindings();

    // ── Voronoi Jump-Flood (density-independent nearest-seed field) ────────────
    // Seeds persist in vor_seed_ssbo_; voronoi_seed.comp integrates them (random
    // walk or image-feature tracking) and splats them into vor_map_a_. Then
    // kVorJfaPasses of voronoi_jfa.comp ping-pong A↔B, leaving the nearest-seed
    // field in vor_map_a_, which image.frag samples at binding 4.
    static constexpr int   kVorMapDim    = 1024;   // must be a power of two
    static constexpr int   kVorJfaPasses = 10;     // log2(kVorMapDim)
    static constexpr int   kVorMaxSeeds  = 8192;   // matches SEED_TOTAL in shader
    struct alignas(16) VorSeedUBO { float p0[4]; float p1[4]; float p2[4]; };
    struct alignas(16) VorJfaUBO  { float p[4]; };
    QRhiTexture*                vor_map_a_{nullptr};
    QRhiTexture*                vor_map_b_{nullptr};
    QRhiSampler*                vor_map_sampler_{nullptr};  // nearest, clamp
    QRhiBuffer*                 vor_seed_ssbo_{nullptr};
    QRhiBuffer*                 vor_seed_ubo_{nullptr};
    QRhiBuffer*                 vor_jfa_ubo_[kVorJfaPasses]{};
    QRhiShaderResourceBindings* vor_clear_bindings_{nullptr};
    QRhiShaderResourceBindings* vor_seed_bindings_{nullptr};
    QRhiShaderResourceBindings* vor_jfa_bindings_[kVorJfaPasses]{};
    QRhiComputePipeline*        vor_clear_pipeline_{nullptr};
    QRhiComputePipeline*        vor_seed_pipeline_{nullptr};
    QRhiComputePipeline*        vor_jfa_pipeline_{nullptr};
    bool                        vor_reseed_{true};
    float                       vor_time_{0.f};   // own clock so drift advances in every render mode
    void init_voronoi_resources();
    void cleanup_voronoi_resources();
    void rebuild_voronoi_seed_bindings();
    void run_voronoi_compute(QRhiCommandBuffer* cb);
    void build_rt_triangles();
    void build_bvh();
    void process_pending_scene(QRhiResourceUpdateBatch* batch);
    void update_frustum_buffers(QRhiResourceUpdateBatch* batch,
                                const QMatrix4x4& view, const QMatrix4x4& proj,
                                const QSize& size);
    void render_raytrace(QRhiCommandBuffer* cb, const QSize& scene_size, const QSize& rt_size);
};

} // namespace kaos::reactor
