#pragma once

#include "kaos/reactor/audio_analysis.h"
#include "kaos/reactor/automation_lane_widget.h"
#include "kaos/reactor/color_auto_lane_widget.h"
#include "kaos/reactor/media_timeline_widget.h"
#include "kaos/reactor/effect_3d_params.h"
#include "kaos/reactor/effect_params.h"
#include "kaos/reactor/environment_params.h"
#include "kaos/reactor/depth_pass.h"
#include "kaos/reactor/hud.h"
#include "kaos/reactor/layer_decoder.h"
#include "kaos/reactor/particle_params.h"
#include "kaos/reactor/reorderable_effect_list.h"
#include "kaos/reactor/scene_3d.h"
#include "kaos/reactor/splat_cloud.h"
#include "kaos/reactor/splat_params.h"
#include "kaos/reactor/stained_glass_params.h"

#include <QFutureWatcher>
#include <QJsonObject>
#include <QJsonValue>
#include <QElapsedTimer>
#include <QMainWindow>
#include <QStringList>
#include <QTemporaryDir>
#include <QString>
#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <vector>

QT_FORWARD_DECLARE_CLASS(QAudioOutput)
QT_FORWARD_DECLARE_CLASS(QButtonGroup)
QT_FORWARD_DECLARE_CLASS(QComboBox)
QT_FORWARD_DECLARE_CLASS(QDialog)
QT_FORWARD_DECLARE_CLASS(QDoubleSpinBox)
QT_FORWARD_DECLARE_CLASS(QFrame)
QT_FORWARD_DECLARE_CLASS(QLabel)
QT_FORWARD_DECLARE_CLASS(QLineEdit)
QT_FORWARD_DECLARE_CLASS(QPlainTextEdit)
QT_FORWARD_DECLARE_CLASS(QNetworkAccessManager)
QT_FORWARD_DECLARE_CLASS(QProgressBar)
QT_FORWARD_DECLARE_CLASS(QProgressDialog)
QT_FORWARD_DECLARE_CLASS(QRadioButton)
QT_FORWARD_DECLARE_CLASS(QSpinBox)
QT_FORWARD_DECLARE_CLASS(QListWidget)
QT_FORWARD_DECLARE_CLASS(QListWidgetItem)
QT_FORWARD_DECLARE_CLASS(QMediaPlayer)
QT_FORWARD_DECLARE_CLASS(QProgressDialog)
QT_FORWARD_DECLARE_CLASS(QPushButton)
QT_FORWARD_DECLARE_CLASS(QCheckBox)
QT_FORWARD_DECLARE_CLASS(QColor)
QT_FORWARD_DECLARE_CLASS(QSlider)
QT_FORWARD_DECLARE_CLASS(QTimer)
QT_FORWARD_DECLARE_CLASS(QVideoFrame)
QT_FORWARD_DECLARE_CLASS(QVideoSink)
QT_FORWARD_DECLARE_CLASS(QVBoxLayout)
QT_FORWARD_DECLARE_CLASS(QWidget)

namespace kaos::reactor {

class AudioFile;
class CinematicTargetWidget;
class ImageOffsetWidget;
class PreviewWidget;
class VideoEncoder;
class WaveformWidget;

class App : public QMainWindow {
    Q_OBJECT

public:
    explicit App(QWidget* parent = nullptr);
    ~App() override;

    void load_image(const QString& path);
    void load_audio(const QString& path);
    void load_video(const QString& path);
    // Exports to `path` once the song and any splat scenes have loaded (no dialogs).
    void export_when_ready(const QString& path, bool quit_after);
    void set_raster_shading();
    // Exports turn the 3D camera about its target by this many degrees per second.
    void set_export_orbit(float degrees_per_second) { export_orbit_ = degrees_per_second; }

    enum class ShadingMode { Raster, Raytraced };

private slots:
    void open_audio();
    void open_image();
    void open_video();
    void open_3d_asset();
    void export_video();
    void export_tick();
    void export_do_grab();
    void on_analysis_done();
    void on_scene_loaded();
    void on_splat_loaded();
    void on_video_frame(const QVideoFrame& frame);
    void toggle_playback();
    void save_project();
    void save_project_as();
    void open_project();

protected:
    void keyPressEvent(QKeyEvent* event) override;

private:
    void build_menu();
    // Model Depth (app_depth.cc).
    void build_depth_menu();
    void fetch_depth_model();
    void use_downloaded_depth_model();
    void compute_model_depth();
    // Computes the depth of the clips that have none, with depth_settings_.
    void start_model_depth();
    void choose_onnx_runtime();
    bool model_depth_in_use() const;
    void depth_users_changed();
    void show_model_depth(const QString& media_path, bool is_video, double frame_ms);
    // Shows the depth of the picture on screen: `media_path` (empty: none), at the
    // video frame starting at `frame_ms`.
    void update_model_depth(const QString& media_path, bool is_video, double frame_ms);
    void build_layout();
    void sync_song_time(qint64 pos_ms);
    void update_time_label(int ms);
    void export_cleanup();
    void do_save_project(const QString& path);
    void do_load_project(const QString& path);
public:
    void load_3d_asset(const QString& path);
    void load_project(const QString& path) { do_load_project(path); }
    void save_project_to(const QString& path) { do_save_project(path); }
    PreviewWidget* preview() const { return preview_widget_; }
private:

