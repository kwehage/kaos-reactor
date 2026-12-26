#include "kaos/reactor/onnx_runtime.h"

#include <onnxruntime_c_api.h>

#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QThread>

#include <algorithm>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace kaos::reactor {

// The oldest ONNX Runtime C API this code uses (ONNX Runtime 1.16).
static constexpr int kMinApiVersion = 16;

// The first entry of OrtDmlApi (dml_provider_factory.h), which is not in the
// CPU package's headers.
struct OrtDmlApiHead {
    OrtStatus*(ORT_API_CALL* SessionOptionsAppendExecutionProvider_DML)(OrtSessionOptions* options,
                                                                        int device_id);
};

static QSettings Settings() {
    return QSettings(QSettings::IniFormat, QSettings::UserScope, "kaos-reactor", "kaos-reactor");
}

static QString& OverridePath() {
    static QString path;
    return path;
}

void OnnxRuntime::SetOverridePath(const QString& path) { OverridePath() = path; }

QString OnnxRuntime::ConfiguredPath() {
    if (!OverridePath().isEmpty()) return OverridePath();
    return Settings().value("depth/onnxruntime").toString();
}

void OnnxRuntime::SetConfiguredPath(const QString& path) {
    QSettings s = Settings();
    if (path.isEmpty()) s.remove("depth/onnxruntime");
    else s.setValue("depth/onnxruntime", path);
}

QString OnnxRuntime::UserGpuDir() {
    return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/onnxruntime-gpu";
}

OnnxRuntime& OnnxRuntime::Instance() {
    static OnnxRuntime runtime;
    return runtime;
}

QStringList OnnxRuntime::LibraryNames() {
#ifdef _WIN32
    return {"onnxruntime.dll"};
#else
    return {"libonnxruntime.so.1", "libonnxruntime.so"};
#endif
}

bool OnnxRuntime::HasGpuProvider(const QString& library_path) {
    const QDir dir = QFileInfo(library_path).absoluteDir();
#ifdef _WIN32
    return dir.exists("onnxruntime_providers_cuda.dll") || dir.exists("DirectML.dll");
#else
    return dir.exists("libonnxruntime_providers_cuda.so");
#endif
}

// The ONNX Runtime libraries at `location`: the file itself, or in the
// directory, its lib/, or one level of unpacked release directories below it.
void OnnxRuntime::AddCandidates(const QString& location, const QString& origin,
                                QList<Candidate>* out) {
    if (location.isEmpty()) return;
    const QFileInfo info(location);
    if (info.isFile()) {
        out->append({info.absoluteFilePath(), origin, HasGpuProvider(info.absoluteFilePath())});
        return;
    }
    if (!info.isDir()) return;
    QStringList dirs{info.absoluteFilePath(), info.absoluteFilePath() + "/lib"};
    const QDir dir(info.absoluteFilePath());
    for (const QString& sub : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        dirs << dir.absoluteFilePath(sub) + "/lib" << dir.absoluteFilePath(sub);
    }
    for (const QString& d : dirs) {
        for (const QString& name : LibraryNames()) {
            const QString p = d + "/" + name;
            if (QFileInfo(p).isFile()) {
                out->append({QFileInfo(p).absoluteFilePath(), origin, HasGpuProvider(p)});
                break;
            }
        }
    }
}

QList<OnnxRuntime::Candidate> OnnxRuntime::candidates() const {
    // A location set in Preferences is used as it is, GPU provider or not.
    QList<Candidate> configured, list;
    AddCandidates(ConfiguredPath(), "Preferences", &configured);
#ifdef KAOS_ORT_DEV_GPU_DIR
    AddCandidates(KAOS_ORT_DEV_GPU_DIR, "development GPU build", &list);
#endif
    AddCandidates(UserGpuDir(), "user GPU directory", &list);
#ifndef _WIN32
    for (const char* d : {"/usr/lib", "/usr/lib64", "/usr/lib/x86_64-linux-gnu", "/usr/local/lib"}) {
        for (const QString& name : LibraryNames()) {
            const QString p = QString(d) + "/" + name;
            if (QFileInfo(p).isFile()) {
                list.append({p, "system", HasGpuProvider(p)});
                break;
            }
        }
    }
#endif
    const QString app_dir = QCoreApplication::applicationDirPath();
    AddCandidates(app_dir + "/../lib/kaos-reactor", "bundled", &list);
#ifdef _WIN32
    AddCandidates(app_dir + "/onnxruntime.dll", "bundled", &list);
#endif
#ifdef KAOS_ORT_DEV_CPU_DIR
    AddCandidates(KAOS_ORT_DEV_CPU_DIR, "bundled (build tree)", &list);
#endif
    // GPU-capable libraries first, keeping the order within each group.
    std::stable_partition(list.begin(), list.end(), [](const Candidate& c) { return c.gpu; });
    return configured + list;
}

