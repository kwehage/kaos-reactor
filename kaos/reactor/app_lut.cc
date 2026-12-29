// LUT effect: a .cube file, or a table matched to a reference picture dropped on the
// LUT panel.
#include "kaos/reactor/app.h"

#include "kaos/reactor/layer_decoder.h"
#include "kaos/reactor/lut_match.h"
#include "kaos/reactor/media_timeline_widget.h"
#include "kaos/reactor/preview_widget.h"

#include <QBuffer>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QMediaPlayer>
#include <QMimeData>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QSet>
#include <QSlider>
#include <QStatusBar>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <functional>

namespace kaos::reactor {

static constexpr int kMatchLutSize = 33;

static bool IsVideoPath(const QString& path) {
    static const QSet<QString> exts{"mp4", "mkv", "avi", "mov", "webm", "wmv"};
    return exts.contains(QFileInfo(path).suffix().toLower());
}

static bool IsImagePath(const QString& path) {
    static const QSet<QString> exts{"png", "jpg", "jpeg", "bmp", "tiff", "tif", "webp"};
    return exts.contains(QFileInfo(path).suffix().toLower());
}

// Takes a picture or video dropped on the LUT panel: a file from outside, or an item
// dragged from the media staging box.
class LutDropFilter : public QObject {
public:
    using Handler = std::function<void(const QString&, bool)>;

    LutDropFilter(QObject* parent, Handler handler)
        : QObject(parent), handler_(std::move(handler)) {}

    bool eventFilter(QObject* /*obj*/, QEvent* event) override {
        if (event->type() == QEvent::DragEnter || event->type() == QEvent::DragMove) {
            auto* e = static_cast<QDragMoveEvent*>(event);
            if (Accepts(e->mimeData())) {
                e->acceptProposedAction();
                return true;
            }
        } else if (event->type() == QEvent::Drop) {
            auto* e = static_cast<QDropEvent*>(event);
            const QMimeData* md = e->mimeData();
            if (md->hasFormat(kMediaMimeType)) {
                const QString payload = QString::fromUtf8(md->data(kMediaMimeType));
                const int nl = payload.indexOf('\n');
                if (nl > 0) handler_(payload.left(nl), payload.mid(nl + 1).trimmed() == "1");
                e->acceptProposedAction();
                return true;
            }
            for (const QUrl& url : md->urls()) {
                const QString path = url.toLocalFile();
                if (IsImagePath(path) || IsVideoPath(path)) {
                    handler_(path, IsVideoPath(path));
                    e->acceptProposedAction();
                    return true;
                }
            }
        }
        return false;
    }

private:
    static bool Accepts(const QMimeData* md) {
        if (md->hasFormat(kMediaMimeType)) return true;
        for (const QUrl& url : md->urls()) {
            const QString path = url.toLocalFile();
            if (IsImagePath(path) || IsVideoPath(path)) return true;
        }
        return false;
    }