    // Gaussian splat scenes (.ply / .splat). Loads run one at a time on a worker thread.
    struct SplatAsset {
        QString           path;
        Transform3D       transform{};
        SplatEffectParams fx{};
        bool              visible{true};
    };
    // Captures are usually y-down (COLMAP); turned upright by default.
    static SplatAsset default_splat_asset(const QString& path);
    void load_splat_asset(const SplatAsset& asset);
    void start_next_splat_load();
    void show_splat_settings(int object_id);   // sliders ← the asset's values
    void remove_all_splats();

    PreviewWidget*  preview_widget_{nullptr};
    WaveformWidget* waveform_widget_{nullptr};

    QMediaPlayer* media_player_{nullptr};
    QAudioOutput* audio_output_{nullptr};

    QLabel*      time_label_{nullptr};
    QPushButton* play_button_{nullptr};
    QPushButton* loop_button_{nullptr};

    bool          has_custom_scene_{false};
    int           next_object_id_{1};
    int           selected_object_id_{-1};

    QComboBox*    export_resolution_combo_{nullptr};
    QButtonGroup* export_fps_group_{nullptr};
    QButtonGroup* export_quality_group_{nullptr};
    QButtonGroup* export_audio_group_{nullptr};
    QFrame*       aspect_display_{nullptr};
    QLabel*       aspect_ratio_label_{nullptr};

    // Media staging area (IMAGES / VIDEO panel)
    QListWidget*       media_browser_{nullptr};
    QPushButton*       media_remove_btn_{nullptr};
    ImageOffsetWidget* image_offset_widget_{nullptr};
    QWidget*           image_pos_section_{nullptr};
    // Video-clip-only settings inside image_pos_section_.
    QCheckBox*         clip_audio_cb_{nullptr};
    QPushButton*       add_to_end_btn_{nullptr};
    QDoubleSpinBox*    fade_in_spin_{nullptr};   // s
    QDoubleSpinBox*    fade_out_spin_{nullptr};  // s
    QWidget*           trim_row_{nullptr};
    QSlider*           trim_slider_{nullptr};   // ms
    QDoubleSpinBox*    trim_spin_{nullptr};     // s
    QWidget*           trim_end_row_{nullptr};
    QSlider*           trim_end_slider_{nullptr};
    QDoubleSpinBox*    trim_end_spin_{nullptr};
    QTimer*            edit_settle_timer_{nullptr};  // holds the audio render until edits pause
    std::map<QString, ClipSettings> media_settings_;
    ClipSettings clip_settings(const QString& path) const;
    float media_trim_ms(const QString& path) const { return clip_settings(path).trim_ms; }
    double video_out_ms(const QString& path) const;  // source time where the trimmed video ends
    void  edit_settings(const std::function<void(ClipSettings&)>& edit);  // selected asset
    void  edit_trim(float ms);
    void  edit_trim_end(float ms);
    void  park_at(double ms);                        // move a paused playhead
    double shuffle_base_ms(const QString& path) const;  // random start point past the trim
    void update_clip_settings();  // show/hide per-type settings for the selection

    // Media timeline (clip sequencing lane below the waveform)
    MediaTimelineWidget* media_timeline_{nullptr};
    enum class MediaMode { Gap, Image, Video, Crossfade };
    MediaMode                  media_mode_{MediaMode::Gap};
    std::map<QString, QImage>  media_image_cache_;   // full-res, lazily loaded
    QImage                     last_video_frame_;

    // First-frame extraction for video thumbnails / the pan-zoom preview. A
    // dedicated player decodes one frame per queued path (async), caches it, and
    // updates the matching list icon + pan-zoom box.
    std::map<QString, QImage>  video_first_frame_;
    std::map<QString, qint64>  video_duration_cache_;  // ms, learned when a clip loads
    QMediaPlayer*              thumb_player_{nullptr};
    QVideoSink*                thumb_sink_{nullptr};
    std::vector<QString>       thumb_queue_;
    QString                    thumb_current_;
    bool                       thumb_capturing_{false};
    void request_video_thumb(const QString& path);
    void start_next_thumb();
    void on_video_thumb_ready(const QString& path, const QImage& frame);
    qint64 video_dur_ms(const QString& path) const;  // cached duration or 0
    QString                    active_video_path_;    // source loaded in video_player_
    // The active clip's seek is outstanding (its source is still loading, or
    // shuffle moved the player). Decoded frames are dropped meanwhile so footage
    // ahead of the clip's trim point never shows.
    bool                       video_seek_pending_{false};
    double                     video_sync_offset_ms_{0.0};  // clip start - trim at the last seek
    double                     video_sync_trim_ms_{0.0};
    double                     video_sync_end_ms_{0.0};     // source time to stop at
    int                        video_sync_loop_{0};         // which repeat was last seeked into
    float                      media_display_s_{0.f};       // time last passed to update_media_display
    QString                    media_shown_key_;      // what's currently on the primary texture
                                                      // ("gap" | "img:<p>" | "vid:<p>" | "xf")
    std::map<QString, QVector3D> media_pan_zoom_;     // per-asset (pan_x, pan_y, zoom)
    QString                    pan_zoom_edit_path_;   // asset the ZOOM/PAN widget edits

    QVector3D media_pz(const QString& path) const;

