#include "kaos/reactor/app.h"

#include "kaos/reactor/cinematic_target_widget.h"
#include "kaos/reactor/image_offset_widget.h"
#include "kaos/reactor/audio_analyzer.h"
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
#include <QFrame>
#include <QMessageBox>
#include <QProgressDialog>
#include <QRadioButton>
#include <QStandardItem>
#include <QStandardItemModel>
#include <QMediaPlayer>
#include <QCheckBox>
#include <QFileDialog>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QImage>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QPixmap>
#include <QPushButton>
#include <QScrollArea>
#include <QShortcut>
#include <QSlider>
#include <QSplitter>
#include <QToolBar>
#include <QStatusBar>
#include <QVBoxLayout>
#include <QVideoFrame>
#include <QVideoSink>
#include <QtConcurrent/QtConcurrent>

#include <QDragEnterEvent>
#include <QDropEvent>
#include <QMimeData>

#include <QFile>
#include <QFileInfo>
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
#include <cmath>
#include <numeric>

namespace {
// Item type tags stored in Qt::UserRole on QListWidgetItem entries in asset_browser_.
constexpr int kAssetMesh     = 0;   // loaded .gltf/.glb/.obj
constexpr int kAssetPrim     = 1;   // built-in primitive (sphere)
constexpr int kAssetParticle = 2;   // particle effect instance

constexpr std::array<const char*, 28> kParticleModeNames = {
    "Dust", "Lorenz", "Plasma", "Gravity Wells",
    "Rössler", "Aizawa", "Thomas", "Halvorsen", "Dadras", "Chen-Lee",
    "Wave Surface", "Magnetic Dipole", "Nebula", "Cloud/Fog",
    "Fire", "Smoke", "Rain", "Snow", "Lightning", "Plasma Arc",
    "Wormhole", "Black Hole", "Ice Plumes", "Galaxy", "Aurora",
    "Electron", "Solar Plasma", "Liquid"
};
} // namespace

