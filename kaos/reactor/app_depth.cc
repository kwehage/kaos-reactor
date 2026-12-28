// Model Depth: getting the model, computing the depth of the clips, and showing
// the depth of the picture on screen.
#include "kaos/reactor/app.h"

#include "kaos/reactor/depth_model.h"
#include "kaos/reactor/media_timeline_widget.h"
#include "kaos/reactor/onnx_runtime.h"
#include "kaos/reactor/preview_widget.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMediaPlayer>
#include <QMenuBar>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QProgressBar>
#include <QProgressDialog>
#include <QPushButton>
#include <QSaveFile>
#include <QSpinBox>
#include <QStatusBar>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrent>

#include <memory>

namespace kaos::reactor {

void App::build_depth_menu() {
    auto* menu = menuBar()->addMenu("&Depth");
    connect(menu->addAction("Compute Model Depth..."), &QAction::triggered, this,
            &App::compute_model_depth);
    menu->addSeparator();
    connect(menu->addAction("Download Depth Model..."), &QAction::triggered, this,
            &App::fetch_depth_model);
    connect(menu->addAction("Use a Downloaded Depth Model..."), &QAction::triggered, this,
            &App::use_downloaded_depth_model);
    connect(menu->addAction("ONNX Runtime..."), &QAction::triggered, this,
            &App::choose_onnx_runtime);
}

// Shows the model's licence, then downloads it into the cache and checks it.
void App::fetch_depth_model() {
    if (QFileInfo::exists(DepthModelInfo::CachePath()) &&
        DepthModelInfo::Check(DepthModelInfo::CachePath()).isEmpty()) {
        QMessageBox::information(this, "Depth Model",
                                 QString("%1 is already downloaded:\n%2")
                                     .arg(DepthModelInfo::Name(), DepthModelInfo::CachePath()));
        return;
    }
    QMessageBox notice(QMessageBox::Information, "Download Depth Model",
                       QString("Model Depth uses %1 (%2 MB), downloaded from Hugging Face into\n%3\n\n"
                               "Its licence:")
                           .arg(DepthModelInfo::Name())
                           .arg(DepthModelInfo::Size() / 1000000)
                           .arg(DepthModelInfo::CachePath()),
                       QMessageBox::NoButton, this);
    notice.setInformativeText(DepthModelInfo::Notice());
    QPushButton* accept = notice.addButton("Download", QMessageBox::AcceptRole);
    notice.addButton(QMessageBox::Cancel);
    notice.exec();
    if (notice.clickedButton() != accept) return;

    if (!depth_net_) depth_net_ = new QNetworkAccessManager(this);
    const QString dest = DepthModelInfo::CachePath();
    QDir().mkpath(QFileInfo(dest).absolutePath());
    auto file = std::make_shared<QSaveFile>(dest);
    if (!file->open(QIODevice::WriteOnly)) {
        QMessageBox::warning(this, "Depth Model", "Cannot write " + dest);
        return;
    }
    QNetworkRequest request{QUrl(DepthModelInfo::Url())};
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::NoLessSafeRedirectPolicy);
    QNetworkReply* reply = depth_net_->get(request);
    auto* progress = new QProgressDialog("Downloading " + QString(DepthModelInfo::Name()) + "...",
                                         "Cancel", 0, 1000, this);
    progress->setAttribute(Qt::WA_DeleteOnClose);
    progress->setMinimumDuration(0);
    connect(progress, &QProgressDialog::canceled, reply, &QNetworkReply::abort);
    connect(reply, &QNetworkReply::readyRead, this, [reply, file]() { file->write(reply->readAll()); });
    connect(reply, &QNetworkReply::downloadProgress, progress, [progress](qint64 got, qint64 total) {
        if (total > 0) progress->setValue(int(got * 1000 / total));
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, file, progress, dest]() {
        file->write(reply->readAll());
        const bool ok = reply->error() == QNetworkReply::NoError;
        const QString err = reply->errorString();
        reply->deleteLater();
        progress->close();
        if (!ok) {
            file->cancelWriting();
            QMessageBox::warning(this, "Depth Model", "The download failed: " + err);
            return;
        }
        if (!file->commit()) {
            QMessageBox::warning(this, "Depth Model", "Cannot write " + dest);
            return;
        }
        const QString refused = DepthModelInfo::Check(dest);
        if (!refused.isEmpty()) {
            QFile::remove(dest);
            QMessageBox::warning(this, "Depth Model", refused);
            return;
        }
        statusBar()->showMessage(QString("%1 downloaded and checked").arg(DepthModelInfo::Name()));
    });
}

