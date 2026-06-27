#include "kaos/reactor/preview_widget.h"

#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFile>
#include <QFileInfo>
#include <QMimeData>
#include <QMouseEvent>
#include <QSet>
#include <QSizePolicy>
#include <QWheelEvent>
#include <rhi/qrhi.h>
#include <rhi/qshader.h>

#include <algorithm>
#include <cmath>

namespace kaos::reactor {

static QImage make_placeholder() {
    QImage img(1, 1, QImage::Format_RGBA8888);
    img.fill(QColor(18, 18, 18, 255));
    return img;
}

static QShader load_shader(const char* filename) {
    QFile file(QString(":/shaders/") + filename);
    if (!file.open(QIODevice::ReadOnly))
        qFatal("Cannot open shader resource: %s", filename);
    const QShader shader = QShader::fromSerialized(file.readAll());
    if (!shader.isValid())
        qFatal("Invalid shader resource: %s", filename);
    return shader;
}

static bool is_image_file(const QString& path) {
    static const QSet<QString> exts{
        "png", "jpg", "jpeg", "bmp", "tiff", "tif"};
    return exts.contains(QFileInfo(path).suffix().toLower());
}

static bool is_audio_file(const QString& path) {
    static const QSet<QString> exts{
        "wav", "flac", "mp3", "ogg", "aiff", "aif"};
    return exts.contains(QFileInfo(path).suffix().toLower());
}

static bool is_video_file(const QString& path) {
    static const QSet<QString> exts{
        "mp4", "mkv", "avi", "mov", "webm", "wmv"};
    return exts.contains(QFileInfo(path).suffix().toLower());
}

static bool is_3d_asset_file(const QString& path) {
    static const QSet<QString> exts{"gltf", "glb", "obj"};
    return exts.contains(QFileInfo(path).suffix().toLower());
}

PreviewWidget::PreviewWidget(QWidget* parent) : QRhiWidget(parent) {
    setMinimumSize(640, 360);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setAcceptDrops(true);
    ubo_data_.zoom_scale = 1.f;
}

void PreviewWidget::set_image(const QImage& image) {
    source_image_ = image.convertToFormat(QImage::Format_RGBA8888);
    image_ar_ = source_image_.height() > 0
        ? float(source_image_.width()) / float(source_image_.height()) : 1.f;
    ubo_data_.image_ar = image_ar_;
    prepare_upload();
    image_dirty_ = true;
    update();
}

void PreviewWidget::set_frame_data(const FrameData& frame, const EffectParams& params) {
    ubo_data_.rms                    = frame.rms;
    ubo_data_.bass                   = frame.bass;
    ubo_data_.mid                    = frame.mid;
    ubo_data_.treble                 = frame.treble;
    ubo_data_.spectral_centroid      = frame.spectral_centroid;
    ubo_data_.spectral_flux          = frame.spectral_flux;
    ubo_data_.beat                   = frame.beat  ? 1.f : 0.f;
    ubo_data_.onset                  = frame.onset ? 1.f : 0.f;
    ubo_data_.zoom_intensity         = params.zoom_intensity;
    ubo_data_.wave_intensity         = params.wave_intensity;
    ubo_data_.hue_shift_intensity    = params.hue_shift_intensity;
    ubo_data_.glitch_intensity       = params.glitch_intensity;
    ubo_data_.glow_intensity         = params.glow_intensity;
    ubo_data_.displacement_intensity = params.displacement_intensity;
    ubo_data_.perlin_intensity       = params.perlin_intensity;
    ubo_data_.warp_scale             = params.warp_scale;
    ubo_data_.brightness_intensity   = params.brightness_intensity;
    ubo_data_.saturation_intensity   = params.saturation_intensity;
    ubo_data_.vignette_intensity     = params.vignette_intensity;
    ubo_data_.chromatic_intensity    = params.chromatic_intensity;
    ubo_data_.film_grain_intensity   = params.film_grain_intensity;
    ubo_data_.pixelate_intensity     = params.pixelate_intensity;
    ubo_data_.edge_glow_intensity    = params.edge_glow_intensity;
    ubo_data_.morph_intensity        = params.morph_intensity;
    ubo_data_.barrel_intensity       = params.barrel_intensity;
    ubo_data_.kaleidoscope_intensity = params.kaleidoscope_intensity;
    ubo_data_.polar_intensity        = params.polar_intensity;
    ubo_data_.ripple_intensity       = params.ripple_intensity;
    ubo_data_.posterize_intensity    = params.posterize_intensity;
    ubo_data_.solarize_intensity     = params.solarize_intensity;
    ubo_data_.channel_swap_intensity = params.channel_swap_intensity;
    ubo_data_.duotone_intensity      = params.duotone_intensity;
    ubo_data_.emboss_intensity       = params.emboss_intensity;
    ubo_data_.scanline_intensity     = params.scanline_intensity;
    ubo_data_.feedback_intensity     = params.feedback_intensity;
    ubo_data_.zoom_feedback          = params.zoom_feedback;
    ubo_data_.wave_feedback          = params.wave_feedback;
    ubo_data_.hue_shift_feedback     = params.hue_shift_feedback;
    ubo_data_.glitch_feedback        = params.glitch_feedback;
    ubo_data_.glow_feedback          = params.glow_feedback;
    ubo_data_.displacement_feedback  = params.displacement_feedback;
    ubo_data_.perlin_feedback        = params.perlin_feedback;
    ubo_data_.brightness_feedback    = params.brightness_feedback;
    ubo_data_.saturation_feedback    = params.saturation_feedback;
    ubo_data_.vignette_feedback      = params.vignette_feedback;
    ubo_data_.chromatic_feedback     = params.chromatic_feedback;
    ubo_data_.film_grain_feedback    = params.film_grain_feedback;
    ubo_data_.pixelate_feedback      = params.pixelate_feedback;
    ubo_data_.edge_glow_feedback     = params.edge_glow_feedback;
    ubo_data_.morph_feedback         = params.morph_feedback;
    ubo_data_.barrel_feedback        = params.barrel_feedback;
    ubo_data_.kaleidoscope_feedback  = params.kaleidoscope_feedback;
    ubo_data_.polar_feedback         = params.polar_feedback;
    ubo_data_.ripple_feedback        = params.ripple_feedback;
    ubo_data_.posterize_feedback     = params.posterize_feedback;
    ubo_data_.solarize_feedback      = params.solarize_feedback;
    ubo_data_.channel_swap_feedback  = params.channel_swap_feedback;
    ubo_data_.duotone_feedback       = params.duotone_feedback;
    ubo_data_.emboss_feedback        = params.emboss_feedback;
    ubo_data_.scanline_feedback          = params.scanline_feedback;
    ubo_data_.julia_intensity            = params.julia_intensity;
    ubo_data_.julia_feedback             = params.julia_feedback;
    ubo_data_.julia_cx                   = params.julia_cx;
    ubo_data_.julia_cy                   = params.julia_cy;
    ubo_data_.burning_ship_intensity     = params.burning_ship_intensity;
    ubo_data_.burning_ship_feedback      = params.burning_ship_feedback;
    ubo_data_.newton_intensity           = params.newton_intensity;
    ubo_data_.newton_feedback            = params.newton_feedback;
    ubo_data_.twist_intensity            = params.twist_intensity;
    ubo_data_.twist_feedback             = params.twist_feedback;
    ubo_data_.shatter_intensity          = params.shatter_intensity;
    ubo_data_.shatter_feedback           = params.shatter_feedback;
    ubo_data_.mirror_intensity           = params.mirror_intensity;
    ubo_data_.mirror_feedback            = params.mirror_feedback;
    ubo_data_.tunnel_intensity           = params.tunnel_intensity;
    ubo_data_.tunnel_feedback            = params.tunnel_feedback;
    ubo_data_.julia_scale                = params.julia_scale;
    ubo_data_.burning_ship_scale         = params.burning_ship_scale;
    ubo_data_.newton_scale               = params.newton_scale;

    ubo_3d_.audio[0] = frame.rms;
    ubo_3d_.audio[1] = frame.bass;
    ubo_3d_.audio[2] = frame.beat  ? 1.f : 0.f;
    ubo_3d_.audio[3] = frame.onset ? 1.f : 0.f;

    ubo_3d_.audio2[0] = frame.mid;
    ubo_3d_.audio2[1] = frame.treble;
    ubo_3d_.audio2[2] = frame.spectral_centroid;
    ubo_3d_.audio2[3] = frame.spectral_flux;

    // Normalize spectrum into 512 bins for FFT SSBO upload.
    {
        static constexpr int kBins = 512;
        fft_data_.resize(kBins, 0.f);
        const int n = std::min(kBins, int(frame.spectrum.size()));
        float peak = 1e-6f;
        for (int i = 0; i < n; ++i) peak = std::max(peak, frame.spectrum[i]);
        for (int i = 0; i < n;    ++i) fft_data_[i] = frame.spectrum[i] / peak;
        for (int i = n; i < kBins; ++i) fft_data_[i] = 0.f;
    }

    // Fill light — direction and color from user config, intensity constant.
    ubo_3d_.light2_dir[0] = fill_light_base_.direction.x();
    ubo_3d_.light2_dir[1] = fill_light_base_.direction.y();
    ubo_3d_.light2_dir[2] = fill_light_base_.direction.z();
    ubo_3d_.light2_dir[3] = 0.f;
    ubo_3d_.light2_color[0] = fill_light_base_.color.x();
    ubo_3d_.light2_color[1] = fill_light_base_.color.y();
    ubo_3d_.light2_color[2] = fill_light_base_.color.z();
    ubo_3d_.light2_color[3] = fill_light_base_.intensity * (1.f + effect_3d_.fill_light_intensity);

    // Emissive — warm amber glow on beat, decays exponentially.
    if (frame.beat) beat_pulse_smooth_ = 1.f;
    else            beat_pulse_smooth_ *= 0.8f;

    ubo_3d_.emissive[0] = 1.0f;
    ubo_3d_.emissive[1] = 0.7f;
    ubo_3d_.emissive[2] = 0.2f;
    ubo_3d_.emissive[3] = beat_pulse_smooth_;

    // Camera shake — jitter resets on beat, decays between beats.
    if (frame.beat) {
        shake_x_ = (frame.spectral_centroid * 2.f - 1.f) * effect_3d_.shake_amount;
        shake_y_ = (frame.spectral_flux     * 2.f - 1.f) * effect_3d_.shake_amount;
    } else {
        shake_x_ *= 0.7f;
        shake_y_ *= 0.7f;
    }

    ubo_3d_.params[0] = beat_pulse_smooth_ * effect_3d_.beat_pulse_amount;
    ubo_3d_.params[1] = effect_3d_.disp_scale;
    ubo_3d_.params[2] = effect_3d_.emissive_intensity;
    ubo_3d_.params[3] = effect_3d_.treble_roughness;
}

// ── QRhiWidget lifecycle ──────────────────────────────────────────────────────

void PreviewWidget::prepare_upload() {
    // Y-flip: Vulkan NDC has Y-down so (0,0) is top-left — no flip needed.
    // OpenGL NDC has Y-up so (0,0) maps to bottom-left — flip required.
    if (!source_image_.isNull() && rhi_)
        pending_image_ = rhi_->isYUpInNDC()
            ? source_image_.flipped(Qt::Vertical)
            : source_image_;
    else
        pending_image_ = source_image_;
}

void PreviewWidget::initialize(QRhiCommandBuffer* cb) {
    rhi_ = rhi();
    y_up_in_ndc_ = rhi_->isYUpInNDC();
    cleanup();

    // Re-compute Y-flip now that we know the backend.
    prepare_upload();

    const QImage& initial = pending_image_.isNull() ? make_placeholder() : pending_image_;

    texture_ = rhi_->newTexture(QRhiTexture::RGBA8, initial.size(), 1);
    texture_->create();

    sampler_ = rhi_->newSampler(QRhiSampler::Linear, QRhiSampler::Linear,
                                QRhiSampler::None,
                                QRhiSampler::ClampToEdge, QRhiSampler::ClampToEdge);
    sampler_->create();

    uniform_buffer_ = rhi_->newBuffer(QRhiBuffer::Dynamic,
                                      QRhiBuffer::UniformBuffer,
                                      sizeof(EffectUBO));
    uniform_buffer_->create();

    // Feedback / two-pass resources — sized to match the current render target.
    const QSize fb_size = renderTarget()->pixelSize();

    scene_texture_ = rhi_->newTexture(QRhiTexture::RGBA8, fb_size, 1,
                                      QRhiTexture::RenderTarget |
                                      QRhiTexture::UsedAsTransferSource);
    scene_texture_->create();

    feedback_texture_ = rhi_->newTexture(QRhiTexture::RGBA8, fb_size, 1);
    feedback_texture_->create();

    scene_rt_       = rhi_->newTextureRenderTarget({scene_texture_});
    scene_rp_desc_  = scene_rt_->newCompatibleRenderPassDescriptor();
    scene_rt_->setRenderPassDescriptor(scene_rp_desc_);
    scene_rt_->create();

    rebuild_bindings();
    rebuild_pipeline();
    rebuild_composite_bindings();
    rebuild_composite_pipeline();

    // Black-fill feedback so first frame has no garbage contribution.
    QImage black(fb_size, QImage::Format_RGBA8888);
    black.fill(Qt::black);

    scene_3d_cap_ = rhi_->newTexture(QRhiTexture::RGBA8, fb_size, 1,
                                      QRhiTexture::UsedAsTransferSource);
    scene_3d_cap_->create();

    auto* batch = rhi_->nextResourceUpdateBatch();
    batch->uploadTexture(texture_, initial);
    batch->uploadTexture(feedback_texture_, black);
    batch->uploadTexture(scene_3d_cap_, black);
    batch->updateDynamicBuffer(uniform_buffer_, 0, sizeof(EffectUBO), &ubo_data_);
    cb->resourceUpdate(batch);

    image_dirty_ = false;

    init_3d_resources(cb);
    rebuild_3d_fx_bindings();
}

void PreviewWidget::set_effect_order(const std::vector<int>& order) {
    auto n = static_cast<int>(order.size());
    ubo_data_.effect_order[0] = static_cast<float>(n);
    for (int i = 0; i < n && i + 1 < 36; i++)
        ubo_data_.effect_order[i + 1] = static_cast<float>(order[i]);
}

void PreviewWidget::set_cinematic(float zoom, float pan_x, float pan_y) {
    ubo_data_.cinematic_zoom  = zoom;
    ubo_data_.cinematic_pan_x = pan_x;
    ubo_data_.cinematic_pan_y = y_up_in_ndc_ ? -pan_y : pan_y;
}

void PreviewWidget::begin_grab() { grab_in_progress_ = true; }
void PreviewWidget::end_grab()   { grab_in_progress_ = false; }

void PreviewWidget::render(QRhiCommandBuffer* cb) {
    // Block viewport renders that race with export grabs. setUpdatesEnabled(false)
    // suppresses Qt paint events but the compositor can still invoke render() when
    // a sibling widget (e.g. the progress dialog) repaints the parent window. If
    // both a compositor render and grabFramebuffer() record into the same command
    // buffer concurrently the GPU driver crashes. Only allow a full render when we
    // are explicitly inside a begin_grab()/end_grab() bracket.
    if (mode_ == RenderMode::k3D) {
        const QSize scene_size = scene_rt_->pixelSize();
        const QSize rt_size    = renderTarget()->pixelSize();
        render_3d(cb, scene_size, rt_size);
        if (!exporting_) update();
        return;
    }

    if (exporting_ && !grab_in_progress_) {
        cb->beginPass(renderTarget(), QColor(0, 0, 0), {1.0f, 0}, nullptr);
        cb->endPass();
        return;
    }

    time_ += 1.f / 60.f;
    ubo_data_.time = time_;

    // Compute viewport first so fb_uv_* fields are set before the UBO upload.
    const QSize scene_size = scene_rt_->pixelSize();
    QRhiViewport viewport{0, 0, float(scene_size.width()), float(scene_size.height())};
    ubo_data_.fb_uv_offset_x = 0.f;
    ubo_data_.fb_uv_offset_y = 0.f;
    ubo_data_.fb_uv_scale_x  = 1.f;
    ubo_data_.fb_uv_scale_y  = 1.f;
    if (!exporting_ && export_resolution_.isValid()) {
        const float target_ar = float(export_resolution_.width()) / float(export_resolution_.height());
        const float widget_ar = float(scene_size.width()) / float(scene_size.height());
        float vp_w, vp_h, vp_x, vp_y;
        if (widget_ar > target_ar) {
            vp_h = float(scene_size.height());
            vp_w = vp_h * target_ar;
            vp_x = (float(scene_size.width()) - vp_w) * 0.5f;
            vp_y = 0.f;
        } else {
            vp_w = float(scene_size.width());
            vp_h = vp_w / target_ar;
            vp_x = 0.f;
            vp_y = (float(scene_size.height()) - vp_h) * 0.5f;
        }
        viewport = {vp_x, vp_y, vp_w, vp_h};
        ubo_data_.fb_uv_offset_x = vp_x / float(scene_size.width());
        ubo_data_.fb_uv_offset_y = vp_y / float(scene_size.height());
        ubo_data_.fb_uv_scale_x  = vp_w / float(scene_size.width());
        ubo_data_.fb_uv_scale_y  = vp_h / float(scene_size.height());
    }

    auto* batch = rhi_->nextResourceUpdateBatch();

    if (image_dirty_ && !pending_image_.isNull()) {
        if (texture_->pixelSize() != pending_image_.size()) {
            delete texture_;
            texture_ = rhi_->newTexture(QRhiTexture::RGBA8, pending_image_.size(), 1);
            texture_->create();
            rebuild_bindings();
        }
        batch->uploadTexture(texture_, pending_image_);
        image_dirty_ = false;
    }

    batch->updateDynamicBuffer(uniform_buffer_, 0, sizeof(EffectUBO), &ubo_data_);

    // ── Pass 1: render scene (effects + feedback) into scene_texture_ ────────────
    cb->beginPass(scene_rt_, QColor(0, 0, 0), {1.0f, 0}, batch);
    cb->setGraphicsPipeline(pipeline_);
    cb->setViewport(viewport);
    cb->setShaderResources(bindings_);
    cb->draw(6);
    cb->endPass();

    // ── Copy scene → feedback for next frame ─────────────────────────────────────
    auto* copy_batch = rhi_->nextResourceUpdateBatch();
    copy_batch->copyTexture(feedback_texture_, scene_texture_);
    cb->resourceUpdate(copy_batch);

    // ── Pass 2: composite scene_texture_ onto the widget's render target ─────────
    const QSize rt_size = renderTarget()->pixelSize();
    cb->beginPass(renderTarget(), QColor(0, 0, 0), {1.0f, 0}, nullptr);
    cb->setGraphicsPipeline(composite_pipeline_);
    cb->setViewport({0, 0, float(rt_size.width()), float(rt_size.height())});
    cb->setShaderResources(composite_bindings_);
    cb->draw(6);
    cb->endPass();

    if (!exporting_)
        update();
}

void PreviewWidget::set_exporting(bool exporting) {
    exporting_ = exporting;
    setUpdatesEnabled(!exporting);
    if (!exporting)
        update();
}

void PreviewWidget::set_export_resolution(QSize res) {
    export_resolution_ = res;
    viewport_ar_ = (res.isValid() && res.height() > 0)
        ? float(res.width()) / float(res.height()) : image_ar_;
    ubo_data_.viewport_ar = viewport_ar_;
    update();
}

void PreviewWidget::dragEnterEvent(QDragEnterEvent* event) {
    if (exporting_) return;
    if (!event->mimeData()->hasUrls())
        return;
    for (const QUrl& url : event->mimeData()->urls()) {
        const QString path = url.toLocalFile();
        if (is_image_file(path) || is_audio_file(path) || is_video_file(path)
                || (mode_ == RenderMode::k3D && is_3d_asset_file(path))) {
            event->acceptProposedAction();
            return;
        }
    }
}

void PreviewWidget::dropEvent(QDropEvent* event) {
    if (exporting_) return;
    for (const QUrl& url : event->mimeData()->urls()) {
        const QString path = url.toLocalFile();
        if (mode_ == RenderMode::k3D && is_3d_asset_file(path)) {
            emit asset_3d_dropped(path);
            event->acceptProposedAction();
            return;
        }
        if (is_image_file(path)) {
            emit image_dropped(path);
            event->acceptProposedAction();
            return;
        }
        if (is_audio_file(path)) {
            emit audio_dropped(path);
            event->acceptProposedAction();
            return;
        }
        if (is_video_file(path)) {
            emit video_dropped(path);
            event->acceptProposedAction();
            return;
        }
    }
}

void PreviewWidget::mousePressEvent(QMouseEvent* event) {
    if (exporting_) return;
    if (mode_ == RenderMode::k3D) {
        camera_ctrl_.set_viewport_size(size());
        if (event->button() == Qt::LeftButton)
            camera_ctrl_.mouse_press(event->pos());
        if (event->button() == Qt::RightButton)
            camera_ctrl_.mouse_press_right(event->pos());
        return;
    }
    if (event->button() == Qt::LeftButton)
        drag_last_pos_ = event->pos();
}

void PreviewWidget::mouseMoveEvent(QMouseEvent* event) {
    if (exporting_) return;
    if (mode_ == RenderMode::k3D) {
        if (event->buttons() & Qt::LeftButton) {
            camera_ctrl_.mouse_move(event->pos(), scene_3d_.camera);
            update();
        }
        if (event->buttons() & Qt::RightButton) {
            camera_ctrl_.mouse_move_right(event->pos(), scene_3d_.camera);
            update();
        }
        return;
    }
    if (!(event->buttons() & Qt::LeftButton))
        return;
    const QPoint delta = event->pos() - drag_last_pos_;
    drag_last_pos_ = event->pos();

    const float y_sign = y_up_in_ndc_ ? -1.f : 1.f;
    pan_x_ += float(delta.x())          / (float(width())  * zoom_scale_);
    pan_y_ += y_sign * float(delta.y()) / (float(height()) * zoom_scale_);
    ubo_data_.pan_x = pan_x_;
    ubo_data_.pan_y = pan_y_;
    update();
}

void PreviewWidget::mouseReleaseEvent(QMouseEvent* event) {
    if (exporting_) return;
    if (mode_ == RenderMode::k3D) {
        if (event->button() == Qt::LeftButton)
            camera_ctrl_.mouse_release();
        if (event->button() == Qt::RightButton)
            camera_ctrl_.mouse_release_right();
        return;
    }
    if (event->button() == Qt::LeftButton)
        drag_last_pos_ = {};
}

void PreviewWidget::wheelEvent(QWheelEvent* event) {
    if (exporting_) return;
    if (mode_ == RenderMode::k3D) {
        camera_ctrl_.wheel(float(event->angleDelta().y()) / 120.f, scene_3d_.camera);
        update();
        return;
    }
    const float steps = float(event->angleDelta().y()) / 120.f;
    zoom_scale_ = std::clamp(zoom_scale_ * std::pow(1.15f, steps), 0.1f, 20.f);
    ubo_data_.zoom_scale = zoom_scale_;
    update();
}

void PreviewWidget::set_render_mode(RenderMode mode) {
    mode_ = mode;
    update();
}

void PreviewWidget::set_scene(Scene3D scene) {
    const float d = std::max(scene.camera.distance, 0.1f);
    camera_ctrl_.set_distance_limits(d * 0.01f, d * 20.f);
    pending_scene_  = std::move(scene);
    scene_3d_dirty_ = true;
    update();
}

void PreviewWidget::set_effect_3d_params(const Effect3DParams& p) {
    effect_3d_ = p;
}

void PreviewWidget::set_object_transform(const Transform3D& t) {
    object_transform_ = t;
    update();
}

void PreviewWidget::set_material_override(bool active, const Material3D& mat) {
    use_material_override_ = active;
    material_override_     = mat;
    update();
}

void PreviewWidget::set_key_light(const Light3D& light) {
    scene_3d_.light = light;
    update();
}

void PreviewWidget::set_fill_light(const Light3D& light) {
    fill_light_base_ = light;
    ubo_3d_.light2_dir[0] = light.direction.x();
    ubo_3d_.light2_dir[1] = light.direction.y();
    ubo_3d_.light2_dir[2] = light.direction.z();
    ubo_3d_.light2_dir[3] = 0.f;
    ubo_3d_.light2_color[0] = light.color.x();
    ubo_3d_.light2_color[1] = light.color.y();
    ubo_3d_.light2_color[2] = light.color.z();
    ubo_3d_.light2_color[3] = light.intensity * (1.f + effect_3d_.fill_light_intensity);
    update();
}

void PreviewWidget::set_ambient_light(QVector3D color, float intensity) {
    ubo_3d_.ambient[0] = color.x();
    ubo_3d_.ambient[1] = color.y();
    ubo_3d_.ambient[2] = color.z();
    ubo_3d_.ambient[3] = intensity;
    update();
}

void PreviewWidget::releaseResources() {
    cleanup();
    rhi_ = nullptr;
}

// ── 3D helpers ────────────────────────────────────────────────────────────────

void PreviewWidget::init_3d_resources(QRhiCommandBuffer* cb) {
    ubo_stride_3d_ = quint32(
        (sizeof(Scene3DUBO) + rhi_->ubufAlignment() - 1)
        / rhi_->ubufAlignment() * rhi_->ubufAlignment());

    uniform_buffer_3d_ = rhi_->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer,
                                          ubo_stride_3d_);
    uniform_buffer_3d_->create();

