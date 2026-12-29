#include "kaos/reactor/app.h"

#include "kaos/reactor/cinematic_target_widget.h"
#include "kaos/reactor/image_offset_widget.h"
#include "kaos/reactor/audio_analyzer.h"
#include "kaos/reactor/audio_bands.h"
#include "kaos/reactor/audio_file.h"
#include "kaos/reactor/audio_frame_data.h"
#include "kaos/reactor/preview_widget.h"
#include "kaos/reactor/scene_loader.h"
#include "kaos/reactor/video_encoder.h"
#include "kaos/reactor/waveform_widget.h"

#include <QAction>
#include <QKeyEvent>
#include <QAudioOutput>
#include <QApplication>
#include <QButtonGroup>
#include <QComboBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFontMetrics>
#include <QFrame>
#include <QMessageBox>
#include <QProgressDialog>
#include <QRadioButton>
#include <QStandardItem>
#include <QStandardItemModel>
#include <QMediaPlayer>
#include <QCheckBox>
#include <QFileDialog>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QImage>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QScrollArea>
#include <QShortcut>
#include <QSpinBox>
#include <QSlider>
#include <QSplitter>
#include <QTimer>
#include <QTabWidget>
#include <QToolBar>
#include <QStatusBar>
#include <QColor>
#include <QVBoxLayout>
#include <QVideoFrame>
#include <QVideoSink>
#include <QtConcurrent/QtConcurrent>

#include <QDrag>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QMimeData>

#include <QFile>
#include <QFileInfo>
#include <QStringDecoder>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <QColorDialog>
#include <QDialog>
#include <QDialogButtonBox>
#include <QGroupBox>
#include <QLineEdit>

#include <algorithm>
#include <array>
#include <string_view>
#include <cmath>
#include <numeric>

namespace {
// Item type tags stored in Qt::UserRole on QListWidgetItem entries in asset_browser_.
constexpr int kAssetMesh        = 0;   // loaded .gltf/.glb/.obj
constexpr int kAssetPrim        = 1;   // built-in primitive (sphere)
constexpr int kAssetParticle    = 2;   // particle effect instance
constexpr int kAssetEnvironment = 3;   // sky / cloud / floor environment
constexpr int kAssetSplat       = 4;   // Gaussian splat scene (.ply / .splat)

constexpr std::array<const char*, 29> kParticleModeNames = {
    "Dust", "Lorenz", "Plasma", "Gravity Wells",
    "Rössler", "Aizawa", "Thomas", "Halvorsen", "Dadras", "Chen-Lee",
    "Wave Surface", "Magnetic Dipole", "Nebula", "Cloud/Fog",
    "Fire", "Smoke", "Rain", "Snow", "Lightning", "Plasma Arc",
    "Wormhole", "Black Hole", "Ice Plumes", "Galaxy", "Aurora",
    "Electron", "Solar Plasma", "Liquid", "Branches"
};
} // namespace

// Container that constrains a single child widget to a fixed aspect ratio,
// centering it and leaving black bars when the container's own AR differs.
class AspectContainer : public QWidget {
public:
    AspectContainer(QWidget* child, float ar, QWidget* parent = nullptr)
        : QWidget(parent), child_(child), ar_(ar) {
        child_->setParent(this);
        // The container owns the minimum size; the child must be free to shrink
        // to any aspect ratio. Otherwise setGeometry() below is clamped by the
        // child's own minimum and the render target keeps the container's
        // aspect ratio, stretching the image instead of letterboxing it.
        child_->setMinimumSize(0, 0);
        QPalette pal = palette();
        pal.setColor(QPalette::Window, Qt::black);
        setPalette(pal);
        setAutoFillBackground(true);
    }
    void set_ar(float ar) { ar_ = ar; relayout(); }
protected:
    void resizeEvent(QResizeEvent*) override { relayout(); }
private:
    void relayout() {
        if (ar_ <= 0.f || !child_) return;
        const float cw = float(width()), ch = float(height());
        float fw, fh;
        if (cw / ch > ar_) { fh = ch; fw = fh * ar_; }
        else                { fw = cw; fh = fw / ar_; }
        child_->setGeometry(int((cw - fw) * .5f), int((ch - fh) * .5f),
                            int(fw), int(fh));
    }
    QWidget* child_;
    float    ar_;
};

// Event filter that accepts image/video drops on any widget.
class MediaDropFilter : public QObject {
public:
    using Handler = std::function<void(const QString&)>;

    MediaDropFilter(QObject* parent, Handler handler)
        : QObject(parent), handler_(std::move(handler)) {}

    bool eventFilter(QObject* /*obj*/, QEvent* event) override {
        if (event->type() == QEvent::DragEnter
                || event->type() == QEvent::DragMove) {
            auto* e = static_cast<QDragMoveEvent*>(event);
            if (e->mimeData()->hasUrls()) {
                e->acceptProposedAction();
                return true;
            }
        } else if (event->type() == QEvent::Drop) {
            auto* e = static_cast<QDropEvent*>(event);
            if (e->mimeData()->hasUrls()) {
                for (const auto& url : e->mimeData()->urls()) {
                    if (!url.isLocalFile()) continue;
                    handler_(url.toLocalFile());
                    break;
                }
                e->acceptProposedAction();
                return true;
            }
        }
        return false;
    }

private:
    Handler handler_;
};

// QListWidget for the staging box that supplies a kMediaMimeType payload when
// its items are dragged out (into the media timeline lane).
class MediaBrowser : public QListWidget {
public:
    using QListWidget::QListWidget;

protected:
    QStringList mimeTypes() const override {
        return {QString::fromLatin1(kaos::reactor::kMediaMimeType)};
    }
    QMimeData* mimeData(const QList<QListWidgetItem*>& items) const override {
        if (items.isEmpty()) return nullptr;
        const QListWidgetItem* it = items.first();
        const QString path = it->data(Qt::UserRole).toString();
        const bool is_video = it->data(Qt::UserRole + 1).toBool();
        auto* md = new QMimeData();
        md->setData(QString::fromLatin1(kaos::reactor::kMediaMimeType),
                    (path + "\n" + (is_video ? "1" : "0")).toUtf8());
        return md;
    }

    // We manage the drag ourselves and always report Copy, so Qt never
    // auto-removes the source row. Internal reordering is done in dropEvent;
    // dragging out to the timeline just copies the mime (the row stays put).
    void startDrag(Qt::DropActions /*supported*/) override {
        QListWidgetItem* it = currentItem();
        if (!it) return;
        auto* drag = new QDrag(this);
        drag->setMimeData(mimeData({it}));
        drag->exec(Qt::CopyAction);
    }

    // Internal drop = reorder the dragged row to the cursor position. External
    // (file-url) drops are handled by the installed MediaDropFilter and never
    // reach here (their mime carries URLs, not our reorder drag).
    void dropEvent(QDropEvent* e) override {
        if (e->source() != this) { e->ignore(); return; }
        const int from = currentRow();
        if (from < 0) { e->ignore(); return; }
        QListWidgetItem* tgt = itemAt(e->position().toPoint());
        int to = tgt ? row(tgt) : count();
        QListWidgetItem* dragged = takeItem(from);
        if (from < to) --to;            // account for the removal shift
        insertItem(to, dragged);
        setCurrentItem(dragged);
        e->setDropAction(Qt::MoveAction);
        e->accept();
    }
};

namespace kaos::reactor {


App::~App() = default;

// How far before a clip's end to park to show its last frame.
static constexpr double kLastFrameMs = 40.0;

App::App(QWidget* parent) : QMainWindow(parent) {
    setWindowTitle("kaos::reactor");
    setMinimumSize(1280, 720);

    analysis_watcher_ = new QFutureWatcher<AudioAnalysis>(this);
    connect(analysis_watcher_, &QFutureWatcher<AudioAnalysis>::finished,
            this, &App::on_analysis_done);

    scene_watcher_ = new QFutureWatcher<Scene3D>(this);
    connect(scene_watcher_, &QFutureWatcher<Scene3D>::finished,
            this, &App::on_scene_loaded);

    splat_watcher_ = new QFutureWatcher<std::shared_ptr<SplatCloud>>(this);
    connect(splat_watcher_, &QFutureWatcher<std::shared_ptr<SplatCloud>>::finished,
            this, &App::on_splat_loaded);

    soundtrack_watcher_ = new QFutureWatcher<SoundtrackJob>(this);
    connect(soundtrack_watcher_, &QFutureWatcher<SoundtrackJob>::finished,
            this, &App::on_soundtrack_rendered);

    media_player_ = new QMediaPlayer(this);
    audio_output_ = new QAudioOutput(this);
    media_player_->setAudioOutput(audio_output_);
    connect(media_player_, &QMediaPlayer::playbackStateChanged, this,
            [this](QMediaPlayer::PlaybackState state) {
                play_button_->setText(
                    state == QMediaPlayer::PlayingState ? "⏸" : "▶");
            });

    connect(media_player_, &QMediaPlayer::mediaStatusChanged, this,
            [this](QMediaPlayer::MediaStatus) {
                // Switching source also reports "loaded" for the outgoing file, so
                // run queued and go by the status at that point, not the argument.
                const QMediaPlayer::MediaStatus s = media_player_->mediaStatus();
                if (!audio_resume_ms_ || (s != QMediaPlayer::LoadedMedia &&
                                          s != QMediaPlayer::BufferedMedia))
                    return;
                const qint64 pos = *audio_resume_ms_;
                audio_resume_ms_.reset();
                video_seek_pending_ = true;
                media_player_->setPosition(pos);
                if (audio_resume_play_) media_player_->play();
                update_time_label(static_cast<int>(pos));
            }, Qt::QueuedConnection);

    // Not setLoops(): changing that during playback only applies from the next play().
    connect(media_player_, &QMediaPlayer::mediaStatusChanged, this,
            [this](QMediaPlayer::MediaStatus s) {
                if (s != QMediaPlayer::EndOfMedia || !loop_button_->isChecked() ||
                    export_encoder_ || audio_resume_ms_)
                    return;
                media_player_->setPosition(0);
                media_player_->play();
            });

    video_player_ = new QMediaPlayer(this);
    video_sink_ = new QVideoSink(this);
    video_player_->setVideoSink(video_sink_);
    connect(video_sink_, &QVideoSink::videoFrameChanged, this, &App::on_video_frame);
    connect(video_player_, &QMediaPlayer::durationChanged, this, [this](qint64 d) {
        video_duration_ms_ = d;
        learn_video_duration(active_video_path_, d);
        try_apply_shuffle_seek();
    });
    // A newly-loaded clip isn't seekable immediately and its duration may arrive
    // in stages; apply the random start-offset seek once it's actually seekable
    // with a final duration (otherwise setPosition is dropped and it plays from 0).
    connect(video_player_, &QMediaPlayer::seekableChanged, this,
            [this](bool) { try_apply_shuffle_seek(); });
    connect(video_player_, &QMediaPlayer::mediaStatusChanged, this,
            [this](QMediaPlayer::MediaStatus) {
                try_apply_shuffle_seek();
                on_video_source_ready();
            });

    // Off-screen player that decodes a single frame for video thumbnails and the
    // pan-zoom preview (no audio output → silent).
    thumb_player_ = new QMediaPlayer(this);
    thumb_sink_   = new QVideoSink(this);
    thumb_player_->setVideoSink(thumb_sink_);
    // Learn (and cache) each video's duration while its thumbnail loads, so the
    // shuffle start-offset can be computed from a known length up front.
    connect(thumb_player_, &QMediaPlayer::durationChanged, this, [this](qint64 d) {
        learn_video_duration(thumb_current_, d);
    });
    connect(thumb_player_, &QMediaPlayer::mediaStatusChanged, this,
            [this](QMediaPlayer::MediaStatus s) {
                if ((s == QMediaPlayer::LoadedMedia || s == QMediaPlayer::BufferedMedia)
                        && !thumb_current_.isEmpty() && !thumb_capturing_) {
                    thumb_capturing_ = true;
                    thumb_player_->setPosition(0);
                    thumb_player_->play();  // first decoded frame captured below
                }
            });
    connect(thumb_sink_, &QVideoSink::videoFrameChanged, this,
            [this](const QVideoFrame& f) {
                if (!thumb_capturing_) return;
                QImage img = f.toImage();
                if (img.isNull()) return;  // wait for a real frame
                thumb_capturing_ = false;
                const QString path = thumb_current_;
                thumb_player_->stop();
                thumb_current_.clear();
                on_video_thumb_ready(path, img.convertToFormat(QImage::Format_RGBA8888));
                start_next_thumb();
            });

    build_menu();
    build_layout();

    fade_timer_ = new QTimer(this);
    fade_timer_->setInterval(16);
    connect(fade_timer_, &QTimer::timeout, this, [this]() {
        if (shuffle_enabled_ || export_encoder_ || analysis_.duration <= 0.f) return;
        const double ms = playhead_ms();
        apply_blend(media_timeline_->media_at(float(ms / (analysis_.duration * 1000.0))), ms);
    });
    connect(media_player_, &QMediaPlayer::playbackStateChanged, this,
            [this](QMediaPlayer::PlaybackState s) {
                if (s == QMediaPlayer::PlayingState) fade_timer_->start();
                else                                 fade_timer_->stop();
                sync_song_time(media_player_->position());
            });

    {
        std::vector<int> order(std::begin(kDefaultWarpOrder), std::end(kDefaultWarpOrder));
        order.insert(order.end(), std::begin(kDefaultColorOrder), std::end(kDefaultColorOrder));
        preview_widget_->set_effect_order(order);
    }

    time_label_ = new QLabel("0:00 / 0:00");
    time_label_->setStyleSheet("color: #666; font-size: 11px; padding-right: 4px;");
    connect(media_player_, &QMediaPlayer::positionChanged, this, [this](qint64 pos_ms) {
        // Looping back (or replaying) leaves the clip's video running where it was.
        if (pos_ms < playhead_tick_ms_ - 250) video_seek_pending_ = true;
        playhead_tick_ms_ = pos_ms;
        playhead_tick_.start();
        sync_song_time(pos_ms);
        update_time_label(static_cast<int>(pos_ms));
    });

    statusBar()->setStyleSheet("QStatusBar { border: none; }");
    statusBar()->addPermanentWidget(time_label_);
    statusBar()->showMessage("Ready");
}

void App::sync_song_time(qint64 pos_ms) {
    if (export_encoder_) return;
    preview_widget_->set_song_time(double(pos_ms) / 1000.0,
        media_player_->playbackState() == QMediaPlayer::PlayingState);
}

void App::apply_shading() {
    using RM = PreviewWidget::RenderMode;
    // World view keeps rasterization — the frustum wireframe overlay is rasterized.
    if (!world_view_active_ && shading_mode_ == ShadingMode::Raytraced)
        preview_widget_->set_render_mode(RM::kRaytraced);
    else
        preview_widget_->set_render_mode(RM::k3D);
}

// Edit > Preferences: Graphics (the application's shading), and Audio Bands (settings
// of the open project, applied as they are edited). The dialog is built once, with the
// panels, since the band settings live in it.
// The Mask / Invert and Blend / Opacity rows of compositing row `row` (CompRow): the
// same for every effect, the stage effects and the 3D scene. Shown while `header` is
// checked (always, without one). Warps have no blend mode.
void App::add_comp_row(QVBoxLayout* into, QCheckBox* header, int row, bool warp,
                       const char* slider_style) {
    auto* w = new QWidget();
    w->setVisible(!header || header->isChecked());
    auto* l = new QVBoxLayout(w);
    l->setContentsMargins(8, 0, 4, 4);
    l->setSpacing(4);
    auto* line = new QHBoxLayout();
    auto* label = new QLabel("Mask");
    label->setFixedWidth(72);
    label->setStyleSheet("color: #aaa; font-size: 11px;");
    auto* mask = new QComboBox();
    mask->addItems({"None", "Mask 1", "Mask 2", "Mask 3"});
    mask->setStyleSheet("QComboBox { color:#ccc; font-size:11px; }");
    mask->setToolTip("Applies the effect only inside this mask (see Masks). A Model Depth "
                     "mask applies it by depth, e.g. only to the background.");
    auto* invert = new QCheckBox("Invert");
    invert->setStyleSheet("QCheckBox { color: #aaa; font-size: 11px; }");
    invert->setToolTip("Applies the effect outside the mask instead.");
    line->addWidget(label);
    line->addWidget(mask, 1);
    line->addWidget(invert);
    l->addLayout(line);
    QComboBox* blend = nullptr;
    auto* line2 = new QHBoxLayout();
    auto* bl = new QLabel(warp ? "Opacity" : "Blend");
    bl->setFixedWidth(72);
    bl->setStyleSheet("color: #aaa; font-size: 11px;");
    line2->addWidget(bl);
    if (!warp) {
        blend = new QComboBox();
        blend->addItems(BlendModeNames());
        blend->setStyleSheet("QComboBox { color:#ccc; font-size:11px; }");
        blend->setToolTip("How the effect's result is blended over the picture before it.");
        line2->addWidget(blend, 1);
    }
    auto* opacity = new QSlider(Qt::Horizontal);
    opacity->setRange(0, 100);
    opacity->setValue(100);
    opacity->setStyleSheet(slider_style);
    opacity->setToolTip("Opacity of the effect.");
    line2->addWidget(opacity, 1);
    l->addLayout(line2);
    into->addWidget(w);
    if (header) connect(header, &QCheckBox::toggled, w, &QWidget::setVisible);
    fx_comp_widgets_[row] = {mask, invert, blend, opacity};
    connect(mask, &QComboBox::currentIndexChanged, this, [this, row](int i) {
        effect_params_.fx_mask[row] = float(i);
        update_time_label(static_cast<int>(media_player_->position()));
    });
    connect(invert, &QCheckBox::toggled, this, [this, row](bool on) {
        effect_params_.fx_mask_invert[row] = on ? 1.f : 0.f;
        update_time_label(static_cast<int>(media_player_->position()));
    });
    if (blend)
        connect(blend, &QComboBox::currentIndexChanged, this, [this, row](int i) {
            effect_params_.fx_blend[row] = float(i);
            update_time_label(static_cast<int>(media_player_->position()));
        });
    connect(opacity, &QSlider::valueChanged, this, [this, row](int v) {
        effect_params_.fx_opacity[row] = 1.f - v / 100.f;
        update_time_label(static_cast<int>(media_player_->position()));
    });
}

// "Compute Model Depth first", shown under `combo` while it is at `model_index` (an
// option that reads the Model Depth map) and the picture has none.
void App::add_depth_note(QVBoxLayout* into, QComboBox* combo, int model_index, const char* more) {
    auto* note = new QLabel(QString("Compute Model Depth first (Depth > Compute Model Depth)%1")
                                .arg(more ? QString(", ") + more : QString(".")));
    note->setWordWrap(true);
    note->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    note->setStyleSheet("color: #d9a441; font-size: 10px; padding-left: 2px;");
    into->addWidget(note);
    depth_notes_.push_back({note, combo, model_index});
    connect(combo, &QComboBox::currentIndexChanged, this, [this](int) { depth_users_changed(); });
}

// The project section of each stage effect, in kStageEffects order.
const char* const App::kStageSetupKeys[kStageCount] = {
    "watercolor_setup", "datamosh_setup", "pixel_sort_setup", "slit_scan_setup",
    "stained_glass_setup", "amp_shake_setup", "depth_of_field_setup",
};

void App::comp_to_json(int row, QJsonObject& o) const {
    const FxCompWidgets& c = fx_comp_widgets_[row];
    if (!c.mask) return;
    o["mask"]        = c.mask->currentIndex();
    o["mask_invert"] = c.invert->isChecked();
    if (c.blend) o["blend"] = c.blend->currentIndex();
    o["opacity"]     = c.opacity->value();
}

void App::comp_from_json(int row, const QJsonObject& o) {
    const FxCompWidgets& c = fx_comp_widgets_[row];
    if (!c.mask) return;
    c.mask->setCurrentIndex(o["mask"].toInt(0));
    c.invert->setChecked(o["mask_invert"].toBool(false));
    if (c.blend) c.blend->setCurrentIndex(o["blend"].toInt(0));
    c.opacity->setValue(o["opacity"].toInt(100));
}

void App::FitRowLabel(QLabel* label) {
    QFont f = QApplication::font();
    f.setPixelSize(11);
    if (QFontMetrics(f).horizontalAdvance(label->text()) <= 70) {
        label->setStyleSheet("color: #aaa; font-size: 11px;");
        return;
    }
    label->setStyleSheet("color: #aaa; font-size: 10px;");
    f.setPixelSize(10);
    if (QFontMetrics(f).horizontalAdvance(label->text()) > 70) label->setWordWrap(true);
}

void App::build_preferences() {
    prefs_dialog_ = new QDialog(this);
    prefs_dialog_->setWindowTitle("Preferences");
    prefs_dialog_->setMinimumSize(440, 380);
    prefs_dialog_->resize(460, 600);
    prefs_dialog_->setStyleSheet(
        "QDialog { background: #1e1e1e; }"
        "QLabel { color: #aaa; }"
        "QTabWidget::pane { border: 1px solid #333; border-radius: 3px; top: -1px; }"
        "QTabBar::tab { background: #252525; color: #999; border: 1px solid #333;"
        "               padding: 4px 14px; margin-right: 2px; }"
        "QTabBar::tab:selected { background: #2f2f2f; color: #ddd; }"
        "QScrollArea { background: transparent; border: none; }"
        "QScrollArea > QWidget > QWidget { background: #1e1e1e; }"
        "QGroupBox { color: #aaa; border: 1px solid #333; border-radius: 4px;"
        "            margin-top: 8px; padding: 8px 12px 8px 12px; }"
        "QGroupBox::title { subcontrol-origin: margin; left: 8px;"
        "                   color: #888; font-size: 11px; }"
        "QRadioButton { color: #ccc; spacing: 6px; }"
        "QRadioButton::indicator { width: 14px; height: 14px; }"
        "QPushButton { background: #2a2a2a; color: #ccc; border: 1px solid #444;"
        "              border-radius: 3px; padding: 4px 16px; }"
        "QPushButton:hover { background: #333; }"
        "QPushButton:pressed { background: #1a1a1a; }");

    auto* layout = new QVBoxLayout(prefs_dialog_);
    layout->setContentsMargins(12, 12, 12, 12);
    layout->setSpacing(10);
    auto* tabs = new QTabWidget(prefs_dialog_);
    layout->addWidget(tabs, 1);

    // ── Graphics ──
    auto* graphics = new QWidget();
    auto* gl = new QVBoxLayout(graphics);
    gl->setContentsMargins(12, 12, 12, 12);
    auto* shading_group = new QGroupBox("Shading", graphics);
    auto* g_layout      = new QVBoxLayout(shading_group);
    g_layout->setSpacing(4);
    prefs_raster_rb_ = new QRadioButton("Rasterized", shading_group);
    prefs_rt_rb_     = new QRadioButton("Ray traced", shading_group);
    auto note = [](const char* text) {
        auto* l = new QLabel(text);
        l->setWordWrap(true);
        l->setStyleSheet("color: #777; font-size: 10px; padding: 0 0 4px 22px;");
        return l;
    };
    g_layout->addWidget(prefs_raster_rb_);
    g_layout->addWidget(note("Fast: the 3D scene drawn with direct lighting."));
    g_layout->addWidget(prefs_rt_rb_);
    g_layout->addWidget(note("Path tracing with shadows and reflections; slower."));
    gl->addWidget(shading_group);
    gl->addStretch(1);
    tabs->addTab(graphics, "Graphics");

    // ── Audio Bands ──
    auto* scroll = new QScrollArea();
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto* bands = new QWidget();
    auto* bl = new QVBoxLayout(bands);
    bl->setContentsMargins(12, 12, 12, 12);
    bl->setSpacing(6);
    prefs_project_label_ = new QLabel();
    prefs_project_label_->setWordWrap(true);
    prefs_project_label_->setStyleSheet("color: #bbb; font-size: 11px; font-weight: bold;");
    bl->addWidget(prefs_project_label_);
    auto* project_note = new QLabel(
        "These settings belong to the project: they are saved in the project file, and "
        "every edit analyses the song again.");
    project_note->setWordWrap(true);
    project_note->setStyleSheet("color: #777; font-size: 10px;");
    bl->addWidget(project_note);
    build_audio_bands_section(bl);
    bl->addStretch(1);
    scroll->setWidget(bands);
    tabs->addTab(scroll, "Audio Bands");

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, prefs_dialog_);
    buttons->setStyleSheet("QPushButton { min-width: 64px; }");
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, prefs_dialog_, [this]() {
        shading_mode_ = prefs_rt_rb_->isChecked() ? ShadingMode::Raytraced : ShadingMode::Raster;
        apply_shading();
        prefs_dialog_->accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, prefs_dialog_, &QDialog::reject);
}

void App::show_preferences() {
    prefs_raster_rb_->setChecked(shading_mode_ == ShadingMode::Raster);
    prefs_rt_rb_->setChecked(shading_mode_ == ShadingMode::Raytraced);
    QString project = project_path_.isEmpty() ? QString("Project: not saved yet")
                                              : "Project: " + QFileInfo(project_path_).fileName();
    if (audio_play_path_.isEmpty()) project += "  (no song loaded: the bands apply once one is)";
    prefs_project_label_->setText(project);
    prefs_dialog_->exec();
}

void App::build_menu() {
    auto* file_menu = menuBar()->addMenu("&File");

    auto* open_project_action = file_menu->addAction("Open Project...");
    open_project_action->setShortcut(QKeySequence::Open);
    connect(open_project_action, &QAction::triggered, this, &App::open_project);

    auto* save_action = file_menu->addAction("Save Project");
    save_action->setShortcut(QKeySequence::Save);
    connect(save_action, &QAction::triggered, this, &App::save_project);

    auto* save_as_action = file_menu->addAction("Save Project As...");
    save_as_action->setShortcut(QKeySequence::SaveAs);
    connect(save_as_action, &QAction::triggered, this, &App::save_project_as);

    file_menu->addSeparator();

    auto* open_audio_action = file_menu->addAction("Open Audio...");
    connect(open_audio_action, &QAction::triggered, this, &App::open_audio);

    auto* open_image_action = file_menu->addAction("Open Image...");
    connect(open_image_action, &QAction::triggered, this, &App::open_image);

    auto* open_video_action = file_menu->addAction("Open Video...");
    connect(open_video_action, &QAction::triggered, this, &App::open_video);

    auto* open_3d_action = file_menu->addAction("Open 3D Asset...");
    connect(open_3d_action, &QAction::triggered, this, &App::open_3d_asset);

    file_menu->addSeparator();

    auto* export_action = file_menu->addAction("Export Video...");
    connect(export_action, &QAction::triggered, this, &App::export_video);

    file_menu->addSeparator();
    file_menu->addAction("Quit", qApp, &QApplication::quit);

    auto* edit_menu    = menuBar()->addMenu("&Edit");
    auto* prefs_action = edit_menu->addAction("Preferences...");
    connect(prefs_action, &QAction::triggered, this, &App::show_preferences);
    build_depth_menu();
}

void App::build_layout() {
    auto* central_widget = new QWidget(this);
    setCentralWidget(central_widget);

    auto* root_layout = new QVBoxLayout(central_widget);
    root_layout->setContentsMargins(0, 0, 0, 0);
    root_layout->setSpacing(0);

    auto* root_splitter = new QSplitter(Qt::Vertical, central_widget);
    root_splitter->setHandleWidth(2);
    root_splitter->setChildrenCollapsible(false);
    root_layout->addWidget(root_splitter);

    // Created early so the effects loop can add lane widgets before the
    // timeline section is assembled.
    lanes_container_ = new QWidget();
    auto* lanes_vbox = new QVBoxLayout(lanes_container_);
    lanes_vbox->setContentsMargins(0, 0, 0, 0);
    lanes_vbox->setSpacing(0);

    // ── Main area: Vulkan preview + parameter panel ───────────────────────
    auto* main_splitter = new QSplitter(Qt::Horizontal, central_widget);
    main_splitter->setHandleWidth(1);

    preview_widget_ = new PreviewWidget();
    preview_widget_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    auto* preview_container = new AspectContainer(preview_widget_, 16.f / 9.f);
    preview_container->setMinimumSize(640, 360);
    preview_container->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    connect(preview_widget_, &PreviewWidget::audio_dropped, this, &App::load_audio);
    preview_widget_->set_audio_analysis(&analysis_);
    connect(preview_widget_, &PreviewWidget::asset_3d_dropped, this, &App::load_3d_asset);

    // ── Shared panel styles and helpers ─────────────────────────────────
    const char* slider_style =
        "QSlider::groove:horizontal {"
        "  background: #2a2a2a; height: 3px; border-radius: 1px; }"
        "QSlider::sub-page:horizontal {"
        "  background: #777; height: 3px; border-radius: 1px; }"
        "QSlider::handle:horizontal {"
        "  background: #999; width: 10px; height: 10px;"
        "  margin: -4px 0; border-radius: 5px; }"
        "QSlider::handle:horizontal:hover { background: #bbb; }";

    const char* btn_style =
        "QPushButton { background: #2e2e2e; border: none; border-radius: 3px;"
        " color: #ccc; font-size: 11px; padding: 4px 8px; }"
        "QPushButton:hover { background: #3a3a3a; }"
        "QPushButton:disabled { color: #555; }";

    const char* section_btn_style =
        "QPushButton { background: #1c1c1c; border: none; border-bottom: 1px solid #2a2a2a;"
        " color: #888; font-size: 11px; font-weight: bold; text-align: left;"
        " padding: 7px 10px; }"
        "QPushButton:hover { color: #aaa; }"
        "QPushButton:checked { color: #ccc; }";

    auto make_section = [&](QVBoxLayout* parent, const char* title, bool expanded) -> QVBoxLayout* {
        auto* btn = new QPushButton(expanded ? QString("▾ ") + title : QString("▸ ") + title);
        btn->setCheckable(true);
        btn->setChecked(expanded);
        btn->setFlat(true);
        btn->setStyleSheet(section_btn_style);
        parent->addWidget(btn);
        auto* body = new QWidget();
        auto* bl   = new QVBoxLayout(body);
        bl->setContentsMargins(10, 6, 14, 8);
        bl->setSpacing(4);
        body->setVisible(expanded);
        parent->addWidget(body);
        connect(btn, &QPushButton::toggled, body, &QWidget::setVisible);
        connect(btn, &QPushButton::toggled, btn,
                [btn, t = QString(title)](bool checked) {
                    btn->setText(checked ? "▾ " + t : "▸ " + t);
                });
        return bl;
    };

    auto sub_hdr = [](QVBoxLayout* bl, const char* title) {
        auto* lbl = new QLabel(title);
        lbl->setStyleSheet(
            "color: #555; font-size: 10px; font-weight: bold;"
            " padding: 6px 0 2px 0;");
        bl->addWidget(lbl);
    };

    // ── Right panel: unified 2D + 3D sections ────────────────────────────
    auto* right_panel = new QWidget();
    auto* panel_vbox  = new QVBoxLayout(right_panel);
    panel_vbox->setContentsMargins(0, 0, 0, 0);
    panel_vbox->setSpacing(0);
    {
        auto* sl = panel_vbox;

        const char* auto_style =
            "QCheckBox { color: #555; font-size: 9px; }"
            "QCheckBox::indicator { width: 10px; height: 10px; }";

        // Creates a lane in the timeline and registers it in auto_3d_entries_.
        // Paints a swatch button with the given RGB color.
        auto set_swatch_color = [](QPushButton* sw, float r, float g, float b) {
            const QString hex = QColor::fromRgbF(r, g, b).name();
            sw->setStyleSheet(
                QString("background: %1; border: 1px solid #555; border-radius: 3px;")
                    .arg(hex));
        };

        // Creates a ColorAutoLaneWidget in the timeline panel.
        auto make_color_lane = [&](const QString& lbl, QCheckBox* auto_cb,
                                   std::function<void(const QColor&)> apply_fn,
                                   bool is_ptl = false,
                                   bool is_mesh = false) -> ColorAutoLaneWidget* {
            auto* lane = new ColorAutoLaneWidget(lbl, lanes_container_);
            lane->setVisible(false);
            static_cast<QVBoxLayout*>(lanes_container_->layout())->addWidget(lane);
            connect(lane, &ColorAutoLaneWidget::lane_changed, this, [this]() {
                update_time_label(static_cast<int>(media_player_->position()));
            });
            color_auto_entries_.push_back({lane, auto_cb, std::move(apply_fn), is_ptl, is_mesh});
            return lane;
        };

        auto make_3d_lane = [&](const QString& lbl, QCheckBox* auto_cb,
                                std::function<void(float)> apply_fn,
                                bool is_mesh = false)
                                -> AutomationLaneWidget* {
            auto* lane = new AutomationLaneWidget(lbl, lanes_container_);
            lane->setVisible(false);
            static_cast<QVBoxLayout*>(lanes_container_->layout())->addWidget(lane);
            connect(lane, &AutomationLaneWidget::lane_changed, this, [this]() {
                update_time_label(static_cast<int>(media_player_->position()));
            });
            auto_3d_entries_.push_back({lane, auto_cb, std::move(apply_fn), is_mesh});
            return lane;
        };

        // Adds label | slider | auto_cb row; wires auto_cb to disable slider and
        // show lane; returns {slider, auto_cb}.
        // disp_scale: multiplied by the raw integer slider value for display.
        // disp_dec:   decimal places shown in the text box.
        auto add_auto_row = [&](QVBoxLayout* bl, const char* name,
                                int min_v, int max_v, int def_v,
                                const QString& lane_lbl,
                                std::function<void(float)> apply_fn,
                                double disp_scale = 1.0, int disp_dec = 0,
                                bool is_mesh = false)
                                -> std::pair<QSlider*, QCheckBox*> {
            auto* row_layout = new QHBoxLayout();
            row_layout->setContentsMargins(0, 0, 0, 0);
            row_layout->setSpacing(3);
            auto* label = new QLabel(name);
            label->setFixedWidth(70);
            label->setStyleSheet("color: #aaa; font-size: 11px;");
            auto* slider = new QSlider(Qt::Horizontal);
            slider->setRange(min_v, max_v);
            slider->setValue(def_v);
            slider->setStyleSheet(slider_style);
            auto* edit = new QLineEdit();
            edit->setFixedWidth(44);
            edit->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
            edit->setStyleSheet(
                "QLineEdit { background: #181818; color: #ccc; border: 1px solid #333;"
                " font-size: 10px; padding: 1px 2px; }"
                "QLineEdit:disabled { color: #555; border-color: #222; }");
            auto fmt_val = [disp_scale, disp_dec](int v) -> QString {
                return disp_dec > 0
                    ? QString::number(v * disp_scale, 'f', disp_dec)
                    : QString::number(int(v * disp_scale));
            };
            edit->setText(fmt_val(def_v));
            slider_text_[slider] = [edit, fmt_val](int v) { edit->setText(fmt_val(v)); };
            auto* auto_cb = new QCheckBox("Auto");
            auto_cb->setStyleSheet(auto_style);
            auto_cb->setFixedWidth(40);
            row_layout->addWidget(label);
            row_layout->addWidget(slider, 1);
            row_layout->addWidget(edit);
            row_layout->addWidget(auto_cb);
            bl->addLayout(row_layout);

            // Slider → text box (skip update while user is typing).
            connect(slider, &QSlider::valueChanged, edit,
                    [edit, fmt_val](int v) {
                        if (!edit->hasFocus()) edit->setText(fmt_val(v));
                    });
            // Text box → slider on commit.
            connect(edit, &QLineEdit::editingFinished, slider,
                    [edit, slider, min_v, max_v, disp_scale, fmt_val]() {
                        bool ok;
                        double fv = edit->text().toDouble(&ok);
                        if (!ok) { edit->setText(fmt_val(slider->value())); return; }
                        int iv = std::clamp(int(std::round(fv / disp_scale)), min_v, max_v);
                        slider->setValue(iv);   // fires valueChanged → updates edit
                    });

            auto* lane = make_3d_lane(lane_lbl, auto_cb, std::move(apply_fn), is_mesh);

            connect(auto_cb, &QCheckBox::toggled, this,
                    [this, slider, edit, lane](bool checked) {
                        slider->setEnabled(!checked);
                        edit->setEnabled(!checked);
                        lane->setVisible(checked);
                        update_time_label(static_cast<int>(media_player_->position()));
                    });
            return {slider, auto_cb};
        };

        // ── IMAGES / VIDEO ──────────────────────────────────────────────────
        {
            auto* media_bl = make_section(sl, "IMAGES / VIDEO", false);

            media_browser_ = new MediaBrowser();
            media_browser_->setStyleSheet(
                "QListWidget { background: #1a1a1a; border: 1px solid #2a2a2a;"
                " color: #ccc; font-size: 11px; }"
                "QListWidget::item:selected { background: #2e2e2e; }");
            media_browser_->setMaximumHeight(120);
            media_browser_->setAcceptDrops(true);  // propagates to viewport via QAbstractScrollArea
            media_browser_->setIconSize(QSize(48, 27));
            // Drag assets OUT into the media timeline (custom mime via MediaBrowser)
            // and reorder rows within the box (handled in MediaBrowser::dropEvent).
            // Do NOT use DragOnly — it disables the viewport's drop acceptance and
            // breaks external file drops IN (handled by the viewport filter below).
            media_browser_->setDragEnabled(true);
            media_browser_->viewport()->setAcceptDrops(true);
            media_browser_->setDropIndicatorShown(true);
            media_browser_->setDragDropMode(QAbstractItemView::DragDrop);
            media_browser_->setSelectionMode(QAbstractItemView::SingleSelection);
            // Copy (not move) so dragging an asset into the timeline keeps it in
            // the staging library.
            media_browser_->setDefaultDropAction(Qt::CopyAction);
            media_bl->addWidget(media_browser_);

            auto* drop_filter = new MediaDropFilter(media_browser_,
                [this](const QString& path) {
                    static const QSet<QString> vid_exts{
                        "mp4", "mkv", "avi", "mov", "webm", "wmv"};
                    add_media_asset(
                        path, vid_exts.contains(QFileInfo(path).suffix().toLower()));
                });
            // Drag events on QAbstractItemView arrive at the internal viewport widget.
            // Our filter must be installed there (and runs first — LIFO — before
            // QAbstractScrollArea's own filter, which would reject with NoDragDrop).
            media_browser_->viewport()->installEventFilter(drop_filter);

            auto* load_media_btn = new QPushButton("Load Image/Video...");
            media_remove_btn_    = new QPushButton("Remove");
            load_media_btn->setStyleSheet(btn_style);
            media_remove_btn_->setStyleSheet(btn_style);
            media_remove_btn_->setEnabled(false);
            auto* media_btn_row = new QHBoxLayout();
            media_btn_row->addWidget(load_media_btn);
            media_btn_row->addWidget(media_remove_btn_);
            media_bl->addLayout(media_btn_row);

            connect(load_media_btn, &QPushButton::clicked, this, [this]() {
                QStringList paths = QFileDialog::getOpenFileNames(
                    this, "Load Images or Videos", {},
                    "Media Files (*.png *.jpg *.jpeg *.bmp *.tiff *.tif "
                    "*.mp4 *.mkv *.avi *.mov *.webm *.wmv)",
                    nullptr, QFileDialog::DontUseNativeDialog);
                static const QSet<QString> vid_exts{
                    "mp4", "mkv", "avi", "mov", "webm", "wmv"};
                for (const QString& path : paths)
                    add_media_asset(
                        path, vid_exts.contains(QFileInfo(path).suffix().toLower()));
            });
            connect(media_remove_btn_, &QPushButton::clicked, this, [this]() {
                QListWidgetItem* item = media_browser_->currentItem();
                if (!item) return;
                const QString path = item->data(Qt::UserRole).toString();
                media_image_cache_.erase(path);
                video_first_frame_.erase(path);
                video_duration_cache_.erase(path);
                media_pan_zoom_.erase(path);
                media_settings_.erase(path);
                if (pan_zoom_edit_path_ == path) pan_zoom_edit_path_.clear();
                if (media_timeline_) media_timeline_->remove_clips_for_path(path);
                for (MediaTimelineWidget* l : layer_lane_)
                    if (l) l->remove_clips_for_path(path);
                delete media_browser_->takeItem(media_browser_->row(item));

                if (media_library_count() == 0) {
                    // Fully cleared: reset transport + preview.
                    video_player_->stop();
                    active_video_path_.clear();
                    has_video_ = false;
                    preview_widget_->set_crossfade(0.f);
                    preview_widget_->set_image(QImage{});
                    image_path_.clear();
                    video_path_.clear();
                    if (image_pos_section_) image_pos_section_->setVisible(false);
                }
                media_remove_btn_->setEnabled(media_browser_->currentItem() != nullptr);
                update_clip_settings();
                update_media_display(media_current_t() * std::max(0.001f, analysis_.duration),
                                     false);
            });
            // Selecting an asset activates the ZOOM/PAN widget for that asset
            // (each image/clip keeps its own pan/zoom).
            connect(media_browser_, &QListWidget::itemSelectionChanged, this, [this]() {
                QListWidgetItem* item = media_browser_->currentItem();
                media_remove_btn_->setEnabled(item != nullptr);
                if (!item) {
                    update_clip_settings();
                    return;
                }
                const QString path     = item->data(Qt::UserRole).toString();
                const bool    is_video = item->data(Qt::UserRole + 1).toBool();
                pan_zoom_edit_path_ = path;
                if (image_offset_widget_) {
                    QImage crop;
                    if (is_video) {
                        auto fit = video_first_frame_.find(path);
                        if (fit != video_first_frame_.end()) {
                            crop = fit->second;
                        } else {
                            // Not decoded yet: show a placeholder (never the
                            // previously-selected video) until it arrives.
                            crop = make_media_thumb(path, true);
                            request_video_thumb(path);
                        }
                    } else {
                        crop = media_full_image(path);
                    }
                    if (!crop.isNull()) image_offset_widget_->set_image(crop);
                    const QVector3D pz = media_pz(path);
                    image_offset_widget_->set_position(pz.x(), pz.y(), pz.z());
                }
                if (image_pos_section_) image_pos_section_->setVisible(true);
                update_clip_settings();
            });

            // ── Image position / crop section ────────────────────────────────
            auto* pos_section = new QWidget();
            image_pos_section_ = pos_section;
            pos_section->setVisible(false);
            auto* pos_layout = new QVBoxLayout(pos_section);
            pos_layout->setContentsMargins(0, 4, 0, 0);
            pos_layout->setSpacing(4);

            image_offset_widget_ = new ImageOffsetWidget();
            pos_layout->addWidget(image_offset_widget_);

            auto* reset_btn = new QPushButton("Reset Position");
            reset_btn->setStyleSheet(btn_style);
            reset_btn->setFixedHeight(22);
            pos_layout->addWidget(reset_btn);

            // Video-only: skip footage at the start of the source.
            const auto add_trim = [&](const char* text, const char* tip, QWidget*& row,
                                      QSlider*& slider, QDoubleSpinBox*& spin,
                                      void (App::*edit)(float)) {
                row = new QWidget();
                row->setVisible(false);
                row->setToolTip(tip);
                auto* layout = new QHBoxLayout(row);
                layout->setContentsMargins(0, 0, 0, 0);
                layout->setSpacing(6);
                auto* label = new QLabel(text);
                label->setStyleSheet("color: #aaa; font-size: 11px;");
                label->setFixedWidth(58);
                slider = new QSlider(Qt::Horizontal);
                slider->setPageStep(1000);
                slider->setSingleStep(100);
                spin = new QDoubleSpinBox();
                spin->setDecimals(2);
                spin->setSingleStep(0.1);
                spin->setSuffix(" s");
                spin->setKeyboardTracking(false);
                layout->addWidget(label);
                layout->addWidget(slider, 1);
                layout->addWidget(spin);
                pos_layout->addWidget(row);
                connect(slider, &QSlider::valueChanged, this,
                        [this, edit](int ms) { (this->*edit)(float(ms)); });
                connect(spin, &QDoubleSpinBox::valueChanged, this,
                        [this, edit](double s) { (this->*edit)(float(s * 1000.0)); });
            };
            add_trim("Trim Start",
                     "Skip this much of the video's beginning wherever it is used. "
                     "Its own audio is trimmed to match.",
                     trim_row_, trim_slider_, trim_spin_, &App::edit_trim);
            add_trim("Trim End",
                     "Cut this much off the video's end wherever it is used. "
                     "Its own audio is trimmed to match.",
                     trim_end_row_, trim_end_slider_, trim_end_spin_, &App::edit_trim_end);
            // Handle rests at the right and moves left as the end is cut away.
            trim_end_slider_->setInvertedAppearance(true);

            edit_settle_timer_ = new QTimer(this);
            edit_settle_timer_->setSingleShot(true);
            edit_settle_timer_->setInterval(300);
            connect(edit_settle_timer_, &QTimer::timeout, this, [this]() {
                if (trim_slider_->isSliderDown() || trim_end_slider_->isSliderDown()) edit_settle_timer_->start();
                else                              refresh_soundtrack();
            });
            auto* fade_row    = new QWidget();
            auto* fade_layout = new QHBoxLayout(fade_row);
            fade_layout->setContentsMargins(0, 0, 0, 0);
            fade_layout->setSpacing(6);
            fade_row->setToolTip("Fade from / to black at the ends of this clip. "
                                 "Its own audio fades with it.");
            const auto add_fade = [&](const char* text, float ClipSettings::* field) {
                auto* label = new QLabel(text);
                label->setStyleSheet("color: #aaa; font-size: 11px;");
                auto* spin = new QDoubleSpinBox();
                spin->setDecimals(2);
                spin->setSingleStep(0.1);
                spin->setRange(0.0, 60.0);
                spin->setSuffix(" s");
                spin->setKeyboardTracking(false);
                fade_layout->addWidget(label);
                fade_layout->addWidget(spin, 1);
                connect(spin, &QDoubleSpinBox::valueChanged, this, [this, field](double s) {
                    edit_settings([&](ClipSettings& c) { c.*field = float(s * 1000.0); });
                });
                return spin;
            };
            fade_in_spin_  = add_fade("Fade In", &ClipSettings::fade_in_ms);
            fade_out_spin_ = add_fade("Out", &ClipSettings::fade_out_ms);
            pos_layout->addWidget(fade_row);

            clip_audio_cb_ = new QCheckBox("Use Clip Audio");
            clip_audio_cb_->setStyleSheet("QCheckBox { color: #aaa; font-size: 11px; }");
            clip_audio_cb_->setVisible(false);
            clip_audio_cb_->setToolTip(
                "Play this video's own audio wherever it sits on the timeline. Can be "
                "on for several videos. Replaces a loaded song, and the timeline "
                "becomes as long as its clips. Turn it off everywhere to get the "
                "song back.");
            pos_layout->addWidget(clip_audio_cb_);

            add_to_end_btn_ = new QPushButton("Add to End of Timeline");
            add_to_end_btn_->setStyleSheet(btn_style);
            add_to_end_btn_->setFixedHeight(22);
            add_to_end_btn_->setToolTip("Place this asset after the last clip.");
            pos_layout->addWidget(add_to_end_btn_);

            media_bl->addWidget(pos_section);

            connect(clip_audio_cb_, &QCheckBox::toggled, this, [this](bool on) {
                if (QListWidgetItem* item = media_browser_->currentItem())
                    set_clip_audio(item->data(Qt::UserRole).toString(), on);
            });
            connect(add_to_end_btn_, &QPushButton::clicked, this, [this]() {
                if (QListWidgetItem* item = media_browser_->currentItem())
                    add_to_end(item->data(Qt::UserRole).toString(),
                               item->data(Qt::UserRole + 1).toBool());
            });

            connect(image_offset_widget_, &ImageOffsetWidget::position_changed,
                    this, [this](float px, float py, float zoom) {
                        if (!pan_zoom_edit_path_.isEmpty())
                            media_pan_zoom_[pan_zoom_edit_path_] = QVector3D(px, py, zoom);
                        // Re-push framing for the current playhead so the edit is
                        // live if the edited asset is on screen.
                        on_media_clips_changed();
                    });
            connect(reset_btn, &QPushButton::clicked, this, [this]() {
                image_offset_widget_->set_position(0.f, 0.f, 1.f);
                if (!pan_zoom_edit_path_.isEmpty())
                    media_pan_zoom_[pan_zoom_edit_path_] = QVector3D(0.f, 0.f, 1.f);
                on_media_clips_changed();
            });
        }

        // ── SHUFFLE ──────────────────────────────────────────────────────────
        {
            auto* shuffle_bl = make_section(sl, "SHUFFLE", false);

            shuffle_enabled_cb_ = new QCheckBox("Enable shuffle");
            shuffle_enabled_cb_->setStyleSheet("QCheckBox { color: #aaa; font-size: 11px; }");
            shuffle_enabled_cb_->setToolTip(
                "Bypass the media timeline and jump to a new staged asset on a "
                "Switch On hit or timeout.");
            shuffle_bl->addWidget(shuffle_enabled_cb_);
            connect(shuffle_enabled_cb_, &QCheckBox::toggled, this, [this](bool on) {
                shuffle_enabled_    = on;
                shuffle_shown_idx_  = -1;      // force a fresh pick
                shuffle_prev_t_     = -1e9f;
                shuffle_prev_hot_  = false;
                media_shown_key_.clear();
                update_media_display(
                    media_current_t() * std::max(0.001f, analysis_.duration), false);
            });

            shuffle_random_cb_ = new QCheckBox("Random");
            shuffle_random_cb_->setChecked(true);
            shuffle_random_cb_->setStyleSheet("QCheckBox { color: #aaa; font-size: 11px; }");
            shuffle_random_cb_->setToolTip(
                "On = shuffle to a random asset. Off = advance to the next asset "
                "in the list (in the order shown), looping back to the start.");
            shuffle_bl->addWidget(shuffle_random_cb_);
            connect(shuffle_random_cb_, &QCheckBox::toggled, this, [this](bool on) {
                shuffle_random_ = on;
            });

            {
                auto [s, cb] = add_auto_row(shuffle_bl, "Sensitivity", 0, 100, 50,
                    "Shuffle: Sensitivity",
                    [this](float v) { shuffle_sensitivity_ = v; }, 0.01, 2);
                shuffle_sens_slider_  = s;
                shuffle_sens_auto_cb_ = cb;
                shuffle_sens_lane_    = auto_3d_entries_.back().widget;
                s->setToolTip("Hit-jump sensitivity: higher = subtler changes in "
                              "the music trigger a jump; 0 = never jump on hits.");
                connect(s, &QSlider::valueChanged, this,
                        [this](int v) { shuffle_sensitivity_ = v / 100.f; });
            }
            {
                auto [s, cb] = add_auto_row(shuffle_bl, "Min Time", 0, 100, 50,
                    "Shuffle: Min Time",
                    [this](float v) { shuffle_min_time_ = v; }, 0.01, 2);
                shuffle_min_slider_  = s;
                shuffle_min_auto_cb_ = cb;
                shuffle_min_lane_    = auto_3d_entries_.back().widget;
                s->setToolTip("Auto-advance timeout: 1 = no timeout (hits only), "
                              "0 = 0.01s (change as fast as possible).");
                connect(s, &QSlider::valueChanged, this,
                        [this](int v) { shuffle_min_time_ = v / 100.f; });
            }
            {
                auto [s, cb] = add_auto_row(shuffle_bl, "Start Offset", 0, 100, 100,
                    "Shuffle: Start Offset",
                    [this](float v) { shuffle_offset_amt_ = v; }, 0.01, 2);
                shuffle_off_slider_  = s;
                shuffle_off_auto_cb_ = cb;
                shuffle_off_lane_    = auto_3d_entries_.back().widget;
                s->setToolTip("Random video start point: 1 = anywhere in the clip "
                              "(0–100%), 0 = always from the beginning. If a clip "
                              "reaches its end before the next jump, it advances to "
                              "the next asset instead of looping.");
                connect(s, &QSlider::valueChanged, this,
                        [this](int v) { shuffle_offset_amt_ = v / 100.f; });
            }

            struct RowSpec { int idx; const char* name; const char* lane; float* target;
                             int def; const char* tip; };
            const RowSpec specs[] = {
                {kShufSpeedRand, "Speed Rand", "Shuffle: Speed Random", &shuffle_speed_rand_, 0,
                 "Random playback speed per clip: 0 = always 1x, 1 = anywhere "
                 "from 0.25x to 4x."},
                {kShufSpeedLink, "Speed Link", "Shuffle: Speed Energy", &shuffle_speed_link_, 0,
                 "Tie video speed to the music's energy: quiet passages slow down, "
                 "loud passages speed up (up to 0.5x–2x at 1). Combines with Speed Rand."},
                {kShufGlitch, "Glitch", "Shuffle: Glitch", &shuffle_glitch_, 0,
                 "Out-of-order glitches: briefly flash a random snippet from elsewhere "
                 "in the current video, then snap back. Higher = more often."},
                {kShufGlitchLen, "Glitch Len", "Shuffle: Glitch Length", &shuffle_glitch_len_, 30,
                 "Maximum length of each glitch snippet: 0 = 40 ms flicker, 1 = up to 1 s. "
                 "Each glitch picks a random length up to this."},
                {kShufGlitchLink, "Glitch Link", "Shuffle: Glitch Energy", &shuffle_glitch_link_, 0,
                 "Tie the glitch amount to the music's energy: at 1, quiet passages "
                 "don't glitch and loud passages / Glitch On hits glitch the most."},
            };
            for (const RowSpec& sp : specs) {
                float* tgt = sp.target;
                auto [s, cb] = add_auto_row(shuffle_bl, sp.name, 0, 100, sp.def, sp.lane,
                    [tgt](float v) { *tgt = v; }, 0.01, 2);
                shuffle_rows_[sp.idx] = {s, cb, auto_3d_entries_.back().widget};
                s->setToolTip(sp.tip);
                connect(s, &QSlider::valueChanged, this,
                        [tgt](int v) { *tgt = v / 100.f; });
            }
            add_audio_inputs(shuffle_bl, kAudioShuffle);
        }

        // ── 3D ASSETS ────────────────────────────────────────────────────────
        auto* assets_bl = make_section(sl, "3D ASSETS", false);

        asset_browser_ = new QListWidget();
        asset_browser_->setStyleSheet(
            "QListWidget { background: #1a1a1a; border: 1px solid #2a2a2a;"
            " color: #ccc; font-size: 11px; }"
            "QListWidget::item:selected { background: #2e2e2e; }");
        asset_browser_->setMaximumHeight(150);
        asset_browser_->setAcceptDrops(true);
        assets_bl->addWidget(asset_browser_);

        {
            auto* asset_drop = new MediaDropFilter(asset_browser_,
                [this](const QString& path) {
                    static const QSet<QString> asset_exts{"gltf", "glb", "obj", "ply", "splat", "spz"};
                    if (asset_exts.contains(QFileInfo(path).suffix().toLower()))
                        load_3d_asset(path);
                });
            asset_browser_->viewport()->installEventFilter(asset_drop);
        }

        auto* load_btn   = new QPushButton("Load Asset...");
        auto* remove_btn = new QPushButton("Remove");
        load_btn->setStyleSheet(btn_style);
        remove_btn->setStyleSheet(btn_style);
        remove_btn->setEnabled(false);
        auto* asset_btn_row = new QHBoxLayout();
        asset_btn_row->addWidget(load_btn);
        asset_btn_row->addWidget(remove_btn);
        assets_bl->addLayout(asset_btn_row);

        // Particle effect + primitive loader buttons.
        load_ptl_btn_  = new QPushButton("Load Particle Effect...");
        load_prim_btn_ = new QPushButton("Load Primitive...");
        load_ptl_btn_->setStyleSheet(btn_style);
        load_prim_btn_->setStyleSheet(btn_style);
        assets_bl->addWidget(load_ptl_btn_);    // one per row, to fit the panel
        assets_bl->addWidget(load_prim_btn_);

        load_env_btn_ = new QPushButton("Load Environment...");
        load_env_btn_->setStyleSheet(btn_style);
        assets_bl->addWidget(load_env_btn_);

        // ── Environment detail panel ──────────────────────────────────────
        env_detail_ = new QWidget();
        env_detail_->setVisible(false);
        auto* env_vl = new QVBoxLayout(env_detail_);
        env_vl->setContentsMargins(0, 4, 0, 0);
        env_vl->setSpacing(4);
        assets_bl->addWidget(env_detail_);

        // Helper to build a labelled float slider [0,100] scaled to [lo,hi].
        // on_change is called with the float value whenever the slider moves.

        // Helper: color swatch row that opens QColorDialog on click.
        auto make_env_color = [&](QVBoxLayout* vl, const QString& label,
                                  float& r, float& g, float& b,
                                  std::function<void()> on_change) {
            auto* row = new QWidget;
            auto* rl  = new QHBoxLayout(row);
            rl->setContentsMargins(0, 0, 0, 0);
            rl->setSpacing(6);
            rl->addWidget(new QLabel(label));
            auto* sw = new QPushButton();
            sw->setFixedSize(80, 22);
            set_swatch_color(sw, r, g, b);
            connect(sw, &QPushButton::clicked, this, [this, sw, &r, &g, &b,
                                                      on_change, set_swatch_color]() {
                QColorDialog dlg(this);
                dlg.setOption(QColorDialog::DontUseNativeDialog);
                dlg.setCurrentColor(QColor::fromRgbF(
                    qreal(r), qreal(g), qreal(b)));
                connect(&dlg, &QColorDialog::currentColorChanged, this,
                        [&r, &g, &b, sw, on_change, set_swatch_color](const QColor& c) {
                    r = float(c.redF());
                    g = float(c.greenF());
                    b = float(c.blueF());
                    set_swatch_color(sw, r, g, b);
                    on_change();
                });
                dlg.exec();
            });
            rl->addWidget(sw, 1);
            vl->addWidget(row);
            env_sync_.push_back([sw, &r, &g, &b, set_swatch_color]() { set_swatch_color(sw, r, g, b); });
        };

        // `init` is the env_params_ field the slider sets: a loaded project shows
        // its value through env_sync_ without the slider's rounding writing back.
        auto make_env_slider = [&](QWidget* /*parent*/, QVBoxLayout* vl,
                                   const QString& label, float lo, float hi,
                                   float& init, std::function<void(float)> on_change) {
            auto* row = new QWidget;
            auto* rl  = new QHBoxLayout(row);
            rl->setContentsMargins(0, 0, 0, 0);
            rl->addWidget(new QLabel(label));
            auto* sl  = new QSlider(Qt::Horizontal);
            sl->setRange(0, 100);
            sl->setValue(int((init - lo) / (hi - lo) * 100.f));
            rl->addWidget(sl, 1);
            vl->addWidget(row);
            connect(sl, &QSlider::valueChanged, this, [=](int v) {
                on_change(lo + float(v) / 100.f * (hi - lo));
            });
            env_sync_.push_back([sl, &init, lo, hi]() {
                const QSignalBlocker block(sl);
                sl->setValue(int(std::lround((init - lo) / (hi - lo) * 100.f)));
            });
        };

        auto push_env = [this]() {
            if (env_active_) preview_widget_->set_environment(env_params_);
        };

        // ── Sky section ───────────────────────────────────────────────────
        auto* sky_group = new QGroupBox("Sky");
        auto* sky_vl    = new QVBoxLayout(sky_group);
        sky_vl->setSpacing(2);
        env_vl->addWidget(sky_group);

        make_env_slider(sky_group, sky_vl, "Sun Elevation",  0.f,  90.f,
                        env_params_.sky.sun_elevation, [this, push_env](float v) {
            env_params_.sky.sun_elevation = v; push_env();
        });
        make_env_slider(sky_group, sky_vl, "Sun Azimuth",    0.f, 360.f,
                        env_params_.sky.sun_azimuth, [this, push_env](float v) {
            env_params_.sky.sun_azimuth = v; push_env();
        });
        make_env_slider(sky_group, sky_vl, "Turbidity",      1.f,  10.f,
                        env_params_.sky.turbidity, [this, push_env](float v) {
            env_params_.sky.turbidity = v; push_env();
        });
        make_env_slider(sky_group, sky_vl, "Sun Intensity",  0.f,  20.f,
                        env_params_.sky.sun_intensity, [this, push_env](float v) {
            env_params_.sky.sun_intensity = v; push_env();
        });
        make_env_slider(sky_group, sky_vl, "Exposure",       0.1f,  4.f,
                        env_params_.sky.exposure, [this, push_env](float v) {
            env_params_.sky.exposure = v; push_env();
        });
        make_env_color(sky_vl, "Zenith Color",
                       env_params_.sky.zenith_r,
                       env_params_.sky.zenith_g,
                       env_params_.sky.zenith_b,
                       [this, push_env]() { push_env(); });
        make_env_color(sky_vl, "Horizon Color",
                       env_params_.sky.horizon_r,
                       env_params_.sky.horizon_g,
                       env_params_.sky.horizon_b,
                       [this, push_env]() { push_env(); });

        // ── Clouds section ────────────────────────────────────────────────
        auto* cld_group = new QGroupBox("Clouds && Fog");
        auto* cld_vl    = new QVBoxLayout(cld_group);
        cld_vl->setSpacing(2);
        env_vl->addWidget(cld_group);

        auto* cld_enabled_cb = new QCheckBox("Enable clouds");
        cld_enabled_cb->setChecked(env_params_.clouds.enabled);
        cld_vl->addWidget(cld_enabled_cb);
        connect(cld_enabled_cb, &QCheckBox::toggled, this, [this, push_env](bool v) {
            env_params_.clouds.enabled = v; push_env();
        });
        env_sync_.push_back([this, cld_enabled_cb]() {
            const QSignalBlocker block(cld_enabled_cb);
            cld_enabled_cb->setChecked(env_params_.clouds.enabled);
        });

        make_env_slider(cld_group, cld_vl, "Coverage",   0.f, 1.f,
                        env_params_.clouds.coverage, [this, push_env](float v) {
            env_params_.clouds.coverage = v; push_env();
        });
        make_env_slider(cld_group, cld_vl, "Density",    0.f, 5.f,
                        env_params_.clouds.density, [this, push_env](float v) {
            env_params_.clouds.density = v; push_env();
        });
        make_env_slider(cld_group, cld_vl, "Absorption", 0.f, 3.f,
                        env_params_.clouds.absorption, [this, push_env](float v) {
            env_params_.clouds.absorption = v; push_env();
        });
        make_env_slider(cld_group, cld_vl, "Wind Speed", 0.f, 0.1f,
                        env_params_.clouds.wind_x, [this, push_env](float v) {
            env_params_.clouds.wind_x = v; push_env();
        });
        make_env_slider(cld_group, cld_vl, "Base Alt",  -200.f, 2000.f,
                        env_params_.clouds.base_altitude, [this, push_env](float v) {
            env_params_.clouds.base_altitude = v; push_env();
        });
        make_env_slider(cld_group, cld_vl, "Top Alt",    0.f, 4000.f,
                        env_params_.clouds.top_altitude, [this, push_env](float v) {
            env_params_.clouds.top_altitude = v; push_env();
        });
        make_env_color(cld_vl, "Cloud Color",
                       env_params_.clouds.cloud_color_r,
                       env_params_.clouds.cloud_color_g,
                       env_params_.clouds.cloud_color_b,
                       [this, push_env]() { push_env(); });

        // ── Floor section ─────────────────────────────────────────────────
        auto* flo_group = new QGroupBox("Floor");
        auto* flo_vl    = new QVBoxLayout(flo_group);
        flo_vl->setSpacing(2);
        env_vl->addWidget(flo_group);

        auto* flo_enabled_cb = new QCheckBox("Enable floor");
        flo_enabled_cb->setChecked(env_params_.floor.enabled);
        flo_vl->addWidget(flo_enabled_cb);
        connect(flo_enabled_cb, &QCheckBox::toggled, this, [this, push_env](bool v) {
            env_params_.floor.enabled = v; push_env();
        });
        env_sync_.push_back([this, flo_enabled_cb]() {
            const QSignalBlocker block(flo_enabled_cb);
            flo_enabled_cb->setChecked(env_params_.floor.enabled);
        });

        make_env_slider(flo_group, flo_vl, "Y Position", -50.f, 50.f,
                        env_params_.floor.y_pos, [this, push_env](float v) {
            env_params_.floor.y_pos = v; push_env();
        });
        make_env_slider(flo_group, flo_vl, "Grid Scale", 0.05f, 5.f,
                        env_params_.floor.tile_scale, [this, push_env](float v) {
            env_params_.floor.tile_scale = v; push_env();
        });
        make_env_slider(flo_group, flo_vl, "Roughness",  0.f, 1.f,
                        env_params_.floor.roughness, [this, push_env](float v) {
            env_params_.floor.roughness = v; push_env();
        });
        make_env_slider(flo_group, flo_vl, "Metallic",   0.f, 1.f,
                        env_params_.floor.metallic, [this, push_env](float v) {
            env_params_.floor.metallic = v; push_env();
        });

        asset_detail_ = new QWidget();
        assets_bl->addWidget(asset_detail_);
        asset_detail_->setVisible(false);

        // Per-effect particle settings panel (shown/rebuilt when a particle item is selected).
        ptl_detail_ = new QWidget();
        ptl_detail_->setVisible(false);
        auto* ptl_outer = new QVBoxLayout(ptl_detail_);
        ptl_outer->setContentsMargins(0, 0, 0, 0);
        ptl_outer->setSpacing(0);
        assets_bl->addWidget(ptl_detail_);

        // Global particle budget — lives in ptl_detail_ so it's only shown for particles.
        {
            auto* brow = new QWidget;
            auto* bl   = new QHBoxLayout(brow);
            bl->setContentsMargins(0, 2, 0, 2);
            bl->addWidget(new QLabel("Max Particles"));
            particle_budget_combo_ = new QComboBox;
            particle_budget_combo_->addItem("16 MB (256K)",  qint64(16)  << 20);
            particle_budget_combo_->addItem("32 MB (512K)",  qint64(32)  << 20);
            particle_budget_combo_->addItem("64 MB (1.0M)",  qint64(64)  << 20);
            particle_budget_combo_->addItem("128 MB (2.1M)", qint64(128) << 20);
            particle_budget_combo_->addItem("256 MB (4.2M)", qint64(256) << 20);
            bl->addWidget(particle_budget_combo_, 1);
            ptl_outer->addWidget(brow);
            connect(particle_budget_combo_, QOverload<int>::of(&QComboBox::currentIndexChanged),
                    this, [this](int) {
                preview_widget_->set_particle_budget_bytes(
                    particle_budget_combo_->currentData().toLongLong());
            });
        }
        {
            auto* dl = new QVBoxLayout(asset_detail_);
            dl->setContentsMargins(0, 4, 0, 0);
            dl->setSpacing(4);

            // push_transform / push_material read live_* values (updated by
            // sliders and automation apply functions).
            auto push_transform = [this]() {
                Transform3D t;
                t.position = QVector3D{live_pos_x_, live_pos_y_, live_pos_z_};
                t.pitch = live_pitch_;
                t.yaw   = live_yaw_;
                t.roll  = live_roll_;
                t.scale = live_scale_;
                preview_widget_->set_object_transform(t);
                auto splat = splat_assets_.find(selected_object_id_);
                if (splat != splat_assets_.end()) splat->second.transform = t;
                auto mesh = mesh_assets_.find(selected_object_id_);
                if (mesh != mesh_assets_.end()) mesh->second.transform = t;
            };

            auto push_material = [this]() {
                // For single-mesh objects (primitives, single-mesh OBJs) mesh_list_
                // is hidden and currentRow() returns -1; treat that as mesh 0.
                int idx = mesh_list_ ? mesh_list_->currentRow() : 0;
                if (idx < 0) idx = 0;
                Material3D mat;
                mat.albedo    = QVector3D{live_mat_r_, live_mat_g_, live_mat_b_};
                mat.metallic  = live_mat_metallic_;
                mat.roughness = live_mat_roughness_;
                if (idx < int(mesh_materials_.size()))
                    mesh_materials_[idx] = mat;
                // Kept per object, so selecting another one and back keeps the edit.
                auto mesh = mesh_assets_.find(selected_object_id_);
                if (mesh != mesh_assets_.end()) {
                    mesh->second.materials = mesh_materials_;
                    object_materials_[selected_object_id_] = mesh_materials_;
                }
                preview_widget_->set_mesh_material(idx, mat);
            };

            sub_hdr(dl, "POSITION");
            {
                auto [s, _] = add_auto_row(dl, "X", -100, 100, 0, "Asset: Position X",
                    [this, push_transform](float v) {
                        live_pos_x_ = -100.f + v * 200.f;
                        push_transform();
                    }, 1.0, 0, true);
                sl_pos_x_ = s;
                connect(s, &QSlider::valueChanged, this, [this, s, push_transform](int) {
                    live_pos_x_ = float(s->value()); push_transform();
                });
            }
            {
                auto [s, _] = add_auto_row(dl, "Y", -100, 100, 0, "Asset: Position Y",
                    [this, push_transform](float v) {
                        live_pos_y_ = -100.f + v * 200.f;
                        push_transform();
                    }, 1.0, 0, true);
                sl_pos_y_ = s;
                connect(s, &QSlider::valueChanged, this, [this, s, push_transform](int) {
                    live_pos_y_ = float(s->value()); push_transform();
                });
            }
            {
                auto [s, _] = add_auto_row(dl, "Z", -100, 100, 0, "Asset: Position Z",
                    [this, push_transform](float v) {
                        live_pos_z_ = -100.f + v * 200.f;
                        push_transform();
                    }, 1.0, 0, true);
                sl_pos_z_ = s;
                connect(s, &QSlider::valueChanged, this, [this, s, push_transform](int) {
                    live_pos_z_ = float(s->value()); push_transform();
                });
            }

            sub_hdr(dl, "ROTATION");
            {
                auto [s, _] = add_auto_row(dl, "Pitch", -180, 180, 0, "Asset: Pitch",
                    [this, push_transform](float v) {
                        live_pitch_ = -180.f + v * 360.f;
                        push_transform();
                    }, 1.0, 0, true);
                sl_pitch_ = s;
                connect(s, &QSlider::valueChanged, this, [this, s, push_transform](int) {
                    live_pitch_ = float(s->value()); push_transform();
                });
            }
            {
                auto [s, _] = add_auto_row(dl, "Yaw", -180, 180, 0, "Asset: Yaw",
                    [this, push_transform](float v) {
                        live_yaw_ = -180.f + v * 360.f;
                        push_transform();
                    }, 1.0, 0, true);
                sl_yaw_ = s;
                connect(s, &QSlider::valueChanged, this, [this, s, push_transform](int) {
                    live_yaw_ = float(s->value()); push_transform();
                });
            }
            {
                auto [s, _] = add_auto_row(dl, "Roll", -180, 180, 0, "Asset: Roll",
                    [this, push_transform](float v) {
                        live_roll_ = -180.f + v * 360.f;
                        push_transform();
                    }, 1.0, 0, true);
                sl_roll_ = s;
                connect(s, &QSlider::valueChanged, this, [this, s, push_transform](int) {
                    live_roll_ = float(s->value()); push_transform();
                });
            }

            sub_hdr(dl, "SCALE");
            {
                auto [s, _] = add_auto_row(dl, "Scale", 1, 1000, 100, "Asset: Scale",
                    [this, push_transform](float v) {
                        live_scale_ = 0.01f + v * 9.99f;  // [0,1] → [0.01, 10]
                        push_transform();
                    }, 0.01, 2, true);
                sl_obj_scale_ = s;
                connect(s, &QSlider::valueChanged, this, [this, s, push_transform](int) {
                    live_scale_ = s->value() / 100.f; push_transform();
                });
            }

            // Shading and material apply to meshes only; splat scenes hide them.
            mesh_only_detail_ = new QWidget();
            auto* mesh_vl = new QVBoxLayout(mesh_only_detail_);
            mesh_vl->setContentsMargins(0, 0, 0, 0);
            mesh_vl->setSpacing(4);
            dl->addWidget(mesh_only_detail_);

            sub_hdr(mesh_vl, "SHADING");
            {
                auto* row = new QWidget();
                auto* rl  = new QHBoxLayout(row);
                rl->setContentsMargins(0, 0, 0, 0);
                rl->setSpacing(6);
                rl->addWidget(new QLabel("Normal mode:"));
                mesh_shading_combo_ = new QComboBox();
                mesh_shading_combo_->addItem("Phong (Smooth)");
                mesh_shading_combo_->addItem("Flat");
                mesh_shading_combo_->setCurrentIndex(0);
                connect(mesh_shading_combo_, QOverload<int>::of(&QComboBox::currentIndexChanged),
                        this, [this](int idx) {
                    if (selected_object_id_ < 0) return;
                    preview_widget_->set_mesh_flat_shading(selected_object_id_, idx == 1);
                    auto mesh = mesh_assets_.find(selected_object_id_);
                    if (mesh != mesh_assets_.end()) mesh->second.flat = idx == 1;
                });
                rl->addWidget(mesh_shading_combo_, 1);
                mesh_vl->addWidget(row);
            }

            sub_hdr(mesh_vl, "MATERIAL");
            mesh_list_ = new QListWidget;
            mesh_list_->setMaximumHeight(72);
            mesh_list_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
            mesh_vl->addWidget(mesh_list_);
            // Material albedo — color swatch replaces separate R/G/B sliders.
            {
                auto* row = new QWidget();
                auto* rl  = new QHBoxLayout(row);
                rl->setContentsMargins(0, 0, 0, 0);
                rl->setSpacing(4);
                mat_color_swatch_ = new QPushButton();
                mat_color_swatch_->setFixedSize(80, 22);
                set_swatch_color(mat_color_swatch_, live_mat_r_, live_mat_g_, live_mat_b_);
                auto* auto_cb = new QCheckBox("Auto");
                auto_cb->setStyleSheet("color: #888; font-size: 10px;");
                auto_cb->setFixedWidth(48);
                auto* mat_color_lane = make_color_lane("Material: Color", auto_cb,
                    [this, push_material, set_swatch_color](const QColor& c) {
                        live_mat_r_ = float(c.redF());
                        live_mat_g_ = float(c.greenF());
                        live_mat_b_ = float(c.blueF());
                        if (mat_color_swatch_)
                            set_swatch_color(mat_color_swatch_, live_mat_r_, live_mat_g_, live_mat_b_);
                        push_material();
                    }, false, true);
                connect(mat_color_swatch_, &QPushButton::clicked, this,
                        [this, auto_cb, push_material, set_swatch_color]() {
                    if (auto_cb->isChecked()) return;
                    QColorDialog dlg(this);
                    dlg.setOption(QColorDialog::DontUseNativeDialog);
                    dlg.setCurrentColor(
                        QColor::fromRgbF(live_mat_r_, live_mat_g_, live_mat_b_));
                    if (dlg.exec() != QDialog::Accepted) return;
                    const QColor c = dlg.selectedColor();
                    live_mat_r_ = float(c.redF());
                    live_mat_g_ = float(c.greenF());
                    live_mat_b_ = float(c.blueF());
                    set_swatch_color(mat_color_swatch_, live_mat_r_, live_mat_g_, live_mat_b_);
                    push_material();
                });
                connect(auto_cb, &QCheckBox::toggled, this,
                        [this, mat_color_lane](bool on) {
                    mat_color_lane->setVisible(on);
                    mat_color_swatch_->setEnabled(!on);
                    update_time_label(static_cast<int>(media_player_->position()));
                });
                rl->addWidget(mat_color_swatch_, 1);
                rl->addWidget(auto_cb);
                mesh_vl->addWidget(row);
            }
            {
                auto [s, _] = add_auto_row(mesh_vl, "Metallic", 0, 100, 20, "Asset: Metallic",
                    [this, push_material](float v) {
                        live_mat_metallic_ = v; push_material();
                    }, 1.0, 0, true);
                sl_mat_metallic_ = s;
                connect(s, &QSlider::valueChanged, this, [this, s, push_material](int) {
                    live_mat_metallic_ = s->value() / 100.f; push_material();
                });
            }
            {
                auto [s, _] = add_auto_row(mesh_vl, "Roughness", 0, 100, 60, "Asset: Roughness",
                    [this, push_material](float v) {
                        live_mat_roughness_ = v; push_material();
                    }, 1.0, 0, true);
                sl_mat_roughness_ = s;
                connect(s, &QSlider::valueChanged, this, [this, s, push_material](int) {
                    live_mat_roughness_ = s->value() / 100.f; push_material();
                });
            }
            connect(mesh_list_, &QListWidget::currentRowChanged, this,
                    [this, set_swatch_color](int idx) {
                if (idx < 0 || idx >= int(mesh_materials_.size())) return;
                const Material3D& m = mesh_materials_[idx];
                auto set_block = [this](QSlider* s, int v) { set_slider_quietly(s, v); };
                set_block(sl_mat_metallic_,  int(m.metallic   * 100.f));
                set_block(sl_mat_roughness_, int(m.roughness  * 100.f));
                live_mat_r_ = m.albedo.x();
                live_mat_g_ = m.albedo.y();
                live_mat_b_ = m.albedo.z();
                if (mat_color_swatch_)
                    set_swatch_color(mat_color_swatch_, live_mat_r_, live_mat_g_, live_mat_b_);
                live_mat_metallic_  = m.metallic;
                live_mat_roughness_ = m.roughness;
            });
            // Apply initial values
            push_transform();
        }

        // Music settings of the selected Gaussian splat scene (under its transform).
        splat_detail_ = new QWidget();
        splat_detail_->setVisible(false);
        assets_bl->addWidget(splat_detail_);
        {
            auto* svl = new QVBoxLayout(splat_detail_);
            svl->setContentsMargins(0, 4, 0, 0);
            svl->setSpacing(4);
            sub_hdr(svl, "SPLAT MUSIC");
            struct Row { const char* name; const char* lane; float SplatEffectParams::* field;
                         int def; const char* tip; };
            const Row rows[6] = {
                {"Scale Pulse", "Splat: Scale Pulse", &SplatEffectParams::scale_pulse, 0,
                 "The Gaussians swell with the Swell and Pulse inputs (Audio, below)."},
                {"Opacity", "Splat: Opacity", &SplatEffectParams::opacity, 100,
                 "Overall opacity of the scene."},
                {"Opacity React", "Splat: Opacity React", &SplatEffectParams::opacity_react, 0,
                 "Quiet passages fade the scene, loud ones fill it in."},
                {"Breathing", "Splat: Breathing", &SplatEffectParams::breathing, 0,
                 "The spectrum pushes the scene outward in shells: lows near the "
                 "middle, highs at the edges."},
                {"Scatter", "Splat: Scatter", &SplatEffectParams::scatter, 0,
                 "Hits throw the Gaussians apart; they drift back between hits."},
                {"Color Shift", "Splat: Color Shift", &SplatEffectParams::color_shift, 0,
                 "Hue follows the brightness of the sound; hits flash it brighter."},
            };
            for (int i = 0; i < 6; ++i) {
                const Row& r = rows[i];
                auto field = r.field;
                auto apply = [this, field](float v) {
                    auto it = splat_assets_.find(selected_object_id_);
                    if (it == splat_assets_.end()) return;
                    it->second.fx.*field = v;
                    preview_widget_->set_splat_params(it->first, it->second.fx);
                };
                auto [slider, cb] = add_auto_row(svl, r.name, 0, 100, r.def, r.lane, apply,
                                                 0.01, 2);
                slider->setToolTip(r.tip);
                splat_sliders_[i] = slider;
                connect(slider, &QSlider::valueChanged, this,
                        [apply](int v) { apply(float(v) / 100.f); });
            }
            add_audio_inputs(svl, kAudioSplats);   // shared by every splat scene
        }

        // Shared remove action for both the Remove button and the Delete key.
        auto do_remove = [this, remove_btn]() {
            auto* item = asset_browser_->currentItem();
            if (!item) return;
            const int type = item->data(Qt::UserRole).toInt();

            // Helper: remove a widget from the timeline lanes container and delete it.
            auto drop_lane = [&](QWidget* w) {
                auto* lo = static_cast<QVBoxLayout*>(lanes_container_->layout());
                if (lo) lo->removeWidget(w);
                delete w;
            };

            if (type == kAssetSplat) {
                const int obj_id = item->data(Qt::UserRole + 3).toInt();
                preview_widget_->remove_scene_object(obj_id);
                splat_assets_.erase(obj_id);
                if (selected_object_id_ == obj_id) selected_object_id_ = -1;
                asset_detail_->setVisible(false);
                splat_detail_->setVisible(false);
            } else if (type == kAssetEnvironment) {
                env_active_ = false;
                env_params_.active = false;
                preview_widget_->clear_environment();
                load_env_btn_->setEnabled(true);
                env_detail_->setVisible(false);
            } else if (type == kAssetParticle) {
                const int idx = item->data(Qt::UserRole + 1).toInt();
                particle_effects_.erase(particle_effects_.begin() + idx);
                if (idx < int(particle_automation_.size()))
                    particle_automation_.erase(particle_automation_.begin() + idx);
                // Re-index subsequent particle list items.
                for (int i = 0; i < asset_browser_->count(); ++i) {
                    auto* it = asset_browser_->item(i);
                    if (it != item && it->data(Qt::UserRole).toInt() == kAssetParticle) {
                        int old = it->data(Qt::UserRole + 1).toInt();
                        if (old > idx) it->setData(Qt::UserRole + 1, old - 1);
                    }
                }
                particle_selected_idx_ = -1;
                ptl_detail_->setVisible(false);
                load_ptl_btn_->setEnabled(
                    int(particle_effects_.size()) < kMaxParticleEffects);
                push_particle_effects();
                // Remove particle-specific color + scalar automation lanes.
                for (auto it = color_auto_entries_.begin(); it != color_auto_entries_.end(); ) {
                    if (it->is_ptl) { drop_lane(it->lane); it = color_auto_entries_.erase(it); }
                    else ++it;
                }
                for (auto it = auto_3d_entries_.begin(); it != auto_3d_entries_.end(); ) {
                    if (it->is_ptl) { drop_lane(it->widget); it = auto_3d_entries_.erase(it); }
                    else ++it;
                }
            } else {
                // Mesh or primitive: remove just this object from the scene.
                const int obj_id = item->data(Qt::UserRole + 3).toInt();
                preview_widget_->remove_scene_object(obj_id);
                mesh_assets_.erase(obj_id);
                object_materials_.erase(obj_id);
                object_mesh_names_.erase(obj_id);
                if (selected_object_id_ == obj_id) selected_object_id_ = -1;

                // Check if this is the last mesh-type item.
                bool has_other_mesh = false;
                for (int i = 0; i < asset_browser_->count(); ++i) {
                    auto* it = asset_browser_->item(i);
                    const int t = it->data(Qt::UserRole).toInt();
                    if (it != item && t != kAssetParticle && t != kAssetEnvironment
                            && t != kAssetSplat)
                        has_other_mesh = true;
                }
                if (!has_other_mesh) {
                    has_custom_scene_ = false;
                    // Remove mesh-specific automation lanes.
                    for (auto it = auto_3d_entries_.begin(); it != auto_3d_entries_.end(); ) {
                        if (it->is_mesh) { drop_lane(it->widget); it = auto_3d_entries_.erase(it); }
                        else ++it;
                    }
                    for (auto it = color_auto_entries_.begin(); it != color_auto_entries_.end(); ) {
                        if (it->is_mesh) { drop_lane(it->lane); it = color_auto_entries_.erase(it); }
                        else ++it;
                    }
                }
                asset_detail_->setVisible(false);
            }
            delete item;
            remove_btn->setEnabled(asset_browser_->currentItem() != nullptr);
        };

        connect(load_btn, &QPushButton::clicked, this, &App::open_3d_asset);
        connect(remove_btn, &QPushButton::clicked, this, do_remove);

        connect(asset_browser_, &QListWidget::itemSelectionChanged, this,
                [this, remove_btn]() {
                    auto* item = asset_browser_->currentItem();
                    const bool has = (item != nullptr);
                    remove_btn->setEnabled(has);
                    if (!has) {
                        asset_detail_->setVisible(false);
                        ptl_detail_->setVisible(false);
                        env_detail_->setVisible(false);
                        splat_detail_->setVisible(false);
                        return;
                    }
                    const int type = item->data(Qt::UserRole).toInt();
                    splat_detail_->setVisible(type == kAssetSplat);
                    mesh_only_detail_->setVisible(type != kAssetSplat);
                    if (type == kAssetSplat) {
                        ptl_detail_->setVisible(false);
                        env_detail_->setVisible(false);
                        const int obj_id = item->data(Qt::UserRole + 3).toInt();
                        selected_object_id_ = obj_id;
                        preview_widget_->set_selected_object(obj_id);
                        show_splat_settings(obj_id);
                        asset_detail_->setVisible(true);
                        asset_detail_->parentWidget()->adjustSize();
                    } else if (type == kAssetParticle) {
                        const int idx = item->data(Qt::UserRole + 1).toInt();
                        asset_detail_->setVisible(false);
                        env_detail_->setVisible(false);
                        particle_selected_idx_ = idx;
                        build_ptl_body(idx);
                        ptl_detail_->setVisible(true);
                        ptl_detail_->parentWidget()->adjustSize();
                    } else if (type == kAssetEnvironment) {
                        asset_detail_->setVisible(false);
                        ptl_detail_->setVisible(false);
                        env_detail_->setVisible(true);
                        env_detail_->parentWidget()->adjustSize();
                    } else {
                        ptl_detail_->setVisible(false);
                        env_detail_->setVisible(false);
                        const int obj_id = item->data(Qt::UserRole + 3).toInt();
                        selected_object_id_ = obj_id;
                        preview_widget_->set_selected_object(obj_id);
                        // Restore material state for this object.
                        auto mat_it = object_materials_.find(obj_id);
                        if (mat_it != object_materials_.end()) {
                            mesh_materials_ = mat_it->second;
                            const bool multi = type != kAssetPrim
                                               && int(mesh_materials_.size()) > 1;
                            if (mesh_list_) {
                                mesh_list_->blockSignals(true);
                                mesh_list_->clear();
                                if (multi) {
                                    const auto& names = object_mesh_names_[obj_id];
                                    for (const auto& n : names)
                                        mesh_list_->addItem(n);
                                }
                                mesh_list_->blockSignals(false);
                                mesh_list_->setVisible(multi);
                                if (multi) {
                                    mesh_list_->setCurrentRow(0);
                                } else if (!mesh_materials_.empty()) {
                                    const Material3D& m = mesh_materials_[0];
                                    auto set_block = [this](QSlider* s, int v) { if (s) set_slider_quietly(s, v); };
                                    set_block(sl_mat_metallic_,
                                              int(m.metallic  * 100.f));
                                    set_block(sl_mat_roughness_,
                                              int(m.roughness * 100.f));
                                    live_mat_r_ = m.albedo.x();
                                    live_mat_g_ = m.albedo.y();
                                    live_mat_b_ = m.albedo.z();
                                    live_mat_metallic_  = m.metallic;
                                    live_mat_roughness_ = m.roughness;
                                    if (mat_color_swatch_) {
                                        const QString hex =
                                            QColor::fromRgbF(live_mat_r_,
                                                             live_mat_g_,
                                                             live_mat_b_).name();
                                        mat_color_swatch_->setStyleSheet(
                                            QString("background: %1; border: 1px solid #555;"
                                                    " border-radius: 3px;").arg(hex));
                                    }
                                }
                            }
                        } else if (mesh_list_) {
                            mesh_list_->setVisible(false);
                        }
                        // The transform and shading of this object.
                        show_mesh_settings(obj_id);
                        asset_detail_->setVisible(true);
                        asset_detail_->parentWidget()->adjustSize();
                    }
                });

        // Toggle detail panel on repeated click of the same item.
        connect(asset_browser_, &QListWidget::itemClicked, this,
                [this](QListWidgetItem* item) {
                    const int type = item->data(Qt::UserRole).toInt();
                    if (type == kAssetParticle && ptl_detail_->isVisible()) {
                        ptl_detail_->setVisible(false);
                        asset_browser_->clearSelection();
                    } else if (type == kAssetEnvironment && env_detail_->isVisible()) {
                        env_detail_->setVisible(false);
                        asset_browser_->clearSelection();
                    }
                });

        auto* del_key = new QShortcut(QKeySequence::Delete, asset_browser_);
        del_key->setContext(Qt::WidgetShortcut);
        connect(del_key, &QShortcut::activated, this, do_remove);

        // Load Particle Effect → picker dialog → append to particle_effects_ + list.
        connect(load_ptl_btn_, &QPushButton::clicked, this, [this]() {
            QDialog dlg(this);
            dlg.setWindowTitle("Select Particle Effect");
            auto* dl = new QVBoxLayout(&dlg);
            auto* list = new QListWidget();
            for (const auto* name : kParticleModeNames)
                list->addItem(name);
            list->setCurrentRow(0);
            dl->addWidget(list);
            auto* btns = new QDialogButtonBox(
                QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
            dl->addWidget(btns);
            connect(btns, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
            connect(btns, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
            if (dlg.exec() != QDialog::Accepted) return;
            const int mode = list->currentRow();

            asset_browser_->setCurrentItem(add_particle_entry(default_particle_params(mode)));
        });

        // Load Primitive → picker dialog → add to scene and list.
        connect(load_prim_btn_, &QPushButton::clicked, this, [this]() {
            QDialog dlg(this);
            dlg.setWindowTitle("Select Primitive");
            auto* dl   = new QVBoxLayout(&dlg);
            auto* list = new QListWidget();
            list->addItem("● Sphere");
            list->addItem("■ Cube");
            list->setCurrentRow(0);
            dl->addWidget(list);
            auto* btns = new QDialogButtonBox(
                QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
            dl->addWidget(btns);
            connect(btns, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
            connect(btns, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
            if (dlg.exec() != QDialog::Accepted) return;
            add_primitive(list->currentRow());   // 0 = sphere, 1 = cube
        });

        connect(load_env_btn_, &QPushButton::clicked, this, &App::add_environment_entry);

        // ── LIGHTS ──────────────────────────────────────────────────────────
        auto* lights_bl = make_section(sl, "LIGHTS", false);

        light_list_ = new QListWidget();
        light_list_->setStyleSheet(
            "QListWidget { background: #1a1a1a; border: 1px solid #2a2a2a;"
            " color: #ccc; font-size: 11px; }"
            "QListWidget::item:selected { background: #2e2e2e; }");
        light_list_->setMaximumHeight(76);
        light_list_->addItem("Directional Light 1");
        light_list_->addItem("Directional Light 2");
        light_list_->addItem("Ambient Light");
        lights_bl->addWidget(light_list_);

        light_detail_ = new QWidget();
        lights_bl->addWidget(light_detail_);
        light_detail_->setVisible(false);
        {
            auto* dl = new QVBoxLayout(light_detail_);
            dl->setContentsMargins(0, 4, 0, 0);
            dl->setSpacing(4);

            light_detail_title_ = new QLabel("Directional Light 1");
            light_detail_title_->setStyleSheet(
                "color: #888; font-size: 10px; font-weight: bold; padding: 2px 0;");
            dl->addWidget(light_detail_title_);

            // Sliders update the live values for the currently selected light.
            auto push_selected_light = [this]() {
                int idx = light_list_->currentRow();
                if (idx < 0 || idx > 1) return;
                static constexpr float kPi = 3.14159265358979f;
                live_light_az_[idx]  = float(sl_light_az_->value());
                live_light_el_[idx]  = float(sl_light_el_->value());
                live_light_int_[idx] = sl_light_int_->value() / 100.f;
                float az = live_light_az_[idx] * kPi / 180.f;
                float el = live_light_el_[idx] * kPi / 180.f;
                light_configs_[idx].direction =
                    QVector3D{std::cos(el) * std::sin(az),
                              -std::sin(el),
                               std::cos(el) * std::cos(az)}.normalized();
                light_configs_[idx].color = QVector3D{
                    live_light_r_[idx], live_light_g_[idx], live_light_b_[idx]};
                light_configs_[idx].intensity = live_light_int_[idx];
                if (idx == 0) preview_widget_->set_key_light(light_configs_[0]);
                else          preview_widget_->set_fill_light(light_configs_[1]);
            };

            // Each row: label (value tooltip) | slider | auto_cb[key] | auto_cb[fill].
            // Only the active light's auto_cb is visible; both lanes always evaluate.
            struct LightRowSpec {
                const char*  section;  // non-null = emit sub-header first
                const char*  name;
                QSlider**    member;
                int min_v, max_v;
                int key_def, fill_def;
            };
            const LightRowSpec specs[] = {
                {"DIRECTION", "Azimuth",   &sl_light_az_,  -180, 180, 135, -135},
                {nullptr,     "Elevation", &sl_light_el_,   -90,  90,  35,  -35},
                {"INTENSITY", "Intensity", &sl_light_int_,    0, 800, 300,  100},
            };

            for (int pi = 0; pi < 3; ++pi) {
                const auto& sp = specs[pi];
                if (sp.section) sub_hdr(dl, sp.section);

                auto* row_lyt = new QHBoxLayout();
                auto* lbl = new QLabel(sp.name);
                lbl->setFixedWidth(84);
                lbl->setStyleSheet("color: #aaa; font-size: 11px;");
                lbl->setToolTip(QString::number(sp.key_def));

                auto* slider = new QSlider(Qt::Horizontal);
                slider->setRange(sp.min_v, sp.max_v);
                slider->setValue(sp.key_def);
                slider->setStyleSheet(slider_style);
                *sp.member = slider;

                connect(slider, &QSlider::valueChanged, lbl,
                        [lbl](int v) { lbl->setToolTip(QString::number(v)); });
                connect(slider, &QSlider::valueChanged, this,
                        [this, push_selected_light](int) { push_selected_light(); });

                row_lyt->addWidget(lbl);
                row_lyt->addWidget(slider);

                // One auto_cb per light; only the selected light's cb is shown.
                const QString prefixes[2] = {"Directional Light 1: ", "Directional Light 2: "};
                for (int li = 0; li < 2; ++li) {
                    auto* auto_cb = new QCheckBox("Auto");
                    auto_cb->setStyleSheet(auto_style);
                    auto_cb->setFixedWidth(46);
                    auto_cb->setVisible(li == 0);
                    light_param_auto_cb_[pi][li] = auto_cb;
                    row_lyt->addWidget(auto_cb);

                    int li_cap = li, pi_cap = pi;
                    auto* lane = make_3d_lane(
                        prefixes[li] + sp.name, auto_cb,
                        [this, li_cap, pi_cap](float v) {
                            static constexpr float kPi = 3.14159265358979f;
                            int i = li_cap;
                            switch (pi_cap) {
                            case 0: live_light_az_[i]  = -180.f + v * 360.f; break;
                            case 1: live_light_el_[i]  = -90.f  + v * 180.f; break;
                            case 2: live_light_int_[i] = v * 8.f;             break;
                            }
                            float az = live_light_az_[i] * kPi / 180.f;
                            float el = live_light_el_[i] * kPi / 180.f;
                            light_configs_[i].direction =
                                QVector3D{std::cos(el) * std::sin(az),
                                          -std::sin(el),
                                           std::cos(el) * std::cos(az)}.normalized();
                            light_configs_[i].color = QVector3D{
                                live_light_r_[i], live_light_g_[i], live_light_b_[i]};
                            light_configs_[i].intensity = live_light_int_[i];
                            if (i == 0) preview_widget_->set_key_light(light_configs_[0]);
                            else        preview_widget_->set_fill_light(light_configs_[1]);
                        });

                    connect(auto_cb, &QCheckBox::toggled, this,
                            [this, lane](bool checked) {
                                lane->setVisible(checked);
                                update_time_label(
                                    static_cast<int>(media_player_->position()));
                            });
                }

                dl->addLayout(row_lyt);
            }

            // Light color — swatch + per-light auto lanes.
            sub_hdr(dl, "COLOR");
            {
                auto* row = new QWidget();
                auto* rl  = new QHBoxLayout(row);
                rl->setContentsMargins(0, 0, 0, 0);
                rl->setSpacing(4);
                light_color_swatch_ = new QPushButton();
                light_color_swatch_->setFixedSize(80, 22);
                set_swatch_color(light_color_swatch_,
                                 live_light_r_[0], live_light_g_[0], live_light_b_[0]);
                rl->addWidget(light_color_swatch_, 1);

                const QString lc_prefixes[2] = {
                    "Directional Light 1: Color", "Directional Light 2: Color"};
                for (int li = 0; li < 2; ++li) {
                    light_color_auto_cb_[li] = new QCheckBox("Auto");
                    light_color_auto_cb_[li]->setStyleSheet(auto_style);
                    light_color_auto_cb_[li]->setFixedWidth(46);
                    light_color_auto_cb_[li]->setVisible(li == 0);
                    rl->addWidget(light_color_auto_cb_[li]);
                    light_color_lane_[li] = make_color_lane(
                        lc_prefixes[li], light_color_auto_cb_[li],
                        [this, li, set_swatch_color](const QColor& c) {
                            live_light_r_[li] = float(c.redF());
                            live_light_g_[li] = float(c.greenF());
                            live_light_b_[li] = float(c.blueF());
                            if (light_color_swatch_ && light_list_->currentRow() == li)
                                set_swatch_color(light_color_swatch_,
                                                 live_light_r_[li], live_light_g_[li],
                                                 live_light_b_[li]);
                            light_configs_[li].color = QVector3D{
                                live_light_r_[li], live_light_g_[li], live_light_b_[li]};
                            if (li == 0) preview_widget_->set_key_light(light_configs_[0]);
                            else         preview_widget_->set_fill_light(light_configs_[1]);
                        });
                    connect(light_color_auto_cb_[li], &QCheckBox::toggled, this,
                            [this, li](bool on) {
                        light_color_lane_[li]->setVisible(on);
                        light_color_swatch_->setEnabled(!on);
                        update_time_label(static_cast<int>(media_player_->position()));
                    });
                }
                dl->addWidget(row);

                connect(light_color_swatch_, &QPushButton::clicked, this,
                        [this, set_swatch_color, push_selected_light]() {
                    const int idx = light_list_->currentRow();
                    if (idx < 0 || idx > 1) return;
                    if (light_color_auto_cb_[idx]->isChecked()) return;
                    QColorDialog dlg(this);
                    dlg.setOption(QColorDialog::DontUseNativeDialog);
                    dlg.setCurrentColor(QColor::fromRgbF(
                        live_light_r_[idx], live_light_g_[idx], live_light_b_[idx]));
                    if (dlg.exec() != QDialog::Accepted) return;
                    const QColor c = dlg.selectedColor();
                    live_light_r_[idx] = float(c.redF());
                    live_light_g_[idx] = float(c.greenF());
                    live_light_b_[idx] = float(c.blueF());
                    set_swatch_color(light_color_swatch_,
                                     live_light_r_[idx], live_light_g_[idx],
                                     live_light_b_[idx]);
                    push_selected_light();
                });
            }
        }

        // Ambient light detail panel — shown when "Ambient Light" is selected.
        ambient_detail_ = new QWidget();
        lights_bl->addWidget(ambient_detail_);
        ambient_detail_->setVisible(false);
        {
            auto* dl = new QVBoxLayout(ambient_detail_);
            dl->setContentsMargins(0, 4, 0, 0);
            dl->setSpacing(4);

            auto* title = new QLabel("Ambient Light");
            title->setStyleSheet(
                "color: #888; font-size: 10px; font-weight: bold; padding: 2px 0;");
            dl->addWidget(title);

            auto push_ambient = [this]() {
                preview_widget_->set_ambient_light(
                    QVector3D{live_ambient_r_, live_ambient_g_, live_ambient_b_},
                    live_ambient_int_);
            };

            sub_hdr(dl, "COLOR");
            {
                auto* row = new QWidget();
                auto* rl  = new QHBoxLayout(row);
                rl->setContentsMargins(0, 0, 0, 0);
                rl->setSpacing(4);
                ambient_color_swatch_ = new QPushButton();
                ambient_color_swatch_->setFixedSize(80, 22);
                set_swatch_color(ambient_color_swatch_,
                                 live_ambient_r_, live_ambient_g_, live_ambient_b_);
                auto* auto_cb = new QCheckBox("Auto");
                auto_cb->setStyleSheet("color: #888; font-size: 10px;");
                auto_cb->setFixedWidth(48);
                auto* amb_color_lane = make_color_lane("Ambient: Color", auto_cb,
                    [this, push_ambient, set_swatch_color](const QColor& c) {
                        live_ambient_r_ = float(c.redF());
                        live_ambient_g_ = float(c.greenF());
                        live_ambient_b_ = float(c.blueF());
                        if (ambient_color_swatch_)
                            set_swatch_color(ambient_color_swatch_,
                                             live_ambient_r_, live_ambient_g_, live_ambient_b_);
                        push_ambient();
                    });
                connect(ambient_color_swatch_, &QPushButton::clicked, this,
                        [this, auto_cb, push_ambient, set_swatch_color]() {
                    if (auto_cb->isChecked()) return;
                    QColorDialog dlg(this);
                    dlg.setOption(QColorDialog::DontUseNativeDialog);
                    dlg.setCurrentColor(QColor::fromRgbF(
                        live_ambient_r_, live_ambient_g_, live_ambient_b_));
                    if (dlg.exec() != QDialog::Accepted) return;
                    const QColor c = dlg.selectedColor();
                    live_ambient_r_ = float(c.redF());
                    live_ambient_g_ = float(c.greenF());
                    live_ambient_b_ = float(c.blueF());
                    set_swatch_color(ambient_color_swatch_,
                                     live_ambient_r_, live_ambient_g_, live_ambient_b_);
                    push_ambient();
                });
                connect(auto_cb, &QCheckBox::toggled, this,
                        [this, amb_color_lane](bool on) {
                    amb_color_lane->setVisible(on);
                    ambient_color_swatch_->setEnabled(!on);
                    update_time_label(static_cast<int>(media_player_->position()));
                });
                rl->addWidget(ambient_color_swatch_, 1);
                rl->addWidget(auto_cb);
                dl->addWidget(row);
            }
            sub_hdr(dl, "INTENSITY");
            {
                auto [s, _] = add_auto_row(dl, "Intensity", 0, 100, 3,
                    "Ambient: Intensity",
                    [this, push_ambient](float v) { live_ambient_int_ = v; push_ambient(); });
                sl_ambient_int_ = s;
                connect(s, &QSlider::valueChanged, this, [this, s, push_ambient](int) {
                    live_ambient_int_ = s->value() / 100.f; push_ambient();
                });
            }
            push_ambient();
        }

        connect(light_list_, &QListWidget::currentRowChanged, this,
                [this, set_swatch_color](int idx) {
                    light_detail_->setVisible(false);
                    ambient_detail_->setVisible(false);
                    preview_widget_->set_selected_light((idx == 0 || idx == 1) ? idx : -1);

                    if (idx == 2) {
                        ambient_detail_->setVisible(true);
                        return;
                    }
                    if (idx < 0 || idx > 1) return;

                    const Light3D& lc = light_configs_[idx];
                    light_detail_title_->setText(
                        idx == 0 ? "Directional Light 1" : "Directional Light 2");
                    static constexpr float kPi = 3.14159265358979f;
                    float el_rad = -std::asin(std::clamp(lc.direction.y(), -1.f, 1.f));
                    float az_rad =  std::atan2(lc.direction.x(), lc.direction.z());
                    int el_deg = int(std::round(el_rad * 180.f / kPi));
                    int az_deg = int(std::round(az_rad * 180.f / kPi));
                    set_slider_quietly(sl_light_az_, az_deg);
                    set_slider_quietly(sl_light_el_, el_deg);
                    set_slider_quietly(sl_light_int_, int(std::lround(lc.intensity * 100.f)));
                    // Update color swatch to this light's current color.
                    if (light_color_swatch_)
                        set_swatch_color(light_color_swatch_,
                                         lc.color.x(), lc.color.y(), lc.color.z());
                    live_light_r_[idx] = lc.color.x();
                    live_light_g_[idx] = lc.color.y();
                    live_light_b_[idx] = lc.color.z();
                    for (int pi = 0; pi < 3; ++pi) {
                        light_param_auto_cb_[pi][0]->setVisible(idx == 0);
                        light_param_auto_cb_[pi][1]->setVisible(idx == 1);
                    }
                    // Show only the selected light's color auto_cb.
                    if (light_color_auto_cb_[0]) {
                        light_color_auto_cb_[0]->setVisible(idx == 0);
                        light_color_auto_cb_[1]->setVisible(idx == 1);
                    }
                    light_detail_->setVisible(true);
                });

        // ── 3D EFFECTS ───────────────────────────────────────────────────────
        auto* fx3d_bl = make_section(sl, "3D EFFECTS", false);

        auto add_fx3d_row = [&](const char* name,
                                float Effect3DParams::* field,
                                const QString& lane_lbl) {
            auto [slider, _] = add_auto_row(fx3d_bl, name, 0, 100, 0, lane_lbl,
                [this, field](float v) {
                    effect_3d_params_.*field = v;
                    preview_widget_->set_effect_3d_params(effect_3d_params_);
                });
            effect_3d_params_.*field = 0.f;
            fx3d_sliders_.push_back({lane_lbl, slider});
            connect(slider, &QSlider::valueChanged, this, [this, slider, field](int) {
                effect_3d_params_.*field = slider->value() / 100.f;
                preview_widget_->set_effect_3d_params(effect_3d_params_);
            });
        };

        add_fx3d_row("Pulse",         &Effect3DParams::pulse_amount,      "3D: Pulse");
        add_fx3d_row("Displacement",  &Effect3DParams::disp_scale,        "3D: Displacement");
        add_fx3d_row("Camera Shake",  &Effect3DParams::shake_amount,       "3D: Camera Shake");
        add_fx3d_row("Emissive",      &Effect3DParams::emissive_intensity,  "3D: Emissive");
        add_fx3d_row("Roughness",     &Effect3DParams::roughness_amount,   "3D: Roughness");
        add_fx3d_row("Fill Light",    &Effect3DParams::fill_light_intensity,"3D: Fill Light");
        add_audio_inputs(fx3d_bl, kAudioScene);
        {   // The whole 3D scene (objects, splats, particles, branches, fluid) over the picture.
            auto* hdr = new QLabel("Scene over the picture");
            hdr->setToolTip("Blends the whole 3D scene (objects, splats, particles, branches and "
                            "fluid) over the picture behind it, e.g. only where a Model Depth "
                            "mask says the picture is far.");
            hdr->setStyleSheet("color: #888; font-size: 10px; padding-top: 4px;");
            fx3d_bl->addWidget(hdr);
            add_comp_row(fx3d_bl, nullptr, kCompScene, false, slider_style);
        }

    }

    // ── 2D EFFECTS ──────────────────────────────────────────────────────────
    build_preferences();   // holds the project's audio band settings
    {
        auto* parameter_layout = make_section(panel_vbox, "2D EFFECTS", false);
        parameter_layout->setContentsMargins(10, 10, 14, 10);
        parameter_layout->setSpacing(6);

        struct EffectSpec {
            const char*           name;
            int                   effect_index;
            float EffectParams::* field;
            float EffectParams::* feedback_field;
        };
        const EffectSpec specs[] = {
            {"Wave Warp",         FX_WAVE,         &EffectParams::wave_intensity,         &EffectParams::wave_feedback},
            {"Displacement Warp", FX_DISPLACEMENT, &EffectParams::displacement_intensity, &EffectParams::displacement_feedback},
            {"Perlin Warp",       FX_PERLIN,       &EffectParams::perlin_intensity,       &EffectParams::perlin_feedback},
            {"Barrel Lens",       FX_BARREL,       &EffectParams::barrel_intensity,       &EffectParams::barrel_feedback},
            {"Ripple",            FX_RIPPLE,       &EffectParams::ripple_intensity,       &EffectParams::ripple_feedback},
            {"Polar Warp",        FX_POLAR,        &EffectParams::polar_intensity,        &EffectParams::polar_feedback},
            {"Kaleidoscope",      FX_KALEIDOSCOPE, &EffectParams::kaleidoscope_intensity, &EffectParams::kaleidoscope_feedback},
            {"Pixelate",          FX_PIXELATE,     &EffectParams::pixelate_intensity,     &EffectParams::pixelate_feedback},
            {"Zoom Pulse",        FX_ZOOM,         &EffectParams::zoom_intensity,         &EffectParams::zoom_feedback},
            {"Hue Shift",         FX_HUE_SHIFT,    &EffectParams::hue_shift_intensity,    &EffectParams::hue_shift_feedback},
            {"Saturation",        FX_SATURATION,   &EffectParams::saturation_intensity,   &EffectParams::saturation_feedback},
            {"Brightness",        FX_BRIGHTNESS,   &EffectParams::brightness_intensity,   &EffectParams::brightness_feedback},
            {"Posterize",         FX_POSTERIZE,     &EffectParams::posterize_intensity,    &EffectParams::posterize_feedback},
            {"Solarize",          FX_SOLARIZE,     &EffectParams::solarize_intensity,     &EffectParams::solarize_feedback},
            {"Invert",            FX_INVERT,       &EffectParams::invert_intensity,       &EffectParams::invert_feedback},
            {"Duotone",           FX_DUOTONE,      &EffectParams::duotone_intensity,      &EffectParams::duotone_feedback},
            {"Channel Swap",      FX_CHANNEL_SWAP, &EffectParams::channel_swap_intensity, &EffectParams::channel_swap_feedback},
            {"Glow",              FX_GLOW,         &EffectParams::glow_intensity,         &EffectParams::glow_feedback},
            {"Edge Glow",         FX_EDGE_GLOW,    &EffectParams::edge_glow_intensity,    &EffectParams::edge_glow_feedback},
            {"Emboss",            FX_EMBOSS,       &EffectParams::emboss_intensity,       &EffectParams::emboss_feedback},
            {"Erode / Dilate",    FX_MORPH,        &EffectParams::morph_intensity,        &EffectParams::morph_feedback},
            {"Scanlines",         FX_SCANLINES,    &EffectParams::scanline_intensity,     &EffectParams::scanline_feedback},
            {"Vignette",          FX_VIGNETTE,     &EffectParams::vignette_intensity,     &EffectParams::vignette_feedback},
            {"Chroma Split",      FX_CHROMATIC,    &EffectParams::chromatic_intensity,    &EffectParams::chromatic_feedback},
            {"Film Grain",        FX_FILM_GRAIN,   &EffectParams::film_grain_intensity,   &EffectParams::film_grain_feedback},
            {"Glitch",            FX_GLITCH,       &EffectParams::glitch_intensity,       &EffectParams::glitch_feedback},
            {"Trails",            FX_TRAILS,       &EffectParams::feedback_intensity,     nullptr},
            {"Twist",             FX_TWIST,        &EffectParams::twist_intensity,        &EffectParams::twist_feedback},
            {"Shatter",           FX_SHATTER,      &EffectParams::shatter_intensity,      &EffectParams::shatter_feedback},
            {"Mirror",            FX_MIRROR,       &EffectParams::mirror_intensity,       &EffectParams::mirror_feedback},
            {"Tunnel",            FX_TUNNEL,       &EffectParams::tunnel_intensity,       &EffectParams::tunnel_feedback},
        };

        std::array<QWidget*, FX_COUNT> effect_panels{};

        {
            auto* row = new QHBoxLayout();
            auto* label = new QLabel("Warp Scale");
            label->setFixedWidth(70);
            label->setStyleSheet("color: #aaa; font-size: 11px;");
            auto* slider = new QSlider(Qt::Horizontal);
            slider->setRange(10, 400);
            slider->setValue(100);
            slider->setStyleSheet(slider_style);
            warp_scale_slider_ = slider;
            row->addWidget(label);
            row->addWidget(slider);
            parameter_layout->addLayout(row);
            connect(slider, &QSlider::valueChanged, this, [this](int v) {
                effect_params_.warp_scale = v / 100.f;
                update_time_label(static_cast<int>(media_player_->position()));
            });
        }

        auto make_lane = [&](const QString& lbl, float EffectParams::* fld, QCheckBox* eff_cb) {
            auto* lane = new AutomationLaneWidget(lbl, lanes_container_);
            lane->setVisible(false);
            static_cast<QVBoxLayout*>(lanes_container_->layout())->addWidget(lane);
            automation_entries_.push_back({lane, fld, eff_cb});
            connect(lane, &AutomationLaneWidget::lane_changed, this, [this]() {
                update_time_label(static_cast<int>(media_player_->position()));
            });
            return lane;
        };

        // Automatable extra parameter row (label | slider | Auto) for an effect
        // panel. Field = slider value × scale; the lane's [0,1] maps onto the
        // slider's [lo,hi] (rounded when `integral`). Registered in fx_extras_
        // for save/load.
        struct FxExtraSpec {
            const char* key; const char* lbl; int lo, hi, def; float scale; bool integral;
            float EffectParams::* field; const char* tip;
            // For a parameter that is not a plain EffectParams member (a mask's).
            std::function<float&(EffectParams&)> ref{};
        };
        auto add_fx_extras = [&](QVBoxLayout* rows_l, QCheckBox* eff_cb, const char* group,
                                 const QString& lane_prefix,
                                 std::initializer_list<FxExtraSpec> specs_in) {
            for (const FxExtraSpec& e : specs_in) {
                auto* row = new QHBoxLayout();
                auto* label = new QLabel(e.lbl);
                label->setFixedWidth(72);
                FitRowLabel(label);
                auto* slider = new QSlider(Qt::Horizontal);
                slider->setRange(e.lo, e.hi);
                slider->setValue(e.def);
                slider->setStyleSheet(slider_style);
                slider->setToolTip(e.tip);
                auto* auto_cb = new QCheckBox("Auto");
                auto_cb->setStyleSheet(
                    "QCheckBox { color: #555; font-size: 9px; }"
                    "QCheckBox::indicator { width: 10px; height: 10px; }");
                auto_cb->setFixedWidth(46);
                row->addWidget(label);
                row->addWidget(slider);
                row->addWidget(auto_cb);
                rows_l->addLayout(row);

                const auto  member = e.field;
                const std::function<float&(EffectParams&)> field = e.ref
                    ? e.ref
                    : std::function<float&(EffectParams&)>(
                          [member](EffectParams& p) -> float& { return p.*member; });
                const float scale = e.scale;
                const int   lo = e.lo, hi = e.hi;
                const bool  integral = e.integral;
                connect(slider, &QSlider::valueChanged, this, [this, field, scale, auto_cb](int v) {
                    if (auto_cb->isChecked()) return;
                    field(effect_params_) = v * scale;
                    update_time_label(static_cast<int>(media_player_->position()));
                });
                auto* lane = new AutomationLaneWidget(lane_prefix + ": " + e.lbl,
                                                      lanes_container_);
                lane->setVisible(false);
                static_cast<QVBoxLayout*>(lanes_container_->layout())->addWidget(lane);
                connect(lane, &AutomationLaneWidget::lane_changed, this, [this]() {
                    update_time_label(static_cast<int>(media_player_->position()));
                });
                auto_3d_entries_.push_back({lane, auto_cb,
                    [this, field, scale, lo, hi, integral](float v) {
                        float raw = float(lo) + std::clamp(v, 0.f, 1.f) * float(hi - lo);
                        if (integral) raw = std::round(raw);
                        field(effect_params_) = raw * scale;
                    }});
                connect(auto_cb, &QCheckBox::toggled, this,
                        [this, lane, slider, eff_cb, field, scale](bool on) {
                            lane->setVisible(on && eff_cb->isChecked());
                            slider->setEnabled(!on);
                            if (!on) field(effect_params_) = slider->value() * scale;
                            update_time_label(static_cast<int>(media_player_->position()));
                        });
                connect(eff_cb, &QCheckBox::toggled, lane, [lane, auto_cb](bool on) {
                    lane->setVisible(on && auto_cb->isChecked());
                });
                fx_extras_.push_back({group, e.key, slider, auto_cb, lane, e.def});
            }
        };
        auto find_extra = [this](const char* group, const char* key) -> FxExtra& {
            for (auto& x : fx_extras_)
                if (x.group == group && x.key == key) return x;
            Q_UNREACHABLE();
        };

        for (const auto& spec : specs) {
            // A plain QCheckBox header + collapsible QWidget avoids the empty
            // frame that QGroupBox draws regardless of flat/margin settings.
            auto* checkbox = new QCheckBox(spec.name);
            checkbox->setChecked(false);
            checkbox->setStyleSheet(
                "QCheckBox { color: #ccc; font-size: 11px; padding: 2px 0; }"
                "QCheckBox::indicator { width: 13px; height: 13px; }");

            auto* rows_widget = new QWidget();
            rows_widget->setVisible(false);
            auto* rows_layout = new QVBoxLayout(rows_widget);
            rows_layout->setContentsMargins(8, 2, 4, 4);
            rows_layout->setSpacing(4);

            struct RowResult { QSlider* slider; QCheckBox* auto_cb; };
            auto add_row = [&](const char* label_text, int default_value) -> RowResult {
                auto* row_layout = new QHBoxLayout();
                auto* label = new QLabel(label_text);
                label->setFixedWidth(60);
                label->setStyleSheet("color: #aaa; font-size: 11px;");
                auto* slider = new QSlider(Qt::Horizontal);
                slider->setRange(0, 100);
                slider->setValue(default_value);
                slider->setStyleSheet(slider_style);
                auto* auto_cb = new QCheckBox("Auto");
                auto_cb->setStyleSheet(
                    "QCheckBox { color: #555; font-size: 9px; }"
                    "QCheckBox::indicator { width: 10px; height: 10px; }");
                auto_cb->setFixedWidth(46);
                row_layout->addWidget(label);
                row_layout->addWidget(slider);
                row_layout->addWidget(auto_cb);
                rows_layout->addLayout(row_layout);
                return {slider, auto_cb};
            };

            auto [intensity_slider, intensity_auto_cb] = add_row("Intensity", 50);
            QSlider*   feedback_slider  = nullptr;
            QCheckBox* feedback_auto_cb = nullptr;
            if (spec.feedback_field) {
                auto [fs, fac] = add_row("Feedback", 0);
                feedback_slider  = fs;
                feedback_auto_cb = fac;
            }
            add_audio_inputs(rows_layout, spec.effect_index);

            auto* intensity_lane = make_lane(QString(spec.name), spec.field, checkbox);
            AutomationLaneWidget* feedback_lane = nullptr;
            if (spec.feedback_field && feedback_slider)
                feedback_lane = make_lane(
                    QString("%1 Feedback").arg(spec.name), spec.feedback_field, checkbox);

            connect(checkbox, &QCheckBox::toggled, rows_widget, &QWidget::setVisible);

            auto field = spec.field;
            if (field) {
                connect(checkbox, &QCheckBox::toggled, this,
                        [this, intensity_slider, intensity_auto_cb, intensity_lane,
                         feedback_lane, feedback_auto_cb, field](bool checked) {
                            intensity_lane->setVisible(checked && intensity_auto_cb->isChecked());
                            if (feedback_lane && feedback_auto_cb)
                                feedback_lane->setVisible(checked && feedback_auto_cb->isChecked());
                            if (!checked)
                                effect_params_.*field = 0.f;
                            else if (!intensity_auto_cb->isChecked())
                                effect_params_.*field = intensity_slider->value() / 100.f;
                            update_time_label(static_cast<int>(media_player_->position()));
                        });
                connect(intensity_slider, &QSlider::valueChanged, this,
                        [this, checkbox, intensity_slider, field](int) {
                            if (checkbox->isChecked()) {
                                effect_params_.*field = intensity_slider->value() / 100.f;
                                update_time_label(static_cast<int>(media_player_->position()));
                            }
                        });
            }
            auto fb_field = spec.feedback_field;
            if (fb_field && feedback_slider) {
                connect(feedback_slider, &QSlider::valueChanged, this,
                        [this, feedback_slider, feedback_auto_cb, fb_field](int) {
                            if (!feedback_auto_cb || !feedback_auto_cb->isChecked()) {
                                effect_params_.*fb_field = feedback_slider->value() / 100.f;
                                update_time_label(static_cast<int>(media_player_->position()));
                            }
                        });
            }

            // Automation checkbox connections
            connect(intensity_auto_cb, &QCheckBox::toggled, this,
                    [this, intensity_lane, intensity_slider, checkbox, field](bool checked) {
                        intensity_lane->setVisible(checked && checkbox->isChecked());
                        intensity_slider->setEnabled(!checked);
                        if (!checked)
                            effect_params_.*field = intensity_slider->value() / 100.f;
                        update_time_label(static_cast<int>(media_player_->position()));
                    });
            if (feedback_auto_cb && feedback_lane) {
                connect(feedback_auto_cb, &QCheckBox::toggled, this,
                        [this, feedback_lane, feedback_slider, checkbox, fb_field](bool checked) {
                            feedback_lane->setVisible(checked && checkbox->isChecked());
                            feedback_slider->setEnabled(!checked);
                            if (!checked)
                                effect_params_.*fb_field = feedback_slider->value() / 100.f;
                            update_time_label(static_cast<int>(media_player_->position()));
                        });
            }

            effect_widgets_[spec.effect_index] = {
                checkbox,
                intensity_slider, intensity_auto_cb, intensity_lane,
                feedback_slider, feedback_auto_cb, feedback_lane,
                nullptr, nullptr, nullptr
            };

            auto* panel = new QWidget();
            auto* panel_layout = new QVBoxLayout(panel);
            panel_layout->setContentsMargins(0, 0, 0, 0);
            panel_layout->setSpacing(0);
            panel_layout->addWidget(checkbox);
            panel_layout->addWidget(rows_widget);
            effect_panels[spec.effect_index] = panel;
        }

        struct FractalRow { QSlider* slider; QCheckBox* auto_cb; AutomationLaneWidget* lane; };
        auto make_fractal_section = [&](int effect_index, const char* name,
            float EffectParams::* int_fld,
            float EffectParams::* fb_fld,
            float EffectParams::* sc_fld,
            auto extra_rows_fn)
            -> QWidget* {

            auto* cb = new QCheckBox(name);
            cb->setChecked(false);
            cb->setStyleSheet(
                "QCheckBox { color: #ccc; font-size: 11px; padding: 2px 0; }"
                "QCheckBox::indicator { width: 13px; height: 13px; }");

            auto* rows_w  = new QWidget();
            rows_w->setVisible(false);
            auto* rows_l  = new QVBoxLayout(rows_w);
            rows_l->setContentsMargins(8, 2, 4, 4);
            rows_l->setSpacing(4);

            auto add_row3 = [&](const char* lbl, int def) -> FractalRow {
                auto* row = new QHBoxLayout();
                auto* label = new QLabel(lbl);
                label->setFixedWidth(60);
                label->setStyleSheet("color: #aaa; font-size: 11px;");
                auto* slider = new QSlider(Qt::Horizontal);
                slider->setRange(0, 100);
                slider->setValue(def);
                slider->setStyleSheet(slider_style);
                auto* auto_cb = new QCheckBox("Auto");
                auto_cb->setStyleSheet(
                    "QCheckBox { color: #555; font-size: 9px; }"
                    "QCheckBox::indicator { width: 10px; height: 10px; }");
                auto_cb->setFixedWidth(46);
                row->addWidget(label);
                row->addWidget(slider);
                row->addWidget(auto_cb);
                rows_l->addLayout(row);
                return {slider, auto_cb, nullptr};  // lane set below
            };

            auto [int_sl,  int_au,  int_lane_placeholder]  = add_row3("Intensity", 50);
            auto [fb_sl,   fb_au,   fb_lane_placeholder]   = add_row3("Feedback",  0);
            auto [sc_sl,   sc_au,   sc_lane_placeholder]   = add_row3("Scale",     50);

            extra_rows_fn(rows_l, cb);
            add_audio_inputs(rows_l, effect_index);

            auto* int_lane = make_lane(QString(name),                   int_fld, cb);
            auto* fb_lane  = make_lane(QString("%1 Feedback").arg(name), fb_fld, cb);
            auto* sc_lane  = make_lane(QString("%1 Scale").arg(name),    sc_fld, cb);

            effect_widgets_[effect_index] = {
                cb,
                int_sl, int_au, int_lane,
                fb_sl, fb_au, fb_lane,
                sc_sl, sc_au, sc_lane
            };

            connect(cb, &QCheckBox::toggled, rows_w, &QWidget::setVisible);
            connect(cb, &QCheckBox::toggled, this,
                [this, int_sl, int_au, int_lane, fb_sl, fb_au, fb_lane,
                 sc_sl, sc_au, sc_lane, int_fld, fb_fld, sc_fld](bool checked) {
                    int_lane->setVisible(checked && int_au->isChecked());
                    fb_lane->setVisible(checked && fb_au->isChecked());
                    sc_lane->setVisible(checked && sc_au->isChecked());
                    if (!checked) {
                        effect_params_.*int_fld = 0.f;
                        effect_params_.*fb_fld  = 0.f;
                    } else {
                        if (!int_au->isChecked()) effect_params_.*int_fld = int_sl->value() / 100.f;
                        if (!fb_au->isChecked())  effect_params_.*fb_fld  = fb_sl->value()  / 100.f;
                        if (!sc_au->isChecked())  effect_params_.*sc_fld  = sc_sl->value()  / 100.f;
                    }
                    update_time_label(static_cast<int>(media_player_->position()));
                });
            connect(int_sl, &QSlider::valueChanged, this,
                [this, cb, int_sl, int_au, int_fld](int) {
                    if (cb->isChecked() && !int_au->isChecked()) {
                        effect_params_.*int_fld = int_sl->value() / 100.f;
                        update_time_label(static_cast<int>(media_player_->position()));
                    }
                });
            connect(fb_sl, &QSlider::valueChanged, this,
                [this, fb_sl, fb_au, fb_fld](int) {
                    if (!fb_au->isChecked()) {
                        effect_params_.*fb_fld = fb_sl->value() / 100.f;
                        update_time_label(static_cast<int>(media_player_->position()));
                    }
                });
            connect(sc_sl, &QSlider::valueChanged, this,
                [this, cb, sc_sl, sc_au, sc_fld](int) {
                    if (cb->isChecked() && !sc_au->isChecked()) {
                        effect_params_.*sc_fld = sc_sl->value() / 100.f;
                        update_time_label(static_cast<int>(media_player_->position()));
                    }
                });
            connect(int_au, &QCheckBox::toggled, this,
                [this, int_lane, int_sl, cb, int_fld](bool checked) {
                    int_lane->setVisible(checked && cb->isChecked());
                    int_sl->setEnabled(!checked);
                    if (!checked) effect_params_.*int_fld = int_sl->value() / 100.f;
                    update_time_label(static_cast<int>(media_player_->position()));
                });
            connect(fb_au, &QCheckBox::toggled, this,
                [this, fb_lane, fb_sl, cb, fb_fld](bool checked) {
                    fb_lane->setVisible(checked && cb->isChecked());
                    fb_sl->setEnabled(!checked);
                    if (!checked) effect_params_.*fb_fld = fb_sl->value() / 100.f;
                    update_time_label(static_cast<int>(media_player_->position()));
                });
            connect(sc_au, &QCheckBox::toggled, this,
                [this, sc_lane, sc_sl, cb, sc_fld](bool checked) {
                    sc_lane->setVisible(checked && cb->isChecked());
                    sc_sl->setEnabled(!checked);
                    if (!checked) effect_params_.*sc_fld = sc_sl->value() / 100.f;
                    update_time_label(static_cast<int>(media_player_->position()));
                });

            auto* panel = new QWidget();
            auto* pl = new QVBoxLayout(panel);
            pl->setContentsMargins(0, 0, 0, 0);
            pl->setSpacing(0);
            pl->addWidget(cb);
            pl->addWidget(rows_w);
            return panel;
        };

        effect_panels[FX_JULIA] = make_fractal_section(FX_JULIA, "Julia Set",
            &EffectParams::julia_intensity,
            &EffectParams::julia_feedback,
            &EffectParams::julia_scale,
            [&](QVBoxLayout* rows_l, QCheckBox* /*cb*/) {
                auto add_cx_row = [&](const char* lbl, int imin, int imax, int idef,
                                      float EffectParams::* fld) -> QSlider* {
                    auto* row = new QHBoxLayout();
                    auto* label = new QLabel(lbl);
                    label->setFixedWidth(60);
                    label->setStyleSheet("color: #aaa; font-size: 11px;");
                    auto* slider = new QSlider(Qt::Horizontal);
                    slider->setRange(imin, imax);
                    slider->setValue(idef);
                    slider->setStyleSheet(slider_style);
                    row->addWidget(label);
                    row->addWidget(slider);
                    rows_l->addLayout(row);
                    connect(slider, &QSlider::valueChanged, this,
                            [this, slider, fld](int) {
                                effect_params_.*fld = slider->value() / 100.f;
                                update_time_label(static_cast<int>(media_player_->position()));
                            });
                    effect_params_.*fld = idef / 100.f;
                    return slider;
                };
                julia_cx_slider_ = add_cx_row("C Real", -150, 150, -70, &EffectParams::julia_cx);
                julia_cy_slider_ = add_cx_row("C Imag", -150, 150,  27, &EffectParams::julia_cy);
            });

        effect_panels[FX_BURNING_SHIP] = make_fractal_section(FX_BURNING_SHIP, "Burning Ship",
            &EffectParams::burning_ship_intensity,
            &EffectParams::burning_ship_feedback,
            &EffectParams::burning_ship_scale,
            [](QVBoxLayout*, QCheckBox*) {});

        effect_panels[FX_NEWTON] = make_fractal_section(FX_NEWTON, "Newton Fractal",
            &EffectParams::newton_intensity,
            &EffectParams::newton_feedback,
            &EffectParams::newton_scale,
            [](QVBoxLayout*, QCheckBox*) {});

        // ── Voronoi mosaic (colour effect: intensity/feedback + density/mode/edge) ──
        {
            auto* cb = new QCheckBox("Voronoi");
            cb->setChecked(false);
            cb->setStyleSheet(
                "QCheckBox { color: #ccc; font-size: 11px; padding: 2px 0; }"
                "QCheckBox::indicator { width: 13px; height: 13px; }");

            auto* rows_w = new QWidget();
            rows_w->setVisible(false);
            auto* rows_l = new QVBoxLayout(rows_w);
            rows_l->setContentsMargins(8, 2, 4, 4);
            rows_l->setSpacing(4);

            auto vor_row = [&](const char* lbl, int lo, int hi, int def,
                               QCheckBox** out_auto) -> QSlider* {
                auto* row = new QHBoxLayout();
                auto* label = new QLabel(lbl);
                label->setFixedWidth(60);
                label->setStyleSheet("color: #aaa; font-size: 11px;");
                auto* slider = new QSlider(Qt::Horizontal);
                slider->setRange(lo, hi);
                slider->setValue(def);
                slider->setStyleSheet(slider_style);
                row->addWidget(label);
                row->addWidget(slider);
                if (out_auto) {
                    auto* auto_cb = new QCheckBox("Auto");
                    auto_cb->setStyleSheet(
                        "QCheckBox { color: #555; font-size: 9px; }"
                        "QCheckBox::indicator { width: 10px; height: 10px; }");
                    auto_cb->setFixedWidth(46);
                    row->addWidget(auto_cb);
                    *out_auto = auto_cb;
                }
                rows_l->addLayout(row);
                return slider;
            };

            QCheckBox *int_au = nullptr, *fb_au = nullptr;
            QSlider* int_sl  = vor_row("Intensity", 0, 100, 50, &int_au);
            QSlider* fb_sl   = vor_row("Feedback",  0, 100, 0,  &fb_au);
            QSlider* dens_sl = vor_row("Density",   0, 100, 40, nullptr);
            QSlider* edge_sl = vor_row("Edge",      0, 100, 0,  nullptr);
            QSlider* mot_sl  = vor_row("Motion",    0, 100, 50, nullptr);
            voronoi_density_slider_ = dens_sl;
            voronoi_edge_slider_    = edge_sl;
            voronoi_motion_slider_  = mot_sl;

            {   // control-point generation mode
                auto* row = new QHBoxLayout();
                auto* label = new QLabel("Points");
                label->setFixedWidth(60);
                label->setStyleSheet("color: #aaa; font-size: 11px;");
                auto* combo = new QComboBox();
                combo->addItem("Random");
                combo->addItem("Image (raw)");
                combo->addItem("Image (composite)");
                combo->setStyleSheet("QComboBox { color:#ccc; font-size:11px; }");
                voronoi_mode_combo_ = combo;
                row->addWidget(label);
                row->addWidget(combo, 1);
                rows_l->addLayout(row);
                connect(combo, &QComboBox::currentIndexChanged, this, [this](int idx) {
                    effect_params_.voronoi_mode = float(idx);
                    update_time_label(static_cast<int>(media_player_->position()));
                });
            }

            add_audio_inputs(rows_l, FX_VORONOI);
            auto* int_lane = make_lane("Voronoi", &EffectParams::voronoi_intensity, cb);
            auto* fb_lane  = make_lane("Voronoi Feedback",
                                       &EffectParams::voronoi_feedback, cb);

            effect_widgets_[FX_VORONOI] = {
                cb, int_sl, int_au, int_lane, fb_sl, fb_au, fb_lane,
                nullptr, nullptr, nullptr
            };

            connect(cb, &QCheckBox::toggled, rows_w, &QWidget::setVisible);
            connect(cb, &QCheckBox::toggled, this,
                [this, int_sl, int_au, int_lane, fb_au, fb_lane, dens_sl, edge_sl, mot_sl](bool on) {
                    int_lane->setVisible(on && int_au->isChecked());
                    fb_lane->setVisible(on && fb_au->isChecked());
                    if (!on) {
                        effect_params_.voronoi_intensity = 0.f;
                        effect_params_.voronoi_feedback  = 0.f;
                    } else {
                        if (!int_au->isChecked())
                            effect_params_.voronoi_intensity = int_sl->value() / 100.f;
                        effect_params_.voronoi_density = dens_sl->value() / 100.f;
                        effect_params_.voronoi_edge    = edge_sl->value() / 100.f;
                        effect_params_.voronoi_motion  = mot_sl->value() / 100.f;
                    }
                    update_time_label(static_cast<int>(media_player_->position()));
                });
            connect(int_sl, &QSlider::valueChanged, this, [this, cb, int_sl, int_au](int) {
                if (cb->isChecked() && !int_au->isChecked()) {
                    effect_params_.voronoi_intensity = int_sl->value() / 100.f;
                    update_time_label(static_cast<int>(media_player_->position()));
                }
            });
            connect(fb_sl, &QSlider::valueChanged, this, [this, fb_sl, fb_au](int) {
                if (!fb_au->isChecked()) {
                    effect_params_.voronoi_feedback = fb_sl->value() / 100.f;
                    update_time_label(static_cast<int>(media_player_->position()));
                }
            });
            connect(dens_sl, &QSlider::valueChanged, this, [this, dens_sl](int) {
                effect_params_.voronoi_density = dens_sl->value() / 100.f;
                update_time_label(static_cast<int>(media_player_->position()));
            });
            connect(edge_sl, &QSlider::valueChanged, this, [this, edge_sl](int) {
                effect_params_.voronoi_edge = edge_sl->value() / 100.f;
                update_time_label(static_cast<int>(media_player_->position()));
            });
            connect(mot_sl, &QSlider::valueChanged, this, [this, mot_sl](int) {
                effect_params_.voronoi_motion = mot_sl->value() / 100.f;
                update_time_label(static_cast<int>(media_player_->position()));
            });
            connect(int_au, &QCheckBox::toggled, this, [this, int_lane, int_sl, cb](bool on) {
                int_lane->setVisible(on && cb->isChecked());
                int_sl->setEnabled(!on);
                if (!on) effect_params_.voronoi_intensity = int_sl->value() / 100.f;
                update_time_label(static_cast<int>(media_player_->position()));
            });
            connect(fb_au, &QCheckBox::toggled, this, [this, fb_lane, fb_sl, cb](bool on) {
                fb_lane->setVisible(on && cb->isChecked());
                fb_sl->setEnabled(!on);
                if (!on) effect_params_.voronoi_feedback = fb_sl->value() / 100.f;
                update_time_label(static_cast<int>(media_player_->position()));
            });

            auto* panel = new QWidget();
            auto* pl = new QVBoxLayout(panel);
            pl->setContentsMargins(0, 0, 0, 0);
            pl->setSpacing(0);
            pl->addWidget(cb);
            pl->addWidget(rows_w);
            effect_panels[FX_VORONOI] = panel;
        }

        // ── Greyscale (colour effect: intensity/feedback + configurable contrast) ──
        {
            auto* cb = new QCheckBox("Greyscale");
            cb->setChecked(false);
            cb->setStyleSheet(
                "QCheckBox { color: #ccc; font-size: 11px; padding: 2px 0; }"
                "QCheckBox::indicator { width: 13px; height: 13px; }");

            auto* rows_w = new QWidget();
            rows_w->setVisible(false);
            auto* rows_l = new QVBoxLayout(rows_w);
            rows_l->setContentsMargins(8, 2, 4, 4);
            rows_l->setSpacing(4);

            auto grey_row = [&](const char* lbl, int lo, int hi, int def,
                                QCheckBox** out_auto) -> QSlider* {
                auto* row = new QHBoxLayout();
                auto* label = new QLabel(lbl);
                label->setFixedWidth(60);
                label->setStyleSheet("color: #aaa; font-size: 11px;");
                auto* slider = new QSlider(Qt::Horizontal);
                slider->setRange(lo, hi);
                slider->setValue(def);
                slider->setStyleSheet(slider_style);
                row->addWidget(label);
                row->addWidget(slider);
                if (out_auto) {
                    auto* auto_cb = new QCheckBox("Auto");
                    auto_cb->setStyleSheet(
                        "QCheckBox { color: #555; font-size: 9px; }"
                        "QCheckBox::indicator { width: 10px; height: 10px; }");
                    auto_cb->setFixedWidth(46);
                    row->addWidget(auto_cb);
                    *out_auto = auto_cb;
                }
                rows_l->addLayout(row);
                return slider;
            };

            QCheckBox *int_au = nullptr, *fb_au = nullptr;
            QSlider* int_sl  = grey_row("Intensity", 0, 100, 50,  &int_au);
            QSlider* fb_sl   = grey_row("Feedback",  0, 100, 0,   &fb_au);
            QSlider* con_sl  = grey_row("Contrast",  0, 200, 100, nullptr);  // /100 → 0..2
            greyscale_contrast_slider_ = con_sl;

            auto* int_lane = make_lane("Greyscale", &EffectParams::greyscale_intensity, cb);
            auto* fb_lane  = make_lane("Greyscale Feedback",
                                       &EffectParams::greyscale_feedback, cb);

            effect_widgets_[FX_GREYSCALE] = {
                cb, int_sl, int_au, int_lane, fb_sl, fb_au, fb_lane,
                nullptr, nullptr, nullptr
            };

            connect(cb, &QCheckBox::toggled, rows_w, &QWidget::setVisible);
            connect(cb, &QCheckBox::toggled, this,
                [this, int_sl, int_au, int_lane, fb_au, fb_lane, con_sl](bool on) {
                    int_lane->setVisible(on && int_au->isChecked());
                    fb_lane->setVisible(on && fb_au->isChecked());
                    if (!on) {
                        effect_params_.greyscale_intensity = 0.f;
                        effect_params_.greyscale_feedback  = 0.f;
                    } else {
                        if (!int_au->isChecked())
                            effect_params_.greyscale_intensity = int_sl->value() / 100.f;
                        effect_params_.greyscale_contrast = con_sl->value() / 100.f;
                    }
                    update_time_label(static_cast<int>(media_player_->position()));
                });
            connect(int_sl, &QSlider::valueChanged, this, [this, cb, int_sl, int_au](int) {
                if (cb->isChecked() && !int_au->isChecked()) {
                    effect_params_.greyscale_intensity = int_sl->value() / 100.f;
                    update_time_label(static_cast<int>(media_player_->position()));
                }
            });
            connect(fb_sl, &QSlider::valueChanged, this, [this, fb_sl, fb_au](int) {
                if (!fb_au->isChecked()) {
                    effect_params_.greyscale_feedback = fb_sl->value() / 100.f;
                    update_time_label(static_cast<int>(media_player_->position()));
                }
            });
            connect(con_sl, &QSlider::valueChanged, this, [this, con_sl](int) {
                effect_params_.greyscale_contrast = con_sl->value() / 100.f;
                update_time_label(static_cast<int>(media_player_->position()));
            });
            connect(int_au, &QCheckBox::toggled, this, [this, int_lane, int_sl, cb](bool on) {
                int_lane->setVisible(on && cb->isChecked());
                int_sl->setEnabled(!on);
                if (!on) effect_params_.greyscale_intensity = int_sl->value() / 100.f;
                update_time_label(static_cast<int>(media_player_->position()));
            });
            connect(fb_au, &QCheckBox::toggled, this, [this, fb_lane, fb_sl, cb](bool on) {
                fb_lane->setVisible(on && cb->isChecked());
                fb_sl->setEnabled(!on);
                if (!on) effect_params_.greyscale_feedback = fb_sl->value() / 100.f;
                update_time_label(static_cast<int>(media_player_->position()));
            });

            auto* panel = new QWidget();
            auto* pl = new QVBoxLayout(panel);
            pl->setContentsMargins(0, 0, 0, 0);
            pl->setSpacing(0);
            pl->addWidget(cb);
            pl->addWidget(rows_w);
            effect_panels[FX_GREYSCALE] = panel;
        }

        // ── Bad TV reception (colour effect: intensity/feedback + music reactivity) ──
        {
            auto* cb = new QCheckBox("Bad TV");
            cb->setChecked(false);
            cb->setStyleSheet(
                "QCheckBox { color: #ccc; font-size: 11px; padding: 2px 0; }"
                "QCheckBox::indicator { width: 13px; height: 13px; }");

            auto* rows_w = new QWidget();
            rows_w->setVisible(false);
            auto* rows_l = new QVBoxLayout(rows_w);
            rows_l->setContentsMargins(8, 2, 4, 4);
            rows_l->setSpacing(4);

            auto tv_row = [&](const char* lbl, int lo, int hi, int def,
                                QCheckBox** out_auto) -> QSlider* {
                auto* row = new QHBoxLayout();
                auto* label = new QLabel(lbl);
                label->setFixedWidth(72);
                label->setStyleSheet("color: #aaa; font-size: 11px;");
                auto* slider = new QSlider(Qt::Horizontal);
                slider->setRange(lo, hi);
                slider->setValue(def);
                slider->setStyleSheet(slider_style);
                row->addWidget(label);
                row->addWidget(slider);
                if (out_auto) {
                    auto* auto_cb = new QCheckBox("Auto");
                    auto_cb->setStyleSheet(
                        "QCheckBox { color: #555; font-size: 9px; }"
                        "QCheckBox::indicator { width: 10px; height: 10px; }");
                    auto_cb->setFixedWidth(46);
                    row->addWidget(auto_cb);
                    *out_auto = auto_cb;
                }
                rows_l->addLayout(row);
                return slider;
            };

            QCheckBox *int_au = nullptr, *fb_au = nullptr;
            QSlider* int_sl  = tv_row("Intensity", 0, 100, 50,  &int_au);
            QSlider* fb_sl   = tv_row("Feedback",  0, 100, 0,   &fb_au);
            add_fx_extras(rows_l, cb, "bad_tv", "Bad TV", {
                {"reactivity", "Reactivity", 0, 100, 75, 0.01f, false, &EffectParams::tv_reactivity,
                 "How much the music's energy drives the interference: 0 = constant, "
                 "1 = clean picture in silence, worst reception on loud passages."},
                {"hit", "Hit", 0, 100, 70, 0.01f, false, &EffectParams::tv_hit,
                 "Extra reception loss on every Pulse hit: the picture rolls, tears and "
                 "drops to snow, then recovers. 0 = hits have no extra effect."},
                {"decay", "Hit Decay", 5, 100, 12, 0.01f, false, &EffectParams::tv_decay,
                 "How long each hit takes to clear up (0.05–1.0 s). Short = "
                 "sharp stabs of static; long = reception stays broken between hits."},
            });
            add_audio_inputs(rows_l, FX_TV);

            auto* int_lane = make_lane("Bad TV", &EffectParams::tv_intensity, cb);
            auto* fb_lane  = make_lane("Bad TV Feedback",
                                       &EffectParams::tv_feedback, cb);

            effect_widgets_[FX_TV] = {
                cb, int_sl, int_au, int_lane, fb_sl, fb_au, fb_lane,
                nullptr, nullptr, nullptr
            };

            connect(cb, &QCheckBox::toggled, rows_w, &QWidget::setVisible);
            connect(cb, &QCheckBox::toggled, this,
                [this, int_sl, int_au, int_lane, fb_au, fb_lane](bool on) {
                    int_lane->setVisible(on && int_au->isChecked());
                    fb_lane->setVisible(on && fb_au->isChecked());
                    if (!on) {
                        effect_params_.tv_intensity = 0.f;
                        effect_params_.tv_feedback  = 0.f;
                    } else if (!int_au->isChecked()) {
                        effect_params_.tv_intensity = int_sl->value() / 100.f;
                    }
                    update_time_label(static_cast<int>(media_player_->position()));
                });
            connect(int_sl, &QSlider::valueChanged, this, [this, cb, int_sl, int_au](int) {
                if (cb->isChecked() && !int_au->isChecked()) {
                    effect_params_.tv_intensity = int_sl->value() / 100.f;
                    update_time_label(static_cast<int>(media_player_->position()));
                }
            });
            connect(fb_sl, &QSlider::valueChanged, this, [this, fb_sl, fb_au](int) {
                if (!fb_au->isChecked()) {
                    effect_params_.tv_feedback = fb_sl->value() / 100.f;
                    update_time_label(static_cast<int>(media_player_->position()));
                }
            });
            connect(int_au, &QCheckBox::toggled, this, [this, int_lane, int_sl, cb](bool on) {
                int_lane->setVisible(on && cb->isChecked());
                int_sl->setEnabled(!on);
                if (!on) effect_params_.tv_intensity = int_sl->value() / 100.f;
                update_time_label(static_cast<int>(media_player_->position()));
            });
            connect(fb_au, &QCheckBox::toggled, this, [this, fb_lane, fb_sl, cb](bool on) {
                fb_lane->setVisible(on && cb->isChecked());
                fb_sl->setEnabled(!on);
                if (!on) effect_params_.tv_feedback = fb_sl->value() / 100.f;
                update_time_label(static_cast<int>(media_player_->position()));
            });

            auto* panel = new QWidget();
            auto* pl = new QVBoxLayout(panel);
            pl->setContentsMargins(0, 0, 0, 0);
            pl->setSpacing(0);
            pl->addWidget(cb);
            pl->addWidget(rows_w);
            effect_panels[FX_TV] = panel;
        }

        // ── Hypnosis spiral (colour effect: swirl + rotating spiral bands) ──
        {
            auto* cb = new QCheckBox("Hypnosis");
            cb->setChecked(false);
            cb->setStyleSheet(
                "QCheckBox { color: #ccc; font-size: 11px; padding: 2px 0; }"
                "QCheckBox::indicator { width: 13px; height: 13px; }");

            auto* rows_w = new QWidget();
            rows_w->setVisible(false);
            auto* rows_l = new QVBoxLayout(rows_w);
            rows_l->setContentsMargins(8, 2, 4, 4);
            rows_l->setSpacing(4);

            auto hy_row = [&](const char* lbl, int lo, int hi, int def,
                              QCheckBox** out_auto) -> QSlider* {
                auto* row = new QHBoxLayout();
                auto* label = new QLabel(lbl);
                label->setFixedWidth(72);
                label->setStyleSheet("color: #aaa; font-size: 11px;");
                auto* slider = new QSlider(Qt::Horizontal);
                slider->setRange(lo, hi);
                slider->setValue(def);
                slider->setStyleSheet(slider_style);
                row->addWidget(label);
                row->addWidget(slider);
                if (out_auto) {
                    auto* auto_cb = new QCheckBox("Auto");
                    auto_cb->setStyleSheet(
                        "QCheckBox { color: #555; font-size: 9px; }"
                        "QCheckBox::indicator { width: 10px; height: 10px; }");
                    auto_cb->setFixedWidth(46);
                    row->addWidget(auto_cb);
                    *out_auto = auto_cb;
                }
                rows_l->addLayout(row);
                return slider;
            };

            QCheckBox *int_au = nullptr, *fb_au = nullptr;
            QSlider* int_sl = hy_row("Intensity", 0, 100, 50, &int_au);
            QSlider* fb_sl  = hy_row("Feedback",  0, 100, 0,  &fb_au);

            add_fx_extras(rows_l, cb, "hypno", "Hypnosis", {
                {"bands", "Bands", 0, 100, 60, 0.01f, false, &EffectParams::hypno_overlay,
                 "Spiral band strength: 0 = only the swirling image, 1 = deep black spiral bands."},
                {"arms", "Arms", 1, 12, 4, 1.f, true, &EffectParams::hypno_arms,
                 "Number of spiral arms."},
                {"twist", "Twist", 0, 100, 50, 0.01f, false, &EffectParams::hypno_twist,
                 "How tightly the spiral is wound (and how hard the image swirls)."},
                {"speed", "Speed", -100, 100, 40, 0.01f, false, &EffectParams::hypno_speed,
                 "Spin speed; negative spins the other way. The spin accelerates with the "
                 "music's loudness and kicks forward on every hit (Preferences, Audio Bands: Pace, Push)."},
                {"pulse", "Pulse", 0, 100, 70, 0.01f, false, &EffectParams::hypno_pulse,
                 "How hard the spiral pulses on each hit: the rings expand outward, the image "
                 "pulls inward, the bands flash and a bright ring shoots out from the centre."},
                {"decay", "Pulse Decay", 5, 100, 12, 0.01f, false, &EffectParams::hypno_decay,
                 "How long each hit pulse takes to fade (0.05–1.0 s time constant). Short = "
                 "snappy throb; long = slow swell that rolls into the next hit."},
            });
            add_audio_inputs(rows_l, FX_HYPNO);
            {
                FxExtra& sp = find_extra("hypno", "speed");
                hypno_spin_.speed_slider = sp.slider;
                hypno_spin_.speed_auto   = sp.auto_cb;
                hypno_spin_.speed_lane   = sp.lane;
            }

            auto* int_lane = make_lane("Hypnosis", &EffectParams::hypno_intensity, cb);
            auto* fb_lane  = make_lane("Hypnosis Feedback", &EffectParams::hypno_feedback, cb);

            effect_widgets_[FX_HYPNO] = {
                cb, int_sl, int_au, int_lane, fb_sl, fb_au, fb_lane,
                nullptr, nullptr, nullptr
            };

            connect(cb, &QCheckBox::toggled, rows_w, &QWidget::setVisible);
            connect(cb, &QCheckBox::toggled, this,
                [this, int_sl, int_au, int_lane, fb_au, fb_lane](bool on) {
                    int_lane->setVisible(on && int_au->isChecked());
                    fb_lane->setVisible(on && fb_au->isChecked());
                    if (!on) {
                        effect_params_.hypno_intensity = 0.f;
                        effect_params_.hypno_feedback  = 0.f;
                    } else if (!int_au->isChecked()) {
                        effect_params_.hypno_intensity = int_sl->value() / 100.f;
                    }
                    update_time_label(static_cast<int>(media_player_->position()));
                });
            connect(int_sl, &QSlider::valueChanged, this, [this, cb, int_sl, int_au](int) {
                if (cb->isChecked() && !int_au->isChecked()) {
                    effect_params_.hypno_intensity = int_sl->value() / 100.f;
                    update_time_label(static_cast<int>(media_player_->position()));
                }
            });
            connect(fb_sl, &QSlider::valueChanged, this, [this, fb_sl, fb_au](int) {
                if (!fb_au->isChecked()) {
                    effect_params_.hypno_feedback = fb_sl->value() / 100.f;
                    update_time_label(static_cast<int>(media_player_->position()));
                }
            });
            connect(int_au, &QCheckBox::toggled, this, [this, int_lane, int_sl, cb](bool on) {
                int_lane->setVisible(on && cb->isChecked());
                int_sl->setEnabled(!on);
                if (!on) effect_params_.hypno_intensity = int_sl->value() / 100.f;
                update_time_label(static_cast<int>(media_player_->position()));
            });
            connect(fb_au, &QCheckBox::toggled, this, [this, fb_lane, fb_sl, cb](bool on) {
                fb_lane->setVisible(on && cb->isChecked());
                fb_sl->setEnabled(!on);
                if (!on) effect_params_.hypno_feedback = fb_sl->value() / 100.f;
                update_time_label(static_cast<int>(media_player_->position()));
            });

            auto* panel = new QWidget();
            auto* pl = new QVBoxLayout(panel);
            pl->setContentsMargins(0, 0, 0, 0);
            pl->setSpacing(0);
            pl->addWidget(cb);
            pl->addWidget(rows_w);
            effect_panels[FX_HYPNO] = panel;
        }
        // ── Hypno Rings (colour effect: concentric rings orbiting random off-centre axes) ──
        {
            auto* cb = new QCheckBox("Hypno Rings");
            cb->setChecked(false);
            cb->setStyleSheet(
                "QCheckBox { color: #ccc; font-size: 11px; padding: 2px 0; }"
                "QCheckBox::indicator { width: 13px; height: 13px; }");

            auto* rows_w = new QWidget();
            rows_w->setVisible(false);
            auto* rows_l = new QVBoxLayout(rows_w);
            rows_l->setContentsMargins(8, 2, 4, 4);
            rows_l->setSpacing(4);

            auto rg_row = [&](const char* lbl, int lo, int hi, int def,
                              QCheckBox** out_auto) -> QSlider* {
                auto* row = new QHBoxLayout();
                auto* label = new QLabel(lbl);
                label->setFixedWidth(72);
                label->setStyleSheet("color: #aaa; font-size: 11px;");
                auto* slider = new QSlider(Qt::Horizontal);
                slider->setRange(lo, hi);
                slider->setValue(def);
                slider->setStyleSheet(slider_style);
                row->addWidget(label);
                row->addWidget(slider);
                if (out_auto) {
                    auto* auto_cb = new QCheckBox("Auto");
                    auto_cb->setStyleSheet(
                        "QCheckBox { color: #555; font-size: 9px; }"
                        "QCheckBox::indicator { width: 10px; height: 10px; }");
                    auto_cb->setFixedWidth(46);
                    row->addWidget(auto_cb);
                    *out_auto = auto_cb;
                }
                rows_l->addLayout(row);
                return slider;
            };

            QCheckBox *int_au = nullptr, *fb_au = nullptr;
            QSlider* int_sl = rg_row("Intensity", 0, 100, 50, &int_au);
            QSlider* fb_sl  = rg_row("Feedback",  0, 100, 0,  &fb_au);

            add_fx_extras(rows_l, cb, "hypno_rings", "Hypno Rings", {
                {"bands", "Bands", 0, 100, 70, 0.01f, false, &EffectParams::rings_overlay,
                 "Ring band strength: 0 = only the rippling image, 1 = deep black rings."},
                {"rings", "Rings", 3, 32, 10, 1.f, true, &EffectParams::rings_count,
                 "Number of concentric rings."},
                {"offset", "Offset", 0, 100, 40, 0.01f, false, &EffectParams::rings_offset,
                 "How far each ring's rotation axis sits off-centre (randomized per ring). "
                 "0 = perfectly concentric; high values make rings cross through each other."},
                {"drift", "Drift", 0, 100, 30, 0.01f, false, &EffectParams::rings_drift,
                 "Slow wander of the pivot point and of each ring's offset."},
                {"speed", "Speed", -100, 100, 30, 0.01f, false, &EffectParams::rings_speed,
                 "Orbit speed of the off-centre axes (each ring gets a random rate and "
                 "direction). Speeds up with the music (Preferences, Audio Bands: Pace, Push)."},
                {"pulse", "Pulse", 0, 100, 60, 0.01f, false, &EffectParams::rings_pulse,
                 "How hard the rings pulse on each hit: they expand outward, the bands "
                 "flash and the ring edges light up."},
                {"decay", "Pulse Decay", 5, 100, 15, 0.01f, false, &EffectParams::rings_decay,
                 "How long each hit pulse takes to fade (0.05–1.0 s)."},
                {"seed", "Seed", 0, 99, 0, 1.f, true, &EffectParams::rings_seed,
                 "Re-rolls the random off-centre axes, rates and directions."},
            });
            add_audio_inputs(rows_l, FX_RINGS);
            {
                FxExtra& sp = find_extra("hypno_rings", "speed");
                rings_spin_.speed_slider = sp.slider;
                rings_spin_.speed_auto   = sp.auto_cb;
                rings_spin_.speed_lane   = sp.lane;
            }

            auto* int_lane = make_lane("Hypno Rings", &EffectParams::rings_intensity, cb);
            auto* fb_lane  = make_lane("Hypno Rings Feedback", &EffectParams::rings_feedback, cb);

            effect_widgets_[FX_RINGS] = {
                cb, int_sl, int_au, int_lane, fb_sl, fb_au, fb_lane,
                nullptr, nullptr, nullptr
            };

            connect(cb, &QCheckBox::toggled, rows_w, &QWidget::setVisible);
            connect(cb, &QCheckBox::toggled, this,
                [this, int_sl, int_au, int_lane, fb_au, fb_lane](bool on) {
                    int_lane->setVisible(on && int_au->isChecked());
                    fb_lane->setVisible(on && fb_au->isChecked());
                    if (!on) {
                        effect_params_.rings_intensity = 0.f;
                        effect_params_.rings_feedback  = 0.f;
                    } else if (!int_au->isChecked()) {
                        effect_params_.rings_intensity = int_sl->value() / 100.f;
                    }
                    update_time_label(static_cast<int>(media_player_->position()));
                });
            connect(int_sl, &QSlider::valueChanged, this, [this, cb, int_sl, int_au](int) {
                if (cb->isChecked() && !int_au->isChecked()) {
                    effect_params_.rings_intensity = int_sl->value() / 100.f;
                    update_time_label(static_cast<int>(media_player_->position()));
                }
            });
            connect(fb_sl, &QSlider::valueChanged, this, [this, fb_sl, fb_au](int) {
                if (!fb_au->isChecked()) {
                    effect_params_.rings_feedback = fb_sl->value() / 100.f;
                    update_time_label(static_cast<int>(media_player_->position()));
                }
            });
            connect(int_au, &QCheckBox::toggled, this, [this, int_lane, int_sl, cb](bool on) {
                int_lane->setVisible(on && cb->isChecked());
                int_sl->setEnabled(!on);
                if (!on) effect_params_.rings_intensity = int_sl->value() / 100.f;
                update_time_label(static_cast<int>(media_player_->position()));
            });
            connect(fb_au, &QCheckBox::toggled, this, [this, fb_lane, fb_sl, cb](bool on) {
                fb_lane->setVisible(on && cb->isChecked());
                fb_sl->setEnabled(!on);
                if (!on) effect_params_.rings_feedback = fb_sl->value() / 100.f;
                update_time_label(static_cast<int>(media_player_->position()));
            });

            auto* panel = new QWidget();
            auto* pl = new QVBoxLayout(panel);
            pl->setContentsMargins(0, 0, 0, 0);
            pl->setSpacing(0);
            pl->addWidget(cb);
            pl->addWidget(rows_w);
            effect_panels[FX_RINGS] = panel;
        }
        // ── Checker Tunnel (colour effect: hypnotic checkerboard fly-through) ──
        {
            auto* cb = new QCheckBox("Checker Tunnel");
            cb->setChecked(false);
            cb->setStyleSheet(
                "QCheckBox { color: #ccc; font-size: 11px; padding: 2px 0; }"
                "QCheckBox::indicator { width: 13px; height: 13px; }");

            auto* rows_w = new QWidget();
            rows_w->setVisible(false);
            auto* rows_l = new QVBoxLayout(rows_w);
            rows_l->setContentsMargins(8, 2, 4, 4);
            rows_l->setSpacing(4);

            auto ck_row = [&](const char* lbl, int lo, int hi, int def,
                              QCheckBox** out_auto) -> QSlider* {
                auto* row = new QHBoxLayout();
                auto* label = new QLabel(lbl);
                label->setFixedWidth(72);
                label->setStyleSheet("color: #aaa; font-size: 11px;");
                auto* slider = new QSlider(Qt::Horizontal);
                slider->setRange(lo, hi);
                slider->setValue(def);
                slider->setStyleSheet(slider_style);
                row->addWidget(label);
                row->addWidget(slider);
                if (out_auto) {
                    auto* auto_cb = new QCheckBox("Auto");
                    auto_cb->setStyleSheet(
                        "QCheckBox { color: #555; font-size: 9px; }"
                        "QCheckBox::indicator { width: 10px; height: 10px; }");
                    auto_cb->setFixedWidth(46);
                    row->addWidget(auto_cb);
                    *out_auto = auto_cb;
                }
                rows_l->addLayout(row);
                return slider;
            };

            QCheckBox *int_au = nullptr, *fb_au = nullptr;
            QSlider* int_sl = ck_row("Intensity", 0, 100, 50, &int_au);
            QSlider* fb_sl  = ck_row("Feedback",  0, 100, 0,  &fb_au);

            add_fx_extras(rows_l, cb, "checker_tunnel", "Checker Tunnel", {
                {"checks", "Checks", 0, 100, 75, 0.01f, false, &EffectParams::checker_overlay,
                 "Checkerboard strength: 0 = only the zooming image, 1 = hard black/bright checks."},
                {"segments", "Segments", 4, 32, 12, 1.f, true, &EffectParams::checker_segments,
                 "Checks around the tunnel (rounded to an even number so the pattern closes)."},
                {"depth", "Depth", 0, 100, 40, 0.01f, false, &EffectParams::checker_depth,
                 "Check density along the tunnel: high values pack more rows into the distance."},
                {"twist", "Twist", -100, 100, 0, 0.01f, false, &EffectParams::checker_twist,
                 "Spirals the checks as they recede (sign = direction)."},
                {"curve", "Curve", 0, 100, 30, 0.01f, false, &EffectParams::checker_curve,
                 "How much the vanishing point sways, so the tunnel bends."},
                {"fog", "Fog", 0, 100, 50, 0.01f, false, &EffectParams::checker_fog,
                 "Darkness toward the far end of the tunnel."},
                {"speed", "Speed", -100, 100, 40, 0.01f, false, &EffectParams::checker_speed,
                 "Fly-through speed (negative = backwards). Speeds up with the music (Preferences, Audio Bands: Pace, Push)."},
                {"pulse", "Pulse", 0, 100, 70, 0.01f, false, &EffectParams::checker_pulse,
                 "How hard the tunnel pulses on each hit: the walls bulge toward you, the "
                 "checks flash and a bright ring rushes outward."},
                {"decay", "Pulse Decay", 5, 100, 12, 0.01f, false, &EffectParams::checker_decay,
                 "How long each hit pulse takes to fade (0.05–1.0 s)."},
            });
            add_audio_inputs(rows_l, FX_CHECKER);
            {
                FxExtra& sp = find_extra("checker_tunnel", "speed");
                checker_spin_.speed_slider = sp.slider;
                checker_spin_.speed_auto   = sp.auto_cb;
                checker_spin_.speed_lane   = sp.lane;
            }

            auto* int_lane = make_lane("Checker Tunnel", &EffectParams::checker_intensity, cb);
            auto* fb_lane  = make_lane("Checker Tunnel Feedback", &EffectParams::checker_feedback, cb);

            effect_widgets_[FX_CHECKER] = {
                cb, int_sl, int_au, int_lane, fb_sl, fb_au, fb_lane,
                nullptr, nullptr, nullptr
            };

            connect(cb, &QCheckBox::toggled, rows_w, &QWidget::setVisible);
            connect(cb, &QCheckBox::toggled, this,
                [this, int_sl, int_au, int_lane, fb_au, fb_lane](bool on) {
                    int_lane->setVisible(on && int_au->isChecked());
                    fb_lane->setVisible(on && fb_au->isChecked());
                    if (!on) {
                        effect_params_.checker_intensity = 0.f;
                        effect_params_.checker_feedback  = 0.f;
                    } else if (!int_au->isChecked()) {
                        effect_params_.checker_intensity = int_sl->value() / 100.f;
                    }
                    update_time_label(static_cast<int>(media_player_->position()));
                });
            connect(int_sl, &QSlider::valueChanged, this, [this, cb, int_sl, int_au](int) {
                if (cb->isChecked() && !int_au->isChecked()) {
                    effect_params_.checker_intensity = int_sl->value() / 100.f;
                    update_time_label(static_cast<int>(media_player_->position()));
                }
            });
            connect(fb_sl, &QSlider::valueChanged, this, [this, fb_sl, fb_au](int) {
                if (!fb_au->isChecked()) {
                    effect_params_.checker_feedback = fb_sl->value() / 100.f;
                    update_time_label(static_cast<int>(media_player_->position()));
                }
            });
            connect(int_au, &QCheckBox::toggled, this, [this, int_lane, int_sl, cb](bool on) {
                int_lane->setVisible(on && cb->isChecked());
                int_sl->setEnabled(!on);
                if (!on) effect_params_.checker_intensity = int_sl->value() / 100.f;
                update_time_label(static_cast<int>(media_player_->position()));
            });
            connect(fb_au, &QCheckBox::toggled, this, [this, fb_lane, fb_sl, cb](bool on) {
                fb_lane->setVisible(on && cb->isChecked());
                fb_sl->setEnabled(!on);
                if (!on) effect_params_.checker_feedback = fb_sl->value() / 100.f;
                update_time_label(static_cast<int>(media_player_->position()));
            });

            auto* panel = new QWidget();
            auto* pl = new QVBoxLayout(panel);
            pl->setContentsMargins(0, 0, 0, 0);
            pl->setSpacing(0);
            pl->addWidget(cb);
            pl->addWidget(rows_w);
            effect_panels[FX_CHECKER] = panel;
        }
        // ── Pixel Melt (colour effect: pixel blocks smearing down the screen) ──
        {
            auto* cb = new QCheckBox("Pixel Melt");
            cb->setChecked(false);
            cb->setStyleSheet(
                "QCheckBox { color: #ccc; font-size: 11px; padding: 2px 0; }"
                "QCheckBox::indicator { width: 13px; height: 13px; }");

            auto* rows_w = new QWidget();
            rows_w->setVisible(false);
            auto* rows_l = new QVBoxLayout(rows_w);
            rows_l->setContentsMargins(8, 2, 4, 4);
            rows_l->setSpacing(4);

            auto melt_row = [&](const char* lbl, int lo, int hi, int def,
                              QCheckBox** out_auto) -> QSlider* {
                auto* row = new QHBoxLayout();
                auto* label = new QLabel(lbl);
                label->setFixedWidth(72);
                label->setStyleSheet("color: #aaa; font-size: 11px;");
                auto* slider = new QSlider(Qt::Horizontal);
                slider->setRange(lo, hi);
                slider->setValue(def);
                slider->setStyleSheet(slider_style);
                row->addWidget(label);
                row->addWidget(slider);
                if (out_auto) {
                    auto* auto_cb = new QCheckBox("Auto");
                    auto_cb->setStyleSheet(
                        "QCheckBox { color: #555; font-size: 9px; }"
                        "QCheckBox::indicator { width: 10px; height: 10px; }");
                    auto_cb->setFixedWidth(46);
                    row->addWidget(auto_cb);
                    *out_auto = auto_cb;
                }
                rows_l->addLayout(row);
                return slider;
            };

            QCheckBox *int_au = nullptr, *fb_au = nullptr;
            QSlider* int_sl = melt_row("Intensity", 0, 100, 50, &int_au);
            QSlider* fb_sl  = melt_row("Feedback",  0, 100, 0,  &fb_au);

            add_fx_extras(rows_l, cb, "pixel_melt", "Pixel Melt", {
                {"size", "Block Size", 0, 100, 40, 0.01f, false, &EffectParams::melt_size,
                 "Size of the pixel blocks."},
                {"smear", "Smear", 0, 100, 50, 0.01f, false, &EffectParams::melt_smear,
                 "How far the blocks smear down the screen (0 = only pixelated)."},
                {"density", "Density", 0, 100, 50, 0.01f, false, &EffectParams::melt_density,
                 "How many blocks in each column are smearing at once."},
                {"speed", "Speed", 0, 100, 50, 0.01f, false, &EffectParams::melt_speed,
                 "How fast the smears run. Speeds up with the music (Preferences, Audio Bands: Pace, Push)."},
            });
            {
                FxExtra& sp = find_extra("pixel_melt", "speed");
                melt_spin_.speed_slider = sp.slider;
                melt_spin_.speed_auto   = sp.auto_cb;
                melt_spin_.speed_lane   = sp.lane;
            }

            auto* int_lane = make_lane("Pixel Melt", &EffectParams::melt_intensity, cb);
            auto* fb_lane  = make_lane("Pixel Melt Feedback", &EffectParams::melt_feedback, cb);

            effect_widgets_[FX_MELT] = {
                cb, int_sl, int_au, int_lane, fb_sl, fb_au, fb_lane,
                nullptr, nullptr, nullptr
            };

            connect(cb, &QCheckBox::toggled, rows_w, &QWidget::setVisible);
            connect(cb, &QCheckBox::toggled, this,
                [this, int_sl, int_au, int_lane, fb_au, fb_lane](bool on) {
                    int_lane->setVisible(on && int_au->isChecked());
                    fb_lane->setVisible(on && fb_au->isChecked());
                    if (!on) {
                        effect_params_.melt_intensity = 0.f;
                        effect_params_.melt_feedback  = 0.f;
                    } else if (!int_au->isChecked()) {
                        effect_params_.melt_intensity = int_sl->value() / 100.f;
                    }
                    update_time_label(static_cast<int>(media_player_->position()));
                });
            connect(int_sl, &QSlider::valueChanged, this, [this, cb, int_sl, int_au](int) {
                if (cb->isChecked() && !int_au->isChecked()) {
                    effect_params_.melt_intensity = int_sl->value() / 100.f;
                    update_time_label(static_cast<int>(media_player_->position()));
                }
            });
            connect(fb_sl, &QSlider::valueChanged, this, [this, fb_sl, fb_au](int) {
                if (!fb_au->isChecked()) {
                    effect_params_.melt_feedback = fb_sl->value() / 100.f;
                    update_time_label(static_cast<int>(media_player_->position()));
                }
            });
            connect(int_au, &QCheckBox::toggled, this, [this, int_lane, int_sl, cb](bool on) {
                int_lane->setVisible(on && cb->isChecked());
                int_sl->setEnabled(!on);
                if (!on) effect_params_.melt_intensity = int_sl->value() / 100.f;
                update_time_label(static_cast<int>(media_player_->position()));
            });
            connect(fb_au, &QCheckBox::toggled, this, [this, fb_lane, fb_sl, cb](bool on) {
                fb_lane->setVisible(on && cb->isChecked());
                fb_sl->setEnabled(!on);
                if (!on) effect_params_.melt_feedback = fb_sl->value() / 100.f;
                update_time_label(static_cast<int>(media_player_->position()));
            });

            auto* panel = new QWidget();
            auto* pl = new QVBoxLayout(panel);
            pl->setContentsMargins(0, 0, 0, 0);
            pl->setSpacing(0);
            pl->addWidget(cb);
            pl->addWidget(rows_w);
            effect_panels[FX_MELT] = panel;
        }
        // ── Edge Bleed (colour effect: image edges running down like wet paint) ──
        {
            auto* cb = new QCheckBox("Edge Bleed");
            cb->setChecked(false);
            cb->setStyleSheet(
                "QCheckBox { color: #ccc; font-size: 11px; padding: 2px 0; }"
                "QCheckBox::indicator { width: 13px; height: 13px; }");

            auto* rows_w = new QWidget();
            rows_w->setVisible(false);
            auto* rows_l = new QVBoxLayout(rows_w);
            rows_l->setContentsMargins(8, 2, 4, 4);
            rows_l->setSpacing(4);

            auto bleed_row = [&](const char* lbl, int lo, int hi, int def,
                              QCheckBox** out_auto) -> QSlider* {
                auto* row = new QHBoxLayout();
                auto* label = new QLabel(lbl);
                label->setFixedWidth(72);
                label->setStyleSheet("color: #aaa; font-size: 11px;");
                auto* slider = new QSlider(Qt::Horizontal);
                slider->setRange(lo, hi);
                slider->setValue(def);
                slider->setStyleSheet(slider_style);
                row->addWidget(label);
                row->addWidget(slider);
                if (out_auto) {
                    auto* auto_cb = new QCheckBox("Auto");
                    auto_cb->setStyleSheet(
                        "QCheckBox { color: #555; font-size: 9px; }"
                        "QCheckBox::indicator { width: 10px; height: 10px; }");
                    auto_cb->setFixedWidth(46);
                    row->addWidget(auto_cb);
                    *out_auto = auto_cb;
                }
                rows_l->addLayout(row);
                return slider;
            };

            QCheckBox *int_au = nullptr, *fb_au = nullptr;
            QSlider* int_sl = bleed_row("Intensity", 0, 100, 50, &int_au);
            QSlider* fb_sl  = bleed_row("Feedback",  0, 100, 0,  &fb_au);

            add_fx_extras(rows_l, cb, "edge_bleed", "Edge Bleed", {
                {"sensitivity", "Sensitivity", 0, 100, 50, 0.01f, false, &EffectParams::bleed_sens,
                 "How faint an edge still bleeds: low = only hard outlines, high = nearly everything."},
                {"length", "Length", 0, 100, 70, 0.01f, false, &EffectParams::bleed_length,
                 "How far the runs reach down the screen."},
                {"width", "Width", 0, 100, 30, 0.01f, false, &EffectParams::bleed_width,
                 "Width of each run."},
                {"ink", "Ink", 0, 100, 40, 0.01f, false, &EffectParams::bleed_ink,
                 "0 = runs keep the picture's colour, higher = darker, richer ink."},
                {"speed", "Speed", 0, 100, 40, 0.01f, false, &EffectParams::bleed_speed,
                 "How fast the runs flow. Speeds up with the music (Preferences, Audio Bands: Pace, Push)."},
            });
            {
                FxExtra& sp = find_extra("edge_bleed", "speed");
                bleed_spin_.speed_slider = sp.slider;
                bleed_spin_.speed_auto   = sp.auto_cb;
                bleed_spin_.speed_lane   = sp.lane;
            }

            auto* int_lane = make_lane("Edge Bleed", &EffectParams::bleed_intensity, cb);
            auto* fb_lane  = make_lane("Edge Bleed Feedback", &EffectParams::bleed_feedback, cb);

            effect_widgets_[FX_BLEED] = {
                cb, int_sl, int_au, int_lane, fb_sl, fb_au, fb_lane,
                nullptr, nullptr, nullptr
            };

            connect(cb, &QCheckBox::toggled, rows_w, &QWidget::setVisible);
            connect(cb, &QCheckBox::toggled, this,
                [this, int_sl, int_au, int_lane, fb_au, fb_lane](bool on) {
                    int_lane->setVisible(on && int_au->isChecked());
                    fb_lane->setVisible(on && fb_au->isChecked());
                    if (!on) {
                        effect_params_.bleed_intensity = 0.f;
                        effect_params_.bleed_feedback  = 0.f;
                    } else if (!int_au->isChecked()) {
                        effect_params_.bleed_intensity = int_sl->value() / 100.f;
                    }
                    update_time_label(static_cast<int>(media_player_->position()));
                });
            connect(int_sl, &QSlider::valueChanged, this, [this, cb, int_sl, int_au](int) {
                if (cb->isChecked() && !int_au->isChecked()) {
                    effect_params_.bleed_intensity = int_sl->value() / 100.f;
                    update_time_label(static_cast<int>(media_player_->position()));
                }
            });
            connect(fb_sl, &QSlider::valueChanged, this, [this, fb_sl, fb_au](int) {
                if (!fb_au->isChecked()) {
                    effect_params_.bleed_feedback = fb_sl->value() / 100.f;
                    update_time_label(static_cast<int>(media_player_->position()));
                }
            });
            connect(int_au, &QCheckBox::toggled, this, [this, int_lane, int_sl, cb](bool on) {
                int_lane->setVisible(on && cb->isChecked());
                int_sl->setEnabled(!on);
                if (!on) effect_params_.bleed_intensity = int_sl->value() / 100.f;
                update_time_label(static_cast<int>(media_player_->position()));
            });
            connect(fb_au, &QCheckBox::toggled, this, [this, fb_lane, fb_sl, cb](bool on) {
                fb_lane->setVisible(on && cb->isChecked());
                fb_sl->setEnabled(!on);
                if (!on) effect_params_.bleed_feedback = fb_sl->value() / 100.f;
                update_time_label(static_cast<int>(media_player_->position()));
            });

            auto* panel = new QWidget();
            auto* pl = new QVBoxLayout(panel);
            pl->setContentsMargins(0, 0, 0, 0);
            pl->setSpacing(0);
            pl->addWidget(cb);
            pl->addWidget(rows_w);
            effect_panels[FX_BLEED] = panel;
        }

        // ── Masks: shapes that limit any effect, colour the Gradient Map, or glow ──
        {
            auto* cb = new QCheckBox("Masks");
            cb->setChecked(false);
            cb->setStyleSheet(
                "QCheckBox { color: #ccc; font-size: 11px; padding: 2px 0; }"
                "QCheckBox::indicator { width: 13px; height: 13px; }");
            cb->setToolTip("Shapes that any effect can be limited to (its Mask row), that the "
                           "Gradient Map can colour by, and that Mask Glow draws a halo around.");
            masks_cb_ = cb;
            auto* rows_w = new QWidget();
            rows_w->setVisible(false);
            auto* rows_l = new QVBoxLayout(rows_w);
            rows_l->setContentsMargins(8, 2, 4, 4);
            rows_l->setSpacing(4);
            connect(cb, &QCheckBox::toggled, rows_w, &QWidget::setVisible);

            auto add_combo = [&](QVBoxLayout* l, const char* lbl, QStringList items, int def,
                                 const char* tip) {
                auto* row = new QHBoxLayout();
                auto* label = new QLabel(lbl);
                label->setFixedWidth(72);
                label->setStyleSheet("color: #aaa; font-size: 11px;");
                auto* combo = new QComboBox();
                combo->addItems(items);
                combo->setCurrentIndex(def);
                combo->setStyleSheet("QComboBox { color:#ccc; font-size:11px; }");
                combo->setToolTip(tip);
                row->addWidget(label);
                row->addWidget(combo, 1);
                l->addLayout(row);
                return combo;
            };

            mask_view_combo_ = add_combo(rows_l, "Show", {"Off", "Mask 1", "Mask 2", "Mask 3", "All"}, 0,
                "Shows a mask over the dimmed picture while setting it up.\nAll: every mask "
                "whose Shape is not Off, Mask 1 pink, Mask 2 cyan, Mask 3 amber, each with a "
                "line along its edge.");
            connect(mask_view_combo_, &QComboBox::currentIndexChanged, this, [this](int i) {
                effect_params_.mask_view = float(i);
                update_time_label(static_cast<int>(media_player_->position()));
            });

            static const char* const kMaskGroups[kMaskCount] = {"mask1", "mask2", "mask3"};
            for (int m = 0; m < kMaskCount; ++m) {
                auto* head = new QLabel(QString("Mask %1").arg(m + 1));
                head->setStyleSheet("color: #888; font-size: 10px; font-weight: bold; padding-top: 4px;");
                rows_l->addWidget(head);
                QComboBox* shape = add_combo(rows_l, "Shape",
                    {"Off", "Portal", "Circle", "Ring", "Luma Key", "Image Edges", "Frame Edge",
                     "Luma Depth", "Model Depth"}, 0,
                    "Portal: a circle whose rim flows with noise, an organic opening.\n"
                    "Circle, Ring: plain shapes.\nLuma Key: the picture's brightness between Luma "
                    "Low and Luma High.\nImage Edges: the picture's own outlines.\nFrame Edge: a "
                    "border around the frame.\nLuma Depth: a pseudo-depth from the brightness smoothed "
                    "over a wide area, near at Luma Low and far at Luma High (fog and haze are "
                    "brighter with distance; Invert for dark distances). Softness widens the "
                    "smoothing. As a Gradient Map source it colours by depth.\nModel Depth: depth from "
                    "the Depth Anything model, computed once per clip (Depth > Compute Model "
                    "Depth), near at Luma Low and far at Luma High.");
                mask_shape_combo_[m] = shape;
                connect(shape, &QComboBox::currentIndexChanged, this, [this, m](int i) {
                    effect_params_.masks[m].shape = float(i);
                    if (i == kMaskModelDepth) {
                        depth_shown_.clear();
                        update_media_display(media_display_s_, false);
                    }
                    update_time_label(static_cast<int>(media_player_->position()));
                });
                const QString lane = QString("Mask %1").arg(m + 1);
                auto ref = [m](float MaskParams::* f) {
                    return std::function<float&(EffectParams&)>(
                        [m, f](EffectParams& p) -> float& { return p.masks[m].*f; });
                };
                add_fx_extras(rows_l, cb, kMaskGroups[m], lane, {
                    {"x", "Centre X", 0, 100, 50, 0.01f, false, nullptr,
                     "Centre, from the left of the frame.", ref(&MaskParams::cx)},
                    {"y", "Centre Y", 0, 100, 50, 0.01f, false, nullptr,
                     "Centre, from the top of the frame.", ref(&MaskParams::cy)},
                    {"radius", "Radius", 0, 100, 30, 0.01f, false, nullptr,
                     "Size of the portal, circle or ring, as a fraction of the frame height.",
                     ref(&MaskParams::radius)},
                    {"width", "Width", 0, 100, 8, 0.01f, false, nullptr,
                     "Ring and border width; for Image Edges, how strong an edge must be.",
                     ref(&MaskParams::width)},
                    {"softness", "Softness", 0, 100, 4, 0.01f, false, nullptr,
                     "How soft the mask's edge is.", ref(&MaskParams::softness)},
                    {"noise", "Noise", 0, 100, 40, 0.01f, false, nullptr,
                     "Portal: how far the flowing noise pushes the rim in and out.",
                     ref(&MaskParams::noise)},
                    {"scale", "Lobes", 0, 100, 40, 0.01f, false, nullptr,
                     "Portal: low = a few big lobes, high = many fine ones.",
                     ref(&MaskParams::noise_scale)},
                    {"speed", "Flow", 0, 100, 30, 0.01f, false, nullptr,
                     "Portal: how fast the noise flows around the rim; it speeds up with the music.",
                     ref(&MaskParams::speed)},
                    {"react", "React", 0, 100, 50, 0.01f, false, nullptr,
                     "How much the Swell input swells the shape and the Pulse input pulses it (and "
                     "opens the luma key); Wobble deforms a portal's rim.", ref(&MaskParams::react)},
                    {"low", "Luma Low", 0, 100, 55, 0.01f, false, nullptr,
                     "Luma Key: the darkest brightness inside the mask.", ref(&MaskParams::luma_lo)},
                    {"high", "Luma High", 0, 100, 100, 0.01f, false, nullptr,
                     "Luma Key: the brightest brightness inside the mask.", ref(&MaskParams::luma_hi)},
                    {"glow", "Glow", 0, 100, 60, 0.01f, false, nullptr,
                     "Mask Glow: halo strength.", ref(&MaskParams::glow)},
                    {"glow_width", "Glow Reach", 0, 100, 30, 0.01f, false, nullptr,
                     "Mask Glow: how far the halo reaches.", ref(&MaskParams::glow_width)},
                    {"fringe", "Fringe", 0, 100, 50, 0.01f, false, nullptr,
                     "Mask Glow: chromatic, iridescent fringe; each colour sees the edge "
                     "slightly shifted and the hue drifts around the rim.", ref(&MaskParams::fringe)},
                    {"hue", "Glow Hue", 0, 100, 7, 0.01f, false, nullptr,
                     "Mask Glow: colour of the halo.", ref(&MaskParams::glow_hue)},
                    {"sat", "Glow Sat", 0, 100, 80, 0.01f, false, nullptr,
                     "Mask Glow: saturation of the halo (0 = white).", ref(&MaskParams::glow_sat)},
                });
                add_audio_inputs(rows_l, kAudioMask0 + m);
                FxExtra& sp = find_extra(kMaskGroups[m], "speed");
                mask_spin_[m].speed_slider = sp.slider;
                mask_spin_[m].speed_auto   = sp.auto_cb;
                mask_spin_[m].speed_lane   = sp.lane;
            }

            auto* panel = new QWidget();
            auto* pl = new QVBoxLayout(panel);
            pl->setContentsMargins(0, 0, 0, 0);
            pl->setSpacing(0);
            pl->addWidget(cb);
            pl->addWidget(rows_w);
            parameter_layout->addWidget(panel);
        }

        // ── Layers: image or video clips on their own lanes, over the main media ──
        {
            auto* cb = new QCheckBox("Layers");
            cb->setChecked(false);
            cb->setStyleSheet(
                "QCheckBox { color: #ccc; font-size: 11px; padding: 2px 0; }"
                "QCheckBox::indicator { width: 13px; height: 13px; }");
            layers_cb_ = cb;
            cb->setToolTip("Overlay layers: drop images or videos on a layer's lane below the "
                           "media lane. Each layer has its own framing, mask, blend mode and "
                           "opacity.\nUnchecked, no layer is drawn.");
            auto* rows_w = new QWidget();
            rows_w->setVisible(false);
            auto* rows_l = new QVBoxLayout(rows_w);
            rows_l->setContentsMargins(8, 2, 4, 4);
            rows_l->setSpacing(4);
            connect(cb, &QCheckBox::toggled, rows_w, &QWidget::setVisible);

            auto add_combo = [&](QVBoxLayout* l, const char* lbl, QStringList items, int def,
                                 const char* tip) {
                auto* row = new QHBoxLayout();
                auto* label = new QLabel(lbl);
                label->setFixedWidth(72);
                label->setStyleSheet("color: #aaa; font-size: 11px;");
                auto* combo = new QComboBox();
                combo->addItems(items);
                combo->setCurrentIndex(def);
                combo->setStyleSheet("QComboBox { color:#ccc; font-size:11px; }");
                combo->setToolTip(tip);
                row->addWidget(label);
                row->addWidget(combo, 1);
                l->addLayout(row);
                return combo;
            };
            const auto refresh = [this]() {
                update_time_label(static_cast<int>(media_player_->position()));
            };
            // Layers switches both layers off and on, like any effect's checkbox.
            connect(cb, &QCheckBox::toggled, this, [this, refresh](bool) {
                sync_layer_enables();
                refresh();
            });

            static const char* const kLayerGroups[kOverlayLayers] = {"layer1", "layer2"};
            for (int i = 0; i < kOverlayLayers; ++i) {
                auto* on = new QCheckBox(QString("Layer %1").arg(i + 1));
                on->setStyleSheet("QCheckBox { color: #bbb; font-size: 11px; font-weight: bold; "
                                  "padding-top: 4px; }");
                on->setToolTip("Shows this layer's lane. Drop images or videos on it.");
                layer_cb_[i] = on;
                rows_l->addWidget(on);
                connect(on, &QCheckBox::toggled, this, [this, refresh](bool) {
                    sync_layer_enables();
                    refresh();
                });

                QComboBox* place = add_combo(rows_l, "Place", {"Below Effects", "Over Effects"}, 0,
                    "Below Effects: the layer joins the picture before the warps and colour "
                    "effects, so they apply to it.\nOver Effects: drawn over the warps and colour "
                    "effects; Datamosh and the other stage effects still apply to it.");
                layer_place_combo_[i] = place;
                connect(place, &QComboBox::currentIndexChanged, this, [this, i, refresh](int v) {
                    effect_params_.layers[i].over = float(v);
                    refresh();
                });
                QComboBox* fit = add_combo(rows_l, "Fit", {"Fill", "Fit"}, 0,
                    "Fill: the layer covers the frame at zoom 100.\nFit: all of it shows.");
                layer_fit_combo_[i] = fit;
                connect(fit, &QComboBox::currentIndexChanged, this, [this, i, refresh](int v) {
                    effect_params_.layers[i].fit = float(v);
                    refresh();
                });
                QComboBox* blend = add_combo(rows_l, "Blend", BlendModeNames(), 0,
                    "How the layer combines with the picture under it. Screen drops a dark "
                    "background (fire, smoke, light leaks).");
                layer_blend_combo_[i] = blend;
                connect(blend, &QComboBox::currentIndexChanged, this, [this, i, refresh](int v) {
                    effect_params_.layers[i].blend = float(v);
                    refresh();
                });

                auto* mrow = new QHBoxLayout();
                auto* mlabel = new QLabel("Mask");
                mlabel->setFixedWidth(72);
                mlabel->setStyleSheet("color: #aaa; font-size: 11px;");
                auto* mask = new QComboBox();
                mask->addItems({"None", "Mask 1", "Mask 2", "Mask 3"});
                mask->setStyleSheet("QComboBox { color:#ccc; font-size:11px; }");
                mask->setToolTip("Shows the layer only inside this mask (see Masks).");
                auto* inv = new QCheckBox("Invert");
                inv->setStyleSheet("QCheckBox { color: #aaa; font-size: 10px; }");
                inv->setToolTip("Shows the layer outside the mask instead.");
                mrow->addWidget(mlabel);
                mrow->addWidget(mask, 1);
                mrow->addWidget(inv);
                rows_l->addLayout(mrow);
                layer_mask_combo_[i] = mask;
                layer_invert_cb_[i]  = inv;
                connect(mask, &QComboBox::currentIndexChanged, this, [this, i, refresh](int v) {
                    effect_params_.layers[i].mask = float(v);
                    refresh();
                });
                connect(inv, &QCheckBox::toggled, this, [this, i, refresh](bool v) {
                    effect_params_.layers[i].mask_invert = v ? 1.f : 0.f;
                    refresh();
                });

                const QString lane = QString("Layer %1").arg(i + 1);
                auto ref = [i](float LayerParams::* f) {
                    return std::function<float&(EffectParams&)>(
                        [i, f](EffectParams& p) -> float& { return p.layers[i].*f; });
                };
                add_fx_extras(rows_l, on, kLayerGroups[i], lane, {
                    {"x", "Centre X", -50, 150, 50, 0.01f, false, nullptr,
                     "Where the layer's centre sits, from the left of the frame.",
                     ref(&LayerParams::x)},
                    {"y", "Centre Y", -50, 150, 50, 0.01f, false, nullptr,
                     "Where the layer's centre sits, from the top of the frame.",
                     ref(&LayerParams::y)},
                    {"zoom", "Zoom", 5, 400, 100, 0.01f, false, nullptr,
                     "Size of the layer; 100 = filling (or fitting) the frame.",
                     ref(&LayerParams::zoom)},
                    {"rotate", "Rotate", -180, 180, 0, 1.f, false, nullptr,
                     "Rotation, in degrees.", ref(&LayerParams::rotate)},
                    {"spin", "Spin", -100, 100, 0, 0.01f, false, nullptr,
                     "Turns the layer continuously, faster with louder music and on hits.",
                     ref(&LayerParams::spin)},
                    {"opacity", "Opacity", 0, 100, 100, 0.01f, false, nullptr,
                     "How much of the layer shows.", ref(&LayerParams::opacity)},
                    {"react", "React", 0, 100, 0, 0.01f, false, nullptr,
                     "How much the Swell and Pulse inputs pulse the layer's opacity and size.",
                     ref(&LayerParams::react)},
                });
                add_audio_inputs(rows_l, kAudioLayer0 + i);
                FxExtra& sp = find_extra(kLayerGroups[i], "spin");
                layer_spin_[i].speed_slider = sp.slider;
                layer_spin_[i].speed_auto   = sp.auto_cb;
                layer_spin_[i].speed_lane   = sp.lane;
            }

            auto* panel = new QWidget();
            auto* pl = new QVBoxLayout(panel);
            pl->setContentsMargins(0, 0, 0, 0);
            pl->setSpacing(0);
            pl->addWidget(cb);
            pl->addWidget(rows_w);
            parameter_layout->addWidget(panel);
        }

        // ── HUD: monospace text, readouts, "+" marks and frame lines over everything ──
        {
            auto* cb = new QCheckBox("HUD");
            cb->setChecked(false);
            cb->setStyleSheet(
                "QCheckBox { color: #ccc; font-size: 11px; padding: 2px 0; }"
                "QCheckBox::indicator { width: 13px; height: 13px; }");
            cb->setToolTip("A heads-up display over the finished picture (and in exports): text "
                           "that types itself out, time and level readouts, \"+\" marks and "
                           "frame corners, flickering with the hit.");
            hud_cb_ = cb;
            auto* rows_w = new QWidget();
            rows_w->setVisible(false);
            auto* rows_l = new QVBoxLayout(rows_w);
            rows_l->setContentsMargins(8, 2, 4, 4);
            rows_l->setSpacing(4);
            connect(cb, &QCheckBox::toggled, rows_w, &QWidget::setVisible);
            const auto push = [this]() {
                ++hud_setup_.revision;
                preview_widget_->set_hud(hud_setup_);
                update_time_label(static_cast<int>(media_player_->position()));
            };
            connect(cb, &QCheckBox::toggled, this, [this, push](bool on) {
                hud_setup_.enabled = on;
                push();
            });

            // Where the typed text comes from, and the seed for code and glyphs.
            auto* source_row = new QHBoxLayout();
            auto* source_label = new QLabel("Text");
            source_label->setFixedWidth(72);
            source_label->setStyleSheet("color: #aaa; font-size: 11px;");
            hud_source_combo_ = new QComboBox();
            hud_source_combo_->addItems({"Text", "C++ code", "Alien glyphs", "Text file"});
            hud_source_combo_->setStyleSheet("QComboBox { color:#ccc; font-size:11px; }");
            hud_source_combo_->setToolTip(
                "Text: the text below, typed out and repeated.\n"
                "C++ code: kaos-reactor's own source, passages from its files scrolling like a "
                "terminal.\n"
                "Alien glyphs: an invented script, scrolling like a terminal.\n"
                "Text file: passages from random places in a text file, scrolling like a "
                "terminal.\n"
                "Code, glyphs and text files type on without end; Typing sets the speed and Music adds a "
                "burst on every hit.");
            hud_seed_spin_ = new QSpinBox();
            hud_seed_spin_->setRange(1, 9999);
            hud_seed_spin_->setValue(hud_setup_.seed);
            hud_seed_spin_->setPrefix("Seed ");
            hud_seed_spin_->setStyleSheet("QSpinBox { color:#ccc; font-size:11px; }");
            hud_seed_spin_->setToolTip("C++ code: which files and passages, in what order.\n"
                                       "Alien glyphs: the alphabet, its words and its lines.\n"
                                       "Text file: which passages, in what order.");
            hud_seed_spin_->setVisible(false);
            source_row->addWidget(source_label);
            source_row->addWidget(hud_source_combo_, 1);
            source_row->addWidget(hud_seed_spin_);
            rows_l->addLayout(source_row);

            hud_text_edit_ = new QPlainTextEdit();
            hud_text_edit_->setPlainText(DefaultHudText());
            hud_setup_.text = DefaultHudText();
            hud_text_edit_->setFixedHeight(96);
            hud_text_edit_->setStyleSheet(
                "QPlainTextEdit { color:#ccc; background:#151515; font-family: monospace; "
                "font-size:10px; }");
            hud_text_edit_->setToolTip("The text block, typed out line by line.");
            rows_l->addWidget(hud_text_edit_);
            hud_file_row_ = new QWidget();
            auto* file_l  = new QHBoxLayout(hud_file_row_);
            file_l->setContentsMargins(0, 0, 0, 0);
            auto* file_btn = new QPushButton("Load Text File...");
            file_btn->setStyleSheet("QPushButton { color:#ccc; font-size:11px; }");
            file_btn->setToolTip("A text file whose passages the HUD types, from random places "
                                 "picked by the Seed. Long lines are wrapped.");
            hud_file_label_ = new QLabel("No file");
            hud_file_label_->setStyleSheet("color: #888; font-size: 10px;");
            hud_file_label_->setMinimumWidth(0);
            hud_file_label_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
            file_l->addWidget(file_btn);
            file_l->addWidget(hud_file_label_, 1);
            hud_file_row_->setVisible(false);
            rows_l->addWidget(hud_file_row_);
            connect(file_btn, &QPushButton::clicked, this, [this, push]() {
                const QString path = QFileDialog::getOpenFileName(
                    this, "Load Text File", {}, "Text Files (*.txt *.md *.text);;All Files (*)",
                    nullptr, QFileDialog::DontUseNativeDialog);
                if (!path.isEmpty() && load_hud_text_file(path)) push();
            });

            connect(hud_text_edit_, &QPlainTextEdit::textChanged, this, [this, push]() {
                hud_setup_.text = hud_text_edit_->toPlainText();
                push();
            });
            connect(hud_source_combo_, &QComboBox::currentIndexChanged, this, [this, push](int i) {
                hud_setup_.source = std::clamp(i, 0, int(kHudSourceCount) - 1);
                hud_text_edit_->setVisible(hud_setup_.source == kHudSourceText);
                hud_seed_spin_->setVisible(hud_setup_.source != kHudSourceText);
                hud_file_row_->setVisible(hud_setup_.source == kHudSourceFile);
                push();
            });
            connect(hud_seed_spin_, &QSpinBox::valueChanged, this, [this, push](int v) {
                hud_setup_.seed = v;
                push();
            });

            auto* toggles = new QGridLayout();   // two columns, to fit the panel
            int toggle_count = 0;
            const auto toggle = [&](const char* name, bool HudSetup::* field, const char* tip) {
                auto* t = new QCheckBox(name);
                t->setChecked(hud_setup_.*field);
                t->setStyleSheet("QCheckBox { color: #aaa; font-size: 10px; }");
                t->setToolTip(tip);
                toggles->addWidget(t, toggle_count / 2, toggle_count % 2);
                ++toggle_count;
                connect(t, &QCheckBox::toggled, this, [this, field, push](bool v) {
                    hud_setup_.*field = v;
                    push();
                });
                return t;
            };
            hud_marks_cb_    = toggle("Marks", &HudSetup::marks, "\"+\" marks, in the corners or a grid.");
            hud_frame_cb_    = toggle("Frame", &HudSetup::frame, "Corner brackets.");
            hud_lines_cb_    = toggle("Lines", &HudSetup::lines, "Rules beside and under the text.");
            hud_readouts_cb_ = toggle("Readouts", &HudSetup::readouts,
                                      "Time code, level bars and the hit count under the text.");
            rows_l->addLayout(toggles);

            add_fx_extras(rows_l, cb, "hud", "HUD", {
                {"opacity", "Opacity", 0, 100, 85, 0.01f, false, &EffectParams::hud_opacity,
                 "How strongly the HUD shows."},
                {"size", "Text Size", 0, 100, 30, 0.01f, false, &EffectParams::hud_size,
                 "Size of the text."},
                {"x", "Text X", 0, 100, 6, 0.01f, false, &EffectParams::hud_x,
                 "Where the text block starts, from the left."},
                {"y", "Text Y", 0, 100, 14, 0.01f, false, &EffectParams::hud_y,
                 "Where the text block starts, from the top."},
                {"typing", "Typing", 0, 100, 40, 0.01f, false, &EffectParams::hud_typing,
                 "How fast the text types itself out (Text waits at the end and starts "
                 "again; code and glyphs scroll on)."},
                {"flicker", "Flicker", 0, 100, 30, 0.01f, false, &EffectParams::hud_flicker,
                 "How often the HUD dims or drops out for a frame; more on the hit."},
                {"react", "Music", 0, 100, 50, 0.01f, false, &EffectParams::hud_react,
                 "How much hits flash the HUD and shove lines of text sideways; with code "
                 "or glyphs, how much each hit types in a burst."},
                {"grid", "Grid", 0, 100, 0, 0.01f, false, &EffectParams::hud_grid,
                 "0: \"+\" marks in the corners only; higher: a grid of them."},
            });
            add_audio_inputs(rows_l, kAudioHud);

            auto* panel = new QWidget();
            auto* pl = new QVBoxLayout(panel);
            pl->setContentsMargins(0, 0, 0, 0);
            pl->setSpacing(0);
            pl->addWidget(cb);
            pl->addWidget(rows_w);
            parameter_layout->addWidget(panel);
        }

        // A colour effect with Intensity and Feedback rows; returns its rows layout
        // for more controls.
        auto make_color_effect = [&](int fx, const char* name, float EffectParams::* int_fld,
                                     float EffectParams::* fb_fld, const char* tip) -> QVBoxLayout* {
            auto* cb = new QCheckBox(name);
            cb->setChecked(false);
            cb->setToolTip(tip);
            cb->setStyleSheet(
                "QCheckBox { color: #ccc; font-size: 11px; padding: 2px 0; }"
                "QCheckBox::indicator { width: 13px; height: 13px; }");
            auto* rows_w = new QWidget();
            rows_w->setVisible(false);
            // The effect's own rows (callers add more), then its audio inputs.
            auto* outer_l = new QVBoxLayout(rows_w);
            outer_l->setContentsMargins(8, 2, 4, 4);
            outer_l->setSpacing(4);
            auto* rows_l = new QVBoxLayout();
            rows_l->setSpacing(4);
            outer_l->addLayout(rows_l);
            auto* audio_l = new QVBoxLayout();
            audio_l->setSpacing(4);
            outer_l->addLayout(audio_l);
            add_audio_inputs(audio_l, fx);
            auto slider_row = [&](const char* lbl, int def, QCheckBox** out_auto) {
                auto* row = new QHBoxLayout();
                auto* label = new QLabel(lbl);
                label->setFixedWidth(72);
                label->setStyleSheet("color: #aaa; font-size: 11px;");
                auto* slider = new QSlider(Qt::Horizontal);
                slider->setRange(0, 100);
                slider->setValue(def);
                slider->setStyleSheet(slider_style);
                auto* auto_cb = new QCheckBox("Auto");
                auto_cb->setStyleSheet(
                    "QCheckBox { color: #555; font-size: 9px; }"
                    "QCheckBox::indicator { width: 10px; height: 10px; }");
                auto_cb->setFixedWidth(46);
                row->addWidget(label);
                row->addWidget(slider);
                row->addWidget(auto_cb);
                rows_l->addLayout(row);
                *out_auto = auto_cb;
                return slider;
            };
            QCheckBox *int_au = nullptr, *fb_au = nullptr;
            QSlider* int_sl = slider_row("Intensity", 100, &int_au);
            QSlider* fb_sl  = slider_row("Feedback", 0, &fb_au);
            auto* int_lane = make_lane(name, int_fld, cb);
            auto* fb_lane  = make_lane(QString("%1 Feedback").arg(name), fb_fld, cb);
            effect_widgets_[fx] = {cb, int_sl, int_au, int_lane, fb_sl, fb_au, fb_lane,
                                   nullptr, nullptr, nullptr};
            connect(cb, &QCheckBox::toggled, rows_w, &QWidget::setVisible);
            connect(cb, &QCheckBox::toggled, this,
                [this, int_sl, int_au, int_lane, fb_sl, fb_au, fb_lane, int_fld, fb_fld](bool on) {
                    int_lane->setVisible(on && int_au->isChecked());
                    fb_lane->setVisible(on && fb_au->isChecked());
                    if (!on) {
                        effect_params_.*int_fld = 0.f;
                        effect_params_.*fb_fld  = 0.f;
                    } else {
                        if (!int_au->isChecked()) effect_params_.*int_fld = int_sl->value() / 100.f;
                        if (!fb_au->isChecked())  effect_params_.*fb_fld  = fb_sl->value() / 100.f;
                    }
                    update_time_label(static_cast<int>(media_player_->position()));
                });
            connect(int_sl, &QSlider::valueChanged, this, [this, cb, int_sl, int_au, int_fld](int) {
                if (cb->isChecked() && !int_au->isChecked()) {
                    effect_params_.*int_fld = int_sl->value() / 100.f;
                    update_time_label(static_cast<int>(media_player_->position()));
                }
            });
            connect(fb_sl, &QSlider::valueChanged, this, [this, cb, fb_sl, fb_au, fb_fld](int) {
                if (cb->isChecked() && !fb_au->isChecked()) {
                    effect_params_.*fb_fld = fb_sl->value() / 100.f;
                    update_time_label(static_cast<int>(media_player_->position()));
                }
            });
            connect(int_au, &QCheckBox::toggled, this, [this, int_lane, int_sl, cb, int_fld](bool on) {
                int_lane->setVisible(on && cb->isChecked());
                int_sl->setEnabled(!on);
                if (!on && cb->isChecked()) effect_params_.*int_fld = int_sl->value() / 100.f;
                update_time_label(static_cast<int>(media_player_->position()));
            });
            connect(fb_au, &QCheckBox::toggled, this, [this, fb_lane, fb_sl, cb, fb_fld](bool on) {
                fb_lane->setVisible(on && cb->isChecked());
                fb_sl->setEnabled(!on);
                if (!on && cb->isChecked()) effect_params_.*fb_fld = fb_sl->value() / 100.f;
                update_time_label(static_cast<int>(media_player_->position()));
            });
            auto* panel = new QWidget();
            auto* pl = new QVBoxLayout(panel);
            pl->setContentsMargins(0, 0, 0, 0);
            pl->setSpacing(0);
            pl->addWidget(cb);
            pl->addWidget(rows_w);
            effect_panels[fx] = panel;
            return rows_l;
        };
        auto small_combo = [&](QVBoxLayout* l, const char* lbl, QStringList items, int def,
                               const char* tip) {
            auto* row = new QHBoxLayout();
            auto* label = new QLabel(lbl);
            label->setFixedWidth(72);
            label->setStyleSheet("color: #aaa; font-size: 11px;");
            auto* combo = new QComboBox();
            combo->addItems(items);
            combo->setCurrentIndex(def);
            combo->setStyleSheet("QComboBox { color:#ccc; font-size:11px; }");
            combo->setToolTip(tip);
            row->addWidget(label);
            row->addWidget(combo, 1);
            l->addLayout(row);
            return combo;
        };

        // ── Gradient Map ──────────────────────────────────────────────────────
        {
            QVBoxLayout* rows_l = make_color_effect(FX_GRADIENT_MAP, "Gradient Map",
                &EffectParams::grad_intensity, &EffectParams::grad_feedback,
                "Recolours the picture through a gradient: by luminance, or by the distance "
                "from a mask's edge (hot at the edge, a heat map around a portal).");
            QCheckBox* eff_cb = effect_widgets_[FX_GRADIENT_MAP].enabled_cb;
            grad_preset_combo_ = small_combo(rows_l, "Gradient", GradientPresetNames(), 0,
                "A preset gradient; Custom keeps the Stops as typed.");
            auto* stops_row = new QHBoxLayout();
            auto* stops_label = new QLabel("Stops");
            stops_label->setFixedWidth(72);
            stops_label->setStyleSheet("color: #aaa; font-size: 11px;");
            grad_stops_edit_ = new QLineEdit();
            grad_stops_edit_->setStyleSheet("QLineEdit { color:#ccc; font-size:11px; }");
            grad_stops_edit_->setToolTip(
                "Up to 8 colours, dark end first, separated by commas: #rrggbb or "
                "#rrggbb@position (0 to 1). Without positions they are spaced evenly.");
            stops_row->addWidget(stops_label);
            stops_row->addWidget(grad_stops_edit_, 1);
            rows_l->addLayout(stops_row);
            connect(grad_preset_combo_, &QComboBox::currentIndexChanged, this, [this](int i) {
                const QString stops = GradientPresetStops(i);
                if (!stops.isEmpty()) grad_stops_edit_->setText(stops);
            });
            grad_stops_edit_->setText(GradientPresetStops(0));   // before connecting: no time label yet
            ParseGradientStops(grad_stops_edit_->text(), effect_params_);
            connect(grad_stops_edit_, &QLineEdit::textChanged, this, [this](const QString& text) {
                ParseGradientStops(text, effect_params_);
                update_time_label(static_cast<int>(media_player_->position()));
            });
            grad_source_combo_ = small_combo(rows_l, "Source",
                {"Luminance", "Mask 1 Edge", "Mask 2 Edge", "Mask 3 Edge"}, 0,
                "Luminance: dark to light picks along the gradient.\nMask Edge: the "
                "distance from that mask's edge, hot at the edge and cooling over Spread.");
            connect(grad_source_combo_, &QComboBox::currentIndexChanged, this, [this](int i) {
                effect_params_.grad_source = float(i);
                update_time_label(static_cast<int>(media_player_->position()));
            });
            add_fx_extras(rows_l, eff_cb, "gradient_map", "Gradient Map", {
                {"spread", "Spread", 1, 100, 30, 0.01f, false, &EffectParams::grad_spread,
                 "Mask Edge source: how far from the edge the gradient reaches."},
                {"luma", "Luma", 0, 100, 30, 0.01f, false, &EffectParams::grad_luma,
                 "Mask Edge source: how much the picture's own brightness textures it."},
                {"cycle", "Cycle", 0, 100, 0, 0.01f, false, &EffectParams::grad_cycle_speed,
                 "Scrolls the gradient through the picture, faster with the music."},
                {"react", "React", 0, 100, 50, 0.01f, false, &EffectParams::grad_react,
                 "The Pulse input pushes the gradient along; Heat heats it and widens the spread."},
            });
            FxExtra& cy = find_extra("gradient_map", "cycle");
            grad_spin_.speed_slider = cy.slider;
            grad_spin_.speed_auto   = cy.auto_cb;
            grad_spin_.speed_lane   = cy.lane;
        }

        // ── LUT ───────────────────────────────────────────────────────────────
        {
            QVBoxLayout* rows_l = make_color_effect(FX_LUT, "LUT",
                &EffectParams::lut_intensity, &EffectParams::lut_feedback,
                "A colour grade from a 3D LUT: a .cube file, or matched to a reference "
                "picture dropped on this panel.");
            build_lut_panel(rows_l, effect_panels[FX_LUT]);
        }

        // ── Mask Glow ─────────────────────────────────────────────────────────
        {
            QVBoxLayout* rows_l = make_color_effect(FX_MASK_GLOW, "Mask Glow",
                &EffectParams::mask_glow_intensity, &EffectParams::mask_glow_feedback,
                "A glowing halo with a chromatic, iridescent fringe around a mask's edge "
                "(its colour, reach and fringe are set in Masks). Hits flare it.");
            glow_mask_combo_ = small_combo(rows_l, "Mask", {"Mask 1", "Mask 2", "Mask 3"}, 0,
                "Which mask's edge glows.");
            connect(glow_mask_combo_, &QComboBox::currentIndexChanged, this, [this](int i) {
                effect_params_.mask_glow_mask = float(i + 1);
                update_time_label(static_cast<int>(media_player_->position()));
            });
        }

        // ── Strip Offset (warp): strips of the frame sliding sideways on the hit ──
        {
            QVBoxLayout* rows_l = make_color_effect(FX_SLICES, "Strip Offset",
                &EffectParams::slice_intensity, &EffectParams::slice_feedback,
                "Cuts the frame into strips; on each Step hit some of them jump sideways, "
                "further with Pulse and Swell.");
            slice_dir_combo_ = small_combo(rows_l, "Strips", {"Horizontal", "Vertical"}, 0,
                "Horizontal strips slide left and right; vertical ones up and down.");
            connect(slice_dir_combo_, &QComboBox::currentIndexChanged, this, [this](int i) {
                effect_params_.slice_direction = float(i);
                update_time_label(static_cast<int>(media_player_->position()));
            });
            add_fx_extras(rows_l, effect_widgets_[FX_SLICES].enabled_cb, "strip_offset", "Strip Offset", {
                {"count", "Strips", 0, 100, 30, 0.01f, false, &EffectParams::slice_count,
                 "How many strips: 4 to 64."},
                {"react", "React", 0, 100, 70, 0.01f, false, &EffectParams::slice_react,
                 "How much the Pulse and Swell inputs throw the strips."},
            });
        }

        // A source picker and its "Compute Model Depth first" note, for the depth effects.
        const auto depth_source = [&](QVBoxLayout* rows_l, float EffectParams::* field,
                                      QComboBox** out) {
            *out = small_combo(rows_l, "Depth", {"Model Depth", "Luma Depth"}, 0,
                "Model Depth: the depth map from Depth > Compute Model Depth.\nLuma Depth: "
                "the picture's smoothed brightness as a stand-in (bright is far), for "
                "pictures with none.");
            connect(*out, &QComboBox::currentIndexChanged, this, [this, field](int i) {
                effect_params_.*field = float(i);
                update_time_label(static_cast<int>(media_player_->position()));
            });
            add_depth_note(rows_l, *out, 0, "or use Luma Depth.");
        };

        // ── Depth Fog: fog that thickens with the depth ─────────────────────
        {
            QVBoxLayout* rows_l = make_color_effect(FX_DEPTH_FOG, "Depth Fog",
                &EffectParams::fog_intensity, &EffectParams::fog_feedback,
                "Fog of a colour that thickens with distance, from the Model Depth map (or "
                "the luma stand-in). The music can thicken it and roll it in nearer.");
            QCheckBox* eff_cb = effect_widgets_[FX_DEPTH_FOG].enabled_cb;
            depth_source(rows_l, &EffectParams::fog_source, &fog_source_combo_);
            connect(eff_cb, &QCheckBox::toggled, this, [this](bool) { depth_users_changed(); });
            auto* row = new QHBoxLayout();
            auto* label = new QLabel("Colour");
            label->setFixedWidth(72);
            label->setStyleSheet("color: #aaa; font-size: 11px;");
            fog_color_btn_ = new QPushButton();
            fog_color_btn_->setFixedHeight(18);
            fog_color_btn_->setToolTip("The colour of the fog.");
            row->addWidget(label);
            row->addWidget(fog_color_btn_, 1);
            rows_l->addLayout(row);
            set_fog_color(QColor::fromRgbF(effect_params_.fog_color[0], effect_params_.fog_color[1],
                                           effect_params_.fog_color[2]));
            connect(fog_color_btn_, &QPushButton::clicked, this, [this]() {
                const QColor before = QColor::fromRgbF(effect_params_.fog_color[0],
                    effect_params_.fog_color[1], effect_params_.fog_color[2]);
                QColorDialog dlg(before, this);
                dlg.setOption(QColorDialog::DontUseNativeDialog);
                connect(&dlg, &QColorDialog::currentColorChanged, this,
                        [this](const QColor& c) { set_fog_color(c); });
                if (dlg.exec() != QDialog::Accepted) set_fog_color(before);
            });
            add_fx_extras(rows_l, eff_cb, "depth_fog", "Depth Fog", {
                {"density", "Density", 0, 100, 50, 0.01f, false, &EffectParams::fog_density,
                 "How thick the fog gets at the End depth."},
                {"start", "Start", 0, 100, 30, 0.01f, false, &EffectParams::fog_start,
                 "Depth where the fog begins (0 is the nearest, 100 the farthest)."},
                {"end", "End", 0, 100, 100, 0.01f, false, &EffectParams::fog_end,
                 "Depth where the fog is thickest."},
                {"height", "Low Lying", 0, 100, 0, 0.01f, false, &EffectParams::fog_height,
                 "Thins the fog toward the top of the frame, so it lies low."},
                {"react", "Music", 0, 100, 60, 0.01f, false, &EffectParams::fog_react,
                 "How much the Thicken and Roll In inputs move the fog."},
            });
        }

        // ── Depth Parallax (warp): a 2.5D camera move over the depth ────────
        {
            QVBoxLayout* rows_l = make_color_effect(FX_DEPTH_PARALLAX, "Depth Parallax",
                &EffectParams::par_intensity, &EffectParams::par_feedback,
                "A 2.5D camera move: the picture is displaced by its depth as a virtual camera "
                "pushes in, orbits or sways, so near things move against far ones. Gaps that "
                "open behind near things are filled by stretching what is behind them.");
            QCheckBox* eff_cb = effect_widgets_[FX_DEPTH_PARALLAX].enabled_cb;
            depth_source(rows_l, &EffectParams::par_source, &par_source_combo_);
            connect(eff_cb, &QCheckBox::toggled, this, [this](bool) { depth_users_changed(); });
            par_motion_combo_ = small_combo(rows_l, "Motion", {"Push In", "Orbit", "Sway"}, 0,
                "Push In: the camera moves in and back.\nOrbit: it circles the picture.\n"
                "Sway: it slides from side to side.");
            connect(par_motion_combo_, &QComboBox::currentIndexChanged, this, [this](int i) {
                effect_params_.par_motion = float(i);
                update_time_label(static_cast<int>(media_player_->position()));
            });
            par_edges_combo_ = small_combo(rows_l, "Edges", {"Stretch", "Zoom In"}, 1,
                "Stretch: the frame's edge pixels stretch where the move uncovers them.\n"
                "Zoom In: zooms in just enough to keep the edges covered.");
            connect(par_edges_combo_, &QComboBox::currentIndexChanged, this, [this](int i) {
                effect_params_.par_edges = float(i);
                update_time_label(static_cast<int>(media_player_->position()));
            });
            add_fx_extras(rows_l, eff_cb, "depth_parallax", "Depth Parallax", {
                {"speed", "Speed", 0, 100, 30, 0.01f, false, &EffectParams::par_speed,
                 "How fast the camera moves, faster with the music's pace."},
                {"react", "Music", 0, 100, 60, 0.01f, false, &EffectParams::par_react,
                 "How much the Deepen and Pulse inputs push the camera."},
            });
            FxExtra& sp = find_extra("depth_parallax", "speed");
            par_spin_.speed_slider = sp.slider;
            par_spin_.speed_auto   = sp.auto_cb;
            par_spin_.speed_lane   = sp.lane;
        }

        // ── Per-effect Mask / Blend rows ──────────────────────────────────────
        for (int fx = 0; fx < FX_COUNT; ++fx) {
            QWidget* panel = effect_panels[fx];
            if (!panel || fx == FX_TRAILS) continue;
            auto* header = panel->findChild<QCheckBox*>(QString(), Qt::FindDirectChildrenOnly);
            add_comp_row(static_cast<QVBoxLayout*>(panel->layout()), header, fx, is_uv_warp(fx),
                         slider_style);
        }

        auto* warp_heading = new QLabel("Warps");
        warp_heading->setStyleSheet(
            "color: #666; font-size: 10px; font-weight: bold; text-transform: uppercase; padding-top: 4px;");
        parameter_layout->addWidget(warp_heading);

        warp_list_ = new ReorderableEffectList();
        for (int fx : kDefaultWarpOrder) {
            if (effect_panels[fx])
                warp_list_->add_panel(effect_panels[fx], fx);
        }
        parameter_layout->addWidget(warp_list_);

        auto* color_heading = new QLabel("Color");
        color_heading->setStyleSheet(
            "color: #666; font-size: 10px; font-weight: bold; text-transform: uppercase; padding-top: 4px;");
        parameter_layout->addWidget(color_heading);

        color_list_ = new ReorderableEffectList();
        for (int fx : kDefaultColorOrder) {
            if (effect_panels[fx])
                color_list_->add_panel(effect_panels[fx], fx);
        }
        parameter_layout->addWidget(color_list_);

        auto sync_effect_order = [this]() {
            auto combined = warp_list_->order();
            auto colors = color_list_->order();
            combined.insert(combined.end(), colors.begin(), colors.end());
            preview_widget_->set_effect_order(combined);
            update_time_label(static_cast<int>(media_player_->position()));
        };
        connect(warp_list_, &ReorderableEffectList::order_changed, this, sync_effect_order);
        connect(color_list_, &ReorderableEffectList::order_changed, this, sync_effect_order);

        // ── Cinematic Zoom ────────────────────────────────────────────────────
        {
            auto* cin_checkbox = new QCheckBox("Cinematic Zoom");
            cinematic_checkbox_ = cin_checkbox;
            cin_checkbox->setChecked(false);
            cin_checkbox->setStyleSheet(
                "QCheckBox { color: #ccc; font-size: 11px; padding: 2px 0; }"
                "QCheckBox::indicator { width: 13px; height: 13px; }");

            auto* cin_rows = new QWidget();
            cin_rows->setVisible(false);
            auto* cin_layout = new QVBoxLayout(cin_rows);
            cin_layout->setContentsMargins(8, 2, 4, 4);
            cin_layout->setSpacing(6);

            cinematic_target_widget_ = new CinematicTargetWidget();
            cin_layout->addWidget(cinematic_target_widget_);

            auto* zoom_row = new QHBoxLayout();
            auto* zoom_label = new QLabel("Zoom");
            zoom_label->setFixedWidth(70);
            zoom_label->setStyleSheet("color: #aaa; font-size: 11px;");
            auto* zoom_slider = new QSlider(Qt::Horizontal);
            cinematic_zoom_slider_ = zoom_slider;
            zoom_slider->setRange(0, 100);
            zoom_slider->setValue(50);
            zoom_slider->setStyleSheet(slider_style);
            zoom_row->addWidget(zoom_label);
            zoom_row->addWidget(zoom_slider);
            cin_layout->addLayout(zoom_row);

            connect(cin_checkbox, &QCheckBox::toggled, cin_rows, &QWidget::setVisible);
            auto* reverse_checkbox = new QCheckBox("Reverse");
            cinematic_reverse_checkbox_ = reverse_checkbox;
            reverse_checkbox->setChecked(false);
            reverse_checkbox->setStyleSheet(
                "QCheckBox { color: #aaa; font-size: 11px; padding: 2px 0; }"
                "QCheckBox::indicator { width: 13px; height: 13px; }");
            cin_layout->addWidget(reverse_checkbox);

            connect(cin_checkbox, &QCheckBox::toggled, this, [this](bool checked) {
                cinematic_enabled_ = checked;
                update_time_label(static_cast<int>(media_player_->position()));
            });
            connect(reverse_checkbox, &QCheckBox::toggled, this, [this](bool checked) {
                cinematic_reversed_ = checked;
                update_time_label(static_cast<int>(media_player_->position()));
            });
            connect(zoom_slider, &QSlider::valueChanged, this, [this](int v) {
                cinematic_zoom_amount_ = v / 100.f;
                update_time_label(static_cast<int>(media_player_->position()));
            });
            connect(cinematic_target_widget_, &CinematicTargetWidget::target_changed,
                    this, [this](QPointF pos) {
                        cinematic_target_x_ = static_cast<float>(pos.x());
                        cinematic_target_y_ = static_cast<float>(pos.y());
                        update_time_label(static_cast<int>(media_player_->position()));
                    });

            parameter_layout->addWidget(cin_checkbox);
            parameter_layout->addWidget(cin_rows);
        }

        // ── Watercolor: the picture repainted with wet pigment on paper ──────────
        {
            auto* cb = new QCheckBox("Watercolor");
            cb->setStyleSheet(
                "QCheckBox { color: #ccc; font-size: 11px; padding: 2px 0; }"
                "QCheckBox::indicator { width: 13px; height: 13px; }");
            cb->setToolTip("Repaints the picture or video in watercolour that keeps flowing.\n"
                           "The Swell input stirs the paint and Pulse hits drop water into it.\n"
                           "Paints everything above it; drag it anywhere in Color or Warps.");
            watercolor_enabled_cb_ = cb;

            auto* rows_w = new QWidget();
            rows_w->setVisible(false);
            auto* rows_l = new QVBoxLayout(rows_w);
            rows_l->setContentsMargins(8, 2, 4, 4);
            rows_l->setSpacing(4);
            add_fx_extras(rows_l, cb, "watercolor", "Watercolor", {
                {"brush", "Brush", 0, 100, 35, 0.01f, false, &EffectParams::paint_brush,
                 "Size of the washes: higher simplifies the picture more."},
                {"wetness", "Wetness", 0, 100, 70, 0.01f, false, &EffectParams::paint_wetness,
                 "How far the paint flows and bleeds before the picture is painted over it again."},
                {"follow", "Follow", 0, 100, 35, 0.01f, false, &EffectParams::paint_follow,
                 "How quickly the paint catches up with the picture. Low lets it drift and smear "
                 "for seconds; raise it for fast video."},
                {"blooms", "Blooms", 0, 100, 50, 0.01f, false, &EffectParams::paint_blooms,
                 "Spots of colour, taken from elsewhere in the picture, that burst open on hits."},
                {"edges", "Edges", 0, 100, 40, 0.01f, false, &EffectParams::paint_edges,
                 "Dark rims where a wash has dried."},
                {"paper", "Paper", 0, 100, 15, 0.01f, false, &EffectParams::paint_paper,
                 "Paper texture, and pigment settling into it."},
                {"pigment", "Pigment", 0, 200, 100, 0.01f, false, &EffectParams::paint_pigment,
                 "Strength of the paint: low is a pale wash, high is heavy and dark."},
                {"coverage", "Coverage", 0, 100, 100, 0.01f, false, &EffectParams::paint_coverage,
                 "How much of the paper is painted. Automate it from 0 to 100 to have the "
                 "picture paint itself in."},
                {"react", "Music", 0, 100, 60, 0.01f, false, &EffectParams::paint_react,
                 "How much the Swell input stirs the paint and Pulse hits drop water into it."},
            });
            add_audio_inputs(rows_l, kAudioWatercolor);

            auto* panel = new QWidget();
            auto* pl = new QVBoxLayout(panel);
            pl->setContentsMargins(0, 0, 0, 0);
            pl->setSpacing(0);
            pl->addWidget(cb);
            pl->addWidget(rows_w);
            color_list_->add_panel(panel, FX_WATERCOLOR);
            color_list_->share_panel(FX_WATERCOLOR, warp_list_);
            connect(cb, &QCheckBox::toggled, rows_w, &QWidget::setVisible);
            connect(cb, &QCheckBox::toggled, this, [this](bool on) {
                preview_widget_->set_watercolor(on);
                update_time_label(static_cast<int>(media_player_->position()));
            });
        }

        // ── Datamosh: the picture decoded without its keyframes ─────────────────
        {
            auto* cb = new QCheckBox("Datamosh");
            cb->setStyleSheet(
                "QCheckBox { color: #ccc; font-size: 11px; padding: 2px 0; }"
                "QCheckBox::indicator { width: 13px; height: 13px; }");
            cb->setToolTip("Breaks the picture like a damaged video: on a hit the picture smears "
                           "and melts into the motion, then the clean picture returns.\n"
                           "Moshes everything above it; drag it anywhere in Color or Warps.");
            datamosh_enabled_cb_ = cb;

            auto* rows_w = new QWidget();
            rows_w->setVisible(false);
            auto* rows_l = new QVBoxLayout(rows_w);
            rows_l->setContentsMargins(8, 2, 4, 4);
            rows_l->setSpacing(4);
            auto* hint = new QLabel("A mosh starts on a hit, smears for a while, then the clean "
                                    "picture returns.");
            hint->setWordWrap(true);
            hint->setStyleSheet("color: #777; font-size: 10px;");
            rows_l->addWidget(hint);
            auto combo_row = [&](QVBoxLayout* l, const char* lbl, QStringList items, int def,
                                 const char* tip) {
                auto* row = new QHBoxLayout();
                auto* label = new QLabel(lbl);
                label->setFixedWidth(72);
                label->setStyleSheet("color: #aaa; font-size: 11px;");
                label->setToolTip(tip);
                auto* combo = new QComboBox();
                combo->addItems(items);
                combo->setCurrentIndex(def);
                combo->setStyleSheet("QComboBox { color:#ccc; font-size:11px; }");
                combo->setToolTip(tip);
                combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
                combo->setMinimumContentsLength(6);
                row->addWidget(label);
                row->addWidget(combo, 1);
                l->addLayout(row);
                return combo;
            };
            auto check_row = [&](QVBoxLayout* l, const char* text, bool on, const char* tip) {
                auto* c = new QCheckBox(text);
                c->setChecked(on);
                c->setStyleSheet("QCheckBox { color: #aaa; font-size: 11px; }");
                c->setToolTip(tip);
                l->addWidget(c);
                return c;
            };
            // Rows that show only for some settings live in their own widget.
            auto sub_rows = [&](QVBoxLayout* l) {
                auto* w = new QWidget();
                auto* wl = new QVBoxLayout(w);
                wl->setContentsMargins(0, 0, 0, 0);
                wl->setSpacing(4);
                l->addWidget(w);
                return std::pair<QWidget*, QVBoxLayout*>{w, wl};
            };
            auto redraw = [this]() { update_time_label(static_cast<int>(media_player_->position())); };

            // ── Trigger ──
            sub_hdr(rows_l, "Trigger");
            add_audio_inputs(rows_l, kAudioDatamosh, {}, {}, {0});
            add_fx_extras(rows_l, cb, "datamosh", "Datamosh", {
                {"probability", "Probability", 0, 100, 70, 0.01f, false, &EffectParams::mosh_chance,
                 "The chance that a hit starts a mosh. A new mosh waits until the last one is over."},
            });
            add_audio_inputs(rows_l, kAudioDatamosh, {}, {}, {1});
            {
                auto* row = new QHBoxLayout();
                mosh_cuts_cb_ = new QCheckBox("Mosh between clips");
                mosh_cuts_cb_->setChecked(effect_params_.mosh_cuts > 0.5f);
                mosh_cuts_cb_->setStyleSheet("QCheckBox { color: #aaa; font-size: 11px; }");
                mosh_cuts_cb_->setToolTip("Where one clip on the timeline (or a shuffle jump) gives "
                                          "way to the next, the old picture melts into the new one "
                                          "instead of cutting.");
                auto* refresh = new QPushButton("Refresh");
                refresh->setStyleSheet("QPushButton { color:#ccc; font-size:11px; padding:2px 8px; }");
                refresh->setToolTip("Brings the clean picture back now (preview only).");
                row->addWidget(mosh_cuts_cb_);
                row->addStretch(1);
                row->addWidget(refresh);
                rows_l->addLayout(row);
                connect(mosh_cuts_cb_, &QCheckBox::toggled, this, [this, redraw](bool on) {
                    effect_params_.mosh_cuts = on ? 1.f : 0.f;
                    redraw();
                });
                connect(refresh, &QPushButton::clicked, this,
                        [this]() { preview_widget_->refresh_datamosh(); });
            }

            // ── Duration ──
            sub_hdr(rows_l, "Duration");
            mosh_length_combo_ = combo_row(rows_l, "Duration", {"Seconds", "Beats"},
                int(effect_params_.mosh_length_mode),
                "How long a mosh lasts: a number of seconds, or a number of beats.");
            auto [secs_w, secs_l] = sub_rows(rows_l);
            add_fx_extras(secs_l, cb, "datamosh", "Datamosh", {
                {"seconds", "Seconds", 1, 100, 15, 0.1f, false, &EffectParams::mosh_hold,
                 "How many seconds a mosh lasts; louder hits last longer."},
            });
            auto [beats_w, beats_l] = sub_rows(rows_l);
            add_fx_extras(beats_l, cb, "datamosh", "Datamosh", {
                {"beats", "Beats", 1, 16, 4, 1.f, true, &EffectParams::mosh_hits,
                 "How many beats a mosh lasts."},
            });
            add_audio_inputs(beats_l, kAudioDatamosh, {}, {}, {7});
            mosh_bar_cb_ = check_row(rows_l, "End on downbeat", effect_params_.mosh_bar > 0.5f,
                "With Duration in beats, the mosh runs on to the first beat of the next bar, so "
                "the clean picture returns on the downbeat.");
            connect(mosh_bar_cb_, &QCheckBox::toggled, this, [this, redraw](bool on) {
                effect_params_.mosh_bar = on ? 1.f : 0.f;
                redraw();
            });
            add_fx_extras(rows_l, cb, "datamosh", "Datamosh", {
                {"loud_extends", "Loud parts extend it", 0, 100, 30, 0.01f, false,
                 &EffectParams::mosh_sustain,
                 "With Duration in seconds, loud passages (a build, a drop) keep the mosh going."},
                {"loudness_size", "Loudness sets size", 0, 100, 60, 0.01f, false,
                 &EffectParams::mosh_react,
                 "How much the loudness at the hit makes the mosh longer, stronger and blockier."},
            });
            add_audio_inputs(rows_l, kAudioDatamosh, {}, {}, {5});
            auto sync_duration = [this, secs_w, beats_w](int i) {
                secs_w->setVisible(i == 0);
                beats_w->setVisible(i == 1);
                mosh_bar_cb_->setEnabled(i == 1);
            };
            sync_duration(mosh_length_combo_->currentIndex());
            connect(mosh_length_combo_, &QComboBox::currentIndexChanged, this,
                    [this, sync_duration, redraw](int i) {
                        effect_params_.mosh_length_mode = float(i);
                        sync_duration(i);
                        redraw();
                    });

            // ── Smear ──
            sub_hdr(rows_l, "Smear");
            mosh_mode_combo_ = combo_row(rows_l, "Style", {"Melt into next picture", "Bloom", "Both"},
                int(effect_params_.mosh_mode),
                "Melt into next picture: the old picture is dragged along by the new motion and "
                "melts into it.\nBloom: one moment's motion repeats, so the picture smears further "
                "and further.\nBoth: each mosh does one or the other (with Also start on: those "
                "hits bloom, the others melt).");
            connect(mosh_mode_combo_, &QComboBox::currentIndexChanged, this, [this, redraw](int i) {
                effect_params_.mosh_mode = float(i);
                redraw();
            });
            add_fx_extras(rows_l, cb, "datamosh", "Datamosh", {
                {"smear_strength", "Smear strength", 0, 300, 100, 0.01f, false,
                 &EffectParams::mosh_vectors,
                 "How far the picture is dragged: above 100 further than things really moved."},
                {"block_size", "Block size", 4, 64, 16, 1.f, true, &EffectParams::mosh_block,
                 "Size of the square blocks the picture breaks into."},
                {"bleed_through", "Bleed-through", 0, 100, 15, 0.01f, false,
                 &EffectParams::mosh_residual,
                 "How much of the new picture shows through the smear. 0 is pure smear."},
                {"fresh_blocks", "Fresh blocks", 0, 100, 20, 0.01f, false, &EffectParams::mosh_intra,
                 "How often single blocks of the new picture pop in among the smear."},
                {"compression", "Compression", 0, 100, 40, 0.01f, false,
                 &EffectParams::mosh_compression,
                 "Blockier brightness steps and blurrier colour, like a heavily compressed video."},
                {"drift", "Drift", 0, 200, 30, 0.01f, false, &EffectParams::mosh_push,
                 "Moves the picture by itself, with the music, so still pictures smear too."},
            });
            add_audio_inputs(rows_l, kAudioDatamosh, {}, {}, {6});

            // ── Accents ──
            sub_hdr(rows_l, "Accents");
            add_fx_extras(rows_l, cb, "datamosh", "Datamosh", {
                {"surge", "Motion Surge", 0, 100, 70, 0.01f, false, &EffectParams::mosh_surge,
                 "How hard each Motion Surge hit jolts the smear in a new direction."},
            });
            add_audio_inputs(rows_l, kAudioDatamosh, {}, {}, {2});
            add_fx_extras(rows_l, cb, "datamosh", "Datamosh", {
                {"jitter", "Block Jitter", 0, 100, 50, 0.01f, false, &EffectParams::mosh_jitter,
                 "How much each Block Jitter hit shakes the blocks and flashes the new picture "
                 "through."},
            });
            add_audio_inputs(rows_l, kAudioDatamosh, {}, {}, {4, 3});

            // ── Recovery ──
            sub_hdr(rows_l, "Recovery");
            mosh_return_combo_ = combo_row(rows_l, "Return",
                {"Snap", "Melt", "Pull Apart", "Wipe", "Blocks", "Glitch", "Random"}, 0,
                "How the clean picture comes back at the end of a mosh (and, with Mosh between "
                "clips, how the next clip arrives):\nSnap: all at once.\nMelt: in blobs, colour "
                "first.\nPull Apart: the old picture tears open from a point.\nWipe: the new "
                "picture wipes across a growing smear.\nBlocks: block by block.\nGlitch: a burst "
                "of scrambled blocks.\nRandom: a different one each time.");
            auto [return_w, return_l] = sub_rows(rows_l);
            add_fx_extras(return_l, cb, "datamosh", "Datamosh", {
                {"return_time", "Return time", 0, 100, 50, 0.01f, false, &EffectParams::mosh_reveal,
                 "Share of the mosh spent bringing the clean picture back."},
            });
            auto sync_return = [this, return_w](int i) {
                return_w->setVisible(i != 0);
                effect_params_.mosh_style = float(std::max(0, i - 1));   // Snap: no reveal, see set_mosh_timing
            };
            sync_return(mosh_return_combo_->currentIndex());
            connect(mosh_return_combo_, &QComboBox::currentIndexChanged, this,
                    [sync_return, redraw](int i) {
                        sync_return(i);
                        redraw();
                    });

            auto* panel = new QWidget();
            auto* pl = new QVBoxLayout(panel);
            pl->setContentsMargins(0, 0, 0, 0);
            pl->setSpacing(0);
            pl->addWidget(cb);
            pl->addWidget(rows_w);
            color_list_->add_panel(panel, FX_DATAMOSH);
            color_list_->share_panel(FX_DATAMOSH, warp_list_);
            connect(cb, &QCheckBox::toggled, rows_w, &QWidget::setVisible);
            connect(cb, &QCheckBox::toggled, this, [this](bool on) {
                preview_widget_->set_datamosh(on);
                update_time_label(static_cast<int>(media_player_->position()));
            });
        }

        // ── Pixel Sort and Slit-Scan (stage effects, like Datamosh) ──────────────
        const auto stage_panel = [&](const char* name, const char* tip, int fx,
                                     QCheckBox** out_cb) {
            auto* cb = new QCheckBox(name);
            cb->setStyleSheet(
                "QCheckBox { color: #ccc; font-size: 11px; padding: 2px 0; }"
                "QCheckBox::indicator { width: 13px; height: 13px; }");
            cb->setToolTip(tip);
            *out_cb = cb;
            auto* rows_w = new QWidget();
            rows_w->setVisible(false);
            auto* rows_l = new QVBoxLayout(rows_w);
            rows_l->setContentsMargins(8, 2, 4, 4);
            rows_l->setSpacing(4);
            auto* panel = new QWidget();
            auto* pl = new QVBoxLayout(panel);
            pl->setContentsMargins(0, 0, 0, 0);
            pl->setSpacing(0);
            pl->addWidget(cb);
            pl->addWidget(rows_w);
            color_list_->add_panel(panel, fx);
            color_list_->share_panel(fx, warp_list_);
            connect(cb, &QCheckBox::toggled, rows_w, &QWidget::setVisible);
            return rows_l;
        };
        const auto stage_combo = [&](QVBoxLayout* rows_l, const char* lbl, QStringList items,
                                     const char* tip, float EffectParams::* field) {
            auto* row = new QHBoxLayout();
            auto* label = new QLabel(lbl);
            label->setFixedWidth(72);
            label->setStyleSheet("color: #aaa; font-size: 11px;");
            auto* combo = new QComboBox();
            combo->addItems(items);
            combo->setCurrentIndex(int(effect_params_.*field));
            combo->setStyleSheet("QComboBox { color:#ccc; font-size:11px; }");
            combo->setToolTip(tip);
            row->addWidget(label);
            row->addWidget(combo, 1);
            rows_l->addLayout(row);
            connect(combo, &QComboBox::currentIndexChanged, this, [this, field](int i) {
                effect_params_.*field = float(i);
                update_time_label(static_cast<int>(media_player_->position()));
            });
            return combo;
        };
        {
            QVBoxLayout* rows_l = stage_panel("Pixel Sort",
                "Sorts runs of pixels along every row or column by brightness, hue or "
                "saturation, so they streak into smooth ramps. The Swell and Pulse inputs widen "
                "the range that sorts and lengthen the runs; each Break hit breaks them up anew.\n"
                "Sorts everything above it; drag it anywhere in Color or Warps.",
                FX_PIXEL_SORT, &pixel_sort_enabled_cb_);
            sort_dir_combo_ = stage_combo(rows_l, "Along", {"Rows", "Columns"},
                "Rows streak sideways, columns up and down.", &EffectParams::sort_direction);
            sort_key_combo_ = stage_combo(rows_l, "Sort By",
                {"Brightness", "Hue", "Saturation", "Depth"},
                "What the pixels are sorted by, and what the range below selects.\nDepth: the "
                "Model Depth map, near to far; Low and High then pick the depths that sort.",
                &EffectParams::sort_key);
            add_depth_note(rows_l, sort_key_combo_, 3);
            sort_order_combo_ = stage_combo(rows_l, "Order", {"Ascending", "Descending"},
                "Ascending: dark to bright along the run (low to high hue or saturation).",
                &EffectParams::sort_reverse);
            add_fx_extras(rows_l, pixel_sort_enabled_cb_, "pixel_sort", "Pixel Sort", {
                {"amount", "Amount", 0, 100, 100, 0.01f, false, &EffectParams::sort_amount,
                 "How much of the sorted picture shows."},
                {"low", "Low", 0, 100, 35, 0.01f, false, &EffectParams::sort_low,
                 "Pixels below this (brightness, hue or saturation) stay where they are."},
                {"high", "High", 0, 100, 100, 0.01f, false, &EffectParams::sort_high,
                 "Pixels above this stay where they are."},
                {"length", "Length", 0, 100, 50, 0.01f, false, &EffectParams::sort_length,
                 "Longest run, as a share of the row or column; runs are broken at random."},
                {"react", "Music", 0, 100, 60, 0.01f, false, &EffectParams::sort_react,
                 "How much the Swell and Pulse inputs widen the range and lengthen the runs, and "
                 "whether each Break hit breaks them up anew."},
            });
            add_audio_inputs(rows_l, kAudioPixelSort);
            connect(pixel_sort_enabled_cb_, &QCheckBox::toggled, this, [this](bool on) {
                preview_widget_->set_pixel_sort(on);
                depth_users_changed();
                update_time_label(static_cast<int>(media_player_->position()));
            });
        }
        {
            QVBoxLayout* rows_l = stage_panel("Slit-Scan",
                "Time displacement: each part of the picture shows it a different time ago, so "
                "anything that moves bends and drags across the frame. The Swell and Pulse "
                "inputs deepen the delay.\nWorks on everything above it; drag it anywhere in Color "
                "or Warps.",
                FX_SLIT_SCAN, &slit_scan_enabled_cb_);
            scan_mode_combo_ = stage_combo(rows_l, "Delay By",
                {"Rows", "Columns", "Radial", "Brightness", "Waves"},
                "Rows: the top is now and the bottom the furthest past.\nColumns: left to "
                "right.\nRadial: the centre is now.\nBrightness: bright parts lag behind.\n"
                "Waves: moving bands of delay.\nDepth: far parts lag behind (the Model Depth "
                "map).", &EffectParams::scan_mode);
            scan_mode_combo_->addItem("Depth");
            add_depth_note(rows_l, scan_mode_combo_, 5);
            scan_order_combo_ = stage_combo(rows_l, "Direction", {"Normal", "Reversed"},
                "Reversed swaps which end is now.", &EffectParams::scan_reverse);
            add_fx_extras(rows_l, slit_scan_enabled_cb_, "slit_scan", "Slit-Scan", {
                {"amount", "Amount", 0, 100, 100, 0.01f, false, &EffectParams::scan_amount,
                 "How much of the delayed picture shows."},
                {"delay", "Delay", 0, 100, 50, 0.01f, false, &EffectParams::scan_delay,
                 "How far back the far end reaches: up to a second."},
                {"waves", "Waves", 0, 100, 30, 0.01f, false, &EffectParams::scan_waves,
                 "Waves: how many bands."},
                {"react", "Music", 0, 100, 50, 0.01f, false, &EffectParams::scan_react,
                 "How much the Swell and Pulse inputs deepen the delay."},
            });
            add_audio_inputs(rows_l, kAudioSlitScan);
            connect(slit_scan_enabled_cb_, &QCheckBox::toggled, this, [this](bool on) {
                preview_widget_->set_slit_scan(on);
                depth_users_changed();
                update_time_label(static_cast<int>(media_player_->position()));
            });
        }
        {
            QVBoxLayout* rows_l = stage_panel("Depth of Field",
                "A lens blur that grows with the distance from the focus depth, from the Model "
                "Depth map (or the luma stand-in). Sharp things in front keep their edges "
                "against a blurred background; blurred things in front spread over it. The "
                "Rack input pulls the focus to Rack To on each hit.\nBlurs everything above "
                "it; drag it anywhere in Color or Warps.",
                FX_DEPTH_OF_FIELD, &dof_enabled_cb_);
            dof_source_combo_ = stage_combo(rows_l, "Depth", {"Model Depth", "Luma Depth"},
                "Model Depth: the depth map from Depth > Compute Model Depth.\nLuma Depth: the "
                "picture's smoothed brightness as a stand-in (bright is far).",
                &EffectParams::dof_source);
            add_depth_note(rows_l, dof_source_combo_, 0, "or use Luma Depth.");
            add_fx_extras(rows_l, dof_enabled_cb_, "depth_of_field", "Depth of Field", {
                {"focus", "Focus", 0, 100, 20, 0.01f, false, &EffectParams::dof_focus,
                 "The depth in focus: 0 is the nearest, 100 the farthest. Pick Focus sets it "
                 "from a click on the picture."},
                {"aperture", "Blur", 0, 100, 50, 0.01f, false, &EffectParams::dof_aperture,
                 "The aperture: how much what is out of focus blurs (up to 3.5% of the "
                 "height)."},
                {"bias", "Near / Far", -100, 100, 0, 0.01f, false, &EffectParams::dof_bias,
                 "Left blurs the near side more than the far side; right the far side more."},
                {"rack", "Rack To", 0, 100, 90, 0.01f, false, &EffectParams::dof_rack,
                 "The depth the Rack input pulls the focus to."},
                {"react", "Music", 0, 100, 80, 0.01f, false, &EffectParams::dof_react,
                 "How far the Rack input pulls the focus."},
            });
            auto* pick_row = new QHBoxLayout();
            pick_row->addSpacing(76);
            dof_pick_btn_ = new QPushButton("Pick Focus");
            dof_pick_btn_->setCheckable(true);
            dof_pick_btn_->setStyleSheet("QPushButton { color:#ccc; font-size:11px; }");
            dof_pick_btn_->setToolTip("Then click the picture: what is under the pointer comes "
                                      "into focus.");
            pick_row->addWidget(dof_pick_btn_, 1);
            rows_l->addLayout(pick_row);
            connect(dof_pick_btn_, &QPushButton::toggled, this,
                    [this](bool on) { preview_widget_->set_depth_pick(on); });
            connect(preview_widget_, &PreviewWidget::depth_picked, this, [this, find_extra](float d) {
                FxExtra& focus = find_extra("depth_of_field", "focus");
                focus.slider->setValue(int(std::lround(d * 100.f)));
                dof_pick_btn_->setChecked(false);
            });
            add_audio_inputs(rows_l, kAudioDof);
            connect(dof_enabled_cb_, &QCheckBox::toggled, this, [this](bool on) {
                preview_widget_->set_depth_of_field(on);
                depth_users_changed();
                update_time_label(static_cast<int>(media_player_->position()));
            });
        }

        // ── Stained glass: lamp behind the picture + smoke in front of it ──────
        {
            auto* cb = new QCheckBox("Stained Glass");
            cb->setStyleSheet(
                "QCheckBox { color: #ccc; font-size: 11px; padding: 2px 0; }"
                "QCheckBox::indicator { width: 13px; height: 13px; }");
            cb->setToolTip("Light from behind shines through the bright parts of the picture "
                           "and into smoke in front of it.\n"
                           "Effects above it change the window; effects below it change the "
                           "light and smoke too.\nDrag it anywhere in Color or Warps.");
            glass_enabled_cb_ = cb;

            auto* gl_rows = new QWidget();
            gl_rows->setVisible(false);
            auto* gl = new QVBoxLayout(gl_rows);
            gl->setContentsMargins(8, 2, 4, 4);
            gl->setSpacing(4);
            auto* gl_panel = new QWidget();
            auto* gl_pl = new QVBoxLayout(gl_panel);
            gl_pl->setContentsMargins(0, 0, 0, 0);
            gl_pl->setSpacing(0);
            gl_pl->addWidget(cb);
            gl_pl->addWidget(gl_rows);
            color_list_->add_panel(gl_panel, FX_STAINED_GLASS);
            color_list_->share_panel(FX_STAINED_GLASS, warp_list_);
            connect(cb, &QCheckBox::toggled, gl_rows, &QWidget::setVisible);
            auto push = [this]() { preview_widget_->set_stained_glass(glass_setup_); };

            auto combo_row = [&](const char* lbl, QStringList items, int def, const char* tip) {
                auto* row = new QHBoxLayout();
                auto* label = new QLabel(lbl);
                label->setFixedWidth(72);
                label->setStyleSheet("color: #aaa; font-size: 11px;");
                auto* combo = new QComboBox();
                combo->addItems(items);
                combo->setCurrentIndex(def);
                combo->setStyleSheet("QComboBox { color:#ccc; font-size:11px; }");
                combo->setToolTip(tip);
                row->addWidget(label);
                row->addWidget(combo, 1);
                gl->addLayout(row);
                return combo;
            };
            auto color_row = [&](float* rgb) {
                auto* row = new QHBoxLayout();
                auto* label = new QLabel("Color");
                label->setFixedWidth(72);
                label->setStyleSheet("color: #aaa; font-size: 11px;");
                auto* sw = new QPushButton();
                sw->setFixedHeight(20);
                row->addWidget(label);
                row->addWidget(sw, 1);
                gl->addLayout(row);
                auto paint = [sw, rgb]() {
                    sw->setStyleSheet(
                        QString("background: %1; border: 1px solid #555; border-radius: 3px;")
                            .arg(QColor::fromRgbF(rgb[0], rgb[1], rgb[2]).name()));
                };
                paint();
                connect(sw, &QPushButton::clicked, this, [this, rgb, paint, push]() {
                    QColorDialog dlg(this);
                    dlg.setOption(QColorDialog::DontUseNativeDialog);
                    dlg.setCurrentColor(QColor::fromRgbF(rgb[0], rgb[1], rgb[2]));
                    connect(&dlg, &QColorDialog::currentColorChanged, this,
                            [rgb, paint, push](const QColor& c) {
                        rgb[0] = float(c.redF());
                        rgb[1] = float(c.greenF());
                        rgb[2] = float(c.blueF());
                        paint();
                        push();
                    });
                    dlg.exec();
                });
                return std::function<void()>(paint);
            };

            sub_hdr(gl, "LIGHT");
            glass_type_combo_ = combo_row("Type", {"Directional", "Spot"}, glass_setup_.light_type,
                "Directional: parallel beams, like the sun (position is ignored).\n"
                "Spot: beams fan out from a lamp behind the picture.");
            auto paint_light = color_row(glass_setup_.light_color);
            add_fx_extras(gl, cb, "stained_glass", "Glass", {
                {"light", "Brightness", 0, 200, 60, 0.01f, false, &EffectParams::glass_light,
                 "How bright the lamp is."},
                {"light_react", "Music", 0, 100, 70, 0.01f, false, &EffectParams::glass_light_react,
                 "How much the music drives the brightness: 0 = steady, 100 = dark in silence, "
                 "swelling with loudness and flashing on hits."},
                {"x", "Position X", -200, 200, 0, 0.01f, false, &EffectParams::glass_x,
                 "Lamp position left/right (spot only). 100 = one picture height."},
                {"y", "Position Y", -200, 200, 60, 0.01f, false, &EffectParams::glass_y,
                 "Lamp position down/up (spot only). 100 = one picture height."},
                {"distance", "Distance", 10, 400, 120, 0.01f, false, &EffectParams::glass_distance,
                 "How far behind the picture the lamp is (spot only). Closer = beams fan out more."},
                {"pan", "Pan", -75, 75, 0, 1.f, false, &EffectParams::glass_pan,
                 "Turns the light left/right, in degrees. 0 = straight at the viewer."},
                {"tilt", "Tilt", -75, 75, -25, 1.f, false, &EffectParams::glass_tilt,
                 "Tilts the light down/up, in degrees. 0 = straight at the viewer."},
                {"cone", "Cone", 5, 80, 40, 1.f, false, &EffectParams::glass_cone,
                 "Half-angle of the spot's beam, in degrees (spot only)."},
                {"softness", "Softness", 0, 100, 15, 0.01f, false, &EffectParams::glass_softness,
                 "Size of the lamp: 0 = razor-sharp beams, higher = beams blur as they travel."},
            });

            sub_hdr(gl, "GLASS");
            add_fx_extras(gl, cb, "stained_glass", "Glass", {
                {"threshold", "Threshold", 0, 100, 25, 0.01f, false, &EffectParams::glass_threshold,
                 "How bright a region must be to let light through. Darker areas act as solid leading."},
                {"saturation", "Tint", 0, 300, 140, 0.01f, false, &EffectParams::glass_saturation,
                 "How strongly the picture colours the light. 100 = its own colours."},
                {"backlight", "Backlight", 0, 100, 70, 0.01f, false, &EffectParams::glass_backlight,
                 "0 = the picture looks as normal, 100 = it is lit only by the lamp behind it."},
            });

            sub_hdr(gl, "SMOKE");
            auto paint_smoke = color_row(glass_setup_.smoke_color);
            add_fx_extras(gl, cb, "stained_glass", "Glass", {
                {"density", "Density", 0, 200, 50, 0.01f, false, &EffectParams::glass_density,
                 "How much smoke pours in from below."},
                {"haze", "Haze", 0, 100, 35, 0.01f, false, &EffectParams::glass_haze,
                 "Thin even mist that keeps the beams visible where there is no smoke."},
                {"rise", "Rise", 0, 200, 50, 0.01f, false, &EffectParams::glass_rise,
                 "How hot the smoke is, and so how fast it rises."},
                {"turbulence", "Turbulence", 0, 200, 40, 0.01f, false, &EffectParams::glass_turbulence,
                 "Swirls and curls in the smoke."},
                {"fade", "Fade", 0, 100, 35, 0.01f, false, &EffectParams::glass_fade,
                 "How quickly smoke thins out and disappears."},
                {"wind", "Wind", -100, 100, 0, 0.01f, false, &EffectParams::glass_wind,
                 "Sideways draught."},
                {"ambient", "Ambient", 0, 100, 10, 0.01f, false, &EffectParams::glass_ambient,
                 "Room light on the smoke, so it shows outside the beams too."},
                {"smoke_react", "Music", 0, 100, 60, 0.01f, false, &EffectParams::glass_smoke_react,
                 "How much the music drives the smoke: Swell pours more in, Loudness makes it rise, "
                 "Pulse hits kick it upward and Shimmer stirs it."},
            });
            add_audio_inputs(gl, kAudioGlass);
            glass_detail_combo_ = combo_row("Detail", {"Low", "Medium", "High"}, glass_setup_.detail,
                "Resolution of the smoke simulation. Lower it if playback stutters.");

            glass_sync_colors_ = [paint_light, paint_smoke, push]() {
                paint_light();
                paint_smoke();
                push();
            };
            connect(cb, &QCheckBox::toggled, this, [this, push](bool on) {
                glass_setup_.enabled = on;
                push();
                update_time_label(static_cast<int>(media_player_->position()));
            });
            connect(glass_type_combo_, &QComboBox::currentIndexChanged, this, [this, push](int i) {
                glass_setup_.light_type = i;
                for (const char* key : {"x", "y", "distance", "cone"})
                    for (auto& x : fx_extras_)
                        if (x.group == "stained_glass" && x.key == key)
                            x.slider->setEnabled(i == 1 && !x.auto_cb->isChecked());
                push();
            });
            connect(glass_detail_combo_, &QComboBox::currentIndexChanged, this, [this, push](int i) {
                glass_setup_.detail = i;
                push();
            });
        }

        // ── Amp shake: the finished picture filmed by a camera the music rattles ──
        {
            auto* cb = new QCheckBox("Amp Shake");
            cb->setStyleSheet(
                "QCheckBox { color: #ccc; font-size: 11px; padding: 2px 0; }"
                "QCheckBox::indicator { width: 13px; height: 13px; }");
            cb->setToolTip("The low end of the song rattles the camera: the picture bends and "
                           "smears like phone footage next to a loud amp.\n"
                           "Needs audio. Shakes everything above it; drag it anywhere in "
                           "Color or Warps.");
            shake_enabled_cb_ = cb;

            auto* rows_w = new QWidget();
            rows_w->setVisible(false);
            auto* rows_l = new QVBoxLayout(rows_w);
            rows_l->setContentsMargins(8, 2, 4, 4);
            rows_l->setSpacing(4);
            add_fx_extras(rows_l, cb, "amp_shake", "Amp Shake", {
                {"intensity", "Intensity", 0, 100, 50, 0.01f, false, &EffectParams::shake_intensity,
                 "How far the loudest notes throw the picture."},
                {"ripple", "Ripple", 0, 100, 35, 0.01f, false, &EffectParams::shake_ripple,
                 "How much the picture bends: 0 = it shakes as one solid piece, higher = more "
                 "and tighter waves down the picture."},
                {"blur", "Blur", 0, 100, 25, 0.01f, false, &EffectParams::shake_blur,
                 "Motion blur along the path of the shake. At high values fast notes blur more "
                 "than they bend."},
                {"angle", "Angle", -90, 90, 30, 1.f, false, &EffectParams::shake_angle,
                 "Direction of the shake in degrees: 0 = sideways, 90 = up and down."},
                {"resonance", "Resonance", 0, 100, 50, 0.01f, false, &EffectParams::shake_resonance,
                 "0 = follows all of the low end, 100 = the camera rings hard on some notes "
                 "and hardly moves on others."},
            });

            auto* panel = new QWidget();
            auto* pl = new QVBoxLayout(panel);
            pl->setContentsMargins(0, 0, 0, 0);
            pl->setSpacing(0);
            pl->addWidget(cb);
            pl->addWidget(rows_w);
            color_list_->add_panel(panel, FX_AMP_SHAKE);
            color_list_->share_panel(FX_AMP_SHAKE, warp_list_);
            connect(cb, &QCheckBox::toggled, rows_w, &QWidget::setVisible);
            connect(cb, &QCheckBox::toggled, this, [this](bool on) {
                preview_widget_->set_amp_shake(on);
                update_time_label(static_cast<int>(media_player_->position()));
            });
        }

        // ── The stage effects' Mask / Blend rows, as for the other effects ───
        for (int stage : kStageEffects) {
            QWidget* panel = color_list_->panel_for(stage);
            auto* pl = panel ? qobject_cast<QVBoxLayout*>(panel->layout()) : nullptr;
            if (!pl) continue;
            auto* header = pl->count() > 0 ? qobject_cast<QCheckBox*>(pl->itemAt(0)->widget())
                                           : nullptr;
            add_comp_row(pl, header, CompRow(stage), stage == FX_AMP_SHAKE, slider_style);
        }

    }

    // ── Export ────────────────────────────────────────────────────────────
    {
        auto* parameter_layout = make_section(panel_vbox, "EXPORT", false);
        parameter_layout->setContentsMargins(10, 10, 14, 10);
        parameter_layout->setSpacing(6);

        export_resolution_combo_ = new QComboBox();
        auto* res_model = new QStandardItemModel(this);

        auto add_res_header = [&](const QString& text) {
            auto* item = new QStandardItem("  " + text);
            item->setEnabled(false);
            QFont f = item->font();
            f.setBold(true);
            item->setFont(f);
            item->setForeground(QColor("#666"));
            res_model->appendRow(item);
        };
        auto add_res_preset = [&](const QString& label, int w, int h) {
            auto* item = new QStandardItem(
                QString("    %1  (%2 × %3)").arg(label).arg(w).arg(h));
            item->setData(QSize(w, h), Qt::UserRole);
            res_model->appendRow(item);
        };

        add_res_header("YouTube / Web");
        add_res_preset("720p HD",       1280, 720);
        add_res_preset("1080p Full HD", 1920, 1080);
        add_res_preset("2K QHD",        2560, 1440);
        add_res_preset("4K UHD",        3840, 2160);
        add_res_header("Instagram Feed");
        add_res_preset("Square (1:1)",   1080, 1080);
        add_res_preset("Portrait (4:5)", 1080, 1350);
        add_res_header("Reels / TikTok / Shorts");
        add_res_preset("Vertical (9:16)", 1080, 1920);

        export_resolution_combo_->setModel(res_model);
        export_resolution_combo_->setCurrentIndex(2);
        export_resolution_combo_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        export_resolution_combo_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        parameter_layout->addWidget(export_resolution_combo_);

        // Aspect ratio visual display
        auto* aspect_box_container = new QWidget();
        aspect_box_container->setFixedHeight(80);
        auto* aspect_box_hl = new QHBoxLayout(aspect_box_container);
        aspect_box_hl->setAlignment(Qt::AlignCenter);
        aspect_box_hl->setContentsMargins(0, 0, 0, 0);
        aspect_display_ = new QFrame();
        aspect_display_->setStyleSheet("QFrame { border: 1px solid #444; background: #1a1a1a; }");
        aspect_box_hl->addWidget(aspect_display_);
        parameter_layout->addWidget(aspect_box_container);

        aspect_ratio_label_ = new QLabel();
        aspect_ratio_label_->setAlignment(Qt::AlignCenter);
        aspect_ratio_label_->setStyleSheet("color: #666; font-size: 10px;");
        parameter_layout->addWidget(aspect_ratio_label_);

        // FPS
        auto* fps_heading = new QLabel("Frame Rate");
        fps_heading->setStyleSheet(
            "color: #888; font-size: 11px; font-weight: bold; text-transform: uppercase;");
        parameter_layout->addWidget(fps_heading);

        auto* fps_row_widget = new QWidget();
        auto* fps_row = new QHBoxLayout(fps_row_widget);
        fps_row->setContentsMargins(0, 0, 0, 0);
        fps_row->setSpacing(6);
        export_fps_group_ = new QButtonGroup(this);
        for (int fps : {24, 30, 60}) {
            auto* rb = new QRadioButton(QString("%1 fps").arg(fps));
            rb->setStyleSheet("QRadioButton { color: #ccc; font-size: 11px; }");
            export_fps_group_->addButton(rb, fps);
            fps_row->addWidget(rb);
            if (fps == 30) rb->setChecked(true);
        }
        fps_row->addStretch();
        parameter_layout->addWidget(fps_row_widget);

        auto* quality_heading = new QLabel("Quality");
        quality_heading->setStyleSheet(
            "color: #888; font-size: 11px; font-weight: bold; text-transform: uppercase;");
        parameter_layout->addWidget(quality_heading);

        auto* quality_row_widget = new QWidget();
        auto* quality_row = new QHBoxLayout(quality_row_widget);
        quality_row->setContentsMargins(0, 0, 0, 0);
        quality_row->setSpacing(6);
        export_quality_group_ = new QButtonGroup(this);
        for (int crf : {18, 23, 28}) {
            const QString label = crf == 18 ? "High" : crf == 23 ? "Medium" : "Low";
            auto* rb = new QRadioButton(label);
            rb->setStyleSheet("QRadioButton { color: #ccc; font-size: 11px; }");
            export_quality_group_->addButton(rb, crf);
            quality_row->addWidget(rb);
            if (crf == 23) rb->setChecked(true);
        }
        quality_row->addStretch();
        parameter_layout->addWidget(quality_row_widget);

        auto* audio_heading = new QLabel("Audio Bitrate");
        audio_heading->setStyleSheet(
            "color: #888; font-size: 11px; font-weight: bold; text-transform: uppercase;");
        parameter_layout->addWidget(audio_heading);

        auto* audio_row_widget = new QWidget();
        auto* audio_row = new QHBoxLayout(audio_row_widget);
        audio_row->setContentsMargins(0, 0, 0, 0);
        audio_row->setSpacing(6);
        export_audio_group_ = new QButtonGroup(this);
        for (int kbps : {192, 128, 96}) {
            auto* rb = new QRadioButton(QString("%1k").arg(kbps));
            rb->setStyleSheet("QRadioButton { color: #ccc; font-size: 11px; }");
            export_audio_group_->addButton(rb, kbps);
            audio_row->addWidget(rb);
            if (kbps == 192) rb->setChecked(true);
        }
        audio_row->addStretch();
        parameter_layout->addWidget(audio_row_widget);

        auto update_aspect_display = [this, preview_container](int index) {
            auto* m = qobject_cast<QStandardItemModel*>(export_resolution_combo_->model());
            QSize size = m->item(index)->data(Qt::UserRole).toSize();
            if (!size.isValid()) return;
            preview_container->set_ar(float(size.width()) / float(size.height()));

            const int max_w = 220, max_h = 72;
            float scale = std::min(float(max_w) / size.width(), float(max_h) / size.height());
            int w = std::max(20, int(size.width() * scale));
            int h = std::max(10, int(size.height() * scale));
            aspect_display_->setFixedSize(w, h);

            int g = std::gcd(size.width(), size.height());
            aspect_ratio_label_->setText(
                QString("%1 × %2  (%3:%4)")
                    .arg(size.width()).arg(size.height())
                    .arg(size.width() / g).arg(size.height() / g));

            preview_widget_->set_export_resolution(size);
        };

        connect(export_resolution_combo_, &QComboBox::currentIndexChanged,
                this, update_aspect_display);
        connect(export_resolution_combo_, &QComboBox::currentIndexChanged,
                this, [this](int index) {
                    auto* m = qobject_cast<QStandardItemModel*>(export_resolution_combo_->model());
                    QSize size = m->item(index)->data(Qt::UserRole).toSize();
                    if (size.isValid()) {
                        const float ar = float(size.width()) / float(size.height());
                        if (cinematic_target_widget_)
                            cinematic_target_widget_->set_aspect_ratio(ar);
                        if (image_offset_widget_)
                            image_offset_widget_->set_aspect_ratio(ar);
                    }
                });
        update_aspect_display(export_resolution_combo_->currentIndex());
        {
            auto* m = qobject_cast<QStandardItemModel*>(export_resolution_combo_->model());
            QSize size = m->item(export_resolution_combo_->currentIndex())->data(Qt::UserRole).toSize();
            if (size.isValid()) {
                const float ar = float(size.width()) / float(size.height());
                if (cinematic_target_widget_) cinematic_target_widget_->set_aspect_ratio(ar);
                if (image_offset_widget_) image_offset_widget_->set_aspect_ratio(ar);
            }
        }

        parameter_layout->addStretch();
    }

    panel_vbox->addStretch(1);

    apply_shading();  // default shading_mode_ = Raytraced

    // ── Viewport tab bar ─────────────────────────────────────────────────────
    auto* preview_wrapper = new QWidget();
    preview_wrapper->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    auto* preview_vbox = new QVBoxLayout(preview_wrapper);
    preview_vbox->setContentsMargins(0, 0, 0, 0);
    preview_vbox->setSpacing(0);

    auto* tab_bar = new QWidget();
    tab_bar->setFixedHeight(30);
    tab_bar->setAutoFillBackground(true);
    {
        QPalette p = tab_bar->palette();
        p.setColor(QPalette::Window, QColor(0x12, 0x12, 0x12));
        tab_bar->setPalette(p);
    }
    auto* tab_layout = new QHBoxLayout(tab_bar);
    tab_layout->setContentsMargins(4, 1, 6, 1);
    tab_layout->setSpacing(0);

    const char* tab_btn_style =
        "QPushButton { background: transparent; border: none;"
        " border-bottom: 2px solid transparent; color: #555;"
        " font-size: 15px; padding: 2px 10px; }"
        "QPushButton:checked { border-bottom: 2px solid #888; color: #ccc; }"
        "QPushButton:hover { color: #aaa; }";

    auto* camera_tab = new QPushButton("\U0001F4F7");  // 📷
    auto* world_tab  = new QPushButton("\U0001F30D");  // 🌍
    camera_tab->setCheckable(true);
    world_tab->setCheckable(true);
    camera_tab->setChecked(true);
    camera_tab->setStyleSheet(tab_btn_style);
    world_tab->setStyleSheet(tab_btn_style);
    camera_tab->setFixedSize(40, 28);
    world_tab->setFixedSize(40, 28);

    auto* tab_group = new QButtonGroup(tab_bar);
    tab_group->setExclusive(true);
    tab_group->addButton(camera_tab);
    tab_group->addButton(world_tab);

    tab_layout->addWidget(camera_tab);
    tab_layout->addWidget(world_tab);
    tab_layout->addStretch();

    // Frustum depth slider — only visible in world view mode
    auto* frustum_row = new QWidget();
    frustum_row->setVisible(false);
    auto* fr_layout = new QHBoxLayout(frustum_row);
    fr_layout->setContentsMargins(0, 0, 4, 0);
    fr_layout->setSpacing(3);

    auto make_world_label = [&](const char* text) -> QLabel* {
        auto* lbl = new QLabel(text);
        lbl->setStyleSheet("color: #888; font-size: 10px;");
        lbl->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Preferred);
        return lbl;
    };

    auto* frustum_slider = new QSlider(Qt::Horizontal);
    frustum_slider->setRange(1, 1000);  // × 0.1 → 0.1 to 100.0
    frustum_slider->setValue(50);       // default 5.0
    frustum_slider->setFixedWidth(100);
    frustum_slider->setStyleSheet(slider_style);

    frustum_slider_ = frustum_slider;
    auto* fov_slider = new QSlider(Qt::Horizontal);
    fov_slider_ = fov_slider;
    fov_slider->setRange(10, 120);      // degrees
    fov_slider->setValue(45);           // default 45° (matches camera 1 default)
    fov_slider->setFixedWidth(100);
    fov_slider->setStyleSheet(slider_style);

    fr_layout->addWidget(make_world_label("Depth"));
    fr_layout->addWidget(frustum_slider);
    fr_layout->addSpacing(6);
    fr_layout->addWidget(make_world_label("FOV"));
    fr_layout->addWidget(fov_slider);
    tab_layout->addWidget(frustum_row);

    connect(camera_tab, &QPushButton::clicked, this, [this, frustum_row]() {
        world_view_active_ = false;
        preview_widget_->set_view_mode(PreviewWidget::ViewMode::kCamera1);
        frustum_row->setVisible(false);
        apply_shading();
    });
    connect(world_tab, &QPushButton::clicked, this, [this, frustum_row]() {
        world_view_active_ = true;
        preview_widget_->set_view_mode(PreviewWidget::ViewMode::kWorld);
        frustum_row->setVisible(true);
        apply_shading();
    });
    connect(frustum_slider, &QSlider::valueChanged, this, [this](int v) {
        preview_widget_->set_frustum_depth(v * 0.1f);
    });
    connect(fov_slider, &QSlider::valueChanged, this, [this](int v) {
        preview_widget_->set_camera1_fov(float(v));
    });

    preview_vbox->addWidget(tab_bar);
    preview_vbox->addWidget(preview_container, 1);

    auto* right_scroll = new QScrollArea();
    right_scroll->setWidget(right_panel);
    right_scroll->setWidgetResizable(true);
    // Add the scrollbar extent so content stays exactly 260 px even when
    // a vertical scrollbar appears (prevents the bar from overlapping content).
    right_scroll->setFixedWidth(260 + qApp->style()->pixelMetric(QStyle::PM_ScrollBarExtent));
    right_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    right_scroll->setStyleSheet(
        "QScrollArea { border: none; border-left: 1px solid #2a2a2a; }");

    main_splitter->addWidget(preview_wrapper);
    main_splitter->addWidget(right_scroll);
    main_splitter->setStretchFactor(0, 1);
    main_splitter->setStretchFactor(1, 0);

    root_splitter->addWidget(main_splitter);
    root_splitter->setStretchFactor(0, 1);

    // ── Timeline ──────────────────────────────────────────────────────────
    auto* timeline_widget = new QWidget(central_widget);
    timeline_widget->setMinimumHeight(90);
    timeline_widget->setAutoFillBackground(true);
    {
        QPalette pal = timeline_widget->palette();
        pal.setColor(QPalette::Window, QColor(0x16, 0x16, 0x16));
        timeline_widget->setPalette(pal);
    }
    {
        auto* timeline_layout = new QVBoxLayout(timeline_widget);
        timeline_layout->setContentsMargins(0, 0, 0, 0);
        timeline_layout->setSpacing(0);

        // The waveform is pinned above the scroll area. The scroll area uses
        // ScrollBarAlwaysOn so its viewport width is constant, and a matching
        // fixed spacer is added to the right of the waveform so both widgets
        // map time→pixels over the same horizontal extent.
        const int sb_w = qApp->style()->pixelMetric(QStyle::PM_ScrollBarExtent);

        waveform_widget_ = new WaveformWidget();
        waveform_widget_->setFixedHeight(48);
        waveform_widget_->setAcceptDrops(true);
        {
            auto* audio_filter = new MediaDropFilter(waveform_widget_,
                [this](const QString& path) {
                    static const QSet<QString> audio_exts{
                        "wav", "flac", "mp3", "ogg", "aiff", "aif"};
                    if (audio_exts.contains(QFileInfo(path).suffix().toLower()))
                        load_audio(path);
                });
            waveform_widget_->installEventFilter(audio_filter);
        }

        auto* waveform_row = new QHBoxLayout();
        waveform_row->setContentsMargins(0, 0, 0, 0);
        waveform_row->setSpacing(0);
        waveform_row->addWidget(waveform_widget_);
        auto* sb_spacer = new QWidget();
        sb_spacer->setFixedWidth(sb_w);
        waveform_row->addWidget(sb_spacer);
        timeline_layout->addLayout(waveform_row);

        // Media timeline lane, pinned directly below the waveform (outside the
        // scroll area so it is always visible). Same sb_w spacer so it maps
        // time→pixels over the exact horizontal extent as the waveform.
        media_timeline_ = new MediaTimelineWidget();
        auto* media_row = new QHBoxLayout();
        media_row->setContentsMargins(0, 0, 0, 0);
        media_row->setSpacing(0);
        media_row->addWidget(media_timeline_);
        auto* media_sb_spacer = new QWidget();
        media_sb_spacer->setFixedWidth(sb_w);
        media_row->addWidget(media_sb_spacer);
        timeline_layout->addLayout(media_row);

        connect(media_timeline_, &MediaTimelineWidget::clips_changed,
                this, &App::on_media_clips_changed);

        // Overlay layer lanes, under the media lane; shown while their layer is on.
        for (int i = 0; i < kOverlayLayers; ++i) {
            auto* lane = new MediaTimelineWidget();
            lane->setFixedHeight(40);
            lane->set_label(QString("Layer %1").arg(i + 1));
            lane->setVisible(false);
            layer_lane_[i] = lane;
            auto* row = new QHBoxLayout();
            row->setContentsMargins(0, 0, 0, 0);
            row->setSpacing(0);
            row->addWidget(lane);
            auto* spacer = new QWidget();
            spacer->setFixedWidth(sb_w);
            row->addWidget(spacer);
            timeline_layout->addLayout(row);
            connect(lane, &MediaTimelineWidget::clips_changed, this, [this]() {
                update_media_display(media_current_t() * std::max(0.f, analysis_.duration), false);
            });
            connect(lane, &MediaTimelineWidget::clip_dropped, this,
                    [this, lane](const QString& path, bool is_video, float start_t) {
                        MediaClip c = make_clip(path, is_video);
                        c.start_t = start_t;
                        const double timeline_ms = std::max(0.f, analysis_.duration) * 1000.0;
                        const double len = is_video && c.native_ms > 0.f ? footage_ms(c) : 4000.0;
                        c.duration_t = timeline_ms > 0.0
                            ? float(std::clamp(len / timeline_ms, 0.01, std::max(0.01, 1.0 - start_t)))
                            : std::min(0.15f, 1.f - start_t);
                        if (timeline_ms > 0.0) lane->set_timeline_ms(timeline_ms);
                        lane->add_clip(c);
                    });
        }
        connect(media_timeline_, &MediaTimelineWidget::clip_dropped, this,
                [this](const QString& path, bool is_video, float start_t) {
                    MediaClip c = make_clip(path, is_video);
                    c.start_t  = start_t;
                    if (soundtrack_mode_ && is_video && c.native_ms > 0.f)
                        c.duration_t = float(footage_ms(c) / soundtrack_ms_);
                    else
                        c.duration_t = analysis_.duration > 0.f
                        ? std::min(std::max(4.f / analysis_.duration, 0.02f),
                                   std::max(0.02f, 1.f - start_t))
                        : std::min(0.15f, 1.f - start_t);
                    media_timeline_->add_clip(c);
                });

        // Only the lanes scroll; the waveform stays fixed above.
        auto* lanes_scroll = new QScrollArea(timeline_widget);
        lanes_scroll->setWidget(lanes_container_);
        lanes_scroll->setWidgetResizable(true);
        lanes_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        lanes_scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
        lanes_scroll->setStyleSheet("QScrollArea { border: none; }");
        timeline_layout->addWidget(lanes_scroll, 1);

        connect(waveform_widget_, &WaveformWidget::seek_requested, this, [this](int ms) {
            media_player_->setPosition(static_cast<qint64>(ms));
            video_seek_pending_ = true;  // a playing video only re-seeks when told to
            update_time_label(ms);  // drives update_media_display → seeks active video
        });

        play_button_ = new QPushButton("▶");
        play_button_->setFixedSize(26, 26);
        play_button_->setStyleSheet(
            "QPushButton { background: #2e2e2e; border: none; border-radius: 4px; color: #ddd; }"
            "QPushButton:hover { background: #3a3a3a; }");
        connect(play_button_, &QPushButton::clicked, this, &App::toggle_playback);

        loop_button_ = new QPushButton("↻");
        loop_button_->setFixedSize(26, 26);
        loop_button_->setCheckable(true);
        loop_button_->setFocusPolicy(Qt::NoFocus);  // keeps Space on play/pause
        loop_button_->setToolTip("Loop: start over when playback reaches the end");
        loop_button_->setStyleSheet(
            "QPushButton { background: #2e2e2e; border: none; border-radius: 4px; color: #777;"
            " font-size: 15px; }"
            "QPushButton:hover { background: #3a3a3a; }"
            "QPushButton:checked { background: #2f5f9f; color: #fff; }"
            "QPushButton:checked:hover { background: #3a6fb5; }");

        auto* play_row = new QHBoxLayout();
        play_row->addStretch();
        play_row->setSpacing(4);
        play_row->addSpacing(26 + 4);  // keeps play centred
        play_row->addWidget(play_button_);
        play_row->addWidget(loop_button_);
        play_row->addStretch();
        timeline_layout->addLayout(play_row);
    }

    root_splitter->addWidget(timeline_widget);
    root_splitter->setStretchFactor(1, 0);

    // Push all lanes to the top; the stretch absorbs extra height when the
    // scroll area's viewport is taller than the combined lane heights.
    static_cast<QVBoxLayout*>(lanes_container_->layout())->addStretch(1);

}

void App::open_audio() {
    QString path = QFileDialog::getOpenFileName(this, "Open Audio", {},
        "Audio Files (*.wav *.flac *.mp3 *.ogg *.aiff *.aif);;"
        "Audio from Video (*.mp4 *.mov *.mkv *.webm *.avi)",
        nullptr, QFileDialog::DontUseNativeDialog);
    if (!path.isEmpty())
        load_audio(path);
}

void App::load_audio(const QString& path) {
    if (analysis_watcher_->isRunning()) {
        statusBar()->showMessage("Analysis already in progress...");
        return;
    }

    leave_soundtrack_mode();
    for (auto& [asset, settings] : media_settings_) {
        if (!settings.use_audio) continue;
        settings.use_audio = false;
        if (media_timeline_) media_timeline_->apply_settings(asset, settings);
        for (MediaTimelineWidget* l : layer_lane_)
            if (l) l->apply_settings(asset, settings);
    }
    update_clip_settings();
    audio_path_      = path;
    audio_play_path_ = path;
    media_player_->setSource(QUrl::fromLocalFile(path));
    statusBar()->showMessage("Analyzing: " + path + "...");

    AudioAnalyzer::Config cfg;
    cfg.bands = band_settings_;
    auto future = QtConcurrent::run([p = path.toStdString(), cfg]() -> AudioAnalysis {
        auto file = AudioFile::load(p);
        if (!file)
            return {};
        return AudioAnalyzer::analyze(*file, cfg);
    });

    analysis_watcher_->setFuture(future);
}

void App::on_analysis_done() {
    if (soundtrack_mode_) return;  // clip audio took over meanwhile
    analysis_ = analysis_watcher_->result();
    if (analysis_.empty()) {
        statusBar()->showMessage("Failed to load audio: " + audio_path_);
        return;
    }
    show_analysis();
}

void App::show_analysis() {
    if (media_timeline_) media_timeline_->set_timeline_ms(analysis_.duration * 1000.0);
    for (MediaTimelineWidget* l : layer_lane_)
        if (l) l->set_timeline_ms(analysis_.duration * 1000.0);
    waveform_widget_->set_analysis(analysis_);
    preview_widget_->set_shake_track(analysis_.shake);

    QStringList hits;
    for (int s = 0; s <= kSourceFull; ++s)
        hits << QString("%1 %2").arg(analysis_.event_count[s][0].empty()
                                         ? 0 : analysis_.event_count[s][0].back())
                                .arg(AudioSourceName(s));
    statusBar()->showMessage(
        QString("Loaded %1 frames @ %2 fps — hits: %3")
            .arg(analysis_.frames.size())
            .arg(analysis_.fps)
            .arg(hits.join(", ")));
}

bool App::Soundtrack::matches(const Soundtrack& o) const {
    const auto near = [](double a, double b) { return std::abs(a - b) <= 2.0; };
    if (!near(total_ms, o.total_ms) || segments.size() != o.segments.size()) return false;
    for (size_t i = 0; i < segments.size(); ++i) {
        const Segment &a = segments[i], &b = o.segments[i];
        if (a.path != b.path || !near(a.start_ms, b.start_ms) ||
            !near(a.duration_ms, b.duration_ms) || !near(a.trim_ms, b.trim_ms) ||
            !near(a.fade_in_ms, b.fade_in_ms) || !near(a.fade_out_ms, b.fade_out_ms))
            return false;
    }
    return true;
}

App::Soundtrack App::describe_soundtrack(const std::vector<MediaClip>& clips,
                                         double total_ms) const {
    Soundtrack s;
    s.total_ms = total_ms;
    for (const MediaClip& c : clips)
        if (c.is_video && c.use_audio)
            s.segments.push_back({c.path, c.start_t * total_ms, c.duration_t * total_ms,
                                  c.trim_ms, c.fade_in_ms, c.fade_out_ms});
    return s;
}

void App::enter_soundtrack_mode(double timeline_ms) {
    if (timeline_ms <= 0.0) {
        // No time scale yet: take one from the first clip, at its natural length.
        timeline_ms = 4000.0;
        for (const MediaClip& c : media_timeline_->clips()) {
            const double len = c.is_video && c.native_ms > 0.f ? footage_ms(c) : 4000.0;
            timeline_ms = len / std::max(0.001f, c.duration_t);
            if (c.use_audio) break;
        }
    }
    soundtrack_mode_     = true;
    soundtrack_ms_       = timeline_ms;
    soundtrack_rendered_ = {};
    soundtrack_initial_  = true;
    soundtrack_rewind_   = true;
    media_timeline_->set_timeline_ms(timeline_ms);
    media_timeline_->set_elastic(true);
}

void App::leave_soundtrack_mode() {
    soundtrack_mode_ = false;
    soundtrack_decoded_.clear();
    audio_resume_ms_.reset();
    if (media_timeline_) media_timeline_->set_elastic(false);
}

void App::set_clip_audio(const QString& path, bool on) {
    if (on && !AudioFile::media_has_audio(path.toStdString())) {
        statusBar()->showMessage("No audio track in " + QFileInfo(path).fileName());
        update_clip_settings();
        return;
    }
    ClipSettings s = clip_settings(path);
    s.use_audio = on;
    media_settings_[path] = s;
    update_clip_settings();

    const bool any = std::any_of(media_settings_.begin(), media_settings_.end(),
                                 [](const auto& e) { return e.second.use_audio; });
    if (!any && soundtrack_mode_ && !audio_path_.isEmpty()) {
        media_timeline_->apply_settings(path, s);
        for (MediaTimelineWidget* l : layer_lane_)
            if (l) l->apply_settings(path, s);
        load_audio(audio_path_);  // back to the song the clip audio replaced
        refresh_soundtrack();     // (silence, if it could not be loaded just now)
        return;
    }

    const auto& clips = media_timeline_->clips();
    const bool placed = std::any_of(clips.begin(), clips.end(),
                                    [&](const MediaClip& c) { return c.path == path; });
    media_timeline_->apply_settings(path, s);
    for (MediaTimelineWidget* l : layer_lane_)
        if (l) l->apply_settings(path, s);
    if (on && !soundtrack_mode_) {
        if (!placed && analysis_.duration > 0.f) {
            // Clips stretched over the whole song go back to a natural length, so
            // the video is added right after them rather than where the song ended.
            std::vector<MediaClip> cut = clips;
            for (MediaClip& c : cut) {
                if (c.start_t + c.duration_t < 0.999f) continue;
                const double natural =
                    c.is_video && c.native_ms > 0.f ? footage_ms(c) : 4000.0;
                c.duration_t = std::min(c.duration_t,
                                        float(natural / (analysis_.duration * 1000.0)));
            }
            media_timeline_->set_clips(std::move(cut));
        }
        enter_soundtrack_mode(analysis_.duration * 1000.0);
    }
    if (on && !placed) add_to_end(path, true);
    refresh_soundtrack();
}

MediaClip App::make_clip(const QString& path, bool is_video) {
    MediaClip c;
    static_cast<ClipSettings&>(c) = clip_settings(path);
    c.path         = path;
    c.is_video     = is_video;
    c.native_ms    = is_video ? float(video_dur_ms(path)) : 0.f;
    c.laid_trim_ms     = c.trim_ms;
    c.laid_trim_end_ms = c.trim_end_ms;
    c.thumb        = make_media_thumb(path, is_video);
    return c;
}

void App::add_to_end(const QString& path, bool is_video) {
    MediaClip c = make_clip(path, is_video);
    const double len = is_video && c.native_ms > 0.f ? footage_ms(c) : 4000.0;

    if (!soundtrack_mode_ && analysis_.empty()) enter_soundtrack_mode(0.0);
    const double timeline_ms = soundtrack_mode_ ? soundtrack_ms_ : analysis_.duration * 1000.0;

    float end = 0.f;
    for (const MediaClip& o : media_timeline_->clips())
        end = std::max(end, o.start_t + o.duration_t);
    if (!soundtrack_mode_ && end > 0.98f) {
        statusBar()->showMessage(
            "No room: the timeline is as long as the loaded song. Shorten a clip, "
            "or turn on Use Clip Audio.");
        return;
    }
    c.start_t    = end;
    c.duration_t = float(len / timeline_ms);
    media_timeline_->add_clip(std::move(c));
}

void App::refresh_soundtrack() {
    if (!soundtrack_mode_ || media_timeline_->is_dragging() ||
        edit_settle_timer_->isActive() || soundtrack_watcher_->isRunning())
        return;  // each of these comes back here when it ends

    std::vector<MediaClip> clips = media_timeline_->clips();
    const double total_ms = layout_clips(clips, soundtrack_ms_, soundtrack_initial_);
    SoundtrackJob job;
    job.layout = describe_soundtrack(clips, total_ms);

    if (!soundtrack_initial_ && job.layout.matches(soundtrack_rendered_)) {
        // Same sound, but a silent clip may still need re-laying.
        park_at_end_path_.clear();
        const auto& now = media_timeline_->clips();
        for (size_t i = 0; i < clips.size(); ++i) {
            if (std::abs(clips[i].start_t - now[i].start_t) * total_ms > 1.0 ||
                std::abs(clips[i].duration_t - now[i].duration_t) * total_ms > 1.0 ||
                clips[i].laid_trim_ms != now[i].laid_trim_ms ||
                clips[i].laid_trim_end_ms != now[i].laid_trim_end_ms) {
                media_timeline_->set_clips(std::move(clips));
                return;
            }
        }
        return;
    }

    for (const auto& seg : job.layout.segments)
        if (auto it = soundtrack_decoded_.find(seg.path); it != soundtrack_decoded_.end())
            job.decoded.insert(*it);
    job.wav = audio_tmp_.filePath(QString("soundtrack_%1.wav").arg(++soundtrack_count_));
    statusBar()->showMessage("Updating soundtrack...");

    AudioAnalyzer::Config cfg;
    cfg.bands = band_settings_;
    soundtrack_watcher_->setFuture(QtConcurrent::run([job, cfg]() mutable {
        std::vector<AudioFile::Segment> segments;
        for (const auto& seg : job.layout.segments) {
            auto& source = job.decoded[seg.path];
            if (!source) {
                auto file = AudioFile::load_from_media(seg.path.toStdString(),
                                                       AudioFile::kMixRate,
                                                       AudioFile::kMixChannels);
                if (!file) {
                    job.failed << QFileInfo(seg.path).fileName();
                    continue;
                }
                source = std::make_shared<const AudioFile>(std::move(*file));
            }
            segments.push_back({source, seg.start_ms, seg.duration_ms, seg.trim_ms,
                                seg.fade_in_ms, seg.fade_out_ms});
        }
        const AudioFile mix = AudioFile::mix(segments, job.layout.total_ms);
        if (mix.write_wav(job.wav.toStdString())) job.analysis = AudioAnalyzer::analyze(mix, cfg);
        return job;
    }));
}

void App::on_soundtrack_rendered() {
    const SoundtrackJob job = soundtrack_watcher_->result();
    if (!soundtrack_mode_) {
        QFile::remove(job.wav);
        return;
    }
    soundtrack_decoded_ = job.decoded;

    // The clips may have been edited while this was rendering.
    const std::vector<MediaClip> before = media_timeline_->clips();
    std::vector<MediaClip>       clips  = before;
    const double total_ms = layout_clips(clips, soundtrack_ms_, soundtrack_initial_);
    if (media_timeline_->is_dragging() || edit_settle_timer_->isActive() ||
        !job.layout.matches(describe_soundtrack(clips, total_ms))) {
        QFile::remove(job.wav);
        refresh_soundtrack();
        return;
    }
    soundtrack_rendered_ = job.layout;
    if (job.analysis.empty()) {
        statusBar()->showMessage("Could not build the soundtrack.");
        return;
    }

    // Keep the same footage under the playhead across the swap.
    const bool was_playing = media_player_->playbackState() == QMediaPlayer::PlayingState;
    double pos = double(audio_resume_ms_ ? *audio_resume_ms_ : media_player_->position());
    for (size_t i = before.size(); i-- > 0;) {
        const double s = before[i].start_t * soundtrack_ms_;
        const double e = s + before[i].duration_t * soundtrack_ms_;
        if (!before[i].is_video || pos < s - 5.0 || pos >= e) continue;
        const double ns = clips[i].start_t * total_ms;
        const double ne = ns + clips[i].duration_t * total_ms;
        const bool parked = !was_playing && std::abs(pos - s) < 5.0;  // on the first frame
        pos = parked ? std::ceil(ns)
                     : std::clamp(ns + (pos - s) - (clips[i].trim_ms - before[i].laid_trim_ms),
                                  ns, std::max(ns, ne - 1.0));
        break;
    }
    if (!was_playing && !park_at_end_path_.isEmpty()) {
        for (const MediaClip& c : clips) {
            if (c.path != park_at_end_path_) continue;
            pos = (c.start_t + c.duration_t) * total_ms - kLastFrameMs;
            break;
        }
    }
    park_at_end_path_.clear();
    if (soundtrack_rewind_) pos = 0.0;

    if (!soundtrack_initial_) rescale_automation(soundtrack_ms_ / total_ms);

    const QString old_play = audio_play_path_;
    analysis_        = job.analysis;
    audio_play_path_ = job.wav;
    soundtrack_ms_   = total_ms;
    audio_resume_play_ = !soundtrack_rewind_ &&
                         (was_playing || (audio_resume_ms_ && audio_resume_play_));
    audio_resume_ms_ = qint64(std::clamp(pos, 0.0, total_ms - 1.0));
    soundtrack_initial_ = soundtrack_rewind_ = false;

    media_player_->setSource(QUrl::fromLocalFile(audio_play_path_));
    if (old_play.startsWith(audio_tmp_.path())) QFile::remove(old_play);

    show_analysis();
    if (!job.failed.isEmpty())
        statusBar()->showMessage("Could not read audio from: " + job.failed.join(", "));
    media_timeline_->set_clips(std::move(clips));
}

// The lanes are normalized to the timeline. When its length changes, scale them so
// every point keeps its real time. Points past the end are kept, out of view, and
// return if the timeline grows again.
void App::rescale_automation(double factor) {
    if (std::abs(factor - 1.0) < 1e-5) return;
    const auto scaled = [factor](auto points) {
        for (auto& p : points) p.t = float(p.t * factor);
        return points;
    };
    for (auto& e : automation_entries_) e.widget->set_points(scaled(e.widget->points()));
    for (auto& e : auto_3d_entries_)    e.widget->set_points(scaled(e.widget->points()));
    for (auto& e : color_auto_entries_) e.lane->set_keyframes(scaled(e.lane->keyframes()));
    for (MediaTimelineWidget* lane : layer_lane_) {
        if (!lane || lane->clips().empty()) continue;
        std::vector<MediaClip> clips = lane->clips();
        for (MediaClip& c : clips) {
            c.start_t    = float(c.start_t * factor);
            c.duration_t = float(c.duration_t * factor);
        }
        lane->set_clips(std::move(clips));
    }
    for (auto& p : particle_automation_) {
        for (auto& [label, lane] : p.scalar) lane.second = scaled(lane.second);
        for (auto& [label, lane] : p.color)  lane.second = scaled(lane.second);
    }
}

void App::update_time_label(int ms) {
    auto format_time = [](int total_ms) -> QString {
        return QString("%1:%2")
            .arg(total_ms / 60000)
            .arg((total_ms % 60000) / 1000, 2, 10, QChar('0'));
    };
    const int total_ms = static_cast<int>(analysis_.duration * 1000.f);
    time_label_->setText(format_time(ms) + " / " + format_time(total_ms));

    if (!analysis_.empty()) {
        const float pos_t = float(ms) / (analysis_.duration * 1000.f);
        for (auto& entry : automation_entries_) {
            entry.widget->set_position(pos_t);
            if (entry.widget->isVisible() && entry.effect_checkbox->isChecked())
                effect_params_.*entry.field = entry.widget->value_at(pos_t);
        }
        for (auto& entry : auto_3d_entries_) {
            entry.widget->set_position(pos_t);
            // Particle lanes are driven from the persistent store (all particles,
            // regardless of selection) — see apply_particle_automation below.
            if (!entry.is_ptl && entry.auto_cb->isChecked())
                entry.apply(entry.widget->value_at(pos_t));
        }
        for (auto& entry : color_auto_entries_) {
            entry.lane->set_position(pos_t);
            if (!entry.is_ptl && entry.auto_cb->isChecked())
                entry.apply(entry.lane->color_at(pos_t));
        }
        apply_particle_automation(pos_t);

        const float fade_duration_ms = 500.f;
        const float total_ms_f       = float(total_ms);
        float fade = 1.0f;
        if (float(ms) < fade_duration_ms)
            fade = float(ms) / fade_duration_ms;
        else if (float(ms) > total_ms_f - fade_duration_ms)
            fade = (total_ms_f - float(ms)) / fade_duration_ms;
        fade = std::clamp(fade, 0.f, 1.f);

        EffectParams faded = effect_params_;
        faded.zoom_intensity         *= fade;
        faded.wave_intensity         *= fade;
        faded.hue_shift_intensity    *= fade;
        faded.glitch_intensity       *= fade;
        faded.glow_intensity         *= fade;
        faded.displacement_intensity *= fade;
        faded.perlin_intensity       *= fade;

        EvaluateAudio(analysis_, ms / 1000.f, faded);
        faded.rings_phase    = spin_at(ms / 1000.f, rings_spin_);
        faded.checker_phase    = spin_at(ms / 1000.f, checker_spin_);
        faded.melt_phase       = spin_at(ms / 1000.f, melt_spin_);
        faded.bleed_phase      = spin_at(ms / 1000.f, bleed_spin_);
        faded.hypno_phase = std::fmod(std::fmod(spin_at(ms / 1000.f, hypno_spin_), 4.f) + 4.f, 4.f);
        set_mosh_timing(faded, ms / 1000.f);
        set_effect_phases(faded, ms / 1000.f);
        set_layer_state(faded, ms / 1000.f);
        preview_widget_->set_frame_data(
            analysis_.frames[analysis_.frame_for_time(ms / 1000.f)], faded, ms / 1000.f);
        waveform_widget_->set_position(pos_t);
        if (media_timeline_) media_timeline_->set_position(pos_t);
    } else {
        EffectParams silent = effect_params_;
        EvaluateAudio(analysis_, 0.f, silent);
        preview_widget_->set_frame_data(FrameData{}, silent, 0.f);
    }

    // Cinematic zoom — purely time-based, independent of audio features.
    // Interpolates from identity (t=0) to the user-selected target (t=1).
    if (cinematic_enabled_ && analysis_.duration > 0.f) {
        const float t    = std::clamp(float(ms) / (analysis_.duration * 1000.f), 0.f, 1.f);
        const float prog = cinematic_reversed_ ? 1.f - t : t;
        const float zoom = 1.f + cinematic_zoom_amount_ * prog;
        const float px   = (0.5f - cinematic_target_x_) * (zoom - 1.f) / zoom;
        const float py   = (0.5f - cinematic_target_y_) * (zoom - 1.f) / zoom;
        preview_widget_->set_cinematic(zoom, px, py);
    } else {
        preview_widget_->set_cinematic(1.f, 0.f, 0.f);
    }

    // Select and display the active media clip(s) for this playhead position.
    update_media_display(ms / 1000.f, /*exporting=*/false);
}

void App::open_image() {
    QFileDialog dialog(this, "Open Image", {},
        "Image Files (*.png *.jpg *.jpeg *.bmp *.tiff *.tif)");
    dialog.setOption(QFileDialog::DontUseNativeDialog);

    auto* preview_label = new QLabel(&dialog);
    preview_label->setFixedSize(200, 200);
    preview_label->setAlignment(Qt::AlignCenter);
    preview_label->setStyleSheet("background: #1a1a1a; border: 1px solid #2a2a2a; color: #555;");
    preview_label->setText("No preview");

    if (auto* grid = qobject_cast<QGridLayout*>(dialog.layout()))
        grid->addWidget(preview_label, 0, grid->columnCount(), grid->rowCount(), 1);

    connect(&dialog, &QFileDialog::currentChanged, &dialog,
            [preview_label](const QString& path) {
                QPixmap px(path);
                if (px.isNull()) {
                    preview_label->setPixmap({});
                    preview_label->setText("No preview");
                } else {
                    preview_label->setText({});
                    preview_label->setPixmap(
                        px.scaled(200, 200, Qt::KeepAspectRatio, Qt::SmoothTransformation));
                }
            });

    if (dialog.exec() == QDialog::Accepted && !dialog.selectedFiles().isEmpty())
        load_image(dialog.selectedFiles().first());
}

void App::load_image(const QString& path) { add_media_asset(path, false); }

void App::open_video() {
    QString path = QFileDialog::getOpenFileName(this, "Open Video", {},
        "Video Files (*.mp4 *.mkv *.avi *.mov *.webm *.wmv)",
        nullptr, QFileDialog::DontUseNativeDialog);
    if (!path.isEmpty())
        load_video(path);
}

void App::load_video(const QString& path) { add_media_asset(path, true); }

int App::media_library_count() const {
    return media_browser_ ? media_browser_->count() : 0;
}

// Generates the staging-list / timeline thumbnail. Images are decoded and
// scaled; videos get a painted filmstrip placeholder (a synchronous first-frame
// decode is fragile with Qt's async media pipeline, so it is deferred to a
// future improvement).
void App::request_video_thumb(const QString& path) {
    if (path.isEmpty() || video_first_frame_.count(path)) return;
    if (thumb_current_ == path) return;
    if (std::find(thumb_queue_.begin(), thumb_queue_.end(), path) != thumb_queue_.end())
        return;
    thumb_queue_.push_back(path);
    if (thumb_current_.isEmpty()) start_next_thumb();
}

void App::start_next_thumb() {
    if (!thumb_current_.isEmpty() || thumb_queue_.empty()) return;
    thumb_current_ = thumb_queue_.front();
    thumb_queue_.erase(thumb_queue_.begin());
    thumb_capturing_ = false;
    thumb_player_->setSource(QUrl());  // re-setting the same file would be ignored
    thumb_player_->setSource(QUrl::fromLocalFile(thumb_current_));
}

void App::on_video_thumb_ready(const QString& path, const QImage& frame) {
    if (frame.isNull()) return;
    video_first_frame_[path] = frame;

    // Refresh matching list-item icons.
    const QSize sz(96, 54);
    const QPixmap icon = QPixmap::fromImage(
        frame.scaled(sz, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    for (int i = 0; i < media_library_count(); ++i) {
        QListWidgetItem* it = media_browser_->item(i);
        if (it->data(Qt::UserRole).toString() == path) it->setIcon(icon);
    }

    // If this video is currently selected, show its first frame in the pan/zoom box.
    QListWidgetItem* cur = media_browser_ ? media_browser_->currentItem() : nullptr;
    if (cur && cur->data(Qt::UserRole).toString() == path &&
        cur->data(Qt::UserRole + 1).toBool() && image_offset_widget_) {
        image_offset_widget_->set_image(frame);
        const QVector3D pz = media_pz(path);
        image_offset_widget_->set_position(pz.x(), pz.y(), pz.z());
    }
}

QImage App::make_media_thumb(const QString& path, bool is_video) {
    const QSize sz(96, 54);
    if (!is_video) {
        QImage img(path);
        if (img.isNull()) return {};
        return img.scaled(sz, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }
    // Use the extracted first frame if we already have it; else a placeholder
    // (the caller requests async extraction, which swaps the icon in later).
    auto cached = video_first_frame_.find(path);
    if (cached != video_first_frame_.end() && !cached->second.isNull())
        return cached->second.scaled(sz, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    QImage img(sz, QImage::Format_RGBA8888);
    img.fill(QColor(0x22, 0x26, 0x2c));
    QPainter p(&img);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0x12, 0x14, 0x18));
    for (int x = 3; x < sz.width(); x += 10) {
        p.drawRect(x, 1, 5, 4);
        p.drawRect(x, sz.height() - 5, 5, 4);
    }
    p.setBrush(QColor(0xcc, 0xcc, 0xcc));
    const QPointF tri[3] = {
        {sz.width() * 0.42, sz.height() * 0.30},
        {sz.width() * 0.42, sz.height() * 0.70},
        {sz.width() * 0.64, sz.height() * 0.50}};
    p.drawPolygon(tri, 3);
    p.end();
    return img;
}

QImage App::media_full_image(const QString& path) {
    auto it = media_image_cache_.find(path);
    if (it != media_image_cache_.end()) return it->second;
    QImage img(path);
    if (!img.isNull()) img = img.convertToFormat(QImage::Format_RGBA8888);
    media_image_cache_[path] = img;
    return img;
}

QImage App::media_still_for_clip(const MediaClip& clip) {
    if (!clip.is_video) return media_full_image(clip.path);
    if (clip.path == active_video_path_ && !last_video_frame_.isNull())
        return last_video_frame_;
    return clip.thumb;  // low-res fallback until the video decodes a frame
}

QVector3D App::media_pz(const QString& path) const {
    auto it = media_pan_zoom_.find(path);
    return it != media_pan_zoom_.end() ? it->second : QVector3D(0.f, 0.f, 1.f);
}

float App::media_current_t() const {
    if (analysis_.empty() || analysis_.duration <= 0.f) return 0.f;
    return std::clamp(float(media_player_->position()) / (analysis_.duration * 1000.f),
                      0.f, 1.f);
}

int App::layer_clip_at(int layer, float t_seconds, double* local_ms) const {
    const float dur = analysis_.duration;
    if (dur <= 0.f || !layer_lane_[layer]) return -1;
    const ActiveMedia m = layer_lane_[layer]->media_at(std::clamp(t_seconds / dur, 0.f, 1.f));
    // Overlapping clips on a layer cut over half way through the overlap.
    const int idx = m.b >= 0 && m.alpha >= 0.5f ? m.b : m.a;
    if (idx < 0) return -1;
    const MediaClip& c = layer_lane_[layer]->clips()[size_t(idx)];
    if (local_ms)
        *local_ms = std::max(0.0, double(t_seconds) * 1000.0 - double(c.start_t) * dur * 1000.0);
    return idx;
}

void App::sync_layer_enables() {
    const bool group = layers_cb_ && layers_cb_->isChecked();
    for (int i = 0; i < kOverlayLayers; ++i) {
        const bool on = group && layer_cb_[i] && layer_cb_[i]->isChecked();
        effect_params_.layers[i].enabled = on ? 1.f : 0.f;
        if (layer_lane_[i]) layer_lane_[i]->setVisible(on);
    }
}

void App::update_layers(float t_seconds) {
    if (!preview_widget_) return;
    for (int i = 0; i < kOverlayLayers; ++i) {
        double local_ms = 0.0;
        const int idx = layer_lane_[i] && effect_params_.layers[i].enabled > 0.5f
            ? layer_clip_at(i, t_seconds, &local_ms) : -1;
        if (idx < 0) {
            if (!layer_shown_key_[i].isEmpty()) {
                preview_widget_->set_layer_image(i, QImage());
                layer_shown_key_[i].clear();
            }
            continue;
        }
        const MediaClip& c = layer_lane_[i]->clips()[size_t(idx)];
        if (!c.is_video) {  // a still: upload only when it changes
            const QString key = "img:" + c.path;
            if (layer_shown_key_[i] != key) {
                preview_widget_->set_layer_image(i, media_full_image(c.path));
                layer_shown_key_[i] = key;
            }
            continue;
        }
        // A video, decoded here frame by frame, so exports get exactly the frame
        // for their time.
        std::unique_ptr<LayerDecoder>& dec = layer_decoder_[i];
        if (!dec) dec = std::make_unique<LayerDecoder>();
        if (dec->path() != c.path && !dec->open(c.path)) {
            preview_widget_->set_layer_image(i, QImage());
            layer_shown_key_[i].clear();
            continue;
        }
        const double native = dec->duration_ms();
        const double end_ms = native > 0.0 ? std::max(1.0, native - c.trim_end_ms) : 0.0;
        bool changed = false;
        const QImage frame = dec->frame_at(clip_source_ms(local_ms, c.trim_ms, end_ms), &changed);
        if (frame.isNull()) continue;
        const QString key = "vid:" + c.path;
        if (changed || layer_shown_key_[i] != key) {
            preview_widget_->set_layer_image(i, frame);
            layer_shown_key_[i] = key;
        }
    }
}

void App::set_layer_state(EffectParams& p, float t_seconds) const {
    const double timeline_ms = std::max(0.f, analysis_.duration) * 1000.0;
    for (int i = 0; i < kOverlayLayers; ++i) {
        LayerParams& l = p.layers[i];
        l.angle = l.rotate * float(M_PI / 180.0) + 2.5f * spin_at(t_seconds, layer_spin_[i]);
        l.fade  = 1.f;
        double local_ms = 0.0;
        const int idx = layer_clip_at(i, t_seconds, &local_ms);
        if (idx < 0) continue;
        const MediaClip& c = layer_lane_[i]->clips()[size_t(idx)];
        l.fade = float(fade_gain(local_ms, double(c.duration_t) * timeline_ms,
                                 c.fade_in_ms, c.fade_out_ms));
    }
}

void App::set_effect_phases(EffectParams& p, float t_seconds) const {
    for (int m = 0; m < kMaskCount; ++m) p.masks[m].phase = 2.f * spin_at(t_seconds, mask_spin_[m]);
    p.grad_cycle = 0.5f * spin_at(t_seconds, grad_spin_);
    p.slice_seed = p.audio[FX_SLICES][2].count;   // the strips move anew on each Step hit
    p.par_phase  = 2.f * float(M_PI) * spin_at(t_seconds, par_spin_);
}

bool App::load_hud_text_file(const QString& path) {
    // A cap well above any book, so a wrong pick (a video, a disk image) is refused.
    constexpr qint64 kMaxBytes = 32ll * 1024 * 1024;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        statusBar()->showMessage("HUD: cannot open " + path + ": " + f.errorString());
        return false;
    }
    if (f.size() > kMaxBytes) {
        statusBar()->showMessage(QString("HUD: %1 is larger than %2 MB")
                                     .arg(path).arg(kMaxBytes / (1024 * 1024)));
        return false;
    }
    const QByteArray bytes = f.readAll();
    QStringDecoder utf8(QStringDecoder::Utf8);
    QString text = utf8(bytes);
    if (utf8.hasError()) text = QString::fromLatin1(bytes);
    hud_setup_.file_path = path;
    hud_setup_.file_text = text;
    ++hud_setup_.file_revision;
    hud_file_label_->setText(QFileInfo(path).fileName());
    hud_file_label_->setToolTip(path);
    statusBar()->showMessage("HUD: loaded " + path);
    return true;
}

QString App::DefaultHudText() {
    return "SOURCE   CAM_01 / LUMA\n"
           "ROUTE    PORTAL > FIELD\n"
           "STATE    OPEN\n"
           "\n"
           "SIGNAL   NOMINAL";
}

QStringList App::BlendModeNames() {
    return {"Normal", "Screen", "Add", "Multiply", "Difference", "Overlay", "Soft Light"};
}

QStringList App::GradientPresetNames() {
    return {"Heat Map", "Infrared", "Ember", "Ice", "Toxic", "Dusk", "Custom"};
}

QString App::GradientPresetStops(int preset) {
    switch (preset) {
        case 0: return "#000000@0, #2a0045@0.2, #b0101a@0.45, #ff7a00@0.65, #ffe14a@0.85, #ffffff@1";
        case 1: return "#000033@0, #0090ff@0.3, #30ff50@0.5, #ffff00@0.7, #ff3000@0.9, #ffffff@1";
        case 2: return "#000000@0, #3a0600@0.35, #c43a00@0.65, #ffb347@0.9, #fff2d0@1";
        case 3: return "#00000d@0, #0d3380@0.4, #66ccff@0.75, #ffffff@1";
        case 4: return "#000000@0, #1a6600@0.4, #99ff1a@0.75, #ffffcc@1";
        case 5: return "#1a0033@0, #991a66@0.4, #ff6633@0.75, #ffd980@1";
        default: return {};
    }
}

void App::ParseGradientStops(const QString& text, EffectParams& p) {
    struct Stop { QColor c; float pos; bool has_pos; };
    std::vector<Stop> stops;
    for (const QString& item : text.split(',', Qt::SkipEmptyParts)) {
        const QStringList parts = item.trimmed().split('@');
        const QColor c = QColor::fromString(parts[0].trimmed());
        if (!c.isValid()) continue;
        bool ok = false;
        const float pos = parts.size() > 1 ? parts[1].trimmed().toFloat(&ok) : 0.f;
        stops.push_back({c, std::clamp(pos, 0.f, 1.f), ok});
        if (int(stops.size()) == kGradientStops) break;
    }
    if (stops.empty()) return;
    const int n = int(stops.size());
    for (int i = 0; i < n; ++i) {
        const Stop& s = stops[size_t(i)];
        p.grad_stops[i][0] = float(s.c.redF());
        p.grad_stops[i][1] = float(s.c.greenF());
        p.grad_stops[i][2] = float(s.c.blueF());
        p.grad_stops[i][3] = s.has_pos ? s.pos : (n == 1 ? 0.f : float(i) / float(n - 1));
        if (i > 0) p.grad_stops[i][3] = std::max(p.grad_stops[i][3], p.grad_stops[i - 1][3]);
    }
    p.grad_stop_count = float(n);
}

// Where the song is now, for Datamosh's event ages; its hits come from p.audio. All from
// the analysis, so realtime and export agree.
void App::set_mosh_timing(EffectParams& p, float t_seconds) const {
    if (analysis_.empty()) return;
    p.mosh_frame = float(analysis_.frame_for_time(t_seconds));
    p.mosh_fps   = analysis_.fps;
    if (mosh_return_combo_ && mosh_return_combo_->currentIndex() == 0)
        p.mosh_reveal = 0.f;   // Return: Snap, the clean picture all at once
}

float App::spin_at(float t_seconds, SpinCache& c) const {
    const bool auto_on = c.speed_auto && c.speed_auto->isChecked() && c.speed_lane;
    const int  slider_v = c.speed_slider ? c.speed_slider->value() : 0;
    if (analysis_.empty() || analysis_.fps <= 0.f || analysis_.duration <= 0.f) {
        const float spd = auto_on ? c.speed_lane->value_at(0.f) * 2.f - 1.f : slider_v / 100.f;
        return t_seconds * 0.4f * spd;
    }
    const size_t n  = analysis_.frames.size();
    const float  dt = 1.f / analysis_.fps;
    const AudioPick* pace = effect_params_.audio_picks[kAudioSpin];
    auto same_pick = [](const AudioPick& a, const AudioPick& b) {
        return a.source == b.source && a.signal == b.signal && a.amount == b.amount;
    };
    if (spin_base_.size() != n || spin_base_dur_ != analysis_.duration ||
        !same_pick(pace[0], spin_picks_[0]) || !same_pick(pace[1], spin_picks_[1])) {
        spin_base_.resize(n);
        for (size_t i = 0; i < n; ++i)
            spin_base_[i] = 0.15f + 0.9f * EvaluatePick(analysis_, pace[0], float(i) * dt, 0.12f).value
                          + 1.2f * EvaluatePick(analysis_, pace[1], float(i) * dt, 0.12f).value;
        spin_base_dur_ = analysis_.duration;
        spin_picks_[0] = pace[0];
        spin_picks_[1] = pace[1];
        hypno_spin_.n = rings_spin_.n = checker_spin_.n = melt_spin_.n = bleed_spin_.n = 0;
        grad_spin_.n = par_spin_.n = 0;
        for (SpinCache& m : mask_spin_) m.n = 0;
        for (SpinCache& m : layer_spin_) m.n = 0;
    }

    bool stale = c.n != n || c.dur != analysis_.duration || c.auto_on != auto_on ||
                 (!auto_on && c.slider_v != slider_v);
    if (!stale && auto_on) {
        const auto& pts = c.speed_lane->points();
        stale = pts.size() != c.pts.size();
        for (size_t i = 0; !stale && i < pts.size(); ++i)
            stale = pts[i].t != c.pts[i].t || pts[i].v != c.pts[i].v;
    }
    if (stale) {
        c.cum.assign(n + 1, 0.f);
        for (size_t i = 0; i < n; ++i) {
            const float spd = auto_on
                ? c.speed_lane->value_at(float(i) * dt / analysis_.duration) * 2.f - 1.f
                : slider_v / 100.f;
            c.cum[i + 1] = c.cum[i] + spin_base_[i] * spd * dt;
        }
        c.n        = n;
        c.dur      = analysis_.duration;
        c.auto_on  = auto_on;
        c.slider_v = slider_v;
        c.pts      = auto_on ? c.speed_lane->points() : std::vector<ControlPoint>{};
    }
    const float  f = std::clamp(t_seconds * analysis_.fps, 0.f, float(n));
    const size_t i = std::min(size_t(f), n - 1);
    return c.cum[i] + (c.cum[i + 1] - c.cum[i]) * (f - float(i));
}

qint64 App::video_dur_ms(const QString& path) const {
    auto it = video_duration_cache_.find(path);
    return (it != video_duration_cache_.end() && it->second > 0) ? it->second : 0;
}

void App::learn_video_duration(const QString& path, qint64 ms) {
    if (path.isEmpty() || ms <= 0) return;
    video_duration_cache_[path] = ms;
    if (auto it = media_settings_.find(path); it != media_settings_.end())
        clamp_trims(it->second, float(ms));
    if (media_timeline_) media_timeline_->set_native_ms(path, float(ms));
    update_clip_settings();
}

void App::try_apply_shuffle_seek() {
    if (!shuffle_enabled_ || !shuffle_video_needs_seek_) return;
    // Only seek once THIS clip is fully loaded and seekable — otherwise the
    // shared player may still reference the previous (longer) video, producing
    // out-of-range seeks ("Failed to seek").
    const QMediaPlayer::MediaStatus st = video_player_->mediaStatus();
    if (st != QMediaPlayer::LoadedMedia && st != QMediaPlayer::BufferedMedia &&
        st != QMediaPlayer::BufferingMedia)
        return;
    if (!video_player_->isSeekable()) return;
    // Use the clip's OWN cached length (learned at load), never the shared
    // player's live duration, which can be stale mid-switch.
    const qint64 d = qint64(video_out_ms(active_video_path_));
    if (d <= 0) return;                       // length not learned yet → wait

    shuffle_video_needs_seek_ = false;        // clear BEFORE seeking (blocks re-entry)
    shuffle_glitch_applied_   = false;
    qint64 pos = qint64(shuffle_base_ms(active_video_path_) + shuffle_play_ms_);
    pos = std::clamp<qint64>(pos, 0, d - 1);
    video_player_->setPosition(pos);
    if (media_player_->playbackState() == QMediaPlayer::PlayingState)
        video_player_->play();
}

bool App::ensure_video_loaded(const QString& path) {
    if (active_video_path_ == path) return false;
    active_video_path_ = path;
    last_video_frame_  = QImage{};
    video_duration_ms_ = 0;   // repopulated by durationChanged once the clip loads
    // Shuffle advances to the next asset when a clip ends (no loop); the timeline
    // path loops each clip to fill its placed span.
    video_player_->setLoops(shuffle_enabled_ ? QMediaPlayer::Once
                                             : QMediaPlayer::Infinite);
    video_player_->setSource(QUrl());  // re-setting the same file would be ignored
    video_player_->setSource(QUrl::fromLocalFile(path));
    return true;
}

void App::update_clip_settings() {
    if (!clip_audio_cb_) return;
    QListWidgetItem* item = media_browser_ ? media_browser_->currentItem() : nullptr;
    const bool is_video = item && item->data(Qt::UserRole + 1).toBool();
    clip_audio_cb_->setVisible(is_video);
    trim_row_->setVisible(is_video);
    trim_end_row_->setVisible(is_video);
    add_to_end_btn_->setEnabled(item != nullptr);
    fade_in_spin_->setEnabled(item != nullptr);
    fade_out_spin_->setEnabled(item != nullptr);
    if (!item) {
        // Nothing selected: show no clip's fades.
        const QSignalBlocker block[] = {QSignalBlocker(fade_in_spin_), QSignalBlocker(fade_out_spin_)};
        fade_in_spin_->setValue(0.0);
        fade_out_spin_->setValue(0.0);
        return;
    }

    const QString      path = item->data(Qt::UserRole).toString();
    const ClipSettings s    = clip_settings(path);
    const QSignalBlocker block[] = {
        QSignalBlocker(fade_in_spin_), QSignalBlocker(fade_out_spin_),
        QSignalBlocker(trim_slider_), QSignalBlocker(trim_spin_),
        QSignalBlocker(trim_end_slider_), QSignalBlocker(trim_end_spin_),
        QSignalBlocker(clip_audio_cb_)};
    fade_in_spin_->setValue(s.fade_in_ms / 1000.0);
    fade_out_spin_->setValue(s.fade_out_ms / 1000.0);
    if (!is_video) return;

    // Each trim can use whatever the other leaves.
    const int max_ms = std::max(0, int(video_dur_ms(path)) - int(kMinSourceMs));
    const auto show_trim = [&](QWidget* row, QSlider* slider, QDoubleSpinBox* spin,
                               float value, float other) {
        const int limit = std::max(0, max_ms - int(other));
        row->setEnabled(max_ms > 0);  // until the video's length is known
        slider->setRange(0, limit);
        spin->setRange(0.0, limit / 1000.0);
        slider->setValue(int(value));
        spin->setValue(value / 1000.0);
    };
    show_trim(trim_row_, trim_slider_, trim_spin_, s.trim_ms, s.trim_end_ms);
    show_trim(trim_end_row_, trim_end_slider_, trim_end_spin_, s.trim_end_ms, s.trim_ms);
    clip_audio_cb_->setChecked(s.use_audio);
}

ClipSettings App::clip_settings(const QString& path) const {
    const auto it = media_settings_.find(path);
    return it != media_settings_.end() ? it->second : ClipSettings{};
}

void App::edit_settings(const std::function<void(ClipSettings&)>& edit) {
    QListWidgetItem* item = media_browser_->currentItem();
    if (!item) return;
    const QString path = item->data(Qt::UserRole).toString();
    ClipSettings s = clip_settings(path);
    edit(s);
    media_settings_[path] = s;
    update_clip_settings();
    edit_settle_timer_->start();
    media_timeline_->apply_settings(path, s);
    for (MediaTimelineWidget* l : layer_lane_)
        if (l) l->apply_settings(path, s);
}

void App::park_at(double ms) {
    if (shuffle_enabled_ || analysis_.empty() ||
        media_player_->playbackState() == QMediaPlayer::PlayingState)
        return;
    const qint64 at = qint64(ms);
    if (media_player_->position() == at) return;
    media_player_->setPosition(at);
    update_time_label(int(at));
}

void App::edit_trim(float ms) {
    QListWidgetItem* item = media_browser_->currentItem();
    if (!item || !item->data(Qt::UserRole + 1).toBool()) return;
    const QString path = item->data(Qt::UserRole).toString();

    // While paused, park the playhead on the clip's first frame so the preview
    // shows where the trimmed video will begin.
    park_at_end_path_.clear();
    for (const MediaClip& c : media_timeline_->clips()) {
        if (!c.is_video || c.path != path) continue;
        park_at(std::ceil(double(c.start_t) * analysis_.duration * 1000.0));
        break;
    }
    edit_settings([ms](ClipSettings& s) { s.trim_ms = ms; });
}

void App::edit_trim_end(float ms) {
    QListWidgetItem* item = media_browser_->currentItem();
    if (!item || !item->data(Qt::UserRole + 1).toBool()) return;
    const QString path = item->data(Qt::UserRole).toString();
    edit_settings([ms](ClipSettings& s) { s.trim_end_ms = ms; });

    // Likewise for the last frame. If the clip is getting longer, its new end is only
    // on the timeline after the next layout, which parks again.
    park_at_end_path_ = soundtrack_mode_ ? path : QString();
    for (const MediaClip& c : media_timeline_->clips()) {
        if (!c.is_video || c.path != path) continue;
        const double timeline_ms = analysis_.duration * 1000.0;
        const double len = std::min(footage_ms(c), c.duration_t * timeline_ms);
        park_at(c.start_t * timeline_ms + std::max(0.0, len - kLastFrameMs));
        break;
    }
}

double App::video_out_ms(const QString& path) const {
    return std::max(0.0, double(video_dur_ms(path)) - clip_settings(path).trim_end_ms);
}

double App::shuffle_base_ms(const QString& path) const {
    const double trim = media_trim_ms(path);
    return trim + double(shuffle_video_offset_frac_) * shuffle_offset_amt_
                  * std::max(0.0, video_out_ms(path) - trim);
}

void App::add_media_asset(const QString& path, bool is_video) {
    if (path.isEmpty() || !media_browser_) return;
    const bool was_empty = media_library_count() == 0;
    if (is_video && video_dur_ms(path) <= 0)
        learn_video_duration(path, AudioFile::media_duration_ms(path.toStdString()));

    QImage thumb = make_media_thumb(path, is_video);
    auto* item = new QListWidgetItem(QFileInfo(path).fileName());
    item->setData(Qt::UserRole, path);
    item->setData(Qt::UserRole + 1, is_video);
    if (!thumb.isNull()) item->setIcon(QPixmap::fromImage(thumb));
    media_browser_->addItem(item);
    if (!media_browser_->currentItem()) media_browser_->setCurrentItem(item);
    if (media_remove_btn_) media_remove_btn_->setEnabled(true);

    if (is_video) {
        has_video_ = true;
        video_path_ = path;
        request_video_thumb(path);  // async: swaps the filmstrip icon for a real frame
    } else {
        image_path_ = path;
        pan_zoom_edit_path_ = path;
        if (image_offset_widget_) {
            image_offset_widget_->set_image(media_full_image(path));
            const QVector3D pz = media_pz(path);
            image_offset_widget_->set_position(pz.x(), pz.y(), pz.z());
        }
    }
    if (image_pos_section_) image_pos_section_->setVisible(true);
    update_clip_settings();

    // Auto-full-span: the first asset (with an empty timeline) fills the whole
    // lane so it displays across the export, matching the old single-asset flow.
    // A second asset is never auto-placed — the user resizes/positions it.
    if (was_empty && media_timeline_ && media_timeline_->clips().empty()) {
        MediaClip c  = make_clip(path, is_video);
        c.start_t    = 0.f;
        c.duration_t = 1.f;
        media_timeline_->add_clip(c);  // emits clips_changed → on_media_clips_changed
    } else {
        on_media_clips_changed();
    }
    statusBar()->showMessage((is_video ? "Loaded video: " : "Loaded image: ")
                             + QFileInfo(path).fileName());
}

void App::on_media_clips_changed() {
    refresh_soundtrack();
    update_media_display(media_current_t() * std::max(0.f, analysis_.duration), false);
}

unsigned App::shuffle_rand() {
    unsigned x = shuffle_rng_;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    shuffle_rng_ = x;
    return x;
}

void App::shuffle_pick(int n) {
    ++shuffle_cut_count_;
    int next = 0;
    if (n > 1) {
        if (shuffle_random_) {  // random, avoiding an immediate repeat
            next = int(shuffle_rand() % unsigned(n));
            if (next == shuffle_shown_idx_) next = (next + 1) % n;
        } else {                // sequential in list order, looping
            next = (shuffle_shown_idx_ < 0) ? 0 : (shuffle_shown_idx_ + 1) % n;
        }
    }
    shuffle_shown_idx_ = next;
    // Random start point within a video clip. The Start Offset slider scales how
    // much of this is used (0 = always from the beginning). Seeded RNG keeps
    // exports reproducible even in sequential mode.
    shuffle_video_offset_frac_ = float(shuffle_rand() & 0xffff) / 65535.f;
    shuffle_speed_r_           = float(shuffle_rand() & 0xffff) / 32767.5f - 1.f;
    shuffle_video_needs_seek_  = true;
    shuffle_reset_playhead();
    media_shown_key_.clear();  // force a re-upload of the newly chosen asset
}

void App::shuffle_reset_playhead() {
    shuffle_play_ms_        = 0.0;
    shuffle_glitch_on_      = false;
    shuffle_glitch_left_ms_ = 0.0;
    shuffle_glitch_applied_ = false;
}

float App::shuffle_rate() const {
    // Random: ±2 octaves at full spread. Energy: ±1 octave around mid loudness.
    const float oct = shuffle_speed_r_ * shuffle_speed_rand_ * 2.f
                    + shuffle_speed_link_ * 2.f * (shuffle_energy_ - 0.5f);
    return std::clamp(std::exp2(oct), 0.25f, 4.f);
}

void App::update_shuffle_display(float t_seconds, bool exporting) {
    const int n = media_library_count();
    preview_widget_->set_crossfade(0.f);

    if (n == 0) {  // nothing staged → black
        media_mode_ = MediaMode::Gap;
        if (media_shown_key_ != "gap") {
            static const QImage black = [] {
                QImage i(2, 2, QImage::Format_RGBA8888);
                i.fill(Qt::black);
                return i;
            }();
            preview_widget_->set_image(black);
            media_shown_key_ = "gap";
        }
        if (!exporting) video_player_->pause();
        return;
    }

    const float dur = analysis_.duration > 0.f ? analysis_.duration : 0.f;

    // A large jump / backward seek resyncs the hold timer so the current asset
    // isn't instantly swapped after scrubbing.
    const bool jumped = t_seconds < shuffle_prev_t_ - 0.05f ||
                        t_seconds > shuffle_prev_t_ + 1.0f;
    const float dt = jumped ? 0.f : std::clamp(t_seconds - shuffle_prev_t_, 0.f, 0.25f);
    const FrameData* fr = (!analysis_.empty() && dur > 0.f)
        ? &analysis_.frames[analysis_.frame_for_time(t_seconds)] : nullptr;
    const AudioPick* sp = effect_params_.audio_picks[kAudioShuffle];
    // No audio → neutral energy.
    const float rms = fr ? EvaluatePick(analysis_, sp[0], t_seconds, 0.12f).value : 0.5f;
    if (shuffle_shown_idx_ < 0 || shuffle_shown_idx_ >= n) {
        shuffle_pick(n);
        shuffle_last_change_t_ = t_seconds;
        shuffle_prev_hot_     = false;
        shuffle_energy_        = rms;
    } else if (jumped) {
        shuffle_last_change_t_ = t_seconds;
        shuffle_prev_hot_     = false;
        shuffle_energy_        = rms;
        shuffle_reset_playhead();
        shuffle_video_needs_seek_ = true;
    }
    shuffle_prev_t_ = t_seconds;

    shuffle_energy_ += (rms - shuffle_energy_) * (1.f - std::exp(-dt / 0.2f));
    const double dt_ms = double(dt) * 1000.0;
    const double rate  = shuffle_rate();
    shuffle_play_ms_ += dt_ms * rate;
    if (shuffle_glitch_on_) {
        shuffle_glitch_pos_ms_  += dt_ms * rate;
        shuffle_glitch_left_ms_ -= dt_ms;
        if (shuffle_glitch_left_ms_ <= 0.0) shuffle_glitch_on_ = false;
    }

    // Video-ended trigger: if the current asset is a video that has played past
    // its end (from its random start offset), advance to the next asset instead
    // of looping the clip.
    bool video_ended = false;
    if (QListWidgetItem* cur = media_browser_->item(shuffle_shown_idx_)) {
        const QString cur_path = cur->data(Qt::UserRole).toString();
        const qint64  cur_dur  = qint64(video_out_ms(cur_path));
        if (cur->data(Qt::UserRole + 1).toBool() &&               // is_video
            cur_path == active_video_path_ && cur_dur > 0 &&
            !shuffle_video_needs_seek_) {
            video_ended = shuffle_base_ms(cur_path) + shuffle_play_ms_ >= double(cur_dur);
        }
    }

    // Switch trigger: a Switch On hit, or the Switch Level passing a threshold set by
    // the sensitivity. 0 disables it entirely; 1 makes even subtle changes qualify.
    // Rising-edge so a sustained loud passage fires once, not every frame.
    bool qualifying = false;
    if (shuffle_sensitivity_ > 0.001f && fr) {
        const float thr = 0.6f - shuffle_sensitivity_ * (0.6f - 0.03f);
        const bool  hot = EvaluatePick(analysis_, sp[2], t_seconds, 0.12f).value >= thr ||
                          EvaluatePick(analysis_, sp[1], t_seconds, kHitFrame).value > 0.f;
        qualifying = hot && !shuffle_prev_hot_;
        shuffle_prev_hot_ = hot;
    } else {
        shuffle_prev_hot_ = false;
    }

    // Timeout: min_time 1 → disabled (hits only); else 0.01..8s auto-advance.
    constexpr float kFloor = 0.01f, kMaxHold = 8.0f;
    const bool  timeout_enabled = shuffle_min_time_ < 0.999f;
    const float hold_s   = kFloor + shuffle_min_time_ * (kMaxHold - kFloor);
    const float elapsed  = t_seconds - shuffle_last_change_t_;
    const bool  timed_out = timeout_enabled && elapsed >= hold_s;

    // A finished video advances immediately (no min-time gate); hit/timeout
    // jumps still respect the anti-flicker floor.
    if (video_ended || (elapsed >= kFloor && (qualifying || timed_out))) {
        shuffle_pick(n);
        shuffle_last_change_t_ = t_seconds;
    }

    QListWidgetItem* it = media_browser_->item(shuffle_shown_idx_);
    if (!it) return;
    const QString path     = it->data(Qt::UserRole).toString();
    const bool    is_video = it->data(Qt::UserRole + 1).toBool();
    const QVector3D pz = media_pz(path);
    preview_widget_->set_image_position(pz.x(), pz.y(), pz.z());

    if (!is_video) {  // still image — upload only when the asset changes
        media_mode_ = MediaMode::Image;
        const QString key = "shuf-img:" + path;
        if (media_shown_key_ != key) {
            preview_widget_->set_image(media_full_image(path));
            media_shown_key_ = key;
        }
        if (!exporting) video_player_->pause();
        return;
    }

    // Video — plays forward from a randomized start offset.
    media_mode_ = MediaMode::Video;
    media_shown_key_ = "shuf-vid:" + path;
    if (ensure_video_loaded(path))          // new source → arm the offset seek
        shuffle_video_needs_seek_ = true;

    const qint64 clip_dur = qint64(video_out_ms(path));
    const double base_ms  = shuffle_base_ms(path);

    // Glitch: with the energy link at 1, quiet passages never glitch. Bursts
    // fire randomly (Poisson-ish) and on Glitch On hits, then snap back to the playhead,
    // which kept advancing underneath.
    const float glitch_amt = shuffle_glitch_
        * ((1.f - shuffle_glitch_link_) + shuffle_glitch_link_ * std::min(1.f, shuffle_energy_ * 1.5f));
    if (!shuffle_glitch_on_ && glitch_amt > 0.001f && clip_dur > 400 && dt > 0.f &&
        !shuffle_video_needs_seek_) {
        const float roll   = float(shuffle_rand() & 0xffff) / 65535.f;
        const float p      = glitch_amt * 6.f * dt + ((fr && EvaluatePick(analysis_, sp[3], t_seconds, kHitFrame).value > 0.f)
                                  ? glitch_amt * 0.8f : 0.f);
        if (roll < p) {
            const float u1 = float(shuffle_rand() & 0xffff) / 65535.f;
            const float u2 = float(shuffle_rand() & 0xffff) / 65535.f;
            const double len = 40.0 + u1 * 960.0 * shuffle_glitch_len_;
            shuffle_glitch_on_      = true;
            shuffle_glitch_left_ms_ = len;
            const double trim = media_trim_ms(path);
            shuffle_glitch_pos_ms_  =
                trim + u2 * std::max(0.0, double(clip_dur) - trim - len * 4.0 - 1.0);
        }
    }

    const bool playing_realtime =
        !exporting && media_player_->playbackState() == QMediaPlayer::PlayingState;

    if (playing_realtime) {
        if (std::abs(rate - shuffle_applied_rate_) > 0.02 * shuffle_applied_rate_ ||
            video_player_->playbackRate() != shuffle_applied_rate_) {
            shuffle_applied_rate_ = rate;
            video_player_->setPlaybackRate(rate);
        }
        // Jump to the random offset once the clip is seekable (durationChanged /
        // seekableChanged also drive this); then let it play forward.
        if (shuffle_video_needs_seek_) {
            try_apply_shuffle_seek();
        } else {
            if (clip_dur > 0 && shuffle_glitch_on_ != shuffle_glitch_applied_) {
                const double pos = shuffle_glitch_on_ ? shuffle_glitch_pos_ms_
                                                      : base_ms + shuffle_play_ms_;
                shuffle_glitch_applied_ = shuffle_glitch_on_;
                video_player_->setPosition(std::clamp<qint64>(qint64(pos), 0, clip_dur - 1));
            }
            if (video_player_->playbackState() != QMediaPlayer::PlayingState)
                video_player_->play();
        }
    } else {
        // Deterministic (export / scrub): seek to offset + elapsed using THIS
        // clip's cached length. No looping — the video-ended trigger advances
        // before we pass the end; clamp for float safety.
        const qint64 cur_dur = clip_dur;
        if (cur_dur > 0 && video_player_->isSeekable()) {
            qint64 seek_ms = qint64(shuffle_glitch_on_ ? shuffle_glitch_pos_ms_
                                                       : base_ms + shuffle_play_ms_);
            seek_ms = std::clamp<qint64>(seek_ms, 0, cur_dur - 1);
            shuffle_video_needs_seek_ = false;   // clear before seeking (blocks re-entry)
            shuffle_glitch_applied_   = shuffle_glitch_on_;
            // A Stopped player won't decode/emit a frame on setPosition; pause it
            // first so the export receives the seeked frame (see update_media_display).
            if (video_player_->playbackState() == QMediaPlayer::StoppedState)
                video_player_->pause();
            if (exporting) export_waiting_for_frame_ = true;
            video_player_->setPosition(seek_ms);
        }
    }
}

void App::update_media_display(float t_seconds, bool exporting) {
    if (!media_timeline_ || !preview_widget_) return;

    media_display_s_ = t_seconds;
    update_layers(t_seconds);

    if (shuffle_enabled_) {  // shuffle bypasses the timeline entirely
        update_model_depth(QString(), false, 0.0);
        preview_widget_->set_source_dim(0.f);
        video_seek_pending_ = true;  // re-sync when the timeline takes over again
        update_shuffle_display(t_seconds, exporting);
        preview_widget_->set_media_cut(1000000 + shuffle_cut_count_);
        return;
    }
    if (video_player_->playbackRate() != 1.0) video_player_->setPlaybackRate(1.0);
    shuffle_applied_rate_ = 1.0;

    const float dur = analysis_.duration > 0.f ? analysis_.duration : 0.f;
    const float t   = (dur > 0.f) ? std::clamp(t_seconds / dur, 0.f, 1.f) : 0.f;
    const ActiveMedia m   = media_timeline_->media_at(t);
    const auto&       cl  = media_timeline_->clips();
    // A crossfade counts as the cut to the incoming clip.
    preview_widget_->set_media_cut(m.a < 0 ? -1 : m.b >= 0 ? m.b : m.a);

    if (m.a < 0) {  // gap → black
        update_model_depth(QString(), false, 0.0);
        media_mode_ = MediaMode::Gap;
        apply_blend(m, 0.0);
        if (media_shown_key_ != "gap") {
            show_black();
            media_shown_key_ = "gap";
        }
        if (!exporting) video_player_->pause();
        return;
    }
    apply_blend(m, double(t_seconds) * 1000.0);

    if (m.b >= 0) {  // crossfade between two overlapping clips
        update_model_depth(QString(), false, 0.0);   // no depth across a crossfade
        media_mode_ = MediaMode::Crossfade;
        const MediaClip& ca = cl[m.a];
        const MediaClip& cb = cl[m.b];
        // Keep a video side decoding (prefer the incoming) so its still is fresh.
        if (cb.is_video)      sync_video_to_clip(cb, t_seconds, exporting);
        else if (ca.is_video) sync_video_to_clip(ca, t_seconds, exporting);
        show_crossfade(m);
        media_shown_key_ = "xf";  // force a re-set when the crossfade ends
        return;
    }

    const MediaClip& c = cl[m.a];
    // Push the clip's own pan/zoom every frame (cheap UBO write) so per-asset
    // framing and live edits take effect immediately.
    const QVector3D pz = media_pz(c.path);
    preview_widget_->set_image_position(pz.x(), pz.y(), pz.z());
    if (!c.is_video) {  // single image — upload only when the source changes
        media_mode_ = MediaMode::Image;
        const QString key = "img:" + c.path;
        if (media_shown_key_ != key) {
            preview_widget_->set_image(media_full_image(c.path));
            media_shown_key_ = key;
        }
        update_model_depth(c.path, false, 0.0);
        if (!exporting) video_player_->pause();
        return;
    }

    // Single video clip — loop-to-fill (frames pushed by on_video_frame).
    media_mode_ = MediaMode::Video;
    media_shown_key_ = "vid:" + c.path;
    sync_video_to_clip(c, t_seconds, exporting);
}

void App::show_crossfade(const ActiveMedia& m) {
    const MediaClip& ca = media_timeline_->clips()[m.a];
    const MediaClip& cb = media_timeline_->clips()[m.b];
    preview_widget_->set_image(media_still_for_clip(ca));
    preview_widget_->set_image_b(media_still_for_clip(cb));
    const QVector3D pza = media_pz(ca.path), pzb = media_pz(cb.path);
    preview_widget_->set_image_position(pza.x(), pza.y(), pza.z());
    preview_widget_->set_image_b_position(pzb.x(), pzb.y(), pzb.z());
}

void App::show_black() {
    static const QImage black = [] {
        QImage i(2, 2, QImage::Format_RGBA8888);
        i.fill(Qt::black);
        return i;
    }();
    preview_widget_->set_image(black);
}

void App::apply_blend(const ActiveMedia& m, double t_ms) {
    const double timeline_ms = std::max(0.f, analysis_.duration) * 1000.0;
    const auto gain = [&](int i) {
        const MediaClip& c = media_timeline_->clips()[i];
        return fade_gain(t_ms - c.start_t * timeline_ms, c.duration_t * timeline_ms,
                         c.fade_in_ms, c.fade_out_ms);
    };
    if (m.a < 0 || timeline_ms <= 0.0) {
        preview_widget_->set_crossfade(0.f);
        preview_widget_->set_source_dim(0.f);
        return;
    }
    // a·(1-α)·ga + b·α·gb, expressed as one mix and one overall gain.
    const double alpha = m.b >= 0 ? m.alpha : 0.0;
    const double wa = (1.0 - alpha) * gain(m.a);
    const double wb = m.b >= 0 ? alpha * gain(m.b) : 0.0;
    const double sum = wa + wb;
    preview_widget_->set_crossfade(sum > 0.0 ? float(wb / sum) : float(alpha));
    preview_widget_->set_source_dim(float(1.0 - sum));
}

double App::playhead_ms() const {
    if (media_player_->playbackState() != QMediaPlayer::PlayingState || !playhead_tick_.isValid())
        return double(media_player_->position());
    return double(playhead_tick_ms_) + double(std::min<qint64>(playhead_tick_.elapsed(), 200));
}

void App::on_video_source_ready() {
    if (shuffle_enabled_ || !video_seek_pending_) return;
    if (export_encoder_) {
        // Only while this frame still awaits its video; otherwise the next
        // export_tick issues the seek itself.
        if (export_waiting_for_frame_) update_media_display(media_display_s_, true);
        return;
    }
    update_media_display(media_current_t() * std::max(0.f, analysis_.duration), false);
}

void App::sync_video_to_clip(const MediaClip& c, float t_seconds, bool exporting) {
    if (ensure_video_loaded(c.path)) {
        video_seek_pending_ = true;
        // Don't hold the previous clip's last frame while this one loads.
        if (!exporting && media_mode_ == MediaMode::Video) show_black();
    }

    // QMediaPlayer drops seeks until the source has loaded, so wait for it;
    // on_video_source_ready re-enters here.
    const QMediaPlayer::MediaStatus st = video_player_->mediaStatus();
    if (video_seek_pending_ &&
        st != QMediaPlayer::LoadedMedia && st != QMediaPlayer::BufferingMedia &&
        st != QMediaPlayer::BufferedMedia && st != QMediaPlayer::EndOfMedia) {
        if (exporting) export_waiting_for_frame_ = true;
        return;
    }

    const double start_ms  = double(c.start_t) * std::max(0.f, analysis_.duration) * 1000.0;
    const double local_ms  = std::max(0.0, double(t_seconds) * 1000.0 - start_ms);
    const double native_ms = double(video_duration_ms_);
    const double end_ms    = native_ms > 0.0 ? std::max(1.0, native_ms - c.trim_end_ms) : 0.0;
    const double footage   = std::max(1.0, end_ms - c.trim_ms);
    const double clip_ms   = double(c.duration_t) * std::max(0.f, analysis_.duration) * 1000.0;
    // A clip that ends with its footage must not wrap on a rounding error.
    const bool   repeats   = native_ms > 0.0 && clip_ms > footage + 5.0;
    const double in_clip   = native_ms > 0.0 && !repeats ? std::min(local_ms, footage - 1.0)
                                                         : local_ms;
    const int    loop      = repeats ? int(in_clip / footage) : 0;
    const qint64 seek_ms   = qint64(clip_source_ms(in_clip, c.trim_ms, end_ms));

    // The player's own looping restarts at 0, ahead of the trim point. Let a
    // trimmed clip stop at its end instead; the next tick seeks and replays it.
    // Likewise a clip that ends with its footage, which must not flash frame 0.
    const bool native_loop = repeats && c.trim_ms <= 0.f && c.trim_end_ms <= 0.f;
    const int  loops = native_loop ? int(QMediaPlayer::Infinite) : int(QMediaPlayer::Once);
    if (video_player_->loops() != loops) video_player_->setLoops(loops);

    const bool playing_realtime =
        !exporting && media_player_->playbackState() == QMediaPlayer::PlayingState;
    if (playing_realtime) {
        // On entry (source just switched / not yet playing) seek to the clip's
        // local offset, then let it run — on_video_frame pushes frames smoothly.
        // Also re-seek if the clip was trimmed or moved while playing.
        const double offset_ms = start_ms - c.trim_ms;
        const bool changed = std::abs(offset_ms - video_sync_offset_ms_) > 5.0 ||
            (!native_loop && loop != video_sync_loop_) ||
            (loop > 0 && (std::abs(c.trim_ms - video_sync_trim_ms_) > 5.0 ||
                          std::abs(end_ms - video_sync_end_ms_) > 5.0));
        video_sync_end_ms_ = end_ms;
        const bool playing = video_player_->playbackState() == QMediaPlayer::PlayingState;
        if (video_seek_pending_ || changed || !playing) {
            video_seek_pending_   = false;  // clear before seeking (blocks re-entry)
            video_sync_offset_ms_ = offset_ms;
            video_sync_trim_ms_   = c.trim_ms;
            video_sync_loop_      = loop;
            video_player_->setPosition(seek_ms);
            if (!playing) video_player_->play();
        }
    } else {
        // Deterministic (export / scrub): seek to the looped position, then await
        // the decoded frame. A QMediaPlayer in StoppedState records the position
        // but does NOT decode/emit a frame, so setPosition would never fire
        // videoFrameChanged and the export would capture stale content. Force the
        // player into PausedState first (it stays paused; setPosition on a paused
        // player emits exactly one frame at the seek target).
        video_seek_pending_ = false;  // clear before seeking (blocks re-entry)
        if (video_player_->playbackState() == QMediaPlayer::StoppedState)
            video_player_->pause();
        if (exporting) export_waiting_for_frame_ = true;
        video_player_->setPosition(seek_ms);
    }
}

void App::on_video_frame(const QVideoFrame& frame) {
    if (video_seek_pending_ && !shuffle_enabled_) return;
    // The player runs on past a trimmed end until the next position tick moves it;
    // hold the last wanted frame meanwhile.
    if (!shuffle_enabled_ && video_sync_end_ms_ > 0.0 && frame.startTime() >= 0 &&
        media_player_->playbackState() == QMediaPlayer::PlayingState &&
        double(frame.startTime()) / 1000.0 >= video_sync_end_ms_ - 1.0)
        return;
    QImage img = frame.toImage();
    if (img.isNull()) return;
    last_video_frame_ = img;

    if (media_mode_ == MediaMode::Video) {
        preview_widget_->set_image(img);
        if (media_shown_key_.startsWith("vid:"))
            update_model_depth(media_shown_key_.mid(4), true, double(frame.startTime()) / 1000.0);
    } else if (media_mode_ == MediaMode::Crossfade) {
        // Re-push stills so the video side updates. Must not seek from here: a
        // paused player answers every seek with a frame, which would never end.
        const bool playing = media_player_->playbackState() == QMediaPlayer::PlayingState;
        const float t = playing || analysis_.duration <= 0.f
            ? media_current_t()
            : std::clamp(media_display_s_ / analysis_.duration, 0.f, 1.f);
        const ActiveMedia m = media_timeline_->media_at(t);
        if (m.b >= 0) {
            apply_blend(m, playing ? playhead_ms() : double(media_display_s_) * 1000.0);
            show_crossfade(m);
        }
    }

    if (export_waiting_for_frame_) {
        export_waiting_for_frame_ = false;
        QTimer::singleShot(0, this, &App::export_do_grab);
    }
}

void App::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Space && !event->isAutoRepeat())
        toggle_playback();
    else
        QMainWindow::keyPressEvent(event);
}

void App::toggle_playback() {
    if (media_player_->playbackState() == QMediaPlayer::PlayingState) {
        media_player_->pause();
        video_player_->pause();
    } else {
        // Audio position ticks drive update_media_display(), which starts/seeks
        // the video for the active clip; no manual video transport needed here.
        media_player_->play();
    }
}

void App::export_video() {
    if (analysis_.empty()) {
        QMessageBox::warning(this, "Export", "Load an audio file before exporting.");
        return;
    }
    if (soundtrack_mode_ && (soundtrack_watcher_->isRunning() || edit_settle_timer_->isActive() ||
                             audio_resume_ms_)) {
        QMessageBox::information(this, "Export",
            "The soundtrack is still being updated. Try again in a moment.");
        return;
    }

    auto* res_model = qobject_cast<QStandardItemModel*>(export_resolution_combo_->model());
    QSize res = res_model->item(export_resolution_combo_->currentIndex())
                    ->data(Qt::UserRole).toSize();
    if (!res.isValid()) {
        QMessageBox::warning(this, "Export", "Select a valid resolution before exporting.");
        return;
    }
    const int fps     = export_fps_group_->checkedId();
    const int crf     = export_quality_group_->checkedId();
    const int audio_k = export_audio_group_->checkedId();

    QString output_path = export_path_override_;
    if (output_path.isEmpty())
        output_path = QFileDialog::getSaveFileName(
            this, "Export Video", QDir::homePath() + "/output.mp4",
            "Video Files (*.mp4)", nullptr, QFileDialog::DontUseNativeDialog);
    if (output_path.isEmpty()) return;
    if (!output_path.endsWith(".mp4", Qt::CaseInsensitive))
        output_path += ".mp4";

    export_was_playing_ = media_player_->playbackState() == QMediaPlayer::PlayingState;
    if (export_was_playing_) {
        media_player_->pause();
        video_player_->pause();
    }

    export_frame_        = 0;
    export_total_frames_ = static_cast<int>(analysis_.duration * fps);
    export_fps_          = fps;
    export_output_path_  = output_path;

    // Reseed shuffle so an export walks a fresh, reproducible random sequence
    // from t=0 (the per-frame tick advances it deterministically).
    shuffle_rng_       = 0x9e3779b9u;
    shuffle_shown_idx_ = -1;
    shuffle_prev_t_    = -1e9f;
    shuffle_prev_hot_ = false;
    shuffle_video_needs_seek_ = false;
    shuffle_energy_    = 0.f;
    shuffle_reset_playhead();

    preview_widget_->set_exporting(true, float(fps));
    preview_widget_->setFixedColorBufferSize(res);
    export_camera_ = preview_widget_->camera_3d();

    QString enc_error;
    export_encoder_ = VideoEncoder::create({
        output_path, audio_play_path_,
        res.width(), res.height(),
        fps, crf, audio_k
    }, enc_error);

    if (!export_encoder_) {
        QMessageBox::critical(this, "Export", "Failed to initialize encoder:\n" + enc_error);
        preview_widget_->set_exporting(false);
        preview_widget_->setFixedColorBufferSize(QSize());
        if (export_was_playing_)
            media_player_->play();
        return;
    }

    export_progress_ = new QProgressDialog("Exporting video…", "Cancel", 0, export_total_frames_, this);
    export_progress_->setWindowModality(Qt::WindowModal);
    export_progress_->setMinimumDuration(0);
    export_progress_->show();

    QTimer::singleShot(0, this, &App::export_tick);
}

void App::export_tick() {
    if (export_progress_->wasCanceled()) {
        export_cleanup();
        return;
    }

    if (export_frame_ >= export_total_frames_) {
        export_progress_->setLabelText("Finalizing…");
        export_progress_->setMaximum(0);

        QString err;
        bool ok = export_encoder_->finish(err);
        export_cleanup();

        if (ok)
            statusBar()->showMessage("Export complete: " + export_output_path_);
        else
            QMessageBox::warning(this, "Export", "Encoding error:\n" + err);
        return;
    }

    const float time_s = float(export_frame_) / float(export_fps_);
    const auto& frame  = analysis_.frames[analysis_.frame_for_time(time_s)];

    const float pos_t = time_s / analysis_.duration;
    for (auto& entry : automation_entries_) {
        if (entry.widget->isVisible() && entry.effect_checkbox->isChecked())
            effect_params_.*entry.field = entry.widget->value_at(pos_t);
    }
    for (auto& entry : auto_3d_entries_) {
        if (!entry.is_ptl && entry.auto_cb->isChecked())
            entry.apply(entry.widget->value_at(pos_t));
    }
    apply_particle_automation(pos_t);

    const int fade_frames = export_fps_ / 2;
    float fade = 1.0f;
    if (export_frame_ < fade_frames)
        fade = float(export_frame_) / float(fade_frames);
    else if (export_frame_ >= export_total_frames_ - fade_frames)
        fade = float(export_total_frames_ - export_frame_) / float(fade_frames);

    EffectParams faded = effect_params_;
    faded.zoom_intensity         *= fade;
    faded.wave_intensity         *= fade;
    faded.hue_shift_intensity    *= fade;
    faded.glitch_intensity       *= fade;
    faded.glow_intensity         *= fade;
    faded.displacement_intensity *= fade;
    faded.perlin_intensity       *= fade;
    // Show draws the masks over the picture to set them up: never in the video.
    faded.mask_view = 0.f;
    EvaluateAudio(analysis_, time_s, faded);
    faded.rings_phase          = spin_at(time_s, rings_spin_);
    faded.checker_phase        = spin_at(time_s, checker_spin_);
    faded.melt_phase           = spin_at(time_s, melt_spin_);
    faded.bleed_phase          = spin_at(time_s, bleed_spin_);
    faded.hypno_phase          = std::fmod(std::fmod(spin_at(time_s, hypno_spin_), 4.f) + 4.f, 4.f);
    set_mosh_timing(faded, time_s);
    set_effect_phases(faded, time_s);
    set_layer_state(faded, time_s);

    preview_widget_->set_song_time(double(export_frame_) / double(export_fps_), false);
    preview_widget_->set_frame_data(frame, faded, time_s);
    if (export_orbit_ != 0.f) {
        Camera3D cam    = export_camera_;
        cam.orientation = QQuaternion::fromAxisAndAngle(0.f, 1.f, 0.f, export_orbit_ * time_s)
                          * cam.orientation;
        preview_widget_->set_camera_3d(cam);
    }

    if (cinematic_enabled_ && analysis_.duration > 0.f) {
        const float t    = std::clamp(time_s / analysis_.duration, 0.f, 1.f);
        const float prog = cinematic_reversed_ ? 1.f - t : t;
        const float zoom = 1.f + cinematic_zoom_amount_ * prog;
        const float px   = (0.5f - cinematic_target_x_) * (zoom - 1.f) / zoom;
        const float py   = (0.5f - cinematic_target_y_) * (zoom - 1.f) / zoom;
        preview_widget_->set_cinematic(zoom, px, py);
    } else {
        preview_widget_->set_cinematic(1.f, 0.f, 0.f);
    }

    // Resolve which media clip(s) display at this time and configure the
    // preview (image / looped-video seek / crossfade). For a video clip this
    // sets export_waiting_for_frame_ and issues a seek; the grab then happens in
    // on_video_frame once the decoded frame arrives.
    update_media_display(time_s, /*exporting=*/true);
    if (export_waiting_for_frame_) {
        // The export only advances when on_video_frame() fires. If the decoded
        // frame never arrives (e.g. a seek to a position the clip already holds),
        // this fallback grabs whatever is shown so the export can't freeze. It is
        // scoped to THIS frame index: a stale fallback from an earlier frame (we
        // arm one per waiting frame and never cancel them) sees export_frame_ has
        // advanced and does nothing, so it can't trigger a spurious extra grab.
        const int wait_frame = export_frame_;
        // A source that is still being opened gets longer: the first frame of each
        // video in a sequence waits on that.
        auto fallback = [this, wait_frame](auto&& self, int tries) -> void {
            QTimer::singleShot(400, this, [this, wait_frame, self, tries]() {
                if (!export_waiting_for_frame_ || !export_encoder_ || export_frame_ != wait_frame)
                    return;
                if (video_seek_pending_ && tries > 0) {
                    self(self, tries - 1);
                    return;
                }
                export_waiting_for_frame_ = false;
                export_do_grab();
            });
        };
        fallback(fallback, 25);
        return;
    }

    export_do_grab();
}

void App::export_do_grab() {
    preview_widget_->begin_grab();
    const QImage img = preview_widget_->grabFramebuffer();
    preview_widget_->end_grab();

    if (!img.isNull()) {
        QString err;
        if (!export_encoder_->write_frame(img, err)) {
            export_cleanup();
            QMessageBox::warning(this, "Export", "Frame encode error:\n" + err);
            return;
        }
    }

    export_progress_->setValue(++export_frame_);
    // Small delay between frames to avoid saturating the GPU command queue.
    // Without this, the render loop can overwhelm the driver and freeze the
    // compositor on long exports at high resolution.
    QTimer::singleShot(2, this, &App::export_tick);
}

void App::export_when_ready(const QString& path, bool quit_after) {
    // Waits for the song analysis and any splat loads a project started.
    auto* poll = new QTimer(this);
    connect(poll, &QTimer::timeout, this, [this, poll, path, quit_after]() {
        if (analysis_watcher_->isRunning() || analysis_.empty() ||
            splat_watcher_->isRunning() || !splat_queue_.empty())
            return;
        poll->deleteLater();
        export_path_override_ = path;
        quit_after_export_    = quit_after;
        export_video();
        export_path_override_.clear();
        if (!export_encoder_ && quit_after_export_) QCoreApplication::exit(1);
    });
    poll->start(250);
}

void App::set_raster_shading() {
    shading_mode_ = ShadingMode::Raster;
    apply_shading();
}

void App::export_cleanup() {
    export_waiting_for_frame_ = false;
    if (export_orbit_ != 0.f) preview_widget_->set_camera_3d(export_camera_);
    if (quit_after_export_) QTimer::singleShot(0, qApp, &QCoreApplication::quit);
    preview_widget_->set_exporting(false);
    preview_widget_->setFixedColorBufferSize(QSize());

    if (export_was_playing_) {
        // Audio ticks restart the active video via update_media_display().
        media_player_->play();
    }

    export_encoder_.reset();
    sync_song_time(media_player_->position());

    export_progress_->close();
    export_progress_->deleteLater();
    export_progress_ = nullptr;
}

void App::save_project() {
    if (project_path_.isEmpty())
        save_project_as();
    else
        do_save_project(project_path_);
}

void App::save_project_as() {
    QString path = QFileDialog::getSaveFileName(this, "Save Project",
        QDir::homePath() + "/untitled.json",
        "Project Files (*.json)",
        nullptr, QFileDialog::DontUseNativeDialog);
    if (path.isEmpty()) return;
    if (!path.endsWith(".json", Qt::CaseInsensitive))
        path += ".json";
    do_save_project(path);
}

void App::open_project() {
    QString path = QFileDialog::getOpenFileName(this, "Open Project", {},
        "Project Files (*.json)",
        nullptr, QFileDialog::DontUseNativeDialog);
    if (!path.isEmpty())
        do_load_project(path);
}

void App::do_save_project(const QString& path) {
    auto points_to_json = [](const AutomationLaneWidget* lane) -> QJsonArray {
        QJsonArray arr;
        if (!lane) return arr;
        for (const auto& cp : lane->points()) {
            QJsonObject pt;
            pt["time"] = double(cp.t);
            pt["position"] = double(cp.v);
            arr.append(pt);
        }
        return arr;
    };

    QJsonObject root;
    root["version"] = 1;
    root["loop"] = loop_button_->isChecked();
    root["audio_path"] = audio_path_;
    root["audio"]      = audio_to_json();
    root["clip_soundtrack"] = soundtrack_mode_;
    root["timeline_ms"] = soundtrack_mode_ ? soundtrack_ms_ : analysis_.duration * 1000.0;
    root["image_path"] = image_path_;
    root["video_path"] = video_path_;
    root["warp_scale"] = warp_scale_slider_->value();
    root["export"] = QJsonObject{
        {"resolution",    export_resolution_combo_->currentIndex()},
        {"fps",           export_fps_group_->checkedId()},
        {"crf",           export_quality_group_->checkedId()},
        {"audio_kbps",    export_audio_group_->checkedId()},
    };

    // Media library (staging box) + placed timeline clips.
    QJsonArray media_library;
    for (int i = 0; i < media_library_count(); ++i) {
        QListWidgetItem* it = media_browser_->item(i);
        const QString p = it->data(Qt::UserRole).toString();
        const QVector3D pz = media_pz(p);
        QJsonObject a;
        a["path"]     = p;
        a["is_video"] = it->data(Qt::UserRole + 1).toBool();
        a["pan_x"]    = double(pz.x());
        a["pan_y"]    = double(pz.y());
        a["zoom"]     = double(pz.z());
        const ClipSettings cs = clip_settings(p);
        a["trim_ms"]     = double(cs.trim_ms);
        a["trim_end_ms"] = double(cs.trim_end_ms);
        a["fade_in_ms"]  = double(cs.fade_in_ms);
        a["fade_out_ms"] = double(cs.fade_out_ms);
        a["use_audio"]   = cs.use_audio;
        media_library.append(a);
    }
    root["media_library"] = media_library;

    QJsonArray media_clips;
    if (media_timeline_) {
        for (const auto& c : media_timeline_->clips()) {
            QJsonObject o;
            o["path"]       = c.path;
            o["is_video"]   = c.is_video;
            o["start_t"]    = double(c.start_t);
            o["duration_t"] = double(c.duration_t);
            media_clips.append(o);
        }
    }
    root["media_clips"] = media_clips;

    // Shuffle mode + its two automatable sliders.
    {
        QJsonObject shuf;
        shuf["enabled"]          = shuffle_enabled_;
        shuf["random"]           = shuffle_random_;
        shuf["sensitivity"]      = shuffle_sens_slider_ ? shuffle_sens_slider_->value() : 50;
        shuf["min_time"]         = shuffle_min_slider_ ? shuffle_min_slider_->value() : 50;
        shuf["sensitivity_auto"] = shuffle_sens_auto_cb_ && shuffle_sens_auto_cb_->isChecked();
        shuf["sensitivity_points"] = points_to_json(shuffle_sens_lane_);
        shuf["min_time_auto"]    = shuffle_min_auto_cb_ && shuffle_min_auto_cb_->isChecked();
        shuf["min_time_points"]  = points_to_json(shuffle_min_lane_);
        shuf["start_offset"]     = shuffle_off_slider_ ? shuffle_off_slider_->value() : 100;
        shuf["start_offset_auto"] = shuffle_off_auto_cb_ && shuffle_off_auto_cb_->isChecked();
        shuf["start_offset_points"] = points_to_json(shuffle_off_lane_);
        static const char* const kRowKeys[kShufRowCount] =
            {"speed_rand", "speed_energy", "glitch", "glitch_len", "glitch_energy"};
        for (int i = 0; i < kShufRowCount; ++i) {
            const auto& r = shuffle_rows_[i];
            const QString k = kRowKeys[i];
            shuf[k]             = r.slider ? r.slider->value() : 0;
            shuf[k + "_auto"]   = r.auto_cb && r.auto_cb->isChecked();
            shuf[k + "_points"] = points_to_json(r.lane);
        }
        root["shuffle"] = shuf;
    }

    QJsonArray warp;
    for (int fx : warp_list_->order()) warp.append(fx);
    root["warp_order"] = warp;

    QJsonArray color;
    for (int fx : color_list_->order()) color.append(fx);
    root["color_order"] = color;

    QJsonObject cin;
    cin["enabled"] = cinematic_checkbox_->isChecked();
    cin["reversed"] = cinematic_reverse_checkbox_->isChecked();
    cin["target_x"] = double(cinematic_target_x_);
    cin["target_y"] = double(cinematic_target_y_);
    cin["zoom"] = cinematic_zoom_slider_->value();
    root["cinematic"] = cin;

    QJsonArray effects;
    for (int i = 0; i < FX_COUNT; i++) {
        const auto& ew = effect_widgets_[i];
        if (!ew.enabled_cb) continue;

        QJsonObject fx;
        fx["index"] = i;
        fx["enabled"] = ew.enabled_cb->isChecked();
        fx["intensity"] = ew.intensity_slider ? ew.intensity_slider->value() : 0;
        fx["intensity_auto"] = ew.intensity_auto_cb && ew.intensity_auto_cb->isChecked();
        fx["intensity_points"] = points_to_json(ew.intensity_lane);

        if (ew.feedback_slider) {
            fx["feedback"] = ew.feedback_slider->value();
            fx["feedback_auto"] = ew.feedback_auto_cb && ew.feedback_auto_cb->isChecked();
            fx["feedback_points"] = points_to_json(ew.feedback_lane);
        }

        if (ew.scale_slider) {
            fx["scale"] = ew.scale_slider->value();
            fx["scale_auto"] = ew.scale_auto_cb && ew.scale_auto_cb->isChecked();
            fx["scale_points"] = points_to_json(ew.scale_lane);
        }

        if (i == FX_JULIA && julia_cx_slider_ && julia_cy_slider_) {
            fx["julia_cx"] = julia_cx_slider_->value();
            fx["julia_cy"] = julia_cy_slider_->value();
        }

        comp_to_json(i, fx);
        effects.append(fx);
    }
    root["effects"] = effects;

    // Particle effects + their automation.
    QJsonArray particles;
    for (int i = 0; i < int(particle_effects_.size()); ++i) {
        const auto& pp = particle_effects_[i];
        QJsonObject po;
        po["mode"] = pp.mode;                 po["enabled"] = pp.enabled;
        po["spawn_rate"] = pp.spawn_rate;     po["speed_min"] = pp.speed_min;
        po["speed_max"] = pp.speed_max;       po["lifetime_min"] = pp.lifetime_min;
        po["lifetime_max"] = pp.lifetime_max; po["size_min"] = pp.size_min;
        po["size_max"] = pp.size_max;         po["spread"] = pp.spread;
        po["field_strength"] = pp.field_strength; po["lorenz_scale"] = pp.lorenz_scale;
        po["noise_freq"] = pp.noise_freq;     po["audio_react"] = pp.audio_react;
        {
            QJsonArray picks;
            for (const AudioPick& a : pp.audio) picks.append(PickToJson(a));
            po["audio"] = picks;
        }
        po["stretch"] = pp.stretch;
        po["pos_x"] = pp.pos_x; po["pos_y"] = pp.pos_y; po["pos_z"] = pp.pos_z;
        po["pitch"] = pp.pitch; po["yaw"] = pp.yaw;     po["roll"] = pp.roll;
        QJsonArray ca, cb;
        for (int k = 0; k < 4; ++k) { ca.append(pp.color_a[k]); cb.append(pp.color_b[k]); }
        po["color_a"] = ca; po["color_b"] = cb;

        if (i < int(particle_automation_.size())) {
            const auto& pa = particle_automation_[i];
            QJsonObject scalarObj, colorObj;
            for (const auto& [key, val] : pa.scalar) {
                QJsonArray pts;
                for (const auto& cp : val.second) {
                    QJsonObject p; p["t"] = double(cp.t); p["v"] = double(cp.v);
                    pts.append(p);
                }
                QJsonObject e; e["enabled"] = val.first; e["points"] = pts;
                scalarObj[key] = e;
            }
            for (const auto& [key, val] : pa.color) {
                QJsonArray keys;
                for (const auto& kf : val.second) {
                    QJsonObject p; p["t"] = double(kf.t);
                    p["color"] = kf.color.name(QColor::HexArgb);
                    keys.append(p);
                }
                QJsonObject e; e["enabled"] = val.first; e["keys"] = keys;
                colorObj[key] = e;
            }
            QJsonObject autObj; autObj["scalar"] = scalarObj; autObj["color"] = colorObj;
            po["automation"] = autObj;
        }
        particles.append(po);
    }
    root["particles"] = particles;

    // Gaussian splat scenes, in list order, and the 3D camera that frames them.
    {
        QJsonArray splats;
        for (int i = 0; i < asset_browser_->count(); ++i) {
            auto* it = asset_browser_->item(i);
            if (it->data(Qt::UserRole).toInt() != kAssetSplat) continue;
            auto a = splat_assets_.find(it->data(Qt::UserRole + 3).toInt());
            if (a == splat_assets_.end()) continue;
            const Transform3D& t = a->second.transform;
            const SplatEffectParams& fx = a->second.fx;
            splats.append(QJsonObject{
                {"path",      a->second.path},
                {"visible",   a->second.visible},
                {"transform", QJsonObject{
                    {"position", QJsonArray{t.position.x(), t.position.y(), t.position.z()}},
                    {"pitch", t.pitch}, {"yaw", t.yaw}, {"roll", t.roll}, {"scale", t.scale}}},
                {"music", QJsonObject{
                    {"scale_pulse", fx.scale_pulse}, {"opacity", fx.opacity},
                    {"opacity_react", fx.opacity_react}, {"breathing", fx.breathing},
                    {"scatter", fx.scatter}, {"color_shift", fx.color_shift}}},
            });
        }
        root["splats"] = splats;
        const Camera3D& cam = preview_widget_->camera_3d();
        const QQuaternion& q = cam.orientation;
        root["scene_3d"] = scene_to_json();
        root["camera_3d"] = QJsonObject{
            {"target", QJsonArray{cam.target.x(), cam.target.y(), cam.target.z()}},
            {"distance", cam.distance},
            {"orientation", QJsonArray{q.scalar(), q.x(), q.y(), q.z()}},
        };
    }

    {   // Voronoi extra controls (intensity/feedback ride the effects array above)
        QJsonObject vor;
        vor["density"] = voronoi_density_slider_ ? voronoi_density_slider_->value() : 40;
        vor["mode"]    = voronoi_mode_combo_ ? voronoi_mode_combo_->currentIndex() : 0;
        vor["edge"]    = voronoi_edge_slider_ ? voronoi_edge_slider_->value() : 0;
        vor["motion"]  = voronoi_motion_slider_ ? voronoi_motion_slider_->value() : 50;
        root["voronoi"] = vor;
    }

    {   // Greyscale extra control (intensity/feedback ride the effects array above)
        QJsonObject grey;
        grey["contrast"] = greyscale_contrast_slider_ ? greyscale_contrast_slider_->value() : 100;
        root["greyscale"] = grey;
    }
    {   // Automatable extras of Bad TV / Hypnosis / Hypno Rings.
        std::map<QString, QJsonObject> groups;
        for (const auto& x : fx_extras_) {
            QJsonObject& g = groups[x.group];
            g[x.key]             = x.slider->value();
            g[x.key + "_auto"]   = x.auto_cb->isChecked();
            g[x.key + "_points"] = points_to_json(x.lane);
        }
        for (const auto& [name, g] : groups) root[name] = g;
    }
    {
        auto rgb = [](const float* c) { return QJsonArray{c[0], c[1], c[2]}; };
        root["stained_glass_setup"] = QJsonObject{
            {"enabled",     glass_setup_.enabled},
            {"light_type",  glass_setup_.light_type},
            {"detail",      glass_setup_.detail},
            {"light_color", rgb(glass_setup_.light_color)},
            {"smoke_color", rgb(glass_setup_.smoke_color)},
        };
        root["amp_shake_setup"] = QJsonObject{{"enabled", shake_enabled_cb_->isChecked()}};
        root["watercolor_setup"] = QJsonObject{{"enabled", watercolor_enabled_cb_->isChecked()}};
        root["datamosh_setup"] = QJsonObject{
            {"enabled", datamosh_enabled_cb_->isChecked()},
            {"style",           mosh_mode_combo_->currentIndex()},
            {"return",          mosh_return_combo_->currentIndex()},
            {"between_clips",   mosh_cuts_cb_->isChecked()},
            {"duration_unit",   mosh_length_combo_->currentIndex()},
            {"end_on_downbeat", mosh_bar_cb_->isChecked()},
        };
        root["pixel_sort_setup"] = QJsonObject{
            {"enabled", pixel_sort_enabled_cb_->isChecked()},
            {"along",   sort_dir_combo_->currentIndex()},
            {"key",     sort_key_combo_->currentIndex()},
            {"order",   sort_order_combo_->currentIndex()},
        };
        root["slit_scan_setup"] = QJsonObject{
            {"enabled", slit_scan_enabled_cb_->isChecked()},
            {"mode",    scan_mode_combo_->currentIndex()},
            {"order",   scan_order_combo_->currentIndex()},
        };
        root["strip_offset_setup"] = QJsonObject{{"strips", slice_dir_combo_->currentIndex()}};
        const float* fc = effect_params_.fog_color;
        root["depth_fog_setup"] = QJsonObject{
            {"depth", fog_source_combo_->currentIndex()},
            {"color", QJsonArray{fc[0], fc[1], fc[2]}},
        };
        root["depth_parallax_setup"] = QJsonObject{
            {"depth",  par_source_combo_->currentIndex()},
            {"motion", par_motion_combo_->currentIndex()},
            {"edges",  par_edges_combo_->currentIndex()},
        };
        root["depth_of_field_setup"] = QJsonObject{
            {"enabled", dof_enabled_cb_->isChecked()},
            {"depth",   dof_source_combo_->currentIndex()},
        };
        // The stage effects' and the 3D scene's Mask / Blend rows, in their own setups.
        for (int i = 0; i < kStageCount; ++i) {
            QJsonObject o = root[kStageSetupKeys[i]].toObject();
            comp_to_json(kMaxEffectOrder + i, o);
            root[kStageSetupKeys[i]] = o;
        }
        QJsonObject scene_comp;
        comp_to_json(kCompScene, scene_comp);
        root["scene_composite_setup"] = scene_comp;
        QJsonArray shapes;
        for (QComboBox* c : mask_shape_combo_) shapes.append(c->currentIndex());
        root["masks_setup"] = QJsonObject{
            {"open",   masks_cb_->isChecked()},
            {"shapes", shapes},
            {"view",   mask_view_combo_->currentIndex()},
        };
        root["gradient_map_setup"] = QJsonObject{
            {"preset", grad_preset_combo_->currentIndex()},
            {"stops",  grad_stops_edit_->text()},
            {"source", grad_source_combo_->currentIndex()},
        };
        root["lut_setup"]       = lut_to_json();
        root["mask_glow_setup"] = QJsonObject{{"mask", glow_mask_combo_->currentIndex()}};
        QJsonArray layers;
        for (int i = 0; i < kOverlayLayers; ++i) {
            QJsonArray clips;
            for (const MediaClip& c : layer_lane_[i]->clips())
                clips.append(QJsonObject{{"path", c.path}, {"is_video", c.is_video},
                                         {"start_t", double(c.start_t)},
                                         {"duration_t", double(c.duration_t)}});
            layers.append(QJsonObject{
                {"enabled", layer_cb_[i]->isChecked()},
                {"place",   layer_place_combo_[i]->currentIndex()},
                {"fit",     layer_fit_combo_[i]->currentIndex()},
                {"blend",   layer_blend_combo_[i]->currentIndex()},
                {"mask",    layer_mask_combo_[i]->currentIndex()},
                {"mask_invert", layer_invert_cb_[i]->isChecked()},
                {"clips",   clips},
            });
        }
        root["layers_setup"] = QJsonObject{{"open", layers_cb_->isChecked()}, {"layers", layers}};
        root["model_depth_setup"] = QJsonObject{
            {"rate",       depth_settings_.rate},
            {"short_side", depth_settings_.short_side},
            {"smoothing",  double(depth_settings_.smoothing)},
            {"gpu",        depth_settings_.allow_gpu},
        };
        root["hud_setup"] = QJsonObject{
            {"enabled",  hud_cb_->isChecked()},
            {"source",   QString(kHudSourceKeys[hud_source_combo_->currentIndex()])},
            {"seed",     hud_seed_spin_->value()},
            {"text",     hud_text_edit_->toPlainText()},
            {"file",     hud_setup_.file_path},
            {"marks",    hud_marks_cb_->isChecked()},
            {"frame",    hud_frame_cb_->isChecked()},
            {"lines",    hud_lines_cb_->isChecked()},
            {"readouts", hud_readouts_cb_->isChecked()},
        };
    }

    QJsonDocument doc(root);
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        QMessageBox::warning(this, "Save", "Could not write to:\n" + path);
        return;
    }
    file.write(doc.toJson(QJsonDocument::Indented));
    project_path_ = path;
    setWindowTitle("kaos::reactor - " + QFileInfo(path).baseName());
    statusBar()->showMessage("Saved: " + path);
}

void App::do_load_project(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        QMessageBox::warning(this, "Open", "Could not read:\n" + path);
        return;
    }

    QJsonParseError err;
    auto doc = QJsonDocument::fromJson(file.readAll(), &err);
    if (doc.isNull()) {
        QMessageBox::warning(this, "Open", "Invalid JSON:\n" + err.errorString());
        return;
    }

    auto root = doc.object();

    leave_soundtrack_mode();  // not while the old project's clips are replaced

    for (int i = 0; i < FX_COUNT; i++) {
        auto& ew = effect_widgets_[i];
        if (!ew.enabled_cb) continue;
        if (ew.enabled_cb->isChecked()) ew.enabled_cb->setChecked(false);
        if (ew.intensity_auto_cb) ew.intensity_auto_cb->setChecked(false);
        if (ew.feedback_auto_cb) ew.feedback_auto_cb->setChecked(false);
        if (ew.scale_auto_cb) ew.scale_auto_cb->setChecked(false);
        if (ew.intensity_lane) ew.intensity_lane->set_points({});
        if (ew.feedback_lane) ew.feedback_lane->set_points({});
        if (ew.scale_lane) ew.scale_lane->set_points({});
        if (ew.intensity_slider) ew.intensity_slider->setValue(50);
        if (ew.feedback_slider) ew.feedback_slider->setValue(0);
        if (ew.scale_slider) ew.scale_slider->setValue(50);
    }
    for (int row = 0; row < kCompRows; ++row) comp_from_json(row, {});

    // Voronoi extra controls default; overridden below if the project stores them.
    if (voronoi_density_slider_) voronoi_density_slider_->setValue(40);
    if (voronoi_edge_slider_)    voronoi_edge_slider_->setValue(0);
    if (voronoi_motion_slider_)  voronoi_motion_slider_->setValue(50);
    if (voronoi_mode_combo_)     voronoi_mode_combo_->setCurrentIndex(0);
    if (greyscale_contrast_slider_) greyscale_contrast_slider_->setValue(100);
    for (auto& x : fx_extras_) {
        x.auto_cb->setChecked(false);
        x.lane->set_points({});
        x.slider->setValue(x.def);
    }
    // Band settings and audio inputs before the audio is analysed (defaults when missing).
    audio_from_json(root["audio"].toObject());

    // Reset media state before reloading.
    if (media_browser_) media_browser_->clear();
    media_image_cache_.clear();
    video_first_frame_.clear();
    video_duration_cache_.clear();
    media_pan_zoom_.clear();
    media_settings_.clear();
    pan_zoom_edit_path_.clear();
    update_clip_settings();
    if (media_timeline_) media_timeline_->clear();
    video_player_->stop();
    active_video_path_.clear();
    has_video_ = false;
    image_path_.clear();
    video_path_.clear();
    last_video_frame_ = QImage{};

    // Reset shuffle to defaults before restoring.
    if (shuffle_enabled_cb_) shuffle_enabled_cb_->setChecked(false);
    if (shuffle_random_cb_) shuffle_random_cb_->setChecked(true);
    if (shuffle_sens_auto_cb_) shuffle_sens_auto_cb_->setChecked(false);
    if (shuffle_min_auto_cb_) shuffle_min_auto_cb_->setChecked(false);
    if (shuffle_off_auto_cb_) shuffle_off_auto_cb_->setChecked(false);
    if (shuffle_sens_lane_) shuffle_sens_lane_->set_points({});
    if (shuffle_min_lane_) shuffle_min_lane_->set_points({});
    if (shuffle_off_lane_) shuffle_off_lane_->set_points({});
    if (shuffle_sens_slider_) shuffle_sens_slider_->setValue(50);
    if (shuffle_min_slider_) shuffle_min_slider_->setValue(50);
    if (shuffle_off_slider_) shuffle_off_slider_->setValue(100);
    for (auto& r : shuffle_rows_) {
        if (r.auto_cb) r.auto_cb->setChecked(false);
        if (r.lane)    r.lane->set_points({});
        if (r.slider)  r.slider->setValue(0);
    }
    if (shuffle_rows_[kShufGlitchLen].slider) shuffle_rows_[kShufGlitchLen].slider->setValue(30);
    shuffle_shown_idx_ = -1;
    shuffle_prev_t_    = -1e9f;

    if (root.contains("media_library")) {
        // Trim was briefly stored per timeline clip; the first one wins.
        for (const auto& v : root["media_clips"].toArray()) {
            const auto o = v.toObject();
            if (o["trim_ms"].toDouble() > 0.0)
                media_settings_.try_emplace(
                    o["path"].toString(), ClipSettings{.trim_ms = float(o["trim_ms"].toDouble())});
        }
        if (root["audio_follows_clip"].toBool())  // earlier, single-clip form
            media_settings_[root["audio_path"].toString()].use_audio = true;
        for (const auto& v : root["media_library"].toArray()) {
            auto o = v.toObject();
            const QString p = o["path"].toString();
            if (o.contains("zoom"))
                media_pan_zoom_[p] = QVector3D(float(o["pan_x"].toDouble()),
                                               float(o["pan_y"].toDouble()),
                                               float(o["zoom"].toDouble(1.0)));
            if (o.contains("trim_ms")) {
                ClipSettings& cs = media_settings_[p];
                cs.trim_ms     = std::max(0.f, float(o["trim_ms"].toDouble()));
                cs.trim_end_ms = std::max(0.f, float(o["trim_end_ms"].toDouble()));
                cs.fade_in_ms  = std::max(0.f, float(o["fade_in_ms"].toDouble()));
                cs.fade_out_ms = std::max(0.f, float(o["fade_out_ms"].toDouble()));
                cs.use_audio   = cs.use_audio || o["use_audio"].toBool();
            }
            add_media_asset(p, o["is_video"].toBool());
        }
        // Saved clip placement overrides the auto-full-span clip added above.
        if (root.contains("media_clips") && media_timeline_) {
            std::vector<MediaClip> clips;
            for (const auto& v : root["media_clips"].toArray()) {
                auto o = v.toObject();
                MediaClip c  = make_clip(o["path"].toString(), o["is_video"].toBool());
                c.start_t    = float(o["start_t"].toDouble());
                c.duration_t = float(o["duration_t"].toDouble(1.0));
                clips.push_back(std::move(c));
            }
            media_timeline_->set_clips(std::move(clips));
        }
    } else {
        // Back-compat: pre-timeline single-asset projects.
        const QString image = root["image_path"].toString();
        const QString video = root["video_path"].toString();
        if (!video.isEmpty())      load_video(video);
        else if (!image.isEmpty()) load_image(image);
    }

    const QString audio = root["audio_path"].toString();
    const bool legacy_follow = root["audio_follows_clip"].toBool();
    if (root["clip_soundtrack"].toBool() || legacy_follow) {
        audio_path_ = legacy_follow ? QString() : audio;
        const double ms = root["timeline_ms"].toDouble();
        enter_soundtrack_mode(ms);
        soundtrack_initial_ = ms <= 0.0;
        refresh_soundtrack();
    } else if (!audio.isEmpty()) {
        load_audio(audio);
    }

    warp_scale_slider_->setValue(root["warp_scale"].toInt(100));

    auto json_to_points = [](const QJsonArray& arr) -> std::vector<ControlPoint> {
        std::vector<ControlPoint> pts;
        for (const auto& v : arr) {
            auto pt = v.toObject();
            pts.push_back({float(pt["time"].toDouble()), float(pt["position"].toDouble())});
        }
        return pts;
    };

    if (root.contains("voronoi")) {
        auto vor = root["voronoi"].toObject();
        if (voronoi_density_slider_) voronoi_density_slider_->setValue(vor["density"].toInt(40));
        if (voronoi_edge_slider_)    voronoi_edge_slider_->setValue(vor["edge"].toInt(0));
        if (voronoi_motion_slider_)  voronoi_motion_slider_->setValue(vor["motion"].toInt(50));
        if (voronoi_mode_combo_)     voronoi_mode_combo_->setCurrentIndex(vor["mode"].toInt(0));
    }

    if (root.contains("greyscale")) {
        auto grey = root["greyscale"].toObject();
        if (greyscale_contrast_slider_) greyscale_contrast_slider_->setValue(grey["contrast"].toInt(100));
    }
    for (auto& x : fx_extras_) {
        if (!root.contains(x.group)) continue;
        const QJsonObject g = root[x.group].toObject();
        x.slider->setValue(g[x.key].toInt(x.def));
        x.lane->set_points(json_to_points(g[x.key + "_points"].toArray()));
        x.auto_cb->setChecked(g[x.key + "_auto"].toBool());
    }
    {   // Missing keys (older projects) fall back to the defaults, i.e. off.
        const QJsonObject g = root["stained_glass_setup"].toObject();
        const StainedGlassSetup def;
        auto rgb = [&](const char* key, const float* fallback, float* out) {
            const QJsonArray a = g[key].toArray();
            for (int i = 0; i < 3; ++i)
                out[i] = float(a.size() == 3 ? a[i].toDouble() : double(fallback[i]));
        };
        rgb("light_color", def.light_color, glass_setup_.light_color);
        rgb("smoke_color", def.smoke_color, glass_setup_.smoke_color);
        glass_type_combo_->setCurrentIndex(g["light_type"].toInt(def.light_type));
        glass_detail_combo_->setCurrentIndex(g["detail"].toInt(def.detail));
        glass_enabled_cb_->setChecked(g["enabled"].toBool(def.enabled));
        glass_sync_colors_();
        shake_enabled_cb_->setChecked(root["amp_shake_setup"].toObject()["enabled"].toBool());
        watercolor_enabled_cb_->setChecked(root["watercolor_setup"].toObject()["enabled"].toBool());
        const QJsonObject mosh = root["datamosh_setup"].toObject();
        mosh_mode_combo_->setCurrentIndex(mosh["style"].toInt(0));
        mosh_return_combo_->setCurrentIndex(mosh["return"].toInt(0));
        mosh_cuts_cb_->setChecked(mosh["between_clips"].toBool(true));
        mosh_length_combo_->setCurrentIndex(mosh["duration_unit"].toInt(1));
        mosh_bar_cb_->setChecked(mosh["end_on_downbeat"].toBool(true));
        datamosh_enabled_cb_->setChecked(mosh["enabled"].toBool());
        const QJsonObject sort = root["pixel_sort_setup"].toObject();
        sort_dir_combo_->setCurrentIndex(sort["along"].toInt(0));
        sort_key_combo_->setCurrentIndex(sort["key"].toInt(0));
        sort_order_combo_->setCurrentIndex(sort["order"].toInt(0));
        pixel_sort_enabled_cb_->setChecked(sort["enabled"].toBool());
        const QJsonObject scan = root["slit_scan_setup"].toObject();
        scan_mode_combo_->setCurrentIndex(scan["mode"].toInt(0));
        scan_order_combo_->setCurrentIndex(scan["order"].toInt(0));
        slit_scan_enabled_cb_->setChecked(scan["enabled"].toBool());
        slice_dir_combo_->setCurrentIndex(root["strip_offset_setup"].toObject()["strips"].toInt(0));
        const QJsonObject fog = root["depth_fog_setup"].toObject();
        fog_source_combo_->setCurrentIndex(fog["depth"].toInt(0));
        const QJsonArray fc = fog["color"].toArray();
        const EffectParams fog_def;
        set_fog_color(fc.size() == 3 ? QColor::fromRgbF(float(fc[0].toDouble()), float(fc[1].toDouble()),
                                                        float(fc[2].toDouble()))
                                     : QColor::fromRgbF(fog_def.fog_color[0], fog_def.fog_color[1],
                                                        fog_def.fog_color[2]));
        const QJsonObject par = root["depth_parallax_setup"].toObject();
        par_source_combo_->setCurrentIndex(par["depth"].toInt(0));
        par_motion_combo_->setCurrentIndex(par["motion"].toInt(0));
        par_edges_combo_->setCurrentIndex(par["edges"].toInt(1));
        const QJsonObject dof = root["depth_of_field_setup"].toObject();
        dof_source_combo_->setCurrentIndex(dof["depth"].toInt(0));
        dof_enabled_cb_->setChecked(dof["enabled"].toBool());
        for (int i = 0; i < kStageCount; ++i)
            comp_from_json(kMaxEffectOrder + i, root[kStageSetupKeys[i]].toObject());
        comp_from_json(kCompScene, root["scene_composite_setup"].toObject());
        const QJsonObject masks = root["masks_setup"].toObject();
        const QJsonArray  shapes = masks["shapes"].toArray();
        for (int m = 0; m < kMaskCount; ++m)
            mask_shape_combo_[m]->setCurrentIndex(m < shapes.size() ? shapes[m].toInt() : 0);
        mask_view_combo_->setCurrentIndex(masks["view"].toInt(0));
        masks_cb_->setChecked(masks["open"].toBool(false));
        const QJsonObject grad = root["gradient_map_setup"].toObject();
        grad_preset_combo_->setCurrentIndex(grad["preset"].toInt(0));
        grad_stops_edit_->setText(grad["stops"].toString(GradientPresetStops(0)));
        grad_source_combo_->setCurrentIndex(grad["source"].toInt(0));
        glow_mask_combo_->setCurrentIndex(root["mask_glow_setup"].toObject()["mask"].toInt(0));
        lut_from_json(root["lut_setup"].toObject());
        const QJsonObject layers_setup = root["layers_setup"].toObject();
        const QJsonArray  layers       = layers_setup["layers"].toArray();
        for (int i = 0; i < kOverlayLayers; ++i) {
            const QJsonObject l = i < layers.size() ? layers[i].toObject() : QJsonObject{};
            std::vector<MediaClip> clips;
            for (const auto& v : l["clips"].toArray()) {
                const QJsonObject o = v.toObject();
                MediaClip c  = make_clip(o["path"].toString(), o["is_video"].toBool());
                c.start_t    = float(o["start_t"].toDouble());
                c.duration_t = float(o["duration_t"].toDouble(0.1));
                clips.push_back(std::move(c));
            }
            layer_lane_[i]->set_clips(std::move(clips));
            layer_place_combo_[i]->setCurrentIndex(l["place"].toInt(0));
            layer_fit_combo_[i]->setCurrentIndex(l["fit"].toInt(0));
            layer_blend_combo_[i]->setCurrentIndex(l["blend"].toInt(0));
            layer_mask_combo_[i]->setCurrentIndex(l["mask"].toInt(0));
            layer_invert_cb_[i]->setChecked(l["mask_invert"].toBool(false));
            layer_cb_[i]->setChecked(l["enabled"].toBool(false));
        }
        layers_cb_->setChecked(layers_setup["open"].toBool(false));
        const QJsonObject depth = root["model_depth_setup"].toObject();
        depth_settings_ = DepthSettings{};
        depth_settings_.rate       = depth["rate"].toInt(depth_settings_.rate);
        depth_settings_.short_side = depth["short_side"].toInt(depth_settings_.short_side);
        depth_settings_.smoothing  = float(depth["smoothing"].toDouble(depth_settings_.smoothing));
        depth_settings_.allow_gpu  = depth["gpu"].toBool(depth_settings_.allow_gpu);
        depth_shown_.clear();
        const QJsonObject hud = root["hud_setup"].toObject();
        hud_text_edit_->setPlainText(hud["text"].toString(DefaultHudText()));
        hud_setup_.file_path.clear();
        hud_setup_.file_text.clear();
        ++hud_setup_.file_revision;
        hud_file_label_->setText("No file");
        hud_file_label_->setToolTip({});
        const QString hud_file = hud["file"].toString();
        if (!hud_file.isEmpty() && !load_hud_text_file(hud_file)) {
            hud_setup_.file_path = hud_file;   // kept, so saving does not lose it
            hud_file_label_->setText("Missing: " + QFileInfo(hud_file).fileName());
            hud_file_label_->setToolTip(hud_file);
        }
        const QString hud_source = hud["source"].toString(kHudSourceKeys[kHudSourceText]);
        int source_index = kHudSourceText;
        for (int i = 0; i < kHudSourceCount; ++i)
            if (hud_source == QLatin1String(kHudSourceKeys[i])) source_index = i;
        hud_source_combo_->setCurrentIndex(source_index);
        hud_seed_spin_->setValue(hud["seed"].toInt(1));
        hud_marks_cb_->setChecked(hud["marks"].toBool(true));
        hud_frame_cb_->setChecked(hud["frame"].toBool(true));
        hud_lines_cb_->setChecked(hud["lines"].toBool(true));
        hud_readouts_cb_->setChecked(hud["readouts"].toBool(true));
        hud_cb_->setChecked(hud["enabled"].toBool(false));
        ++hud_setup_.revision;   // the file may have changed without any control changing
        preview_widget_->set_hud(hud_setup_);
    }

    if (root.contains("shuffle")) {
        auto shuf = root["shuffle"].toObject();
        if (shuffle_random_cb_) shuffle_random_cb_->setChecked(shuf["random"].toBool(true));
        if (shuffle_sens_slider_) shuffle_sens_slider_->setValue(shuf["sensitivity"].toInt(50));
        if (shuffle_min_slider_)  shuffle_min_slider_->setValue(shuf["min_time"].toInt(50));
        if (shuffle_sens_lane_)
            shuffle_sens_lane_->set_points(json_to_points(shuf["sensitivity_points"].toArray()));
        if (shuffle_min_lane_)
            shuffle_min_lane_->set_points(json_to_points(shuf["min_time_points"].toArray()));
        if (shuffle_off_slider_)
            shuffle_off_slider_->setValue(shuf["start_offset"].toInt(100));
        if (shuffle_off_lane_)
            shuffle_off_lane_->set_points(json_to_points(shuf["start_offset_points"].toArray()));
        if (shuffle_sens_auto_cb_)
            shuffle_sens_auto_cb_->setChecked(shuf["sensitivity_auto"].toBool());
        if (shuffle_min_auto_cb_)
            shuffle_min_auto_cb_->setChecked(shuf["min_time_auto"].toBool());
        if (shuffle_off_auto_cb_)
            shuffle_off_auto_cb_->setChecked(shuf["start_offset_auto"].toBool());
        static const char* const kRowKeys[kShufRowCount] =
            {"speed_rand", "speed_energy", "glitch", "glitch_len", "glitch_energy"};
        for (int i = 0; i < kShufRowCount; ++i) {
            const auto& r = shuffle_rows_[i];
            const QString k = kRowKeys[i];
            if (r.slider)  r.slider->setValue(shuf[k].toInt(i == kShufGlitchLen ? 30 : 0));
            if (r.lane)    r.lane->set_points(json_to_points(shuf[k + "_points"].toArray()));
            if (r.auto_cb) r.auto_cb->setChecked(shuf[k + "_auto"].toBool());
        }
        if (shuffle_enabled_cb_) shuffle_enabled_cb_->setChecked(shuf["enabled"].toBool());
    }

    auto effects_arr = root["effects"].toArray();
    for (const auto& val : effects_arr) {
        auto fx = val.toObject();
        int idx = fx["index"].toInt(-1);
        if (idx < 0 || idx >= FX_COUNT) continue;
        auto& ew = effect_widgets_[idx];
        if (!ew.enabled_cb) continue;

        if (ew.intensity_lane && fx.contains("intensity_points"))
            ew.intensity_lane->set_points(json_to_points(fx["intensity_points"].toArray()));
        if (ew.feedback_lane && fx.contains("feedback_points"))
            ew.feedback_lane->set_points(json_to_points(fx["feedback_points"].toArray()));
        if (ew.scale_lane && fx.contains("scale_points"))
            ew.scale_lane->set_points(json_to_points(fx["scale_points"].toArray()));

        if (ew.intensity_slider && fx.contains("intensity"))
            ew.intensity_slider->setValue(fx["intensity"].toInt(50));
        if (ew.feedback_slider && fx.contains("feedback"))
            ew.feedback_slider->setValue(fx["feedback"].toInt(0));
        if (ew.scale_slider && fx.contains("scale"))
            ew.scale_slider->setValue(fx["scale"].toInt(50));
        comp_from_json(idx, fx);
        if (idx == FX_JULIA) {
            if (julia_cx_slider_ && fx.contains("julia_cx"))
                julia_cx_slider_->setValue(fx["julia_cx"].toInt(-70));
            if (julia_cy_slider_ && fx.contains("julia_cy"))
                julia_cy_slider_->setValue(fx["julia_cy"].toInt(27));
        }

        if (ew.intensity_auto_cb && fx.contains("intensity_auto"))
            ew.intensity_auto_cb->setChecked(fx["intensity_auto"].toBool());
        if (ew.feedback_auto_cb && fx.contains("feedback_auto"))
            ew.feedback_auto_cb->setChecked(fx["feedback_auto"].toBool());
        if (ew.scale_auto_cb && fx.contains("scale_auto"))
            ew.scale_auto_cb->setChecked(fx["scale_auto"].toBool());

        ew.enabled_cb->setChecked(fx["enabled"].toBool());
    }

    auto load_order = [](const QJsonArray& arr) -> std::vector<int> {
        std::vector<int> order;
        for (const auto& v : arr) order.push_back(v.toInt());
        return order;
    };

    const QJsonArray warp_order  = root["warp_order"].toArray();
    const QJsonArray color_order = root["color_order"].toArray();
    for (int stage : kStageEffects) {
        if (warp_order.contains(stage)) color_list_->move_panel_to(stage, warp_list_);
        else                            warp_list_->move_panel_to(stage, color_list_);
    }
    if (root.contains("warp_order"))  warp_list_->set_order(load_order(warp_order));
    if (root.contains("color_order")) color_list_->set_order(load_order(color_order));
    for (int stage : kStageEffects) {   // saved before this stage existed: it goes last
        if (warp_order.contains(stage) || color_order.contains(stage)) continue;
        auto order = color_list_->order();
        std::erase(order, stage);
        order.push_back(stage);
        color_list_->set_order(order);
    }

    if (root.contains("loop")) loop_button_->setChecked(root["loop"].toBool());

    if (root.contains("cinematic")) {
        auto cin = root["cinematic"].toObject();
        cinematic_zoom_slider_->setValue(cin["zoom"].toInt(50));
        cinematic_target_widget_->set_target(
            QPointF(cin["target_x"].toDouble(0.5), cin["target_y"].toDouble(0.5)));
        cinematic_reverse_checkbox_->setChecked(cin["reversed"].toBool());
        cinematic_checkbox_->setChecked(cin["enabled"].toBool());
    }

    // Particles: clear existing, then reload from the project.
    {
        auto drop_lane_w = [this](QWidget* w) {
            auto* lo = qobject_cast<QVBoxLayout*>(lanes_container_->layout());
            if (lo && w) lo->removeWidget(w);
            delete w;
        };
        for (auto it = auto_3d_entries_.begin(); it != auto_3d_entries_.end(); ) {
            if (it->is_ptl) { drop_lane_w(it->widget); it = auto_3d_entries_.erase(it); }
            else ++it;
        }
        for (auto it = color_auto_entries_.begin(); it != color_auto_entries_.end(); ) {
            if (it->is_ptl) { drop_lane_w(it->lane); it = color_auto_entries_.erase(it); }
            else ++it;
        }
        for (int i = asset_browser_->count() - 1; i >= 0; --i) {
            auto* it = asset_browser_->item(i);
            if (it->data(Qt::UserRole).toInt() == kAssetParticle)
                delete asset_browser_->takeItem(i);
        }
        particle_effects_.clear();
        particle_automation_.clear();
        particle_selected_idx_ = -1;
        if (ptl_detail_) ptl_detail_->setVisible(false);
        if (load_ptl_btn_) { load_ptl_btn_->setEnabled(true); load_ptl_btn_->setToolTip(""); }

        auto json_pts = [](const QJsonArray& arr) {
            std::vector<ControlPoint> pts;
            for (const auto& v : arr) {
                auto o = v.toObject();
                pts.push_back({float(o["t"].toDouble()), float(o["v"].toDouble())});
            }
            return pts;
        };
        for (const auto& v : root["particles"].toArray()) {
            auto o = v.toObject();
            ParticleParams pp;
            pp.mode = o["mode"].toInt();
            pp.enabled = o["enabled"].toBool(true);
            pp.spawn_rate     = float(o["spawn_rate"].toDouble(pp.spawn_rate));
            pp.speed_min      = float(o["speed_min"].toDouble(pp.speed_min));
            pp.speed_max      = float(o["speed_max"].toDouble(pp.speed_max));
            pp.lifetime_min   = float(o["lifetime_min"].toDouble(pp.lifetime_min));
            pp.lifetime_max   = float(o["lifetime_max"].toDouble(pp.lifetime_max));
            pp.size_min       = float(o["size_min"].toDouble(pp.size_min));
            pp.size_max       = float(o["size_max"].toDouble(pp.size_max));
            pp.spread         = float(o["spread"].toDouble(pp.spread));
            pp.field_strength = float(o["field_strength"].toDouble(pp.field_strength));
            pp.lorenz_scale   = float(o["lorenz_scale"].toDouble(pp.lorenz_scale));
            pp.noise_freq     = float(o["noise_freq"].toDouble(pp.noise_freq));
            pp.audio_react    = float(o["audio_react"].toDouble(pp.audio_react));
            {
                const QJsonArray picks = o["audio"].toArray();
                for (int k = 0; k < 4 && k < int(picks.size()); ++k)
                    pp.audio[k] = PickFromJson(picks[k], pp.audio[k]);
            }
            pp.stretch        = float(o["stretch"].toDouble(pp.stretch));
            pp.pos_x = float(o["pos_x"].toDouble()); pp.pos_y = float(o["pos_y"].toDouble());
            pp.pos_z = float(o["pos_z"].toDouble());
            pp.pitch = float(o["pitch"].toDouble(pp.pitch));
            pp.yaw   = float(o["yaw"].toDouble()); pp.roll = float(o["roll"].toDouble());
            const auto ca = o["color_a"].toArray(), cb = o["color_b"].toArray();
            for (int k = 0; k < 4 && k < ca.size(); ++k) pp.color_a[k] = float(ca[k].toDouble());
            for (int k = 0; k < 4 && k < cb.size(); ++k) pp.color_b[k] = float(cb[k].toDouble());

            add_particle_entry(pp);  // appends pp + an empty automation slot + list item

            ParticleAutomation pa;
            const auto autObj = o["automation"].toObject();
            const auto scalarObj = autObj["scalar"].toObject();
            for (auto sit = scalarObj.begin(); sit != scalarObj.end(); ++sit) {
                const auto e = sit.value().toObject();
                pa.scalar[sit.key()] = {e["enabled"].toBool(), json_pts(e["points"].toArray())};
            }
            const auto colorObj = autObj["color"].toObject();
            for (auto cit = colorObj.begin(); cit != colorObj.end(); ++cit) {
                const auto e = cit.value().toObject();
                std::vector<ColorKeyframe> kfs;
                for (const auto& kv : e["keys"].toArray()) {
                    const auto ko = kv.toObject();
                    kfs.push_back({float(ko["t"].toDouble()), QColor(ko["color"].toString())});
                }
                pa.color[cit.key()] = {e["enabled"].toBool(), std::move(kfs)};
            }
            if (!particle_automation_.empty())
                particle_automation_.back() = std::move(pa);
        }
    }

    // Gaussian splat scenes (relative paths are relative to the project file).
    remove_all_splats();
    splat_queue_.erase(splat_queue_.begin() + (splat_watcher_->isRunning() ? 1 : 0),
                       splat_queue_.end());
    for (const auto& v : root["splats"].toArray()) {
        const QJsonObject o = v.toObject();
        QString sp = o["path"].toString();
        if (QFileInfo(sp).isRelative())
            sp = QFileInfo(path).absoluteDir().filePath(sp);
        SplatAsset a = default_splat_asset(sp);
        a.visible = o["visible"].toBool(true);
        const QJsonObject t = o["transform"].toObject();
        if (!t.isEmpty()) {
            const QJsonArray p = t["position"].toArray();
            a.transform.position = QVector3D(float(p.at(0).toDouble()), float(p.at(1).toDouble()),
                                             float(p.at(2).toDouble()));
            a.transform.pitch = float(t["pitch"].toDouble(a.transform.pitch));
            a.transform.yaw   = float(t["yaw"].toDouble());
            a.transform.roll  = float(t["roll"].toDouble());
            a.transform.scale = float(t["scale"].toDouble(1.0));
        }
        const QJsonObject m = o["music"].toObject();
        a.fx.scale_pulse   = float(m["scale_pulse"].toDouble());
        a.fx.opacity       = float(m["opacity"].toDouble(1.0));
        a.fx.opacity_react = float(m["opacity_react"].toDouble());
        a.fx.breathing     = float(m["breathing"].toDouble());
        a.fx.scatter       = float(m["scatter"].toDouble());
        a.fx.color_shift   = float(m["color_shift"].toDouble());
        load_splat_asset(a);
    }
    scene_from_json(root["scene_3d"].toObject(), path);
    {
        const QJsonObject ex = root["export"].toObject();
        const int res = ex["resolution"].toInt(2);
        if (res >= 0 && res < export_resolution_combo_->count())
            export_resolution_combo_->setCurrentIndex(res);
        const auto check = [](QButtonGroup* g, int id) {
            if (QAbstractButton* b = g->button(id)) b->setChecked(true);
        };
        check(export_fps_group_, ex["fps"].toInt(30));
        check(export_quality_group_, ex["crf"].toInt(23));
        check(export_audio_group_, ex["audio_kbps"].toInt(192));
    }
    if (root.contains("camera_3d")) {
        const QJsonObject c = root["camera_3d"].toObject();
        Camera3D cam = preview_widget_->camera_3d();
        const QJsonArray t = c["target"].toArray();
        const QJsonArray q = c["orientation"].toArray();
        cam.target   = QVector3D(float(t.at(0).toDouble()), float(t.at(1).toDouble()),
                                 float(t.at(2).toDouble()));
        cam.distance = float(c["distance"].toDouble(cam.distance));
        if (q.size() == 4)
            cam.orientation = QQuaternion(float(q.at(0).toDouble()), float(q.at(1).toDouble()),
                                          float(q.at(2).toDouble()), float(q.at(3).toDouble()))
                                  .normalized();
        preview_widget_->set_camera_3d(cam);
    }

    project_path_ = path;
    setWindowTitle("kaos::reactor - " + QFileInfo(path).baseName());
    statusBar()->showMessage("Opened: " + path);

    update_time_label(static_cast<int>(media_player_->position()));
}

void App::open_3d_asset() {
    QString path = QFileDialog::getOpenFileName(this, "Open 3D Asset", {},
        "3D Assets (*.gltf *.glb *.obj *.ply *.splat *.spz);;Gaussian Splats (*.ply *.splat *.spz)",
        nullptr, QFileDialog::DontUseNativeDialog);
    if (!path.isEmpty())
        load_3d_asset(path);
}

void App::load_3d_asset(const QString& path) {
    if (SplatLoader::is_splat_file(path)) {
        load_splat_asset(default_splat_asset(path));
        return;
    }
    MeshAsset a;
    a.path = path;
    mesh_queue_.push_back(a);
    if (!scene_watcher_->isRunning()) start_next_mesh_load();
}

void App::start_next_mesh_load() {
    // Primitives in the queue are added when their turn comes, so a project's
    // objects come back in their order.
    while (!mesh_queue_.empty() && mesh_queue_.front().primitive >= 0) {
        MeshAsset a = mesh_queue_.front();
        mesh_queue_.erase(mesh_queue_.begin());
        const int id = add_primitive(a.primitive);
        if (a.materials.size() != mesh_assets_[id].materials.size())
            a.materials = mesh_assets_[id].materials;
        apply_mesh_asset(id, a);
    }
    if (mesh_queue_.empty()) return;
    const QString path = mesh_queue_.front().path;
    statusBar()->showMessage("Loading 3D asset: " + QFileInfo(path).fileName() + "...");
    auto future = QtConcurrent::run([p = path]() -> Scene3D {
        return SceneLoader::load(p);
    });
    scene_watcher_->setFuture(future);
}

void App::on_scene_loaded() {
    Scene3D scene = scene_watcher_->result();
    MeshAsset saved;
    if (!mesh_queue_.empty()) {
        saved = mesh_queue_.front();
        mesh_queue_.erase(mesh_queue_.begin());
    }
    // The next one loads while this one is set up.
    QTimer::singleShot(0, this, [this]() {
        if (!scene_watcher_->isRunning()) start_next_mesh_load();
    });
    if (saved.discard) return;
    if (scene.meshes.empty()) {
        statusBar()->showMessage("Failed to load 3D asset: " + saved.path);
        return;
    }
    if (!has_custom_scene_) {
        has_custom_scene_ = true;
        preview_widget_->clear_all_objects();
    }

    const int object_id = next_object_id_++;
    selected_object_id_ = object_id;

    const QString name = QFileInfo(scene.source_path).fileName();
    if (asset_browser_) {
        auto* item = new QListWidgetItem();
        item->setData(Qt::UserRole,     kAssetMesh);
        item->setData(Qt::UserRole + 1, scene.source_path);
        item->setData(Qt::UserRole + 2, true);    // initially visible
        item->setData(Qt::UserRole + 3, object_id);
        auto* iw  = make_asset_eye_item("▣", "color: #7cf; font-size: 11px;",
                                        name, item, [this, item](bool vis) {
            preview_widget_->set_object_visible(
                item->data(Qt::UserRole + 3).toInt(), vis);
        });
        asset_browser_->addItem(item);
        asset_browser_->setItemWidget(item, iw);
        item->setSizeHint(iw->sizeHint());
        asset_browser_->setCurrentItem(item);
    }

    // Reset transform sliders.
    if (sl_pos_x_) {
        for (QSlider* s : {sl_pos_x_, sl_pos_y_, sl_pos_z_,
                           sl_pitch_, sl_yaw_, sl_roll_})
            s->setValue(0);
        sl_obj_scale_->setValue(100);
    }

    // Populate mesh list and seed material sliders from each mesh's loaded material.
    if (!scene.meshes.empty() && mesh_list_) {
        mesh_materials_.clear();
        QStringList mesh_names;
        for (const auto& m : scene.meshes) {
            mesh_materials_.push_back(m.material);
            mesh_names << (m.name.isEmpty() ? "(unnamed)" : m.name);
        }
        object_materials_[object_id] = mesh_materials_;
        object_mesh_names_[object_id] = mesh_names;
        const bool multi = int(scene.meshes.size()) > 1;
        mesh_list_->setVisible(multi);
        if (multi) {
            mesh_list_->blockSignals(true);
            mesh_list_->clear();
            for (const auto& m : scene.meshes)
                mesh_list_->addItem(m.name.isEmpty() ? "(unnamed)" : m.name);
            mesh_list_->blockSignals(false);
            mesh_list_->setCurrentRow(0);
        } else if (!mesh_materials_.empty()) {
            // Single-mesh: currentRowChanged never fires, so seed sliders directly.
            const Material3D& m = mesh_materials_[0];
            auto set_block = [this](QSlider* s, int v) { if (s) set_slider_quietly(s, v); };
            set_block(sl_mat_metallic_,  int(m.metallic  * 100.f));
            set_block(sl_mat_roughness_, int(m.roughness * 100.f));
            live_mat_r_ = m.albedo.x();
            live_mat_g_ = m.albedo.y();
            live_mat_b_ = m.albedo.z();
            live_mat_metallic_  = m.metallic;
            live_mat_roughness_ = m.roughness;
            if (mat_color_swatch_) {
                const QString hex = QColor::fromRgbF(live_mat_r_, live_mat_g_, live_mat_b_).name();
                mat_color_swatch_->setStyleSheet(
                    QString("background: %1; border: 1px solid #555; border-radius: 3px;").arg(hex));
            }
        }
    }

    preview_widget_->add_scene_object(scene, object_id);
    preview_widget_->set_selected_object(object_id);
    // A project's settings for the object, or the loaded materials and defaults.
    saved.path = scene.source_path;
    if (saved.materials.size() != mesh_materials_.size()) saved.materials = mesh_materials_;
    apply_mesh_asset(object_id, saved);
    statusBar()->showMessage("Loaded: " + name);
}

App::SplatAsset App::default_splat_asset(const QString& path) {
    SplatAsset a;
    a.path            = path;
    a.transform.pitch = SplatLoader::is_y_up(path) ? 0.f : 180.f;
    return a;
}

void App::load_splat_asset(const SplatAsset& asset) {
    splat_queue_.push_back(asset);
    if (!splat_watcher_->isRunning()) start_next_splat_load();
}

void App::start_next_splat_load() {
    if (splat_queue_.empty()) return;
    const QString path = splat_queue_.front().path;
    statusBar()->showMessage("Loading Gaussian splats: " + QFileInfo(path).fileName() + "...");
    splat_watcher_->setFuture(QtConcurrent::run([path]() {
        return std::make_shared<SplatCloud>(SplatLoader::load(path));
    }));
}

void App::on_splat_loaded() {
    std::shared_ptr<SplatCloud> cloud = splat_watcher_->result();
    SplatAsset asset = splat_queue_.front();
    splat_queue_.erase(splat_queue_.begin());
    start_next_splat_load();

    if (!cloud || !cloud->error.isEmpty() || cloud->empty()) {
        const QString why = cloud ? cloud->error : QString();
        statusBar()->showMessage("Failed to load splats: " + why);
        QMessageBox::warning(this, "Gaussian Splats",
                             "Could not load " + asset.path + "\n" + why);
        return;
    }
    const int object_id = next_object_id_++;
    splat_assets_[object_id] = asset;
    preview_widget_->add_splat_object(cloud, object_id);
    preview_widget_->set_splat_params(object_id, asset.fx);
    preview_widget_->set_object_transform(asset.transform);   // applies to the new selection
    preview_widget_->set_object_visible(object_id, asset.visible);

    const QString name = QFileInfo(asset.path).fileName();
    auto* item = new QListWidgetItem();
    item->setData(Qt::UserRole,     kAssetSplat);
    item->setData(Qt::UserRole + 1, asset.path);
    item->setData(Qt::UserRole + 2, asset.visible);
    item->setData(Qt::UserRole + 3, object_id);
    auto* iw = make_asset_eye_item("⁘", "color: #fd8; font-size: 11px;", name, item,
                                   [this, item](bool vis) {
        const int id = item->data(Qt::UserRole + 3).toInt();
        preview_widget_->set_object_visible(id, vis);
        auto it = splat_assets_.find(id);
        if (it != splat_assets_.end()) it->second.visible = vis;
    });
    asset_browser_->addItem(item);
    asset_browser_->setItemWidget(item, iw);
    item->setSizeHint(iw->sizeHint());
    selected_object_id_ = object_id;
    asset_browser_->setCurrentItem(item);
    statusBar()->showMessage(QString("Loaded %1: %2 Gaussians, SH degree %3")
                                 .arg(name).arg(cloud->count).arg(cloud->sh_degree));
}

void App::show_splat_settings(int object_id) {
    auto it = splat_assets_.find(object_id);
    if (it == splat_assets_.end()) return;
    // Copy first: setting a slider pushes its value back into the asset.
    const SplatAsset a = it->second;
    if (sl_pos_x_) {
        sl_pos_x_->setValue(int(std::lround(a.transform.position.x())));
        sl_pos_y_->setValue(int(std::lround(a.transform.position.y())));
        sl_pos_z_->setValue(int(std::lround(a.transform.position.z())));
        sl_pitch_->setValue(int(std::lround(a.transform.pitch)));
        sl_yaw_->setValue(int(std::lround(a.transform.yaw)));
        sl_roll_->setValue(int(std::lround(a.transform.roll)));
        sl_obj_scale_->setValue(int(std::lround(a.transform.scale * 100.f)));
    }
    const float fx[6] = {a.fx.scale_pulse, a.fx.opacity, a.fx.opacity_react,
                         a.fx.breathing, a.fx.scatter, a.fx.color_shift};
    for (int i = 0; i < 6; ++i)
        if (splat_sliders_[i]) splat_sliders_[i]->setValue(int(std::lround(fx[i] * 100.f)));
    // Sliders move in whole units; keep the stored values exact.
    it->second = a;
    preview_widget_->set_object_transform(a.transform);
    preview_widget_->set_splat_params(object_id, a.fx);
}

void App::remove_all_splats() {
    for (int i = asset_browser_->count() - 1; i >= 0; --i) {
        auto* it = asset_browser_->item(i);
        if (it->data(Qt::UserRole).toInt() != kAssetSplat) continue;
        preview_widget_->remove_scene_object(it->data(Qt::UserRole + 3).toInt());
        delete asset_browser_->takeItem(i);
    }
    splat_assets_.clear();
    if (splat_detail_) splat_detail_->setVisible(false);
}

QWidget* App::make_asset_eye_item(const QString& icon_txt, const QString& icon_style,
                                   const QString& name_txt, QListWidgetItem* item,
                                   std::function<void(bool)> on_toggle) {
    static const QString kEyeOnStyle =
        "QPushButton { color: #4af; font-size: 13px; border: none; background: none; }"
        "QPushButton:hover { color: #8cf; }";
    static const QString kEyeOffStyle =
        "QPushButton { color: #555; font-size: 13px; border: none; background: none; }"
        "QPushButton:hover { color: #888; }";

    auto* iw  = new QWidget();
    iw->setAttribute(Qt::WA_TranslucentBackground);
    auto* il  = new QHBoxLayout(iw);
    il->setContentsMargins(4, 2, 4, 2);
    il->setSpacing(4);
    auto* type_lbl = new QLabel(icon_txt);
    type_lbl->setStyleSheet(icon_style);
    type_lbl->setFixedWidth(14);
    auto* name_lbl = new QLabel(name_txt);
    name_lbl->setStyleSheet("color: #ccc; font-size: 11px;");
    // Starts as the entry is: a project may add it hidden.
    const bool shown = item->data(Qt::UserRole + 2).toBool();
    auto* eye_btn = new QPushButton(shown ? "◉" : "○");
    eye_btn->setFlat(true);
    eye_btn->setFixedSize(20, 20);
    eye_btn->setStyleSheet(shown ? kEyeOnStyle : kEyeOffStyle);
    eye_btn->setToolTip("Toggle visibility");
    connect(eye_btn, &QPushButton::clicked, this, [item, eye_btn, on_toggle]() {
        const bool was = item->data(Qt::UserRole + 2).toBool();
        const bool now = !was;
        item->setData(Qt::UserRole + 2, now);
        eye_btn->setText(now ? "◉" : "○");
        eye_btn->setStyleSheet(now ? kEyeOnStyle : kEyeOffStyle);
        on_toggle(now);
    });
    il->addWidget(type_lbl);
    il->addWidget(name_lbl, 1);
    il->addWidget(eye_btn);
    return iw;
}

void App::set_slider_quietly(QSlider* slider, int value) {
    {
        const QSignalBlocker block(slider);
        slider->setValue(value);
    }
    auto it = slider_text_.find(slider);
    if (it != slider_text_.end()) it->second(slider->value());
}

void App::push_particle_effects() {
    preview_widget_->set_particle_effects(particle_effects_);
}

QListWidgetItem* App::add_particle_entry(const ParticleParams& pp) {
    const int new_idx = int(particle_effects_.size());
    particle_effects_.push_back(pp);
    particle_automation_.push_back(ParticleAutomation{});

    const int mode = (pp.mode >= 0 && pp.mode < int(kParticleModeNames.size()))
                         ? pp.mode : 0;
    static const char* on_style =
        "QPushButton { color: #4af; font-size: 13px; border: none; background: none; }"
        "QPushButton:hover { color: #8cf; }";
    static const char* off_style =
        "QPushButton { color: #555; font-size: 13px; border: none; background: none; }"
        "QPushButton:hover { color: #888; }";

    auto* item = new QListWidgetItem();
    item->setData(Qt::UserRole,     kAssetParticle);
    item->setData(Qt::UserRole + 1, new_idx);
    auto* iw  = new QWidget();
    iw->setAttribute(Qt::WA_TranslucentBackground);
    auto* il  = new QHBoxLayout(iw);
    il->setContentsMargins(4, 2, 4, 2);
    il->setSpacing(4);
    auto* type_lbl = new QLabel("✦");
    type_lbl->setStyleSheet("color: #a7f; font-size: 11px;");
    type_lbl->setFixedWidth(14);
    auto* name_lbl = new QLabel(kParticleModeNames[mode]);
    name_lbl->setStyleSheet("color: #ccc; font-size: 11px;");
    auto* eye_btn = new QPushButton(pp.enabled ? "◉" : "○");
    eye_btn->setFlat(true);
    eye_btn->setFixedSize(20, 20);
    eye_btn->setStyleSheet(pp.enabled ? on_style : off_style);
    eye_btn->setToolTip("Toggle visibility");
    connect(eye_btn, &QPushButton::clicked, this, [this, item, eye_btn]() {
        const int i = item->data(Qt::UserRole + 1).toInt();
        if (i < 0 || i >= int(particle_effects_.size())) return;
        particle_effects_[i].enabled = !particle_effects_[i].enabled;
        const bool on = particle_effects_[i].enabled;
        eye_btn->setText(on ? "◉" : "○");
        eye_btn->setStyleSheet(on ? on_style : off_style);
        push_particle_effects();
    });
    il->addWidget(type_lbl);
    il->addWidget(name_lbl, 1);
    il->addWidget(eye_btn);
    asset_browser_->addItem(item);
    asset_browser_->setItemWidget(item, iw);
    item->setSizeHint(iw->sizeHint());

    if (int(particle_effects_.size()) >= kMaxParticleEffects) {
        load_ptl_btn_->setEnabled(false);
        load_ptl_btn_->setToolTip("Only a max of 10 particle effects are supported");
    }
    push_particle_effects();
    return item;
}

void App::apply_particle_automation(float pos_t) {
    // Maps each automatable scalar row (by label) to its ParticleParams field and
    // the parameter range the lane's [0,1] value spans.
    struct P { const char* key; float ParticleParams::* field; float lo, hi; };
    static const P kParams[] = {
        {"Spawn Rate",    &ParticleParams::spawn_rate,     0.f,    5000.f},
        {"Speed Min",     &ParticleParams::speed_min,      0.f,    5.f},
        {"Speed Max",     &ParticleParams::speed_max,      0.f,    5.f},
        {"Lifetime Min",  &ParticleParams::lifetime_min,   0.f,    20.f},
        {"Lifetime Max",  &ParticleParams::lifetime_max,   0.f,    20.f},
        {"Size Min",      &ParticleParams::size_min,       0.f,    0.1f},
        {"Size Max",      &ParticleParams::size_max,       0.f,    0.1f},
        {"Spread",        &ParticleParams::spread,         0.f,    3.14f},
        {"Field Str.",    &ParticleParams::field_strength, 0.f,    3.f},
        {"Attractor Sc.", &ParticleParams::lorenz_scale,   0.001f, 0.5f},
        {"Field Scale",   &ParticleParams::noise_freq,     0.f,    3.f},
        {"Stretch",       &ParticleParams::stretch,        0.f,    5.f},
        {"Audio React",   &ParticleParams::audio_react,    0.f,    1.f},
    };
    bool any = false;
    const int n = std::min(int(particle_effects_.size()), int(particle_automation_.size()));
    for (int i = 0; i < n; ++i) {
        auto& pa = particle_automation_[i];
        for (const auto& p : kParams) {
            auto it = pa.scalar.find(QString::fromUtf8(p.key));
            if (it == pa.scalar.end() || !it->second.first || it->second.second.empty())
                continue;
            AutomationLane lane;
            lane.set_points(it->second.second);
            particle_effects_[i].*(p.field) = p.lo + lane.evaluate(pos_t) * (p.hi - p.lo);
            any = true;
        }
        for (const auto& [key, val] : pa.color) {
            if (!val.first || val.second.empty()) continue;
            float* rgba = (key == "COLOR A") ? particle_effects_[i].color_a
                        : (key == "COLOR B") ? particle_effects_[i].color_b
                                             : nullptr;
            if (!rgba) continue;
            const auto& kf = val.second;
            QColor c = kf.back().color;
            if (kf.size() == 1 || pos_t <= kf.front().t)      c = kf.front().color;
            else if (pos_t >= kf.back().t)                     c = kf.back().color;
            else {
                for (size_t k = 0; k + 1 < kf.size(); ++k) {
                    if (pos_t >= kf[k].t && pos_t <= kf[k + 1].t) {
                        const float a = (pos_t - kf[k].t) / (kf[k + 1].t - kf[k].t);
                        const QColor& c0 = kf[k].color; const QColor& c1 = kf[k + 1].color;
                        c = QColor(
                            int(std::round(c0.red()   + a * (c1.red()   - c0.red()))),
                            int(std::round(c0.green() + a * (c1.green() - c0.green()))),
                            int(std::round(c0.blue()  + a * (c1.blue()  - c0.blue()))),
                            int(std::round(c0.alpha() + a * (c1.alpha() - c0.alpha()))));
                        break;
                    }
                }
            }
            rgba[0] = float(c.redF()); rgba[1] = float(c.greenF());
            rgba[2] = float(c.blueF()); rgba[3] = float(c.alphaF());
            any = true;
        }
    }
    if (any) push_particle_effects();
}

void App::build_ptl_body(int idx) {
    // Remove any particle-specific color automation lanes created by the previous call.
    for (auto it = color_auto_entries_.begin(); it != color_auto_entries_.end(); ) {
        if (it->is_ptl) {
            if (it->lane) {
                auto* lo = qobject_cast<QVBoxLayout*>(lanes_container_->layout());
                if (lo) lo->removeWidget(it->lane);
                delete it->lane;
            }
            it = color_auto_entries_.erase(it);
        } else {
            ++it;
        }
    }
    // Remove any particle-specific scalar automation lanes created by the previous call.
    for (auto it = auto_3d_entries_.begin(); it != auto_3d_entries_.end(); ) {
        if (it->is_ptl) {
            if (it->widget) {
                auto* lo = qobject_cast<QVBoxLayout*>(lanes_container_->layout());
                if (lo) lo->removeWidget(it->widget);
                delete it->widget;
            }
            it = auto_3d_entries_.erase(it);
        } else {
            ++it;
        }
    }

    delete ptl_body_;
    ptl_body_ = nullptr;

    if (idx < 0 || idx >= int(particle_effects_.size()) || !ptl_detail_) return;

    ptl_body_ = new QWidget();
    auto* layout = new QVBoxLayout(ptl_body_);
    layout->setContentsMargins(0, 4, 0, 0);
    layout->setSpacing(3);

    auto& pp = particle_effects_[idx];
    auto push = [this]() { push_particle_effects(); };

    // Label+slider row with optional text box. disp_scale converts raw int → display float.
    auto add_row = [&](const char* label_txt, int lo, int hi, int val,
                       double disp_scale, int disp_dec, auto setter) {
        // Automation is stored under the shared name, whatever the mode calls the row.
        const char* title = label_txt;
        const char* tip   = "";
        if (pp.mode == kParticleModeBranches) {
            struct Name { const char* key; const char* title; const char* tip; };
            static constexpr Name kNames[] = {
                {"Spawn Rate",    "Density",    "How many points each branch is made of."},
                {"Speed Min",     "Branching",  "How readily growing tips split. Highs, loudness and "
                                                "hits multiply it."},
                {"Speed Max",     "Growth",     "How fast tips grow at full volume."},
                {"Lifetime Min",  nullptr,      nullptr},
                {"Lifetime Max",  "History",    "Seconds a branch stays before it thins out."},
                {"Field Str.",    "Displace",   "How far the music pulls the branches apart into veils."},
                {"Attractor Sc.", "Tree Size",  "Size of the whole tree."},
                {"Field Scale",   "Detail",     "How fine the displacement is: low = broad sways, "
                                                "high = frayed filaments."},
                {"Spread",        "Spread",     "0 = shoots leave the root in one direction (set by "
                                                "Rotation), 3.14 = in all directions."},
                {"Audio React",   "Music",      "0 = grows steadily, 1 = only the music makes it grow."},
            };
            for (const auto& n : kNames)
                if (std::string_view(n.key) == label_txt) { title = n.title; tip = n.tip; }
            if (!title) return;
        }
        auto* row = new QWidget();
        row->setToolTip(tip);
        auto* rl  = new QHBoxLayout(row);
        rl->setContentsMargins(0, 0, 0, 0);
        rl->setSpacing(3);
        auto* lbl = new QLabel(title);
        lbl->setFixedWidth(74);
        lbl->setStyleSheet("color: #aaa; font-size: 10px;");
        auto* sl = new QSlider(Qt::Horizontal);
        sl->setRange(lo, hi);
        sl->setValue(val);

        auto fmt = [disp_scale, disp_dec](int v) -> QString {
            return disp_dec > 0 ? QString::number(v * disp_scale, 'f', disp_dec)
                                : QString::number(int(v * disp_scale));
        };

        bool has_edit = (disp_scale != 1.0 || disp_dec > 0 || lo < 0);
        QLineEdit* edit = nullptr;
        if (has_edit) {
            edit = new QLineEdit(fmt(val));
            edit->setFixedWidth(44);
            edit->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
            edit->setStyleSheet(
                "QLineEdit { background: #181818; color: #ccc; border: 1px solid #333;"
                " font-size: 10px; padding: 1px 2px; }");
            connect(sl, &QSlider::valueChanged, edit, [edit, fmt](int v) {
                if (!edit->hasFocus()) edit->setText(fmt(v));
            });
            connect(edit, &QLineEdit::editingFinished, sl,
                    [edit, sl, lo, hi, disp_scale, fmt]() {
                        bool ok;
                        double fv = edit->text().toDouble(&ok);
                        if (!ok) { edit->setText(fmt(sl->value())); return; }
                        sl->setValue(std::clamp(int(std::round(fv / disp_scale)), lo, hi));
                    });
        }
        // Auto checkbox + automation lane. The lane is particle-specific
        // (is_ptl) so it is removed when this panel is rebuilt or the particle
        // effect is deleted.
        auto* auto_cb = new QCheckBox("Auto");
        auto_cb->setStyleSheet("color: #888; font-size: 10px;");
        auto_cb->setFixedWidth(44);

        rl->addWidget(lbl);
        rl->addWidget(sl, 1);
        if (edit) rl->addWidget(edit);
        rl->addWidget(auto_cb);
        layout->addWidget(row);
        connect(sl, &QSlider::valueChanged, ptl_body_, [setter, push](int v) {
            setter(float(v));
            push();
        });

        const QString key = QString::fromUtf8(label_txt);
        auto* lane = new AutomationLaneWidget(
            QString("Ptl %1 %2").arg(idx + 1).arg(title), lanes_container_);
        lane->setVisible(false);
        qobject_cast<QVBoxLayout*>(lanes_container_->layout())->addWidget(lane);
        // Persist points back to the per-particle store so they survive a rebuild.
        connect(lane, &AutomationLaneWidget::lane_changed, this,
                [this, idx, key, lane]() {
                    if (idx < int(particle_automation_.size()))
                        particle_automation_[idx].scalar[key].second = lane->points();
                    update_time_label(static_cast<int>(media_player_->position()));
                });
        // Lane value [0,1] → this row's slider range → particle param.
        auto_3d_entries_.push_back({lane, auto_cb,
            [setter, push, lo, hi](float v) {
                setter(float(lo) + v * float(hi - lo));
                push();
            },
            false,  // is_mesh
            true    // is_ptl
        });
        connect(auto_cb, &QCheckBox::toggled, this,
                [this, sl, edit, lane, idx, key](bool checked) {
                    sl->setEnabled(!checked);
                    if (edit) edit->setEnabled(!checked);
                    lane->setVisible(checked);
                    if (idx < int(particle_automation_.size()))
                        particle_automation_[idx].scalar[key].first = checked;
                    update_time_label(static_cast<int>(media_player_->position()));
                });

        // Restore saved automation for this row (survives selection changes).
        if (idx < int(particle_automation_.size())) {
            auto sit = particle_automation_[idx].scalar.find(key);
            if (sit != particle_automation_[idx].scalar.end()) {
                if (!sit->second.second.empty()) lane->set_points(sit->second.second);
                auto_cb->setChecked(sit->second.first);
            }
        }
    };

    auto sub_hdr = [&](const char* title) {
        auto* lbl = new QLabel(title);
        lbl->setStyleSheet(
            "color: #555; font-size: 10px; font-weight: bold; padding: 4px 0 1px 0;");
        layout->addWidget(lbl);
    };

    // Mode name header (enable/disable is the visibility icon on the list item).
    {
        const int m = pp.mode < int(kParticleModeNames.size()) ? pp.mode : 0;
        auto* hdr = new QLabel(kParticleModeNames[m]);
        hdr->setStyleSheet("color: #888; font-size: 10px; font-weight: bold; padding: 0 0 4px 0;");
        layout->addWidget(hdr);
    }

    // (disp_scale=1, disp_dec=0, lo>=0 → no text box for simple 0-N params)
    add_row("Spawn Rate",    0, 5000, int(pp.spawn_rate),       1.0,   0,
        [this, idx](float v) { particle_effects_[idx].spawn_rate = v; });
    add_row("Speed Min",     0,  500, int(pp.speed_min * 100.f), 0.01, 2,
        [this, idx](float v) { particle_effects_[idx].speed_min = v / 100.f; });
    add_row("Speed Max",     0,  500, int(pp.speed_max * 100.f), 0.01, 2,
        [this, idx](float v) { particle_effects_[idx].speed_max = v / 100.f; });
    add_row("Lifetime Min",  0,  200, int(pp.lifetime_min * 10.f), 0.1, 1,
        [this, idx](float v) { particle_effects_[idx].lifetime_min = v / 10.f; });
    add_row("Lifetime Max",  0,  200, int(pp.lifetime_max * 10.f), 0.1, 1,
        [this, idx](float v) { particle_effects_[idx].lifetime_max = v / 10.f; });
    add_row("Size Min",      0,  100, int(pp.size_min * 1000.f), 0.001, 3,
        [this, idx](float v) { particle_effects_[idx].size_min = v / 1000.f; });
    add_row("Size Max",      0,  100, int(pp.size_max * 1000.f), 0.001, 3,
        [this, idx](float v) { particle_effects_[idx].size_max = v / 1000.f; });
    add_row("Spread",        0,  314, int(pp.spread * 100.f),    0.01, 2,
        [this, idx](float v) { particle_effects_[idx].spread = v / 100.f; });
    add_row("Field Str.",    0,  300, int(pp.field_strength * 100.f), 0.01, 2,
        [this, idx](float v) { particle_effects_[idx].field_strength = v / 100.f; });
    add_row("Attractor Sc.", 1,  500, int(pp.lorenz_scale * 1000.f), 0.001, 3,
        [this, idx](float v) { particle_effects_[idx].lorenz_scale = v / 1000.f; });
    add_row("Field Scale",   0,  300, int(pp.noise_freq * 100.f), 0.01, 2,
        [this, idx](float v) { particle_effects_[idx].noise_freq = v / 100.f; });
    add_row("Stretch",       0,  500, int(pp.stretch * 100.f),   0.01, 2,
        [this, idx](float v) { particle_effects_[idx].stretch = v / 100.f; });
    add_row("Audio React",   0,  100, int(pp.audio_react * 100.f), 0.01, 2,
        [this, idx](float v) { particle_effects_[idx].audio_react = v / 100.f; });
    add_audio_inputs(layout, kAudioParticles,
                     [this, idx](int slot) { return &particle_effects_[idx].audio[slot]; }, push);

    // Helper: compact color picker row → swatch button + Auto checkbox + color lane.
    auto add_color_row = [&](const char* hdr_txt, float* rgba,
                             const QString& lane_label) {
        sub_hdr(hdr_txt);

        auto* row = new QWidget();
        auto* rl  = new QHBoxLayout(row);
        rl->setContentsMargins(0, 0, 0, 0);
        rl->setSpacing(4);

        // Swatch button — shows current color; click to pick.
        auto* swatch = new QPushButton();
        swatch->setFixedSize(80, 22);
        swatch->setFlat(false);
        auto update_swatch = [swatch](const float* c) {
            const QColor qc = QColor::fromRgbF(c[0], c[1], c[2], c[3]);
            const QString hex = qc.name();
            swatch->setStyleSheet(
                QString("background: %1; border: 1px solid #555; border-radius: 3px;")
                    .arg(hex));
        };
        update_swatch(rgba);

        // Auto checkbox.
        auto* auto_cb = new QCheckBox("Auto");
        auto_cb->setStyleSheet("color: #888; font-size: 10px;");
        auto_cb->setFixedWidth(48);

        // Color automation lane — parented to lanes_container_, hidden until Auto on.
        auto* clane = new ColorAutoLaneWidget(lane_label, lanes_container_);
        clane->setVisible(false);
        qobject_cast<QVBoxLayout*>(lanes_container_->layout())->addWidget(clane);

        // Swatch click → open QColorDialog; update backing float array + swatch.
        connect(swatch, &QPushButton::clicked, this, [this, idx, rgba, swatch,
                                                       update_swatch, auto_cb]() mutable {
            if (auto_cb->isChecked()) return;
            QColorDialog dlg(this);
            dlg.setOption(QColorDialog::ShowAlphaChannel);
            dlg.setOption(QColorDialog::DontUseNativeDialog);
            dlg.setCurrentColor(QColor::fromRgbF(rgba[0], rgba[1], rgba[2], rgba[3]));
            if (dlg.exec() != QDialog::Accepted) return;
            const QColor c = dlg.selectedColor();
            if (!c.isValid()) return;
            rgba[0] = float(c.redF());
            rgba[1] = float(c.greenF());
            rgba[2] = float(c.blueF());
            rgba[3] = float(c.alphaF());
            update_swatch(rgba);
            push_particle_effects();
        });

        const QString ckey = QString::fromUtf8(hdr_txt);

        // Auto toggled → show/hide lane; disable swatch when auto is on.
        connect(auto_cb, &QCheckBox::toggled, this, [this, idx, ckey, swatch, clane](bool on) {
            clane->setVisible(on);
            swatch->setEnabled(!on);
            if (idx < int(particle_automation_.size()))
                particle_automation_[idx].color[ckey].first = on;
        });

        // Lane changed → immediately apply to backing array + persist keyframes.
        connect(clane, &ColorAutoLaneWidget::lane_changed, this, [this, idx, ckey, rgba,
                                                                    swatch, clane,
                                                                    auto_cb,
                                                                    update_swatch]() mutable {
            if (idx < int(particle_automation_.size()))
                particle_automation_[idx].color[ckey].second = clane->keyframes();
            if (!auto_cb->isChecked()) return;
            const float pos_t = (analysis_.duration > 0.f)
                ? float(media_player_->position()) / (analysis_.duration * 1000.f)
                : 0.f;
            const QColor c = clane->color_at(pos_t);
            rgba[0] = float(c.redF());
            rgba[1] = float(c.greenF());
            rgba[2] = float(c.blueF());
            rgba[3] = float(c.alphaF());
            update_swatch(rgba);
            push_particle_effects();
        });

        rl->addWidget(swatch, 1);
        rl->addWidget(auto_cb);
        layout->addWidget(row);

        color_auto_entries_.push_back({clane, auto_cb,
            [this, idx, rgba, swatch, update_swatch](const QColor& c) mutable {
                rgba[0] = float(c.redF());
                rgba[1] = float(c.greenF());
                rgba[2] = float(c.blueF());
                rgba[3] = float(c.alphaF());
                update_swatch(rgba);
                push_particle_effects();
            },
            true  // is_ptl — cleaned up when build_ptl_body rebuilds
        });

        // Restore saved color automation (survives selection changes).
        if (idx < int(particle_automation_.size())) {
            auto cit = particle_automation_[idx].color.find(ckey);
            if (cit != particle_automation_[idx].color.end()) {
                if (!cit->second.second.empty()) clane->set_keyframes(cit->second.second);
                auto_cb->setChecked(cit->second.first);
            }
        }
    };

    add_color_row("COLOR A", pp.color_a,
                  QString("Ptl %1 Color A").arg(idx + 1));
    add_color_row("COLOR B", pp.color_b,
                  QString("Ptl %1 Color B").arg(idx + 1));

    sub_hdr("POSITION");
    // In steps of 0.1: an effect is about one unit across.
    add_row("X", -1000, 1000, int(std::lround(pp.pos_x * 10.f)), 0.1, 1,
        [this, idx](float v) { particle_effects_[idx].pos_x = v * 0.1f; });
    add_row("Y", -1000, 1000, int(std::lround(pp.pos_y * 10.f)), 0.1, 1,
        [this, idx](float v) { particle_effects_[idx].pos_y = v * 0.1f; });
    add_row("Z", -1000, 1000, int(std::lround(pp.pos_z * 10.f)), 0.1, 1,
        [this, idx](float v) { particle_effects_[idx].pos_z = v * 0.1f; });

    sub_hdr("ROTATION");
    add_row("Pitch", -180, 180, int(std::lround(pp.pitch)), 1.0, 0,
        [this, idx](float v) { particle_effects_[idx].pitch = v; });
    add_row("Yaw",   -180, 180, int(std::lround(pp.yaw)),   1.0, 0,
        [this, idx](float v) { particle_effects_[idx].yaw = v; });
    add_row("Roll",  -180, 180, int(std::lround(pp.roll)),  1.0, 0,
        [this, idx](float v) { particle_effects_[idx].roll = v; });

    ptl_detail_->layout()->addWidget(ptl_body_);
    // Force geometry propagation so the scroll area sees the new content height.
    ptl_detail_->adjustSize();
    ptl_detail_->updateGeometry();
}

} // namespace kaos::reactor