bool OnnxRuntime::try_load(const Candidate& c, QString* error) {
#ifdef _WIN32
    HMODULE h = LoadLibraryExW(reinterpret_cast<LPCWSTR>(QDir::toNativeSeparators(c.path).utf16()),
                               nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!h) {
        *error = QString("cannot load %1 (error %2)").arg(c.path).arg(GetLastError());
        return false;
    }
    auto get_base = reinterpret_cast<const OrtApiBase*(ORT_API_CALL*)()>(
        reinterpret_cast<void*>(GetProcAddress(h, "OrtGetApiBase")));
#else
    void* h = dlopen(QFile::encodeName(c.path).constData(), RTLD_NOW | RTLD_LOCAL);
    if (!h) {
        *error = QString("cannot load %1: %2").arg(c.path, QString::fromLocal8Bit(dlerror()));
        return false;
    }
    auto get_base = reinterpret_cast<const OrtApiBase*(ORT_API_CALL*)()>(dlsym(h, "OrtGetApiBase"));
#endif
    if (!get_base) {
        *error = c.path + " has no OrtGetApiBase";
        return false;
    }
    const OrtApiBase* base = get_base();
    const QString version = QString::fromUtf8(base->GetVersionString());
    // The C API version is the minor version of the release (1.32 has API 32).
    const QStringList parts = version.split('.');
    const int minor = parts.size() > 1 ? parts[1].toInt() : 0;
    const int want  = std::min(ORT_API_VERSION, minor);
    if (want < kMinApiVersion) {
        *error = QString("%1 is ONNX Runtime %2; 1.%3 or newer is needed")
                     .arg(c.path, version).arg(kMinApiVersion);
        return false;
    }
    const OrtApi* api = base->GetApi(uint32_t(want));
    if (!api) {
        *error = QString("%1 (ONNX Runtime %2) does not offer C API %3").arg(c.path, version).arg(want);
        return false;
    }
    OrtEnv* env = nullptr;
    if (OrtStatus* st = api->CreateEnv(ORT_LOGGING_LEVEL_ERROR, "kaos-reactor", &env)) {
        *error = c.path + ": " + QString::fromUtf8(api->GetErrorMessage(st));
        api->ReleaseStatus(st);
        return false;
    }
    handle_         = reinterpret_cast<void*>(h);
    api_            = api;
    env_            = env;
    library_path_   = c.path;
    library_origin_ = c.origin;
    library_gpu_    = c.gpu;
    version_        = version;
    return true;
}

OnnxRuntime::OnnxRuntime() {
    const QList<Candidate> list = candidates();
    QStringList tried;
    for (const Candidate& c : list) {
        QString error;
        if (try_load(c, &error)) {
            load_message_ = QString("ONNX Runtime %1 from %2 (%3%4)")
                                .arg(version_, library_path_, library_origin_,
                                     library_gpu_ ? ", with a GPU provider" : ", CPU only");
            qInfo("Model Depth: %s", qPrintable(load_message_));
            return;
        }
        tried << error;
    }
    load_message_ = list.isEmpty()
        ? QString("no ONNX Runtime library found (looked in Preferences, %1, the system "
                  "library directories and next to kaos-reactor)").arg(UserGpuDir())
        : "no ONNX Runtime library could be loaded: " + tried.join("; ");
    qWarning("Model Depth: %s", qPrintable(load_message_));
}