    void   add_media_asset(const QString& path, bool is_video);
    QImage make_media_thumb(const QString& path, bool is_video);
    QImage media_full_image(const QString& path);
    QImage media_still_for_clip(const MediaClip& clip);
    void   update_media_display(float t_seconds, bool exporting);
    void   sync_video_to_clip(const MediaClip& clip, float t_seconds, bool exporting);
    void   show_crossfade(const ActiveMedia& m);
    void   on_video_source_ready();
    void   learn_video_duration(const QString& path, qint64 ms);
    void   show_black();
    void   apply_blend(const ActiveMedia& m, double t_ms);  // crossfade + fades to black
    double playhead_ms() const;   // interpolated between the player's coarse ticks
    QTimer*       fade_timer_{nullptr};  // keeps fades smooth during playback
    QElapsedTimer playhead_tick_;
    qint64        playhead_tick_ms_{0};
    void   on_media_clips_changed();

    // Soundtrack mode: instead of a loaded song, the audio is mixed from the
    // timeline clips that have "Use Clip Audio" on, and the timeline is as long as
    // the clips. The mix is a WAV that stands in for a song everywhere (playback,
    // analysis, export); it is re-rendered whenever the layout stops matching it.
    struct Soundtrack {
        struct Segment {
            QString path;
            double  start_ms, duration_ms, trim_ms, fade_in_ms, fade_out_ms;
        };
        std::vector<Segment> segments;
        double total_ms{0.0};
        bool   matches(const Soundtrack& o) const;
    };
    using DecodedAudio = std::map<QString, std::shared_ptr<const AudioFile>>;
    struct SoundtrackJob {
        Soundtrack    layout;
        DecodedAudio  decoded;  // reused by the next render
        AudioAnalysis analysis;
        QString       wav;
        QStringList   failed;   // sources that could not be decoded
    };
    QFutureWatcher<SoundtrackJob>* soundtrack_watcher_{nullptr};
    QTemporaryDir audio_tmp_;
    QString       audio_play_path_;           // what the player and export use
    bool          soundtrack_mode_{false};
    double        soundtrack_ms_{0.0};        // length the clips' normalized times refer to
    Soundtrack    soundtrack_rendered_;       // what audio_play_path_ contains
    DecodedAudio  soundtrack_decoded_;
    bool          soundtrack_initial_{false}; // next render is the switch from a song
    QString       park_at_end_path_;          // previewing this video's last frame (Trim End)
    bool          soundtrack_rewind_{false};  // next render starts playback at 0
    int           soundtrack_count_{0};
    std::optional<qint64> audio_resume_ms_;   // applied once the new audio has loaded
    bool          audio_resume_play_{false};
    void   set_clip_audio(const QString& path, bool on);
    void   add_to_end(const QString& path, bool is_video);
    MediaClip make_clip(const QString& path, bool is_video);
    void   enter_soundtrack_mode(double timeline_ms);
    void   leave_soundtrack_mode();
    void   refresh_soundtrack();
    void   on_soundtrack_rendered();
    Soundtrack describe_soundtrack(const std::vector<MediaClip>& clips, double total_ms) const;
    void   rescale_automation(double factor);
    void   show_analysis();
    bool   ensure_video_loaded(const QString& path);  // true if the source changed
    void   try_apply_shuffle_seek();  // apply pending random offset once seekable
    float  media_current_t() const;
    void   set_mosh_timing(EffectParams& p, float t_seconds) const;
    int    media_library_count() const;

    // ── Shuffle mode ────────────────────────────────────────────────────────
    // When enabled, the media timeline is bypassed: the preview randomly jumps
    // to a different staged asset (videos start at a random offset) whenever a
    // qualifying hit is detected or a timeout elapses. Both sliders are
    // automatable via the standard auto_3d_entries_ lanes.
    QCheckBox* shuffle_enabled_cb_{nullptr};
    QCheckBox* shuffle_random_cb_{nullptr};
    QSlider*   shuffle_sens_slider_{nullptr};
    QSlider*   shuffle_min_slider_{nullptr};
    QSlider*   shuffle_off_slider_{nullptr};
    QCheckBox* shuffle_sens_auto_cb_{nullptr};
    QCheckBox* shuffle_min_auto_cb_{nullptr};
    QCheckBox* shuffle_off_auto_cb_{nullptr};
    AutomationLaneWidget* shuffle_sens_lane_{nullptr};
    AutomationLaneWidget* shuffle_min_lane_{nullptr};
    AutomationLaneWidget* shuffle_off_lane_{nullptr};

    bool  shuffle_enabled_{false};
    bool  shuffle_random_{true};       // true = random pick; false = sequential (list order)
    float shuffle_sensitivity_{0.5f};  // [0,1] Switch Level threshold (0 = never)
    float shuffle_min_time_{0.5f};     // [0,1] hold/timeout: 1 = hits only, 0 = 0.1s
    float shuffle_offset_amt_{1.0f};   // [0,1] scales the random video start offset (0 = from start)

    int      shuffle_shown_idx_{-1};        // library row currently displayed
    float    shuffle_video_offset_frac_{0.f}; // random start point within a video [0,1)
    bool     shuffle_video_needs_seek_{false}; // pending offset seek once a new clip loads
    float    shuffle_last_change_t_{-1e9f}; // seconds; when the current asset was picked
    float    shuffle_prev_t_{-1e9f};        // last t (seek detection)
    bool     shuffle_prev_hot_{false};     // rising-edge latch for the switch trigger
    unsigned shuffle_rng_{0x9e3779b9u};