// Container that constrains a single child widget to a fixed aspect ratio,
// centering it and leaving black bars when the container's own AR differs.
class AspectContainer : public QWidget {
public:
    AspectContainer(QWidget* child, float ar, QWidget* parent = nullptr)
        : QWidget(parent), child_(child), ar_(ar) {
        child_->setParent(this);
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

namespace kaos::reactor {

App::~App() = default;

App::App(QWidget* parent) : QMainWindow(parent) {
    setWindowTitle("kaos::reactor");
    setMinimumSize(1280, 720);

    analysis_watcher_ = new QFutureWatcher<AudioAnalysis>(this);
    connect(analysis_watcher_, &QFutureWatcher<AudioAnalysis>::finished,
            this, &App::on_analysis_done);

    scene_watcher_ = new QFutureWatcher<Scene3D>(this);
    connect(scene_watcher_, &QFutureWatcher<Scene3D>::finished,
            this, &App::on_scene_loaded);

    media_player_ = new QMediaPlayer(this);
    audio_output_ = new QAudioOutput(this);
    media_player_->setAudioOutput(audio_output_);
    connect(media_player_, &QMediaPlayer::playbackStateChanged, this,
            [this](QMediaPlayer::PlaybackState state) {
                play_button_->setText(
                    state == QMediaPlayer::PlayingState ? "⏸" : "▶");
            });

    video_player_ = new QMediaPlayer(this);
    video_sink_ = new QVideoSink(this);
    video_player_->setVideoSink(video_sink_);
    connect(video_sink_, &QVideoSink::videoFrameChanged, this, &App::on_video_frame);
    connect(video_player_, &QMediaPlayer::durationChanged, this, [this](qint64 d) {
        video_duration_ms_ = d;
    });

    build_menu();
    build_layout();

    {
        std::vector<int> order(std::begin(kDefaultWarpOrder), std::end(kDefaultWarpOrder));
        order.insert(order.end(), std::begin(kDefaultColorOrder), std::end(kDefaultColorOrder));
        preview_widget_->set_effect_order(order);
    }

    time_label_ = new QLabel("0:00 / 0:00");
    time_label_->setStyleSheet("color: #666; font-size: 11px; padding-right: 4px;");
    connect(media_player_, &QMediaPlayer::positionChanged, this, [this](qint64 pos_ms) {
        update_time_label(static_cast<int>(pos_ms));
    });

    statusBar()->setStyleSheet("QStatusBar { border: none; }");
    statusBar()->addPermanentWidget(time_label_);
    statusBar()->showMessage("Ready");
}

void App::apply_shading() {
    using RM = PreviewWidget::RenderMode;
    // World view keeps rasterization — the frustum wireframe overlay is rasterized.
    if (!world_view_active_ && shading_mode_ == ShadingMode::Raytraced)
        preview_widget_->set_render_mode(RM::kRaytraced);
    else
        preview_widget_->set_render_mode(RM::k3D);
}

void App::show_preferences() {
    auto* dlg = new QDialog(this);
    dlg->setWindowTitle("Preferences");
    dlg->setFixedSize(340, 160);
    dlg->setStyleSheet(
        "QDialog { background: #1e1e1e; }"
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

    auto* layout = new QVBoxLayout(dlg);
    layout->setContentsMargins(16, 12, 16, 12);
    layout->setSpacing(10);

    auto* shading_group = new QGroupBox("Shading", dlg);
    auto* g_layout      = new QVBoxLayout(shading_group);
    g_layout->setSpacing(6);

    auto* raster_rb = new QRadioButton("Rasterized", shading_group);
    auto* rt_rb     = new QRadioButton("Ray-traced  —  path tracing with shadows & reflections",
                                       shading_group);
    raster_rb->setChecked(shading_mode_ == ShadingMode::Raster);
    rt_rb->setChecked(shading_mode_ == ShadingMode::Raytraced);

    g_layout->addWidget(raster_rb);
    g_layout->addWidget(rt_rb);
    layout->addWidget(shading_group);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, dlg);
    buttons->setStyleSheet("QPushButton { min-width: 64px; }");
    layout->addWidget(buttons);

    connect(buttons, &QDialogButtonBox::accepted, dlg, [this, dlg, rt_rb]() {
        shading_mode_ = rt_rb->isChecked() ? ShadingMode::Raytraced : ShadingMode::Raster;
        apply_shading();
        dlg->accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, dlg, &QDialog::reject);

    dlg->exec();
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

            media_browser_ = new QListWidget();
            media_browser_->setStyleSheet(
                "QListWidget { background: #1a1a1a; border: 1px solid #2a2a2a;"
                " color: #ccc; font-size: 11px; }"
                "QListWidget::item:selected { background: #2e2e2e; }");
            media_browser_->setMaximumHeight(80);
            media_browser_->setAcceptDrops(true);  // propagates to viewport via QAbstractScrollArea
            media_bl->addWidget(media_browser_);

            auto* drop_filter = new MediaDropFilter(media_browser_,
                [this](const QString& path) {
                    static const QSet<QString> vid_exts{
                        "mp4", "mkv", "avi", "mov", "webm", "wmv"};
                    if (vid_exts.contains(QFileInfo(path).suffix().toLower()))
                        load_video(path);
                    else
                        load_image(path);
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
                QString path = QFileDialog::getOpenFileName(this, "Load Image or Video", {},
                    "Media Files (*.png *.jpg *.jpeg *.bmp *.tiff *.tif "
                    "*.mp4 *.mkv *.avi *.mov *.webm *.wmv)",
                    nullptr, QFileDialog::DontUseNativeDialog);
                if (path.isEmpty()) return;
                static const QSet<QString> vid_exts{
                    "mp4", "mkv", "avi", "mov", "webm", "wmv"};
                if (vid_exts.contains(QFileInfo(path).suffix().toLower()))
                    load_video(path);
                else
                    load_image(path);
            });
            connect(media_remove_btn_, &QPushButton::clicked, this, [this]() {
                if (has_video_) {
                    video_player_->stop();
                    has_video_ = false;
                }
                preview_widget_->set_image(QImage{});
                image_path_.clear();
                video_path_.clear();
                media_browser_->clear();
                media_remove_btn_->setEnabled(false);
                if (image_pos_section_) image_pos_section_->setVisible(false);
            });
            connect(media_browser_, &QListWidget::itemSelectionChanged, this, [this]() {
                media_remove_btn_->setEnabled(media_browser_->currentItem() != nullptr);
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
            media_bl->addWidget(pos_section);

            connect(image_offset_widget_, &ImageOffsetWidget::position_changed,
                    this, [this](float px, float py, float zoom) {
                        preview_widget_->set_image_position(px, py, zoom);
                    });
            connect(reset_btn, &QPushButton::clicked, this, [this]() {
                image_offset_widget_->set_position(0.f, 0.f, 1.f);
                preview_widget_->set_image_position(0.f, 0.f, 1.f);
            });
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
                    static const QSet<QString> asset_exts{"gltf", "glb", "obj"};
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
        auto* extra_btn_row = new QHBoxLayout();
        extra_btn_row->addWidget(load_ptl_btn_);
        extra_btn_row->addWidget(load_prim_btn_);
        assets_bl->addLayout(extra_btn_row);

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

            sub_hdr(dl, "SHADING");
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
                });
                rl->addWidget(mesh_shading_combo_, 1);
                dl->addWidget(row);
            }

            sub_hdr(dl, "MATERIAL");
            mesh_list_ = new QListWidget;
            mesh_list_->setMaximumHeight(72);
            mesh_list_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
            dl->addWidget(mesh_list_);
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
                dl->addWidget(row);
            }
            {
                auto [s, _] = add_auto_row(dl, "Metallic", 0, 100, 20, "Asset: Metallic",
                    [this, push_material](float v) {
                        live_mat_metallic_ = v; push_material();
                    }, 1.0, 0, true);
                sl_mat_metallic_ = s;
                connect(s, &QSlider::valueChanged, this, [this, s, push_material](int) {
                    live_mat_metallic_ = s->value() / 100.f; push_material();
                });
            }
            {
                auto [s, _] = add_auto_row(dl, "Roughness", 0, 100, 60, "Asset: Roughness",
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
                auto set_block = [](QSlider* s, int v) {
                    s->blockSignals(true); s->setValue(v); s->blockSignals(false);
                };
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

            if (type == kAssetParticle) {
                const int idx = item->data(Qt::UserRole + 1).toInt();
                particle_effects_.erase(particle_effects_.begin() + idx);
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
                // Remove particle-specific color lanes.
                for (auto it = color_auto_entries_.begin(); it != color_auto_entries_.end(); ) {
                    if (it->is_ptl) { drop_lane(it->lane); it = color_auto_entries_.erase(it); }
                    else ++it;
                }
            } else {
                // Mesh or primitive: remove just this object from the scene.
                const int obj_id = item->data(Qt::UserRole + 3).toInt();
                preview_widget_->remove_scene_object(obj_id);
                if (selected_object_id_ == obj_id) selected_object_id_ = -1;

                // Check if this is the last mesh-type item.
                bool has_other_mesh = false;
                for (int i = 0; i < asset_browser_->count(); ++i) {
                    auto* it = asset_browser_->item(i);
                    if (it != item && it->data(Qt::UserRole).toInt() != kAssetParticle)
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
                        return;
                    }
                    const int type = item->data(Qt::UserRole).toInt();
                    if (type == kAssetParticle) {
                        const int idx = item->data(Qt::UserRole + 1).toInt();
                        asset_detail_->setVisible(false);
                        particle_selected_idx_ = idx;
                        build_ptl_body(idx);
                        ptl_detail_->setVisible(true);
                        ptl_detail_->parentWidget()->adjustSize();
                    } else {
                        ptl_detail_->setVisible(false);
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
                                    auto set_block = [](QSlider* s, int v) {
                                        if (!s) return;
                                        s->blockSignals(true);
                                        s->setValue(v);
                                        s->blockSignals(false);
                                    };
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
                        // Reset shading combo when switching assets.
                        if (mesh_shading_combo_) {
                            mesh_shading_combo_->blockSignals(true);
                            mesh_shading_combo_->setCurrentIndex(0);
                            mesh_shading_combo_->blockSignals(false);
                        }
                        asset_detail_->setVisible(true);
                        asset_detail_->parentWidget()->adjustSize();
                    }
                });

        // Toggle particle settings on repeated click of the same item.
        connect(asset_browser_, &QListWidget::itemClicked, this,
                [this](QListWidgetItem* item) {
                    if (item->data(Qt::UserRole).toInt() == kAssetParticle
                            && ptl_detail_->isVisible()) {
                        ptl_detail_->setVisible(false);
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

            ParticleParams pp;
            pp.enabled = true;
            pp.mode    = mode;
            const int new_idx = int(particle_effects_.size());
            particle_effects_.push_back(pp);

            auto* item = new QListWidgetItem();
            item->setData(Qt::UserRole,     kAssetParticle);
            item->setData(Qt::UserRole + 1, new_idx);
            // Embed a widget with type icon + effect name + eye-toggle button.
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
            auto* eye_btn = new QPushButton("◉");
            eye_btn->setFlat(true);
            eye_btn->setFixedSize(20, 20);
            eye_btn->setStyleSheet(
                "QPushButton { color: #4af; font-size: 13px; border: none; background: none; }"
                "QPushButton:hover { color: #8cf; }");
            eye_btn->setToolTip("Toggle visibility");
            connect(eye_btn, &QPushButton::clicked, this, [this, item, eye_btn]() {
                const int i = item->data(Qt::UserRole + 1).toInt();
                if (i < 0 || i >= int(particle_effects_.size())) return;
                particle_effects_[i].enabled = !particle_effects_[i].enabled;
                const bool on = particle_effects_[i].enabled;
                eye_btn->setText(on ? "◉" : "○");
                eye_btn->setStyleSheet(on
                    ? "QPushButton { color: #4af; font-size: 13px; border: none; background: none; }"
                      "QPushButton:hover { color: #8cf; }"
                    : "QPushButton { color: #555; font-size: 13px; border: none; background: none; }"
                      "QPushButton:hover { color: #888; }");
                push_particle_effects();
            });
            il->addWidget(type_lbl);
            il->addWidget(name_lbl, 1);
            il->addWidget(eye_btn);
            asset_browser_->addItem(item);
            asset_browser_->setItemWidget(item, iw);
            item->setSizeHint(iw->sizeHint());
            asset_browser_->setCurrentItem(item);

            if (int(particle_effects_.size()) >= kMaxParticleEffects) {
                load_ptl_btn_->setEnabled(false);
                load_ptl_btn_->setToolTip(
                    "Only a max of 10 particle effects are supported");
            }
            push_particle_effects();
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
            const int prim_type = list->currentRow(); // 0 = sphere, 1 = cube

            Scene3D s;
            s.meshes = {prim_type == 1 ? make_cube() : make_sphere()};

            if (!has_custom_scene_) {
                has_custom_scene_ = true;
                preview_widget_->clear_all_objects();
            }
            const int object_id = next_object_id_++;
            selected_object_id_ = object_id;

            // Reset transform sliders to defaults.
            if (sl_pos_x_) {
                for (QSlider* sl : {sl_pos_x_, sl_pos_y_, sl_pos_z_,
                                    sl_pitch_, sl_yaw_, sl_roll_})
                    sl->setValue(0);
                sl_obj_scale_->setValue(100);
            }

            // Seed mesh_materials_ with the primitive's default material so
            // push_material() can write into mesh_materials_[0] correctly.
            mesh_materials_.clear();
            mesh_materials_.push_back(s.meshes[0].material);
            if (mesh_list_) {
                mesh_list_->clear();
                mesh_list_->setVisible(false);
            }

            preview_widget_->add_scene_object(s, object_id);
            preview_widget_->set_selected_object(object_id);

            const QString icon  = (prim_type == 1) ? "■" : "●";
            const QString icon_style = (prim_type == 1)
                ? "color: #fc8; font-size: 11px;"
                : "color: #afa; font-size: 11px;";
            const QString label = (prim_type == 1) ? "Cube" : "Sphere";
            auto* item = new QListWidgetItem();
            item->setData(Qt::UserRole,     kAssetPrim);
            item->setData(Qt::UserRole + 1, label);
            item->setData(Qt::UserRole + 2, true);
            item->setData(Qt::UserRole + 3, object_id);
            auto* iw = make_asset_eye_item(icon, icon_style, label, item, [this, item](bool vis) {
                preview_widget_->set_object_visible(
                    item->data(Qt::UserRole + 3).toInt(), vis);
            });
            asset_browser_->addItem(item);
            asset_browser_->setItemWidget(item, iw);
            item->setSizeHint(iw->sizeHint());
            asset_browser_->setCurrentItem(item);
        });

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
                    for (QSlider* s : {sl_light_az_, sl_light_el_, sl_light_int_})
                        s->blockSignals(true);
                    sl_light_az_->setValue(az_deg);
                    sl_light_el_->setValue(el_deg);
                    sl_light_int_->setValue(int(lc.intensity * 100.f));
                    for (QSlider* s : {sl_light_az_, sl_light_el_, sl_light_int_})
                        s->blockSignals(false);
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
            connect(slider, &QSlider::valueChanged, this, [this, slider, field](int) {
                effect_3d_params_.*field = slider->value() / 100.f;
                preview_widget_->set_effect_3d_params(effect_3d_params_);
            });
        };

        add_fx3d_row("Beat Pulse",    &Effect3DParams::beat_pulse_amount, "3D: Beat Pulse");
        add_fx3d_row("Displacement",  &Effect3DParams::disp_scale,        "3D: Displacement");
        add_fx3d_row("Camera Shake",  &Effect3DParams::shake_amount,       "3D: Camera Shake");
        add_fx3d_row("Emissive",      &Effect3DParams::emissive_intensity,  "3D: Emissive");
        add_fx3d_row("Treble Rough.", &Effect3DParams::treble_roughness,   "3D: Treble Roughness");
        add_fx3d_row("Fill Light",    &Effect3DParams::fill_light_intensity,"3D: Fill Light");

    }

    // ── 2D EFFECTS ──────────────────────────────────────────────────────────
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
        };
        auto add_fx_extras = [&](QVBoxLayout* rows_l, QCheckBox* eff_cb, const char* group,
                                 const QString& lane_prefix,
                                 std::initializer_list<FxExtraSpec> specs_in) {
            for (const FxExtraSpec& e : specs_in) {
                auto* row = new QHBoxLayout();
                auto* label = new QLabel(e.lbl);
                label->setFixedWidth(72);
                label->setStyleSheet("color: #aaa; font-size: 11px;");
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

                const auto  field = e.field;
                const float scale = e.scale;
                const int   lo = e.lo, hi = e.hi;
                const bool  integral = e.integral;
                connect(slider, &QSlider::valueChanged, this, [this, field, scale, auto_cb](int v) {
                    if (auto_cb->isChecked()) return;
                    effect_params_.*field = v * scale;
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
                        effect_params_.*field = raw * scale;
                    }});
                connect(auto_cb, &QCheckBox::toggled, this,
                        [this, lane, slider, eff_cb, field, scale](bool on) {
                            lane->setVisible(on && eff_cb->isChecked());
                            slider->setEnabled(!on);
                            if (!on) effect_params_.*field = slider->value() * scale;
                            update_time_label(static_cast<int>(media_player_->position()));
                        });
                connect(eff_cb, &QCheckBox::toggled, lane, [lane, auto_cb](bool on) {
                    lane->setVisible(on && auto_cb->isChecked());
                });
                fx_extras_.push_back({group, e.key, slider, auto_cb, lane, e.def});
            }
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
                           "Bass stirs the paint and beats drop water into it.\n"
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
                 "Spots of colour, taken from elsewhere in the picture, that burst open on beats."},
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
                 "How much bass stirs the paint and beats drop water into it."},
            });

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
                 "swelling with loudness and flashing on beats."},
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
                 "How much the music drives the smoke: bass pours more in, loudness makes it rise, "
                 "beats kick it upward and highs stir it."},
            });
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

    auto* fov_slider = new QSlider(Qt::Horizontal);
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
            if (has_video_) video_player_->setPosition(static_cast<qint64>(ms));
            update_time_label(ms);
        });

        play_button_ = new QPushButton("▶");
        play_button_->setFixedSize(26, 26);
        play_button_->setStyleSheet(
            "QPushButton { background: #2e2e2e; border: none; border-radius: 4px; color: #ddd; }"
            "QPushButton:hover { background: #3a3a3a; }");
        connect(play_button_, &QPushButton::clicked, this, &App::toggle_playback);

        auto* play_row = new QHBoxLayout();
        play_row->addStretch();
        play_row->addWidget(play_button_);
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
        "Audio Files (*.wav *.flac *.mp3 *.ogg *.aiff *.aif)",
        nullptr, QFileDialog::DontUseNativeDialog);
    if (!path.isEmpty())
        load_audio(path);
}

