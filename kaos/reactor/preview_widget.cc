#include "kaos/reactor/preview_widget.h"

#include "kaos/reactor/audio_bands.h"

#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFile>
#include <QFileInfo>
#include <QMimeData>
#include <QMouseEvent>
#include <QOpenGLContext>
#include <QOpenGLExtraFunctions>
#include <QScreen>
#include <QSet>
#include <QSizePolicy>
#include <QTimer>
#include <QWheelEvent>
#include <rhi/qrhi.h>
#include <rhi/qshader.h>

#include <algorithm>
#include <cstdio>
#include <utility>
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
    static const QSet<QString> exts{"gltf", "glb", "obj", "ply", "splat", "spz"};
    return exts.contains(QFileInfo(path).suffix().toLower());
}

PreviewWidget::PreviewWidget(QWidget* parent) : QRhiWidget(parent) {
    setMinimumSize(640, 360);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setAcceptDrops(true);
    ubo_data_.zoom_scale = 1.f;
    camera2_ctrl_.set_distance_limits(0.1f, 200.f);
    frame_timer_.setSingleShot(true);
    frame_timer_.setTimerType(Qt::PreciseTimer);
    connect(&frame_timer_, &QTimer::timeout, this, &PreviewWidget::pump_frame);
}

void PreviewWidget::set_view_mode(ViewMode mode) {
    view_mode_ = mode;
    request_frame();
}

void PreviewWidget::set_frustum_depth(float depth) {
    frustum_depth_ = depth;
    request_frame();
}

void PreviewWidget::set_camera1_fov(float fov_y) {
    camera1_fov_ = fov_y;
    request_frame();
}

void PreviewWidget::set_image(const QImage& image) {
    source_image_ = image.convertToFormat(QImage::Format_RGBA8888);
    image_ar_ = source_image_.height() > 0
        ? float(source_image_.width()) / float(source_image_.height()) : 1.f;
    ubo_data_.image_ar = image_ar_;
    prepare_upload();
    image_dirty_ = true;
    request_frame();
}

void PreviewWidget::set_image_b(const QImage& image) {
    if (image.isNull()) return;
    source_image_b_ = image.convertToFormat(QImage::Format_RGBA8888);
    ubo_data_.image_ar_b = source_image_b_.height() > 0
        ? float(source_image_b_.width()) / float(source_image_b_.height()) : 1.f;
    prepare_upload();
    image_b_dirty_ = true;
    request_frame();
}

void PreviewWidget::set_crossfade(float alpha) {
    ubo_data_.crossfade = std::clamp(alpha, 0.f, 1.f);
    request_frame();
}

void PreviewWidget::set_source_dim(float dim) {
    dim = std::clamp(dim, 0.f, 1.f);
    if (ubo_data_.source_dim == dim) return;
    ubo_data_.source_dim = dim;
    request_frame();
}

void PreviewWidget::set_image_b_position(float pan_x, float pan_y, float zoom) {
    ubo_data_.pan_x_b      = pan_x;
    ubo_data_.pan_y_b      = y_up_in_ndc_ ? -pan_y : pan_y;
    ubo_data_.zoom_scale_b = std::clamp(zoom, 0.1f, 20.f);
    request_frame();
}

void PreviewWidget::set_frame_data(const FrameData& frame, const EffectParams& params, float t) {
    stage_params_ = params;
    audio_time_   = t;
    for (int b = 0; b <= kSpectrumBands; ++b) hud_levels_[b] = frame.level[b];
    frame_data_clock_.start();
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
    ubo_data_.voronoi_intensity          = params.voronoi_intensity;
    ubo_data_.voronoi_feedback           = params.voronoi_feedback;
    ubo_data_.voronoi_density            = params.voronoi_density;
    ubo_data_.voronoi_mode               = params.voronoi_mode;
    ubo_data_.voronoi_edge               = params.voronoi_edge;
    ubo_data_.voronoi_motion             = params.voronoi_motion;
    ubo_data_.invert_intensity           = params.invert_intensity;
    ubo_data_.invert_feedback            = params.invert_feedback;
    ubo_data_.greyscale_intensity        = params.greyscale_intensity;
    ubo_data_.greyscale_feedback         = params.greyscale_feedback;
    ubo_data_.greyscale_contrast         = params.greyscale_contrast;
    ubo_data_.tv_intensity               = params.tv_intensity;
    ubo_data_.tv_feedback                = params.tv_feedback;
    ubo_data_.tv_reactivity              = params.tv_reactivity;
    ubo_data_.tv_hit                     = params.tv_hit;
    ubo_data_.hypno_intensity            = params.hypno_intensity;
    ubo_data_.hypno_feedback             = params.hypno_feedback;
    ubo_data_.hypno_overlay              = params.hypno_overlay;
    ubo_data_.hypno_arms                 = params.hypno_arms;
    ubo_data_.hypno_twist                = params.hypno_twist;
    ubo_data_.hypno_phase                = params.hypno_phase;
    ubo_data_.hypno_pulse                = params.hypno_pulse;
    ubo_data_.rings_intensity = params.rings_intensity;
    ubo_data_.rings_feedback = params.rings_feedback;
    ubo_data_.rings_overlay = params.rings_overlay;
    ubo_data_.rings_count = params.rings_count;
    ubo_data_.rings_offset = params.rings_offset;
    ubo_data_.rings_drift = params.rings_drift;
    ubo_data_.rings_phase = params.rings_phase;
    ubo_data_.rings_pulse = params.rings_pulse;
    ubo_data_.rings_seed = params.rings_seed;
    ubo_data_.checker_intensity = params.checker_intensity;
    ubo_data_.checker_feedback = params.checker_feedback;
    ubo_data_.checker_overlay = params.checker_overlay;
    ubo_data_.checker_segments = params.checker_segments;
    ubo_data_.checker_depth = params.checker_depth;
    ubo_data_.checker_twist = params.checker_twist;
    ubo_data_.checker_curve = params.checker_curve;
    ubo_data_.checker_fog = params.checker_fog;
    ubo_data_.checker_phase = params.checker_phase;
    ubo_data_.checker_pulse = params.checker_pulse;
    ubo_data_.melt_intensity = params.melt_intensity;
    ubo_data_.melt_feedback = params.melt_feedback;
    ubo_data_.melt_size = params.melt_size;
    ubo_data_.melt_smear = params.melt_smear;
    ubo_data_.melt_density = params.melt_density;
    ubo_data_.melt_phase = params.melt_phase;
    ubo_data_.bleed_intensity = params.bleed_intensity;
    ubo_data_.bleed_feedback = params.bleed_feedback;
    ubo_data_.bleed_sens = params.bleed_sens;
    ubo_data_.bleed_length = params.bleed_length;
    ubo_data_.bleed_width = params.bleed_width;
    ubo_data_.bleed_ink = params.bleed_ink;
    ubo_data_.bleed_phase = params.bleed_phase;
    pack_compositing(params);

    // The 3D effects' audio inputs (kAudioScene).
    const AudioValue* scene = params.audio[kAudioScene];
    ubo_3d_.audio[0]  = scene[3].value;   // clouds
    ubo_3d_.audio2[1] = scene[2].value;   // roughness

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
    const AudioValue* sp = params.audio[kAudioSplats];
    splats_.set_audio({sp[0].value, sp[1].value, sp[2].value, sp[3].value, sp[4].value, &fft_data_});

    // Fill light — direction and color from user config, intensity constant.
    ubo_3d_.light2_dir[0] = fill_light_base_.direction.x();
    ubo_3d_.light2_dir[1] = fill_light_base_.direction.y();
    ubo_3d_.light2_dir[2] = fill_light_base_.direction.z();
    ubo_3d_.light2_dir[3] = 0.f;
    ubo_3d_.light2_color[0] = fill_light_base_.color.x();
    ubo_3d_.light2_color[1] = fill_light_base_.color.y();
    ubo_3d_.light2_color[2] = fill_light_base_.color.z();
    ubo_3d_.light2_color[3] = fill_light_base_.intensity * (1.f + effect_3d_.fill_light_intensity);

    // Emissive — warm amber glow on each Pulse hit, decays exponentially.
    pulse_smooth_ = scene[0].value;

    ubo_3d_.emissive[0] = 1.0f;
    ubo_3d_.emissive[1] = 0.7f;
    ubo_3d_.emissive[2] = 0.2f;
    ubo_3d_.emissive[3] = pulse_smooth_;

    // Camera shake — jitter resets on each Shake hit, decays between them; the
    // direction comes from the spectrum's brightness and change at the hit.
    if (scene[1].event >= 0.f && scene[1].event != last_shake_event_) {
        last_shake_event_ = scene[1].event;
        shake_x_ = (frame.level[kSourceBrightness] * 2.f - 1.f) * effect_3d_.shake_amount;
        shake_y_ = (frame.level[kSourceChange]     * 2.f - 1.f) * effect_3d_.shake_amount;
    } else {
        shake_x_ *= 0.7f;
        shake_y_ *= 0.7f;
    }

    ubo_3d_.params[0] = pulse_smooth_ * effect_3d_.pulse_amount;
    ubo_3d_.params[1] = effect_3d_.disp_scale;
    ubo_3d_.params[2] = effect_3d_.emissive_intensity;
    ubo_3d_.params[3] = effect_3d_.roughness_amount;
}

// ── QRhiWidget lifecycle ──────────────────────────────────────────────────────

void PreviewWidget::request_frame() {
    if (frame_timer_.isActive()) return;
    // Spacing below the refresh interval, so on screen it is still vsync that sets the pace.
    const double hz       = screen() ? std::max(screen()->refreshRate(), 30.0) : 60.0;
    const qint64 interval = qint64(750.0 / hz);
    const qint64 since    = last_frame_.isValid() ? last_frame_.elapsed() : interval;
    frame_timer_.start(int(std::max<qint64>(0, interval - since)));
}

void PreviewWidget::pump_frame() {
    if (gpu_is_behind()) {
        frame_timer_.start(4);
        return;
    }
    last_frame_.start();
    QRhiWidget::update();
}

// OpenGL queues work without limit when nothing blocks on vsync (hidden window) or
// another program hogs the GPU. The backlog eats video memory until allocations fail.
bool PreviewWidget::gpu_is_behind() {
    if (!rhi_ || rhi_->backend() != QRhi::OpenGLES2 || rhi_->isRecordingFrame() ||
        !rhi_->makeThreadLocalNativeContextCurrent())
        return false;
    auto* gl = QOpenGLContext::currentContext()->extraFunctions();
    while (!gpu_fences_.empty()) {
        const GLenum state = gl->glClientWaitSync(gpu_fences_.front(), 0, 0);
        if (state == GL_TIMEOUT_EXPIRED) break;
        gl->glDeleteSync(gpu_fences_.front());
        gpu_fences_.pop_front();
    }
    if (gpu_fences_.size() >= kMaxFramesInFlight) return true;
    if (GLsync fence = gl->glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0)) {
        gpu_fences_.push_back(fence);
        gl->glFlush();
    }
    return false;
}

void PreviewWidget::release_fences() {
    if (!gpu_fences_.empty() && rhi_ && rhi_->makeThreadLocalNativeContextCurrent())
        for (GLsync fence : gpu_fences_)
            QOpenGLContext::currentContext()->extraFunctions()->glDeleteSync(fence);
    gpu_fences_.clear();
}

void PreviewWidget::prepare_upload() {
    // Y-flip: Vulkan NDC has Y-down so (0,0) is top-left — no flip needed.
    // OpenGL NDC has Y-up so (0,0) maps to bottom-left — flip required.
    if (!source_image_.isNull() && rhi_)
        pending_image_ = rhi_->isYUpInNDC()
            ? source_image_.flipped(Qt::Vertical)
            : source_image_;
    else
        pending_image_ = source_image_;

    if (!source_image_b_.isNull() && rhi_)
        pending_image_b_ = rhi_->isYUpInNDC()
            ? source_image_b_.flipped(Qt::Vertical)
            : source_image_b_;
    else
        pending_image_b_ = source_image_b_;
}

// Uploads the second crossfade source into texture_b_ if set_image_b() was
// called since the last frame, resizing the texture (and rebinding the SRBs
// that reference it) when the incoming image dimensions change.
// The Model Depth map of the picture showing now (null: none). Uploaded the way
// the picture is, so the shader frames it with the picture's own position.
void PreviewWidget::set_depth_image(const QImage& image) {
    if (image.isNull()) {
        if (ubo_data_.depth_cfg[0] == 0.f && !depth_dirty_) return;
        pending_depth_ = QImage();
    } else {
        const QImage rgba = image.convertToFormat(QImage::Format_RGBA8888);
        pending_depth_ = rhi_ && rhi_->isYUpInNDC() ? rgba.flipped(Qt::Vertical) : rgba;
    }
    depth_shown_ = pending_depth_;
    depth_dirty_ = true;
    request_frame();
}

void PreviewWidget::set_layer_image(int i, const QImage& image) {
    if (i < 0 || i >= kOverlayLayers) return;
    if (image.isNull()) {
        if (layer_present_[i] == 0.f && !layer_dirty_[i]) return;
        pending_layer_[i] = QImage();
    } else {
        // Not flipped for OpenGL: the shader samples it in top-down coordinates.
        pending_layer_[i] = image.convertToFormat(QImage::Format_RGBA8888);
    }
    layer_dirty_[i] = true;
    request_frame();
}

// Uploads the layer images given to set_layer_image(), resizing a texture (and
// rebinding the SRBs that use it) when the size changes. A layer with no image
// keeps a 1x1 texture and is marked absent, so the shader skips it.
void PreviewWidget::upload_layers_if_dirty(QRhiCommandBuffer* cb) {
    QRhiResourceUpdateBatch* batch = nullptr;
    bool rebind = false;
    if (depth_dirty_ && depth_texture_) {
        const QImage& img = pending_depth_;
        const QSize size = img.isNull() ? QSize(1, 1) : img.size();
        if (depth_texture_->pixelSize() != size) {
            delete depth_texture_;
            depth_texture_ = rhi_->newTexture(QRhiTexture::RGBA8, size, 1);
            depth_texture_->create();
            rebind = true;
        }
        if (!img.isNull()) {
            batch = rhi_->nextResourceUpdateBatch();
            batch->uploadTexture(depth_texture_, img);
        }
        ubo_data_.depth_cfg[0] = img.isNull() ? 0.f : 1.f;
        depth_dirty_ = false;
    }
    for (int i = 0; i < kOverlayLayers; ++i) {
        if (!layer_dirty_[i] || !layer_texture_[i]) continue;
        const QImage& img = pending_layer_[i];
        const QSize size = img.isNull() ? QSize(1, 1) : img.size();
        if (layer_texture_[i]->pixelSize() != size) {
            delete layer_texture_[i];
            layer_texture_[i] = rhi_->newTexture(QRhiTexture::RGBA8, size, 1);
            layer_texture_[i]->create();
            rebind = true;
        }
        if (!img.isNull()) {
            if (!batch) batch = rhi_->nextResourceUpdateBatch();
            batch->uploadTexture(layer_texture_[i], img);
        }
        layer_present_[i] = img.isNull() ? 0.f : 1.f;
        layer_ar_[i]      = img.isNull() || img.height() == 0
            ? 1.f : float(img.width()) / float(img.height());
        ubo_data_.layer_ext[i][0] = layer_ar_[i];
        ubo_data_.layer_ext[i][2] = layer_present_[i];
        layer_dirty_[i] = false;
    }
    if (rebind) {
        rebuild_bindings();
        rebuild_3d_fx_bindings();
    }
    if (batch) cb->resourceUpdate(batch);
}

void PreviewWidget::set_lut(std::vector<float> rgba, int size) {
    pending_lut_      = std::move(rgba);
    pending_lut_size_ = size;
    lut_dirty_        = true;
    request_frame();
}

// Uploads a LUT given to set_lut(): N slices of N x N texels side by side, red
// along x within a slice, green along y, blue selecting the slice.
void PreviewWidget::upload_lut_if_dirty(QRhiCommandBuffer* cb) {
    if (!lut_dirty_ || !lut_texture_) return;
    const int  n    = pending_lut_size_;
    const bool have = n >= 2 && pending_lut_.size() == size_t(n) * size_t(n) * size_t(n) * 4;
    const QSize size = have ? QSize(n * n, n) : QSize(1, 1);
    if (lut_texture_->pixelSize() != size) {
        delete lut_texture_;
        lut_texture_ = rhi_->newTexture(QRhiTexture::RGBA32F, size, 1);
        lut_texture_->create();
        rebuild_bindings();
        rebuild_3d_fx_bindings();
    }
    std::vector<float> texels = have ? pending_lut_ : std::vector<float>{1.f, 1.f, 1.f, 1.f};
    if (have) {
        // .cube order is red fastest, then green, then blue.
        for (int b = 0; b < n; ++b)
            for (int g = 0; g < n; ++g)
                for (int r = 0; r < n; ++r) {
                    const size_t src = (size_t(b) * n * n + size_t(g) * n + size_t(r)) * 4;
                    const size_t dst = (size_t(g) * n * n + size_t(b) * n + size_t(r)) * 4;
                    std::copy_n(pending_lut_.begin() + std::ptrdiff_t(src), 4,
                                texels.begin() + std::ptrdiff_t(dst));
                }
    }
    QRhiTextureSubresourceUploadDescription desc(texels.data(), quint32(texels.size() * sizeof(float)));
    auto* batch = rhi_->nextResourceUpdateBatch();
    batch->uploadTexture(lut_texture_, QRhiTextureUploadDescription({QRhiTextureUploadEntry(0, 0, desc)}));
    cb->resourceUpdate(batch);
    lut_size_  = have ? n : 0;
    lut_dirty_ = false;
    ubo_data_.lut_cfg[1] = float(lut_size_);
}

// Masks, per-effect compositing, gradient map, LUT and Mask Glow, from the
// parameters into ubo_data_.
void PreviewWidget::pack_compositing(const EffectParams& p) {
    EffectUBO& u = ubo_data_;
    for (int row = 0; row < kAudioShaderRows; ++row)
        for (int k = 0; k < 4; ++k) u.fx_audio[row][k] = p.audio[row][k].value;
    for (int fx = 0; fx < kMaxEffectOrder; ++fx) {
        u.fx_comp[fx][0] = p.fx_mask[fx];
        u.fx_comp[fx][1] = p.fx_mask_invert[fx];
        u.fx_comp[fx][2] = p.fx_blend[fx];
        u.fx_comp[fx][3] = std::clamp(p.fx_opacity[fx], 0.f, 1.f);
    }
    for (int m = 0; m < kMaskCount; ++m) {
        const MaskParams& k = p.masks[m];
        float(*v)[4] = &u.masks[m * 5];
        const float rgb[4] = {k.glow_hue, k.glow_sat, 0.f, 0.f};
        const float rows[5][4] = {
            {k.shape, k.cx, k.cy, k.radius},
            {k.width, k.softness, k.noise, k.noise_scale},
            {k.phase, k.react, k.luma_lo, k.luma_hi},
            {k.glow, k.glow_width, k.fringe, 0.f},
            {rgb[0], rgb[1], rgb[2], rgb[3]},
        };
        for (int r = 0; r < 5; ++r) std::copy_n(rows[r], 4, v[r]);
    }
    const int stops = std::clamp(int(p.grad_stop_count), 1, kGradientStops);
    for (int i = 0; i < kGradientStops; ++i) std::copy_n(p.grad_stops[std::min(i, stops - 1)], 4, u.grad_stops[i]);
    u.grad_cfg[0]  = p.grad_intensity;
    u.grad_cfg[1]  = p.grad_source;
    u.grad_cfg[2]  = float(stops);
    u.grad_cfg[3]  = p.grad_cycle;
    u.grad_cfg2[0] = p.grad_spread;
    u.grad_cfg2[1] = p.grad_luma;
    u.grad_cfg2[2] = p.grad_react;
    u.grad_cfg2[3] = p.grad_feedback;
    u.lut_cfg[0]   = p.lut_intensity;
    u.lut_cfg[1]   = float(lut_size_);
    u.lut_cfg[2]   = p.lut_feedback;
    u.glow_cfg[0]  = p.mask_glow_intensity;
    u.glow_cfg[1]  = p.mask_glow_mask;
    u.glow_cfg[2]  = p.mask_glow_feedback;
    u.glow_cfg[3]  = p.mask_view;
    u.slice_cfg[0]  = p.slice_intensity;
    u.slice_cfg[1]  = p.slice_count;
    u.slice_cfg[2]  = p.slice_direction;
    u.slice_cfg[3]  = p.slice_seed;
    u.slice_cfg2[0] = p.slice_react;
    u.slice_cfg2[1] = p.slice_feedback;
    const float fog[3][4] = {
        {p.fog_intensity, p.fog_density, p.fog_start, p.fog_end},
        {p.fog_color[0], p.fog_color[1], p.fog_color[2], p.fog_height},
        {p.fog_source, p.fog_react, p.fog_feedback, 0.f},
    };
    std::copy_n(fog[0], 4, u.fog_cfg);
    std::copy_n(fog[1], 4, u.fog_cfg2);
    std::copy_n(fog[2], 4, u.fog_cfg3);
    const float par[2][4] = {
        {p.par_intensity, p.par_motion, p.par_phase, p.par_source},
        {p.par_react, p.par_feedback, p.par_edges, 0.f},
    };
    std::copy_n(par[0], 4, u.par_cfg);
    std::copy_n(par[1], 4, u.par_cfg2);
    const float dof[2][4] = {
        {p.dof_focus, p.dof_aperture, p.dof_bias, p.dof_source},
        {p.dof_react, p.dof_rack, 0.f, 0.f},   // the Rack input is set for the pass
    };
    std::copy_n(dof[0], 4, u.dof_cfg);
    std::copy_n(dof[1], 4, u.dof_cfg2);
    for (int i = 0; i < kOverlayLayers; ++i) {
        const LayerParams& l = p.layers[i];
        const bool on = l.enabled > 0.5f;
        u.layer_cfg[i][0] = on ? std::clamp(l.opacity * l.fade, 0.f, 1.f) : 0.f;
        u.layer_cfg[i][1] = l.blend;
        u.layer_cfg[i][2] = l.mask_invert > 0.5f ? -l.mask : l.mask;
        u.layer_cfg[i][3] = l.over > 0.5f ? 1.f : 0.f;
        u.layer_xf[i][0]  = l.x;
        u.layer_xf[i][1]  = l.y;
        u.layer_xf[i][2]  = l.zoom;
        u.layer_xf[i][3]  = l.angle;
        u.layer_ext[i][0] = layer_ar_[i];
        u.layer_ext[i][1] = l.fit;
        u.layer_ext[i][2] = layer_present_[i];
        u.layer_ext[i][3] = l.react;
    }
}

void PreviewWidget::upload_image_b_if_dirty(QRhiResourceUpdateBatch* batch) {
    if (!image_b_dirty_ || pending_image_b_.isNull() || !texture_b_) return;
    if (texture_b_->pixelSize() != pending_image_b_.size()) {
        delete texture_b_;
        texture_b_ = rhi_->newTexture(QRhiTexture::RGBA8, pending_image_b_.size(), 1);
        texture_b_->create();
        rebuild_bindings();        // rebinds texture_b_ at binding 3 (+ rt_post)
        rebuild_3d_fx_bindings();  // rebinds texture_b_ at binding 3
    }
    batch->uploadTexture(texture_b_, pending_image_b_);
    image_b_dirty_ = false;
}

void PreviewWidget::initialize(QRhiCommandBuffer* cb) {
    rhi_ = rhi();
    y_up_in_ndc_ = rhi_->isYUpInNDC();
    ubo_data_.y_up = y_up_in_ndc_ ? 1.f : 0.f;
    cleanup();

    // Re-compute Y-flip now that we know the backend.
    prepare_upload();

    const QImage& initial = pending_image_.isNull() ? make_placeholder() : pending_image_;

    // The sources outlive a resize. Uploading them again at the start of every export
    // is wasteful, and with the GPU far behind the driver can lose that upload, which
    // makes the whole video black.
    const bool new_a    = !texture_ || texture_->pixelSize() != initial.size();
    const bool upload_a = new_a || image_dirty_;
    if (new_a) {
        delete texture_;
        texture_ = rhi_->newTexture(QRhiTexture::RGBA8, initial.size(), 1);
        texture_->create();
    }

    // Second crossfade source. Starts as a copy of the initial image so it is a
    // valid sampler target even before set_image_b() is ever called (crossfade
    // defaults to 0, so its contribution is discarded until a transition runs).
    const QImage& initial_b = pending_image_b_.isNull() ? initial : pending_image_b_;
    const bool new_b = !texture_b_ || (!pending_image_b_.isNull() &&
                                       texture_b_->pixelSize() != initial_b.size());
    const bool upload_b = new_b || (image_b_dirty_ && !pending_image_b_.isNull());
    if (new_b) {
        delete texture_b_;
        texture_b_ = rhi_->newTexture(QRhiTexture::RGBA8, initial_b.size(), 1);
        texture_b_->create();
    }

    sampler_ = rhi_->newSampler(QRhiSampler::Linear, QRhiSampler::Linear,
                                QRhiSampler::None,
                                QRhiSampler::ClampToEdge, QRhiSampler::ClampToEdge);
    sampler_->create();

    uniform_buffer_ = rhi_->newBuffer(QRhiBuffer::Dynamic,
                                      QRhiBuffer::UniformBuffer,
                                      sizeof(EffectUBO));
    uniform_buffer_->create();

    // Separate UBO for the 3D FX (Pass 2) composite — identical layout but
    // always uploaded with pan/zoom zeroed so image positioning never shifts
    // the 3D scene output.
    uniform_buffer_3d_fx_ = rhi_->newBuffer(QRhiBuffer::Dynamic,
                                             QRhiBuffer::UniformBuffer,
                                             sizeof(EffectUBO));
    uniform_buffer_3d_fx_->create();

    for (AfterStage& after : after_stage_) {
        after.ubo = rhi_->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer,
                                    sizeof(EffectUBO));
        after.ubo->create();
    }

    // Feedback / two-pass resources — sized to match the current render target.
    const QSize fb_size = renderTarget()->pixelSize();

    scene_texture_ = rhi_->newTexture(QRhiTexture::RGBA8, fb_size, 1,
                                      QRhiTexture::RenderTarget |
                                      QRhiTexture::UsedAsTransferSource);
    scene_texture_->create();

    feedback_texture_ = rhi_->newTexture(QRhiTexture::RGBA8, fb_size, 1);
    feedback_texture_->create();

    for (AfterStage& after : after_stage_) {
        after.feedback = rhi_->newTexture(QRhiTexture::RGBA8, fb_size, 1);
        after.feedback->create();
    }

    bg_texture_ = rhi_->newTexture(QRhiTexture::RGBA8, fb_size, 1);
    bg_texture_->create();

    scene_rt_       = rhi_->newTextureRenderTarget({scene_texture_});
    scene_rp_desc_  = scene_rt_->newCompatibleRenderPassDescriptor();
    scene_rt_->setRenderPassDescriptor(scene_rp_desc_);
    scene_rt_->create();

    init_voronoi_resources();

    if (!lut_texture_) {   // a 1x1 stand-in until a LUT is loaded (lut_size_ 0 skips it)
        lut_texture_ = rhi_->newTexture(QRhiTexture::RGBA32F, QSize(1, 1), 1);
        lut_texture_->create();
        lut_dirty_ = true;
    }
    for (int i = 0; i < kOverlayLayers; ++i) {
        if (layer_texture_[i]) continue;  // 1x1 stand-ins until a layer shows something
        layer_texture_[i] = rhi_->newTexture(QRhiTexture::RGBA8, QSize(1, 1), 1);
        layer_texture_[i]->create();
        layer_dirty_[i] = true;
    }
    if (!depth_texture_) {   // a 1x1 stand-in until there is a depth map
        depth_texture_ = rhi_->newTexture(QRhiTexture::RGBA8, QSize(1, 1), 1);
        depth_texture_->create();
        depth_dirty_ = true;
    }

    rebuild_bindings();
    rebuild_pipeline();
    rebuild_composite_bindings();
    rebuild_composite_pipeline();
    rebuild_hud_pipeline();

    // Black-fill feedback so first frame has no garbage contribution.
    QImage black(fb_size, QImage::Format_RGBA8888);
    black.fill(Qt::black);

    scene_3d_cap_ = rhi_->newTexture(QRhiTexture::RGBA8, fb_size, 1,
                                      QRhiTexture::UsedAsTransferSource);
    scene_3d_cap_->create();

    auto* batch = rhi_->nextResourceUpdateBatch();
    if (upload_a) batch->uploadTexture(texture_, initial);
    if (upload_b) batch->uploadTexture(texture_b_, initial_b);
    batch->uploadTexture(feedback_texture_, black);
    batch->uploadTexture(scene_3d_cap_, black);
    batch->uploadTexture(bg_texture_, black);
    batch->updateDynamicBuffer(uniform_buffer_, 0, sizeof(EffectUBO), &ubo_data_);
    cb->resourceUpdate(batch);

    image_dirty_ = false;
    image_b_dirty_ = false;

    init_3d_resources(cb);
    rebuild_3d_fx_bindings();
}