    // Speed + glitch. Each row is an automatable [0,1] slider.
    struct ShuffleAutoRow {
        QSlider* slider{nullptr};
        QCheckBox* auto_cb{nullptr};
        AutomationLaneWidget* lane{nullptr};
    };
    enum { kShufSpeedRand, kShufSpeedLink, kShufGlitch, kShufGlitchLen, kShufGlitchLink,
           kShufRowCount };
    ShuffleAutoRow shuffle_rows_[kShufRowCount];
    float shuffle_speed_rand_{0.f};   // [0,1] spread of the random per-clip speed (0 = 1x)
    float shuffle_speed_link_{0.f};   // [0,1] how much music energy drives speed
    float shuffle_glitch_{0.f};       // [0,1] how often out-of-order jumps happen
    float shuffle_glitch_len_{0.3f};  // [0,1] max burst length: 40ms → 1s
    float shuffle_glitch_link_{0.f};  // [0,1] how much music energy gates glitching

    // Content time is integrated (dt * rate) rather than derived from wall time,
    // so speed changes and glitch bursts stay consistent in export and realtime.
    double   shuffle_play_ms_{0.0};          // content ms advanced since the start offset
    float    shuffle_speed_r_{0.f};          // per-pick random in [-1,1]
    float    shuffle_energy_{0.f};           // smoothed rms
    bool     shuffle_glitch_on_{false};
    double   shuffle_glitch_pos_ms_{0.0};    // content position of the current burst
    double   shuffle_glitch_left_ms_{0.0};   // wall ms remaining in the burst
    bool     shuffle_glitch_applied_{false}; // realtime player currently parked on the burst
    double   shuffle_applied_rate_{1.0};

    float    shuffle_rate() const;
    void     shuffle_reset_playhead();

    void     update_shuffle_display(float t_seconds, bool exporting);
    void     shuffle_pick(int n);           // choose the next asset + video offset
    unsigned shuffle_rand();                // xorshift32

    QFutureWatcher<AudioAnalysis>* analysis_watcher_{nullptr};
    QFutureWatcher<Scene3D>*       scene_watcher_{nullptr};
    QFutureWatcher<std::shared_ptr<SplatCloud>>* splat_watcher_{nullptr};
    std::vector<SplatAsset>        splat_queue_;      // waiting to load; front is loading
    std::map<int, SplatAsset>      splat_assets_;     // by object id
    QString                        export_path_override_;
    bool                           quit_after_export_{false};
    float                          export_orbit_{0.f};
    Camera3D                       export_camera_{};
    QWidget*                       mesh_only_detail_{nullptr};  // shading + material
    QWidget*                       splat_detail_{nullptr};
    QSlider*                       splat_sliders_[6]{};
    QListWidget*                   asset_browser_{nullptr};
    QListWidget*                   mesh_list_{nullptr};
    QComboBox*                     mesh_shading_combo_{nullptr};
    std::vector<Material3D>        mesh_materials_;
    std::map<int, std::vector<Material3D>> object_materials_;
    std::map<int, QStringList>             object_mesh_names_;
    AudioAnalysis  analysis_;
    QString        audio_path_;
    QString        image_path_;
    QString        video_path_;
    QString        project_path_;
    EffectParams   effect_params_;
    Effect3DParams effect_3d_params_;

    // 3D panel sub-panels
    QWidget*     asset_detail_{nullptr};
    QWidget*     light_detail_{nullptr};
    QWidget*     ambient_detail_{nullptr};
    QListWidget* light_list_{nullptr};
    // transform / material sliders (reset on scene load)
    QSlider* sl_pos_x_{nullptr};
    QSlider* sl_pos_y_{nullptr};
    QSlider* sl_pos_z_{nullptr};
    QSlider* sl_pitch_{nullptr};
    QSlider* sl_yaw_{nullptr};
    QSlider* sl_roll_{nullptr};
    QSlider* sl_obj_scale_{nullptr};
    QSlider* sl_mat_metallic_{nullptr};
    QSlider* sl_mat_roughness_{nullptr};
    // light sliders (repopulated on light selection)
    QSlider* sl_light_az_{nullptr};
    QSlider* sl_light_el_{nullptr};
    QSlider* sl_light_int_{nullptr};
    QLabel*  light_detail_title_{nullptr};
    // current values for both lights (index 0 = key, 1 = fill)
    Light3D  light_configs_[2]{
        {QVector3D{0.577f, -0.577f, -0.577f}, QVector3D{1.f, 1.f, 1.f}, 3.f},
        {QVector3D{-0.577f, 0.577f, -0.577f}, QVector3D{1.f, 1.f, 1.f}, 1.f}
    };
    // Color swatch buttons (show current color; click to pick)
    QPushButton* mat_color_swatch_{nullptr};
    QPushButton* light_color_swatch_{nullptr};
    QPushButton* ambient_color_swatch_{nullptr};
    // Per-light color automation
    QCheckBox*           light_color_auto_cb_[2]{};
    ColorAutoLaneWidget* light_color_lane_[2]{};

