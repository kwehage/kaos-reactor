#pragma once

#include <QImage>
#include <QString>

#include <vector>

struct OrtSession;

namespace kaos::reactor {

// Depth Anything V2 Small (Apache-2.0), as exported to ONNX by the Hugging Face
// onnx-community from the official weights. Only this model is accepted: the
// Base, Large and Giant models are licensed CC-BY-NC-4.0 (non-commercial), which
// is incompatible with kaos-reactor's licence, and are refused.
struct DepthModelInfo {
    static const char* Name();
    static const char* Url();       // pinned to a repository revision
    static const char* Sha256();
    static qint64      Size();
    static const char* Notice();    // the licence notice shown before downloading
    // Where the downloaded model is kept: <CacheLocation>/models/.
    static QString     CachePath();
    // Empty if `path` is the pinned model; otherwise why it is refused.
    static QString     Check(const QString& path);
};

// Relative depth from one picture: 0 near, 1 far. One instance per thread.
class DepthModel {
public:
    DepthModel() = default;
    ~DepthModel();
    DepthModel(const DepthModel&) = delete;
    DepthModel& operator=(const DepthModel&) = delete;

    // Opens the model (checked with DepthModelInfo::Check) on the GPU if one
    // works, else the CPU. `message` gives the one-line reason either way.
    bool open(const QString& model_path, bool allow_gpu, QString* message);
    const QString& provider() const { return provider_; }
    // How long the last model run took inside ONNX Runtime, in milliseconds.
    double last_run_ms() const { return last_run_ms_; }

    // The model's raw output (inverse relative depth: larger is nearer) for
    // `image`, resized so its shorter side is `short_side` pixels (a multiple of
    // 14). `w` and `h` receive the size of the map.
    bool infer(const QImage& image, int short_side, std::vector<float>* out, int* w, int* h,
               QString* error);

private:
    bool run(const std::vector<float>& input, int w, int h, std::vector<float>* out, QString* error);
    void release();

    OrtSession* session_{nullptr};
    QString     provider_;
    QString     model_path_;
    QString     input_name_{"pixel_values"};
    QString     output_name_{"predicted_depth"};
    bool        checked_first_run_{false};
    double      last_run_ms_{0.0};
};

} // namespace kaos::reactor
