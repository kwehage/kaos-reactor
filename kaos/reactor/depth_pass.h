#pragma once

#include <QString>

#include <atomic>
#include <functional>

namespace kaos::reactor {

// How a clip's depth is computed. Part of the cache key, so changing any of
// them computes the depth again.
struct DepthSettings {
    int   short_side{518};   // model input size (the shorter side, a multiple of 14)
    int   rate{10};          // model runs per second of video; 0 = every frame
    float smoothing{0.5f};   // 0..1: how much each depth map is blended with the last
    bool  allow_gpu{true};   // not part of the key: the result is the same either way
};

// The offline Model Depth pass. For a video it writes a depth video (FFV1,
// grey, Matroska) with a frame at the start time of every frame of the source,
// so a LayerDecoder reading it by the source frame's time gives that frame's
// depth; for a picture, a grey PNG. White is far, black near. The model runs at
// `rate`; the frames between are blended from the depth maps either side. The
// depth range of each map is taken from its 2nd and 98th percentiles, smoothed
// over time, and each map is blended with the last by `smoothing`, which takes
// out most of the flicker of a per-frame model. Everything is computed in order
// from the source alone, so the same settings always give the same file.
class DepthPass {
public:
    // The cached depth for `media_path`, whether or not it exists yet:
    // <CacheLocation>/depth/<key>.mkv or .png.
    static QString CachePath(const QString& media_path, bool is_video, const DepthSettings& s);

    struct Result {
        bool    ok{false};
        bool    cancelled{false};
        QString message;     // what happened, for the log and the status bar
        QString provider;    // "CUDA", "DirectML" or "CPU"
        int     frames{0};   // frames written
        int     model_runs{0};
        double  model_ms{0};     // average time per model run, after the first
        double  first_run_ms{0}; // the first, with the provider's set-up
        double  run_ms{0};       // average time inside ONNX Runtime, after the first
        double  total_s{0};
    };
    // Computes the depth of `media_path` into CachePath(). `progress` is called
    // from this thread with the fraction done. Runs on the calling thread.
    static Result Run(const QString& media_path, bool is_video, const DepthSettings& s,
                      const QString& model_path, const std::atomic<bool>* cancel,
                      const std::function<void(double)>& progress);
};

} // namespace kaos::reactor
