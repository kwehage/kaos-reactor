// Project round trip. A window gets a song, pictures, a LUT file, a mesh, a
// primitive, a splat scene, the environment, particle effects, layer clips and a
// HUD text file; then every control in it (sliders, combo boxes, checkboxes, spin
// boxes, text fields, colour swatches, automation lanes, the cinematic target) is
// set to a value other than its default. The project is saved, loaded into a new
// window, and every control compared; the reloaded project is saved again and
// must give the same file. Each control that does not survive is one failure.

#include "kaos/reactor/app.h"
#include "kaos/reactor/automation_lane_widget.h"
#include "kaos/reactor/cinematic_target_widget.h"
#include "kaos/reactor/color_auto_lane_widget.h"
#include "kaos/reactor/media_timeline_widget.h"

#include <QAbstractButton>
#include <QAbstractSlider>
#include <QApplication>
#include <QColorDialog>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMap>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QSpinBox>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTimer>

#include <gtest/gtest.h>
#include <sndfile.h>

#include <cmath>
#include <cstdio>
#include <set>
#include <string>
#include <vector>

namespace kaos::reactor::test {

class RoundTrip {
public:
    explicit RoundTrip(const QString& dir) : dir_(dir) {}
    // Builds the first window, saves, loads the second and saves again.
    void Run();

    // Controls that came back different (or not at all), one line each.
    QStringList control_failures;
    // Differences between the first save and the save of the reloaded project.
    QStringList json_failures;
    int         controls_checked{0};
    QString     first_json, second_json;
    QStringList fixtures;   // the external files the project must name

private:
    // ── Fixtures ──
    void WriteFixtures();
    QString Path(const char* name) const { return dir_ + "/" + name; }

    // ── Dialogs: colours get a new value, pickers a row, the rest are closed ──
    void HandleModal();

    // ── Controls ──
    static bool IsInput(QWidget* w);
    static bool IsSwatch(QWidget* w);
    static bool IsEye(QWidget* w);
    static bool AppLevel(QWidget* w);
    static QString Key(QWidget* w, QWidget* root);
    static QString Describe(QWidget* w);
    static QString Value(QWidget* w);
    void Change(QWidget* w);
    std::vector<QListWidget*> Lists(App& app);
    void Settle(int ms);

    // Sets every control of `app`, under every selectable list row.
    void SetAll(App& app);
    // Every control's value, under every list row, keyed by context and widget.
    QMap<QString, QString> Snapshot(App& app);
    QString Context(QListWidget* list, int row);

