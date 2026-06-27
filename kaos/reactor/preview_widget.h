#pragma once

#include "kaos/reactor/audio_frame_data.h"
#include "kaos/reactor/camera_controller.h"
#include "kaos/reactor/effect_3d_params.h"
#include "kaos/reactor/effect_params.h"
#include "kaos/reactor/scene_3d.h"

#include <QImage>
#include <QPoint>
#include <QRhiWidget>
#include <vector>

class QRhiBuffer;
class QRhiGraphicsPipeline;
class QRhiRenderBuffer;
class QRhiRenderPassDescriptor;
class QRhiSampler;
class QRhiShaderResourceBindings;
class QRhiTexture;
class QRhiTextureRenderTarget;

namespace kaos::reactor {

class PreviewWidget : public QRhiWidget {
    Q_OBJECT
public:
    explicit PreviewWidget(QWidget* parent = nullptr);

    void set_image(const QImage& image);
    void set_frame_data(const FrameData& frame, const EffectParams& params);
    void set_exporting(bool exporting);
    void set_export_resolution(QSize res);
    void set_cinematic(float zoom, float pan_x, float pan_y);
    void set_effect_order(const std::vector<int>& order);

    enum class RenderMode { k2D, k3D };
    void set_render_mode(RenderMode mode);
    void set_scene(Scene3D scene);
    void set_effect_3d_params(const Effect3DParams& p);
    void set_object_transform(const Transform3D& t);
    void set_material_override(bool active, const Material3D& mat);
    void set_key_light(const Light3D& light);
    void set_fill_light(const Light3D& light);
    void set_ambient_light(QVector3D color, float intensity);
    void update_2d_params(const EffectParams& params);

    void begin_grab();
    void end_grab();
    bool has_image() const { return !source_image_.isNull(); }

signals:
    void image_dropped(const QString& path);
    void audio_dropped(const QString& path);
    void video_dropped(const QString& path);
    void asset_3d_dropped(const QString& path);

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
    void prepare_upload();
    void rebuild_bindings();
    void rebuild_pipeline();
    void rebuild_composite_bindings();
    void rebuild_composite_pipeline();
    void init_3d_resources(QRhiCommandBuffer* cb);
    void cleanup_3d();
    void cleanup_gpu_meshes();
    void rebuild_3d_bindings();
    void rebuild_3d_pipeline();
    void rebuild_3d_fx_bindings();
    void render_3d(QRhiCommandBuffer* cb, const QSize& scene_size, const QSize& rt_size);

    // Image + effect resources
    QRhi*                       rhi_{nullptr};
    QRhiTexture*                texture_{nullptr};
    QRhiSampler*                sampler_{nullptr};
    QRhiBuffer*                 uniform_buffer_{nullptr};
    QRhiShaderResourceBindings* bindings_{nullptr};
    QRhiGraphicsPipeline*       pipeline_{nullptr};

    // Feedback / two-pass resources
    QRhiTexture*                scene_texture_{nullptr};   // current frame rendered here
    QRhiTexture*                feedback_texture_{nullptr}; // previous frame, fed back into shader
    QRhiTextureRenderTarget*    scene_rt_{nullptr};
    QRhiRenderPassDescriptor*   scene_rp_desc_{nullptr};
    QRhiShaderResourceBindings* composite_bindings_{nullptr};
    QRhiGraphicsPipeline*       composite_pipeline_{nullptr};

    QImage    source_image_{};
    QImage    pending_image_{};  // possibly Y-flipped for current backend
    QSize     export_resolution_{};
    float     image_ar_{1.f};
    float     viewport_ar_{1.f};
    float     pan_x_{0.f};
    float     pan_y_{0.f};
    float     zoom_scale_{1.f};
    QPoint    drag_last_pos_{};
    bool      y_up_in_ndc_{false};
    bool      image_dirty_{false};
    bool      exporting_{false};
    bool      grab_in_progress_{false};
    EffectUBO ubo_data_{};
    float     time_{0.f};

    RenderMode mode_{RenderMode::k2D};

    // 3D effect runtime state
    Effect3DParams effect_3d_{};
    float          beat_pulse_smooth_{0.f};
    float          shake_x_{0.f};
    float          shake_y_{0.f};

    struct GpuMesh {
        QRhiBuffer* vbuf{nullptr};
        QRhiBuffer* ibuf{nullptr};
        int         index_count{0};
        Material3D  material;
    };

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
    Scene3D              pending_scene_{};
    bool                 scene_3d_dirty_{false};
    std::vector<GpuMesh> gpu_meshes_;
    quint32              ubo_stride_3d_{0};
    std::vector<float>   fft_data_;
    CameraController     camera_ctrl_{};
    Transform3D          object_transform_{};
    Material3D           material_override_{};
    bool                 use_material_override_{false};
    Light3D              fill_light_base_{
        QVector3D{-0.577f, 0.577f, -0.577f}, QVector3D{1.f, 1.f, 1.f}, 1.f};
};

} // namespace kaos::reactor