namespace {

void pack_effect_order(EffectUBO& ubo, const std::vector<int>& order) {
    const int n = std::min(static_cast<int>(order.size()), kMaxEffectOrder - 1);
    ubo.effect_order[0] = static_cast<float>(n);
    for (int i = 0; i < n; i++)
        ubo.effect_order[i + 1] = static_cast<float>(order[i]);
}

bool contains(const std::vector<int>& v, int x) {
    return std::find(v.begin(), v.end(), x) != v.end();
}

} // namespace

void PreviewWidget::set_effect_order(const std::vector<int>& order) {
    effect_order_ = order;
    for (int stage : kStageEffects)
        if (!contains(effect_order_, stage)) effect_order_.push_back(stage);
    std::vector<int> effects = order;
    std::erase_if(effects, [](int fx) { return fx >= FX_COUNT; });
    pack_effect_order(ubo_data_, effects);
}

std::vector<PreviewWidget::Segment> PreviewWidget::segments() const {
    const bool world = mode_ != RenderMode::k2D && view_mode_ == ViewMode::kWorld && !exporting_;
    std::vector<Segment> out(1);
    for (int fx : effect_order_) {
        const bool active = fx == FX_STAINED_GLASS ? glass_setup_.enabled
                          : fx == FX_AMP_SHAKE     ? shake_enabled_ && shake_track_ != nullptr
                          : fx == FX_WATERCOLOR    ? watercolor_enabled_
                          : fx == FX_DATAMOSH      ? datamosh_enabled_
                          : fx == FX_PIXEL_SORT    ? pixel_sort_enabled_
                          : fx == FX_SLIT_SCAN     ? slit_scan_enabled_
                          : fx == FX_DEPTH_OF_FIELD ? dof_enabled_
                                                   : false;
        if (fx < FX_COUNT)          out.back().effects.push_back(fx);
        else if (active && !world)  out.push_back({fx, {}});
    }
    return out;
}

// The framing of the depth map: the picture's, in the main pass.
static void FrameDepth(EffectUBO& ubo, const EffectUBO& main) {
    const float xf[4]  = {main.image_ar, main.pan_x, main.pan_y, main.zoom_scale};
    const float xf2[4] = {main.cinematic_zoom, main.cinematic_pan_x, main.cinematic_pan_y,
                          main.viewport_ar};
    std::copy_n(xf, 4, ubo.depth_xf);
    std::copy_n(xf2, 4, ubo.depth_xf2);
}

EffectUBO PreviewWidget::main_pass_ubo() const {
    EffectUBO ubo = ubo_data_;
    FrameDepth(ubo, ubo_data_);
    ubo.depth_cfg[1] = 0.f;
    const auto chain = segments();
    pack_effect_order(ubo, chain[0].effects);
    // image.frag applies trails outside its effect loop, so the order alone won't stop them.
    for (size_t i = 1; i < chain.size(); ++i)
        if (contains(chain[i].effects, FX_TRAILS)) ubo.feedback_intensity = 0.f;
    return ubo;
}

void PreviewWidget::set_cinematic(float zoom, float pan_x, float pan_y) {
    ubo_data_.cinematic_zoom  = zoom;
    ubo_data_.cinematic_pan_x = pan_x;
    ubo_data_.cinematic_pan_y = y_up_in_ndc_ ? -pan_y : pan_y;
}

void PreviewWidget::set_image_position(float pan_x, float pan_y, float zoom) {
    pan_x_              = pan_x;
    pan_y_              = y_up_in_ndc_ ? -pan_y : pan_y;
    zoom_scale_         = std::clamp(zoom, 0.1f, 20.f);
    ubo_data_.pan_x     = pan_x_;
    ubo_data_.pan_y     = pan_y_;
    ubo_data_.zoom_scale = zoom_scale_;
    request_frame();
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
    if (mode_ == RenderMode::k3D || mode_ == RenderMode::kRaytraced) {
        const QSize scene_size = scene_rt_->pixelSize();
        const QSize rt_size    = renderTarget()->pixelSize();
        profile_begin();
        if (mode_ == RenderMode::kRaytraced && rt_pipeline_)
            render_raytrace(cb, scene_size, rt_size);
        else
            render_3d(cb, scene_size, rt_size);
        profile_end();
        if (!exporting_) request_frame();
        return;
    }

    if (exporting_ && !grab_in_progress_) {
        cb->beginPass(renderTarget(), QColor(0, 0, 0), {1.0f, 0}, nullptr);
        cb->endPass();
        return;
    }

    advance_effect_time();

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
            rebuild_frustum_bindings();
        }
        batch->uploadTexture(texture_, pending_image_);
        image_dirty_ = false;
    }
    upload_image_b_if_dirty(batch);
    upload_lut_if_dirty(cb);
    upload_layers_if_dirty(cb);

    const EffectUBO main_ubo = main_pass_ubo();
    batch->updateDynamicBuffer(uniform_buffer_, 0, sizeof(EffectUBO), &main_ubo);

    // Precompute the Voronoi nearest-seed field (own compute pass, must be outside
    // the render pass) so image.frag can sample it at binding 4 this frame.
    run_voronoi_compute(cb);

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
    auto* final_bindings = finish_scene(cb,
        {ubo_data_.fb_uv_offset_x, ubo_data_.fb_uv_offset_y,
         ubo_data_.fb_uv_scale_x,  ubo_data_.fb_uv_scale_y});
    const QSize rt_size = renderTarget()->pixelSize();
    const QRhiViewport picture_vp(ubo_data_.fb_uv_offset_x * float(rt_size.width()),
                                  ubo_data_.fb_uv_offset_y * float(rt_size.height()),
                                  ubo_data_.fb_uv_scale_x * float(rt_size.width()),
                                  ubo_data_.fb_uv_scale_y * float(rt_size.height()));
    QRhiResourceUpdateBatch* hud_batch = prepare_hud(picture_vp);
    cb->beginPass(renderTarget(), QColor(0, 0, 0), {1.0f, 0}, hud_batch);
    cb->setGraphicsPipeline(composite_pipeline_);
    cb->setViewport({0, 0, float(rt_size.width()), float(rt_size.height())});
    cb->setShaderResources(final_bindings);
    cb->draw(6);
    draw_hud(cb, picture_vp);
    cb->endPass();

    if (!exporting_)
        request_frame();
}

void PreviewWidget::set_stained_glass(const StainedGlassSetup& setup) {
    if (setup.enabled && !glass_setup_.enabled) glass_clock_.invalidate();
    glass_setup_ = setup;
    request_frame();
}

void PreviewWidget::set_amp_shake(bool enabled) {
    shake_enabled_ = enabled;
    request_frame();
}

void PreviewWidget::set_watercolor(bool enabled) {
    if (enabled && !watercolor_enabled_) {
        watercolor_.start_over();
        watercolor_clock_.invalidate();
    }
    watercolor_enabled_ = enabled;
    request_frame();
}

void PreviewWidget::set_datamosh(bool enabled) {
    if (enabled && !datamosh_enabled_) {
        datamosh_.start_over();
        datamosh_clock_.invalidate();
    }
    datamosh_enabled_ = enabled;
    request_frame();
}

void PreviewWidget::set_pixel_sort(bool enabled) {
    pixel_sort_enabled_ = enabled;
    request_frame();
}

void PreviewWidget::set_slit_scan(bool enabled) {
    if (enabled && !slit_scan_enabled_) {
        slit_scan_.start_over();
        slit_scan_clock_.invalidate();
    }
    slit_scan_enabled_ = enabled;
    request_frame();
}

void PreviewWidget::set_depth_of_field(bool enabled) {
    dof_enabled_ = enabled;
    request_frame();
}

void PreviewWidget::refresh_datamosh() {
    datamosh_.refresh();
    request_frame();
}

void PreviewWidget::set_media_cut(int id) {
    media_cut_id_ = id;
}

void PreviewWidget::set_shake_track(std::shared_ptr<const ShakeTrack> track) {
    shake_track_ = std::move(track);
    request_frame();
}

// The clock of the time-based effects (glitch, grain, Bad TV): one 60th of a second
// a frame while playing, and the song time while exporting, so an export does not
// depend on how many times each frame is drawn.
void PreviewWidget::advance_effect_time() {
    if (exporting_) time_ = float(song_time_);
    else            time_ += 1.f / 60.f;
    ubo_data_.time = time_;
}

void PreviewWidget::set_song_time(double seconds, bool running) {
    song_time_    = seconds;
    song_running_ = running;
    song_clock_.start();
}

EffectUBO PreviewWidget::background_ubo() const {
    EffectUBO bg_ubo{};
    bg_ubo.crossfade       = ubo_data_.crossfade;
    bg_ubo.source_dim      = ubo_data_.source_dim;
    bg_ubo.image_ar_b      = ubo_data_.image_ar_b;
    bg_ubo.pan_x_b         = ubo_data_.pan_x_b;
    bg_ubo.pan_y_b         = ubo_data_.pan_y_b;
    bg_ubo.zoom_scale_b    = ubo_data_.zoom_scale_b;
    bg_ubo.image_ar        = ubo_data_.image_ar;
    bg_ubo.viewport_ar     = ubo_data_.viewport_ar;
    bg_ubo.pan_x           = ubo_data_.pan_x;
    bg_ubo.pan_y           = ubo_data_.pan_y;
    bg_ubo.zoom_scale      = ubo_data_.zoom_scale;
    bg_ubo.warp_scale      = 1.f;
    bg_ubo.cinematic_zoom  = ubo_data_.cinematic_zoom;
    bg_ubo.cinematic_pan_x = ubo_data_.cinematic_pan_x;
    bg_ubo.cinematic_pan_y = ubo_data_.cinematic_pan_y;
    bg_ubo.fb_uv_offset_x  = ubo_data_.fb_uv_offset_x;
    bg_ubo.fb_uv_offset_y  = ubo_data_.fb_uv_offset_y;
    bg_ubo.fb_uv_scale_x   = ubo_data_.fb_uv_scale_x;
    bg_ubo.fb_uv_scale_y   = ubo_data_.fb_uv_scale_y;
    return bg_ubo;
}

float PreviewWidget::step_seconds(QElapsedTimer& clock) const {
    float dt = 1.f / 60.f;
    if (exporting_)           dt = grab_in_progress_ ? export_dt_ : 0.f;
    else if (clock.isValid()) dt = std::min(float(clock.nsecsElapsed()) * 1e-9f, 0.05f);
    clock.start();
    return dt;
}

// While paused the last frame's hits would otherwise keep driving the simulations.
bool PreviewWidget::music_is_live() const {
    return exporting_ || (frame_data_clock_.isValid() && frame_data_clock_.elapsed() < 300);
}

float PreviewWidget::music_value(int row, int slot) const {
    return stage_params_.a(row, slot).value;
}

// A particle system's audio inputs at the playhead: loudness, swell, pulse (1 on the hit's
// frame), shimmer.
std::array<float, 4> PreviewWidget::particle_music(const ParticleParams& pp) const {
    std::array<float, 4> v{};
    if (!analysis_) return v;
    for (int k = 0; k < 4; ++k) {
        const AudioRoleSpec* r = FindAudioRole(kAudioParticles, k);
        v[size_t(k)] = EvaluatePick(*analysis_, pp.audio[k], audio_time_, r ? r->decay : 0.f).value;
    }
    return v;
}

// Branches take the pulse as an envelope, like the other stage effects.
BranchGrower::Music PreviewWidget::branch_music(const ParticleParams& pp) const {
    if (!analysis_) return {};
    auto at = [&](int k, float decay) {
        return EvaluatePick(*analysis_, pp.audio[k], audio_time_, decay).value;
    };
    return {at(0, 0.12f), at(1, 0.12f), at(3, 0.12f), at(2, 0.12f)};
}

Datamosh::Music PreviewWidget::mosh_music(bool live) const {
    const AudioValue* a = stage_params_.audio[kAudioDatamosh];
    Datamosh::Music m;
    m.loudness       = live ? a[5].value : 0.f;
    m.push           = live ? a[6].value : 0.f;
    m.trigger        = int(a[0].event);
    m.trigger2       = int(a[1].event);
    m.cut            = media_cut_id_;
    m.frame          = int(stage_params_.mosh_frame);
    m.fps            = stage_params_.mosh_fps;
    m.tempo          = int(a[7].event);
    m.tempo_count    = int(a[7].count);
    m.tempo_period   = a[7].period;
    m.surge          = int(a[2].event);
    m.surge_strength = live ? a[2].strength : 0.f;
    m.surge_period   = a[2].period;
    m.slam           = int(a[3].event);
    m.jitter         = int(a[4].event);
    m.jitter_strength = live ? a[4].strength : 0.f;
    return m;
}

QRhiShaderResourceBindings* PreviewWidget::finish_scene(QRhiCommandBuffer* cb,
                                                        const QRectF& region) {
    const auto  chain = segments();
    const QSize size  = scene_rt_->pixelSize();
    // scene_texture_ was already copied to the main feedback, so effect passes may
    // overwrite it; each stage reads one texture and writes its own.
    QRhiTexture*                picture  = scene_texture_;
    QRhiShaderResourceBindings* bindings = composite_bindings_;
    bool drew[std::size(kStageEffects)]{};

    for (size_t i = 1; i < chain.size(); ++i) {
        const auto slot = std::find(std::begin(kStageEffects), std::end(kStageEffects),
                                    chain[i].stage) - std::begin(kStageEffects);
        const int  row  = CompRow(chain[i].stage);
        // A masked stage is blended over the picture before it, so keep that.
        const bool masked = comp_active(row) && chain[i].stage != FX_DEPTH_OF_FIELD;
        if (masked) {
            if (!stage_pre_ || stage_pre_->pixelSize() != picture->pixelSize()) {
                delete stage_pre_;
                stage_pre_ = rhi_->newTexture(QRhiTexture::RGBA8, picture->pixelSize(), 1);
                stage_pre_->create();
                for (AfterStage& a : after_stage_) a.pass.pre_id = 0;
            }
            auto* keep = rhi_->nextResourceUpdateBatch();
            keep->copyTexture(stage_pre_, picture);
            cb->resourceUpdate(keep);
        }
        if (chain[i].stage == FX_DEPTH_OF_FIELD) {
            picture  = draw_depth_of_field(cb, after_stage_[slot].pass, row, picture, region);
            bindings = after_stage_[slot].pass.out_bindings;
        } else if (chain[i].stage == FX_STAINED_GLASS) {
            const float dt   = step_seconds(glass_clock_);
            const bool  live = music_is_live();
            stained_glass_.render(rhi_, cb, {picture, region, size, y_up_in_ndc_, dt},
                stage_params_, glass_setup_,
                live ? StainedGlass::Audio{music_value(kAudioGlass, 0), music_value(kAudioGlass, 1),
                                           music_value(kAudioGlass, 2), music_value(kAudioGlass, 3)}
                     : StainedGlass::Audio{});
            picture  = stained_glass_.output_texture();
            bindings = stained_glass_.output_bindings();
        } else if (chain[i].stage == FX_WATERCOLOR) {
            const bool live = music_is_live();
            watercolor_.render(rhi_, cb, {picture, bg_texture_, region, size,
                                          step_seconds(watercolor_clock_)},
                               stage_params_, {live ? music_value(kAudioWatercolor, 0) : 0.f,
                                               live ? music_value(kAudioWatercolor, 1) : 0.f});
            picture  = watercolor_.output_texture();
            bindings = watercolor_.output_bindings();
        } else if (chain[i].stage == FX_DATAMOSH) {
            const bool live = music_is_live();
            datamosh_.render(rhi_, cb, {picture, bg_texture_, region, size,
                                        step_seconds(datamosh_clock_)},
                             stage_params_,
                             mosh_music(live));
            picture  = datamosh_.output_texture();
            bindings = datamosh_.output_bindings();
        } else if (chain[i].stage == FX_PIXEL_SORT) {
            const bool live = music_is_live();
            pixel_sort_.render(rhi_, cb, {picture, bg_texture_, region, size, depth_input()},
                               stage_params_,
                               {live ? music_value(kAudioPixelSort, 0) : 0.f,
                                live ? music_value(kAudioPixelSort, 1) : 0.f,
                                int(stage_params_.a(kAudioPixelSort, 2).count)});
            picture  = pixel_sort_.output_texture();
            bindings = pixel_sort_.output_bindings();
        } else if (chain[i].stage == FX_SLIT_SCAN) {
            const bool live = music_is_live();
            slit_scan_.render(rhi_, cb, {picture, bg_texture_, region, size,
                                         step_seconds(slit_scan_clock_), depth_input()},
                              stage_params_,
                              {live ? music_value(kAudioSlitScan, 0) : 0.f,
                               live ? music_value(kAudioSlitScan, 1) : 0.f});
            picture  = slit_scan_.output_texture();
            bindings = slit_scan_.output_bindings();
        } else {
            double t = song_time_;
            if (song_running_ && !exporting_)
                t += std::min(double(song_clock_.nsecsElapsed()) * 1e-9, 0.2);
            camera_shake_.render(rhi_, cb, {picture, bg_texture_, region, size, y_up_in_ndc_},
                                 stage_params_, *shake_track_, t);
            picture  = camera_shake_.output_texture();
            bindings = camera_shake_.output_bindings();
        }
        if (masked) {
            picture  = draw_stage_pass(cb, after_stage_[slot].pass, 1, row, picture, stage_pre_, region);
            bindings = after_stage_[slot].pass.out_bindings;
        }

        if (chain[i].effects.empty()) continue;
        draw_after_stage(cb, after_stage_[slot], picture, chain[i].effects, region);
        drew[slot] = true;
        picture    = scene_texture_;
        bindings   = composite_bindings_;
    }
    for (size_t i = 0; i < std::size(kStageEffects); ++i)
        after_stage_[i].was_active = drew[i];
    return bindings;
}

void PreviewWidget::draw_after_stage(QRhiCommandBuffer* cb, AfterStage& after,
                                     QRhiTexture* source, const std::vector<int>& effects,
                                     const QRectF& region) {
    if (!after.bindings || after.source_id != source->globalResourceId()) {
        using B = QRhiShaderResourceBinding;
        delete after.bindings;
        after.bindings = rhi_->newShaderResourceBindings();
        after.bindings->setBindings({
            B::sampledTexture(0, B::FragmentStage, source, sampler_),
            B::uniformBuffer (1, B::FragmentStage, after.ubo),
            B::sampledTexture(2, B::FragmentStage, after.feedback, sampler_),
            B::sampledTexture(3, B::FragmentStage, texture_b_, sampler_),
            B::sampledTexture(4, B::FragmentStage, vor_map_a_, vor_map_sampler_),
            B::sampledTexture(5, B::FragmentStage, lut_texture_, sampler_),
            B::sampledTexture(6, B::FragmentStage, layer_texture_[0], sampler_),
            B::sampledTexture(7, B::FragmentStage, layer_texture_[1], sampler_),
            B::sampledTexture(8, B::FragmentStage, depth_texture_, sampler_),
        });
        after.bindings->create();
        after.source_id = source->globalResourceId();
    }

    const QSize size = scene_rt_->pixelSize();
    const float w = float(size.width()), h = float(size.height());
    EffectUBO ubo = frame_pass_ubo(region);
    pack_effect_order(ubo, effects);
    if (!contains(effects, FX_TRAILS)) ubo.feedback_intensity = 0.f;

    auto* batch = rhi_->nextResourceUpdateBatch();
    if (!after.was_active)
        batch->copyTexture(after.feedback, source);
    batch->updateDynamicBuffer(after.ubo, 0, sizeof(EffectUBO), &ubo);
    cb->beginPass(scene_rt_, QColor(0, 0, 0), {1.0f, 0}, batch);
    cb->setGraphicsPipeline(pipeline_);
    cb->setViewport({float(region.x()) * w, float(region.y()) * h,
                     float(region.width()) * w, float(region.height()) * h});
    cb->setShaderResources(after.bindings);
    cb->draw(6);
    cb->endPass();

    auto* copy = rhi_->nextResourceUpdateBatch();
    copy->copyTexture(after.feedback, scene_texture_);
    cb->resourceUpdate(copy);
}

EffectUBO PreviewWidget::frame_pass_ubo(const QRectF& region) const {
    const QSize size = scene_rt_->pixelSize();
    const float w = float(size.width()), h = float(size.height());
    EffectUBO ubo = ubo_data_;
    FrameDepth(ubo, ubo_data_);
    ubo.depth_cfg[1] = 1.f;   // uv is the frame position here
    // The picture is centred in the frame, so the shader's aspect crop lands exactly on it.
    ubo.image_ar        = w / h;
    ubo.viewport_ar     = float(w * region.width() / (h * region.height()));
    ubo.pan_x           = 0.f;
    ubo.pan_y           = 0.f;
    ubo.zoom_scale      = 1.f;
    ubo.cinematic_zoom  = 1.f;
    ubo.cinematic_pan_x = 0.f;
    ubo.cinematic_pan_y = 0.f;
    ubo.crossfade       = 0.f;
    ubo.source_dim      = 0.f;
    for (auto& e : ubo.layer_ext) e[2] = 0.f;  // the layers were drawn in the main pass
    ubo.fb_uv_offset_x  = float(region.x());
    ubo.fb_uv_offset_y  = float(region.y());
    ubo.fb_uv_scale_x   = float(region.width());
    ubo.fb_uv_scale_y   = float(region.height());
    return ubo;
}

DepthInput PreviewWidget::depth_input() const {
    EffectUBO framing{};
    FrameDepth(framing, ubo_data_);
    DepthInput d;
    d.map     = depth_texture_;
    d.present = ubo_data_.depth_cfg[0] > 0.5f;
    std::copy_n(framing.depth_xf, 4, d.xf);
    std::copy_n(framing.depth_xf2, 4, d.xf2);
    return d;
}

bool PreviewWidget::comp_active(int row) const {
    if (row < 0 || row >= kCompRows) return false;
    const EffectParams& p = stage_params_;
    return p.fx_mask[row] > 0.5f || p.fx_blend[row] > 0.5f || p.fx_opacity[row] > 0.f;
}

void PreviewWidget::StagePass::release() {
    delete ubo;
    delete bindings;
    delete out_bindings;
    delete rt;
    delete rp;
    delete out;
    *this = {};
}

QRhiTexture* PreviewWidget::draw_depth_of_field(QRhiCommandBuffer* cb, StagePass& st, int row,
                                                QRhiTexture* source, const QRectF& region) {
    if (stage_params_.dof_source < 0.5f)
        return draw_stage_pass(cb, st, 2, row, source, source, region);
    QRhiTexture* luma = draw_stage_pass(cb, luma_depth_, 3, row, source, source, region);
    return draw_stage_pass(cb, st, 2, row, source, source, region, true, luma);
}

QRhiTexture* PreviewWidget::draw_stage_pass(QRhiCommandBuffer* cb, StagePass& st, int mode,
                                            int row, QRhiTexture* source, QRhiTexture* pre,
                                            const QRectF& region, bool cinematic,
                                            QRhiTexture* depth) {
    using B = QRhiShaderResourceBinding;
    const QSize full = scene_rt_->pixelSize();
    const QSize size = mode == 3 ? QSize(std::max(1, full.width() / 4),
                                         std::max(1, full.height() / 4))
                                 : full;
    QRhiTexture* depth_map = depth ? depth : depth_texture_;
    if (!st.ubo) {
        st.ubo = rhi_->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, sizeof(EffectUBO));
        st.ubo->create();
    }
    if (!st.out || st.out->pixelSize() != size) {
        delete st.out_bindings;
        delete st.rt;
        delete st.rp;
        delete st.out;
        st.out = rhi_->newTexture(QRhiTexture::RGBA8, size, 1,
                                  QRhiTexture::RenderTarget | QRhiTexture::UsedAsTransferSource);
        st.out->create();
        st.rt = rhi_->newTextureRenderTarget({st.out});
        st.rp = st.rt->newCompatibleRenderPassDescriptor();
        st.rt->setRenderPassDescriptor(st.rp);
        st.rt->create();
        st.out_bindings = rhi_->newShaderResourceBindings();
        st.out_bindings->setBindings({
            B::sampledTexture(0, B::FragmentStage, st.out, sampler_),
            B::sampledTexture(1, B::FragmentStage, bg_texture_, sampler_),
        });
        st.out_bindings->create();
    }
    if (!st.bindings || st.source_id != source->globalResourceId() ||
        st.pre_id != pre->globalResourceId() || st.depth_id != depth_map->globalResourceId()) {
        delete st.bindings;
        st.bindings = rhi_->newShaderResourceBindings();
        st.bindings->setBindings({
            B::sampledTexture(0, B::FragmentStage, source, sampler_),
            B::uniformBuffer (1, B::FragmentStage, st.ubo),
            B::sampledTexture(2, B::FragmentStage, feedback_texture_, sampler_),
            B::sampledTexture(3, B::FragmentStage, pre, sampler_),
            B::sampledTexture(4, B::FragmentStage, vor_map_a_, vor_map_sampler_),
            B::sampledTexture(5, B::FragmentStage, lut_texture_, sampler_),
            B::sampledTexture(6, B::FragmentStage, layer_texture_[0], sampler_),
            B::sampledTexture(7, B::FragmentStage, layer_texture_[1], sampler_),
            B::sampledTexture(8, B::FragmentStage, depth_map, sampler_),
        });
        st.bindings->create();
        st.source_id = source->globalResourceId();
        st.pre_id    = pre->globalResourceId();
        st.depth_id  = depth_map->globalResourceId();
    }

    EffectUBO ubo = frame_pass_ubo(region);
    pack_effect_order(ubo, {});
    ubo.feedback_intensity = 0.f;
    if (!cinematic) {   // the picture has not had the cinematic move yet
        ubo.depth_xf2[0] = 1.f;
        ubo.depth_xf2[1] = ubo.depth_xf2[2] = 0.f;
    }
    ubo.stage_cfg[0] = float(mode);
    const EffectParams& p = stage_params_;
    const bool on = row >= 0 && row < kCompRows;
    ubo.stage_comp[0] = on ? p.fx_mask[row] : 0.f;
    ubo.stage_comp[1] = on ? p.fx_mask_invert[row] : 0.f;
    ubo.stage_comp[2] = on ? p.fx_blend[row] : 0.f;
    ubo.stage_comp[3] = on ? std::clamp(p.fx_opacity[row], 0.f, 1.f) : 0.f;
    ubo.dof_cfg2[2]   = music_is_live() ? music_value(kAudioDof, 0) : 0.f;
    if (depth) {
        // Depth of Field reads the Luma Depth drawn for it as its depth map, which
        // is framed like `source`: the same aspect crop, no pan, zoom or move.
        ubo.dof_cfg[3]   = 0.f;
        ubo.depth_cfg[0] = 1.f;
        ubo.depth_cfg[1] = 0.f;
        const float xf[4]  = {ubo.image_ar, 0.f, 0.f, 1.f};
        const float xf2[4] = {1.f, 0.f, 0.f, ubo.viewport_ar};
        std::copy_n(xf, 4, ubo.depth_xf);
        std::copy_n(xf2, 4, ubo.depth_xf2);
    }

    const float w = float(size.width()), h = float(size.height());
    auto* batch = rhi_->nextResourceUpdateBatch();
    batch->updateDynamicBuffer(st.ubo, 0, sizeof(EffectUBO), &ubo);
    cb->beginPass(st.rt, QColor(0, 0, 0), {1.0f, 0}, batch);
    cb->setGraphicsPipeline(pipeline_);
    cb->setViewport({float(region.x()) * w, float(region.y()) * h,
                     float(region.width()) * w, float(region.height()) * h});
    cb->setShaderResources(st.bindings);
    cb->draw(6);
    cb->endPass();
    return st.out;
}

void PreviewWidget::set_exporting(bool exporting, float fps) {
    exporting_ = exporting;
    export_dt_ = 1.f / std::max(1.f, fps);
    if (exporting) {   // identical simulations on every export
        stained_glass_.reset_smoke();
        watercolor_.start_over();
        datamosh_.start_over();
        slit_scan_.start_over();
        for (int i = 0; i < particle_effect_count_; ++i)
            if (is_branches(i)) last_particle_modes_[i] = -1;
    }
    setUpdatesEnabled(!exporting);
    if (!exporting)
        request_frame();
}