void App::load_audio(const QString& path) {
    if (analysis_watcher_->isRunning()) {
        statusBar()->showMessage("Analysis already in progress...");
        return;
    }

    audio_path_ = path;
    media_player_->setSource(QUrl::fromLocalFile(path));
    statusBar()->showMessage("Analyzing: " + path + "...");

    auto future = QtConcurrent::run([p = path.toStdString()]() -> AudioAnalysis {
        auto file = AudioFile::load(p);
        if (!file)
            return {};
        return AudioAnalyzer::analyze(*file);
    });

    analysis_watcher_->setFuture(future);
}

void App::on_analysis_done() {
    analysis_ = analysis_watcher_->result();
    if (analysis_.empty()) {
        statusBar()->showMessage("Failed to load audio: " + audio_path_);
        return;
    }

    waveform_widget_->set_analysis(analysis_);

    int beats = 0, onsets = 0;
    for (const auto& frame : analysis_.frames) {
        if (frame.beat)  ++beats;
        if (frame.onset) ++onsets;
    }

    statusBar()->showMessage(
        QString("Loaded %1 frames @ %2 fps — %3 beats, %4 onsets")
            .arg(analysis_.frames.size())
            .arg(analysis_.fps)
            .arg(beats)
            .arg(onsets));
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
            if (entry.auto_cb->isChecked())
                entry.apply(entry.widget->value_at(pos_t));
        }
        for (auto& entry : color_auto_entries_) {
            entry.lane->set_position(pos_t);
            if (entry.auto_cb->isChecked())
                entry.apply(entry.lane->color_at(pos_t));
        }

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

        faded.beat_env       = beat_envelope(ms / 1000.f);
        preview_widget_->set_frame_data(
            analysis_.frames[analysis_.frame_for_time(ms / 1000.f)], faded);
        waveform_widget_->set_position(pos_t);
    } else {
        preview_widget_->set_frame_data(FrameData{}, effect_params_);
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
}