// For machines without the network: copies a model.onnx the user downloaded
// (the same pinned file) into the cache, after checking it.
void App::use_downloaded_depth_model() {
    const QString path = QFileDialog::getOpenFileName(
        this, QString("Choose the %1 ONNX file").arg(DepthModelInfo::Name()), QString(),
        "ONNX models (*.onnx)");
    if (path.isEmpty()) return;
    const QString refused = DepthModelInfo::Check(path);
    if (!refused.isEmpty()) {
        QMessageBox::warning(this, "Depth Model", refused);
        return;
    }
    const QString dest = DepthModelInfo::CachePath();
    QDir().mkpath(QFileInfo(dest).absolutePath());
    QFile::remove(dest);
    if (!QFile::copy(path, dest)) {
        QMessageBox::warning(this, "Depth Model", "Cannot write " + dest);
        return;
    }
    QMessageBox::information(this, "Depth Model",
                             QString("%1 is ready.\n\n%2").arg(DepthModelInfo::Name(),
                                                               DepthModelInfo::Notice()));
}

void App::choose_onnx_runtime() {
    OnnxRuntime& rt = OnnxRuntime::Instance();
    const QString configured = OnnxRuntime::ConfiguredPath();
    QMessageBox box(QMessageBox::Information, "ONNX Runtime",
                    QString("In use: %1\n\nSet in Preferences: %2\n\nWithout a setting, kaos-reactor "
                            "uses a GPU-enabled ONNX Runtime when one is installed (unpacked in %3, "
                            "or the system's), else the CPU-only one it comes with. A change takes "
                            "effect after kaos-reactor is restarted.")
                        .arg(rt.load_message(), configured.isEmpty() ? "none" : configured,
                             OnnxRuntime::UserGpuDir()),
                    QMessageBox::NoButton, this);
    QPushButton* choose = box.addButton("Choose Directory...", QMessageBox::ActionRole);
    QPushButton* automatic = box.addButton("Automatic", QMessageBox::ActionRole);
    box.addButton(QMessageBox::Close);
    box.exec();
    if (box.clickedButton() == choose) {
        const QString dir = QFileDialog::getExistingDirectory(
            this, "Directory holding the ONNX Runtime library (or an unpacked release)");
        if (!dir.isEmpty()) OnnxRuntime::SetConfiguredPath(dir);
    } else if (box.clickedButton() == automatic) {
        OnnxRuntime::SetConfiguredPath(QString());
    }
}

bool App::model_depth_in_use() const {
    for (const MaskParams& m : effect_params_.masks)
        if (int(m.shape + 0.5f) == kMaskModelDepth) return true;
    const auto on = [this](int fx) {
        return effect_widgets_[fx].enabled_cb && effect_widgets_[fx].enabled_cb->isChecked();
    };
    const EffectParams& p = effect_params_;
    return (on(FX_DEPTH_FOG) && p.fog_source < 0.5f) ||
           (on(FX_DEPTH_PARALLAX) && p.par_source < 0.5f) ||
           (dof_enabled_cb_ && dof_enabled_cb_->isChecked() && p.dof_source < 0.5f) ||
           (pixel_sort_enabled_cb_ && pixel_sort_enabled_cb_->isChecked() && int(p.sort_key + 0.5f) == 3) ||
           (slit_scan_enabled_cb_ && slit_scan_enabled_cb_->isChecked() && int(p.scan_mode + 0.5f) == 5);
}

// A depth effect was turned on or off, or changed its source: load or drop the map.
void App::depth_users_changed() {
    depth_shown_.clear();
    update_media_display(media_display_s_, false);
    refresh_depth_notes();
}

void App::refresh_depth_notes() {
    const bool have = !depth_shown_.isEmpty();
    for (const DepthNote& n : depth_notes_)
        n.label->setVisible(!have && n.source->currentIndex() == n.model_index);
}

void App::set_fog_color(const QColor& c) {
    effect_params_.fog_color[0] = float(c.redF());
    effect_params_.fog_color[1] = float(c.greenF());
    effect_params_.fog_color[2] = float(c.blueF());
    if (fog_color_btn_)
        fog_color_btn_->setStyleSheet(QString("QPushButton { background: %1; border: 1px solid #555; }")
                                          .arg(c.name()));
    if (time_label_) update_time_label(static_cast<int>(media_player_->position()));
}