OnnxRuntime::~OnnxRuntime() {
    // The library stays loaded until the process exits: releasing the
    // environment from a static destructor can run after its threads are gone.
}

QString OnnxRuntime::take_error(OrtStatus* status) const {
    if (!status) return {};
    QString m = QString::fromUtf8(api_->GetErrorMessage(status)).trimmed();
    api_->ReleaseStatus(status);
    // Drop ONNX Runtime's source location and error code prefix.
    static const QRegularExpression prefix("^.*\\[ONNXRuntimeError\\] : \\d+ : \\w+ : ");
    m.remove(prefix);
    return m;
}

// The CUDA provider needs these at load time (and cuDNN loads its own parts by
// name later). Found under the user's GPU directories, they are loaded here, in
// whatever order their dependencies allow, so later lookups by name find them.
QString OnnxRuntime::preload_gpu_libraries() {
    if (preloaded_) return {};
    preloaded_ = true;
#ifdef _WIN32
    static const QStringList patterns = {"cudart64_*.dll", "cublasLt64_*.dll", "cublas64_*.dll",
                                         "cufft64_*.dll", "curand64_*.dll", "nvJitLink*.dll",
                                         "cudnn*.dll"};
#else
    static const QStringList patterns = {"libcudart.so.*", "libcublasLt.so.*", "libcublas.so.*",
                                         "libcufft.so.*", "libcurand.so.*", "libnvJitLink.so.*",
                                         "libcudnn*.so.*"};
#endif
    QStringList roots{UserGpuDir()};
    const QFileInfo configured(ConfiguredPath());
    if (configured.isDir()) roots << configured.absoluteFilePath();
    else if (configured.isFile()) roots << configured.absolutePath();
#ifndef _WIN32
    // NVIDIA's packages for Ubuntu and Fedora, and Arch's cuda package.
    roots << "/usr/local/cuda/lib64" << "/usr/local/cuda/targets/x86_64-linux/lib"
          << "/opt/cuda/lib64";
#endif
    QStringList files, dirs;
    for (const QString& root : roots) {
        if (!QFileInfo(root).isDir()) continue;
        QDirIterator it(root, patterns, QDir::Files, QDirIterator::Subdirectories |
                                                     QDirIterator::FollowSymlinks);
        while (it.hasNext()) {
            const QString f = it.next();
            const QString name = QFileInfo(f).fileName();
            bool dup = false;
            for (const QString& g : files) dup = dup || QFileInfo(g).fileName() == name;
            if (dup) continue;
            files << f;
            const QString d = QFileInfo(f).absolutePath();
            if (!dirs.contains(d)) dirs << d;
        }
    }
    if (files.isEmpty()) return {};
    int loaded = 0;
    for (bool progress = true; progress && !files.isEmpty();) {
        progress = false;
        for (int i = 0; i < files.size();) {
#ifdef _WIN32
            const bool ok = LoadLibraryExW(
                reinterpret_cast<LPCWSTR>(QDir::toNativeSeparators(files[i]).utf16()), nullptr,
                LOAD_WITH_ALTERED_SEARCH_PATH) != nullptr;
#else
            const bool ok = dlopen(QFile::encodeName(files[i]).constData(), RTLD_NOW | RTLD_GLOBAL) != nullptr;
#endif
            if (ok) {
                ++loaded;
                files.removeAt(i);
                progress = true;
            } else {
                ++i;
            }
        }
    }
    return QString("%1 CUDA/cuDNN libraries from %2").arg(loaded).arg(dirs.join(", "));
}

OrtSessionOptions* OnnxRuntime::base_options() const {
    OrtSessionOptions* so = nullptr;
    if (api_->CreateSessionOptions(&so)) return nullptr;
    // Leave a core for the interface.
    take_error(api_->SetIntraOpNumThreads(so, std::max(1, QThread::idealThreadCount() - 1)));
    take_error(api_->SetSessionGraphOptimizationLevel(so, ORT_ENABLE_ALL));
    return so;
}

