#pragma once

#include <QString>
#include <QStringList>

struct OrtApi;
struct OrtEnv;
struct OrtSession;
struct OrtSessionOptions;
struct OrtStatus;

namespace kaos::reactor {

// ONNX Runtime, loaded at run time (dlopen / LoadLibrary) rather than linked, so
// one kaos-reactor build uses a GPU-enabled ONNX Runtime when the user has
// installed one and the bundled CPU-only one otherwise. A location set in
// Preferences (a library file or a directory holding one) is used first, as it
// is. Otherwise the first of these that has a GPU execution provider beside it
// wins, and with none, the first that loads:
//   1. the user's unpacked onnxruntime-gpu release, in
//      <AppLocalDataLocation>/onnxruntime-gpu (for example
//      ~/.local/share/kaos-reactor/onnxruntime-gpu, or
//      %LOCALAPPDATA%\kaos-reactor\onnxruntime-gpu);
//   2. the system's ONNX Runtime (for example Arch's onnxruntime-cuda);
//   3. the CPU-only ONNX Runtime installed with kaos-reactor
// (a -Ddepth_gpu=cuda development build also looks in its GPU subproject).
// Sessions then try CUDA (Linux, Windows) or DirectML (Windows) and fall back to
// the CPU, saying which was used and why. NVIDIA's CUDA runtime and cuDNN
// libraries are loaded first from the user GPU directory (NVIDIA's
// redistributable archives unpacked anywhere inside it), the Preferences
// location, and /usr/local/cuda or /opt/cuda, so the CUDA provider finds them
// without any library path setting; otherwise from the system's library path.
class OnnxRuntime {
public:
    // The process-wide runtime, loaded on first use. A library cannot be
    // unloaded and replaced, so a new location takes effect after a restart.
    static OnnxRuntime& Instance();

    // The library location set in Preferences (empty: search as above).
    static QString ConfiguredPath();
    static void    SetConfiguredPath(const QString& path);
    // A location for this run only (the --onnxruntime option), before the first
    // use; it takes the place of the one in Preferences.
    static void    SetOverridePath(const QString& path);
    // Where users unpack Microsoft's onnxruntime-gpu release.
    static QString UserGpuDir();

    bool           loaded() const { return api_ != nullptr; }
    const OrtApi*  api() const { return api_; }
    OrtEnv*        env() const { return env_; }
    const QString& library_path() const { return library_path_; }
    const QString& version() const { return version_; }
    // Why loading failed, or the libraries that were tried.
    const QString& load_message() const { return load_message_; }

    // A session for the model at `path`, on the GPU if the runtime has a GPU
    // provider that works, else on the CPU. `provider` says which ("CUDA",
    // "DirectML" or "CPU") and `message` gives one line saying why. Null, with
    // `message` saying why, if no session could be made at all.
    OrtSession* create_session(const QString& model_path, bool allow_gpu, QString* provider,
                               QString* message);

    // The text of `status`, which is released; empty for success (null).
    QString take_error(OrtStatus* status) const;

private:
    OnnxRuntime();
    ~OnnxRuntime();
    OnnxRuntime(const OnnxRuntime&) = delete;
    OnnxRuntime& operator=(const OnnxRuntime&) = delete;

    struct Candidate {
        QString path;
        QString origin;   // "Preferences", "user GPU directory", "system", "bundled"
        bool    gpu{false};
    };
    static QStringList LibraryNames();
    static bool        HasGpuProvider(const QString& library_path);
    static void        AddCandidates(const QString& location, const QString& origin,
                                     QList<Candidate>* out);
    QList<Candidate>   candidates() const;
    bool               try_load(const Candidate& c, QString* error);
    OrtSessionOptions* base_options() const;
    // Loads the CUDA and cuDNN libraries found under the user's GPU directories;
    // returns where they came from (empty if none were found).
    QString            preload_gpu_libraries();
    OrtSession*        open(const QString& model_path, OrtSessionOptions* options,
                            QString* error) const;

    void*         handle_{nullptr};
    const OrtApi* api_{nullptr};
    OrtEnv*       env_{nullptr};
    QString       library_path_;
    QString       library_origin_;
    bool          library_gpu_{false};
    QString       version_;
    QString       load_message_;
    bool          preloaded_{false};
};

} // namespace kaos::reactor