void App::update_model_depth(const QString& media_path, bool is_video, double frame_ms) {
    if (!preview_widget_) return;
    const bool had = !depth_shown_.isEmpty();
    show_model_depth(media_path, is_video, frame_ms);
    if (had != !depth_shown_.isEmpty()) refresh_depth_notes();
}

void App::show_model_depth(const QString& media_path, bool is_video, double frame_ms) {
    if (media_path.isEmpty() || !model_depth_in_use()) {
        if (!depth_shown_.isEmpty()) preview_widget_->set_depth_image(QImage());
        depth_shown_.clear();
        return;
    }
    const QString path = DepthPass::CachePath(media_path, is_video, depth_settings_);
    if (!QFileInfo::exists(path)) {
        if (!depth_shown_.isEmpty()) preview_widget_->set_depth_image(QImage());
        depth_shown_.clear();
        statusBar()->showMessage(QString("Model Depth: no depth for %1 yet (Depth > Compute Model "
                                         "Depth)").arg(QFileInfo(media_path).fileName()));
        return;
    }
    if (!is_video) {
        if (depth_shown_ != path) {
            depth_still_ = QImage(path);
            preview_widget_->set_depth_image(depth_still_);
            depth_shown_ = path;
        }
        return;
    }
    if (!depth_decoder_) depth_decoder_ = std::make_unique<LayerDecoder>();
    if (depth_decoder_->path() != path && !depth_decoder_->open(path, 1920)) {
        preview_widget_->set_depth_image(QImage());
        depth_shown_.clear();
        return;
    }
    bool changed = false;
    const QImage frame = depth_decoder_->frame_at(frame_ms, &changed);
    if (changed || depth_shown_ != path) preview_widget_->set_depth_image(frame);
    depth_shown_ = path;
}

// Asks for the settings, then computes the depth of every clip on the media
// timeline that has none yet, off the interface thread.
void App::compute_model_depth() {
    if (depth_watcher_ && depth_watcher_->isRunning()) {
        if (depth_dialog_) depth_dialog_->show();
        return;
    }
    const QString model = DepthModelInfo::CachePath();
    if (!QFileInfo::exists(model)) {
        if (QMessageBox::question(this, "Model Depth",
                                  QString("%1 is not downloaded yet. Download it now?")
                                      .arg(DepthModelInfo::Name())) == QMessageBox::Yes)
            fetch_depth_model();
        return;
    }
    QDialog dlg(this);
    dlg.setWindowTitle("Compute Model Depth");
    auto* form = new QFormLayout(&dlg);
    auto* rate = new QComboBox();
    const int rates[] = {0, 15, 10, 5};
    for (int r : rates) rate->addItem(r == 0 ? "Every frame" : QString("%1 per second").arg(r), r);
    rate->setCurrentIndex(std::max(0, rate->findData(depth_settings_.rate)));
    rate->setToolTip("How often the model runs; frames between are blended from the depth either "
                     "side. Every frame is the most exact and the slowest.");
    auto* detail = new QComboBox();
    const int sides[] = {364, 518, 756};
    const char* names[] = {"Low (364)", "Normal (518)", "High (756)"};
    for (int i = 0; i < 3; ++i) detail->addItem(names[i], sides[i]);
    detail->setCurrentIndex(std::max(0, detail->findData(depth_settings_.short_side)));
    detail->setToolTip("The size the model sees (its shorter side, in pixels). Normal is what the "
                       "model was trained at; High finds finer edges and takes twice as long.");
    auto* smooth = new QSpinBox();
    smooth->setRange(0, 100);
    smooth->setSuffix(" %");
    smooth->setValue(int(std::lround(depth_settings_.smoothing * 100.f)));
    smooth->setToolTip("How much each depth map is blended with the one before: takes out the "
                       "model's frame-to-frame flicker, at the cost of some lag in fast motion.");
    auto* gpu = new QCheckBox("Use the GPU when ONNX Runtime has one");
    gpu->setChecked(depth_settings_.allow_gpu);
    form->addRow("Model runs", rate);
    form->addRow("Detail", detail);
    form->addRow("Smoothing", smooth);
    form->addRow(gpu);
    auto* runtime = new QLabel(OnnxRuntime::Instance().load_message());
    runtime->setWordWrap(true);
    runtime->setStyleSheet("color: #888; font-size: 10px;");
    form->addRow(runtime);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    if (dlg.exec() != QDialog::Accepted) return;
    depth_settings_.rate       = rate->currentData().toInt();
    depth_settings_.short_side = detail->currentData().toInt();
    depth_settings_.smoothing  = float(smooth->value()) / 100.f;
    depth_settings_.allow_gpu  = gpu->isChecked();
    start_model_depth();
}