    fft_ssbo_ = rhi_->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::StorageBuffer,
                                 512 * sizeof(float));
    fft_ssbo_->create();
    fft_data_.assign(512, 0.f);

    const QSize fb_size = renderTarget()->pixelSize();
    depth_buf_ = rhi_->newRenderBuffer(QRhiRenderBuffer::DepthStencil, fb_size, 1);
    depth_buf_->create();

    QRhiTextureRenderTargetDescription desc;
    desc.setColorAttachments({ QRhiColorAttachment(scene_texture_) });
    desc.setDepthStencilBuffer(depth_buf_);
    scene_3d_rt_ = rhi_->newTextureRenderTarget(desc);
    scene_3d_rp_desc_ = scene_3d_rt_->newCompatibleRenderPassDescriptor();
    scene_3d_rt_->setRenderPassDescriptor(scene_3d_rp_desc_);
    scene_3d_rt_->create();

    rebuild_3d_bindings();
    rebuild_3d_pipeline();

    // Seed with placeholder sphere only on first init when no scene exists yet.
    // On subsequent inits (window resize / context loss) preserve the existing
    // scene and camera — just mark GPU buffers as stale.
    if (scene_3d_.meshes.empty() && pending_scene_.meshes.empty())
        pending_scene_.meshes = {make_sphere()};
    scene_3d_dirty_ = true;

    auto* batch = rhi_->nextResourceUpdateBatch();
    batch->updateDynamicBuffer(uniform_buffer_3d_, 0, sizeof(Scene3DUBO), &ubo_3d_);
    cb->resourceUpdate(batch);
}

