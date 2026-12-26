#include "kaos/reactor/splat_cloud.h"

#include <QFile>
#include <QFileInfo>
#include <QFloat16>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <map>
#include <string>

namespace kaos::reactor {

static uint32_t float_bits(float f) {
    uint32_t u;
    std::memcpy(&u, &f, sizeof(u));
    return u;
}

static uint32_t half_bits(float f) {
    const qfloat16 h(f);
    uint16_t u;
    std::memcpy(&u, &h, sizeof(u));
    return u;
}

static uint32_t pack_half2(float lo, float hi) {
    return half_bits(lo) | (half_bits(hi) << 16);
}

static float unpack_half(uint32_t word, int high) {
    const uint16_t u = uint16_t(high ? word >> 16 : word & 0xffffu);
    qfloat16 h;
    std::memcpy(static_cast<void*>(&h), &u, sizeof(u));
    return float(h);
}

static float sigmoid(float x) { return 1.f / (1.f + std::exp(-x)); }

bool SplatLoader::is_splat_file(const QString& path) {
    const QString ext = QFileInfo(path).suffix().toLower();
    return ext == "ply" || ext == "splat";
}

// One Gaussian as read from a file, in source coordinates.
struct RawSplat {
    float pos[3];
    float log_scale[3];
    float rot[4];      // w x y z
    float opacity;     // [0, 1]
    float sh[48];      // coefficient-major [k * 3 + rgb], k < sh_coeffs
};

// Packs `raw` into `cloud` at index `i` (normalization applied later, see normalize()).
static void pack(SplatCloud& cloud, int i, const RawSplat& raw) {
    float q[4] = {raw.rot[0], raw.rot[1], raw.rot[2], raw.rot[3]};
    float n = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    if (!(n > 1e-12f)) { q[0] = 1.f; q[1] = q[2] = q[3] = 0.f; n = 1.f; }
    for (float& c : q) c /= n;

    uint32_t* g = cloud.geom.data() + size_t(i) * SplatCloud::kGeomWords;
    g[0] = float_bits(raw.pos[0]);
    g[1] = float_bits(raw.pos[1]);
    g[2] = float_bits(raw.pos[2]);
    g[3] = float_bits(std::clamp(raw.opacity, 0.f, 1.f));
    // Log scales are stored as they come; normalize() adds log(scale factor) later.
    g[4] = pack_half2(raw.log_scale[0], raw.log_scale[1]);
    g[5] = pack_half2(raw.log_scale[2], q[0]);
    g[6] = pack_half2(q[1], q[2]);
    g[7] = pack_half2(q[3], 0.f);

    uint32_t* s = cloud.sh.data() + size_t(i) * cloud.sh_words;
    const int halves = cloud.sh_coeffs * 3;
    for (int w = 0; w < cloud.sh_words; ++w) {
        const float lo = 2 * w     < halves ? raw.sh[2 * w]     : 0.f;
        const float hi = 2 * w + 1 < halves ? raw.sh[2 * w + 1] : 0.f;
        s[w] = pack_half2(lo, hi);
    }
}

static void allocate(SplatCloud& cloud, int count, int degree) {
    cloud.count     = count;
    cloud.sh_degree = degree;
    cloud.sh_coeffs = (degree + 1) * (degree + 1);
    cloud.sh_words  = (cloud.sh_coeffs * 3 + 1) / 2;
    cloud.geom.assign(size_t(count) * SplatCloud::kGeomWords, 0u);
    cloud.sh.assign(size_t(count) * cloud.sh_words, 0u);
}

// Re-centres on the median mean and scales so the median distance from it is kTargetExtent.
// Captures of open scenes have a far background; the median keeps the subject in reach.
static void normalize(SplatCloud& cloud) {
    static constexpr float kTargetExtent = 1.5f;
    const int n = cloud.count;
    if (n == 0) return;
    auto pos = [&](int i, int axis) {
        float f;
        std::memcpy(&f, &cloud.geom[size_t(i) * SplatCloud::kGeomWords + axis], sizeof(f));
        return f;
    };

    // Statistics on an evenly spaced sample: exact enough, and fast for millions.
    const int step = std::max(1, n / 200000);
    std::vector<float> sample;
    sample.reserve(size_t(n / step + 1));
    float c[3];
    for (int axis = 0; axis < 3; ++axis) {
        sample.clear();
        for (int i = 0; i < n; i += step) sample.push_back(pos(i, axis));
        auto mid = sample.begin() + sample.size() / 2;
        std::nth_element(sample.begin(), mid, sample.end());
        c[axis] = *mid;
    }
    sample.clear();
    for (int i = 0; i < n; i += step) {
        const float dx = pos(i, 0) - c[0], dy = pos(i, 1) - c[1], dz = pos(i, 2) - c[2];
        sample.push_back(std::sqrt(dx * dx + dy * dy + dz * dz));
    }
    auto p50 = sample.begin() + sample.size() / 2;
    std::nth_element(sample.begin(), p50, sample.end());
    const float extent = std::max(*p50, 1e-6f);
    const float k      = kTargetExtent / extent;
    const float log_k  = std::log(k);

    float radius = 0.f;
    for (int i = 0; i < n; ++i) {
        uint32_t* g = cloud.geom.data() + size_t(i) * SplatCloud::kGeomWords;
        float p[3];
        for (int axis = 0; axis < 3; ++axis) {
            p[axis] = (pos(i, axis) - c[axis]) * k;
            g[axis] = float_bits(p[axis]);
        }
        radius = std::max(radius, std::sqrt(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]));
        // Scales are logs: multiplying by k adds log k.
        g[4] = pack_half2(unpack_half(g[4], 0) + log_k, unpack_half(g[4], 1) + log_k);
        g[5] = pack_half2(unpack_half(g[5], 0) + log_k, unpack_half(g[5], 1));
    }
    cloud.source_center = QVector3D(c[0], c[1], c[2]);
    cloud.source_scale  = k;
    cloud.center        = QVector3D(0.f, 0.f, 0.f);
    cloud.extent        = kTargetExtent;
    cloud.radius        = radius;
}

