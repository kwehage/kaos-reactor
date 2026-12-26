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
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QLabel>
#include <QMenuBar>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QProgressDialog>
#include <QPushButton>
#include <QSaveFile>
#include <QSpinBox>
#include <QStatusBar>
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
    return false;
}

void App::update_model_depth(const QString& media_path, bool is_video, double frame_ms) {
    if (!preview_widget_) return;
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
        if (depth_progress_) depth_progress_->show();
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

    if (!depth_progress_) {
        depth_progress_ = new QProgressDialog(this);
        depth_progress_->setWindowTitle("Model Depth");
        depth_progress_->setRange(0, 1000);
        depth_progress_->setMinimumDuration(0);
        depth_progress_->setWindowModality(Qt::NonModal);
        connect(depth_progress_, &QProgressDialog::canceled, this, [this]() { depth_cancel_ = true; });
    }
    depth_progress_->setLabelText("Starting the depth model...");
    depth_progress_->setValue(0);
    depth_progress_->show();
    depth_cancel_ = false;
    if (!depth_watcher_) depth_watcher_ = new QFutureWatcher<void>(this);
    depth_watcher_->disconnect();
    auto messages = std::make_shared<QStringList>();
    connect(depth_watcher_, &QFutureWatcher<void>::finished, this, [this, messages]() {
        depth_progress_->hide();
        const QString text = messages->join("\n");
        statusBar()->showMessage(messages->isEmpty() ? QString() : messages->back());
        auto* box = new QMessageBox(QMessageBox::Information, "Model Depth", text,
                                    QMessageBox::Ok, this);
        box->setAttribute(Qt::WA_DeleteOnClose);
        box->open();
        depth_shown_.clear();
        update_media_display(media_display_s_, false);
    });
    const DepthSettings settings = depth_settings_;
    depth_watcher_->setFuture(QtConcurrent::run([this, items, settings, model, messages]() {
        const int n = int(items.size());
        for (int i = 0; i < n && !depth_cancel_; ++i) {
            const QString name = QFileInfo(items[i].path).fileName();
            const auto report = [this, i, n, name](double f) {
                QMetaObject::invokeMethod(this, [this, i, n, name, f]() {
                    if (!depth_progress_) return;
                    depth_progress_->setLabelText(QString("Computing the depth of %1 (%2 of %3)...")
                                                      .arg(name).arg(i + 1).arg(n));
                    depth_progress_->setValue(int((i + f) / n * 1000.0));
                }, Qt::QueuedConnection);
            };
            const DepthPass::Result r = DepthPass::Run(items[i].path, items[i].video, settings,
                                                       model, &depth_cancel_, report);
            *messages << (r.ok ? r.message : name + ": " + r.message);
            if (!r.ok && !r.cancelled && r.provider.isEmpty()) break;   // the model would not open
        }
        if (messages->isEmpty()) *messages << "cancelled";
    }));
}

} // namespace kaos::reactor