// Derived from the analysis (not a per-call latch) so realtime — where position
// updates can skip the single beat frame — and export see identical bursts.
float App::beat_envelope(float t_seconds, float decay_s) const {
    if (analysis_.empty() || analysis_.fps <= 0.f) return 0.f;
    const float kDecay    = std::max(0.01f, decay_s);
    const float kLookback = std::max(0.5f, kDecay * 5.f);  // env < 1% beyond this
    const int cur  = analysis_.frame_for_time(t_seconds);
    const int stop = std::max(0, cur - int(kLookback * analysis_.fps));
    for (int i = cur; i >= stop; --i) {
        if (analysis_.frames[i].beat) {
            const float since = std::max(0.f, t_seconds - float(i) / analysis_.fps);
            return std::exp(-since / kDecay);
        }
    }
    return 0.f;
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

void App::load_image(const QString& path) {
    if (has_video_) {
        video_player_->stop();
        has_video_ = false;
    }
    QImage image(path);
    if (!image.isNull()) {
        preview_widget_->set_image(image);
        image_path_ = path;
        video_path_.clear();
        if (media_browser_) {
            media_browser_->clear();
            auto* item = new QListWidgetItem(QFileInfo(path).fileName());
            item->setData(Qt::UserRole, path);
            media_browser_->addItem(item);
            if (media_remove_btn_) media_remove_btn_->setEnabled(true);
        }
        if (image_offset_widget_) {
            image_offset_widget_->set_image(image);
            image_offset_widget_->set_position(0.f, 0.f, 1.f);
        }
        if (image_pos_section_) image_pos_section_->setVisible(true);
    }
}

void App::open_video() {
    QString path = QFileDialog::getOpenFileName(this, "Open Video", {},
        "Video Files (*.mp4 *.mkv *.avi *.mov *.webm *.wmv)",
        nullptr, QFileDialog::DontUseNativeDialog);
    if (!path.isEmpty())
        load_video(path);
}

void App::load_video(const QString& path) {
    has_video_ = true;
    video_player_->setLoops(QMediaPlayer::Infinite);
    video_player_->setSource(QUrl::fromLocalFile(path));
    video_player_->pause();
    video_path_ = path;
    image_path_.clear();
    statusBar()->showMessage("Loaded video: " + QFileInfo(path).fileName());
    if (media_browser_) {
        media_browser_->clear();
        auto* item = new QListWidgetItem(QFileInfo(path).fileName());
        item->setData(Qt::UserRole, path);
        media_browser_->addItem(item);
        if (media_remove_btn_) media_remove_btn_->setEnabled(true);
    }
    if (image_offset_widget_) image_offset_widget_->set_position(0.f, 0.f, 1.f);
    if (image_pos_section_) image_pos_section_->setVisible(true);
}

void App::on_video_frame(const QVideoFrame& frame) {
    QImage img = frame.toImage();
    if (img.isNull()) return;
    preview_widget_->set_image(img);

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
        if (has_video_) video_player_->pause();
    } else {
        if (has_video_) {
            video_player_->setPosition(media_player_->position());
            video_player_->play();
        }
        media_player_->play();
    }
}