void PreviewWidget::cleanup_gpu_meshes() {
    for (auto& m : gpu_meshes_) {
        delete m.vbuf;
        delete m.ibuf;
    }
    gpu_meshes_.clear();
}

void PreviewWidget::cleanup_3d() {
    cleanup_gpu_meshes();
    delete pipeline_3d_;       pipeline_3d_        = nullptr;
    delete bindings_3d_;       bindings_3d_        = nullptr;
    delete scene_3d_rp_desc_;  scene_3d_rp_desc_   = nullptr;
    delete scene_3d_rt_;       scene_3d_rt_         = nullptr;
    delete depth_buf_;         depth_buf_           = nullptr;
    delete fft_ssbo_;          fft_ssbo_            = nullptr;
    delete uniform_buffer_3d_; uniform_buffer_3d_   = nullptr;
}

void PreviewWidget::rebuild_3d_bindings() {
    delete bindings_3d_;
    bindings_3d_ = rhi_->newShaderResourceBindings();
    bindings_3d_->setBindings({
        QRhiShaderResourceBinding::uniformBufferWithDynamicOffset(
            0,
            QRhiShaderResourceBinding::VertexStage |
            QRhiShaderResourceBinding::FragmentStage,
            uniform_buffer_3d_,
            sizeof(Scene3DUBO)),
        QRhiShaderResourceBinding::bufferLoad(
            1,
            QRhiShaderResourceBinding::VertexStage,
            fft_ssbo_),
    });
    bindings_3d_->create();
}