    // Live values for 3D params — updated by sliders or automation, used by push helpers.
    float live_pos_x_{0.f}, live_pos_y_{0.f}, live_pos_z_{0.f};
    float live_pitch_{0.f}, live_yaw_{0.f},   live_roll_{0.f};
    float live_scale_{1.f};
    float live_mat_r_{0.8f}, live_mat_g_{0.8f}, live_mat_b_{0.8f};
    float live_mat_metallic_{0.f}, live_mat_roughness_{0.5f};
    // Ambient light live values
    float live_ambient_r_{1.f}, live_ambient_g_{1.f}, live_ambient_b_{1.f};
    float live_ambient_int_{0.03f};

    // Light live values: [0]=directional 1, [1]=directional 2 (degrees and [0,1] colour/intensity)
    float live_light_az_[2]{135.f,  -135.f};
    float live_light_el_[2]{ 35.f,   -35.f};
    float live_light_r_[2] {  1.f,     1.f};
    float live_light_g_[2] {  1.f,     1.f};
    float live_light_b_[2] {  1.f,     1.f};
    float live_light_int_[2]{ 3.f,     1.f};

    // Per-light scalar automation checkboxes [param_idx 0-2][light_idx 0-1]:
    // 0=azimuth, 1=elevation, 2=intensity. Color is handled separately.
    QCheckBox* light_param_auto_cb_[3][2]{};

    CinematicTargetWidget* cinematic_target_widget_{nullptr};
    bool  cinematic_enabled_{false};
    bool  cinematic_reversed_{false};
    float cinematic_target_x_{0.5f};
    float cinematic_target_y_{0.5f};
    float cinematic_zoom_amount_{0.5f};

    QMediaPlayer* video_player_{nullptr};
    QVideoSink*   video_sink_{nullptr};
    bool          has_video_{false};
    qint64        video_duration_ms_{0};

    std::unique_ptr<VideoEncoder> export_encoder_;
    QProgressDialog* export_progress_{nullptr};
    int              export_frame_{0};
    int              export_total_frames_{0};
    int              export_fps_{0};
    bool             export_was_playing_{false};
    bool             export_waiting_for_frame_{false};
    QString          export_output_path_;

    struct AutomationEntry {
        AutomationLaneWidget* widget;
        float EffectParams::* field;
        QCheckBox*            effect_checkbox;
    };
    std::vector<AutomationEntry> automation_entries_;

    struct Auto3DEntry {
        AutomationLaneWidget*      widget;
        QCheckBox*                 auto_cb;
        std::function<void(float)> apply;
        bool is_mesh{false};  // true = mesh/primitive asset lanes (cleaned up on delete)
        bool is_ptl{false};   // true = particle-specific (cleaned up by build_ptl_body)
    };
    std::vector<Auto3DEntry> auto_3d_entries_;

    struct ColorAutoEntry {
        ColorAutoLaneWidget*               lane;
        QCheckBox*                         auto_cb;
        std::function<void(const QColor&)> apply;
        bool is_ptl{false};   // true = particle-specific, cleaned up by build_ptl_body
        bool is_mesh{false};  // true = mesh/primitive asset lane (cleaned up on delete)
    };
    std::vector<ColorAutoEntry> color_auto_entries_;

    QWidget* lanes_container_{nullptr};
    ReorderableEffectList* warp_list_{nullptr};
    ReorderableEffectList* color_list_{nullptr};

    struct EffectWidgets {
        QCheckBox* enabled_cb{nullptr};
        QSlider* intensity_slider{nullptr};
        QCheckBox* intensity_auto_cb{nullptr};
        AutomationLaneWidget* intensity_lane{nullptr};
        QSlider* feedback_slider{nullptr};
        QCheckBox* feedback_auto_cb{nullptr};
        AutomationLaneWidget* feedback_lane{nullptr};
        QSlider* scale_slider{nullptr};
        QCheckBox* scale_auto_cb{nullptr};
        AutomationLaneWidget* scale_lane{nullptr};
    };
    EffectWidgets effect_widgets_[FX_COUNT]{};
    QSlider* warp_scale_slider_{nullptr};
    QSlider* julia_cx_slider_{nullptr};
    QSlider* julia_cy_slider_{nullptr};
    QSlider*   voronoi_density_slider_{nullptr};
    QComboBox* voronoi_mode_combo_{nullptr};
    StainedGlassSetup glass_setup_{};
    QCheckBox* glass_enabled_cb_{nullptr};
    QCheckBox* shake_enabled_cb_{nullptr};
    QCheckBox* watercolor_enabled_cb_{nullptr};
    QCheckBox* datamosh_enabled_cb_{nullptr};
    QCheckBox* pixel_sort_enabled_cb_{nullptr};
    QComboBox* sort_dir_combo_{nullptr};
    QComboBox* sort_key_combo_{nullptr};
    QComboBox* sort_order_combo_{nullptr};
    QCheckBox* slit_scan_enabled_cb_{nullptr};
    QComboBox* scan_mode_combo_{nullptr};
    QComboBox* scan_order_combo_{nullptr};
    // Depth effects.
    QComboBox*   fog_source_combo_{nullptr};
    QPushButton* fog_color_btn_{nullptr};
    QComboBox*   par_motion_combo_{nullptr};
    QComboBox*   par_source_combo_{nullptr};
    QComboBox*   par_edges_combo_{nullptr};
    QCheckBox*   dof_enabled_cb_{nullptr};
    QComboBox*   dof_source_combo_{nullptr};
    QPushButton* dof_pick_btn_{nullptr};
    // "Compute Model Depth first", shown while its effect wants Model Depth and the
    // picture has none.
    struct DepthNote { QLabel* label; QComboBox* source; int model_index; };
    void add_depth_note(QVBoxLayout* into, QComboBox* combo, int model_index,
                        const char* more = nullptr);
    std::vector<DepthNote> depth_notes_;
    void refresh_depth_notes();
    void set_fog_color(const QColor& c);
    QComboBox* slice_dir_combo_{nullptr};
    QComboBox* mosh_mode_combo_{nullptr};
    QComboBox* mosh_return_combo_{nullptr};   // Snap, then the reveal styles
    QCheckBox* mosh_cuts_cb_{nullptr};
    QComboBox* mosh_length_combo_{nullptr};

