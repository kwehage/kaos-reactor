#include "kaos/reactor/depth_model.h"

#include "kaos/reactor/onnx_runtime.h"

#include <onnxruntime_c_api.h>

#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStandardPaths>

#include <algorithm>
#include <cmath>

namespace kaos::reactor {

const char* DepthModelInfo::Name() { return "Depth Anything V2 Small"; }

const char* DepthModelInfo::Url() {
    return "https://huggingface.co/onnx-community/depth-anything-v2-small/resolve/"
           "4472b7362082ad9968fee890ca0f1e5aca36b93d/onnx/model.onnx";
}

const char* DepthModelInfo::Sha256() {
    return "afb6a5c28f3b6bf1618c6e43f02073ef9dfdc70e937502d51603e57b0a1df10c";
}

qint64 DepthModelInfo::Size() { return 99060839; }

const char* DepthModelInfo::Notice() {
    return "Depth Anything V2 Small\n"
           "Copyright (c) 2024 Depth Anything authors (Lihe Yang, Bingyi Kang, Zilong Huang, "
           "Zhen Zhao, Xiaogang Xu, Jiashi Feng, Hengshuang Zhao).\n"
           "ONNX export: Hugging Face onnx-community (onnx-community/depth-anything-v2-small, "
           "revision 4472b73).\n\n"
           "Licensed under the Apache License, Version 2.0 (the \"License\"); you may not use "
           "this file except in compliance with the License. You may obtain a copy of the "
           "License at https://www.apache.org/licenses/LICENSE-2.0\n\n"
           "Unless required by applicable law or agreed to in writing, software distributed "
           "under the License is distributed on an \"AS IS\" BASIS, WITHOUT WARRANTIES OR "
           "CONDITIONS OF ANY KIND, either express or implied. See the License for the "
           "specific language governing permissions and limitations under the License.\n\n"
           "Only the Small model is Apache-2.0. Depth Anything V2 Base, Large and Giant are "
           "CC-BY-NC-4.0 (non-commercial only) and kaos-reactor does not use them.";
}

QString DepthModelInfo::CachePath() {
    return QStandardPaths::writableLocation(QStandardPaths::CacheLocation) +
           "/models/depth-anything-v2-small.onnx";
}

QString DepthModelInfo::Check(const QString& path) {
    const QString name = QFileInfo(path).fileName().toLower();
    static const QRegularExpression non_commercial("(vit[blg]|base|large|giant)");
    if (non_commercial.match(name).hasMatch())
        return QString("%1 looks like Depth Anything Base, Large or Giant, which are licensed "
                       "CC-BY-NC-4.0 (non-commercial) and are not used; only %2 is accepted")
            .arg(QFileInfo(path).fileName(), Name());
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return "cannot read " + path;
    if (f.size() != Size())
        return QString("%1 is not the pinned %2 model (size %3, expected %4)")
            .arg(path, Name()).arg(f.size()).arg(Size());
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!hash.addData(&f)) return "cannot read " + path;
    const QByteArray hex = hash.result().toHex();
    if (hex != Sha256())
        return QString("%1 is not the pinned %2 model (sha256 %3)")
            .arg(path, Name(), QString::fromLatin1(hex));
    return {};
}

DepthModel::~DepthModel() { release(); }

void DepthModel::release() {
    if (session_) OnnxRuntime::Instance().api()->ReleaseSession(session_);
    session_ = nullptr;
}

bool DepthModel::open(const QString& model_path, bool allow_gpu, QString* message) {
    release();
    const QString refused = DepthModelInfo::Check(model_path);
    if (!refused.isEmpty()) {
        *message = refused;
        return false;
    }
    OnnxRuntime& rt = OnnxRuntime::Instance();
    session_ = rt.create_session(model_path, allow_gpu, &provider_, message);
    if (!session_) return false;
    model_path_ = model_path;
    checked_first_run_ = false;

    // The tensor names, in case a re-export renamed them.
    const OrtApi* api = rt.api();
    OrtAllocator* alloc = nullptr;
    if (rt.take_error(api->GetAllocatorWithDefaultOptions(&alloc)).isEmpty()) {
        char* name = nullptr;
        if (rt.take_error(api->SessionGetInputName(session_, 0, alloc, &name)).isEmpty()) {
            input_name_ = QString::fromUtf8(name);
            rt.take_error(api->AllocatorFree(alloc, name));
        }
        if (rt.take_error(api->SessionGetOutputName(session_, 0, alloc, &name)).isEmpty()) {
            output_name_ = QString::fromUtf8(name);
            rt.take_error(api->AllocatorFree(alloc, name));
        }
    }
    return true;
}