void PreviewWidget::set_export_resolution(QSize res) {
    export_resolution_ = res;
    viewport_ar_ = (res.isValid() && res.height() > 0)
        ? float(res.width()) / float(res.height()) : image_ar_;
    ubo_data_.viewport_ar = viewport_ar_;
    request_frame();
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
    if (depth_pick_ && event->button() == Qt::LeftButton) {
        // The frame position, then the shader's own steps: the cinematic move, the
        // picture's pan and zoom, and its aspect crop (depth_map in image.frag).
        const EffectUBO& u = ubo_data_;
        float x = (float(event->position().x()) / float(std::max(1, width())) - u.fb_uv_offset_x) /
                  std::max(u.fb_uv_scale_x, 1e-6f);
        float y = (float(event->position().y()) / float(std::max(1, height())) - u.fb_uv_offset_y) /
                  std::max(u.fb_uv_scale_y, 1e-6f);
        if (y_up_in_ndc_) y = 1.f - y;
        x = (x - 0.5f) / u.cinematic_zoom + 0.5f - u.cinematic_pan_x;
        y = (y - 0.5f) / u.cinematic_zoom + 0.5f - u.cinematic_pan_y;
        x = (x - 0.5f) / u.zoom_scale + 0.5f - u.pan_x;
        y = (y - 0.5f) / u.zoom_scale + 0.5f - u.pan_y;
        if (u.image_ar > u.viewport_ar) {
            const float f = u.viewport_ar / u.image_ar;
            x = (1.f - f) * 0.5f + x * f;
        } else {
            const float f = u.image_ar / u.viewport_ar;
            y = (1.f - f) * 0.5f + y * f;
        }
        if (!depth_shown_.isNull()) {
            const int px = std::clamp(int(x * float(depth_shown_.width())), 0, depth_shown_.width() - 1);
            const int py = std::clamp(int(y * float(depth_shown_.height())), 0, depth_shown_.height() - 1);
            emit depth_picked(float(qRed(depth_shown_.pixel(px, py))) / 255.f);
        }
        set_depth_pick(false);
        return;
    }
    if (mode_ == RenderMode::k3D || mode_ == RenderMode::kRaytraced) {
        CameraController& ctrl = (view_mode_ == ViewMode::kWorld) ? camera2_ctrl_ : camera_ctrl_;
        ctrl.set_viewport_size(size());
        if (event->button() == Qt::LeftButton)
            ctrl.mouse_press(event->pos());
        if (event->button() == Qt::RightButton)
            ctrl.mouse_press_right(event->pos());
    }
}

void PreviewWidget::mouseMoveEvent(QMouseEvent* event) {
    if (exporting_) return;
    if (mode_ == RenderMode::k3D || mode_ == RenderMode::kRaytraced) {
        CameraController& ctrl = (view_mode_ == ViewMode::kWorld) ? camera2_ctrl_ : camera_ctrl_;
        Camera3D& cam = (view_mode_ == ViewMode::kWorld) ? camera2_ : scene_3d_.camera;
        if (event->buttons() & Qt::LeftButton) {
            ctrl.mouse_move(event->pos(), cam);
            request_frame();
        }
        if (event->buttons() & Qt::RightButton) {
            ctrl.mouse_move_right(event->pos(), cam);
            request_frame();
        }
    }
}

void PreviewWidget::mouseReleaseEvent(QMouseEvent* event) {
    if (exporting_) return;
    if (mode_ == RenderMode::k3D || mode_ == RenderMode::kRaytraced) {
        CameraController& ctrl = (view_mode_ == ViewMode::kWorld) ? camera2_ctrl_ : camera_ctrl_;
        if (event->button() == Qt::LeftButton)
            ctrl.mouse_release();
        if (event->button() == Qt::RightButton)
            ctrl.mouse_release_right();
    }
}

void PreviewWidget::wheelEvent(QWheelEvent* event) {
    if (exporting_) return;
    if (mode_ == RenderMode::k3D || mode_ == RenderMode::kRaytraced) {
        CameraController& ctrl = (view_mode_ == ViewMode::kWorld) ? camera2_ctrl_ : camera_ctrl_;
        Camera3D& cam = (view_mode_ == ViewMode::kWorld) ? camera2_ : scene_3d_.camera;
        ctrl.wheel(float(event->angleDelta().y()) / 120.f, cam);
        request_frame();
    }
}

void PreviewWidget::set_render_mode(RenderMode mode) {
    mode_ = mode;
    request_frame();
}

void PreviewWidget::set_scene_visible(bool visible) {
    scene_3d_visible_ = visible;
    request_frame();
}

void PreviewWidget::set_scene(Scene3D scene) {
    if (!scene.meshes.empty()) {
        const float d = std::max(scene.camera.distance, 0.1f);
        camera_ctrl_.set_distance_limits(d * 0.01f, d * 20.f);
        scene_3d_.camera = scene.camera;
        scene_3d_.light  = scene.light;
    }
    pending_ops_.push_back({PendingOp::Type::Clear, -1, {}});
    if (!scene.meshes.empty()) {
        selected_object_id_ = 0;
        pending_ops_.push_back({PendingOp::Type::Add, 0, std::move(scene)});
    } else {
        selected_object_id_ = -1;
    }
    scene_3d_dirty_ = true;
    rt_scene_dirty_ = true;
    request_frame();
}

void PreviewWidget::add_scene_object(const Scene3D& scene, int object_id) {
    if (gpu_meshes_.empty() && pending_ops_.empty()) {
        const float d = std::max(scene.camera.distance, 0.1f);
        camera_ctrl_.set_distance_limits(d * 0.01f, d * 20.f);
        scene_3d_.camera = scene.camera;
    }
    scene_3d_.light  = scene.light;
    selected_object_id_ = object_id;
    pending_ops_.push_back({PendingOp::Type::Add, object_id, scene});
    scene_3d_dirty_ = true;
    rt_scene_dirty_ = true;
    request_frame();
}

void PreviewWidget::remove_scene_object(int object_id) {
    if (splats_.contains(object_id)) {
        splats_.remove(object_id);
        if (selected_object_id_ == object_id) selected_object_id_ = -1;
        request_frame();
        return;
    }
    pending_ops_.erase(
        std::remove_if(pending_ops_.begin(), pending_ops_.end(),
            [object_id](const PendingOp& op) {
                return op.type == PendingOp::Type::Add && op.object_id == object_id;
            }),
        pending_ops_.end());
    pending_ops_.push_back({PendingOp::Type::Remove, object_id, {}});
    if (selected_object_id_ == object_id) selected_object_id_ = -1;
    scene_3d_dirty_ = true;
    rt_scene_dirty_ = true;
    request_frame();
}

void PreviewWidget::clear_all_objects() {
    pending_ops_.clear();
    pending_ops_.push_back({PendingOp::Type::Clear, -1, {}});
    selected_object_id_ = -1;
    scene_3d_dirty_     = true;
    rt_scene_dirty_     = true;
    request_frame();
}

void PreviewWidget::set_selected_object(int object_id) {
    selected_object_id_ = object_id;
}

void PreviewWidget::set_object_visible(int object_id, bool visible) {
    splats_.set_visible(object_id, visible);
    for (auto& gm : gpu_meshes_) {
        if (gm.object_id == object_id)
            gm.visible = visible;
    }
    rt_scene_dirty_ = true;
    request_frame();
}

void PreviewWidget::add_splat_object(std::shared_ptr<const SplatCloud> cloud, int object_id) {
    splats_.add(object_id, std::move(cloud));
    selected_object_id_ = object_id;
    request_frame();
}

void PreviewWidget::set_splat_params(int object_id, const SplatEffectParams& params) {
    splats_.set_params(object_id, params);
    request_frame();
}

void PreviewWidget::set_camera_3d(const Camera3D& camera) {
    scene_3d_.camera = camera;
    const float d = std::max(camera.distance, 0.1f);
    camera_ctrl_.set_distance_limits(std::min(d * 0.01f, 0.05f), std::max(d * 20.f, 50.f));
    request_frame();
}

float PreviewWidget::far_plane(float cam_dist, const QVector3D& cam_pos) const {
    return std::max(cam_dist * 10.f, splats_.active() ? splats_.far_distance(cam_pos) : 0.f);
}

void PreviewWidget::prepare_splats(QRhiCommandBuffer* cb, const QMatrix4x4& view,
                                   const QMatrix4x4& proj, const QSize& size,
                                   float near_plane, float far_plane) {
    if (!splats_.active()) return;
    QElapsedTimer t;
    if (profiling_) { rhi_->finish(); t.start(); }
    splats_.prepare(rhi_, cb, scene_3d_rp_desc_, view, proj, size, near_plane, far_plane);
    if (profiling_) {
        rhi_->finish();
        profile_splat_ms_ += double(t.nsecsElapsed()) * 1e-6;
    }
}

void PreviewWidget::profile_begin() {
    if (!profiling_) return;
    rhi_->finish();
    profile_clock_.start();
}

void PreviewWidget::profile_end() {
    if (!profiling_) return;
    rhi_->finish();
    profile_frame_ms_ += double(profile_clock_.nsecsElapsed()) * 1e-6;
    if (++profile_frames_ == 120) {
        const QSize size = scene_rt_ ? scene_rt_->pixelSize() : QSize();
        std::fprintf(stderr,
                     "kaos-reactor profile %dx%d: 3D frame %.2f ms, splat projection + sort %.2f ms\n",
                     size.width(), size.height(), profile_frame_ms_ / profile_frames_,
                     profile_splat_ms_ / profile_frames_);
        profile_frames_   = 0;
        profile_frame_ms_ = 0.0;
        profile_splat_ms_ = 0.0;
    }
}

void PreviewWidget::set_selected_light(int idx) {
    selected_light_idx_ = idx;
}

void PreviewWidget::set_effect_3d_params(const Effect3DParams& p) {
    effect_3d_ = p;
}

void PreviewWidget::set_object_transform(const Transform3D& t) {
    object_transform_ = t;
    splats_.set_transform(selected_object_id_, t);
    for (auto& gm : gpu_meshes_) {
        if (gm.object_id == selected_object_id_)
            gm.transform = t;
    }
    rt_scene_dirty_ = true;
    request_frame();
}

void PreviewWidget::set_mesh_material(int idx, const Material3D& mat) {
    int sub = 0;
    for (auto& gm : gpu_meshes_) {
        if (gm.object_id == selected_object_id_) {
            if (sub == idx) { gm.material = mat; break; }
            ++sub;
        }
    }
    rt_scene_dirty_ = true;
    request_frame();
}

void PreviewWidget::set_mesh_flat_shading(int object_id, bool flat) {
    bool changed = false;
    for (auto& gm : gpu_meshes_) {
        if (gm.object_id != object_id || gm.flat_shading == flat) continue;
        gm.flat_shading = flat;
        // Null out GPU buffers so process_pending_scene() recreates them
        // with the correct normals from the CPU vertex copy.
        delete gm.vbuf; gm.vbuf = nullptr;
        delete gm.ibuf; gm.ibuf = nullptr;
        changed = true;
    }
    if (changed) {
        scene_3d_dirty_ = true;
        rt_scene_dirty_ = true;
        request_frame();
    }
}

void PreviewWidget::set_particle_effects(const std::vector<ParticleParams>& effects) {
    pending_particle_effects_ = effects;
    pending_particle_effects_valid_ = true;
    request_frame();
}

void PreviewWidget::set_key_light(const Light3D& light) {
    scene_3d_.light = light;
    request_frame();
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
    request_frame();
}

void PreviewWidget::set_ambient_light(QVector3D color, float intensity) {
    ubo_3d_.ambient[0] = color.x();
    ubo_3d_.ambient[1] = color.y();
    ubo_3d_.ambient[2] = color.z();
    ubo_3d_.ambient[3] = intensity;
    request_frame();
}

void PreviewWidget::releaseResources() {
    release_fences();
    cleanup();
    delete texture_;    texture_   = nullptr;
    delete texture_b_;  texture_b_ = nullptr;
    delete lut_texture_; lut_texture_ = nullptr;
    for (QRhiTexture*& t : layer_texture_) { delete t; t = nullptr; }
    delete depth_texture_;
    depth_texture_ = nullptr;
    stained_glass_.release();
    camera_shake_.release();
    watercolor_.release();
    datamosh_.release();
    pixel_sort_.release();
    slit_scan_.release();
    splats_.release();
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
    init_frustum_resources();

    particles_supported_ = rhi_->isFeatureSupported(QRhi::Compute);
    if (particles_supported_) {
        init_particle_resources(cb);
        init_raytrace_resources(cb);

        // cleanup() (via cleanup_particle_resources) zeroed particle_effect_count_
        // and freed every per-slot resource. init_particle_resources only rebuilds
        // slot 0 and the shared pipelines, so the active effect configuration must
        // be re-applied. Re-arm the pending effects (retained across cleanup) so the
        // next render restores them. Without this, any render-target resize — most
        // notably setFixedColorBufferSize() at export start, or an export
        // resolution/aspect-ratio change — permanently drops all particle systems.
        if (!pending_particle_effects_.empty())
            pending_particle_effects_valid_ = true;
    }

    // Mark scene dirty so the pending_ops_ queue (or context-restore GPU rebuild)
    // is processed on the first render.
    scene_3d_dirty_ = true;

    auto* batch = rhi_->nextResourceUpdateBatch();
    batch->updateDynamicBuffer(uniform_buffer_3d_, 0, sizeof(Scene3DUBO), &ubo_3d_);
    cb->resourceUpdate(batch);
}

void PreviewWidget::set_particle_budget_bytes(qint64 bytes) {
    // 64 B per particle; snap down to a whole number of compute workgroups.
    qint64 count = bytes / 64;
    count = (count / kParticleGroup) * kParticleGroup;
    if (count < kParticleGroup) count = kParticleGroup;
    if (int(count) == max_particles_) return;
    pending_max_particles_ = int(count);
    request_frame();
}

void PreviewWidget::init_particle_slot(int slot, QRhiCommandBuffer* cb) {
    const quint32 ssbo_size = quint32(max_particles_) * 64u;
    particle_ssbos_[slot] = rhi_->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::StorageBuffer, ssbo_size);
    particle_ssbos_[slot]->create();
    std::vector<uint8_t> zeros(ssbo_size, 0u);
    auto* init_batch = rhi_->nextResourceUpdateBatch();
    init_batch->updateDynamicBuffer(particle_ssbos_[slot], 0, ssbo_size, zeros.data());
    cb->resourceUpdate(init_batch);

    particle_compute_ubos_[slot] = rhi_->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer,
                                                   sizeof(ParticleComputeUBO));
    particle_compute_ubos_[slot]->create();
    particle_render_ubos_[slot] = rhi_->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer,
                                                  sizeof(ParticleRenderUBO));
    particle_render_ubos_[slot]->create();

    rebuild_particle_slot_bindings(slot);

    particle_write_heads_[slot]    = 0;
    particle_elapsed_arr_[slot]    = 0.f;
    last_particle_modes_[slot]     = -1;
}

void PreviewWidget::cleanup_particle_slot(int slot) {
    delete branches_[slot].bindings;             branches_[slot].bindings              = nullptr;
    delete branches_[slot].segments;             branches_[slot].segments              = nullptr;
    delete particle_compute_bindings_arr_[slot]; particle_compute_bindings_arr_[slot] = nullptr;
    delete particle_render_bindings_arr_[slot];  particle_render_bindings_arr_[slot]  = nullptr;
    delete particle_render_ubos_[slot];          particle_render_ubos_[slot]           = nullptr;
    delete particle_compute_ubos_[slot];         particle_compute_ubos_[slot]          = nullptr;
    delete particle_ssbos_[slot];                particle_ssbos_[slot]                 = nullptr;
}

void PreviewWidget::rebuild_particle_slot_bindings(int slot) {
    delete particle_compute_bindings_arr_[slot];
    particle_compute_bindings_arr_[slot] = rhi_->newShaderResourceBindings();
    particle_compute_bindings_arr_[slot]->setBindings({
        QRhiShaderResourceBinding::uniformBuffer(
            0, QRhiShaderResourceBinding::ComputeStage, particle_compute_ubos_[slot]),
        QRhiShaderResourceBinding::bufferLoadStore(
            1, QRhiShaderResourceBinding::ComputeStage, particle_ssbos_[slot]),
    });
    particle_compute_bindings_arr_[slot]->create();

    delete particle_render_bindings_arr_[slot];
    particle_render_bindings_arr_[slot] = rhi_->newShaderResourceBindings();
    particle_render_bindings_arr_[slot]->setBindings({
        QRhiShaderResourceBinding::bufferLoad(
            0, QRhiShaderResourceBinding::VertexStage, particle_ssbos_[slot]),
        QRhiShaderResourceBinding::uniformBuffer(
            1, QRhiShaderResourceBinding::VertexStage, particle_render_ubos_[slot]),
    });
    particle_render_bindings_arr_[slot]->create();

    rebuild_branch_bindings(slot);
}

void PreviewWidget::rebuild_branch_bindings(int slot) {
    using B = QRhiShaderResourceBinding;
    Branches& b = branches_[slot];
    if (!b.segments) {
        b.segments = rhi_->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::StorageBuffer,
                                     quint32(BranchGrower::kMaxSegments * sizeof(BranchGrower::Segment)));
        b.segments->create();
    }
    delete b.bindings;
    b.bindings = rhi_->newShaderResourceBindings();
    b.bindings->setBindings({
        B::uniformBuffer  (0, B::ComputeStage, particle_compute_ubos_[slot]),
        B::bufferLoadStore(1, B::ComputeStage, particle_ssbos_[slot]),
        B::bufferLoad     (2, B::ComputeStage, b.segments),
    });
    b.bindings->create();
}

void PreviewWidget::grow_branches(int slot, ParticleComputeUBO& c, bool restart,
                                  QRhiResourceUpdateBatch* batch) {
    const auto& pp = particle_effects_[slot];
    Branches&   b  = branches_[slot];
    if (restart) {
        b.grower.reset();
        b.clock.invalidate();
        particle_elapsed_arr_[slot] = 0.f;
        particle_write_heads_[slot] = 0;
    }
    const float dt      = step_seconds(b.clock);
    const float history = std::max(pp.lifetime_max, 0.2f);
    const float radius  = pp.lorenz_scale * 25.f;
    const bool  live    = music_is_live();
    particle_elapsed_arr_[slot] += dt;

    b.grower.step(dt, {pp.speed_max, pp.speed_min, history, pp.audio_react,
                       {c.emitter_dir[0], c.emitter_dir[1], c.emitter_dir[2]}, pp.spread},
                  live ? branch_music(pp) : BranchGrower::Music{});
    // Density counts for a 256K buffer; larger particle budgets fill in proportionally.
    const float    per_length = pp.spawn_rate * 0.55f * float(max_particles_) / float(1 << 18);
    const uint32_t spawn_n    = b.grower.assign_points(per_length, uint32_t(max_particles_), history);
    const auto&    segments   = b.grower.segments();
    if (spawn_n > 0)
        batch->updateDynamicBuffer(b.segments, 0,
                                   quint32(segments.size() * sizeof(BranchGrower::Segment)),
                                   segments.data());

    c.write_head  = particle_write_heads_[slot];
    c.spawn_count = spawn_n;
    particle_write_heads_[slot] = (c.write_head + spawn_n) % uint32_t(max_particles_);
    c.speed[2]  = dt;
    c.speed[3]  = particle_elapsed_arr_[slot];
    c.fluid0[0] = radius;
    c.fluid0[1] = pp.field_strength;
    c.fluid0[2] = pp.noise_freq;
    c.fluid0[3] = history;
    c.fluid1[0] = b.grower.level() * pp.audio_react;
    c.fluid1[1] = b.grower.surge() * pp.audio_react;
    c.fluid1[2] = restart ? 1.f : 0.f;
    c.fluid1[3] = float(segments.size());
}

void PreviewWidget::rebuild_fluid_slot_bindings(int slot) {
    using B = QRhiShaderResourceBinding;

    // fluid_bindings_ points at this slot's SSBO + compute UBO.
    if (fluid_bindings_) {
        fluid_bindings_->setBindings({
            B::uniformBuffer  (0, B::ComputeStage, particle_compute_ubos_[slot]),
            B::bufferLoadStore(1, B::ComputeStage, particle_ssbos_[slot]),
            B::bufferLoadStore(2, B::ComputeStage, fluid_pred_),
            B::bufferLoadStore(3, B::ComputeStage, fluid_grid_count_),
            B::bufferLoadStore(4, B::ComputeStage, fluid_grid_items_),
            B::bufferLoadStore(5, B::ComputeStage, fluid_delta_),
        });
        fluid_bindings_->create();
    }

    // fluid_billboard_bindings_ points at this slot's SSBO + render UBO.
    if (fluid_billboard_bindings_) {
        fluid_billboard_bindings_->setBindings({
            B::bufferLoad   (0, B::VertexStage,   particle_ssbos_[slot]),
            B::uniformBuffer(1, B::VertexStage,   particle_render_ubos_[slot]),
            B::uniformBuffer(2, B::FragmentStage, fluid_billboard_ubo_),
        });
        fluid_billboard_bindings_->create();
    }

    // fsurf_depth_bindings_ also reads from the fluid slot's SSBO/render UBO.
    if (fsurf_depth_bindings_) {
        fsurf_depth_bindings_->setBindings({
            B::bufferLoad   (0, B::VertexStage,            particle_ssbos_[slot]),
            B::uniformBuffer(1, B::VertexStage | B::FragmentStage,
                               particle_render_ubos_[slot]),
        });
        fsurf_depth_bindings_->create();
    }
}

void PreviewWidget::init_particle_resources(QRhiCommandBuffer* cb) {
    // Slot 0 must exist before creating the shared pipelines (they reference its bindings
    // to establish the layout; other slots use compatible layouts at draw time).
    init_particle_slot(0, cb);

    particle_compute_ = rhi_->newComputePipeline();
    particle_compute_->setShaderStage(
        {QRhiShaderStage::Compute, load_shader("particle_update.comp.qsb")});
    particle_compute_->setShaderResourceBindings(particle_compute_bindings_arr_[0]);
    particle_compute_->create();

    particle_pipeline_ = rhi_->newGraphicsPipeline();
    particle_pipeline_->setShaderStages({
        {QRhiShaderStage::Vertex,   load_shader("particle.vert.qsb")},
        {QRhiShaderStage::Fragment, load_shader("particle.frag.qsb")},
    });
    particle_pipeline_->setVertexInputLayout({});
    particle_pipeline_->setShaderResourceBindings(particle_render_bindings_arr_[0]);
    particle_pipeline_->setRenderPassDescriptor(scene_3d_rp_desc_);
    particle_pipeline_->setTopology(QRhiGraphicsPipeline::Triangles);
    particle_pipeline_->setCullMode(QRhiGraphicsPipeline::None);
    particle_pipeline_->setDepthTest(true);
    particle_pipeline_->setDepthWrite(false);
    particle_pipeline_->setDepthOp(QRhiGraphicsPipeline::Less);
    QRhiGraphicsPipeline::TargetBlend blend;
    blend.enable   = true;
    blend.srcColor = QRhiGraphicsPipeline::One;
    blend.dstColor = QRhiGraphicsPipeline::OneMinusSrcAlpha;
    blend.srcAlpha = QRhiGraphicsPipeline::One;
    blend.dstAlpha = QRhiGraphicsPipeline::OneMinusSrcAlpha;
    particle_pipeline_->setTargetBlends({blend});
    particle_pipeline_->create();

    branches_compute_ = rhi_->newComputePipeline();
    branches_compute_->setShaderStage({QRhiShaderStage::Compute, load_shader("branches.comp.qsb")});
    branches_compute_->setShaderResourceBindings(branches_[0].bindings);
    branches_compute_->create();

    branches_pipeline_ = rhi_->newGraphicsPipeline();
    branches_pipeline_->setShaderStages({
        {QRhiShaderStage::Vertex,   load_shader("branches.vert.qsb")},
        {QRhiShaderStage::Fragment, load_shader("branches.frag.qsb")},
    });
    branches_pipeline_->setVertexInputLayout({});
    branches_pipeline_->setShaderResourceBindings(particle_render_bindings_arr_[0]);
    branches_pipeline_->setRenderPassDescriptor(scene_3d_rp_desc_);
    branches_pipeline_->setDepthTest(true);
    branches_pipeline_->setDepthWrite(false);
    branches_pipeline_->setTargetBlends({blend});
    branches_pipeline_->create();

    // Mode-27 oil billboard: extra UBO carries live colour-picker values.
    fluid_billboard_ubo_ = rhi_->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer,
                                            sizeof(FluidBillboardUBO));
    fluid_billboard_ubo_->create();

    fluid_billboard_bindings_ = rhi_->newShaderResourceBindings();
    fluid_billboard_bindings_->setBindings({
        QRhiShaderResourceBinding::bufferLoad(
            0, QRhiShaderResourceBinding::VertexStage, particle_ssbos_[0]),
        QRhiShaderResourceBinding::uniformBuffer(
            1, QRhiShaderResourceBinding::VertexStage, particle_render_ubos_[0]),
        QRhiShaderResourceBinding::uniformBuffer(
            2, QRhiShaderResourceBinding::FragmentStage, fluid_billboard_ubo_),
    });
    fluid_billboard_bindings_->create();

    fluid_billboard_pipeline_ = rhi_->newGraphicsPipeline();
    fluid_billboard_pipeline_->setShaderStages({
        {QRhiShaderStage::Vertex,   load_shader("particle.vert.qsb")},
        {QRhiShaderStage::Fragment, load_shader("fluid_billboard.frag.qsb")},
    });
    fluid_billboard_pipeline_->setVertexInputLayout({});
    fluid_billboard_pipeline_->setShaderResourceBindings(fluid_billboard_bindings_);
    fluid_billboard_pipeline_->setRenderPassDescriptor(scene_3d_rp_desc_);
    fluid_billboard_pipeline_->setTopology(QRhiGraphicsPipeline::Triangles);
    fluid_billboard_pipeline_->setCullMode(QRhiGraphicsPipeline::None);
    fluid_billboard_pipeline_->setDepthTest(true);
    fluid_billboard_pipeline_->setDepthWrite(false);
    fluid_billboard_pipeline_->setDepthOp(QRhiGraphicsPipeline::Less);
    QRhiGraphicsPipeline::TargetBlend fluid_blend;
    fluid_blend.enable   = true;
    fluid_blend.srcColor = QRhiGraphicsPipeline::One;
    fluid_blend.dstColor = QRhiGraphicsPipeline::OneMinusSrcAlpha;
    fluid_blend.srcAlpha = QRhiGraphicsPipeline::One;
    fluid_blend.dstAlpha = QRhiGraphicsPipeline::OneMinusSrcAlpha;
    fluid_billboard_pipeline_->setTargetBlends({fluid_blend});
    fluid_billboard_pipeline_->create();

    init_fluid_resources();
    init_fluid_surface_resources(cb);
}

void PreviewWidget::init_fluid_resources() {
    const quint32 pred_size  = quint32(max_particles_) * 16u;
    const quint32 count_size = quint32(kFluidCells) * 4u;
    const quint32 items_size = quint32(kFluidCells) * quint32(kFluidMaxPer) * 4u;

    fluid_pred_ = rhi_->newBuffer(QRhiBuffer::Static, QRhiBuffer::StorageBuffer, pred_size);
    fluid_pred_->create();
    fluid_delta_ = rhi_->newBuffer(QRhiBuffer::Static, QRhiBuffer::StorageBuffer, pred_size);
    fluid_delta_->create();
    fluid_grid_count_ = rhi_->newBuffer(QRhiBuffer::Static, QRhiBuffer::StorageBuffer, count_size);
    fluid_grid_count_->create();
    fluid_grid_items_ = rhi_->newBuffer(QRhiBuffer::Static, QRhiBuffer::StorageBuffer, items_size);
    fluid_grid_items_->create();

    // Fluid bindings initially point at slot 0 (updated by rebuild_fluid_slot_bindings
    // when the fluid effect is assigned to a different slot at runtime).
    const int fs = (fluid_effect_slot_ >= 0) ? fluid_effect_slot_ : 0;
    using B = QRhiShaderResourceBinding;
    fluid_bindings_ = rhi_->newShaderResourceBindings();
    fluid_bindings_->setBindings({
        B::uniformBuffer  (0, B::ComputeStage, particle_compute_ubos_[fs]),
        B::bufferLoadStore(1, B::ComputeStage, particle_ssbos_[fs]),
        B::bufferLoadStore(2, B::ComputeStage, fluid_pred_),
        B::bufferLoadStore(3, B::ComputeStage, fluid_grid_count_),
        B::bufferLoadStore(4, B::ComputeStage, fluid_grid_items_),
        B::bufferLoadStore(5, B::ComputeStage, fluid_delta_),
    });
    fluid_bindings_->create();

    auto make_pipe = [this](const char* qsb) {
        auto* p = rhi_->newComputePipeline();
        p->setShaderStage({QRhiShaderStage::Compute, load_shader(qsb)});
        p->setShaderResourceBindings(fluid_bindings_);
        p->create();
        return p;
    };
    fluid_predict_     = make_pipe("fluid_predict.comp.qsb");
    fluid_grid_clear_  = make_pipe("fluid_grid_clear.comp.qsb");
    fluid_grid_insert_ = make_pipe("fluid_grid_insert.comp.qsb");
    fluid_density_     = make_pipe("fluid_density.comp.qsb");
    fluid_correct_     = make_pipe("fluid_correct.comp.qsb");
    fluid_apply_       = make_pipe("fluid_apply.comp.qsb");
    fluid_finalize_    = make_pipe("fluid_finalize.comp.qsb");
}