void PreviewWidget::rebuild_3d_pipeline() {
    delete pipeline_3d_;
    pipeline_3d_ = rhi_->newGraphicsPipeline();
    pipeline_3d_->setShaderStages({
        { QRhiShaderStage::Vertex,   load_shader("pbr.vert.qsb") },
        { QRhiShaderStage::Fragment, load_shader("pbr.frag.qsb") },
    });

    QRhiVertexInputLayout input_layout;
    input_layout.setBindings({ QRhiVertexInputBinding(sizeof(Vertex3D)) });
    input_layout.setAttributes({
        QRhiVertexInputAttribute(0, 0, QRhiVertexInputAttribute::Float3,
                                 offsetof(Vertex3D, x)),
        QRhiVertexInputAttribute(0, 1, QRhiVertexInputAttribute::Float3,
                                 offsetof(Vertex3D, nx)),
        QRhiVertexInputAttribute(0, 2, QRhiVertexInputAttribute::Float2,
                                 offsetof(Vertex3D, u)),
    });
    pipeline_3d_->setVertexInputLayout(input_layout);
    pipeline_3d_->setShaderResourceBindings(bindings_3d_);
    pipeline_3d_->setRenderPassDescriptor(scene_3d_rp_desc_);
    pipeline_3d_->setTopology(QRhiGraphicsPipeline::Triangles);
    pipeline_3d_->setCullMode(QRhiGraphicsPipeline::None);
    pipeline_3d_->setDepthTest(true);
    pipeline_3d_->setDepthWrite(true);
    pipeline_3d_->setDepthOp(QRhiGraphicsPipeline::Less);
    pipeline_3d_->create();
}