    // Masks, per-effect compositing, Gradient Map, LUT, Mask Glow.
    QCheckBox* masks_cb_{nullptr};
    QComboBox* mask_view_combo_{nullptr};
    MediaTimelineWidget*          layer_lane_[kOverlayLayers]{};
    std::unique_ptr<LayerDecoder> layer_decoder_[kOverlayLayers];
    QString                       layer_shown_key_[kOverlayLayers];
    QCheckBox* layers_cb_{nullptr};
    QCheckBox*      hud_cb_{nullptr};
    QComboBox*      hud_source_combo_{nullptr};
    QSpinBox*       hud_seed_spin_{nullptr};
    QPlainTextEdit* hud_text_edit_{nullptr};
    QWidget*        hud_file_row_{nullptr};
    QLabel*         hud_file_label_{nullptr};
    QCheckBox*      hud_marks_cb_{nullptr};
    QCheckBox*      hud_frame_cb_{nullptr};
    QCheckBox*      hud_lines_cb_{nullptr};
    QCheckBox*      hud_readouts_cb_{nullptr};
    HudSetup        hud_setup_;
    DepthSettings                 depth_settings_;
    std::unique_ptr<LayerDecoder> depth_decoder_;
    QString                       depth_shown_;      // the depth file shown now
    QImage                        depth_still_;
    QFutureWatcher<void>*         depth_watcher_{nullptr};
    std::atomic<bool>             depth_cancel_{false};
    // The Model Depth dialog: what runs and how far it is, then a summary.
    QDialog*                      depth_dialog_{nullptr};
    QLabel*                       depth_text_{nullptr};
    QProgressBar*                 depth_bar_{nullptr};
    QPushButton*                  depth_cancel_btn_{nullptr};
    QPushButton*                  depth_close_btn_{nullptr};
    void                          ensure_depth_dialog();
    QNetworkAccessManager*        depth_net_{nullptr};
    QCheckBox* layer_cb_[kOverlayLayers]{};
    QComboBox* layer_blend_combo_[kOverlayLayers]{};
    QComboBox* layer_mask_combo_[kOverlayLayers]{};
    QCheckBox* layer_invert_cb_[kOverlayLayers]{};
    QComboBox* layer_place_combo_[kOverlayLayers]{};
    QComboBox* layer_fit_combo_[kOverlayLayers]{};
    QComboBox* mask_shape_combo_[kMaskCount]{};
    QComboBox* grad_preset_combo_{nullptr};
    QLineEdit* grad_stops_edit_{nullptr};
    QComboBox* grad_source_combo_{nullptr};
    QComboBox* glow_mask_combo_{nullptr};
    QLabel*    lut_label_{nullptr};
    QString    lut_path_;            // the .cube file shown, if the table came from one
    // The table the LUT effect uses, and with a reference picture the full match it
    // came from (Match 100%), the picture, and a small copy of it for the thumbnail.
    std::vector<float> lut_table_;
    int                lut_size_{0};
    std::vector<float> lut_match_full_;
    QString            lut_ref_path_;
    QImage             lut_ref_image_;
    float              lut_match_amount_{1.f};
    QLabel*      lut_ref_thumb_{nullptr};
    QLabel*      lut_preview_{nullptr};
    QSlider*     lut_match_slider_{nullptr};
    QPushButton* lut_rematch_btn_{nullptr};
    QPushButton* lut_save_btn_{nullptr};
    void build_lut_panel(QVBoxLayout* rows_l, QWidget* drop_target);
    // A reference picture (or video: frames across it) to match the media to.
    void set_lut_reference(const QString& path, bool is_video);
    // Builds the table from the reference and the media frame showing now.
    void rematch_lut();
    // Pushes the table (the full match mixed by Match) and redraws the previews.
    void apply_lut_match();
    void clear_lut();
    void save_lut_cube();
    QImage current_media_frame();
    QJsonObject lut_to_json() const;
    void        lut_from_json(const QJsonObject& o);
    struct FxCompWidgets {
        QComboBox* mask{nullptr};
        QCheckBox* invert{nullptr};
        QComboBox* blend{nullptr};   // none for warps
        QSlider*   opacity{nullptr};
    };
    FxCompWidgets fx_comp_widgets_[kCompRows]{};   // by CompRow
    void add_comp_row(QVBoxLayout* into, QCheckBox* header, int row, bool warp,
                      const char* slider_style);
    void comp_to_json(int row, QJsonObject& o) const;
    void comp_from_json(int row, const QJsonObject& o);
    static const char* const kStageSetupKeys[kStageCount];
    void load_lut(const QString& path);
    // Overlay layers: their lanes, what each shows at a time, and the per-frame
    // state (fade, spin) that goes with the effect parameters.
    void update_layers(float t_seconds);
    // A layer draws, and its lane shows, when both Layers and its own checkbox are on.
    void sync_layer_enables();
    void set_layer_state(EffectParams& p, float t_seconds) const;
    // The clip of overlay `layer` showing at `t_seconds` (-1 for none), and how far
    // into it that is.
    int  layer_clip_at(int layer, float t_seconds, double* local_ms) const;
    void set_effect_phases(EffectParams& p, float t_seconds) const;
    static QString     DefaultHudText();
    // Reads `path` as the HUD's text file (UTF-8, or Latin-1 when it is not valid
    // UTF-8). Returns false, with the reason in the status bar, when it cannot.
    bool               load_hud_text_file(const QString& path);
    static QStringList BlendModeNames();
    static QStringList GradientPresetNames();
    static QString     GradientPresetStops(int preset);   // empty for Custom
    static void        ParseGradientStops(const QString& text, EffectParams& p);
    QCheckBox* mosh_bar_cb_{nullptr};
    int        shuffle_cut_count_{0};   // shuffle jumps so far: each is a cut for Datamosh
    QComboBox* glass_type_combo_{nullptr};
    QComboBox* glass_detail_combo_{nullptr};
    std::function<void()> glass_sync_colors_;   // repaints the swatches and pushes the setup
    QSlider*   voronoi_edge_slider_{nullptr};
    QSlider*   voronoi_motion_slider_{nullptr};
    QSlider*   greyscale_contrast_slider_{nullptr};
    // Automatable extra parameters of the Bad TV / Hypnosis / Hypno Rings panels.
    // Saved as root[group][key] (+ key_auto, key_points); lanes map [0,1] → [lo,hi].
    struct FxExtra {
        QString               group, key;
        QSlider*              slider;
        QCheckBox*            auto_cb;
        AutomationLaneWidget* lane;
        int                   def;
    };
    std::vector<FxExtra> fx_extras_;