void PreviewWidget::cleanup_fluid_resources() {
    for (QRhiComputePipeline** p : {&fluid_predict_, &fluid_grid_clear_, &fluid_grid_insert_,
                                    &fluid_density_, &fluid_correct_, &fluid_apply_,
                                    &fluid_finalize_}) {
        delete *p; *p = nullptr;
    }
    delete fluid_bindings_;    fluid_bindings_    = nullptr;
    delete fluid_pred_;        fluid_pred_        = nullptr;
    delete fluid_delta_;       fluid_delta_       = nullptr;
    delete fluid_grid_count_;  fluid_grid_count_  = nullptr;
    delete fluid_grid_items_;  fluid_grid_items_  = nullptr;
}

void PreviewWidget::init_fluid_surface_resources(QRhiCommandBuffer* cb) {
    const QSize sz = renderTarget()->pixelSize();

    fsurf_depth_tex_ = rhi_->newTexture(QRhiTexture::R32F, sz, 1, QRhiTexture::RenderTarget);
    fsurf_depth_tex_->create();
    fsurf_blur_a_tex_ = rhi_->newTexture(QRhiTexture::R32F, sz, 1, QRhiTexture::RenderTarget);
    fsurf_blur_a_tex_->create();
    fsurf_blur_b_tex_ = rhi_->newTexture(QRhiTexture::R32F, sz, 1, QRhiTexture::RenderTarget);
    fsurf_blur_b_tex_->create();

    fsurf_depth_buf_ = rhi_->newRenderBuffer(QRhiRenderBuffer::DepthStencil, sz, 1);
    fsurf_depth_buf_->create();

    // Single R32F colour attachment + depth (no MRT — avoids format-combination issues).
    {
        QRhiTextureRenderTargetDescription desc;
        desc.setColorAttachments({QRhiColorAttachment(fsurf_depth_tex_)});
        desc.setDepthStencilBuffer(fsurf_depth_buf_);
        fsurf_depth_rt_ = rhi_->newTextureRenderTarget(desc);
        fsurf_depth_rp_ = fsurf_depth_rt_->newCompatibleRenderPassDescriptor();
        fsurf_depth_rt_->setRenderPassDescriptor(fsurf_depth_rp_);
        fsurf_depth_rt_->create();
    }
    {
        fsurf_blur_a_rt_ = rhi_->newTextureRenderTarget({fsurf_blur_a_tex_});
        fsurf_blur_a_rp_ = fsurf_blur_a_rt_->newCompatibleRenderPassDescriptor();
        fsurf_blur_a_rt_->setRenderPassDescriptor(fsurf_blur_a_rp_);
        fsurf_blur_a_rt_->create();
    }
    {
        // Blur B reuses blur A's render pass descriptor — same R32F format,
        // so the shared blur pipeline is compatible with both passes.
        fsurf_blur_b_rt_ = rhi_->newTextureRenderTarget({fsurf_blur_b_tex_});
        fsurf_blur_b_rt_->setRenderPassDescriptor(fsurf_blur_a_rp_);
        fsurf_blur_b_rt_->create();
        // fsurf_blur_b_rp_ stays nullptr (owned by blur_a).
    }

    fsurf_blur_x_ubo_ = rhi_->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer,
                                         sizeof(FluidBlurUBO));
    fsurf_blur_x_ubo_->create();
    fsurf_blur_y_ubo_ = rhi_->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer,
                                         sizeof(FluidBlurUBO));
    fsurf_blur_y_ubo_->create();
    fsurf_ubo_ = rhi_->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer,
                                  sizeof(FluidSurfaceUBO));
    fsurf_ubo_->create();

    // Upload initial blur step values (updated on viewport resize via re-init).
    // Step of 3 pixels per tap: 25 taps × 3 = ±36 px reach, which exceeds the
    // ~22 px sphere-radius at typical camera distance.  Larger reach is needed
    // to smooth out centre-depth discontinuities between adjacent particles.
    FluidBlurUBO bx{};
    bx.step[0] = 3.f / float(sz.width());
    bx.step[1] = 0.f;
    FluidBlurUBO by{};
    by.step[0] = 0.f;
    by.step[1] = 3.f / float(sz.height());
    auto* batch = rhi_->nextResourceUpdateBatch();
    batch->updateDynamicBuffer(fsurf_blur_x_ubo_, 0, sizeof(FluidBlurUBO), &bx);
    batch->updateDynamicBuffer(fsurf_blur_y_ubo_, 0, sizeof(FluidBlurUBO), &by);
    cb->resourceUpdate(batch);

    rebuild_fluid_surface_bindings();

    // ── Depth / sphere-imposter pipeline ─────────────────────────────────────
    fsurf_depth_pipeline_ = rhi_->newGraphicsPipeline();
    fsurf_depth_pipeline_->setShaderStages({
        {QRhiShaderStage::Vertex,   load_shader("fluid_depth.vert.qsb")},
        {QRhiShaderStage::Fragment, load_shader("fluid_depth.frag.qsb")},
    });
    fsurf_depth_pipeline_->setVertexInputLayout({});
    fsurf_depth_pipeline_->setShaderResourceBindings(fsurf_depth_bindings_);
    fsurf_depth_pipeline_->setRenderPassDescriptor(fsurf_depth_rp_);
    fsurf_depth_pipeline_->setTopology(QRhiGraphicsPipeline::Triangles);
    fsurf_depth_pipeline_->setCullMode(QRhiGraphicsPipeline::None);
    fsurf_depth_pipeline_->setDepthTest(true);
    fsurf_depth_pipeline_->setDepthWrite(true);
    fsurf_depth_pipeline_->setDepthOp(QRhiGraphicsPipeline::Less);
    // Nearest sphere wins via depth test; single R32F colour attachment.
    QRhiGraphicsPipeline::TargetBlend no_blend;
    no_blend.enable = false;
    fsurf_depth_pipeline_->setTargetBlends({no_blend});
    if (!fsurf_depth_pipeline_->create()) {
        qWarning("kaos-reactor: fsurf_depth_pipeline_ creation failed");
        delete fsurf_depth_pipeline_; fsurf_depth_pipeline_ = nullptr;
        return;
    }

    // ── Bilateral blur pipeline (shared for X and Y passes) ──────────────────
    fsurf_blur_pipeline_ = rhi_->newGraphicsPipeline();
    fsurf_blur_pipeline_->setShaderStages({
        {QRhiShaderStage::Vertex,   load_shader("image.vert.qsb")},
        {QRhiShaderStage::Fragment, load_shader("fluid_blur.frag.qsb")},
    });
    fsurf_blur_pipeline_->setVertexInputLayout({});
    fsurf_blur_pipeline_->setShaderResourceBindings(fsurf_blur_x_bindings_);
    fsurf_blur_pipeline_->setRenderPassDescriptor(fsurf_blur_a_rp_);
    fsurf_blur_pipeline_->setTopology(QRhiGraphicsPipeline::Triangles);
    fsurf_blur_pipeline_->setCullMode(QRhiGraphicsPipeline::None);
    fsurf_blur_pipeline_->setDepthTest(false);
    fsurf_blur_pipeline_->setDepthWrite(false);
    QRhiGraphicsPipeline::TargetBlend opaque;
    opaque.enable = false;
    fsurf_blur_pipeline_->setTargetBlends({opaque});
    if (!fsurf_blur_pipeline_->create()) {
        qWarning("kaos-reactor: fsurf_blur_pipeline_ creation failed");
        delete fsurf_blur_pipeline_; fsurf_blur_pipeline_ = nullptr;
        delete fsurf_depth_pipeline_; fsurf_depth_pipeline_ = nullptr;
        return;
    }

    // ── Fluid surface composite pipeline ─────────────────────────────────────
    fsurf_pipeline_ = rhi_->newGraphicsPipeline();
    fsurf_pipeline_->setShaderStages({
        {QRhiShaderStage::Vertex,   load_shader("image.vert.qsb")},
        {QRhiShaderStage::Fragment, load_shader("fluid_surface.frag.qsb")},
    });
    fsurf_pipeline_->setVertexInputLayout({});
    fsurf_pipeline_->setShaderResourceBindings(fsurf_bindings_);
    fsurf_pipeline_->setRenderPassDescriptor(scene_rp_desc_);
    fsurf_pipeline_->setTopology(QRhiGraphicsPipeline::Triangles);
    fsurf_pipeline_->setCullMode(QRhiGraphicsPipeline::None);
    fsurf_pipeline_->setDepthTest(false);
    fsurf_pipeline_->setDepthWrite(false);
    opaque.enable = false;
    fsurf_pipeline_->setTargetBlends({opaque});
    if (!fsurf_pipeline_->create()) {
        qWarning("kaos-reactor: fsurf_pipeline_ creation failed");
        delete fsurf_pipeline_;      fsurf_pipeline_      = nullptr;
        delete fsurf_blur_pipeline_; fsurf_blur_pipeline_ = nullptr;
        delete fsurf_depth_pipeline_; fsurf_depth_pipeline_ = nullptr;
        return;
    }
}

void PreviewWidget::cleanup_fluid_surface_resources() {
    delete fsurf_pipeline_;        fsurf_pipeline_        = nullptr;
    delete fsurf_blur_pipeline_;   fsurf_blur_pipeline_   = nullptr;
    delete fsurf_depth_pipeline_;  fsurf_depth_pipeline_  = nullptr;
    delete fsurf_bindings_;         fsurf_bindings_         = nullptr;
    delete fsurf_blur_y2_bindings_; fsurf_blur_y2_bindings_ = nullptr;
    delete fsurf_blur_x2_bindings_; fsurf_blur_x2_bindings_ = nullptr;
    delete fsurf_blur_y_bindings_;  fsurf_blur_y_bindings_  = nullptr;
    delete fsurf_blur_x_bindings_;  fsurf_blur_x_bindings_  = nullptr;
    delete fsurf_depth_bindings_;   fsurf_depth_bindings_   = nullptr;
    delete fsurf_ubo_;             fsurf_ubo_             = nullptr;
    delete fsurf_blur_y_ubo_;      fsurf_blur_y_ubo_      = nullptr;
    delete fsurf_blur_x_ubo_;      fsurf_blur_x_ubo_      = nullptr;
    delete fsurf_blur_b_rt_;       fsurf_blur_b_rt_       = nullptr;
    // fsurf_blur_b_rp_ is nullptr (blur B shares blur A's RPD — deleted below).
    delete fsurf_blur_a_rt_;       fsurf_blur_a_rt_       = nullptr;
    delete fsurf_blur_a_rp_;       fsurf_blur_a_rp_       = nullptr;
    delete fsurf_depth_rt_;        fsurf_depth_rt_        = nullptr;
    delete fsurf_depth_rp_;        fsurf_depth_rp_        = nullptr;
    delete fsurf_depth_buf_;       fsurf_depth_buf_       = nullptr;
    delete fsurf_blur_b_tex_;      fsurf_blur_b_tex_      = nullptr;
    delete fsurf_blur_a_tex_;      fsurf_blur_a_tex_      = nullptr;
    delete fsurf_depth_tex_;       fsurf_depth_tex_       = nullptr;
}

void PreviewWidget::rebuild_fluid_surface_bindings() {
    using B = QRhiShaderResourceBinding;
    constexpr auto V = QRhiShaderResourceBinding::VertexStage;
    constexpr auto F = QRhiShaderResourceBinding::FragmentStage;

    const int fs = (fluid_effect_slot_ >= 0) ? fluid_effect_slot_ : 0;
    delete fsurf_depth_bindings_;
    fsurf_depth_bindings_ = rhi_->newShaderResourceBindings();
    fsurf_depth_bindings_->setBindings({
        B::bufferLoad   (0, V,       particle_ssbos_[fs]),
        B::uniformBuffer(1, V | F,   particle_render_ubos_[fs]),
    });
    fsurf_depth_bindings_->create();

    delete fsurf_blur_x_bindings_;
    fsurf_blur_x_bindings_ = rhi_->newShaderResourceBindings();
    fsurf_blur_x_bindings_->setBindings({
        B::uniformBuffer(0, F, fsurf_blur_x_ubo_),
        B::sampledTexture(1, F, fsurf_depth_tex_, sampler_),
    });
    fsurf_blur_x_bindings_->create();

    delete fsurf_blur_y_bindings_;
    fsurf_blur_y_bindings_ = rhi_->newShaderResourceBindings();
    fsurf_blur_y_bindings_->setBindings({
        B::uniformBuffer(0, F, fsurf_blur_y_ubo_),
        B::sampledTexture(1, F, fsurf_blur_a_tex_, sampler_),
    });
    fsurf_blur_y_bindings_->create();

    // Round 2: blur_b → blur_a (X), blur_a → blur_b (Y).
    // Writes to the same render targets as round 1; compositing reads from blur_b.
    delete fsurf_blur_x2_bindings_;
    fsurf_blur_x2_bindings_ = rhi_->newShaderResourceBindings();
    fsurf_blur_x2_bindings_->setBindings({
        B::uniformBuffer(0, F, fsurf_blur_x_ubo_),
        B::sampledTexture(1, F, fsurf_blur_b_tex_, sampler_),
    });
    fsurf_blur_x2_bindings_->create();

    delete fsurf_blur_y2_bindings_;
    fsurf_blur_y2_bindings_ = rhi_->newShaderResourceBindings();
    fsurf_blur_y2_bindings_->setBindings({
        B::uniformBuffer(0, F, fsurf_blur_y_ubo_),
        B::sampledTexture(1, F, fsurf_blur_a_tex_, sampler_),
    });
    fsurf_blur_y2_bindings_->create();

    delete fsurf_bindings_;
    fsurf_bindings_ = rhi_->newShaderResourceBindings();
    fsurf_bindings_->setBindings({
        B::uniformBuffer  (0, F, fsurf_ubo_),
        B::sampledTexture (1, F, fsurf_blur_b_tex_, sampler_),
        B::sampledTexture (2, F, scene_3d_cap_,     sampler_),
    });
    fsurf_bindings_->create();
}

void PreviewWidget::resize_particle_buffers(QRhiCommandBuffer* cb) {
    if (pending_max_particles_ == 0) return;
    if (pending_max_particles_ == max_particles_) { pending_max_particles_ = 0; return; }
    max_particles_         = pending_max_particles_;
    pending_max_particles_ = 0;

    const quint32 ssbo_size = quint32(max_particles_) * 64u;
    std::vector<uint8_t> zeros(ssbo_size, 0u);
    auto* batch = rhi_->nextResourceUpdateBatch();

    // Resize the SSBO for every allocated slot.
    for (int i = 0; i < kMaxParticleEffects; ++i) {
        if (!particle_ssbos_[i]) continue;
        delete particle_ssbos_[i];
        particle_ssbos_[i] = rhi_->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::StorageBuffer, ssbo_size);
        particle_ssbos_[i]->create();
        batch->updateDynamicBuffer(particle_ssbos_[i], 0, ssbo_size, zeros.data());
        rebuild_particle_slot_bindings(i);
        particle_write_heads_[i]  = 0;
        last_particle_modes_[i]   = -1;
    }
    cb->resourceUpdate(batch);

    // Resize the per-particle fluid buffers; grid is fixed size.
    const quint32 pred_size = quint32(max_particles_) * 16u;
    delete fluid_pred_;
    fluid_pred_ = rhi_->newBuffer(QRhiBuffer::Static, QRhiBuffer::StorageBuffer, pred_size);
    fluid_pred_->create();
    delete fluid_delta_;
    fluid_delta_ = rhi_->newBuffer(QRhiBuffer::Static, QRhiBuffer::StorageBuffer, pred_size);
    fluid_delta_->create();

    // Re-point fluid bindings at whichever slot currently has mode 27.
    if (fluid_effect_slot_ >= 0)
        rebuild_fluid_slot_bindings(fluid_effect_slot_);
    else {
        // No fluid active; keep fluid_bindings_ pointing at slot 0 (the default).
        rebuild_fluid_slot_bindings(0);
    }

    fluid_fill_remaining_ = 0;  // re-seed the tank at the new particle count
}

void PreviewWidget::apply_pending_particle_effects(QRhiCommandBuffer* cb) {
    pending_particle_effects_valid_ = false;
    const int new_count = std::min(int(pending_particle_effects_.size()), kMaxParticleEffects);

    // Find the new fluid slot (mode 27).
    int new_fluid_slot = -1;
    for (int i = 0; i < new_count; ++i) {
        if (pending_particle_effects_[i].mode == 27) { new_fluid_slot = i; break; }
    }

    // Allocate GPU resources for newly added slots.
    for (int i = 0; i < new_count; ++i) {
        if (!particle_ssbos_[i])
            init_particle_slot(i, cb);
    }
    // Free GPU resources for removed slots.
    for (int i = new_count; i < kMaxParticleEffects; ++i) {
        if (particle_ssbos_[i])
            cleanup_particle_slot(i);
    }

    // Copy params into the render-thread array.
    for (int i = 0; i < new_count; ++i)
        particle_effects_[i] = pending_particle_effects_[i];
    particle_effect_count_ = new_count;

    // Update fluid bindings if the fluid slot changed.
    if (new_fluid_slot != fluid_effect_slot_) {
        fluid_effect_slot_ = new_fluid_slot;
        // Always keep fluid bindings pointed at a valid slot (fall back to 0).
        const int fs = (fluid_effect_slot_ >= 0) ? fluid_effect_slot_ : 0;
        if (particle_ssbos_[fs])
            rebuild_fluid_slot_bindings(fs);
        if (fluid_effect_slot_ >= 0)
            fluid_fill_remaining_ = max_particles_ / 4;  // re-seed the tank
    }
}

void PreviewWidget::cleanup_particle_resources() {
    cleanup_fluid_surface_resources();
    cleanup_fluid_resources();
    delete fluid_billboard_pipeline_; fluid_billboard_pipeline_ = nullptr;
    delete fluid_billboard_bindings_; fluid_billboard_bindings_ = nullptr;
    delete fluid_billboard_ubo_;      fluid_billboard_ubo_      = nullptr;
    delete particle_pipeline_;        particle_pipeline_        = nullptr;
    delete branches_pipeline_;        branches_pipeline_        = nullptr;
    delete branches_compute_;         branches_compute_         = nullptr;
    delete particle_compute_;         particle_compute_         = nullptr;
    for (int i = 0; i < kMaxParticleEffects; ++i)
        cleanup_particle_slot(i);
    particle_effect_count_  = 0;
    fluid_effect_slot_      = -1;
    fluid_fill_remaining_   = 0;
}

void PreviewWidget::cleanup_gpu_meshes() {
    for (auto& m : gpu_meshes_) {
        delete m.vbuf; m.vbuf = nullptr;
        delete m.ibuf; m.ibuf = nullptr;
    }
    // CPU vertex/index data (vertices, indices) is retained for context restore.
    // Call gpu_meshes_.clear() explicitly when discarding objects entirely.
}

void PreviewWidget::rebuild_frustum_bindings() {
    if (!frustum_ubo_ || !bg_texture_ || !sampler_) return;

    delete frustum_line_bindings_;
    frustum_line_bindings_ = rhi_->newShaderResourceBindings();
    frustum_line_bindings_->setBindings({
        QRhiShaderResourceBinding::uniformBuffer(
            0,
            QRhiShaderResourceBinding::VertexStage |
            QRhiShaderResourceBinding::FragmentStage,
            frustum_ubo_),
    });
    frustum_line_bindings_->create();

    for (int i = 0; i < 2; ++i) {
        if (!light_arrow_ubo_[i]) continue;
        delete light_arrow_bindings_[i];
        light_arrow_bindings_[i] = rhi_->newShaderResourceBindings();
        light_arrow_bindings_[i]->setBindings({
            QRhiShaderResourceBinding::uniformBuffer(
                0,
                QRhiShaderResourceBinding::VertexStage |
                QRhiShaderResourceBinding::FragmentStage,
                light_arrow_ubo_[i]),
        });
        light_arrow_bindings_[i]->create();
    }

    delete bg_blit_bindings_;
    bg_blit_bindings_ = rhi_->newShaderResourceBindings();
    bg_blit_bindings_->setBindings({
        QRhiShaderResourceBinding::sampledTexture(
            0, QRhiShaderResourceBinding::FragmentStage, bg_texture_, sampler_),
    });
    bg_blit_bindings_->create();

    delete frustum_img_bindings_;
    frustum_img_bindings_ = rhi_->newShaderResourceBindings();
    frustum_img_bindings_->setBindings({
        QRhiShaderResourceBinding::uniformBuffer(
            0, QRhiShaderResourceBinding::VertexStage, frustum_ubo_),
        // Sample the pre-rendered bg_texture_ (identical to camera-1 output)
        // instead of the raw image texture. This avoids duplicating the
        // pan/zoom/letterbox/cinematic transform and guarantees the frustum face
        // shows exactly what camera 1 would show.
        QRhiShaderResourceBinding::sampledTexture(
            1, QRhiShaderResourceBinding::FragmentStage, bg_texture_, sampler_),
    });
    frustum_img_bindings_->create();
}

void PreviewWidget::init_frustum_resources() {
    // 24 frustum wire verts + 6 image quad verts + 4 verts per light × 2 lights = 38
    static constexpr int kFrustumVerts = 38;
    frustum_vbuf_ = rhi_->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::VertexBuffer,
                                     kFrustumVerts * 5 * sizeof(float));
    frustum_vbuf_->create();

    frustum_ubo_ = rhi_->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer,
                                    sizeof(FrustumUBO));
    frustum_ubo_->create();

    for (int i = 0; i < 2; ++i) {
        light_arrow_ubo_[i] = rhi_->newBuffer(QRhiBuffer::Dynamic,
                                               QRhiBuffer::UniformBuffer,
                                               sizeof(FrustumUBO));
        light_arrow_ubo_[i]->create();
    }

    rebuild_frustum_bindings();

    // Wireframe line pipeline
    frustum_line_pipeline_ = rhi_->newGraphicsPipeline();
    frustum_line_pipeline_->setShaderStages({
        {QRhiShaderStage::Vertex,   load_shader("frustum_line.vert.qsb")},
        {QRhiShaderStage::Fragment, load_shader("frustum_line.frag.qsb")},
    });
    {
        QRhiVertexInputLayout il;
        il.setBindings({QRhiVertexInputBinding(5 * sizeof(float))});
        il.setAttributes({
            QRhiVertexInputAttribute(0, 0, QRhiVertexInputAttribute::Float3, 0),
        });
        frustum_line_pipeline_->setVertexInputLayout(il);
    }
    frustum_line_pipeline_->setShaderResourceBindings(frustum_line_bindings_);
    frustum_line_pipeline_->setRenderPassDescriptor(scene_3d_rp_desc_);
    frustum_line_pipeline_->setTopology(QRhiGraphicsPipeline::Lines);
    frustum_line_pipeline_->setCullMode(QRhiGraphicsPipeline::None);
    frustum_line_pipeline_->setDepthTest(false);
    frustum_line_pipeline_->setDepthWrite(false);
    {
        QRhiGraphicsPipeline::TargetBlend b; b.enable = false;
        frustum_line_pipeline_->setTargetBlends({b});
    }
    if (!frustum_line_pipeline_->create()) {
        qWarning("kaos-reactor: frustum_line_pipeline_ creation failed");
        delete frustum_line_pipeline_; frustum_line_pipeline_ = nullptr;
    }

    // Back-image quad pipeline
    frustum_img_pipeline_ = rhi_->newGraphicsPipeline();
    frustum_img_pipeline_->setShaderStages({
        {QRhiShaderStage::Vertex,   load_shader("frustum_image.vert.qsb")},
        {QRhiShaderStage::Fragment, load_shader("frustum_image.frag.qsb")},
    });
    {
        QRhiVertexInputLayout il;
        il.setBindings({QRhiVertexInputBinding(5 * sizeof(float))});
        il.setAttributes({
            QRhiVertexInputAttribute(0, 0, QRhiVertexInputAttribute::Float3, 0),
            QRhiVertexInputAttribute(0, 1, QRhiVertexInputAttribute::Float2,
                                    3 * sizeof(float)),
        });
        frustum_img_pipeline_->setVertexInputLayout(il);
    }
    frustum_img_pipeline_->setShaderResourceBindings(frustum_img_bindings_);
    frustum_img_pipeline_->setRenderPassDescriptor(scene_3d_rp_desc_);
    frustum_img_pipeline_->setTopology(QRhiGraphicsPipeline::Triangles);
    frustum_img_pipeline_->setCullMode(QRhiGraphicsPipeline::None);
    frustum_img_pipeline_->setDepthTest(true);
    frustum_img_pipeline_->setDepthWrite(true);
    {
        QRhiGraphicsPipeline::TargetBlend b; b.enable = false;
        frustum_img_pipeline_->setTargetBlends({b});
    }
    if (!frustum_img_pipeline_->create()) {
        qWarning("kaos-reactor: frustum_img_pipeline_ creation failed");
        delete frustum_img_pipeline_; frustum_img_pipeline_ = nullptr;
    }
}

void PreviewWidget::cleanup_frustum_resources() {
    delete frustum_img_pipeline_;    frustum_img_pipeline_    = nullptr;
    delete frustum_line_pipeline_;   frustum_line_pipeline_   = nullptr;
    delete frustum_img_bindings_;    frustum_img_bindings_    = nullptr;
    delete bg_blit_bindings_;        bg_blit_bindings_        = nullptr;
    delete frustum_line_bindings_;   frustum_line_bindings_   = nullptr;
    delete frustum_ubo_;             frustum_ubo_             = nullptr;
    delete frustum_vbuf_;            frustum_vbuf_            = nullptr;
    for (int i = 0; i < 2; ++i) {
        delete light_arrow_bindings_[i]; light_arrow_bindings_[i] = nullptr;
        delete light_arrow_ubo_[i];      light_arrow_ubo_[i]      = nullptr;
    }
}