    Handler handler_;
};

// Frames from across a video, tiled into one picture.
static QImage VideoSamples(const QString& path) {
    LayerDecoder dec;
    if (!dec.open(path, 320)) return {};
    const int count = 8;
    std::vector<QImage> frames;
    for (int i = 0; i < count; ++i) {
        const QImage f = dec.frame_at(dec.duration_ms() * (i + 0.5) / count);
        if (!f.isNull()) frames.push_back(f);
    }
    if (frames.empty()) return {};
    const int w = frames[0].width(), h = frames[0].height(), cols = 4;
    const int rows = (int(frames.size()) + cols - 1) / cols;
    QImage tiled(w * std::min<int>(cols, int(frames.size())), h * rows, QImage::Format_RGB888);
    tiled.fill(Qt::black);
    QPainter p(&tiled);
    for (size_t i = 0; i < frames.size(); ++i)
        p.drawImage(QRect(int(i % cols) * w, int(i / cols) * h, w, h), frames[i]);
    p.end();
    // Only the frames, not black padding, when they do not fill the last row.
    if (frames.size() % cols != 0 && rows > 1) tiled = tiled.copy(0, 0, w * cols, h * (rows - 1));
    return tiled;
}

void App::build_lut_panel(QVBoxLayout* rows_l, QWidget* drop_target) {
    const char* btn = "QPushButton { color:#ccc; font-size:11px; padding: 2px 6px; }";
    auto* row = new QHBoxLayout();
    auto* load = new QPushButton("Load .cube");
    load->setStyleSheet(btn);
    load->setToolTip("A 3D LUT from a .cube file (a grading tool's export).");
    lut_label_ = new QLabel("No LUT");
    lut_label_->setStyleSheet("color: #888; font-size: 11px;");
    lut_label_->setWordWrap(true);   // a long reference name must not widen the panel
    lut_label_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    row->addWidget(load);
    row->addWidget(lut_label_, 1);
    rows_l->addLayout(row);

    auto* ref_row = new QHBoxLayout();
    auto* pick = new QPushButton("Reference picture…");
    pick->setStyleSheet(btn);
    pick->setToolTip("Matches the colours of the media to a picture (or to frames across a "
                     "video). Or drop one on this panel, from the file manager or the media box.");
    lut_rematch_btn_ = new QPushButton("Re-match");
    lut_rematch_btn_->setStyleSheet(btn);
    lut_rematch_btn_->setToolTip("Matches the reference again, to the media frame showing now.");
    lut_save_btn_ = new QPushButton("Save .cube…");
    lut_save_btn_->setStyleSheet(btn);
    lut_save_btn_->setToolTip("Saves the table as a .cube file, for this or another program.");
    // Two rows, so the buttons fit the panel.
    ref_row->addWidget(pick, 1);
    rows_l->addLayout(ref_row);
    auto* ref_row2 = new QHBoxLayout();
    ref_row2->addWidget(lut_rematch_btn_, 1);
    ref_row2->addWidget(lut_save_btn_, 1);
    rows_l->addLayout(ref_row2);

    auto* match_row = new QHBoxLayout();
    auto* match_label = new QLabel("Match");
    match_label->setFixedWidth(72);
    match_label->setStyleSheet("color: #aaa; font-size: 11px;");
    lut_match_slider_ = new QSlider(Qt::Horizontal);
    lut_match_slider_->setRange(0, 100);
    lut_match_slider_->setValue(100);
    lut_match_slider_->setStyleSheet(
        "QSlider::groove:horizontal { background: #2a2a2a; height: 3px; border-radius: 1px; }"
        "QSlider::sub-page:horizontal { background: #777; height: 3px; border-radius: 1px; }"
        "QSlider::handle:horizontal { background: #999; width: 10px; height: 10px;"
        "  margin: -4px 0; border-radius: 5px; }"
        "QSlider::handle:horizontal:hover { background: #bbb; }");
    lut_match_slider_->setToolTip("How far the colours move toward the reference (mixed in "
                                  "Oklab, so half way is a believable grade, not a cross-fade).");
    auto* match_value = new QLabel("100%");
    match_value->setFixedWidth(34);
    match_value->setStyleSheet("color: #888; font-size: 11px;");
    match_row->addWidget(match_label);
    match_row->addWidget(lut_match_slider_, 1);
    match_row->addWidget(match_value);
    rows_l->addLayout(match_row);

    auto* thumbs = new QHBoxLayout();
    lut_ref_thumb_ = new QLabel("Drop a\nreference\npicture");
    lut_ref_thumb_->setAlignment(Qt::AlignCenter);
    lut_ref_thumb_->setFixedSize(72, 54);
    lut_ref_thumb_->setStyleSheet("color: #666; font-size: 10px; border: 1px dashed #444;");
    lut_ref_thumb_->setToolTip("The reference picture.");
    lut_preview_ = new QLabel();
    lut_preview_->setFixedHeight(54);
    // The preview is drawn to fit; its pixmap must not set the panel's width.
    lut_preview_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    lut_preview_->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    lut_preview_->setStyleSheet("color: #666; font-size: 10px;");
    lut_preview_->setToolTip("The media frame before (left) and after (right) the table.");
    thumbs->addWidget(lut_ref_thumb_);
    thumbs->addWidget(lut_preview_, 1);
    rows_l->addLayout(thumbs);

    lut_rematch_btn_->setEnabled(false);
    lut_save_btn_->setEnabled(false);
    lut_match_slider_->setEnabled(false);

    connect(load, &QPushButton::clicked, this, [this]() {
        const QString path = QFileDialog::getOpenFileName(
            this, "Load LUT", QFileInfo(lut_path_).absolutePath(), "3D LUT (*.cube)");
        if (!path.isEmpty()) load_lut(path);
    });
    connect(pick, &QPushButton::clicked, this, [this]() {
        const QString path = QFileDialog::getOpenFileName(
            this, "Reference picture", QFileInfo(lut_ref_path_).absolutePath(),
            "Pictures and videos (*.png *.jpg *.jpeg *.bmp *.tif *.tiff *.webp *.mp4 *.mkv *.mov "
            "*.webm *.avi *.wmv)");
        if (!path.isEmpty()) set_lut_reference(path, IsVideoPath(path));
    });
    connect(lut_rematch_btn_, &QPushButton::clicked, this, [this]() { rematch_lut(); });
    connect(lut_save_btn_, &QPushButton::clicked, this, [this]() { save_lut_cube(); });
    connect(lut_match_slider_, &QSlider::valueChanged, this, [this, match_value](int v) {
        match_value->setText(QString("%1%").arg(v));
        lut_match_amount_ = float(v) / 100.f;
        apply_lut_match();
    });

    if (drop_target) {
        drop_target->setAcceptDrops(true);
        drop_target->installEventFilter(new LutDropFilter(
            drop_target, [this](const QString& path, bool is_video) { set_lut_reference(path, is_video); }));
    }
}

void App::load_lut(const QString& path) {
    std::vector<float> rgba;
    int     size = 0;
    QString error;
    if (!ReadCubeLut(path, rgba, size, error)) {
        statusBar()->showMessage("LUT: " + error);
        return;
    }
    clear_lut();
    lut_path_ = path;
    lut_label_->setText(QString("%1 (%2³)").arg(QFileInfo(path).fileName()).arg(size));
    lut_table_ = std::move(rgba);
    lut_size_  = size;
    lut_save_btn_->setEnabled(true);
    preview_widget_->set_lut(lut_table_, lut_size_);
    apply_lut_match();   // the before/after preview
}

void App::clear_lut() {
    lut_path_.clear();
    lut_table_.clear();
    lut_size_ = 0;
    lut_match_full_.clear();
    lut_ref_path_.clear();
    lut_ref_image_ = QImage();
    lut_label_->setText("No LUT");
    lut_ref_thumb_->setPixmap(QPixmap());
    lut_ref_thumb_->setText("Drop a\nreference\npicture");
    lut_preview_->setPixmap(QPixmap());
    lut_rematch_btn_->setEnabled(false);
    lut_save_btn_->setEnabled(false);
    lut_match_slider_->setEnabled(false);
    preview_widget_->set_lut({}, 0);
}

QImage App::current_media_frame() {
    const ActiveMedia m = media_timeline_->media_at(media_current_t());
    const int idx = m.b >= 0 && m.alpha >= 0.5f ? m.b : m.a;
    if (idx < 0) return {};
    return media_still_for_clip(media_timeline_->clips()[size_t(idx)]);
}

void App::set_lut_reference(const QString& path, bool is_video) {
    QImage ref = is_video ? VideoSamples(path) : QImage(path);
    if (ref.isNull()) {
        statusBar()->showMessage("LUT: could not read " + QFileInfo(path).fileName());
        return;
    }
    // A copy no bigger than the matcher reads, which is also what the project keeps.
    if (ref.width() > 256 || ref.height() > 256)
        ref = ref.scaled(256, 256, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    clear_lut();
    lut_ref_path_  = path;
    lut_ref_image_ = ref.convertToFormat(QImage::Format_RGB888);
    lut_ref_thumb_->setText(QString());
    lut_ref_thumb_->setPixmap(QPixmap::fromImage(
        lut_ref_image_.scaled(lut_ref_thumb_->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation)));
    lut_ref_thumb_->setToolTip(path);
    rematch_lut();
}

void App::rematch_lut() {
    if (lut_ref_image_.isNull()) return;
    const QImage frame = current_media_frame();
    if (frame.isNull()) {
        statusBar()->showMessage("LUT: add a picture or video to the media lane to match the reference to.");
        return;
    }
    lut_match_full_ = MatchLut(frame, lut_ref_image_, kMatchLutSize);
    lut_size_       = kMatchLutSize;
    lut_label_->setText(QString("Matched to %1 (%2³)").arg(QFileInfo(lut_ref_path_).fileName()).arg(lut_size_));
    lut_rematch_btn_->setEnabled(true);
    lut_save_btn_->setEnabled(true);
    lut_match_slider_->setEnabled(true);
    apply_lut_match();
    statusBar()->showMessage("LUT: colours matched to " + QFileInfo(lut_ref_path_).fileName()
                             + " (turn on LUT in 2D EFFECTS to see it).", 4000);
}

void App::apply_lut_match() {
    if (!lut_match_full_.empty()) {
        lut_table_ = BlendLut(lut_match_full_, lut_size_, lut_match_amount_);
        preview_widget_->set_lut(lut_table_, lut_size_);
    }
    if (lut_table_.empty()) {
        lut_preview_->setPixmap(QPixmap());
        return;
    }
    const QImage frame = current_media_frame();
    if (frame.isNull()) return;
    const QImage before = frame.scaled(QSize(76, lut_preview_->height()), Qt::KeepAspectRatio,
                                       Qt::SmoothTransformation)
                              .convertToFormat(QImage::Format_RGB888);
    const QImage after = ApplyLut(before, lut_table_, lut_size_);
    QImage both(before.width() * 2 + 2, before.height(), QImage::Format_RGB888);
    both.fill(QColor(40, 40, 40));
    QPainter p(&both);
    p.drawImage(0, 0, before);
    p.drawImage(before.width() + 2, 0, after);
    p.end();
    lut_preview_->setPixmap(QPixmap::fromImage(both));
}

void App::save_lut_cube() {
    if (lut_table_.empty()) return;
    QString name = lut_ref_path_.isEmpty() ? QFileInfo(lut_path_).completeBaseName()
                                           : QFileInfo(lut_ref_path_).completeBaseName() + "_match";
    const QString dir = QFileInfo(lut_ref_path_.isEmpty() ? lut_path_ : lut_ref_path_).absolutePath();
    const QString path = QFileDialog::getSaveFileName(this, "Save LUT", dir + "/" + name + ".cube",
                                                      "3D LUT (*.cube)");
    if (path.isEmpty()) return;
    QString error;
    if (!WriteCubeLut(path, lut_table_, lut_size_, QFileInfo(path).completeBaseName(), error))
        statusBar()->showMessage("LUT: " + error);
    else
        statusBar()->showMessage("LUT saved to " + path, 4000);
}

QJsonObject App::lut_to_json() const {
    QJsonObject o{{"path", lut_path_}};
    if (!lut_match_full_.empty()) {
        QByteArray png;
        QBuffer    buf(&png);
        buf.open(QIODevice::WriteOnly);
        lut_ref_image_.save(&buf, "PNG");
        o["match"] = QJsonObject{
            {"reference", lut_ref_path_},
            {"reference_image", QString::fromLatin1(png.toBase64())},
            {"amount", double(lut_match_amount_)},
            {"size", lut_size_},
            {"table", QString::fromLatin1(PackLut(lut_match_full_, lut_size_))},
        };
    } else if (!lut_ref_path_.isEmpty()) {
        // A reference picked before any picture was on the media lane: matched on load.
        o["reference"] = lut_ref_path_;
    }
    return o;
}

void App::lut_from_json(const QJsonObject& o) {
    clear_lut();
    const QJsonObject m = o["match"].toObject();
    if (!m.isEmpty()) {
        const int size = m["size"].toInt();
        std::vector<float> full = UnpackLut(m["table"].toString().toLatin1(), size);
        if (!full.empty()) {
            lut_ref_path_ = m["reference"].toString();
            lut_ref_image_ = QImage::fromData(QByteArray::fromBase64(m["reference_image"].toString().toLatin1()), "PNG")
                                 .convertToFormat(QImage::Format_RGB888);
            if (!lut_ref_image_.isNull()) {
                lut_ref_thumb_->setText(QString());
                lut_ref_thumb_->setPixmap(QPixmap::fromImage(lut_ref_image_.scaled(
                    lut_ref_thumb_->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation)));
                lut_ref_thumb_->setToolTip(lut_ref_path_);
            }
            lut_match_full_   = std::move(full);
            lut_size_         = size;
            lut_match_amount_ = float(std::clamp(m["amount"].toDouble(1.0), 0.0, 1.0));
            lut_match_slider_->setValue(int(std::lround(lut_match_amount_ * 100.f)));
            lut_label_->setText(QString("Matched to %1 (%2³)").arg(QFileInfo(lut_ref_path_).fileName()).arg(size));
            lut_rematch_btn_->setEnabled(!lut_ref_image_.isNull());
            lut_save_btn_->setEnabled(true);
            lut_match_slider_->setEnabled(true);
            apply_lut_match();
            return;
        }
    }
    const QString path = o["path"].toString();
    if (!path.isEmpty() && QFileInfo::exists(path)) load_lut(path);
    const QString ref = o["reference"].toString();
    if (!ref.isEmpty() && QFileInfo::exists(ref)) set_lut_reference(ref, IsVideoPath(ref));
}

} // namespace kaos::reactor