void PreviewWidget::render_3d(QRhiCommandBuffer* cb, const QSize& scene_size, const QSize& rt_size) {
    auto* batch = rhi_->nextResourceUpdateBatch();

    // Upload new scene geometry if pending.
    if (scene_3d_dirty_) {
        scene_3d_dirty_ = false;
        // pending_scene_ is empty on GPU context restore (window resize) —
        // keep the existing scene data and camera, just rebuild GPU buffers.
        if (!pending_scene_.meshes.empty()) {
            scene_3d_ = std::move(pending_scene_);
            pending_scene_ = {};
        }

        // Rebuild GPU mesh buffers.
        cleanup_gpu_meshes();
        for (const auto& mesh : scene_3d_.meshes) {
            GpuMesh gm;
            gm.index_count = int(mesh.indices.size());
            gm.material    = mesh.material;

            gm.vbuf = rhi_->newBuffer(QRhiBuffer::Immutable, QRhiBuffer::VertexBuffer,
                                      quint32(mesh.vertices.size() * sizeof(Vertex3D)));
            gm.vbuf->create();

            gm.ibuf = rhi_->newBuffer(QRhiBuffer::Immutable, QRhiBuffer::IndexBuffer,
                                      quint32(mesh.indices.size() * sizeof(uint32_t)));
            gm.ibuf->create();

            batch->uploadStaticBuffer(gm.vbuf, mesh.vertices.data());
            batch->uploadStaticBuffer(gm.ibuf, mesh.indices.data());

            gpu_meshes_.push_back(std::move(gm));
        }

        // Resize the uniform buffer to hold all meshes (N * stride).
        int n = std::max(1, int(gpu_meshes_.size()));
        delete uniform_buffer_3d_;
        uniform_buffer_3d_ = rhi_->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer,
                                              quint32(n) * ubo_stride_3d_);
        uniform_buffer_3d_->create();
        rebuild_3d_bindings();
        rebuild_3d_pipeline();
    }

    // Build per-frame shared state.
    QMatrix4x4 model;
    model.setToIdentity();
    model.translate(object_transform_.position);
    model.rotate(object_transform_.yaw,   0.f, 1.f, 0.f);
    model.rotate(object_transform_.pitch, 1.f, 0.f, 0.f);
    model.rotate(object_transform_.roll,  0.f, 0.f, 1.f);
    model.scale(object_transform_.scale * (1.f + beat_pulse_smooth_ * effect_3d_.beat_pulse_amount));
    QMatrix4x4 view = scene_3d_.camera.view_matrix();
    if (std::abs(shake_x_) > 1e-5f || std::abs(shake_y_) > 1e-5f) {
        QMatrix4x4 shake;
        shake.setToIdentity();
        shake.translate(shake_x_, shake_y_, 0.f);
        view = shake * view;
    }
    QMatrix4x4 proj;
    const float cam_dist = std::max(scene_3d_.camera.distance, 0.1f);
    proj.perspective(scene_3d_.camera.fov_y,
                     float(scene_size.width()) / float(scene_size.height()),
                     cam_dist * 0.01f, cam_dist * 10.f);
    proj = rhi_->clipSpaceCorrMatrix() * proj;

    QVector3D cam_pos = scene_3d_.camera.position();

    // Start from ubo_3d_ so audio, audio2, fill light, emissive, params, and
    // ambient are all current (set by set_frame_data / set_fill_light /
    // set_ambient_light). Override only the per-frame computed fields below.
    Scene3DUBO base = ubo_3d_;
    const float* md = model.constData(); std::copy(md, md + 16, base.model);
    const float* vd = view.constData();  std::copy(vd, vd + 16, base.view);
    const float* pd = proj.constData();  std::copy(pd, pd + 16, base.proj);

    base.camera_pos[0] = cam_pos.x();
    base.camera_pos[1] = cam_pos.y();
    base.camera_pos[2] = cam_pos.z();
    base.camera_pos[3] = 0.f;

    base.light_dir[0] = scene_3d_.light.direction.x();
    base.light_dir[1] = scene_3d_.light.direction.y();
    base.light_dir[2] = scene_3d_.light.direction.z();
    base.light_dir[3] = 0.f;

    base.light_color[0] = scene_3d_.light.color.x();
    base.light_color[1] = scene_3d_.light.color.y();
    base.light_color[2] = scene_3d_.light.color.z();
    base.light_color[3] = scene_3d_.light.intensity;

    // Recompute fill light intensity in case effect params changed since last
    // set_frame_data call (e.g. slider moved while not playing).
    base.light2_color[3] = fill_light_base_.intensity * (1.f + effect_3d_.fill_light_intensity);

    // Recompute effect params so slider changes take effect without audio.
    base.params[0] = beat_pulse_smooth_ * effect_3d_.beat_pulse_amount;
    base.params[1] = effect_3d_.disp_scale;
    base.params[2] = effect_3d_.emissive_intensity;
    base.params[3] = effect_3d_.treble_roughness;

    // Upload per-mesh UBOs (differ only in albedo/material).
    if (!gpu_meshes_.empty()) {
        for (int i = 0; i < int(gpu_meshes_.size()); ++i) {
            Scene3DUBO ubo = base;
            const Material3D& mat = (use_material_override_ && !gpu_meshes_.empty())
                ? material_override_ : gpu_meshes_[i].material;
            ubo.albedo[0] = mat.albedo.x();
            ubo.albedo[1] = mat.albedo.y();
            ubo.albedo[2] = mat.albedo.z();
            ubo.albedo[3] = 1.f;
            ubo.material[0] = mat.metallic;
            ubo.material[1] = mat.roughness;
            ubo.material[2] = 1.f;
            ubo.material[3] = 0.f;
            batch->updateDynamicBuffer(uniform_buffer_3d_,
                                       quint32(i) * ubo_stride_3d_,
                                       sizeof(Scene3DUBO), &ubo);
        }
    } else {
        // Placeholder UBO when there are no meshes yet.
        batch->updateDynamicBuffer(uniform_buffer_3d_, 0, sizeof(Scene3DUBO), &base);
    }

    // Upload FFT bins (normalized in set_frame_data) for per-vertex displacement.
    if (!fft_data_.empty())
        batch->updateDynamicBuffer(fft_ssbo_, 0,
                                   quint32(fft_data_.size()) * sizeof(float),
                                   fft_data_.data());

    // Pass 1: render all meshes into scene_texture_ (with depth).
    cb->beginPass(scene_3d_rt_, QColor(0, 0, 0), {1.0f, 0}, batch);
    cb->setGraphicsPipeline(pipeline_3d_);
    cb->setViewport({0.f, 0.f, float(scene_size.width()), float(scene_size.height())});

    for (int i = 0; i < int(gpu_meshes_.size()); ++i) {
        QRhiCommandBuffer::DynamicOffset offset{0, quint32(i) * ubo_stride_3d_};
        cb->setShaderResources(bindings_3d_, 1, &offset);
        QRhiCommandBuffer::VertexInput vb{gpu_meshes_[i].vbuf, 0};
        cb->setVertexInput(0, 1, &vb, gpu_meshes_[i].ibuf, 0, QRhiCommandBuffer::IndexUInt32);
        cb->drawIndexed(gpu_meshes_[i].index_count);
    }

    cb->endPass();

    // Pass 2: apply 2D effects on top of the 3D render.
    // Capture the 3D output before the 2D pass overwrites scene_texture_.
    if (bindings_3d_fx_) {
        time_ += 1.f / 60.f;
        ubo_data_.time = time_;
        // The 3D scene is already rendered at the correct aspect ratio for the
        // viewport — set image_ar == viewport_ar so the shader's aspect-ratio
        // letterbox logic is a no-op and doesn't distort the rendered geometry.
        const float scene_ar = float(scene_size.width()) / float(scene_size.height());
        const float saved_image_ar   = ubo_data_.image_ar;
        const float saved_viewport_ar = ubo_data_.viewport_ar;
        ubo_data_.image_ar   = scene_ar;
        ubo_data_.viewport_ar = scene_ar;
        auto* cap_batch = rhi_->nextResourceUpdateBatch();
        cap_batch->copyTexture(scene_3d_cap_, scene_texture_);
        cap_batch->updateDynamicBuffer(uniform_buffer_, 0, sizeof(EffectUBO), &ubo_data_);
        ubo_data_.image_ar   = saved_image_ar;
        ubo_data_.viewport_ar = saved_viewport_ar;
        cb->resourceUpdate(cap_batch);

        cb->beginPass(scene_rt_, QColor(0, 0, 0), {1.0f, 0}, nullptr);
        cb->setGraphicsPipeline(pipeline_);
        cb->setViewport({0.f, 0.f, float(scene_size.width()), float(scene_size.height())});
        cb->setShaderResources(bindings_3d_fx_);
        cb->draw(6);
        cb->endPass();
    }

    // Copy scene_texture_ → feedback_texture_ for trails/feedback next frame.
    auto* copy_batch = rhi_->nextResourceUpdateBatch();
    copy_batch->copyTexture(feedback_texture_, scene_texture_);
    cb->resourceUpdate(copy_batch);

    // Pass 3: composite scene_texture_ onto the widget render target.
    cb->beginPass(renderTarget(), QColor(0, 0, 0), {1.0f, 0}, nullptr);
    cb->setGraphicsPipeline(composite_pipeline_);
    cb->setViewport({0.f, 0.f, float(rt_size.width()), float(rt_size.height())});
    cb->setShaderResources(composite_bindings_);
    cb->draw(6);
    cb->endPass();
}