void PreviewWidget::cleanup_3d() {
    splats_.release_graphics();   // drawn into scene_3d_rp_desc_
    cleanup_floor_mesh();
    cleanup_raytrace_resources();
    cleanup_particle_resources();
    cleanup_frustum_resources();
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

static std::vector<Vertex3D> make_flat_normal_verts(const std::vector<Vertex3D>& verts,
                                                     const std::vector<uint32_t>& idx) {
    std::vector<Vertex3D> out = verts;
    for (size_t t = 0; t + 2 < idx.size(); t += 3) {
        auto& v0 = out[idx[t]];
        auto& v1 = out[idx[t + 1]];
        auto& v2 = out[idx[t + 2]];
        float ax = v1.x-v0.x, ay = v1.y-v0.y, az = v1.z-v0.z;
        float bx = v2.x-v0.x, by = v2.y-v0.y, bz = v2.z-v0.z;
        float nx = ay*bz - az*by, ny = az*bx - ax*bz, nz = ax*by - ay*bx;
        float len = std::sqrt(nx*nx + ny*ny + nz*nz);
        if (len > 1e-6f) { nx/=len; ny/=len; nz/=len; }
        v0.nx=v1.nx=v2.nx=nx; v0.ny=v1.ny=v2.ny=ny; v0.nz=v1.nz=v2.nz=nz;
    }
    return out;
}

void PreviewWidget::process_pending_scene(QRhiResourceUpdateBatch* batch) {
    scene_3d_dirty_ = false;

    if (!pending_ops_.empty()) {
        for (auto& op : pending_ops_) {
            switch (op.type) {
            case PendingOp::Type::Clear:
                cleanup_gpu_meshes();
                gpu_meshes_.clear();
                break;
            case PendingOp::Type::Remove:
                for (int i = int(gpu_meshes_.size()) - 1; i >= 0; --i) {
                    if (gpu_meshes_[i].object_id == op.object_id) {
                        delete gpu_meshes_[i].vbuf;
                        delete gpu_meshes_[i].ibuf;
                        gpu_meshes_.erase(gpu_meshes_.begin() + i);
                    }
                }
                break;
            case PendingOp::Type::Add:
                for (const auto& mesh : op.scene.meshes) {
                    GpuMesh gm;
                    gm.index_count = int(mesh.indices.size());
                    gm.material    = mesh.material;
                    gm.object_id   = op.object_id;
                    gm.vertices    = mesh.vertices;
                    gm.indices     = mesh.indices;
                    gm.vbuf = rhi_->newBuffer(QRhiBuffer::Immutable, QRhiBuffer::VertexBuffer,
                                              quint32(mesh.vertices.size() * sizeof(Vertex3D)));
                    gm.vbuf->create();
                    gm.ibuf = rhi_->newBuffer(QRhiBuffer::Immutable, QRhiBuffer::IndexBuffer,
                                              quint32(mesh.indices.size() * sizeof(uint32_t)));
                    gm.ibuf->create();
                    if (gm.flat_shading) {
                        auto fv = make_flat_normal_verts(gm.vertices, gm.indices);
                        batch->uploadStaticBuffer(gm.vbuf, fv.data());
                    } else {
                        batch->uploadStaticBuffer(gm.vbuf, mesh.vertices.data());
                    }
                    batch->uploadStaticBuffer(gm.ibuf, mesh.indices.data());
                    gpu_meshes_.push_back(std::move(gm));
                }
                break;
            }
        }
        pending_ops_.clear();
    } else if (!gpu_meshes_.empty()) {
        // Context restore: GPU buffers were freed; rebuild from CPU copies.
        for (auto& gm : gpu_meshes_) {
            if (gm.vbuf || gm.vertices.empty()) continue;
            gm.vbuf = rhi_->newBuffer(QRhiBuffer::Immutable, QRhiBuffer::VertexBuffer,
                                      quint32(gm.vertices.size() * sizeof(Vertex3D)));
            gm.vbuf->create();
            gm.ibuf = rhi_->newBuffer(QRhiBuffer::Immutable, QRhiBuffer::IndexBuffer,
                                      quint32(gm.indices.size() * sizeof(uint32_t)));
            gm.ibuf->create();
            if (gm.flat_shading) {
                auto fv = make_flat_normal_verts(gm.vertices, gm.indices);
                batch->uploadStaticBuffer(gm.vbuf, fv.data());
            } else {
                batch->uploadStaticBuffer(gm.vbuf, gm.vertices.data());
            }
            batch->uploadStaticBuffer(gm.ibuf, gm.indices.data());
        }
    }

    // Resize the uniform buffer to hold all meshes (N * stride).
    int n = std::max(1, int(gpu_meshes_.size()));
    delete uniform_buffer_3d_;
    uniform_buffer_3d_ = rhi_->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer,
                                          quint32(n) * ubo_stride_3d_);
    uniform_buffer_3d_->create();
    rebuild_3d_bindings();
    rebuild_3d_pipeline();
    // New geometry always requires RT triangle SSBO rebuild.
    rt_scene_dirty_ = true;
}

void PreviewWidget::upload_mesh_ubos(QRhiResourceUpdateBatch* batch,
                                     const QMatrix4x4& view,
                                     const QMatrix4x4& proj,
                                     const QVector3D& cam_pos) {
    Scene3DUBO base = ubo_3d_;
    const float* vd = view.constData(); std::copy(vd, vd + 16, base.view);
    const float* pd = proj.constData(); std::copy(pd, pd + 16, base.proj);

    base.camera_pos[0] = cam_pos.x(); base.camera_pos[1] = cam_pos.y();
    base.camera_pos[2] = cam_pos.z(); base.camera_pos[3] = 0.f;

    base.light_dir[0] = scene_3d_.light.direction.x();
    base.light_dir[1] = scene_3d_.light.direction.y();
    base.light_dir[2] = scene_3d_.light.direction.z();
    base.light_dir[3] = 0.f;

    base.light_color[0] = scene_3d_.light.color.x();
    base.light_color[1] = scene_3d_.light.color.y();
    base.light_color[2] = scene_3d_.light.color.z();
    base.light_color[3] = scene_3d_.light.intensity;

    base.light2_color[3] = fill_light_base_.intensity * (1.f + effect_3d_.fill_light_intensity);

    base.params[0] = pulse_smooth_ * effect_3d_.pulse_amount;
    base.params[1] = effect_3d_.disp_scale;
    base.params[2] = effect_3d_.emissive_intensity;
    base.params[3] = effect_3d_.roughness_amount;

    if (!gpu_meshes_.empty() && scene_3d_visible_) {
        for (int i = 0; i < int(gpu_meshes_.size()); ++i) {
            const auto& gm = gpu_meshes_[i];
            Scene3DUBO ubo = base;

            QMatrix4x4 model;
            model.setToIdentity();
            model.translate(gm.transform.position);
            model.rotate(gm.transform.yaw,   0.f, 1.f, 0.f);
            model.rotate(gm.transform.pitch, 1.f, 0.f, 0.f);
            model.rotate(gm.transform.roll,  0.f, 0.f, 1.f);
            model.scale(gm.transform.scale * (1.f + pulse_smooth_ * effect_3d_.pulse_amount));
            const float* md = model.constData(); std::copy(md, md + 16, ubo.model);

            const Material3D& mat = gm.material;
            ubo.albedo[0] = mat.albedo.x(); ubo.albedo[1] = mat.albedo.y();
            ubo.albedo[2] = mat.albedo.z(); ubo.albedo[3] = 1.f;
            ubo.material[0] = mat.metallic; ubo.material[1] = mat.roughness;
            ubo.material[2] = 1.f;          ubo.material[3] = 0.f;
            batch->updateDynamicBuffer(uniform_buffer_3d_,
                                       quint32(i) * ubo_stride_3d_,
                                       sizeof(Scene3DUBO), &ubo);
        }
    } else {
        batch->updateDynamicBuffer(uniform_buffer_3d_, 0, sizeof(Scene3DUBO), &base);
    }

    if (!fft_data_.empty())
        batch->updateDynamicBuffer(fft_ssbo_, 0,
                                   quint32(fft_data_.size()) * sizeof(float),
                                   fft_data_.data());
}

void PreviewWidget::render_3d(QRhiCommandBuffer* cb, const QSize& scene_size, const QSize& rt_size) {
    // During export, always render camera 1's perspective (ignore the tab selection).
    const bool is_world_view = (view_mode_ == ViewMode::kWorld) && !exporting_;

    // Upload image texture if set_image() was called since the last frame.
    if (image_dirty_ && !pending_image_.isNull()) {
        auto* upload_batch = rhi_->nextResourceUpdateBatch();
        if (texture_->pixelSize() != pending_image_.size()) {
            delete texture_;
            texture_ = rhi_->newTexture(QRhiTexture::RGBA8, pending_image_.size(), 1);
            texture_->create();
            rebuild_bindings();
            rebuild_composite_bindings();
            rebuild_frustum_bindings();
        }
        upload_batch->uploadTexture(texture_, pending_image_);
        cb->resourceUpdate(upload_batch);
        image_dirty_ = false;
    }
    if (image_b_dirty_ && !pending_image_b_.isNull()) {
        auto* upload_batch_b = rhi_->nextResourceUpdateBatch();
        upload_image_b_if_dirty(upload_batch_b);
        cb->resourceUpdate(upload_batch_b);
    }
    upload_lut_if_dirty(cb);
    upload_layers_if_dirty(cb);

    run_voronoi_compute(cb);

    // When an image is loaded, render it letterboxed into scene_texture_ then
    // copy to bg_texture_ before the 3D pass overwrites scene_texture_.
    if (has_image()) {
        auto* pre_batch = rhi_->nextResourceUpdateBatch();
        // Camera view runs the effects (and cinematic move) on the whole scene in Pass 2,
        // so the background must stay clean here. World view has no Pass 2.
        EffectUBO pre_ubo = is_world_view ? main_pass_ubo() : background_ubo();
        if (!is_world_view) {
            pre_ubo.cinematic_zoom  = 1.f;
            pre_ubo.cinematic_pan_x = 0.f;
            pre_ubo.cinematic_pan_y = 0.f;
        }
        pre_batch->updateDynamicBuffer(uniform_buffer_, 0, sizeof(EffectUBO), &pre_ubo);
        cb->beginPass(scene_rt_, QColor(0, 0, 0), {1.0f, 0}, pre_batch);
        cb->setGraphicsPipeline(pipeline_);
        cb->setViewport({0.f, 0.f, float(scene_size.width()), float(scene_size.height())});
        cb->setShaderResources(bindings_);
        cb->draw(6);
        cb->endPass();
        auto* copy_pre_batch = rhi_->nextResourceUpdateBatch();
        copy_pre_batch->copyTexture(bg_texture_, scene_texture_);
        cb->resourceUpdate(copy_pre_batch);
    }

    // World mode: opaque dark-slate clear so bg_texture_ never shows through
    // and the viewport is visually distinct from the black camera-1 background.
    const QColor scene_clear = (has_image() && !is_world_view)
        ? QColor(0, 0, 0, 0)
        : (is_world_view ? QColor(15, 15, 25) : QColor(0, 0, 0));

    auto* batch = rhi_->nextResourceUpdateBatch();

    // Upload new scene geometry if pending.
    if (scene_3d_dirty_)
        process_pending_scene(batch);

    // Build per-frame shared state (no single model matrix — each mesh has its own).

    const Camera3D& active_cam = is_world_view ? camera2_ : scene_3d_.camera;
    const float cam_dist = std::max(active_cam.distance, 0.1f);

    QMatrix4x4 view = active_cam.view_matrix();
    if (!is_world_view &&
            (std::abs(shake_x_) > 1e-5f || std::abs(shake_y_) > 1e-5f)) {
        QMatrix4x4 shake;
        shake.setToIdentity();
        shake.translate(shake_x_, shake_y_, 0.f);
        view = shake * view;
    }
    QVector3D cam_pos = active_cam.position();
    const float near_plane = cam_dist * 0.01f;
    const float far_d      = far_plane(cam_dist, cam_pos);
    QMatrix4x4 proj;
    const float fov_y = is_world_view ? camera2_.fov_y : camera1_fov_;
    proj.perspective(fov_y,
                     float(scene_size.width()) / float(scene_size.height()),
                     near_plane, far_d);
    proj = rhi_->clipSpaceCorrMatrix() * proj;

    upload_mesh_ubos(batch, view, proj, cam_pos);

    // Keep vd/pd alive for the particle UBO update block below.
    const float* vd = view.constData();
    const float* pd = proj.constData();

    // Apply pending particle-budget resize or effect-list change.
    if (particles_supported_ && pending_max_particles_ != 0)
        resize_particle_buffers(cb);
    if (particles_supported_ && pending_particle_effects_valid_)
        apply_pending_particle_effects(cb);

    // Build compute UBOs for all active, enabled effects and upload into batch.
    static constexpr float kDt = 1.f / 60.f;
    const bool any_particles = particles_supported_ && particle_effect_count_ > 0
                               && particle_compute_ && particle_pipeline_;
    if (any_particles) {
        for (int ei = 0; ei < particle_effect_count_; ++ei) {
            const auto& pp = particle_effects_[ei];
            if (!pp.enabled) continue;

            const bool branches = is_branches(ei);
            const bool restart  = last_particle_modes_[ei] != pp.mode;
            if (!branches) particle_elapsed_arr_[ei] += kDt;
            const bool fluid = (pp.mode == 27) && (ei == fluid_effect_slot_);

            if (fluid && last_particle_modes_[ei] != 27) {
                fluid_fill_remaining_     = max_particles_ / 4;
                particle_write_heads_[ei] = 0;
            }
            last_particle_modes_[ei] = pp.mode;
            const std::array<float, 4> music = particle_music(pp);

            uint32_t spawn_n;
            if (fluid) {
                uint32_t bn = uint32_t(std::min(fluid_fill_remaining_, max_particles_ / 4));
                spawn_n = bn;
                fluid_fill_remaining_ -= int(bn);
            } else {
                float eff_rate = pp.spawn_rate * (1.f + pp.audio_react * music[1]);
                if (music[2] > 0.5f) eff_rate += pp.spawn_rate * pp.audio_react * 4.f;
                spawn_n = uint32_t(std::min(eff_rate * kDt, float(max_particles_ / 8)));
            }

            // Convert pitch/yaw to emitter direction (pitch=90 → up = legacy default).
            const float pitch_r = pp.pitch * (3.14159265f / 180.f);
            const float yaw_r   = pp.yaw   * (3.14159265f / 180.f);

            auto& c = particle_cubos_[ei];
            c.emitter_pos[0] = pp.pos_x; c.emitter_pos[1] = pp.pos_y;
            c.emitter_pos[2] = pp.pos_z; c.emitter_pos[3] = 0.f;
            c.emitter_dir[0] = std::sin(yaw_r) * std::cos(pitch_r);
            c.emitter_dir[1] = std::sin(pitch_r);
            c.emitter_dir[2] = std::cos(yaw_r) * std::cos(pitch_r);
            c.emitter_dir[3] = pp.spread;
            c.color_a[0] = pp.color_a[0]; c.color_a[1] = pp.color_a[1];
            c.color_a[2] = pp.color_a[2]; c.color_a[3] = pp.color_a[3];
            c.color_b[0] = pp.color_b[0]; c.color_b[1] = pp.color_b[1];
            c.color_b[2] = pp.color_b[2]; c.color_b[3] = pp.color_b[3];
            c.timing[0] = pp.lifetime_min; c.timing[1] = pp.lifetime_max;
            c.timing[2] = pp.size_min;     c.timing[3] = pp.size_max;
            c.speed[0]  = pp.speed_min;    c.speed[1]  = pp.speed_max;
            c.speed[2]  = kDt;             c.speed[3]  = particle_elapsed_arr_[ei];
            c.audio[0]  = music[0];        c.audio[1]  = music[1];
            c.audio[2]  = music[2];        c.audio[3]  = music[3];
            c.field[0]  = pp.field_strength; c.field[1] = pp.lorenz_scale;
            c.field[2]  = pp.noise_freq;     c.field[3] = pp.audio_react;
            c.camera_pos[0] = cam_pos.x(); c.camera_pos[1] = cam_pos.y();
            c.camera_pos[2] = cam_pos.z(); c.camera_pos[3] = 0.f;
            c.write_head    = particle_write_heads_[ei];
            c.spawn_count   = spawn_n;
            c.mode          = uint32_t(pp.mode);
            c.max_particles = uint32_t(max_particles_);
            if (!branches)
                particle_write_heads_[ei] = (particle_write_heads_[ei] + spawn_n)
                                            % uint32_t(max_particles_);

            if (fluid) {
                c.fluid0[0] = 1.5f; c.fluid0[1] = 10.0f;
                c.fluid0[2] = 0.50f; c.fluid0[3] = 0.01f;
                c.fluid1[0] = 0.6f; c.fluid1[1] = 1.2f;
                c.fluid1[2] = 0.02f; c.fluid1[3] = 0.10f;
                c.field[0]  = 0.08f;
            }

            if (branches) grow_branches(ei, c, restart, batch);
            batch->updateDynamicBuffer(particle_compute_ubos_[ei], 0,
                                       sizeof(ParticleComputeUBO), &c);

            ParticleRenderUBO pru{};
            std::copy(vd, vd + 16, pru.view);
            std::copy(pd, pd + 16, pru.proj);
            pru.stretch = pp.stretch;
            batch->updateDynamicBuffer(particle_render_ubos_[ei], 0,
                                       sizeof(ParticleRenderUBO), &pru);

            if (fluid && fluid_billboard_ubo_) {
                FluidBillboardUBO fbu{};
                std::copy(c.color_a, c.color_a + 4, fbu.color_a);
                std::copy(c.color_b, c.color_b + 4, fbu.color_b);
                batch->updateDynamicBuffer(fluid_billboard_ubo_, 0,
                                           sizeof(FluidBillboardUBO), &fbu);
            }
            if (fluid && fsurf_ubo_) {
                QMatrix4x4 inv_p = proj.inverted();
                QMatrix4x4 inv_v = view.inverted();
                const float* ip = inv_p.constData(); const float* iv = inv_v.constData();
                std::copy(ip, ip + 16, fsurf_ubo_data_.inv_proj);
                std::copy(iv, iv + 16, fsurf_ubo_data_.inv_view);
                std::copy(c.color_a, c.color_a + 4, fsurf_ubo_data_.color_a);
                std::copy(c.color_b, c.color_b + 4, fsurf_ubo_data_.color_b);
                fsurf_ubo_data_.params[0] = 0.03f; fsurf_ubo_data_.params[1] = 0.f;
                fsurf_ubo_data_.params[2] = 0.04f; fsurf_ubo_data_.params[3] = 1.5f;
                batch->updateDynamicBuffer(fsurf_ubo_, 0, sizeof(FluidSurfaceUBO),
                                           &fsurf_ubo_data_);
            }
        }
    }

    // ── Frustum overlay (world view mode) ────────────────────────────────────
    if (is_world_view)
        update_frustum_buffers(batch, view, proj, scene_size);

    const bool run_fluid_surface = false;

    prepare_splats(cb, view, proj, scene_size, near_plane, far_d);

    // Dispatch compute for all active effects, then render.
    if (any_particles) {
        cb->beginComputePass(batch);
        for (int ei = 0; ei < particle_effect_count_; ++ei) {
            if (!particle_effects_[ei].enabled) continue;
            cb->setComputePipeline(is_branches(ei) ? branches_compute_ : particle_compute_);
            cb->setShaderResources(is_branches(ei) ? branches_[ei].bindings
                                                   : particle_compute_bindings_arr_[ei]);
            cb->dispatch(max_particles_ / kParticleGroup, 1, 1);

            if (particle_effects_[ei].mode == 27 && ei == fluid_effect_slot_ && fluid_predict_) {
                const int pgroups = max_particles_ / kParticleGroup;
                const int cgroups = kFluidCells / kParticleGroup;
                auto run = [&](QRhiComputePipeline* p, int groups) {
                    cb->setComputePipeline(p);
                    cb->setShaderResources(fluid_bindings_);
                    cb->dispatch(groups, 1, 1);
                };
                run(fluid_predict_,     pgroups);
                run(fluid_grid_clear_,  cgroups);
                run(fluid_grid_insert_, pgroups);
                for (int it = 0; it < kFluidIters; ++it) {
                    run(fluid_density_, pgroups);
                    run(fluid_correct_, pgroups);
                    run(fluid_apply_,   pgroups);
                }
                run(fluid_finalize_, pgroups);
            }
        }
        cb->endComputePass();
        cb->beginPass(scene_3d_rt_, scene_clear, {1.0f, 0}, nullptr);
    } else {
        cb->beginPass(scene_3d_rt_, scene_clear, {1.0f, 0}, batch);
    }
    // ── Frustum back-image quad (world view mode) — depth-tested against meshes ──
    if (is_world_view && frustum_vbuf_
            && frustum_img_pipeline_ && frustum_img_bindings_) {
        cb->setGraphicsPipeline(frustum_img_pipeline_);
        cb->setViewport({0.f, 0.f, float(scene_size.width()), float(scene_size.height())});
        cb->setShaderResources(frustum_img_bindings_);
        QRhiCommandBuffer::VertexInput vi{frustum_vbuf_, quint32(24 * 5 * sizeof(float))};
        cb->setVertexInput(0, 1, &vi);
        cb->draw(6);
    }

    // ── Background fill (camera view mode) ──────────────────────────────────────
    // Blit bg_texture_ (produced by the pre-pass with correct pan/zoom) so the
    // background fills the entire scene before meshes draw on top.
    if (!is_world_view && has_image() && rt_blit_pipeline_ && bg_blit_bindings_) {
        cb->setGraphicsPipeline(rt_blit_pipeline_);
        cb->setViewport({0.f, 0.f, float(scene_size.width()), float(scene_size.height())});
        cb->setShaderResources(bg_blit_bindings_);
        cb->draw(6);
    }

    cb->setGraphicsPipeline(pipeline_3d_);
    cb->setViewport({0.f, 0.f, float(scene_size.width()), float(scene_size.height())});

    for (int i = 0; i < int(gpu_meshes_.size()) && scene_3d_visible_; ++i) {
        if (!gpu_meshes_[i].visible) continue;
        QRhiCommandBuffer::DynamicOffset offset{0, quint32(i) * ubo_stride_3d_};
        cb->setShaderResources(bindings_3d_, 1, &offset);
        QRhiCommandBuffer::VertexInput vb{gpu_meshes_[i].vbuf, 0};
        cb->setVertexInput(0, 1, &vb, gpu_meshes_[i].ibuf, 0, QRhiCommandBuffer::IndexUInt32);
        cb->drawIndexed(gpu_meshes_[i].index_count);
    }

    // Gaussian splats over the meshes; their opaque parts then hide the particles.
    splats_.draw(cb, scene_size);
    if (any_particles) splats_.draw_depth(cb, scene_size);

    // Draw each active particle effect in order (all within the same render pass).
    if (any_particles) {
        for (int ei = 0; ei < particle_effect_count_; ++ei) {
            if (!particle_effects_[ei].enabled) continue;
            const bool is_fluid = (particle_effects_[ei].mode == 27) && (ei == fluid_effect_slot_);
            if (is_fluid && fluid_billboard_pipeline_) {
                cb->setGraphicsPipeline(fluid_billboard_pipeline_);
                cb->setShaderResources(fluid_billboard_bindings_);
            } else {
                cb->setGraphicsPipeline(is_branches(ei) ? branches_pipeline_ : particle_pipeline_);
                cb->setShaderResources(particle_render_bindings_arr_[ei]);
            }
            cb->draw(6, max_particles_);
        }
    }

    // ── Frustum wireframe lines (world view mode) — drawn last, always on top ──
    if (is_world_view && frustum_vbuf_
            && frustum_line_pipeline_ && frustum_line_bindings_) {
        cb->setGraphicsPipeline(frustum_line_pipeline_);
        cb->setViewport({0.f, 0.f, float(scene_size.width()), float(scene_size.height())});
        cb->setShaderResources(frustum_line_bindings_);
        QRhiCommandBuffer::VertexInput vi{frustum_vbuf_, 0};
        cb->setVertexInput(0, 1, &vi);
        cb->draw(24);
    }

    cb->endPass();

    // ── Screen-space fluid surface (mode 27) ─────────────────────────────────
    if (run_fluid_surface) {
        // Copy mesh-only render to scene_3d_cap_ as refraction background.
        auto* bg_batch = rhi_->nextResourceUpdateBatch();
        bg_batch->copyTexture(scene_3d_cap_, scene_texture_);
        cb->resourceUpdate(bg_batch);

        // Pass: sphere impostors → fluid_depth_tex_ (eye-Z) + fluid_dye_tex_ (color).
        cb->beginPass(fsurf_depth_rt_, QColor(0, 0, 0, 0), {1.0f, 0}, nullptr);
        cb->setGraphicsPipeline(fsurf_depth_pipeline_);
        cb->setViewport({0.f, 0.f, float(scene_size.width()), float(scene_size.height())});
        cb->setShaderResources(fsurf_depth_bindings_);
        cb->draw(6, max_particles_);
        cb->endPass();

        // Pass: bilateral blur X → fluid_blur_a_tex_.
        cb->beginPass(fsurf_blur_a_rt_, QColor(0, 0, 0, 0), {1.0f, 0}, nullptr);
        cb->setGraphicsPipeline(fsurf_blur_pipeline_);
        cb->setViewport({0.f, 0.f, float(scene_size.width()), float(scene_size.height())});
        cb->setShaderResources(fsurf_blur_x_bindings_);
        cb->draw(6);
        cb->endPass();

        // Pass: bilateral blur Y → fluid_blur_b_tex_.
        cb->beginPass(fsurf_blur_b_rt_, QColor(0, 0, 0, 0), {1.0f, 0}, nullptr);
        cb->setGraphicsPipeline(fsurf_blur_pipeline_);
        cb->setViewport({0.f, 0.f, float(scene_size.width()), float(scene_size.height())});
        cb->setShaderResources(fsurf_blur_y_bindings_);
        cb->draw(6);
        cb->endPass();

        // Round 2: blur X (blur_b → blur_a), blur Y (blur_a → blur_b).
        // Two rounds total achieve a much wider effective kernel radius.
        cb->beginPass(fsurf_blur_a_rt_, QColor(0, 0, 0, 0), {1.0f, 0}, nullptr);
        cb->setGraphicsPipeline(fsurf_blur_pipeline_);
        cb->setViewport({0.f, 0.f, float(scene_size.width()), float(scene_size.height())});
        cb->setShaderResources(fsurf_blur_x2_bindings_);
        cb->draw(6);
        cb->endPass();

        cb->beginPass(fsurf_blur_b_rt_, QColor(0, 0, 0, 0), {1.0f, 0}, nullptr);
        cb->setGraphicsPipeline(fsurf_blur_pipeline_);
        cb->setViewport({0.f, 0.f, float(scene_size.width()), float(scene_size.height())});
        cb->setShaderResources(fsurf_blur_y2_bindings_);
        cb->draw(6);
        cb->endPass();

        // Pass: composite fluid surface → scene_texture_ (via scene_rt_).
        // The composite shader reads background from scene_3d_cap_ and reconstructs
        // the full image (background + Fresnel/refraction fluid surface).
        cb->beginPass(scene_rt_, QColor(0, 0, 0, 0), {1.0f, 0}, nullptr);
        cb->setGraphicsPipeline(fsurf_pipeline_);
        cb->setViewport({0.f, 0.f, float(scene_size.width()), float(scene_size.height())});
        cb->setShaderResources(fsurf_bindings_);
        cb->draw(6);
        cb->endPass();
    }

    // The 3D scene's own mask: the render blended over the picture behind it.
    if (!is_world_view && has_image() && comp_active(kCompScene)) {
        QRhiTexture* out = draw_stage_pass(cb, scene_comp_, 1, kCompScene, scene_texture_,
                                           bg_texture_, {0, 0, 1, 1}, false);
        auto* back = rhi_->nextResourceUpdateBatch();
        back->copyTexture(scene_texture_, out);
        cb->resourceUpdate(back);
    }

    // Pass 2: apply 2D effects on top of the 3D render.
    // World view mode skips 2D screen-space effects.
    // Capture the 3D output before the 2D pass overwrites scene_texture_.
    if (bindings_3d_fx_ && !is_world_view) {
        advance_effect_time();
        // The 3D scene is already rendered at the correct aspect ratio for the
        // viewport — set image_ar == viewport_ar so the shader's aspect-ratio
        // letterbox logic is a no-op and doesn't distort the rendered geometry.
        const float scene_ar = float(scene_size.width()) / float(scene_size.height());
        // Build a pan/zoom-free copy of the UBO for the 3D FX pass.
        // image.frag uses the same shader for both the image pre-pass and the
        // 3D-scene composite, so pan/zoom must be zeroed here to prevent image
        // positioning from shifting the 3D scene on screen.
        EffectUBO fx_ubo   = main_pass_ubo();
        fx_ubo.image_ar    = scene_ar;
        fx_ubo.viewport_ar = scene_ar;
        fx_ubo.pan_x       = 0.f;
        fx_ubo.pan_y       = 0.f;
        fx_ubo.zoom_scale  = 1.f;
        fx_ubo.crossfade   = 0.f;  // this pass samples the composite, not the sources
        fx_ubo.source_dim  = 0.f;
        auto* cap_batch = rhi_->nextResourceUpdateBatch();
        cap_batch->copyTexture(scene_3d_cap_, scene_texture_);
        cap_batch->updateDynamicBuffer(uniform_buffer_3d_fx_, 0, sizeof(EffectUBO), &fx_ubo);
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
    auto* final_bindings = is_world_view ? composite_bindings_ : finish_scene(cb, {0, 0, 1, 1});
    const QRhiViewport picture_vp(0.f, 0.f, float(rt_size.width()), float(rt_size.height()));
    QRhiResourceUpdateBatch* hud_batch = prepare_hud(picture_vp);
    cb->beginPass(renderTarget(), QColor(0, 0, 0), {1.0f, 0}, hud_batch);
    cb->setGraphicsPipeline(composite_pipeline_);
    cb->setViewport({0.f, 0.f, float(rt_size.width()), float(rt_size.height())});
    cb->setShaderResources(final_bindings);
    cb->draw(6);
    draw_hud(cb, picture_vp);
    cb->endPass();
}

// ── Raytracing ────────────────────────────────────────────────────────────────

void PreviewWidget::build_rt_triangles() {
    rt_triangles_.clear();

    for (const auto& gm : gpu_meshes_) {
        if (gm.vertices.empty() || !gm.visible) continue;

        QMatrix4x4 model;
        model.setToIdentity();
        model.translate(gm.transform.position);
        model.rotate(gm.transform.yaw,   0.f, 1.f, 0.f);
        model.rotate(gm.transform.pitch, 1.f, 0.f, 0.f);
        model.rotate(gm.transform.roll,  0.f, 0.f, 1.f);
        model.scale(gm.transform.scale);
        QMatrix4x4 normal_mat = model.inverted().transposed();

        for (size_t i = 0; i + 2 < gm.indices.size(); i += 3) {
            const Vertex3D& a = gm.vertices[gm.indices[i]];
            const Vertex3D& b = gm.vertices[gm.indices[i + 1]];
            const Vertex3D& c = gm.vertices[gm.indices[i + 2]];

            QVector3D pa = model.map(QVector3D(a.x, a.y, a.z));
            QVector3D pb = model.map(QVector3D(b.x, b.y, b.z));
            QVector3D pc = model.map(QVector3D(c.x, c.y, c.z));

            QVector3D na, nb, nc;
            if (gm.flat_shading) {
                QVector3D fn = QVector3D::crossProduct(pb - pa, pc - pa).normalized();
                na = nb = nc = fn;
            } else {
                auto xform_n = [&](float nx, float ny, float nz) {
                    return (normal_mat * QVector4D(nx, ny, nz, 0.f)).toVector3D().normalized();
                };
                na = xform_n(a.nx, a.ny, a.nz);
                nb = xform_n(b.nx, b.ny, b.nz);
                nc = xform_n(c.nx, c.ny, c.nz);
            }

            RtTriangle tri{};
            tri.v0[0] = pa.x(); tri.v0[1] = pa.y(); tri.v0[2] = pa.z();
            tri.v1[0] = pb.x(); tri.v1[1] = pb.y(); tri.v1[2] = pb.z();
            tri.v2[0] = pc.x(); tri.v2[1] = pc.y(); tri.v2[2] = pc.z();
            tri.n0[0] = na.x(); tri.n0[1] = na.y(); tri.n0[2] = na.z();
            tri.n1[0] = nb.x(); tri.n1[1] = nb.y(); tri.n1[2] = nb.z();
            tri.n2[0] = nc.x(); tri.n2[1] = nc.y(); tri.n2[2] = nc.z();
            tri.albedo[0] = gm.material.albedo.x();
            tri.albedo[1] = gm.material.albedo.y();
            tri.albedo[2] = gm.material.albedo.z();
            tri.albedo[3] = 1.f;
            tri.material[0] = gm.material.metallic;
            tri.material[1] = gm.material.roughness;
            tri.material[2] = 0.f;
            tri.material[3] = 0.f;

            rt_triangles_.push_back(tri);
        }
    }
}

// ── BVH builder (binned SAH, DFS-flattened) ──────────────────────────────────

namespace {

struct TriInfo {
    float mn[3], mx[3], centroid[3];
};

static float aabb_sa(const float mn[3], const float mx[3]) {
    float dx = mx[0]-mn[0], dy = mx[1]-mn[1], dz = mx[2]-mn[2];
    return 2.f * (dx*dy + dy*dz + dz*dx);
}

static void bvh_node_build(std::vector<BvhNode>& nodes,
                            const std::vector<TriInfo>& tinfo,
                            std::vector<int>& idx,
                            int start, int end) {
    const int node_idx = int(nodes.size());
    nodes.push_back({});

    float mn[3]={+1e30f,+1e30f,+1e30f}, mx[3]={-1e30f,-1e30f,-1e30f};
    for (int i = start; i < end; i++)
        for (int k = 0; k < 3; k++) {
            mn[k] = std::min(mn[k], tinfo[idx[i]].mn[k]);
            mx[k] = std::max(mx[k], tinfo[idx[i]].mx[k]);
        }
    for (int k = 0; k < 3; k++) { nodes[node_idx].mn[k] = mn[k]; nodes[node_idx].mx[k] = mx[k]; }

    const int count = end - start;
    if (count <= 4) {
        nodes[node_idx].right_or_first = start;
        nodes[node_idx].tri_count      = count;
        return;
    }

    float cmn[3]={+1e30f,+1e30f,+1e30f}, cmx[3]={-1e30f,-1e30f,-1e30f};
    for (int i = start; i < end; i++)
        for (int k = 0; k < 3; k++) {
            cmn[k] = std::min(cmn[k], tinfo[idx[i]].centroid[k]);
            cmx[k] = std::max(cmx[k], tinfo[idx[i]].centroid[k]);
        }

    constexpr int BINS  = 16;
    const float parent_sa = aabb_sa(mn, mx);
    float best_cost = float(count);
    int   best_axis = -1, best_bin = -1;

    for (int axis = 0; axis < 3; axis++) {
        const float extent = cmx[axis] - cmn[axis];
        if (extent < 1e-6f) continue;
        const float inv_ext = float(BINS) / extent;

        struct Bin { float mn[3], mx[3]; int cnt; } bins[BINS];
        for (auto& b : bins) { b.cnt=0; for(int k=0;k<3;k++){b.mn[k]=+1e30f;b.mx[k]=-1e30f;} }

        for (int i = start; i < end; i++) {
            int b = std::min(int((tinfo[idx[i]].centroid[axis] - cmn[axis]) * inv_ext), BINS-1);
            bins[b].cnt++;
            for (int k=0;k<3;k++){
                bins[b].mn[k]=std::min(bins[b].mn[k],tinfo[idx[i]].mn[k]);
                bins[b].mx[k]=std::max(bins[b].mx[k],tinfo[idx[i]].mx[k]);
            }
        }

        float lmn[3]={+1e30f,+1e30f,+1e30f}, lmx[3]={-1e30f,-1e30f,-1e30f};
        float rmn[3]={+1e30f,+1e30f,+1e30f}, rmx[3]={-1e30f,-1e30f,-1e30f};
        float left_area[BINS-1], right_area[BINS-1];
        int   left_cnt[BINS-1],  right_cnt[BINS-1];
        int   lc = 0, rc = 0;

        for (int b = 0; b < BINS-1; b++) {
            lc += bins[b].cnt; left_cnt[b] = lc;
            if (bins[b].cnt > 0)
                for (int k=0;k<3;k++){lmn[k]=std::min(lmn[k],bins[b].mn[k]);lmx[k]=std::max(lmx[k],bins[b].mx[k]);}
            left_area[b] = aabb_sa(lmn, lmx);
        }
        for (int b = BINS-2; b >= 0; b--) {
            rc += bins[b+1].cnt; right_cnt[b] = rc;
            if (bins[b+1].cnt > 0)
                for (int k=0;k<3;k++){rmn[k]=std::min(rmn[k],bins[b+1].mn[k]);rmx[k]=std::max(rmx[k],bins[b+1].mx[k]);}
            right_area[b] = aabb_sa(rmn, rmx);
        }

        for (int b = 0; b < BINS-1; b++) {
            if (!left_cnt[b] || !right_cnt[b]) continue;
            float cost = 1.f + (left_cnt[b]*left_area[b] + right_cnt[b]*right_area[b]) / parent_sa;
            if (cost < best_cost) { best_cost=cost; best_axis=axis; best_bin=b; }
        }
    }

    if (best_axis < 0) {
        nodes[node_idx].right_or_first = start;
        nodes[node_idx].tri_count      = count;
        return;
    }

    const float split = cmn[best_axis] + (best_bin+1) * (cmx[best_axis]-cmn[best_axis]) / float(BINS);
    auto mid_it = std::partition(idx.begin()+start, idx.begin()+end,
        [&](int i){ return tinfo[i].centroid[best_axis] < split; });
    const int mid = int(std::distance(idx.begin(), mid_it));

    if (mid == start || mid == end) {
        nodes[node_idx].right_or_first = start;
        nodes[node_idx].tri_count      = count;
        return;
    }

    nodes[node_idx].tri_count = -1;   // interior node

    bvh_node_build(nodes, tinfo, idx, start, mid);

    const int right_idx = int(nodes.size());
    nodes[node_idx].right_or_first = right_idx;

    bvh_node_build(nodes, tinfo, idx, mid, end);
}

} // anonymous namespace

void PreviewWidget::build_bvh() {
    const int N = int(rt_triangles_.size());
    bvh_nodes_.clear();

    if (N == 0) {
        BvhNode empty{};
        empty.mn[0]=empty.mn[1]=empty.mn[2]=+1e30f;
        empty.mx[0]=empty.mx[1]=empty.mx[2]=-1e30f;
        empty.right_or_first = 0;
        empty.tri_count = 0;
        bvh_nodes_.push_back(empty);
        return;
    }

    std::vector<TriInfo> tinfo(N);
    for (int i = 0; i < N; i++) {
        const RtTriangle& t = rt_triangles_[i];
        for (int k = 0; k < 3; k++) {
            tinfo[i].mn[k] = std::min({t.v0[k], t.v1[k], t.v2[k]});
            tinfo[i].mx[k] = std::max({t.v0[k], t.v1[k], t.v2[k]});
            tinfo[i].centroid[k] = (tinfo[i].mn[k] + tinfo[i].mx[k]) * 0.5f;
        }
    }

    std::vector<int> order(N);
    std::iota(order.begin(), order.end(), 0);

    bvh_nodes_.reserve(2 * N + 1);
    bvh_node_build(bvh_nodes_, tinfo, order, 0, N);

    std::vector<RtTriangle> sorted(N);
    for (int i = 0; i < N; i++) sorted[i] = rt_triangles_[order[i]];
    rt_triangles_ = std::move(sorted);
}

// ── Environment ───────────────────────────────────────────────────────────────

void PreviewWidget::set_environment(const EnvironmentParams& env) {
    env_params_ = env;
    rt_frame_   = 0;  // reset accumulation — scene content changed
    request_frame();
}

void PreviewWidget::clear_environment() {
    env_params_  = EnvironmentParams{};
    cloud_time_  = 0.f;
    cloud_off_x_ = 0.f;
    cloud_off_y_ = 0.f;
    rt_frame_    = 0;
    request_frame();
}

static constexpr float kFloorHalfExtent = 500.f;

void PreviewWidget::init_floor_mesh(QRhiCommandBuffer* cb) {
    if (!rhi_ || !fft_ssbo_ || ubo_stride_3d_ == 0) return;

    // Dynamic VBO: allows Y position to be updated without buffer recreation.
    floor_vbuf_ = rhi_->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::VertexBuffer,
                                  4 * qint64(sizeof(Vertex3D)));
    floor_vbuf_->create();

    // Static index buffer — two triangles, never changes.
    const uint32_t idx[6] = {0, 1, 2,  0, 2, 3};
    floor_ibuf_ = rhi_->newBuffer(QRhiBuffer::Immutable, QRhiBuffer::IndexBuffer,
                                  sizeof(idx));
    floor_ibuf_->create();

    // Dedicated UBO (1 slot, same stride as per-mesh UBOs) for the floor material.
    floor_mesh_ubo_ = rhi_->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer,
                                      ubo_stride_3d_);
    floor_mesh_ubo_->create();

    // Bindings compatible with pipeline_3d_ (same layout: dynamic-offset UBO at
    // slot 0, FFT SSBO at slot 1).
    delete floor_bindings_3d_;
    floor_bindings_3d_ = rhi_->newShaderResourceBindings();
    floor_bindings_3d_->setBindings({
        QRhiShaderResourceBinding::uniformBufferWithDynamicOffset(
            0,
            QRhiShaderResourceBinding::VertexStage |
            QRhiShaderResourceBinding::FragmentStage,
            floor_mesh_ubo_,
            sizeof(Scene3DUBO)),
        QRhiShaderResourceBinding::bufferLoad(
            1,
            QRhiShaderResourceBinding::VertexStage,
            fft_ssbo_),
    });
    floor_bindings_3d_->create();

    auto* batch = rhi_->nextResourceUpdateBatch();
    batch->uploadStaticBuffer(floor_ibuf_, idx);
    // Initial VBO upload with Y=0; updated in render_raytrace when floor Y changes.
    const float E = kFloorHalfExtent;
    const Vertex3D verts[4] = {
        {-E, 0.f, -E,  0.f, 1.f, 0.f,  0.f, 0.f},
        { E, 0.f, -E,  0.f, 1.f, 0.f,  1.f, 0.f},
        { E, 0.f,  E,  0.f, 1.f, 0.f,  1.f, 1.f},
        {-E, 0.f,  E,  0.f, 1.f, 0.f,  0.f, 1.f},
    };
    batch->updateDynamicBuffer(floor_vbuf_, 0, sizeof(verts), verts);
    cb->resourceUpdate(batch);

    floor_mesh_y_     = 0.f;
    floor_mesh_valid_ = true;
}