void App::export_video() {
    if (analysis_.empty()) {
        QMessageBox::warning(this, "Export", "Load an audio file before exporting.");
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

    QString output_path = QFileDialog::getSaveFileName(
        this, "Export Video", QDir::homePath() + "/output.mp4",
        "Video Files (*.mp4)", nullptr, QFileDialog::DontUseNativeDialog);
    if (output_path.isEmpty()) return;
    if (!output_path.endsWith(".mp4", Qt::CaseInsensitive))
        output_path += ".mp4";

    export_was_playing_ = media_player_->playbackState() == QMediaPlayer::PlayingState;
    if (export_was_playing_) {
        media_player_->pause();
        if (has_video_) video_player_->pause();
    }

    export_frame_        = 0;
    export_total_frames_ = static_cast<int>(analysis_.duration * fps);
    export_fps_          = fps;
    export_output_path_  = output_path;

    preview_widget_->set_exporting(true, float(fps));
    preview_widget_->setFixedColorBufferSize(res);

    QString enc_error;
    export_encoder_ = VideoEncoder::create({
        output_path, audio_path_,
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
        if (entry.auto_cb->isChecked())
            entry.apply(entry.widget->value_at(pos_t));
    }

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
    faded.beat_env             = beat_envelope(time_s);

    preview_widget_->set_frame_data(frame, faded);

    if (cinematic_enabled_ && analysis_.duration > 0.f) {
        const float t    = std::clamp(time_s / analysis_.duration, 0.f, 1.f);
        const float zoom = 1.f + cinematic_zoom_amount_ * t;
        const float px   = (0.5f - cinematic_target_x_) * (zoom - 1.f) / zoom;
        const float py   = (0.5f - cinematic_target_y_) * (zoom - 1.f) / zoom;
        preview_widget_->set_cinematic(zoom, px, py);
    } else {
        preview_widget_->set_cinematic(1.f, 0.f, 0.f);
    }

    if (has_video_ && video_duration_ms_ > 0) {
        const auto seek_ms = static_cast<qint64>(time_s * 1000.) % video_duration_ms_;
        export_waiting_for_frame_ = true;
        video_player_->setPosition(seek_ms);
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

void App::export_cleanup() {
    export_waiting_for_frame_ = false;
    preview_widget_->set_exporting(false);
    preview_widget_->setFixedColorBufferSize(QSize());

    if (export_was_playing_) {
        media_player_->play();
        if (has_video_) video_player_->play();
    }

    export_encoder_.reset();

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
    root["audio_path"] = audio_path_;
    root["image_path"] = image_path_;
    root["video_path"] = video_path_;
    root["warp_scale"] = warp_scale_slider_->value();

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

        effects.append(fx);
    }
    root["effects"] = effects;

    {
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
        root["watercolor_setup"] = QJsonObject{{"enabled", watercolor_enabled_cb_->isChecked()}};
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
    for (auto& x : fx_extras_) {
        x.auto_cb->setChecked(false);
        x.lane->set_points({});
        x.slider->setValue(x.def);
    }

    QString image = root["image_path"].toString();
    QString video = root["video_path"].toString();
    QString audio = root["audio_path"].toString();

    if (!video.isEmpty())
        load_video(video);
    else if (!image.isEmpty())
        load_image(image);

    if (!audio.isEmpty())
        load_audio(audio);

    warp_scale_slider_->setValue(root["warp_scale"].toInt(100));

    auto json_to_points = [](const QJsonArray& arr) -> std::vector<ControlPoint> {
        std::vector<ControlPoint> pts;
        for (const auto& v : arr) {
            auto pt = v.toObject();
            pts.push_back({float(pt["time"].toDouble()), float(pt["position"].toDouble())});
        }
        return pts;
    };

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
        watercolor_enabled_cb_->setChecked(root["watercolor_setup"].toObject()["enabled"].toBool());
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

    if (root.contains("cinematic")) {
        auto cin = root["cinematic"].toObject();
        cinematic_zoom_slider_->setValue(cin["zoom"].toInt(50));
        cinematic_target_widget_->set_target(
            QPointF(cin["target_x"].toDouble(0.5), cin["target_y"].toDouble(0.5)));
        cinematic_reverse_checkbox_->setChecked(cin["reversed"].toBool());
        cinematic_checkbox_->setChecked(cin["enabled"].toBool());
    }

    project_path_ = path;
    setWindowTitle("kaos::reactor - " + QFileInfo(path).baseName());
    statusBar()->showMessage("Opened: " + path);

    update_time_label(static_cast<int>(media_player_->position()));
}

void App::open_3d_asset() {
    QString path = QFileDialog::getOpenFileName(this, "Open 3D Asset", {},
        "3D Assets (*.gltf *.glb *.obj)",
        nullptr, QFileDialog::DontUseNativeDialog);
    if (!path.isEmpty())
        load_3d_asset(path);
}

void App::load_3d_asset(const QString& path) {
    if (scene_watcher_->isRunning()) {
        statusBar()->showMessage("Scene load already in progress...");
        return;
    }
    statusBar()->showMessage("Loading 3D asset: " + QFileInfo(path).fileName() + "...");
    auto future = QtConcurrent::run([p = path]() -> Scene3D {
        return SceneLoader::load(p);
    });
    scene_watcher_->setFuture(future);
}

void App::on_scene_loaded() {
    Scene3D scene = scene_watcher_->result();
    if (scene.meshes.empty()) {
        statusBar()->showMessage("Failed to load 3D asset.");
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
            auto set_block = [](QSlider* s, int v) {
                if (!s) return;
                s->blockSignals(true); s->setValue(v); s->blockSignals(false);
            };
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
    statusBar()->showMessage("Loaded: " + name);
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
    auto* eye_btn = new QPushButton("◉");
    eye_btn->setFlat(true);
    eye_btn->setFixedSize(20, 20);
    eye_btn->setStyleSheet(kEyeOnStyle);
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

void App::push_particle_effects() {
    preview_widget_->set_particle_effects(particle_effects_);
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
        auto* row = new QWidget();
        auto* rl  = new QHBoxLayout(row);
        rl->setContentsMargins(0, 0, 0, 0);
        rl->setSpacing(3);
        auto* lbl = new QLabel(label_txt);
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
        rl->addWidget(lbl);
        rl->addWidget(sl, 1);
        if (edit) rl->addWidget(edit);
        layout->addWidget(row);
        connect(sl, &QSlider::valueChanged, ptl_body_, [setter, push](int v) {
            setter(float(v));
            push();
        });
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

        // Auto toggled → show/hide lane; disable swatch when auto is on.
        connect(auto_cb, &QCheckBox::toggled, this, [swatch, clane](bool on) {
            clane->setVisible(on);
            swatch->setEnabled(!on);
        });

        // Lane changed → immediately apply to backing array.
        connect(clane, &ColorAutoLaneWidget::lane_changed, this, [this, idx, rgba,
                                                                    swatch, clane,
                                                                    auto_cb,
                                                                    update_swatch]() mutable {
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
    };

    add_color_row("COLOR A", pp.color_a,
                  QString("Ptl %1 Color A").arg(idx + 1));
    add_color_row("COLOR B", pp.color_b,
                  QString("Ptl %1 Color B").arg(idx + 1));

    sub_hdr("POSITION");
    add_row("X", -100, 100, int(pp.pos_x), 1.0, 0,
        [this, idx](float v) { particle_effects_[idx].pos_x = v; });
    add_row("Y", -100, 100, int(pp.pos_y), 1.0, 0,
        [this, idx](float v) { particle_effects_[idx].pos_y = v; });
    add_row("Z", -100, 100, int(pp.pos_z), 1.0, 0,
        [this, idx](float v) { particle_effects_[idx].pos_z = v; });

    sub_hdr("ROTATION");
    add_row("Pitch", -180, 180, int(pp.pitch), 1.0, 0,
        [this, idx](float v) { particle_effects_[idx].pitch = v; });
    add_row("Yaw",   -180, 180, int(pp.yaw),   1.0, 0,
        [this, idx](float v) { particle_effects_[idx].yaw = v; });
    add_row("Roll",  -180, 180, int(pp.roll),  1.0, 0,
        [this, idx](float v) { particle_effects_[idx].roll = v; });

    ptl_detail_->layout()->addWidget(ptl_body_);
    // Force geometry propagation so the scroll area sees the new content height.
    ptl_detail_->adjustSize();
    ptl_detail_->updateGeometry();
}

} // namespace kaos::reactor