    // Spin = ∫ speed(t) · music_rate(t) dt as a per-analysis-frame prefix sum, so
    // the phase is a pure function of t (scrub/realtime/export agree) and an
    // automated speed changes pace smoothly instead of jumping the pattern.
    struct SpinCache {
        QSlider*                  speed_slider{nullptr};
        QCheckBox*                speed_auto{nullptr};
        AutomationLaneWidget*     speed_lane{nullptr};
        std::vector<float>        cum;
        size_t                    n{0};
        float                     dur{-1.f};
        bool                      auto_on{false};
        int                       slider_v{0};
        std::vector<ControlPoint> pts;
    };
    mutable SpinCache          hypno_spin_, rings_spin_, checker_spin_, melt_spin_, bleed_spin_;
    mutable SpinCache          par_spin_;   // Depth Parallax: the camera move
    mutable SpinCache          grad_spin_, mask_spin_[kMaskCount], layer_spin_[kOverlayLayers];
    mutable std::vector<float> spin_base_;   // music_rate per analysis frame
    mutable float              spin_base_dur_{-1.f};
    mutable AudioPick          spin_picks_[2]{};   // the Spin picks spin_base_ was made with
    float spin_at(float t_seconds, SpinCache& c) const;  // turns, unwrapped
    QCheckBox* cinematic_checkbox_{nullptr};
    QCheckBox* cinematic_reverse_checkbox_{nullptr};
    QSlider* cinematic_zoom_slider_{nullptr};

    // Particle effects (multi-instance; pushed to preview_widget_ on any change)
    static constexpr int kMaxParticleEffects = 10;
    std::vector<ParticleParams> particle_effects_;
    int  particle_selected_idx_{-1};

    // Per-particle automation, kept in lockstep with particle_effects_ so it
    // survives selection changes (the lane widgets are rebuilt each selection).
    // Keyed by the row's label; value = { auto enabled, control points }.
    struct ParticleAutomation {
        std::map<QString, std::pair<bool, std::vector<ControlPoint>>>  scalar;
        std::map<QString, std::pair<bool, std::vector<ColorKeyframe>>> color;
    };
    std::vector<ParticleAutomation> particle_automation_;
    QListWidgetItem* add_particle_entry(const ParticleParams& pp);  // state + list item
    // Evaluates stored particle automation at pos_t and applies it to every
    // particle effect (independent of which one is selected).
    void apply_particle_automation(float pos_t);

    // Per-effect settings panel (rebuilt on selection change)
    QWidget*     ptl_detail_{nullptr};
    QWidget*     ptl_body_{nullptr};

    // Global particle controls (live in 3D ASSETS section)
    QComboBox*   particle_budget_combo_{nullptr};
    QPushButton* load_ptl_btn_{nullptr};
    QPushButton* load_prim_btn_{nullptr};
    QPushButton* load_env_btn_{nullptr};