// Writes updated floor Y vertices into an existing resource-update batch.
// Called from render_raytrace() when floor_y changes.
void PreviewWidget::rebuild_floor_mesh(float y_pos) {
    floor_mesh_y_ = y_pos;
    // Actual GPU upload is done in render_raytrace() via the scene_batch so we
    // stay within a valid resource update window.
}

void PreviewWidget::cleanup_floor_mesh() {
    delete floor_bindings_3d_; floor_bindings_3d_ = nullptr;
    delete floor_mesh_ubo_;    floor_mesh_ubo_    = nullptr;
    delete floor_ibuf_;        floor_ibuf_        = nullptr;
    delete floor_vbuf_;        floor_vbuf_        = nullptr;
    floor_mesh_valid_ = false;
}

void PreviewWidget::init_raytrace_resources(QRhiCommandBuffer* cb) {
    const QSize fb_size = renderTarget()->pixelSize();

    rt_output_tex_ = rhi_->newTexture(
        QRhiTexture::RGBA8, fb_size, 1,
        QRhiTexture::UsedWithLoadStore | QRhiTexture::UsedAsTransferSource);
    rt_output_tex_->create();

    rt_accum_tex_ = rhi_->newTexture(
        QRhiTexture::RGBA32F, fb_size, 1,
        QRhiTexture::UsedWithLoadStore);
    rt_accum_tex_->create();

    rt_ubo_ = rhi_->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, sizeof(RtUBO));
    rt_ubo_->create();

    // Placeholder SSBOs — one dummy element each so bindings are always valid.
    rt_triangles_.resize(1);
    rt_tri_ssbo_ = rhi_->newBuffer(
        QRhiBuffer::Immutable, QRhiBuffer::StorageBuffer,
        qint64(sizeof(RtTriangle)));
    rt_tri_ssbo_->create();

    bvh_nodes_.resize(1);
    rt_bvh_ssbo_ = rhi_->newBuffer(
        QRhiBuffer::Immutable, QRhiBuffer::StorageBuffer,
        qint64(sizeof(BvhNode)));
    rt_bvh_ssbo_->create();

    auto* batch = rhi_->nextResourceUpdateBatch();
    batch->uploadStaticBuffer(rt_tri_ssbo_, rt_triangles_.data());
    batch->uploadStaticBuffer(rt_bvh_ssbo_, bvh_nodes_.data());
    cb->resourceUpdate(batch);

    rt_ubo_data_.ctrl[0] = kRtMaxBounces;
    rt_ubo_data_.ctrl[1] = 0;    // tri_count set after first build
    rt_ubo_data_.ctrl[2] = 0;

    rebuild_raytrace_bindings();

    rt_pipeline_ = rhi_->newComputePipeline();
    rt_pipeline_->setShaderStage(
        {QRhiShaderStage::Compute, load_shader("raytrace.comp.qsb")});
    rt_pipeline_->setShaderResourceBindings(rt_bindings_);
    rt_pipeline_->create();

    // Fullscreen blit pipeline used to restore the raytraced image into
    // scene_3d_rt_ before drawing the frustum overlay in World view mode.
    rt_blit_bindings_ = rhi_->newShaderResourceBindings();
    rt_blit_bindings_->setBindings({
        QRhiShaderResourceBinding::sampledTexture(
            0, QRhiShaderResourceBinding::FragmentStage, scene_3d_cap_, sampler_),
    });
    rt_blit_bindings_->create();

    rt_blit_pipeline_ = rhi_->newGraphicsPipeline();
    rt_blit_pipeline_->setShaderStages({
        { QRhiShaderStage::Vertex,   load_shader("image.vert.qsb") },
        { QRhiShaderStage::Fragment, load_shader("rt_blit.frag.qsb") },
    });
    rt_blit_pipeline_->setVertexInputLayout({});
    rt_blit_pipeline_->setShaderResourceBindings(rt_blit_bindings_);
    rt_blit_pipeline_->setRenderPassDescriptor(scene_3d_rp_desc_);
    rt_blit_pipeline_->setTopology(QRhiGraphicsPipeline::Triangles);
    rt_blit_pipeline_->setCullMode(QRhiGraphicsPipeline::None);
    // Depth test and write both off: the blit restores the raytraced image
    // so the depth buffer stays at its cleared value (1.0) for the frustum overlay.
    rt_blit_pipeline_->setDepthTest(false);
    rt_blit_pipeline_->setDepthWrite(false);
    rt_blit_pipeline_->create();

    // Same as rt_blit_pipeline_ but with src-alpha / one-minus-src-alpha blending so
    // that RT geometry (alpha=1) composites on top of an already-drawn background fill
    // while RT background pixels (alpha=0) leave the fill untouched.
    rt_blit_blend_pipeline_ = rhi_->newGraphicsPipeline();
    rt_blit_blend_pipeline_->setShaderStages({
        { QRhiShaderStage::Vertex,   load_shader("image.vert.qsb") },
        { QRhiShaderStage::Fragment, load_shader("rt_blit.frag.qsb") },
    });
    rt_blit_blend_pipeline_->setVertexInputLayout({});
    rt_blit_blend_pipeline_->setShaderResourceBindings(rt_blit_bindings_);
    rt_blit_blend_pipeline_->setRenderPassDescriptor(scene_3d_rp_desc_);
    rt_blit_blend_pipeline_->setTopology(QRhiGraphicsPipeline::Triangles);
    rt_blit_blend_pipeline_->setCullMode(QRhiGraphicsPipeline::None);
    rt_blit_blend_pipeline_->setDepthTest(false);
    rt_blit_blend_pipeline_->setDepthWrite(false);
    {
        QRhiGraphicsPipeline::TargetBlend blend;
        blend.enable          = true;
        blend.srcColor        = QRhiGraphicsPipeline::SrcAlpha;
        blend.dstColor        = QRhiGraphicsPipeline::OneMinusSrcAlpha;
        blend.srcAlpha        = QRhiGraphicsPipeline::One;
        blend.dstAlpha        = QRhiGraphicsPipeline::OneMinusSrcAlpha;
        rt_blit_blend_pipeline_->setTargetBlends({blend});
    }
    rt_blit_blend_pipeline_->create();

    // Post-composite texture: holds the uneffected RT+background composite so that
    // screen-space effects (warp, trails, color) can be applied to the full frame.
    rt_post_tex_ = rhi_->newTexture(QRhiTexture::RGBA8, fb_size, 1,
                                     QRhiTexture::RenderTarget |
                                     QRhiTexture::UsedAsTransferSource);
    rt_post_tex_->create();

    rt_post_rt_ = rhi_->newTextureRenderTarget({rt_post_tex_});
    rt_post_rp_desc_ = rt_post_rt_->newCompatibleRenderPassDescriptor();
    rt_post_rt_->setRenderPassDescriptor(rt_post_rp_desc_);
    rt_post_rt_->create();

    rebuild_rt_post_bindings();

    rt_post_composite_pipeline_ = rhi_->newGraphicsPipeline();
    rt_post_composite_pipeline_->setShaderStages({
        { QRhiShaderStage::Vertex,   load_shader("image.vert.qsb") },
        { QRhiShaderStage::Fragment, load_shader("composite.frag.qsb") },
    });
    rt_post_composite_pipeline_->setVertexInputLayout({});
    rt_post_composite_pipeline_->setShaderResourceBindings(composite_bindings_);
    rt_post_composite_pipeline_->setRenderPassDescriptor(rt_post_rp_desc_);
    rt_post_composite_pipeline_->setTopology(QRhiGraphicsPipeline::Triangles);
    rt_post_composite_pipeline_->setCullMode(QRhiGraphicsPipeline::None);
    rt_post_composite_pipeline_->setDepthTest(false);
    rt_post_composite_pipeline_->setDepthWrite(false);
    if (!rt_post_composite_pipeline_->create()) {
        qWarning("kaos-reactor: rt_post_composite_pipeline_ creation failed");
        delete rt_post_composite_pipeline_; rt_post_composite_pipeline_ = nullptr;
    }

    rt_scene_dirty_ = true;
    rt_frame_       = 0;

    init_floor_mesh(cb);
}

void PreviewWidget::cleanup_raytrace_resources() {
    delete rt_post_composite_pipeline_; rt_post_composite_pipeline_ = nullptr;
    delete rt_post_effects_bindings_;   rt_post_effects_bindings_   = nullptr;
    delete rt_post_rp_desc_;            rt_post_rp_desc_            = nullptr;
    delete rt_post_rt_;                 rt_post_rt_                 = nullptr;
    delete rt_post_tex_;                rt_post_tex_                = nullptr;
    delete rt_blit_blend_pipeline_; rt_blit_blend_pipeline_ = nullptr;
    delete rt_blit_pipeline_;       rt_blit_pipeline_       = nullptr;
    delete rt_blit_bindings_;       rt_blit_bindings_       = nullptr;
    delete rt_pipeline_;      rt_pipeline_      = nullptr;
    delete rt_bindings_;      rt_bindings_      = nullptr;
    delete rt_output_tex_;    rt_output_tex_    = nullptr;
    delete rt_accum_tex_;     rt_accum_tex_     = nullptr;
    delete rt_ubo_;           rt_ubo_           = nullptr;
    delete rt_tri_ssbo_;      rt_tri_ssbo_      = nullptr;
    delete rt_bvh_ssbo_;      rt_bvh_ssbo_      = nullptr;
    rt_triangles_.clear();
    bvh_nodes_.clear();
}

void PreviewWidget::rebuild_raytrace_bindings() {
    delete rt_bindings_;
    rt_bindings_ = rhi_->newShaderResourceBindings();
    rt_bindings_->setBindings({
        QRhiShaderResourceBinding::imageStore(
            0, QRhiShaderResourceBinding::ComputeStage, rt_output_tex_, 0),
        QRhiShaderResourceBinding::uniformBuffer(
            1, QRhiShaderResourceBinding::ComputeStage, rt_ubo_),
        QRhiShaderResourceBinding::bufferLoad(
            2, QRhiShaderResourceBinding::ComputeStage, rt_tri_ssbo_),
        QRhiShaderResourceBinding::bufferLoad(
            3, QRhiShaderResourceBinding::ComputeStage, rt_bvh_ssbo_),
        QRhiShaderResourceBinding::imageLoadStore(
            4, QRhiShaderResourceBinding::ComputeStage, rt_accum_tex_, 0),
    });
    rt_bindings_->create();
}

void PreviewWidget::update_frustum_buffers(QRhiResourceUpdateBatch* batch,
                                           const QMatrix4x4& view,
                                           const QMatrix4x4& proj,
                                           const QSize& size) {
    if (!frustum_vbuf_ || !frustum_ubo_) return;

    QVector3D cam1_pos   = scene_3d_.camera.position();
    QVector3D cam1_up_w  = scene_3d_.camera.orientation.rotatedVector({0.f, 1.f, 0.f});
    QVector3D cam1_fwd   = (scene_3d_.camera.target - cam1_pos).normalized();
    QVector3D cam1_right = QVector3D::crossProduct(cam1_fwd, cam1_up_w).normalized();
    QVector3D cam1_up    = QVector3D::crossProduct(cam1_right, cam1_fwd).normalized();
    cam1_pos -= cam1_right * shake_x_ + cam1_up * shake_y_;

    const float aspect   = float(size.width()) / float(size.height());
    const float tan_hfov = std::tan(camera1_fov_ * 0.5f * 3.14159265f / 180.f);
    const float near_z   = std::max(scene_3d_.camera.distance, 0.1f) * 0.01f;
    const float far_z    = std::max(frustum_depth_, near_z * 2.f);

    auto corner = [&](float d, float us, float vs) -> QVector3D {
        float h = d * tan_hfov;
        float w = h * aspect;
        return cam1_pos + cam1_fwd * d + cam1_up * (h * vs) + cam1_right * (w * us);
    };
    QVector3D n_tl = corner(near_z, -1.f,  1.f);
    QVector3D n_tr = corner(near_z,  1.f,  1.f);
    QVector3D n_bl = corner(near_z, -1.f, -1.f);
    QVector3D n_br = corner(near_z,  1.f, -1.f);
    QVector3D f_tl = corner(far_z,  -1.f,  1.f);
    QVector3D f_tr = corner(far_z,   1.f,  1.f);
    QVector3D f_bl = corner(far_z,  -1.f, -1.f);
    QVector3D f_br = corner(far_z,   1.f, -1.f);

    struct FV { float x, y, z, u, v; };
    std::array<FV, 38> verts{};
    int vi = 0;
    auto add_line = [&](QVector3D a, QVector3D b) {
        verts[vi++] = {a.x(), a.y(), a.z(), 0.f, 0.f};
        verts[vi++] = {b.x(), b.y(), b.z(), 0.f, 0.f};
    };
    add_line(n_tl, n_tr); add_line(n_tr, n_br);
    add_line(n_br, n_bl); add_line(n_bl, n_tl);
    add_line(f_tl, f_tr); add_line(f_tr, f_br);
    add_line(f_br, f_bl); add_line(f_bl, f_tl);
    add_line(n_tl, f_tl); add_line(n_tr, f_tr);
    add_line(n_bl, f_bl); add_line(n_br, f_br);
    // Image quad (verts 24-29)
    verts[vi++] = {f_tl.x(), f_tl.y(), f_tl.z(), 0.f, 1.f};
    verts[vi++] = {f_tr.x(), f_tr.y(), f_tr.z(), 1.f, 1.f};
    verts[vi++] = {f_bl.x(), f_bl.y(), f_bl.z(), 0.f, 0.f};
    verts[vi++] = {f_tr.x(), f_tr.y(), f_tr.z(), 1.f, 1.f};
    verts[vi++] = {f_br.x(), f_br.y(), f_br.z(), 1.f, 0.f};
    verts[vi++] = {f_bl.x(), f_bl.y(), f_bl.z(), 0.f, 0.f};

    // Light direction arrows (verts 30-37): 4 verts per light (shaft + crossbar).
    // Arrow points FROM scene center TOWARD the light source.
    const QVector3D lights[2] = {
        scene_3d_.light.direction,
        fill_light_base_.direction,
    };
    const float arrow_len = scene_3d_.camera.distance * 0.25f;
    const float head_size = arrow_len * 0.2f;
    const QVector3D center = scene_3d_.camera.target;
    for (int i = 0; i < 2; ++i) {
        QVector3D toward = (-lights[i]).normalized();
        QVector3D tip    = center + toward * arrow_len;
        // Crossbar axis perpendicular to arrow, preferring world-up to avoid singularity.
        QVector3D up_ref = (std::abs(toward.y()) < 0.9f) ? QVector3D{0,1,0} : QVector3D{1,0,0};
        QVector3D right  = QVector3D::crossProduct(toward, up_ref).normalized();
        QVector3D cross1 = tip + right * head_size;
        QVector3D cross2 = tip - right * head_size;
        add_line(center, tip);    // shaft
        add_line(cross1, cross2); // crossbar
    }

    batch->updateDynamicBuffer(frustum_vbuf_, 0,
                               quint32(verts.size()) * sizeof(FV), verts.data());

    FrustumUBO fubo{};
    QMatrix4x4 mvp = proj * view;
    const float* md = mvp.constData();
    std::copy(md, md + 16, fubo.mvp);
    fubo.color[0] = 1.0f; fubo.color[1] = 1.0f;
    fubo.color[2] = 1.0f; fubo.color[3] = 1.0f;
    batch->updateDynamicBuffer(frustum_ubo_, 0, sizeof(FrustumUBO), &fubo);

    // Light arrow UBOs: same MVP but distinct colors (key=amber, fill=cyan).
    const float kArrowColors[2][4] = {
        {1.0f, 0.75f, 0.1f, 1.0f},   // key light: amber
        {0.2f, 0.85f, 1.0f, 1.0f},   // fill light: cyan
    };
    for (int i = 0; i < 2; ++i) {
        if (!light_arrow_ubo_[i]) continue;
        FrustumUBO aubo{};
        std::copy(md, md + 16, aubo.mvp);
        aubo.color[0] = kArrowColors[i][0];
        aubo.color[1] = kArrowColors[i][1];
        aubo.color[2] = kArrowColors[i][2];
        aubo.color[3] = kArrowColors[i][3];
        batch->updateDynamicBuffer(light_arrow_ubo_[i], 0, sizeof(FrustumUBO), &aubo);
    }
}

