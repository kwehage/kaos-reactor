#pragma once

#include "kaos/reactor/audio_analysis.h"
#include "kaos/reactor/automation_lane_widget.h"
#include "kaos/reactor/effect_3d_params.h"
#include "kaos/reactor/effect_params.h"
#include "kaos/reactor/reorderable_effect_list.h"
#include "kaos/reactor/scene_3d.h"

#include <QFutureWatcher>
#include <QMainWindow>
#include <QString>
#include <memory>
#include <vector>

QT_FORWARD_DECLARE_CLASS(QAudioOutput)
QT_FORWARD_DECLARE_CLASS(QButtonGroup)
QT_FORWARD_DECLARE_CLASS(QComboBox)
QT_FORWARD_DECLARE_CLASS(QFrame)
QT_FORWARD_DECLARE_CLASS(QLabel)
QT_FORWARD_DECLARE_CLASS(QListWidget)
QT_FORWARD_DECLARE_CLASS(QMediaPlayer)
QT_FORWARD_DECLARE_CLASS(QProgressDialog)
QT_FORWARD_DECLARE_CLASS(QPushButton)
QT_FORWARD_DECLARE_CLASS(QCheckBox)
QT_FORWARD_DECLARE_CLASS(QSlider)
QT_FORWARD_DECLARE_CLASS(QVideoFrame)
QT_FORWARD_DECLARE_CLASS(QVideoSink)
QT_FORWARD_DECLARE_CLASS(QStackedWidget)
QT_FORWARD_DECLARE_CLASS(QWidget)

namespace kaos::reactor {

class CinematicTargetWidget;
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
    void on_video_frame(const QVideoFrame& frame);
    void toggle_playback();
    void save_project();
    void save_project_as();
    void open_project();

protected:
    void keyPressEvent(QKeyEvent* event) override;

private:
    void build_menu();
    void build_layout();
    void update_time_label(int ms);
    void export_cleanup();
    void do_save_project(const QString& path);
    void do_load_project(const QString& path);
    void load_3d_asset(const QString& path);

    PreviewWidget*  preview_widget_{nullptr};
    WaveformWidget* waveform_widget_{nullptr};

    QMediaPlayer* media_player_{nullptr};
    QAudioOutput* audio_output_{nullptr};

    QLabel*      time_label_{nullptr};
    QPushButton* play_button_{nullptr};

    QComboBox*    render_mode_combo_{nullptr};
    QStackedWidget* panel_stack_{nullptr};

    QComboBox*    export_resolution_combo_{nullptr};
    QButtonGroup* export_fps_group_{nullptr};
    QButtonGroup* export_quality_group_{nullptr};
    QButtonGroup* export_audio_group_{nullptr};
    QFrame*       aspect_display_{nullptr};
    QLabel*       aspect_ratio_label_{nullptr};

    QFutureWatcher<AudioAnalysis>* analysis_watcher_{nullptr};
    QFutureWatcher<Scene3D>*       scene_watcher_{nullptr};
    QListWidget*                   asset_browser_{nullptr};
    AudioAnalysis  analysis_;
    QString        audio_path_;
    QString        image_path_;
    QString        video_path_;
    QString        project_path_;
    EffectParams   effect_params_;
    Effect3DParams effect_3d_params_;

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
    QCheckBox* cinematic_checkbox_{nullptr};
    QCheckBox* cinematic_reverse_checkbox_{nullptr};
    QSlider* cinematic_zoom_slider_{nullptr};
};

} // namespace kaos::reactor