// ── Helpers ───────────────────────────────────────────────────────────────────

void PreviewWidget::cleanup() {
    cleanup_3d();
    delete bindings_3d_fx_;      bindings_3d_fx_      = nullptr;
    delete scene_3d_cap_;        scene_3d_cap_        = nullptr;
    delete composite_pipeline_;  composite_pipeline_  = nullptr;
    delete composite_bindings_;  composite_bindings_  = nullptr;
    delete scene_rp_desc_;       scene_rp_desc_       = nullptr;
    delete scene_rt_;            scene_rt_            = nullptr;
    delete feedback_texture_;    feedback_texture_    = nullptr;
    delete scene_texture_;       scene_texture_       = nullptr;
    delete pipeline_;            pipeline_            = nullptr;
    delete bindings_;            bindings_            = nullptr;
    delete uniform_buffer_;      uniform_buffer_      = nullptr;
    delete sampler_;             sampler_             = nullptr;
    delete texture_;             texture_             = nullptr;
}

void PreviewWidget::rebuild_bindings() {
    delete bindings_;
    bindings_ = rhi_->newShaderResourceBindings();
    bindings_->setBindings({
        QRhiShaderResourceBinding::sampledTexture(
            0, QRhiShaderResourceBinding::FragmentStage, texture_, sampler_),
        QRhiShaderResourceBinding::uniformBuffer(
            1, QRhiShaderResourceBinding::FragmentStage, uniform_buffer_),
        QRhiShaderResourceBinding::sampledTexture(
            2, QRhiShaderResourceBinding::FragmentStage, feedback_texture_, sampler_),
    });
    bindings_->create();
}