// ── .ply ─────────────────────────────────────────────────────────────────────

struct PlyProperty {
    std::string name;
    int         type{0};    // byte size; negative = signed int, 100+ = float/double
    int         size{0};
    int         offset{0};
};

static bool ply_type(const std::string& t, int& size, int& kind) {
    // kind: 0 = unsigned int, 1 = signed int, 2 = float
    static const std::map<std::string, std::pair<int, int>> kTypes{
        {"char", {1, 1}},   {"int8", {1, 1}},    {"uchar", {1, 0}},  {"uint8", {1, 0}},
        {"short", {2, 1}},  {"int16", {2, 1}},   {"ushort", {2, 0}}, {"uint16", {2, 0}},
        {"int", {4, 1}},    {"int32", {4, 1}},   {"uint", {4, 0}},   {"uint32", {4, 0}},
        {"float", {4, 2}},  {"float32", {4, 2}}, {"double", {8, 2}}, {"float64", {8, 2}},
    };
    auto it = kTypes.find(t);
    if (it == kTypes.end()) return false;
    size = it->second.first;
    kind = it->second.second;
    return true;
}

static float read_ply_value(const uchar* p, int size, int kind) {
    switch (kind) {
    case 2:
        if (size == 4) { float f; std::memcpy(&f, p, 4); return f; }
        { double d; std::memcpy(&d, p, 8); return float(d); }
    case 1:
        if (size == 1) return float(int8_t(p[0]));
        if (size == 2) { int16_t v; std::memcpy(&v, p, 2); return float(v); }
        { int32_t v; std::memcpy(&v, p, 4); return float(v); }
    default:
        if (size == 1) return float(p[0]);
        if (size == 2) { uint16_t v; std::memcpy(&v, p, 2); return float(v); }
        { uint32_t v; std::memcpy(&v, p, 4); return float(v); }
    }
}