OrtSession* OnnxRuntime::open(const QString& model_path, OrtSessionOptions* options,
                              QString* error) const {
    OrtSession* session = nullptr;
#ifdef _WIN32
    const std::wstring p = QDir::toNativeSeparators(model_path).toStdWString();
    OrtStatus* st = api_->CreateSession(env_, p.c_str(), options, &session);
#else
    const QByteArray p = QFile::encodeName(model_path);
    OrtStatus* st = api_->CreateSession(env_, p.constData(), options, &session);
#endif
    if (st) {
        *error = take_error(st);
        return nullptr;
    }
    return session;
}

OrtSession* OnnxRuntime::create_session(const QString& model_path, bool allow_gpu,
                                        QString* provider, QString* message) {
    if (!api_) {
        *provider = "";
        *message  = load_message_;
        return nullptr;
    }
    QString why_cpu;
    if (!allow_gpu) {
        why_cpu = "the GPU was turned off for this run";
    } else if (!library_gpu_) {
        why_cpu = QString("this ONNX Runtime (%1, %2) has no GPU provider; to use the GPU, "
                          "install a GPU-enabled ONNX Runtime (README: GPU depth)")
                      .arg(library_path_, library_origin_);
    } else {
        QStringList failures;
        const QString preloaded = preload_gpu_libraries();
        if (!preloaded.isEmpty()) qInfo("Model Depth: loaded %s", qPrintable(preloaded));
        // CUDA, on Linux and Windows.
        if (OrtSessionOptions* so = base_options()) {
            OrtCUDAProviderOptionsV2* cuda = nullptr;
            QString err = take_error(api_->CreateCUDAProviderOptions(&cuda));
            if (err.isEmpty()) {
                const char* keys[]   = {"device_id"};
                const char* values[] = {"0"};
                err = take_error(api_->UpdateCUDAProviderOptions(cuda, keys, values, 1));
                if (err.isEmpty())
                    err = take_error(api_->SessionOptionsAppendExecutionProvider_CUDA_V2(so, cuda));
                api_->ReleaseCUDAProviderOptions(cuda);
            }
            OrtSession* s = nullptr;
            if (err.isEmpty()) s = open(model_path, so, &err);
            api_->ReleaseSessionOptions(so);
            if (s) {
                *provider = "CUDA";
                *message  = QString("Model Depth runs on CUDA (ONNX Runtime %1 from %2, %3)")
                               .arg(version_, library_path_, library_origin_);
                return s;
            }
            failures << "CUDA: " + err;
        }
#ifdef _WIN32
        // DirectML, on Windows.
        if (OrtSessionOptions* so = base_options()) {
            const void* dml_api = nullptr;
            QString err = take_error(api_->GetExecutionProviderApi("DML", ORT_API_VERSION, &dml_api));
            if (err.isEmpty() && !dml_api) err = "this ONNX Runtime has no DirectML provider";
            if (err.isEmpty()) {
                take_error(api_->DisableMemPattern(so));
                take_error(api_->SetSessionExecutionMode(so, ORT_SEQUENTIAL));
                const auto* dml = static_cast<const OrtDmlApiHead*>(dml_api);
                err = take_error(dml->SessionOptionsAppendExecutionProvider_DML(so, 0));
            }
            OrtSession* s = nullptr;
            if (err.isEmpty()) s = open(model_path, so, &err);
            api_->ReleaseSessionOptions(so);
            if (s) {
                *provider = "DirectML";
                *message  = QString("Model Depth runs on DirectML (ONNX Runtime %1 from %2, %3)")
                               .arg(version_, library_path_, library_origin_);
                return s;
            }
            failures << "DirectML: " + err;
        }
#endif
        why_cpu = "the GPU provider failed (" + failures.join("; ") + ")";
    }
    OrtSessionOptions* so = base_options();
    if (!so) {
        *message = "cannot create ONNX Runtime session options";
        return nullptr;
    }
    QString err;
    OrtSession* s = open(model_path, so, &err);
    api_->ReleaseSessionOptions(so);
    if (!s) {
        *provider = "";
        *message  = "cannot open the depth model: " + err;
        return nullptr;
    }
    *provider = "CPU";
    *message  = QString("Model Depth runs on the CPU (ONNX Runtime %1 from %2): %3")
                   .arg(version_, library_path_, why_cpu);
    return s;
}

} // namespace kaos::reactor