void PreviewWidget::rebuild_pipeline() {
    delete pipeline_;
    pipeline_ = rhi_->newGraphicsPipeline();
    pipeline_->setShaderStages({
        { QRhiShaderStage::Vertex,   load_shader("image.vert.qsb") },
        { QRhiShaderStage::Fragment, load_shader("image.frag.qsb") },
    });
    pipeline_->setVertexInputLayout({});
    pipeline_->setShaderResourceBindings(bindings_);
    pipeline_->setRenderPassDescriptor(scene_rp_desc_);
    pipeline_->setTopology(QRhiGraphicsPipeline::Triangles);
    pipeline_->setCullMode(QRhiGraphicsPipeline::None);
    pipeline_->create();
}

void PreviewWidget::rebuild_composite_bindings() {
    delete composite_bindings_;
    composite_bindings_ = rhi_->newShaderResourceBindings();
    composite_bindings_->setBindings({
        QRhiShaderResourceBinding::sampledTexture(
            0, QRhiShaderResourceBinding::FragmentStage, scene_texture_, sampler_),
    });
    composite_bindings_->create();
}

void PreviewWidget::rebuild_composite_pipeline() {
    delete composite_pipeline_;
    composite_pipeline_ = rhi_->newGraphicsPipeline();
    composite_pipeline_->setShaderStages({
        { QRhiShaderStage::Vertex,   load_shader("image.vert.qsb") },
        { QRhiShaderStage::Fragment, load_shader("composite.frag.qsb") },
    });
    composite_pipeline_->setVertexInputLayout({});
    composite_pipeline_->setShaderResourceBindings(composite_bindings_);
    composite_pipeline_->setRenderPassDescriptor(renderTarget()->renderPassDescriptor());
    composite_pipeline_->setTopology(QRhiGraphicsPipeline::Triangles);
    composite_pipeline_->setCullMode(QRhiGraphicsPipeline::None);
    composite_pipeline_->create();
}