void PreviewWidget::render_raytrace(QRhiCommandBuffer* cb,
                                    const QSize& scene_size,
                                    const QSize& rt_size) {
    if (!rt_pipeline_ || !rt_bindings_ || !rt_output_tex_) return;

    // Process any pending scene ops (geometry add/remove) so gpu_meshes_ is
    // populated before material queries and RT triangle building.
    auto* scene_batch = rhi_->nextResourceUpdateBatch();
    if (scene_3d_dirty_)
        process_pending_scene(scene_batch);
    cb->resourceUpdate(scene_batch);

    if (particles_supported_ && pending_max_particles_ != 0)
        resize_particle_buffers(cb);
    if (particles_supported_ && pending_particle_effects_valid_)
        apply_pending_particle_effects(cb);

    // Upload image texture if set_image() was called since the last frame.
    if (image_dirty_ && !pending_image_.isNull()) {
        auto* upload_batch = rhi_->nextResourceUpdateBatch();
        if (texture_->pixelSize() != pending_image_.size()) {
            delete texture_;
            texture_ = rhi_->newTexture(QRhiTexture::RGBA8, pending_image_.size(), 1);
            texture_->create();
            rebuild_bindings();
            rebuild_composite_bindings();
            rebuild_frustum_bindings();
        }
        upload_batch->uploadTexture(texture_, pending_image_);
        cb->resourceUpdate(upload_batch);
        image_dirty_ = false;
    }
    if (image_b_dirty_ && !pending_image_b_.isNull()) {
        auto* upload_batch_b = rhi_->nextResourceUpdateBatch();
        upload_image_b_if_dirty(upload_batch_b);
        cb->resourceUpdate(upload_batch_b);
    }
    upload_lut_if_dirty(cb);
    upload_layers_if_dirty(cb);

    run_voronoi_compute(cb);

    // Background pass: position the image (pan/zoom/letterbox/cinematic) without
    // applying any screen-space effects. Effects are deferred until after the RT
    // composite so that warp, trails, and color grading cover the full scene.
    if (has_image()) {
        const EffectUBO bg_ubo = background_ubo();
        auto* pre_batch = rhi_->nextResourceUpdateBatch();
        pre_batch->updateDynamicBuffer(uniform_buffer_, 0, sizeof(EffectUBO), &bg_ubo);
        cb->beginPass(scene_rt_, QColor(0, 0, 0), {1.0f, 0}, pre_batch);
        cb->setGraphicsPipeline(pipeline_);
        cb->setViewport({0.f, 0.f, float(scene_size.width()), float(scene_size.height())});
        cb->setShaderResources(bindings_);
        cb->draw(6);
        cb->endPass();
        auto* copy_pre = rhi_->nextResourceUpdateBatch();
        copy_pre->copyTexture(bg_texture_, scene_texture_);
        cb->resourceUpdate(copy_pre);
    }

    // Any scene change (geometry, materials, transforms) resets accumulation.
    if (rt_scene_dirty_)
        rt_frame_ = 0;

    // Rebuild scene triangle SSBO + BVH when geometry or transforms changed.
    if (rt_scene_dirty_ && !gpu_meshes_.empty()) {
        build_rt_triangles();  // world-space triangles, unsorted
        build_bvh();           // sorts rt_triangles_, builds bvh_nodes_

        const qint64 tri_bytes = qint64(rt_triangles_.size()) * qint64(sizeof(RtTriangle));
        const qint64 bvh_bytes = qint64(bvh_nodes_.size())   * qint64(sizeof(BvhNode));
        bool rebind = false;
        if (rt_tri_ssbo_->size() < tri_bytes) {
            delete rt_tri_ssbo_;
            rt_tri_ssbo_ = rhi_->newBuffer(QRhiBuffer::Immutable, QRhiBuffer::StorageBuffer, tri_bytes);
            rt_tri_ssbo_->create();
            rebind = true;
        }
        if (rt_bvh_ssbo_->size() < bvh_bytes) {
            delete rt_bvh_ssbo_;
            rt_bvh_ssbo_ = rhi_->newBuffer(QRhiBuffer::Immutable, QRhiBuffer::StorageBuffer, bvh_bytes);
            rt_bvh_ssbo_->create();
            rebind = true;
        }
        if (rebind) {
            rebuild_raytrace_bindings();
            if (rt_pipeline_) {
                rt_pipeline_->setShaderResourceBindings(rt_bindings_);
                rt_pipeline_->create();
            }
        }

        auto* upload = rhi_->nextResourceUpdateBatch();
        if (!rt_triangles_.empty())
            upload->uploadStaticBuffer(rt_tri_ssbo_, rt_triangles_.data());
        upload->uploadStaticBuffer(rt_bvh_ssbo_, bvh_nodes_.data());
        cb->resourceUpdate(upload);

        rt_ubo_data_.ctrl[1] = int(rt_triangles_.size());
        rt_scene_dirty_ = false;
    }

    // Select the active camera based on view mode. During export, always render
    // camera 1's perspective (ignore the tab selection) so particles — which are
    // only simulated/drawn in the Camera-view branch — are present in the video.
    const bool is_world_view = (view_mode_ == ViewMode::kWorld) && !exporting_;
    const Camera3D& active_cam = is_world_view ? camera2_ : scene_3d_.camera;
    const float cam_dist = std::max(active_cam.distance, 0.1f);
    const float fov_y    = is_world_view ? camera2_.fov_y : camera1_fov_;

    const float ar  = float(scene_size.width()) / float(scene_size.height());
    QMatrix4x4 view = active_cam.view_matrix();
    QVector3D  cam_pos    = active_cam.position();
    const float near_plane = cam_dist * 0.01f;
    const float far_d      = far_plane(cam_dist, cam_pos);
    QMatrix4x4 proj;
    proj.perspective(fov_y, ar, near_plane, far_d);
    proj = rhi_->clipSpaceCorrMatrix() * proj;

    QMatrix4x4 inv_view = view.inverted();
    QMatrix4x4 inv_proj = proj.inverted();

    // Reset accumulation whenever the camera moves.
    const float* ivd = inv_view.constData();
    if (std::memcmp(rt_prev_inv_view_, ivd, 16 * sizeof(float)) != 0) {
        std::copy(ivd, ivd + 16, rt_prev_inv_view_);
        rt_frame_ = 0;
    }
    std::copy(ivd, ivd + 16, rt_ubo_data_.inv_view);
    const float* ipd = inv_proj.constData(); std::copy(ipd, ipd + 16, rt_ubo_data_.inv_proj);
    rt_ubo_data_.cam_pos[0] = cam_pos.x();
    rt_ubo_data_.cam_pos[1] = cam_pos.y();
    rt_ubo_data_.cam_pos[2] = cam_pos.z();
    rt_ubo_data_.cam_pos[3] = 0.f;

    // Key light (directional, pointing toward light so negate scene direction).
    QVector3D l1 = -scene_3d_.light.direction.normalized();
    rt_ubo_data_.light1_dir[0] = l1.x();
    rt_ubo_data_.light1_dir[1] = l1.y();
    rt_ubo_data_.light1_dir[2] = l1.z();
    rt_ubo_data_.light1_dir[3] = 0.f;
    rt_ubo_data_.light1_col[0] = scene_3d_.light.color.x();
    rt_ubo_data_.light1_col[1] = scene_3d_.light.color.y();
    rt_ubo_data_.light1_col[2] = scene_3d_.light.color.z();
    rt_ubo_data_.light1_col[3] = scene_3d_.light.intensity;

    // Fill light.
    QVector3D l2 = -fill_light_base_.direction.normalized();
    rt_ubo_data_.light2_dir[0] = l2.x();
    rt_ubo_data_.light2_dir[1] = l2.y();
    rt_ubo_data_.light2_dir[2] = l2.z();
    rt_ubo_data_.light2_dir[3] = 0.f;
    rt_ubo_data_.light2_col[0] = fill_light_base_.color.x();
    rt_ubo_data_.light2_col[1] = fill_light_base_.color.y();
    rt_ubo_data_.light2_col[2] = fill_light_base_.color.z();
    rt_ubo_data_.light2_col[3] = fill_light_base_.intensity
                                  * (1.f + effect_3d_.fill_light_intensity);

    rt_ubo_data_.ambient[0] = ubo_3d_.ambient[0];
    rt_ubo_data_.ambient[1] = ubo_3d_.ambient[1];
    rt_ubo_data_.ambient[2] = ubo_3d_.ambient[2];
    rt_ubo_data_.ambient[3] = ubo_3d_.ambient[3];

    rt_ubo_data_.ctrl[2] = rt_frame_++;

    // Dark blue sky default (used when env is disabled).
    rt_ubo_data_.sky_col[0] = 0.02f;
    rt_ubo_data_.sky_col[1] = 0.03f;
    rt_ubo_data_.sky_col[2] = 0.08f;
    rt_ubo_data_.sky_col[3] = 1.f;

    // ── Environment params ────────────────────────────────────────────────
    static constexpr float kDegToRad = 3.14159265f / 180.f;

    if (env_params_.active) {
        const auto& sky = env_params_.sky;
        const auto& cld = env_params_.clouds;
        const auto& flo = env_params_.floor;

        rt_ubo_data_.env_flags[0] = 1;
        rt_ubo_data_.env_flags[1] = flo.enabled ? 1 : 0;
        rt_ubo_data_.env_flags[2] = cld.enabled ? 1 : 0;
        rt_ubo_data_.env_flags[3] = 0;

        // Sun direction from elevation + azimuth.
        float el  = sky.sun_elevation * kDegToRad;
        float az  = sky.sun_azimuth   * kDegToRad;
        rt_ubo_data_.sun_dir[0] =  std::sin(az) * std::cos(el);
        rt_ubo_data_.sun_dir[1] =  std::sin(el);
        rt_ubo_data_.sun_dir[2] = -std::cos(az) * std::cos(el);
        rt_ubo_data_.sun_dir[3] = sky.sun_intensity;

        rt_ubo_data_.sky_params[0] = sky.turbidity;
        rt_ubo_data_.sky_params[1] = 0.1f;  // ground albedo (reserved)
        rt_ubo_data_.sky_params[2] = sky.exposure;
        // cos(angular radius): rays within this cone are drawn as the sun disc.
        rt_ubo_data_.sky_params[3] = std::cos(sky.sun_disk_degrees * kDegToRad);

        rt_ubo_data_.sky_zenith[0]  = sky.zenith_r;
        rt_ubo_data_.sky_zenith[1]  = sky.zenith_g;
        rt_ubo_data_.sky_zenith[2]  = sky.zenith_b;
        rt_ubo_data_.sky_zenith[3]  = 0.f;
        rt_ubo_data_.sky_horizon[0] = sky.horizon_r;
        rt_ubo_data_.sky_horizon[1] = sky.horizon_g;
        rt_ubo_data_.sky_horizon[2] = sky.horizon_b;
        rt_ubo_data_.sky_horizon[3] = 0.f;

        // Audio automation: coverage and density pulse with the 3D Clouds input.
        const float clouds   = ubo_3d_.audio[0];
        const float eff_cov  = std::clamp(cld.coverage + cld.coverage_auto * clouds, 0.f, 1.f);
        const float eff_dens = std::clamp(cld.density  + cld.density_auto  * clouds, 0.f, 8.f);

        rt_ubo_data_.cloud_params[0] = eff_cov;
        rt_ubo_data_.cloud_params[1] = eff_dens;
        rt_ubo_data_.cloud_params[2] = cld.absorption;
        rt_ubo_data_.cloud_params[3] = cld.anisotropy_g;
        rt_ubo_data_.cloud_alt[0]    = cld.base_altitude;
        rt_ubo_data_.cloud_alt[1]    = cld.top_altitude;
        rt_ubo_data_.cloud_alt[2]    = cld.scale;
        // cloud_alt[3] = cloud_color.b, written below with cloud_wind

        // Accumulate wind offset in noise space so changing wind_x changes rate,
        // not the instantaneous position (fixes back-and-forth on slider adjust).
        const float dt = 1.f / 60.f;
        cloud_off_x_ += cld.wind_x * dt;
        cloud_off_y_ += cld.wind_y * dt;
        rt_ubo_data_.cloud_wind[0]   = cloud_off_x_;     // accumulated noise-space offset
        rt_ubo_data_.cloud_wind[1]   = cloud_off_y_;
        rt_ubo_data_.cloud_wind[2]   = cld.cloud_color_r;
        rt_ubo_data_.cloud_wind[3]   = cld.cloud_color_g;
        rt_ubo_data_.cloud_alt[3]    = cld.cloud_color_b;

        rt_ubo_data_.floor_params[0] = flo.y_pos;
        rt_ubo_data_.floor_params[1] = flo.tile_scale;
        rt_ubo_data_.floor_params[2] = flo.roughness;
        rt_ubo_data_.floor_params[3] = flo.metallic;
        rt_ubo_data_.floor_albedo[0] = flo.albedo_r;
        rt_ubo_data_.floor_albedo[1] = flo.albedo_g;
        rt_ubo_data_.floor_albedo[2] = flo.albedo_b;
        rt_ubo_data_.floor_albedo[3] = 0.f;

        // Wind: one frame, or the song time while exporting.
        cloud_time_ = exporting_ ? float(song_time_) : cloud_time_ + 1.f / 60.f;
    } else {
        rt_ubo_data_.env_flags[0] = 0;
        rt_ubo_data_.env_flags[1] = 0;
        rt_ubo_data_.env_flags[2] = 0;
        rt_ubo_data_.env_flags[3] = 0;
    }

    auto* batch = rhi_->nextResourceUpdateBatch();
    batch->updateDynamicBuffer(rt_ubo_, 0, sizeof(RtUBO), &rt_ubo_data_);

    // Compute dispatch: one thread per kRtStride×kRtStride pixel block.
    cb->beginComputePass(batch);
    cb->setComputePipeline(rt_pipeline_);
    cb->setShaderResources(rt_bindings_);
    const int gx = ((scene_size.width()  + kRtStride - 1) / kRtStride + 7) / 8;
    const int gy = ((scene_size.height() + kRtStride - 1) / kRtStride + 7) / 8;
    cb->dispatch(gx, gy, 1);
    cb->endComputePass();

    if (is_world_view) {
        // Copy raytraced output into scene_3d_cap_ for the blit-back restore.
        auto* cap_batch = rhi_->nextResourceUpdateBatch();
        cap_batch->copyTexture(scene_3d_cap_, rt_output_tex_);
        cb->resourceUpdate(cap_batch);

        // Build frustum geometry into a batch; pass it to beginPass so the
        // vertex/UBO uploads complete before the draw calls below.
        auto* frustum_batch = rhi_->nextResourceUpdateBatch();
        update_frustum_buffers(frustum_batch, view, proj, scene_size);

        // beginPass clears scene_texture_ (color) and depth to 1.0, then:
        //   1) rt_blit_pipeline_ restores the raytraced content from scene_3d_cap_
        //   2) frustum overlay (back-image quad + wireframe) is drawn on top
        const QColor black(0, 0, 0, 255);
        cb->beginPass(scene_3d_rt_, black, {1.0f, 0}, frustum_batch);

        if (rt_blit_pipeline_ && rt_blit_bindings_) {
            cb->setGraphicsPipeline(rt_blit_pipeline_);
            cb->setViewport({0.f, 0.f,
                             float(scene_size.width()), float(scene_size.height())});
            cb->setShaderResources(rt_blit_bindings_);
            cb->draw(6);
        }
        if (frustum_vbuf_ && frustum_img_pipeline_ && frustum_img_bindings_) {
            cb->setGraphicsPipeline(frustum_img_pipeline_);
            cb->setViewport({0.f, 0.f,
                             float(scene_size.width()), float(scene_size.height())});
            cb->setShaderResources(frustum_img_bindings_);
            QRhiCommandBuffer::VertexInput vi{frustum_vbuf_,
                                              quint32(24 * 5 * sizeof(float))};
            cb->setVertexInput(0, 1, &vi);
            cb->draw(6);
        }
        if (frustum_vbuf_ && frustum_line_pipeline_ && frustum_line_bindings_) {
            cb->setGraphicsPipeline(frustum_line_pipeline_);
            cb->setViewport({0.f, 0.f,
                             float(scene_size.width()), float(scene_size.height())});
            cb->setShaderResources(frustum_line_bindings_);
            QRhiCommandBuffer::VertexInput vi{frustum_vbuf_, 0};
            cb->setVertexInput(0, 1, &vi);
            cb->draw(24);

            // Light direction arrows: only draw the arrow for the selected light.
            for (int li = 0; li < 2; ++li) {
                if (!light_arrow_bindings_[li]) continue;
                if (selected_light_idx_ != li) continue;
                cb->setShaderResources(light_arrow_bindings_[li]);
                quint32 offset = quint32((30 + li * 4) * 5 * sizeof(float));
                QRhiCommandBuffer::VertexInput lvi{frustum_vbuf_, offset};
                cb->setVertexInput(0, 1, &lvi);
                cb->draw(4);
            }
        }
        cb->endPass();
    } else {
        // Camera view: blit RT output into scene_3d_rt_ (→ scene_texture_),
        // then composite any particles on top before the post-effect passes.
        static constexpr float kDt = 1.f / 60.f;
        const bool any_particles = particles_supported_ && particle_effect_count_ > 0
                                   && particle_compute_ && particle_pipeline_;

        auto* ptl_batch = rhi_->nextResourceUpdateBatch();
        // Route through scene_3d_cap_ so rt_blit_pipeline_ can restore the RT image.
        ptl_batch->copyTexture(scene_3d_cap_, rt_output_tex_);

        if (any_particles) {
            const float* vd = view.constData();
            const float* pd = proj.constData();
            for (int ei = 0; ei < particle_effect_count_; ++ei) {
                const auto& pp = particle_effects_[ei];
                if (!pp.enabled) continue;

                const bool branches = is_branches(ei);
                const bool restart  = last_particle_modes_[ei] != pp.mode;
                if (!branches) particle_elapsed_arr_[ei] += kDt;
                const bool fluid = (pp.mode == 27) && (ei == fluid_effect_slot_);
                if (fluid && last_particle_modes_[ei] != 27) {
                    fluid_fill_remaining_     = max_particles_ / 4;
                    particle_write_heads_[ei] = 0;
                }
                last_particle_modes_[ei] = pp.mode;
                const std::array<float, 4> music = particle_music(pp);

                uint32_t spawn_n;
                if (fluid) {
                    uint32_t bn = uint32_t(std::min(fluid_fill_remaining_, max_particles_ / 4));
                    spawn_n = bn;
                    fluid_fill_remaining_ -= int(bn);
                } else {
                    float eff_rate = pp.spawn_rate * (1.f + pp.audio_react * music[1]);
                    if (music[2] > 0.5f) eff_rate += pp.spawn_rate * pp.audio_react * 4.f;
                    spawn_n = uint32_t(std::min(eff_rate * kDt, float(max_particles_ / 8)));
                }

                const float pitch_r = pp.pitch * (3.14159265f / 180.f);
                const float yaw_r   = pp.yaw   * (3.14159265f / 180.f);

                auto& c = particle_cubos_[ei];
                c.emitter_pos[0] = pp.pos_x;  c.emitter_pos[1] = pp.pos_y;
                c.emitter_pos[2] = pp.pos_z;  c.emitter_pos[3] = 0.f;
                c.emitter_dir[0] = std::sin(yaw_r) * std::cos(pitch_r);
                c.emitter_dir[1] = std::sin(pitch_r);
                c.emitter_dir[2] = std::cos(yaw_r) * std::cos(pitch_r);
                c.emitter_dir[3] = pp.spread;
                c.color_a[0] = pp.color_a[0]; c.color_a[1] = pp.color_a[1];
                c.color_a[2] = pp.color_a[2]; c.color_a[3] = pp.color_a[3];
                c.color_b[0] = pp.color_b[0]; c.color_b[1] = pp.color_b[1];
                c.color_b[2] = pp.color_b[2]; c.color_b[3] = pp.color_b[3];
                c.timing[0] = pp.lifetime_min; c.timing[1] = pp.lifetime_max;
                c.timing[2] = pp.size_min;     c.timing[3] = pp.size_max;
                c.speed[0]  = pp.speed_min;    c.speed[1]  = pp.speed_max;
                c.speed[2]  = kDt;             c.speed[3]  = particle_elapsed_arr_[ei];
                c.audio[0]  = music[0]; c.audio[1] = music[1];
                c.audio[2]  = music[2]; c.audio[3] = music[3];
                c.field[0]  = pp.field_strength; c.field[1] = pp.lorenz_scale;
                c.field[2]  = pp.noise_freq;     c.field[3] = pp.audio_react;
                c.camera_pos[0] = cam_pos.x(); c.camera_pos[1] = cam_pos.y();
                c.camera_pos[2] = cam_pos.z(); c.camera_pos[3] = 0.f;
                c.write_head    = particle_write_heads_[ei];
                c.spawn_count   = spawn_n;
                c.mode          = uint32_t(pp.mode);
                c.max_particles = uint32_t(max_particles_);
                if (!branches)
                    particle_write_heads_[ei] = (particle_write_heads_[ei] + spawn_n)
                                                % uint32_t(max_particles_);

                if (fluid) {
                    c.fluid0[0] = 1.5f; c.fluid0[1] = 10.0f;
                    c.fluid0[2] = 0.50f; c.fluid0[3] = 0.01f;
                    c.fluid1[0] = 0.6f;  c.fluid1[1] = 1.2f;
                    c.fluid1[2] = 0.02f; c.fluid1[3] = 0.10f;
                    c.field[0]  = 0.08f;
                }

                if (branches) grow_branches(ei, c, restart, ptl_batch);
                ptl_batch->updateDynamicBuffer(particle_compute_ubos_[ei], 0,
                                               sizeof(ParticleComputeUBO), &c);
                if (fluid && fluid_billboard_ubo_) {
                    FluidBillboardUBO fbu{};
                    std::copy(c.color_a, c.color_a + 4, fbu.color_a);
                    std::copy(c.color_b, c.color_b + 4, fbu.color_b);
                    ptl_batch->updateDynamicBuffer(fluid_billboard_ubo_, 0,
                                                   sizeof(FluidBillboardUBO), &fbu);
                }
                ParticleRenderUBO pru{};
                std::copy(vd, vd + 16, pru.view);
                std::copy(pd, pd + 16, pru.proj);
                pru.stretch = pp.stretch;
                ptl_batch->updateDynamicBuffer(particle_render_ubos_[ei], 0,
                                               sizeof(ParticleRenderUBO), &pru);
            }
        }

        // Mesh depth prepass: upload UBOs for Camera 1, then submit.
        auto* mesh_batch = rhi_->nextResourceUpdateBatch();
        upload_mesh_ubos(mesh_batch, view, proj, cam_pos);

        // Floor depth mesh: update VBO/UBO each frame so particles depth-test correctly.
        const bool draw_floor = env_params_.active && env_params_.floor.enabled
                                && pipeline_3d_ && floor_bindings_3d_
                                && floor_vbuf_ && floor_ibuf_ && floor_mesh_ubo_;
        if (draw_floor) {
            // Update VBO when floor Y position changes.
            if (floor_mesh_y_ != env_params_.floor.y_pos) {
                const float E = kFloorHalfExtent;
                const float y = env_params_.floor.y_pos;
                const Vertex3D fverts[4] = {
                    {-E, y, -E,  0.f, 1.f, 0.f,  0.f, 0.f},
                    { E, y, -E,  0.f, 1.f, 0.f,  1.f, 0.f},
                    { E, y,  E,  0.f, 1.f, 0.f,  1.f, 1.f},
                    {-E, y,  E,  0.f, 1.f, 0.f,  0.f, 1.f},
                };
                mesh_batch->updateDynamicBuffer(floor_vbuf_, 0, sizeof(fverts), fverts);
                floor_mesh_y_ = y;
            }
            // Upload floor UBO with current camera matrices and floor material.
            Scene3DUBO fubo = ubo_3d_;
            const float* vd = view.constData(); std::copy(vd, vd + 16, fubo.view);
            const float* pd = proj.constData(); std::copy(pd, pd + 16, fubo.proj);
            QMatrix4x4 fmodel; fmodel.setToIdentity();
            const float* md = fmodel.constData(); std::copy(md, md + 16, fubo.model);
            fubo.camera_pos[0] = cam_pos.x();
            fubo.camera_pos[1] = cam_pos.y();
            fubo.camera_pos[2] = cam_pos.z();
            fubo.camera_pos[3] = 0.f;
            fubo.albedo[0] = env_params_.floor.albedo_r;
            fubo.albedo[1] = env_params_.floor.albedo_g;
            fubo.albedo[2] = env_params_.floor.albedo_b;
            fubo.albedo[3] = 1.f;
            fubo.material[0] = env_params_.floor.metallic;
            fubo.material[1] = env_params_.floor.roughness;
            fubo.material[2] = 1.f;
            fubo.material[3] = 0.f;
            mesh_batch->updateDynamicBuffer(floor_mesh_ubo_, 0, sizeof(Scene3DUBO), &fubo);
        }

        cb->resourceUpdate(ptl_batch);

        if (any_particles) {
            cb->beginComputePass(nullptr);
            for (int ei = 0; ei < particle_effect_count_; ++ei) {
                if (!particle_effects_[ei].enabled) continue;
                cb->setComputePipeline(is_branches(ei) ? branches_compute_ : particle_compute_);
                cb->setShaderResources(is_branches(ei) ? branches_[ei].bindings
                                                       : particle_compute_bindings_arr_[ei]);
                cb->dispatch(max_particles_ / kParticleGroup, 1, 1);
            }
            cb->endComputePass();
        }

        prepare_splats(cb, view, proj, scene_size, near_plane, far_d);

        // Render pass:
        //   1) blit bg_texture_ as a full-screen fill so the background is always
        //      visible in Camera view regardless of RT geometry coverage.
        //   2) draw meshes to populate the depth buffer.
        //   3) blit the RT output on top with src-alpha blending so RT geometry
        //      (alpha=1) composites over the fill while RT sky pixels (alpha=0)
        //      leave the background visible.
        //   4) draw particles depth-tested against the mesh depth values.
        cb->beginPass(scene_3d_rt_, QColor(0, 0, 0, 255), {1.0f, 0}, mesh_batch);

        // Blit the already-composited bg_texture_ (produced by the pre-pass) as a
        // full-screen fill. bg_texture_ is identical to what World view uses for the
        // frustum image, so pan/zoom is always in sync with the right-panel controls.
        if (has_image() && rt_blit_pipeline_ && bg_blit_bindings_) {
            cb->setGraphicsPipeline(rt_blit_pipeline_);
            cb->setViewport({0.f, 0.f, float(scene_size.width()), float(scene_size.height())});
            cb->setShaderResources(bg_blit_bindings_);
            cb->draw(6);
        }

        // Floor raster depth prepass: writes the floor plane into the depth buffer
        // so that particles are correctly occluded by the floor. The RT blit step
        // below will overwrite the floor colour pixels with the path-traced result.
        if (draw_floor) {
            cb->setGraphicsPipeline(pipeline_3d_);
            cb->setViewport({0.f, 0.f, float(scene_size.width()), float(scene_size.height())});
            QRhiCommandBuffer::DynamicOffset floorOff{0, 0u};
            cb->setShaderResources(floor_bindings_3d_, 1, &floorOff);
            QRhiCommandBuffer::VertexInput fvi{floor_vbuf_, 0};
            cb->setVertexInput(0, 1, &fvi, floor_ibuf_, 0, QRhiCommandBuffer::IndexUInt32);
            cb->drawIndexed(6);
        }

        if (pipeline_3d_ && !gpu_meshes_.empty() && scene_3d_visible_) {
            cb->setGraphicsPipeline(pipeline_3d_);
            cb->setViewport({0.f, 0.f, float(scene_size.width()), float(scene_size.height())});
            for (int i = 0; i < int(gpu_meshes_.size()); ++i) {
                if (!gpu_meshes_[i].visible) continue;
                QRhiCommandBuffer::DynamicOffset off{0, quint32(i) * ubo_stride_3d_};
                cb->setShaderResources(bindings_3d_, 1, &off);
                QRhiCommandBuffer::VertexInput vb{gpu_meshes_[i].vbuf, 0};
                cb->setVertexInput(0, 1, &vb, gpu_meshes_[i].ibuf, 0,
                                   QRhiCommandBuffer::IndexUInt32);
                cb->drawIndexed(gpu_meshes_[i].index_count);
            }
        }

        // Blit RT output on top with alpha blending: RT geometry (alpha=1) composites
        // over the background fill; RT sky pixels (alpha=0) leave the fill untouched.
        if (rt_blit_blend_pipeline_ && rt_blit_bindings_) {
            cb->setGraphicsPipeline(rt_blit_blend_pipeline_);
            cb->setViewport({0.f, 0.f, float(scene_size.width()), float(scene_size.height())});
            cb->setShaderResources(rt_blit_bindings_);
            cb->draw(6);
        }

        // Gaussian splats are not path traced: they are drawn over the traced
        // picture, depth tested against the meshes and floor drawn above.
        splats_.draw(cb, scene_size);
        if (any_particles) splats_.draw_depth(cb, scene_size);

        if (any_particles) {
            cb->setViewport({0.f, 0.f, float(scene_size.width()), float(scene_size.height())});
            for (int ei = 0; ei < particle_effect_count_; ++ei) {
                if (!particle_effects_[ei].enabled) continue;
                const bool is_fluid = (particle_effects_[ei].mode == 27) && (ei == fluid_effect_slot_);
                if (is_fluid && fluid_billboard_pipeline_) {
                    cb->setGraphicsPipeline(fluid_billboard_pipeline_);
                    cb->setShaderResources(fluid_billboard_bindings_);
                } else {
                    cb->setGraphicsPipeline(is_branches(ei) ? branches_pipeline_ : particle_pipeline_);
                    cb->setShaderResources(particle_render_bindings_arr_[ei]);
                }
                cb->draw(6, max_particles_);
            }
        }
        cb->endPass();
    }

    // Pre-composite: blend the positioned background (bg_texture_) with the RT
    // output (scene_texture_) into rt_post_tex_ using alpha compositing.
    // This intermediate holds the full scene before screen-space post-processing.
    if (rt_post_tex_ && rt_post_rt_ && rt_post_composite_pipeline_) {
        cb->beginPass(rt_post_rt_, QColor(0, 0, 0), {1.0f, 0}, nullptr);
        cb->setGraphicsPipeline(rt_post_composite_pipeline_);
        cb->setViewport({0.f, 0.f, float(scene_size.width()), float(scene_size.height())});
        cb->setShaderResources(composite_bindings_);
        cb->draw(6);
        cb->endPass();
        // The 3D scene's own mask: the composite blended over the picture behind it.
        if (!is_world_view && has_image() && comp_active(kCompScene) &&
            rt_post_tex_->pixelSize() == scene_rt_->pixelSize()) {
            QRhiTexture* out = draw_stage_pass(cb, scene_comp_, 1, kCompScene, rt_post_tex_,
                                               bg_texture_, {0, 0, 1, 1}, false);
            auto* back = rhi_->nextResourceUpdateBatch();
            back->copyTexture(rt_post_tex_, out);
            cb->resourceUpdate(back);
        }
    }

    // Post-effects: apply screen-space effects (warp, trails, color grading) to the
    // full composite → scene_texture_. feedback_texture_ carries the previous frame.
    // Pan/zoom must be zeroed: rt_post_tex_ is already a full-scene composite at the
    // correct aspect ratio, so applying image pan/zoom here shifts the 3D model on
    // screen. Set image_ar == viewport_ar so the letterbox logic is a no-op.
    if (rt_post_effects_bindings_) {
        const float scene_ar = float(scene_size.width()) / float(scene_size.height());
        advance_effect_time();   // time-based effects (glitch, grain, bad TV) animate here too
        EffectUBO post_ubo    = main_pass_ubo();
        post_ubo.image_ar     = scene_ar;
        post_ubo.viewport_ar  = scene_ar;
        post_ubo.pan_x        = 0.f;
        post_ubo.pan_y        = 0.f;
        post_ubo.zoom_scale   = 1.f;
        post_ubo.crossfade    = 0.f;  // samples the composite, not the sources
        post_ubo.source_dim   = 0.f;
        auto* fx_batch = rhi_->nextResourceUpdateBatch();
        fx_batch->updateDynamicBuffer(uniform_buffer_3d_fx_, 0, sizeof(EffectUBO), &post_ubo);
        cb->beginPass(scene_rt_, QColor(0, 0, 0), {1.0f, 0}, fx_batch);
        cb->setGraphicsPipeline(pipeline_);
        cb->setViewport({0.f, 0.f, float(scene_size.width()), float(scene_size.height())});
        cb->setShaderResources(rt_post_effects_bindings_);
        cb->draw(6);
        cb->endPass();
    }

    // Copy the effected composite to feedback for next frame's temporal blending.
    auto* fb_batch = rhi_->nextResourceUpdateBatch();
    fb_batch->copyTexture(feedback_texture_, scene_texture_);
    cb->resourceUpdate(fb_batch);

    // Blit scene_texture_ (effected composite, alpha=1 everywhere) to the widget.
    // The composite shader is used: mix(bg, scene, scene.a) == scene when scene.a==1.
    auto* final_bindings = is_world_view ? composite_bindings_ : finish_scene(cb, {0, 0, 1, 1});
    const QRhiViewport picture_vp(0.f, 0.f, float(rt_size.width()), float(rt_size.height()));
    QRhiResourceUpdateBatch* hud_batch = prepare_hud(picture_vp);
    cb->beginPass(renderTarget(), QColor(0, 0, 0), {1.0f, 0}, hud_batch);
    cb->setGraphicsPipeline(composite_pipeline_);
    cb->setViewport({0.f, 0.f, float(rt_size.width()), float(rt_size.height())});
    cb->setShaderResources(final_bindings);
    cb->draw(6);
    draw_hud(cb, picture_vp);
    cb->endPass();
}