bool DepthModel::run(const std::vector<float>& input, int w, int h, std::vector<float>* out,
                     QString* error) {
    OnnxRuntime&  rt  = OnnxRuntime::Instance();
    const OrtApi* api = rt.api();
    OrtMemoryInfo* mem = nullptr;
    if (OrtStatus* st = api->CreateCpuMemoryInfo(OrtArenaAllocator, OrtMemTypeDefault, &mem)) {
        *error = rt.take_error(st);
        return false;
    }
    const int64_t shape[4] = {1, 3, h, w};
    OrtValue* in = nullptr;
    OrtStatus* st = api->CreateTensorWithDataAsOrtValue(
        mem, const_cast<float*>(input.data()), input.size() * sizeof(float), shape, 4,
        ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, &in);
    api->ReleaseMemoryInfo(mem);
    if (st) {
        *error = rt.take_error(st);
        return false;
    }
    const QByteArray in_name = input_name_.toUtf8(), out_name = output_name_.toUtf8();
    const char* in_names[]  = {in_name.constData()};
    const char* out_names[] = {out_name.constData()};
    OrtValue* result = nullptr;
    QElapsedTimer timer;
    timer.start();
    st = api->Run(session_, nullptr, in_names, &in, 1, out_names, 1, &result);
    last_run_ms_ = double(timer.nsecsElapsed()) * 1e-6;
    api->ReleaseValue(in);
    if (st) {
        *error = rt.take_error(st);
        return false;
    }
    OrtTensorTypeAndShapeInfo* info = nullptr;
    size_t count = 0;
    float* data = nullptr;
    QString err = rt.take_error(api->GetTensorTypeAndShape(result, &info));
    if (err.isEmpty()) {
        err = rt.take_error(api->GetTensorShapeElementCount(info, &count));
        api->ReleaseTensorTypeAndShapeInfo(info);
    }
    if (err.isEmpty()) err = rt.take_error(api->GetTensorMutableData(result, reinterpret_cast<void**>(&data)));
    if (err.isEmpty() && count != size_t(w) * size_t(h))
        err = QString("the model returned %1 values for a %2x%3 picture").arg(count).arg(w).arg(h);
    if (err.isEmpty()) out->assign(data, data + count);
    api->ReleaseValue(result);
    *error = err;
    return err.isEmpty();
}

bool DepthModel::infer(const QImage& image, int short_side, std::vector<float>* out, int* w,
                       int* h, QString* error) {
    if (!session_) {
        *error = "the depth model is not open";
        return false;
    }
    // The size the model was trained at keeps the picture's aspect ratio, with
    // both sides multiples of the ViT patch size (14).
    short_side = std::max(14, short_side / 14 * 14);
    const double ar = double(image.width()) / double(std::max(1, image.height()));
    int iw, ih;
    if (ar >= 1.0) {
        ih = short_side;
        iw = std::max(14, int(std::lround(short_side * ar / 14.0)) * 14);
    } else {
        iw = short_side;
        ih = std::max(14, int(std::lround(short_side / ar / 14.0)) * 14);
    }
    const QImage img = image.convertToFormat(QImage::Format_RGB888)
                           .scaled(iw, ih, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    // ImageNet normalisation, planar RGB.
    static constexpr float kMean[3] = {0.485f, 0.456f, 0.406f};
    static constexpr float kStd[3]  = {0.229f, 0.224f, 0.225f};
    std::vector<float> input(size_t(3) * iw * ih);
    const size_t plane = size_t(iw) * ih;
    for (int y = 0; y < ih; ++y) {
        const uchar* row = img.constScanLine(y);
        for (int x = 0; x < iw; ++x) {
            const size_t i = size_t(y) * iw + x;
            for (int c = 0; c < 3; ++c)
                input[c * plane + i] = (float(row[x * 3 + c]) / 255.f - kMean[c]) / kStd[c];
        }
    }
    QString err;
    if (!run(input, iw, ih, out, &err)) {
        // A GPU provider can load and still fail at the first run (a missing
        // cuDNN library, or no kernels for this GPU): retry on the CPU once.
        if (!checked_first_run_ && provider_ != "CPU") {
            const QString gpu = provider_;
            QString message;
            release();
            session_ = OnnxRuntime::Instance().create_session(model_path_, false, &provider_, &message);
            checked_first_run_ = true;
            qWarning("Model Depth: %s failed at its first run (%s); running on the CPU instead",
                     qPrintable(gpu), qPrintable(err));
            if (session_ && run(input, iw, ih, out, &err)) {
                *w = iw;
                *h = ih;
                return true;
            }
        }
        *error = err;
        return false;
    }
    checked_first_run_ = true;
    *w = iw;
    *h = ih;
    return true;
}

} // namespace kaos::reactor