void PreviewWidget::rebuild_3d_fx_bindings() {
    if (!scene_3d_cap_ || !sampler_ || !uniform_buffer_ || !feedback_texture_) return;
    delete bindings_3d_fx_;
    bindings_3d_fx_ = rhi_->newShaderResourceBindings();
    bindings_3d_fx_->setBindings({
        QRhiShaderResourceBinding::sampledTexture(
            0, QRhiShaderResourceBinding::FragmentStage, scene_3d_cap_, sampler_),
        QRhiShaderResourceBinding::uniformBuffer(
            1, QRhiShaderResourceBinding::FragmentStage, uniform_buffer_),
        QRhiShaderResourceBinding::sampledTexture(
            2, QRhiShaderResourceBinding::FragmentStage, feedback_texture_, sampler_),
    });
    bindings_3d_fx_->create();
}

void PreviewWidget::update_2d_params(const EffectParams& params) {
    ubo_data_.zoom_intensity         = params.zoom_intensity;
    ubo_data_.wave_intensity         = params.wave_intensity;
    ubo_data_.hue_shift_intensity    = params.hue_shift_intensity;
    ubo_data_.glitch_intensity       = params.glitch_intensity;
    ubo_data_.glow_intensity         = params.glow_intensity;
    ubo_data_.displacement_intensity = params.displacement_intensity;
    ubo_data_.perlin_intensity       = params.perlin_intensity;
    ubo_data_.warp_scale             = params.warp_scale;
    ubo_data_.brightness_intensity   = params.brightness_intensity;
    ubo_data_.saturation_intensity   = params.saturation_intensity;
    ubo_data_.vignette_intensity     = params.vignette_intensity;
    ubo_data_.chromatic_intensity    = params.chromatic_intensity;
    ubo_data_.film_grain_intensity   = params.film_grain_intensity;
    ubo_data_.pixelate_intensity     = params.pixelate_intensity;
    ubo_data_.edge_glow_intensity    = params.edge_glow_intensity;
    ubo_data_.morph_intensity        = params.morph_intensity;
    ubo_data_.barrel_intensity       = params.barrel_intensity;
    ubo_data_.kaleidoscope_intensity = params.kaleidoscope_intensity;
    ubo_data_.polar_intensity        = params.polar_intensity;
    ubo_data_.ripple_intensity       = params.ripple_intensity;
    ubo_data_.posterize_intensity    = params.posterize_intensity;
    ubo_data_.solarize_intensity     = params.solarize_intensity;
    ubo_data_.channel_swap_intensity = params.channel_swap_intensity;
    ubo_data_.duotone_intensity      = params.duotone_intensity;
    ubo_data_.emboss_intensity       = params.emboss_intensity;
    ubo_data_.scanline_intensity     = params.scanline_intensity;
    ubo_data_.feedback_intensity     = params.feedback_intensity;
    ubo_data_.julia_intensity        = params.julia_intensity;
    ubo_data_.burning_ship_intensity = params.burning_ship_intensity;
    ubo_data_.newton_intensity       = params.newton_intensity;
    ubo_data_.twist_intensity        = params.twist_intensity;
    ubo_data_.shatter_intensity      = params.shatter_intensity;
    ubo_data_.mirror_intensity       = params.mirror_intensity;
    ubo_data_.tunnel_intensity       = params.tunnel_intensity;
    update();
}

} // namespace kaos::reactor