    // Environment panel (collapsible, shown below 3D ASSETS when env is active)
    QWidget*     env_detail_{nullptr};
    EnvironmentParams env_params_{};
    bool          env_active_{false};
    // Push env_params_ into the environment panel's controls (after a project load).
    std::vector<std::function<void()>> env_sync_;
    // Adds the Environment entry to the asset list (Load Environment...).
    void add_environment_entry();

    // ── Project file: the 3D scene (app_scene.cc) ──
    // Meshes and primitives: what a project keeps of each, by object id. The panel's
    // transform, shading and material controls show the selected one.
    struct MeshAsset {
        QString     path;            // the model file; empty for a primitive
        int         primitive{-1};   // 0 sphere, 1 cube; -1 for a model file
        Transform3D transform{};
        bool        flat{false};
        bool        visible{true};
        std::vector<Material3D> materials;   // one per mesh of the object
        bool        discard{false};  // loading when the project was replaced: not added
    };
    std::map<int, MeshAsset> mesh_assets_;
    // Model files waiting to load, one at a time; the front one is loading. Each
    // carries the settings to apply once it has loaded (a project's, or defaults).
    std::vector<MeshAsset> mesh_queue_;
    void start_next_mesh_load();
    // Adds a primitive (0 sphere, 1 cube) and returns its object id.
    int  add_primitive(int type);
    // Applies `saved` to the object `object_id` (transform, shading, materials,
    // visibility) and shows it in the panel.
    void apply_mesh_asset(int object_id, const MeshAsset& saved);
    void show_mesh_settings(int object_id);   // the panel's controls ← the object
    void remove_all_meshes();
    // Shows or hides an asset list entry as its eye button does.
    void set_asset_visible(QListWidgetItem* item, bool visible);
    // Recomputes both directional lights and the ambient light from the live values.
    void apply_lights();
    QJsonObject scene_to_json() const;
    void        scene_from_json(const QJsonObject& o, const QString& project_path);
    // 3D EFFECTS sliders by their lane label.
    std::vector<std::pair<QString, QSlider*>> fx3d_sliders_;
    QSlider* sl_ambient_int_{nullptr};
    QSlider* fov_slider_{nullptr};
    // The number field beside each slider of add_auto_row, written with the slider's
    // value. set_slider_quietly sets a slider without its handlers but with its field.
    std::map<QSlider*, std::function<void(int)>> slider_text_;
    void set_slider_quietly(QSlider* slider, int value);
    QSlider* frustum_slider_{nullptr};

    void build_ptl_body(int idx);

    // ── Audio bands and the audio inputs of every effect (app_audio.cc) ──
    // The input rows of `row` (kAudioRoles) into `rows`: Source | Signal | Amount each.
    // `pick` gives the pick to edit (default: effect_params_.audio_picks[row][slot]),
    // `changed` runs after an edit; inputs registered (pick unset) are reset and loaded
    // with the project.
    // The audio pickers of `row`; with `only_slots`, only those (in that order) and no header.
    void add_audio_inputs(QVBoxLayout* rows, int row,
                          std::function<AudioPick*(int slot)> pick = {},
                          std::function<void()> changed = {}, std::vector<int> only_slots = {});
    void sync_audio_inputs();                   // widgets from effect_params_.audio_picks
    void build_audio_bands_section(QVBoxLayout* bl);
    void sync_audio_bands();                    // widgets from band_settings_
    void reanalyze_audio();                     // after the bands changed
    void on_reanalysis_done();
    QJsonObject audio_to_json() const;          // band settings and picks
    void        audio_from_json(const QJsonObject& o);   // missing keys: defaults
    static QJsonObject PickToJson(const AudioPick& p);
    static AudioPick   PickFromJson(const QJsonValue& v, const AudioPick& fallback);
    struct AudioInputUi {
        int        row, slot;
        QComboBox* source;
        QComboBox* signal;
        QSlider*   amount;   // nullptr for triggers
    };
    std::vector<AudioInputUi> audio_input_uis_;
    AudioBandSettings         band_settings_;
    struct BandUi {
        QSpinBox*       edges[kSpectrumBands + 1]{};
        QSpinBox*       gap[kAudioSourceCount]{};
        QSpinBox*       sensitivity[kAudioSourceCount]{};
    } band_ui_;
    QTimer*                        band_timer_{nullptr};      // re-analysis after edits settle
    QFutureWatcher<AudioAnalysis>* band_watcher_{nullptr};
    bool                           band_pending_{false};      // edited again while analysing
    void push_particle_effects();
    void apply_shading();
    void show_preferences();
    // A 72 px row label: 11 px text, or 10 px when that would not fit, wrapped onto two
    // lines when even that is too wide.
    static void FitRowLabel(QLabel* label);
    void build_preferences();
    QDialog*      prefs_dialog_{nullptr};
    QRadioButton* prefs_raster_rb_{nullptr};
    QRadioButton* prefs_rt_rb_{nullptr};
    QLabel*       prefs_project_label_{nullptr};

    ShadingMode shading_mode_{ShadingMode::Raytraced};
    bool        world_view_active_{false};

    // Creates an item widget with type-icon + name + eye-toggle button.
    // Stores visibility in item->data(Qt::UserRole+2); calls on_toggle(bool) on change.
    QWidget* make_asset_eye_item(const QString& icon_txt, const QString& icon_style,
                                 const QString& name_txt, QListWidgetItem* item,
                                 std::function<void(bool)> on_toggle);
};

} // namespace kaos::reactor