static SplatCloud load_ply(const QString& path) {
    SplatCloud cloud;
    cloud.source_path = path;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        cloud.error = "Cannot open " + path;
        return cloud;
    }
    const qint64 file_size = file.size();
    const uchar* data = file.map(0, file_size);
    if (!data) {
        cloud.error = "Cannot map " + path;
        return cloud;
    }

    // Header: ASCII lines up to "end_header\n".
    qint64 pos = 0;
    auto next_line = [&]() -> std::string {
        std::string line;
        while (pos < file_size && data[pos] != '\n') line.push_back(char(data[pos++]));
        if (pos < file_size) ++pos;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        return line;
    };
    if (next_line() != "ply") {
        cloud.error = "Not a PLY file";
        return cloud;
    }

    struct Element {
        std::string name;
        qint64      count{0};
        int         stride{0};
        std::vector<PlyProperty> props;
        bool        has_list{false};
    };
    std::vector<Element> elements;
    bool binary_le = false;
    for (;;) {
        if (pos >= file_size) {
            cloud.error = "Truncated PLY header";
            return cloud;
        }
        const std::string line = next_line();
        if (line == "end_header") break;
        std::vector<std::string> tok;
        {
            size_t i = 0;
            while (i < line.size()) {
                while (i < line.size() && line[i] == ' ') ++i;
                size_t j = i;
                while (j < line.size() && line[j] != ' ') ++j;
                if (j > i) tok.push_back(line.substr(i, j - i));
                i = j;
            }
        }
        if (tok.empty()) continue;
        if (tok[0] == "format" && tok.size() >= 2) {
            binary_le = tok[1] == "binary_little_endian";
        } else if (tok[0] == "element" && tok.size() >= 3) {
            Element e;
            e.name  = tok[1];
            e.count = std::stoll(tok[2]);
            elements.push_back(e);
        } else if (tok[0] == "property" && tok.size() >= 3 && !elements.empty()) {
            Element& e = elements.back();
            if (tok[1] == "list") { e.has_list = true; continue; }
            PlyProperty p;
            int kind = 0;
            if (!ply_type(tok[1], p.size, kind)) {
                cloud.error = QString("Unsupported PLY property type: %1")
                                  .arg(QString::fromStdString(tok[1]));
                return cloud;
            }
            p.type   = kind;
            p.name   = tok[2];
            p.offset = e.stride;
            e.stride += p.size;
            e.props.push_back(p);
        }
    }
    if (!binary_le) {
        cloud.error = "Only binary little-endian PLY files are supported";
        return cloud;
    }

    // Skip elements before "vertex" (none in practice) and find the vertex block.
    qint64 offset = pos;
    const Element* vertex = nullptr;
    for (const Element& e : elements) {
        if (e.name == "vertex") { vertex = &e; break; }
        if (e.has_list) {
            cloud.error = "Unsupported PLY layout (list before vertex data)";
            return cloud;
        }
        offset += e.count * e.stride;
    }
    if (!vertex || vertex->has_list) {
        cloud.error = "PLY has no vertex element";
        return cloud;
    }
    for (const Element& e : elements) {
        if (e.name == "chunk") {
            cloud.error = "Compressed (PlayCanvas) PLY files are not supported; "
                          "export an uncompressed 3DGS .ply";
            return cloud;
        }
    }

    auto find = [&](const std::string& name) -> const PlyProperty* {
        for (const PlyProperty& p : vertex->props)
            if (p.name == name) return &p;
        return nullptr;
    };
    const PlyProperty* px[3]  = {find("x"), find("y"), find("z")};
    const PlyProperty* ps[3]  = {find("scale_0"), find("scale_1"), find("scale_2")};
    const PlyProperty* pr[4]  = {find("rot_0"), find("rot_1"), find("rot_2"), find("rot_3")};
    const PlyProperty* po     = find("opacity");
    const PlyProperty* pdc[3] = {find("f_dc_0"), find("f_dc_1"), find("f_dc_2")};
    for (const PlyProperty* p : {px[0], px[1], px[2], ps[0], ps[1], ps[2],
                                 pr[0], pr[1], pr[2], pr[3], po, pdc[0], pdc[1], pdc[2]}) {
        if (!p) {
            cloud.error = "PLY is not a Gaussian splat (needs x y z, scale_*, rot_*, "
                          "opacity, f_dc_*)";
            return cloud;
        }
    }
    int rest = 0;
    while (find("f_rest_" + std::to_string(rest))) ++rest;
    // f_rest holds 3 * ((degree + 1)^2 - 1) values: 9, 24 or 45.
    int degree = 0;
    if      (rest >= 45) degree = 3;
    else if (rest >= 24) degree = 2;
    else if (rest >= 9)  degree = 1;
    const int rest_per_channel = rest / 3;
    std::vector<const PlyProperty*> prest(static_cast<size_t>(rest));
    for (int i = 0; i < rest; ++i) prest[size_t(i)] = find("f_rest_" + std::to_string(i));

    const qint64 count = vertex->count;
    if (count <= 0 || count > std::numeric_limits<int>::max() / SplatCloud::kGeomWords) {
        cloud.error = "PLY vertex count out of range";
        return cloud;
    }
    if (offset + count * vertex->stride > file_size) {
        cloud.error = "PLY file is truncated";
        return cloud;
    }

    allocate(cloud, int(count), degree);
    auto value = [](const uchar* row, const PlyProperty* p) {
        return read_ply_value(row + p->offset, p->size, p->type);
    };
    const int coeffs = cloud.sh_coeffs;
    RawSplat raw{};
    for (qint64 i = 0; i < count; ++i) {
        const uchar* row = data + offset + i * vertex->stride;
        for (int a = 0; a < 3; ++a) {
            raw.pos[a]       = value(row, px[a]);
            raw.log_scale[a] = value(row, ps[a]);
            raw.sh[a]        = value(row, pdc[a]);
        }
        for (int a = 0; a < 4; ++a) raw.rot[a] = value(row, pr[a]);
        raw.opacity = sigmoid(value(row, po));
        // f_rest is channel-major (all red coefficients, then green, then blue).
        for (int k = 1; k < coeffs; ++k)
            for (int c = 0; c < 3; ++c)
                raw.sh[k * 3 + c] = value(row, prest[size_t(c * rest_per_channel + (k - 1))]);
        pack(cloud, int(i), raw);
    }
    file.unmap(const_cast<uchar*>(data));
    normalize(cloud);
    return cloud;
}