void App::start_model_depth() {
    const QString model = DepthModelInfo::CachePath();
    struct Item { QString path; bool video; };
    std::vector<Item> items;
    QStringList seen;
    for (const MediaClip& c : media_timeline_->clips()) {
        if (seen.contains(c.path)) continue;
        seen << c.path;
        if (!QFileInfo::exists(DepthPass::CachePath(c.path, c.is_video, depth_settings_)))
            items.push_back({c.path, c.is_video});
    }
    if (items.empty()) {
        statusBar()->showMessage(seen.isEmpty() ? "Model Depth: there are no clips on the media timeline"
                                                : "Model Depth: every clip has its depth already");
        update_media_display(media_display_s_, false);
        return;
    }

    ensure_depth_dialog();
    const QString model_line = QString("%1 at %2 px (shorter side), %3")
                                   .arg(DepthModelInfo::Name()).arg(depth_settings_.short_side)
                                   .arg(QFileInfo(model).fileName());
    const QString rate_line = depth_settings_.rate > 0
        ? QString("the model runs %1 times a second; frames between are blended").arg(depth_settings_.rate)
        : QString("the model runs on every frame");
    const int already = int(seen.size()) - int(items.size());
    depth_text_->setText(QString("<b>Starting</b><br>Model: %1<br>%2").arg(model_line.toHtmlEscaped(), rate_line));
    depth_bar_->setValue(0);
    depth_cancel_btn_->setVisible(true);
    depth_cancel_btn_->setEnabled(true);
    depth_close_btn_->setVisible(false);
    depth_dialog_->show();
    depth_cancel_ = false;
    if (!depth_watcher_) depth_watcher_ = new QFutureWatcher<void>(this);
    depth_watcher_->disconnect();
    struct Done { QString name; DepthPass::Result r; };
    auto done = std::make_shared<std::vector<Done>>();
    auto clock = std::make_shared<QElapsedTimer>();
    clock->start();
    const int n = int(items.size());
    connect(depth_watcher_, &QFutureWatcher<void>::finished, this,
            [this, done, clock, model_line, already, n]() {
        // The summary, in the same dialog.
        int clips = 0, frames = 0, runs = 0, w = 0, h = 0;
        QString device, cache;
        QStringList failed, kept;
        bool cancelled = false;
        for (const Done& d : *done) {
            if (d.r.ok) {
                ++clips;
                frames += d.r.frames;
                runs   += d.r.model_runs;
                w = d.r.width;
                h = d.r.height;
                kept << d.name;
            } else if (d.r.cancelled) {
                cancelled = true;
            } else {
                failed << QString("%1: %2").arg(d.name, d.r.message);
            }
            if (!d.r.device.isEmpty()) device = d.r.device;
            cache = QFileInfo(d.r.out_path).absolutePath();
        }
        cancelled = cancelled || depth_cancel_;
        const double secs = double(clock->elapsed()) / 1000.0;
        QStringList lines;
        lines << QString("<b>%1</b>").arg(cancelled ? "Cancelled" : failed.isEmpty() ? "Finished" : "Finished with problems");
        lines << QString("Computed %1 of %2 clip%3, %4 frame%5 (%6 model run%7) in %8 s%9.")
                     .arg(clips).arg(n).arg(n == 1 ? "" : "s").arg(frames).arg(frames == 1 ? "" : "s")
                     .arg(runs).arg(runs == 1 ? "" : "s").arg(secs, 0, 'f', 1)
                     .arg(frames > 0 ? QString(", %1 ms per frame").arg(1000.0 * secs / frames, 0, 'f', 0) : QString());
        lines << "Model: " + model_line.toHtmlEscaped();
        if (!device.isEmpty()) lines << "Device: " + device.toHtmlEscaped();
        if (w > 0) lines << QString("Depth maps: %1 × %2 px").arg(w).arg(h);
        if (!cache.isEmpty()) lines << "Cached in: " + QDir::toNativeSeparators(cache).toHtmlEscaped();
        if (already > 0) lines << QString("%1 clip%2 already had depth and %3 skipped.")
                                      .arg(already).arg(already == 1 ? "" : "s").arg(already == 1 ? "was" : "were");
        if (cancelled)
            lines << (kept.isEmpty() ? QString("Nothing was kept: the clip in progress was discarded.")
                                     : "Kept: " + kept.join(", ").toHtmlEscaped() +
                                           "; the clip in progress was discarded.");
        for (const QString& f : failed) lines << "Failed: " + f.toHtmlEscaped();
        depth_text_->setText(lines.join("<br>"));
        depth_bar_->setValue(cancelled ? depth_bar_->value() : 1000);
        depth_cancel_btn_->setVisible(false);
        depth_close_btn_->setVisible(true);
        depth_dialog_->show();
        statusBar()->showMessage(QString("Model Depth: %1 of %2 clips, %3 frames in %4 s")
                                     .arg(clips).arg(n).arg(frames).arg(secs, 0, 'f', 1));
        depth_shown_.clear();
        update_media_display(media_display_s_, false);
    });
    const DepthSettings settings = depth_settings_;
    depth_watcher_->setFuture(QtConcurrent::run([this, items, settings, model, done, clock, n, model_line]() {
        for (int i = 0; i < n && !depth_cancel_; ++i) {
            const QString name = QFileInfo(items[i].path).fileName();
            const auto report = [this, i, n, name, clock, model_line](const DepthPass::Progress& p) {
                const double elapsed = double(clock->elapsed()) / 1000.0;
                QMetaObject::invokeMethod(this, [this, i, n, name, p, elapsed, model_line]() {
                    if (!depth_dialog_) return;
                    const double all = (i + p.fraction) / n;
                    QStringList lines;
                    lines << QString("<b>%1…</b>").arg(p.stage.toHtmlEscaped());
                    lines << "Model: " + model_line.toHtmlEscaped();
                    if (!p.device.isEmpty()) lines << "Runs on: " + p.device.toHtmlEscaped();
                    if (!p.fallback.isEmpty()) lines << "Not on the GPU: " + p.fallback.toHtmlEscaped();
                    QString clip = QString("Clip %1 of %2: %3").arg(i + 1).arg(n).arg(name.toHtmlEscaped());
                    if (p.frame > 0)
                        clip += p.frames > 0 ? QString(", frame %1 of %2").arg(p.frame).arg(p.frames)
                                             : QString(", frame %1").arg(p.frame);
                    lines << clip;
                    if (p.width > 0) lines << QString("Analysed at %1 × %2 px").arg(p.width).arg(p.height);
                    QString time = QString("Elapsed %1 s").arg(elapsed, 0, 'f', 0);
                    if (all > 0.02) time += QString(", about %1 s left").arg(elapsed * (1.0 - all) / all, 0, 'f', 0);
                    if (p.ms_per_frame > 0.0) time += QString(", %1 ms per frame").arg(p.ms_per_frame, 0, 'f', 0);
                    lines << time;
                    depth_text_->setText(lines.join("<br>"));
                    depth_bar_->setValue(int(all * 1000.0));
                }, Qt::QueuedConnection);
            };
            const DepthPass::Result r = DepthPass::Run(items[i].path, items[i].video, settings,
                                                       model, &depth_cancel_, report);
            QMetaObject::invokeMethod(this, [done, name, r]() { done->push_back({name, r}); },
                                      Qt::BlockingQueuedConnection);
            if (!r.ok && !r.cancelled && r.provider.isEmpty()) break;   // the model would not open
        }
    }));
}