// ── Helpers ───────────────────────────────────────────────────────────────────

void PreviewWidget::cleanup() {
    cleanup_3d();
    cleanup_voronoi_resources();
    stained_glass_.release_frame_resources();
    camera_shake_.release_frame_resources();
    watercolor_.release_frame_resources();
    datamosh_.release_frame_resources();
    pixel_sort_.release_frame_resources();
    slit_scan_.release_frame_resources();
    delete bindings_3d_fx_;      bindings_3d_fx_      = nullptr;
    delete scene_3d_cap_;        scene_3d_cap_        = nullptr;
    delete composite_pipeline_;    composite_pipeline_    = nullptr;
    delete hud_pipeline_;          hud_pipeline_          = nullptr;
    delete hud_srb_;               hud_srb_               = nullptr;
    delete hud_texture_;           hud_texture_           = nullptr;
    delete composite_bindings_;    composite_bindings_    = nullptr;
    delete scene_rp_desc_;         scene_rp_desc_         = nullptr;
    delete scene_rt_;              scene_rt_               = nullptr;
    delete feedback_texture_;      feedback_texture_       = nullptr;
    for (AfterStage& after : after_stage_) {
        delete after.bindings;
        delete after.feedback;
        delete after.ubo;
        after.pass.release();
        after = {};
    }
    scene_comp_.release();
    luma_depth_.release();
    delete stage_pre_;             stage_pre_              = nullptr;
    delete bg_texture_;            bg_texture_             = nullptr;
    delete scene_texture_;         scene_texture_          = nullptr;
    delete pipeline_;              pipeline_               = nullptr;
    delete bindings_;              bindings_               = nullptr;
    delete uniform_buffer_3d_fx_;  uniform_buffer_3d_fx_   = nullptr;
    delete uniform_buffer_;        uniform_buffer_         = nullptr;
    delete sampler_;             sampler_             = nullptr;
}

void PreviewWidget::rebuild_bindings() {
    for (AfterStage& after : after_stage_) {   // they sample texture_b_; recreated on use
        delete after.bindings;
        after.bindings = nullptr;
        delete after.pass.bindings;   // and the depth map
        after.pass.bindings = nullptr;
    }
    delete scene_comp_.bindings;
    scene_comp_.bindings = nullptr;
    delete bindings_;
    bindings_ = rhi_->newShaderResourceBindings();
    bindings_->setBindings({
        QRhiShaderResourceBinding::sampledTexture(
            0, QRhiShaderResourceBinding::FragmentStage, texture_, sampler_),
        QRhiShaderResourceBinding::uniformBuffer(
            1, QRhiShaderResourceBinding::FragmentStage, uniform_buffer_),
        QRhiShaderResourceBinding::sampledTexture(
            2, QRhiShaderResourceBinding::FragmentStage, feedback_texture_, sampler_),
        QRhiShaderResourceBinding::sampledTexture(
            3, QRhiShaderResourceBinding::FragmentStage, texture_b_, sampler_),
        QRhiShaderResourceBinding::sampledTexture(
            4, QRhiShaderResourceBinding::FragmentStage, vor_map_a_, vor_map_sampler_),
        QRhiShaderResourceBinding::sampledTexture(
            5, QRhiShaderResourceBinding::FragmentStage, lut_texture_, sampler_),
        QRhiShaderResourceBinding::sampledTexture(
            6, QRhiShaderResourceBinding::FragmentStage, layer_texture_[0], sampler_),
        QRhiShaderResourceBinding::sampledTexture(
            7, QRhiShaderResourceBinding::FragmentStage, layer_texture_[1], sampler_),
        QRhiShaderResourceBinding::sampledTexture(
            8, QRhiShaderResourceBinding::FragmentStage, depth_texture_, sampler_),
    });
    bindings_->create();
    rebuild_rt_post_bindings();
    rebuild_voronoi_seed_bindings();  // seed compute samples texture_ (recreated on image load)
}

void PreviewWidget::rebuild_rt_post_bindings() {
    if (!rt_post_tex_ || !uniform_buffer_3d_fx_ || !feedback_texture_ || !sampler_) return;
    delete rt_post_effects_bindings_;
    rt_post_effects_bindings_ = rhi_->newShaderResourceBindings();
    rt_post_effects_bindings_->setBindings({
        QRhiShaderResourceBinding::sampledTexture(
            0, QRhiShaderResourceBinding::FragmentStage, rt_post_tex_, sampler_),
        QRhiShaderResourceBinding::uniformBuffer(
            1, QRhiShaderResourceBinding::FragmentStage, uniform_buffer_3d_fx_),
        QRhiShaderResourceBinding::sampledTexture(
            2, QRhiShaderResourceBinding::FragmentStage, feedback_texture_, sampler_),
        // crossfade is forced to 0 in this pass's UBO, so texture_b_ is bound
        // only to satisfy the shader's binding layout (its sample is discarded).
        QRhiShaderResourceBinding::sampledTexture(
            3, QRhiShaderResourceBinding::FragmentStage, texture_b_, sampler_),
        QRhiShaderResourceBinding::sampledTexture(
            4, QRhiShaderResourceBinding::FragmentStage, vor_map_a_, vor_map_sampler_),
        QRhiShaderResourceBinding::sampledTexture(
            5, QRhiShaderResourceBinding::FragmentStage, lut_texture_, sampler_),
        QRhiShaderResourceBinding::sampledTexture(
            6, QRhiShaderResourceBinding::FragmentStage, layer_texture_[0], sampler_),
        QRhiShaderResourceBinding::sampledTexture(
            7, QRhiShaderResourceBinding::FragmentStage, layer_texture_[1], sampler_),
        QRhiShaderResourceBinding::sampledTexture(
            8, QRhiShaderResourceBinding::FragmentStage, depth_texture_, sampler_),
    });
    rt_post_effects_bindings_->create();
}

// ── Voronoi Jump-Flood compute resources ────────────────────────────────────

void PreviewWidget::init_voronoi_resources() {
    using B = QRhiShaderResourceBinding;
    const QSize map_sz(kVorMapDim, kVorMapDim);

    vor_map_a_ = rhi_->newTexture(QRhiTexture::RGBA32F, map_sz, 1,
                                  QRhiTexture::UsedWithLoadStore);
    vor_map_a_->create();
    vor_map_b_ = rhi_->newTexture(QRhiTexture::RGBA32F, map_sz, 1,
                                  QRhiTexture::UsedWithLoadStore);
    vor_map_b_->create();

    // Nearest + clamp: image.frag compares seed ids exactly, so no filtering.
    vor_map_sampler_ = rhi_->newSampler(QRhiSampler::Nearest, QRhiSampler::Nearest,
                                        QRhiSampler::None,
                                        QRhiSampler::ClampToEdge, QRhiSampler::ClampToEdge);
    vor_map_sampler_->create();

    vor_seed_ssbo_ = rhi_->newBuffer(QRhiBuffer::Static, QRhiBuffer::StorageBuffer,
                                     qint64(kVorMaxSeeds) * qint64(sizeof(float) * 4));
    vor_seed_ssbo_->create();

    vor_seed_ubo_ = rhi_->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer,
                                    sizeof(VorSeedUBO));
    vor_seed_ubo_->create();
    for (int k = 0; k < kVorJfaPasses; ++k) {
        vor_jfa_ubo_[k] = rhi_->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer,
                                          sizeof(VorJfaUBO));
        vor_jfa_ubo_[k]->create();
    }

    vor_clear_bindings_ = rhi_->newShaderResourceBindings();
    vor_clear_bindings_->setBindings({
        B::imageStore(0, B::ComputeStage, vor_map_a_, 0),
    });
    vor_clear_bindings_->create();

    rebuild_voronoi_seed_bindings();

    // JFA ping-pong: even pass A→B, odd pass B→A. After kVorJfaPasses (even) the
    // nearest-seed field lands back in vor_map_a_.
    for (int k = 0; k < kVorJfaPasses; ++k) {
        QRhiTexture* src = (k % 2 == 0) ? vor_map_a_ : vor_map_b_;
        QRhiTexture* dst = (k % 2 == 0) ? vor_map_b_ : vor_map_a_;
        vor_jfa_bindings_[k] = rhi_->newShaderResourceBindings();
        vor_jfa_bindings_[k]->setBindings({
            B::imageLoad (0, B::ComputeStage, src, 0),
            B::imageStore(1, B::ComputeStage, dst, 0),
            B::uniformBuffer(2, B::ComputeStage, vor_jfa_ubo_[k]),
        });
        vor_jfa_bindings_[k]->create();
    }

    vor_clear_pipeline_ = rhi_->newComputePipeline();
    vor_clear_pipeline_->setShaderStage({QRhiShaderStage::Compute, load_shader("voronoi_clear.comp.qsb")});
    vor_clear_pipeline_->setShaderResourceBindings(vor_clear_bindings_);
    vor_clear_pipeline_->create();

    vor_seed_pipeline_ = rhi_->newComputePipeline();
    vor_seed_pipeline_->setShaderStage({QRhiShaderStage::Compute, load_shader("voronoi_seed.comp.qsb")});
    vor_seed_pipeline_->setShaderResourceBindings(vor_seed_bindings_);
    vor_seed_pipeline_->create();

    vor_jfa_pipeline_ = rhi_->newComputePipeline();
    vor_jfa_pipeline_->setShaderStage({QRhiShaderStage::Compute, load_shader("voronoi_jfa.comp.qsb")});
    vor_jfa_pipeline_->setShaderResourceBindings(vor_jfa_bindings_[0]);
    vor_jfa_pipeline_->create();

    vor_reseed_ = true;   // first active frame hashes fresh seed positions
}

void PreviewWidget::rebuild_voronoi_seed_bindings() {
    using B = QRhiShaderResourceBinding;
    if (!vor_seed_ubo_ || !vor_seed_ssbo_ || !vor_map_a_ || !texture_ ||
        !feedback_texture_ || !sampler_)
        return;
    delete vor_seed_bindings_;
    vor_seed_bindings_ = rhi_->newShaderResourceBindings();
    vor_seed_bindings_->setBindings({
        B::uniformBuffer  (0, B::ComputeStage, vor_seed_ubo_),
        B::bufferLoadStore(1, B::ComputeStage, vor_seed_ssbo_),
        B::imageStore     (2, B::ComputeStage, vor_map_a_, 0),
        B::sampledTexture (3, B::ComputeStage, texture_, sampler_),        // raw image
        B::sampledTexture (4, B::ComputeStage, feedback_texture_, sampler_), // composite
    });
    vor_seed_bindings_->create();
    if (vor_seed_pipeline_) vor_seed_pipeline_->setShaderResourceBindings(vor_seed_bindings_);
}

void PreviewWidget::run_voronoi_compute(QRhiCommandBuffer* cb) {
    if (ubo_data_.voronoi_intensity <= 0.f || !vor_seed_pipeline_) return;

    // Advances the per-frame noise seed in all render modes (song time while exporting).
    vor_time_ = exporting_ ? float(song_time_) : vor_time_ + 1.f / 60.f;

    const int   mode    = int(ubo_data_.voronoi_mode + 0.5f);
    const float motion  = std::clamp(ubo_data_.voronoi_motion, 0.f, 1.f);
    const float density = std::clamp(ubo_data_.voronoi_density, 0.f, 1.f);
    const int   active  = int(256.f + (6400.f - 256.f) * density + 0.5f);
    const float ar      = std::max(ubo_data_.viewport_ar, 1e-4f);

    VorSeedUBO su{};
    su.p0[0] = float(mode);   su.p0[1] = motion;       su.p0[2] = vor_time_;
    su.p0[3] = vor_reseed_ ? 1.f : 0.f;
    su.p1[0] = float(active); su.p1[1] = ar;
    su.p1[2] = music_value(FX_VORONOI, 0);   // drive
    su.p1[3] = music_value(FX_VORONOI, 1);   // swell
    su.p2[0] = music_value(FX_VORONOI, 2);   // pulse
    su.p2[1] = float(kVorMapDim);

    auto* batch = rhi_->nextResourceUpdateBatch();
    batch->updateDynamicBuffer(vor_seed_ubo_, 0, sizeof(VorSeedUBO), &su);
    for (int k = 0; k < kVorJfaPasses; ++k) {
        VorJfaUBO ju{};
        ju.p[0] = float(kVorMapDim >> (k + 1));   // step: 512,256,...,1
        ju.p[1] = float(kVorMapDim);
        ju.p[2] = ar;
        batch->updateDynamicBuffer(vor_jfa_ubo_[k], 0, sizeof(VorJfaUBO), &ju);
    }

    const int pix_groups = (kVorMapDim + 15) / 16;

    cb->beginComputePass(batch);
    // 1. clear map A to the "no seed" sentinel
    cb->setComputePipeline(vor_clear_pipeline_);
    cb->setShaderResources(vor_clear_bindings_);
    cb->dispatch(pix_groups, pix_groups, 1);
    // 2. integrate + splat seeds into map A
    cb->setComputePipeline(vor_seed_pipeline_);
    cb->setShaderResources(vor_seed_bindings_);
    cb->dispatch(kVorMaxSeeds / 64, 1, 1);
    // 3. Jump-Flood: ping-pong A↔B, ends in A
    cb->setComputePipeline(vor_jfa_pipeline_);
    for (int k = 0; k < kVorJfaPasses; ++k) {
        cb->setShaderResources(vor_jfa_bindings_[k]);
        cb->dispatch(pix_groups, pix_groups, 1);
    }
    cb->endComputePass();

    vor_reseed_ = false;
}

void PreviewWidget::cleanup_voronoi_resources() {
    delete vor_clear_pipeline_;  vor_clear_pipeline_ = nullptr;
    delete vor_seed_pipeline_;   vor_seed_pipeline_  = nullptr;
    delete vor_jfa_pipeline_;    vor_jfa_pipeline_   = nullptr;
    delete vor_clear_bindings_;  vor_clear_bindings_ = nullptr;
    delete vor_seed_bindings_;   vor_seed_bindings_  = nullptr;
    for (int k = 0; k < kVorJfaPasses; ++k) {
        delete vor_jfa_bindings_[k]; vor_jfa_bindings_[k] = nullptr;
        delete vor_jfa_ubo_[k];      vor_jfa_ubo_[k]      = nullptr;
    }
    delete vor_seed_ubo_;   vor_seed_ubo_   = nullptr;
    delete vor_seed_ssbo_;  vor_seed_ssbo_  = nullptr;
    delete vor_map_sampler_; vor_map_sampler_ = nullptr;
    delete vor_map_b_;      vor_map_b_      = nullptr;
    delete vor_map_a_;      vor_map_a_      = nullptr;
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
        QRhiShaderResourceBinding::sampledTexture(
            1, QRhiShaderResourceBinding::FragmentStage, bg_texture_, sampler_),
    });
    composite_bindings_->create();
}

void PreviewWidget::set_hud(const HudSetup& setup) {
    hud_setup_ = setup;
    request_frame();
}

// The HUD pipeline draws a premultiplied picture over the final composite.
void PreviewWidget::rebuild_hud_pipeline() {
    if (!hud_texture_) {
        hud_texture_ = rhi_->newTexture(QRhiTexture::RGBA8, QSize(1, 1), 1);
        hud_texture_->create();
    }
    delete hud_srb_;
    hud_srb_ = rhi_->newShaderResourceBindings();
    hud_srb_->setBindings({QRhiShaderResourceBinding::sampledTexture(
        0, QRhiShaderResourceBinding::FragmentStage, hud_texture_, sampler_)});
    hud_srb_->create();
    delete hud_pipeline_;
    hud_pipeline_ = rhi_->newGraphicsPipeline();
    hud_pipeline_->setShaderStages({
        { QRhiShaderStage::Vertex,   load_shader("image.vert.qsb") },
        { QRhiShaderStage::Fragment, load_shader("hud.frag.qsb") },
    });
    QRhiGraphicsPipeline::TargetBlend blend;
    blend.enable   = true;
    blend.srcColor = QRhiGraphicsPipeline::One;
    blend.dstColor = QRhiGraphicsPipeline::OneMinusSrcAlpha;
    blend.srcAlpha = QRhiGraphicsPipeline::One;
    blend.dstAlpha = QRhiGraphicsPipeline::OneMinusSrcAlpha;
    hud_pipeline_->setTargetBlends({blend});
    hud_pipeline_->setVertexInputLayout({});
    hud_pipeline_->setShaderResourceBindings(hud_srb_);
    hud_pipeline_->setRenderPassDescriptor(renderTarget()->renderPassDescriptor());
    hud_pipeline_->setTopology(QRhiGraphicsPipeline::Triangles);
    hud_pipeline_->setCullMode(QRhiGraphicsPipeline::None);
    hud_pipeline_->create();
}

// Draws the HUD for this frame (if it changed) and returns the upload for the
// final pass; null when there is nothing to upload.
QRhiResourceUpdateBatch* PreviewWidget::prepare_hud(const QRhiViewport& vp) {
    hud_visible_ = false;
    if (!hud_setup_.enabled || !hud_pipeline_) return nullptr;
    const QSize size(std::max(1, int(std::lround(vp.viewport()[2]))),
                     std::max(1, int(std::lround(vp.viewport()[3]))));
    double t = song_time_;
    if (song_running_ && !exporting_)
        t += std::min(double(song_clock_.nsecsElapsed()) * 1e-9, 0.2);
    const bool live = music_is_live();
    HudMusic music;
    for (int b = 0; live && b <= kSpectrumBands; ++b) music.levels[b] = hud_levels_[b];
    music.pulse = live ? music_value(kAudioHud, 0) : 0.f;
    music.count = int(stage_params_.a(kAudioHud, 1).count);
    // The picture's cache key changes whenever the HUD redraws it.
    const QImage& img = hud_.render(size, hud_setup_, stage_params_, music, t);
    hud_visible_ = true;
    if (img.cacheKey() == hud_uploaded_key_ && hud_texture_->pixelSize() == img.size())
        return nullptr;
    if (hud_texture_->pixelSize() != img.size()) {
        delete hud_texture_;
        hud_texture_ = rhi_->newTexture(QRhiTexture::RGBA8, img.size(), 1);
        hud_texture_->create();
        hud_srb_->setBindings({QRhiShaderResourceBinding::sampledTexture(
            0, QRhiShaderResourceBinding::FragmentStage, hud_texture_, sampler_)});
        hud_srb_->create();
    }
    auto* batch = rhi_->nextResourceUpdateBatch();
    batch->uploadTexture(hud_texture_, y_up_in_ndc_ ? img.flipped(Qt::Vertical) : img);
    hud_uploaded_key_ = img.cacheKey();
    return batch;
}

void PreviewWidget::draw_hud(QRhiCommandBuffer* cb, const QRhiViewport& vp) {
    if (!hud_visible_) return;
    cb->setGraphicsPipeline(hud_pipeline_);
    cb->setViewport(vp);
    cb->setShaderResources(hud_srb_);
    cb->draw(6);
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
    if (!scene_3d_cap_ || !sampler_ || !uniform_buffer_3d_fx_ || !feedback_texture_) return;
    delete bindings_3d_fx_;
    bindings_3d_fx_ = rhi_->newShaderResourceBindings();
    bindings_3d_fx_->setBindings({
        QRhiShaderResourceBinding::sampledTexture(
            0, QRhiShaderResourceBinding::FragmentStage, scene_3d_cap_, sampler_),
        QRhiShaderResourceBinding::uniformBuffer(
            1, QRhiShaderResourceBinding::FragmentStage, uniform_buffer_3d_fx_),
        QRhiShaderResourceBinding::sampledTexture(
            2, QRhiShaderResourceBinding::FragmentStage, feedback_texture_, sampler_),
        // crossfade forced to 0 in this pass's UBO; bound for layout only.
        QRhiShaderResourceBinding::sampledTexture(
            3, QRhiShaderResourceBinding::FragmentStage, texture_b_, sampler_),
        QRhiShaderResourceBinding::sampledTexture(
            4, QRhiShaderResourceBinding::FragmentStage, vor_map_a_, vor_map_sampler_),
        QRhiShaderResourceBinding::sampledTexture(
            5, QRhiShaderResourceBinding::FragmentStage, lut_texture_, sampler_),
        QRhiShaderResourceBinding::sampledTexture(
            6, QRhiShaderResourceBinding::FragmentStage, layer_texture_[0], sampler_),
        QRhiShaderResourceBinding::sampledTexture(
            7, QRhiShaderResourceBinding::FragmentStage, layer_texture_[1], sampler_),
        QRhiShaderResourceBinding::sampledTexture(
            8, QRhiShaderResourceBinding::FragmentStage, depth_texture_, sampler_),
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
    ubo_data_.voronoi_intensity      = params.voronoi_intensity;
    ubo_data_.voronoi_feedback       = params.voronoi_feedback;
    ubo_data_.voronoi_density        = params.voronoi_density;
    ubo_data_.voronoi_mode           = params.voronoi_mode;
    ubo_data_.voronoi_edge           = params.voronoi_edge;
    ubo_data_.voronoi_motion         = params.voronoi_motion;
    ubo_data_.invert_intensity       = params.invert_intensity;
    ubo_data_.invert_feedback        = params.invert_feedback;
    ubo_data_.greyscale_intensity    = params.greyscale_intensity;
    ubo_data_.greyscale_feedback     = params.greyscale_feedback;
    ubo_data_.greyscale_contrast     = params.greyscale_contrast;
    ubo_data_.tv_intensity           = params.tv_intensity;
    ubo_data_.tv_feedback            = params.tv_feedback;
    ubo_data_.tv_reactivity          = params.tv_reactivity;
    ubo_data_.tv_hit                 = params.tv_hit;
    ubo_data_.hypno_intensity        = params.hypno_intensity;
    ubo_data_.hypno_feedback         = params.hypno_feedback;
    ubo_data_.hypno_overlay          = params.hypno_overlay;
    ubo_data_.hypno_arms             = params.hypno_arms;
    ubo_data_.hypno_twist            = params.hypno_twist;
    ubo_data_.hypno_phase            = params.hypno_phase;
    ubo_data_.hypno_pulse            = params.hypno_pulse;
    ubo_data_.rings_intensity = params.rings_intensity;
    ubo_data_.rings_feedback = params.rings_feedback;
    ubo_data_.rings_overlay = params.rings_overlay;
    ubo_data_.rings_count = params.rings_count;
    ubo_data_.rings_offset = params.rings_offset;
    ubo_data_.rings_drift = params.rings_drift;
    ubo_data_.rings_phase = params.rings_phase;
    ubo_data_.rings_pulse = params.rings_pulse;
    ubo_data_.rings_seed = params.rings_seed;
    ubo_data_.checker_intensity = params.checker_intensity;
    ubo_data_.checker_feedback = params.checker_feedback;
    ubo_data_.checker_overlay = params.checker_overlay;
    ubo_data_.checker_segments = params.checker_segments;
    ubo_data_.checker_depth = params.checker_depth;
    ubo_data_.checker_twist = params.checker_twist;
    ubo_data_.checker_curve = params.checker_curve;
    ubo_data_.checker_fog = params.checker_fog;
    ubo_data_.checker_phase = params.checker_phase;
    ubo_data_.checker_pulse = params.checker_pulse;
    ubo_data_.melt_intensity = params.melt_intensity;
    ubo_data_.melt_feedback = params.melt_feedback;
    ubo_data_.melt_size = params.melt_size;
    ubo_data_.melt_smear = params.melt_smear;
    ubo_data_.melt_density = params.melt_density;
    ubo_data_.melt_phase = params.melt_phase;
    ubo_data_.bleed_intensity = params.bleed_intensity;
    ubo_data_.bleed_feedback = params.bleed_feedback;
    ubo_data_.bleed_sens = params.bleed_sens;
    ubo_data_.bleed_length = params.bleed_length;
    ubo_data_.bleed_width = params.bleed_width;
    ubo_data_.bleed_ink = params.bleed_ink;
    ubo_data_.bleed_phase = params.bleed_phase;
    request_frame();
    pack_compositing(params);
}

} // namespace kaos::reactor