// ── .splat (antimatter15) ────────────────────────────────────────────────────
// 32 bytes per Gaussian: float position[3], float scale[3] (linear), uint8 rgba
// (colour already evaluated from the DC term, alpha = opacity), uint8 rotation[4]
// (w x y z, each (q * 128) + 128).

static SplatCloud load_splat(const QString& path) {
    static constexpr int kRecord = 32;
    static constexpr float kShC0 = 0.28209479177387814f;
    SplatCloud cloud;
    cloud.source_path = path;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        cloud.error = "Cannot open " + path;
        return cloud;
    }
    const qint64 size = file.size();
    if (size < kRecord || size % kRecord != 0) {
        cloud.error = ".splat file size is not a multiple of 32 bytes";
        return cloud;
    }
    const uchar* data = file.map(0, size);
    if (!data) {
        cloud.error = "Cannot map " + path;
        return cloud;
    }
    const qint64 count = size / kRecord;
    if (count > std::numeric_limits<int>::max() / SplatCloud::kGeomWords) {
        cloud.error = ".splat file is too large";
        return cloud;
    }
    allocate(cloud, int(count), 0);
    RawSplat raw{};
    for (qint64 i = 0; i < count; ++i) {
        const uchar* r = data + i * kRecord;
        float f[6];
        std::memcpy(f, r, sizeof(f));
        for (int a = 0; a < 3; ++a) {
            raw.pos[a]       = f[a];
            raw.log_scale[a] = std::log(std::max(f[3 + a], 1e-12f));
        }
        const uchar* rgba = r + 24;
        for (int c = 0; c < 3; ++c) raw.sh[c] = (float(rgba[c]) / 255.f - 0.5f) / kShC0;
        raw.opacity = float(rgba[3]) / 255.f;
        const uchar* rot = r + 28;
        for (int a = 0; a < 4; ++a) raw.rot[a] = (float(rot[a]) - 128.f) / 128.f;
        pack(cloud, int(i), raw);
    }
    file.unmap(const_cast<uchar*>(data));
    normalize(cloud);
    return cloud;
}

SplatCloud SplatLoader::load(const QString& path) {
    const QString ext = QFileInfo(path).suffix().toLower();
    if (ext == "ply")   return load_ply(path);
    if (ext == "splat") return load_splat(path);
    SplatCloud cloud;
    cloud.source_path = path;
    cloud.error = "Unsupported splat format: " + ext;
    return cloud;
}

} // namespace kaos::reactor