void App::ensure_depth_dialog() {
    if (depth_dialog_) return;
    depth_dialog_ = new QDialog(this);
    depth_dialog_->setWindowTitle("Model Depth");
    depth_dialog_->setWindowModality(Qt::NonModal);
    depth_dialog_->setFixedWidth(480);
    auto* l = new QVBoxLayout(depth_dialog_);
    depth_text_ = new QLabel();
    depth_text_->setWordWrap(true);
    depth_text_->setTextFormat(Qt::RichText);
    depth_text_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    depth_text_->setMinimumHeight(140);
    depth_text_->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    l->addWidget(depth_text_, 1);
    depth_bar_ = new QProgressBar();
    depth_bar_->setRange(0, 1000);
    depth_bar_->setTextVisible(false);
    l->addWidget(depth_bar_);
    auto* buttons = new QHBoxLayout();
    buttons->addStretch(1);
    depth_cancel_btn_ = new QPushButton("Cancel");
    depth_close_btn_  = new QPushButton("Close");
    buttons->addWidget(depth_cancel_btn_);
    buttons->addWidget(depth_close_btn_);
    l->addLayout(buttons);
    connect(depth_cancel_btn_, &QPushButton::clicked, this, [this]() {
        depth_cancel_ = true;
        depth_cancel_btn_->setEnabled(false);
    });
    connect(depth_close_btn_, &QPushButton::clicked, depth_dialog_, &QDialog::hide);
}

} // namespace kaos::reactor