    QString dir_;
    int     change_{0};
    int     color_{0};
    std::vector<int> picker_rows_;
    QMap<QWidget*, QString> descriptions_;
    QMap<QListWidget*, QString> list_names_;
    QMap<QWidget*, bool> initial_;
};

// ── Fixtures ─────────────────────────────────────────────────────────────────

void RoundTrip::WriteFixtures() {
    // A 4 s song: a tone with a click every half second, so there are hits.
    {
        const int sr = 44100, n = sr * 4;
        std::vector<float> s(size_t(n) * 2);
        for (int i = 0; i < n; ++i) {
            const double t = double(i) / sr;
            float v = float(0.2 * std::sin(2.0 * M_PI * 110.0 * t));
            if (std::fmod(t, 0.5) < 0.01) v += 0.7f * float(std::sin(2.0 * M_PI * 2000.0 * t));
            s[size_t(i) * 2] = s[size_t(i) * 2 + 1] = v;
        }
        SF_INFO info{};
        info.samplerate = sr;
        info.channels   = 2;
        info.format     = SF_FORMAT_WAV | SF_FORMAT_PCM_16;
        SNDFILE* f = sf_open(Path("song.wav").toUtf8().constData(), SFM_WRITE, &info);
        sf_writef_float(f, s.data(), n);
        sf_close(f);
    }
    for (const char* name : {"picture_a.png", "picture_b.png", "layer.png", "reference.png"}) {
        QImage img(96, 64, QImage::Format_RGB32);
        QPainter g(&img);
        const int h = int(qHash(QByteArray(name)) % 360);
        for (int x = 0; x < 96; ++x)
            g.fillRect(x, 0, 1, 64, QColor::fromHsv((h + x * 2) % 360, 200, 60 + x * 2));
        g.end();
        img.save(Path(name));
    }
    {
        QFile f(Path("look.cube"));
        f.open(QIODevice::WriteOnly);
        f.write("LUT_3D_SIZE 2\n");
        for (int b = 0; b < 2; ++b)
            for (int g = 0; g < 2; ++g)
                for (int r = 0; r < 2; ++r)
                    f.write(QString("%1 %2 %3\n").arg(r * 0.9).arg(g * 0.8 + 0.1).arg(b).toUtf8());
    }
    {
        QFile f(Path("shape.obj"));
        f.open(QIODevice::WriteOnly);
        f.write("v 0 0 0\nv 1 0 0\nv 0 1 0\nv 0 0 1\nf 1 2 3\nf 1 3 4\nf 1 4 2\nf 2 4 3\n");
    }
    {
        // Eight Gaussians in the .splat layout (32 bytes each).
        QFile f(Path("scene.splat"));
        f.open(QIODevice::WriteOnly);
        for (int i = 0; i < 8; ++i) {
            const float pos[3]   = {float(i & 1), float((i >> 1) & 1), float(i >> 2)};
            const float scale[3] = {0.1f, 0.1f, 0.1f};
            const uchar rgba[4]  = {200, uchar(30 * i), 90, 255};
            const uchar rot[4]   = {255, 128, 128, 128};
            f.write(reinterpret_cast<const char*>(pos), sizeof(pos));
            f.write(reinterpret_cast<const char*>(scale), sizeof(scale));
            f.write(reinterpret_cast<const char*>(rgba), 4);
            f.write(reinterpret_cast<const char*>(rot), 4);
        }
    }
    {
        QFile f(Path("hud.txt"));
        f.open(QIODevice::WriteOnly);
        for (int i = 0; i < 40; ++i)
            f.write(QString("Line %1 of the HUD text file.\n").arg(i).toUtf8());
    }
}

// ── Dialogs ──────────────────────────────────────────────────────────────────

void RoundTrip::HandleModal() {
    QWidget* m = QApplication::activeModalWidget();
    if (!m) return;
    if (auto* cd = qobject_cast<QColorDialog*>(m)) {
        ++color_;
        cd->setCurrentColor(QColor::fromHsv((color_ * 47) % 360, 180, 210, 230));
        cd->accept();
        return;
    }
    if (auto* fd = qobject_cast<QFileDialog*>(m)) {
        // Each loader gets its fixture, by what the dialog asks for.
        const QString f = fd->nameFilters().join(' ') + " " + fd->windowTitle();
        const QString pick = f.contains("*.cube")   ? Path("look.cube")
                           : f.contains("Text")     ? Path("hud.txt")
                           : f.contains("Reference") ? Path("reference.png")
                                                     : QString();
        if (pick.isEmpty() || fd->acceptMode() != QFileDialog::AcceptOpen) {
            fd->reject();
            return;
        }
        // QFileDialog::accept() checks the typed name against its directory model,
        // which offscreen may not have read yet; done() returns the selection as is.
        fd->selectFile(pick);
        if (auto* name = fd->findChild<QLineEdit*>("fileNameEdit")) name->setText(pick);
        static_cast<QDialog*>(fd)->done(QDialog::Accepted);
        return;
    }
    auto* dlg = qobject_cast<QDialog*>(m);
    const QList<QListWidget*> lists = m->findChildren<QListWidget*>();
    if (dlg && lists.size() == 1 && !picker_rows_.empty()) {
        lists[0]->setCurrentRow(picker_rows_.front());
        picker_rows_.erase(picker_rows_.begin());
        dlg->accept();
        return;
    }
    if (dlg) dlg->reject();
    else     m->close();
}

// ── Controls ─────────────────────────────────────────────────────────────────

// The visibility button of an asset list entry.
bool RoundTrip::IsEye(QWidget* w) {
    auto* b = qobject_cast<QPushButton*>(w);
    return b && !b->isCheckable() &&
           (b->text() == QString::fromUtf8("\u25c9") || b->text() == QString::fromUtf8("\u25cb"));
}

bool RoundTrip::IsSwatch(QWidget* w) {
    auto* b = qobject_cast<QPushButton*>(w);
    return b && !b->isCheckable() && b->text().isEmpty() &&
           b->styleSheet().contains("background");
}

bool RoundTrip::IsInput(QWidget* w) {
    if (qobject_cast<QScrollBar*>(w)) return false;
    // Line edits inside spin boxes and combo boxes are covered by those.
    if (qobject_cast<QLineEdit*>(w) &&
        (qobject_cast<QAbstractSpinBox*>(w->parentWidget()) ||
         qobject_cast<QComboBox*>(w->parentWidget())))
        return false;
    if (auto* b = qobject_cast<QAbstractButton*>(w)) {
        // Section headers only fold the panel.
        if (b->text().startsWith(QString::fromUtf8("\u25b8")) || b->text().startsWith(QString::fromUtf8("\u25be")))
            return false;
        // Buttons that start an action on the picture, and the editing view
        // (camera or world), which are not settings of the project.
        if (b->text() == "Pick Focus") return false;
        if (b->text() == QString::fromUtf8("\U0001F4F7") || b->text() == QString::fromUtf8("\U0001F30D"))
            return false;
        return b->isCheckable() || IsSwatch(w) || IsEye(w);
    }
    return qobject_cast<QAbstractSlider*>(w) || qobject_cast<QComboBox*>(w) ||
           qobject_cast<QAbstractSpinBox*>(w) || qobject_cast<QLineEdit*>(w) ||
           qobject_cast<QPlainTextEdit*>(w) || qobject_cast<AutomationLaneWidget*>(w) ||
           qobject_cast<ColorAutoLaneWidget*>(w) || qobject_cast<CinematicTargetWidget*>(w);
}

// Settings of the application rather than the project: Preferences → Graphics.
bool RoundTrip::AppLevel(QWidget* w) {
    for (QWidget* p = w; p; p = p->parentWidget()) {
        auto* tabs = qobject_cast<QTabWidget*>(p->parentWidget() ? p->parentWidget()->parentWidget()
                                                                 : nullptr);
        if (tabs) {
            const int i = tabs->indexOf(p);
            if (i >= 0 && tabs->tabText(i) == "Graphics") return true;
        }
        if (auto* d = qobject_cast<QDialog*>(p); d && d->windowTitle() != "Preferences")
            return true;   // a transient dialog
    }
    return false;
}

QString RoundTrip::Key(QWidget* w, QWidget* root) {
    // An eye button by the name beside it: list rows are made in load order.
    if (IsEye(w) && w->parentWidget()) {
        QStringList names;
        for (QLabel* l : w->parentWidget()->findChildren<QLabel*>()) names << l->text();
        return "eye of " + names.join(' ');
    }
    QStringList parts;
    for (QWidget* p = w; p && p != root; p = p->parentWidget()) {
        QWidget* parent = p->parentWidget();
        int index = 0;
        if (parent)
            for (QObject* c : parent->children()) {
                if (c == p) break;
                if (c->metaObject() == p->metaObject()) ++index;
            }
        parts.prepend(QString("%1[%2]").arg(p->metaObject()->className()).arg(index));
    }
    return parts.join('/');
}

// The label beside a control, for the report.
QString RoundTrip::Describe(QWidget* w) {
    if (auto* b = qobject_cast<QAbstractButton*>(w); b && !b->text().isEmpty())
        return "\"" + b->text() + "\"";
    if (auto* a = qobject_cast<AutomationLaneWidget*>(w)) return "lane \"" + a->label() + "\"";
    if (auto* c = qobject_cast<ColorAutoLaneWidget*>(w)) return "colour lane \"" + c->label() + "\"";
    QString label;
    for (QWidget* p = w; p && label.isEmpty(); p = p->parentWidget()) {
        QWidget* parent = p->parentWidget();
        if (!parent) break;
        QLabel* before = nullptr;
        for (QObject* c : parent->children()) {
            if (c == p) break;
            if (auto* l = qobject_cast<QLabel*>(c); l && !l->text().isEmpty()) before = l;
        }
        if (before) label = before->text();
    }
    if (!w->toolTip().isEmpty()) label += " (" + w->toolTip().section('\n', 0, 0).left(60) + ")";
    return QString(w->metaObject()->className()) + " \"" + label + "\"";
}

QString RoundTrip::Value(QWidget* w) {
    if (auto* s = qobject_cast<QAbstractSlider*>(w)) return QString::number(s->value());
    if (auto* c = qobject_cast<QComboBox*>(w)) return QString::number(c->currentIndex()) + " " + c->currentText();
    if (auto* s = qobject_cast<QSpinBox*>(w)) return QString::number(s->value());
    if (auto* s = qobject_cast<QDoubleSpinBox*>(w)) return QString::number(s->value());
    if (auto* l = qobject_cast<QLineEdit*>(w)) return l->text();
    if (auto* t = qobject_cast<QPlainTextEdit*>(w)) return t->toPlainText();
    if (IsSwatch(w)) return w->styleSheet();
    if (IsEye(w)) return qobject_cast<QPushButton*>(w)->text();
    if (auto* b = qobject_cast<QAbstractButton*>(w)) return b->isChecked() ? "on" : "off";
    if (auto* a = qobject_cast<AutomationLaneWidget*>(w)) {
        QStringList pts;
        for (const auto& p : a->points()) pts << QString("%1:%2").arg(p.t, 0, 'f', 3).arg(p.v, 0, 'f', 3);
        return pts.join(' ');
    }
    if (auto* c = qobject_cast<ColorAutoLaneWidget*>(w)) {
        QStringList kf;
        for (const auto& k : c->keyframes()) kf << QString("%1:%2").arg(k.t, 0, 'f', 3).arg(k.color.name(QColor::HexArgb));
        return kf.join(' ');
    }
    if (auto* c = qobject_cast<CinematicTargetWidget*>(w))
        return QString("%1,%2").arg(c->target().x(), 0, 'f', 3).arg(c->target().y(), 0, 'f', 3);
    return {};
}

void RoundTrip::Change(QWidget* w) {
    ++change_;
    const double f = 0.2 + 0.6 * std::fmod(change_ * 0.618034, 1.0);
    if (auto* s = qobject_cast<QAbstractSlider*>(w)) {
        int v = s->minimum() + int(std::lround(f * (s->maximum() - s->minimum())));
        if (v == s->value()) v = v < s->maximum() ? v + 1 : v - 1;
        s->setValue(v);
    } else if (auto* c = qobject_cast<QComboBox*>(w)) {
        if (c->count() > 1) c->setCurrentIndex((c->currentIndex() + 1 + change_ % (c->count() - 1)) % c->count());
    } else if (auto* s = qobject_cast<QSpinBox*>(w)) {
        int v = s->minimum() + int(std::lround(f * (s->maximum() - s->minimum())));
        if (v == s->value()) v = v < s->maximum() ? v + 1 : v - 1;
        s->setValue(v);
    } else if (auto* s = qobject_cast<QDoubleSpinBox*>(w)) {
        s->setValue(s->minimum() + f * (s->maximum() - s->minimum()));
    } else if (auto* l = qobject_cast<QLineEdit*>(w)) {
        if (l->isReadOnly()) return;
        // Gradient stops need their own syntax; any other field takes a word.
        const bool stops = l->text().contains('@') || l->toolTip().contains("#rrggbb");
        l->setText(stops ? QString("#102030@0,#%1@0.5,#f0e0d0@1").arg(change_ % 0xffffff, 6, 16, QChar('0'))
                         : QString("value %1").arg(change_));
        emit l->editingFinished();
    } else if (auto* t = qobject_cast<QPlainTextEdit*>(w)) {
        if (!t->isReadOnly()) t->setPlainText(QString("LINE ONE %1\nLINE TWO").arg(change_));
    } else if (IsEye(w)) {
        // Hidden once, whatever else sets it.
        if (!initial_.contains(w)) initial_[w] = true;
        if (qobject_cast<QPushButton*>(w)->text() == QString::fromUtf8("\u25c9")) qobject_cast<QPushButton*>(w)->click();
    } else if (IsSwatch(w)) {
        qobject_cast<QPushButton*>(w)->click();   // HandleModal picks the colour
    } else if (auto* b = qobject_cast<QAbstractButton*>(w)) {
        // The opposite of its state in the new window, however often it is set.
        if (!initial_.contains(w)) initial_[w] = b->isChecked();
        if (b->isChecked() == initial_[w]) b->click();
    } else if (auto* a = qobject_cast<AutomationLaneWidget*>(w)) {
        a->set_points({{0.f, float(f)}, {0.5f, float(1.0 - f)}, {1.f, 0.3f}});
        emit a->lane_changed();
    } else if (auto* c = qobject_cast<ColorAutoLaneWidget*>(w)) {
        c->set_keyframes({{0.f, QColor(20, 40, 200)}, {0.7f, QColor::fromHsv(change_ % 360, 200, 200)}});
        emit c->lane_changed();
    } else if (auto* c = qobject_cast<CinematicTargetWidget*>(w)) {
        const QPointF p(0.25 + 0.5 * f, 0.7 - 0.4 * f);
        c->set_target(p);
        emit c->target_changed(p);
    }
}

std::vector<QListWidget*> RoundTrip::Lists(App& app) {
    std::vector<QListWidget*> out;
    for (QListWidget* l : app.findChildren<QListWidget*>())
        if (!AppLevel(l)) out.push_back(l);
    // Named by their place in the window, which both windows share.
    for (QListWidget* l : out) list_names_[l] = "list " + Key(l, &app).section('/', -3);
    return out;
}

QString RoundTrip::Context(QListWidget* list, int row) {
    if (!list) return "-";
    QString name = list->item(row)->text();
    if (name.isEmpty()) name = list->item(row)->data(Qt::UserRole + 1).toString();
    if (name.isEmpty()) name = list->item(row)->data(Qt::UserRole).toString();
    // By name, and which of the rows of that name: the order of the rows is not
    // what is compared.
    int same = 0;
    for (int r = 0; r < row; ++r) {
        QString n = list->item(r)->text();
        if (n.isEmpty()) n = list->item(r)->data(Qt::UserRole + 1).toString();
        if (n.isEmpty()) n = list->item(r)->data(Qt::UserRole).toString();
        if (n == name) ++same;
    }
    return QString("%1 \"%2\" #%3").arg(list_names_.value(list), QFileInfo(name).fileName(), QString::number(same));
}

void RoundTrip::Settle(int ms) {
    QElapsedTimer t;
    t.start();
    while (t.elapsed() < ms) {
        QApplication::processEvents(QEventLoop::AllEvents, 20);
        HandleModal();
    }
}

// Unfolds every section of the panels, so their controls count as shown.
static void ExpandSections(App& app) {
    for (int round = 0; round < 3; ++round)
        for (QPushButton* b : app.findChildren<QPushButton*>())
            if (b->text().startsWith(QString::fromUtf8("\u25b8"))) {
                b->click();
                QApplication::processEvents();
            }
}

void RoundTrip::SetAll(App& app) {
    ExpandSections(app);
    // Every visible control, in rounds, since a combo box or checkbox may show more.
    const auto pass = [&]() {
        std::set<QWidget*> done;
        for (int round = 0; round < 3; ++round)
            for (QWidget* w : app.findChildren<QWidget*>()) {
                if (done.count(w) || !IsInput(w) || AppLevel(w) || !w->isVisibleTo(&app) ||
                    qobject_cast<QListWidget*>(w))
                    continue;
                done.insert(w);
                Change(w);
                QApplication::processEvents();
                HandleModal();
            }
    };
    pass();
    // The detail panels show the selected row of a list (an asset, a light, a
    // picture): every row gets its own values.
    for (QListWidget* list : Lists(app))
        for (int r = 0; r < list->count(); ++r) {
            list->setCurrentRow(r);
            Settle(50);
            pass();
        }
}

QMap<QString, QString> RoundTrip::Snapshot(App& app) {
    QMap<QString, QString> out;
    ExpandSections(app);
    // The lanes of a particle effect stay on the timeline after it is deselected,
    // those of the last panel built: compared only while a particle effect is selected.
    const auto particle_selected = [&]() {
        for (QListWidget* list : Lists(app))
            if (list->currentItem() && list->currentItem()->data(Qt::UserRole).toInt() == 2 &&
                list->currentItem()->data(Qt::UserRole + 1).typeId() == QMetaType::Int)
                return true;
        return false;
    };
    const auto take = [&](const QString& ctx) {
        const bool ptl = particle_selected();
        for (QWidget* w : app.findChildren<QWidget*>()) {
            if (!IsInput(w) || AppLevel(w) || !w->isVisibleTo(&app)) continue;
            if (auto* lane = qobject_cast<AutomationLaneWidget*>(w);
                lane && lane->label().startsWith("Ptl ") && !ptl)
                continue;
            out[ctx + " | " + Key(w, &app)] = Value(w);
            if (!descriptions_.contains(w)) descriptions_[w] = Describe(w);
            out[ctx + " | " + Key(w, &app) + " #desc"] = descriptions_[w];
        }
    };
    for (QListWidget* list : Lists(app)) list->setCurrentRow(-1);
    Settle(50);
    take("-");
    for (QListWidget* list : Lists(app))
        for (int r = 0; r < list->count(); ++r) {
            // One selection at a time, so the panels shown are those of this row.
            for (QListWidget* other : Lists(app))
                if (other != list) other->setCurrentRow(-1);
            list->setCurrentRow(r);
            Settle(50);
            take(Context(list, r));
        }
    return out;
}

// ── The test ─────────────────────────────────────────────────────────────────

static void DiffJson(const QJsonValue& a, const QJsonValue& b, const QString& at, QStringList* out) {
    if (out->size() > 60) return;
    if (a.isObject() && b.isObject()) {
        const QJsonObject oa = a.toObject(), ob = b.toObject();
        QStringList keys = oa.keys() + ob.keys();
        keys.removeDuplicates();
        for (const QString& k : keys) DiffJson(oa.value(k), ob.value(k), at + "." + k, out);
        return;
    }
    if (a.isArray() && b.isArray()) {
        const QJsonArray aa = a.toArray(), ab = b.toArray();
        if (aa.size() != ab.size()) out->append(QString("%1: %2 vs %3 entries").arg(at).arg(aa.size()).arg(ab.size()));
        for (int i = 0; i < std::min(aa.size(), ab.size()); ++i)
            DiffJson(aa[i], ab[i], at + QString("[%1]").arg(i), out);
        return;
    }
    if (a != b) {
        const auto s = [](const QJsonValue& v) {
            return QString::fromUtf8(QJsonDocument(QJsonArray{v}).toJson(QJsonDocument::Compact)).mid(1).chopped(1).left(80);
        };
        out->append(QString("%1: %2 vs %3").arg(at, s(a), s(b)));
    }
}

void RoundTrip::Run() {
    WriteFixtures();
    QTimer modal;
    QObject::connect(&modal, &QTimer::timeout, [this]() { HandleModal(); });
    modal.start(30);

    QMap<QString, QString> before;
    {
        App a;
        a.resize(1600, 1000);
        a.load_audio(Path("song.wav"));
        a.load_image(Path("picture_a.png"));
        a.load_image(Path("picture_b.png"));
        a.load_3d_asset(Path("shape.obj"));
        a.load_3d_asset(Path("scene.splat"));
        Settle(3000);
        // A primitive, the environment and two particle effects, through their buttons.
        picker_rows_ = {1, 13, 28};
        for (QPushButton* b : a.findChildren<QPushButton*>()) {
            const QString t = b->text();
            if (t == "Load Primitive..." || t == "Load Environment...") { b->click(); Settle(100); }
        }
        // The LUT from a reference picture, and the HUD's text file, through their buttons.
        for (QPushButton* b : a.findChildren<QPushButton*>()) {
            const QString t = b->text();
            if (t.startsWith("Reference picture") || t == "Load Text File...") {
                b->click();
                Settle(300);
            }
        }
        for (QPushButton* b : a.findChildren<QPushButton*>())
            if (b->text() == "Load Particle Effect...") { b->click(); Settle(100); b->click(); Settle(100); }
        // A clip on each overlay layer lane (the lanes after the main media lane).
        const QList<MediaTimelineWidget*> lanes = a.findChildren<MediaTimelineWidget*>();
        for (int i = 1; i < lanes.size(); ++i) {
            MediaClip c;
            c.path       = Path("layer.png");
            c.start_t    = 0.1f * float(i);
            c.duration_t = 0.5f;
            lanes[i]->add_clip(c);
            emit lanes[i]->clips_changed();
        }
        Settle(500);
        SetAll(a);
        Settle(1500);
        before = Snapshot(a);
        a.save_project_to(Path("one.json"));
    }
    descriptions_.clear();
    QMap<QString, QString> after;
    {
        App b;
        b.resize(1600, 1000);
        b.load_project(Path("one.json"));
        Settle(4000);
        after = Snapshot(b);
        b.save_project_to(Path("two.json"));
    }

    for (auto it = before.begin(); it != before.end(); ++it) {
        if (it.key().endsWith("#desc")) continue;
        ++controls_checked;
        const QString desc = before.value(it.key() + " #desc");
        const QString ctx  = it.key().section(" | ", 0, 0);
        if (!after.contains(it.key()))
            control_failures << QString("missing after load: [%1] %2").arg(ctx, desc);
        else if (after[it.key()] != it.value())
            control_failures << QString("[%1] %2: saved %3, loaded %4")
                                    .arg(ctx, desc, it.value().left(70), after[it.key()].left(70));
    }
    for (auto it = after.begin(); it != after.end(); ++it)
        if (!it.key().endsWith("#desc") && !before.contains(it.key()))
            control_failures << QString("new after load: [%1] %2")
                                    .arg(it.key().section(" | ", 0, 0), after.value(it.key() + " #desc"));

    QFile f1(Path("one.json")), f2(Path("two.json"));
    f1.open(QIODevice::ReadOnly);
    f2.open(QIODevice::ReadOnly);
    first_json  = QString::fromUtf8(f1.readAll());
    second_json = QString::fromUtf8(f2.readAll());
    DiffJson(QJsonDocument::fromJson(first_json.toUtf8()).object(),
             QJsonDocument::fromJson(second_json.toUtf8()).object(), "", &json_failures);
    for (const char* name : {"song.wav", "picture_a.png", "picture_b.png", "layer.png",
                             "reference.png", "shape.obj", "scene.splat", "hud.txt"})
        fixtures << Path(name);
}

// One round trip for the whole suite: building the windows takes a while.
class ProjectRoundTrip : public ::testing::Test {
protected:
    static void SetUpTestSuite() {
        dir_   = new QTemporaryDir();
        if (keep_files) {
            dir_->setAutoRemove(false);
            std::fprintf(stderr, "project round trip files: %s\n", qPrintable(dir_->path()));
        }
        trip_  = new RoundTrip(dir_->path());
        trip_->Run();
    }
    static void TearDownTestSuite() {
        delete trip_;
        delete dir_;
        trip_ = nullptr;
        dir_  = nullptr;
    }
    static QTemporaryDir* dir_;
    static RoundTrip*     trip_;

public:
    static bool keep_files;   // --keep-files: leave the fixtures and projects on disk
};

bool ProjectRoundTrip::keep_files = false;

QTemporaryDir* ProjectRoundTrip::dir_  = nullptr;
RoundTrip*     ProjectRoundTrip::trip_ = nullptr;

TEST_F(ProjectRoundTrip, EveryControlKeepsItsValue) {
    EXPECT_GT(trip_->controls_checked, 1000);
    for (const QString& f : trip_->control_failures) ADD_FAILURE() << f.toStdString();
}

TEST_F(ProjectRoundTrip, ProjectNamesEveryExternalFile) {
    for (const QString& f : trip_->fixtures)
        EXPECT_TRUE(trip_->first_json.contains(f)) << "not in the project: " << f.toStdString();
}

TEST_F(ProjectRoundTrip, SavingTheLoadedProjectGivesTheSameFile) {
    for (const QString& f : trip_->json_failures) ADD_FAILURE() << f.toStdString();
}

} // namespace kaos::reactor::test

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    QCoreApplication::setApplicationName("kaos-reactor-test");
    ::testing::InitGoogleTest(&argc, argv);
    for (int i = 1; i < argc; ++i)
        if (std::string(argv[i]) == "--keep-files") kaos::reactor::test::ProjectRoundTrip::keep_files = true;
    return RUN_ALL_TESTS();
}
