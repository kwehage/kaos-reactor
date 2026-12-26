#include "kaos/reactor/splat_cloud.h"

#include <QFile>
#include <QFileInfo>
#include <QFloat16>
#include <zlib.h>
#include <zstd.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <map>
#include <numbers>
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
    return ext == "ply" || ext == "splat" || ext == "spz";
}

bool SplatLoader::is_y_up(const QString& path) {
    return QFileInfo(path).suffix().toLower() == "spz";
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

struct PlyElement {
    std::string name;
    qint64      count{0};
    int         stride{0};
    std::vector<PlyProperty> props;
    bool        has_list{false};

    const PlyProperty* find(const std::string& prop) const {
        for (const PlyProperty& p : props)
            if (p.name == prop) return &p;
        return nullptr;
    }
};

// ── Compressed .ply (PlayCanvas / SuperSplat) ────────────────────────────────
// Gaussians come in chunks of 256 that share bounds ("chunk" element). Each vertex is four
// uints: position and log scale as 11-10-11 bit fractions of the chunk's bounds, rotation as
// the smallest three components (2-bit index of the largest, 3 × 10 bits), and colour as
// 8-bit RGBA (colour from the DC term, alpha = opacity), optionally within the chunk's colour
// bounds. An optional "sh" element holds f_rest_* as bytes.

static float unorm(uint32_t v, int bits) {
    return float(v & ((1u << bits) - 1u)) / float((1u << bits) - 1u);
}

static void load_compressed_ply(SplatCloud& cloud, const uchar* data, qint64 file_size,
                                qint64 header_end, const std::vector<PlyElement>& elements) {
    static constexpr float kShC0 = 0.28209479177387814f;
    const PlyElement* chunk = nullptr;
    const PlyElement* vertex = nullptr;
    const PlyElement* shel = nullptr;
    qint64 chunk_off = 0, vertex_off = 0, sh_off = 0;
    qint64 offset = header_end;
    for (const PlyElement& e : elements) {
        if (e.has_list) {
            cloud.error = "Unsupported compressed PLY layout (list property)";
            return;
        }
        if (e.name == "chunk")  { chunk = &e;  chunk_off = offset; }
        if (e.name == "vertex") { vertex = &e; vertex_off = offset; }
        if (e.name == "sh")     { shel = &e;   sh_off = offset; }
        offset += e.count * e.stride;
    }
    if (offset > file_size) {
        cloud.error = "Compressed PLY file is truncated";
        return;
    }
    if (!chunk || !vertex || vertex->count <= 0 ||
        vertex->count > std::numeric_limits<int>::max() / SplatCloud::kGeomWords ||
        chunk->count * 256 < vertex->count) {
        cloud.error = "Compressed PLY is missing its chunk or vertex data";
        return;
    }
    const char* kChunkNames[18] = {
        "min_x", "min_y", "min_z", "max_x", "max_y", "max_z",
        "min_scale_x", "min_scale_y", "min_scale_z", "max_scale_x", "max_scale_y", "max_scale_z",
        "min_r", "min_g", "min_b", "max_r", "max_g", "max_b"};
    const PlyProperty* cp[18];
    for (int i = 0; i < 18; ++i) {
        cp[i] = chunk->find(kChunkNames[i]);
        if (i < 12 && !cp[i]) {
            cloud.error = QString("Compressed PLY chunk lacks %1").arg(kChunkNames[i]);
            return;
        }
    }
    const bool color_bounds = cp[12] && cp[13] && cp[14] && cp[15] && cp[16] && cp[17];
    const char* kPacked[4] = {"packed_position", "packed_rotation", "packed_scale", "packed_color"};
    const PlyProperty* vp[4];
    for (int i = 0; i < 4; ++i) {
        vp[i] = vertex->find(kPacked[i]);
        if (!vp[i] || vp[i]->size != 4 || vp[i]->type == 2) {
            cloud.error = QString("Compressed PLY vertex lacks uint %1").arg(kPacked[i]);
            return;
        }
    }
    int rest = 0;
    std::vector<const PlyProperty*> prest;
    if (shel && shel->count >= vertex->count) {
        while (const PlyProperty* p = shel->find("f_rest_" + std::to_string(rest))) {
            prest.push_back(p);
            ++rest;
        }
    }
    int degree = 0;
    if      (rest >= 45) degree = 3;
    else if (rest >= 24) degree = 2;
    else if (rest >= 9)  degree = 1;
    const int rest_per_channel = rest / 3;

    allocate(cloud, int(vertex->count), degree);
    RawSplat raw{};
    float bounds[18]{};
    for (qint64 i = 0; i < vertex->count; ++i) {
        if (i % 256 == 0) {
            const uchar* row = data + chunk_off + (i / 256) * chunk->stride;
            for (int k = 0; k < 18; ++k)
                bounds[k] = cp[k] ? read_ply_value(row + cp[k]->offset, cp[k]->size, cp[k]->type) : 0.f;
        }
        const uchar* row = data + vertex_off + i * vertex->stride;
        uint32_t w[4];
        for (int k = 0; k < 4; ++k) std::memcpy(&w[k], row + vp[k]->offset, 4);

        const float f_pos[3] = {unorm(w[0] >> 21, 11), unorm(w[0] >> 11, 10), unorm(w[0], 11)};
        const float f_scl[3] = {unorm(w[2] >> 21, 11), unorm(w[2] >> 11, 10), unorm(w[2], 11)};
        for (int a = 0; a < 3; ++a) {
            raw.pos[a]       = bounds[a] + (bounds[3 + a] - bounds[a]) * f_pos[a];
            raw.log_scale[a] = bounds[6 + a] + (bounds[9 + a] - bounds[6 + a]) * f_scl[a];
        }

        // Rotation in PLY order (rot_0..3 = w x y z): the largest component is implied.
        const float norm = std::sqrt(2.f);
        const float s3[3] = {(unorm(w[1] >> 20, 10) - 0.5f) * norm,
                             (unorm(w[1] >> 10, 10) - 0.5f) * norm,
                             (unorm(w[1], 10) - 0.5f) * norm};
        const float m = std::sqrt(std::max(0.f, 1.f - (s3[0] * s3[0] + s3[1] * s3[1] + s3[2] * s3[2])));
        const int largest = int(w[1] >> 30);
        for (int a = 0, k = 0; a < 4; ++a) raw.rot[a] = a == largest ? m : s3[k++];

        float rgba[4] = {unorm(w[3] >> 24, 8), unorm(w[3] >> 16, 8), unorm(w[3] >> 8, 8),
                         unorm(w[3], 8)};
        if (color_bounds)
            for (int c = 0; c < 3; ++c) rgba[c] = bounds[12 + c] + (bounds[15 + c] - bounds[12 + c]) * rgba[c];
        for (int c = 0; c < 3; ++c) raw.sh[c] = (rgba[c] - 0.5f) / kShC0;
        raw.opacity = rgba[3];

        if (degree > 0) {
            const uchar* srow = data + sh_off + i * shel->stride;
            for (int k = 1; k < cloud.sh_coeffs; ++k)
                for (int c = 0; c < 3; ++c) {
                    const PlyProperty* p = prest[size_t(c * rest_per_channel + (k - 1))];
                    const float n = read_ply_value(srow + p->offset, p->size, p->type);
                    raw.sh[k * 3 + c] = ((n + 0.5f) / 256.f - 0.5f) * 8.f;
                }
        }
        pack(cloud, int(i), raw);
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

    std::vector<PlyElement> elements;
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
            PlyElement e;
            e.name  = tok[1];
            e.count = std::stoll(tok[2]);
            elements.push_back(e);
        } else if (tok[0] == "property" && tok.size() >= 3 && !elements.empty()) {
            PlyElement& e = elements.back();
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
    const PlyElement* vertex = nullptr;
    for (const PlyElement& e : elements) {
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
    for (const PlyElement& e : elements) {
        if (e.name == "chunk") {
            load_compressed_ply(cloud, data, file_size, pos, elements);
            file.unmap(const_cast<uchar*>(data));
            if (cloud.error.isEmpty()) normalize(cloud);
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

// ── .spz (Niantic) ───────────────────────────────────────────────────────────
// Versions 1–3: a gzip stream holding a 16-byte header (magic "NGSP", version, count,
// SH degree, fractional bits, flags, reserved) and then, attribute by attribute for all
// Gaussians: positions (24-bit fixed point; float16 in version 1), alphas (8-bit opacity),
// colours (8-bit, DC term scaled by 0.15), log scales (8-bit, /16 - 10), rotations (version 2:
// x y z as 8-bit, w implied; version 3: smallest three, 2 + 3 × 10 bits, x y z w order) and
// SH (8-bit, coefficient-major, colour inner). Data are in RUB coordinates (y up).
// Version 4 holds the same arrays (with version 3 rotations), each in its own zstd stream.

static bool gunzip(const uchar* data, qint64 size, std::vector<uchar>& out, QString& error) {
    z_stream zs{};
    if (inflateInit2(&zs, 16 + MAX_WBITS) != Z_OK) {
        error = "zlib initialisation failed";
        return false;
    }
    out.resize(size_t(std::max<qint64>(size * 3, 1 << 20)));
    zs.next_in  = const_cast<Bytef*>(data);
    zs.avail_in = uInt(std::min<qint64>(size, std::numeric_limits<uInt>::max()));
    qint64 consumed = 0;
    int rc = Z_OK;
    while (rc != Z_STREAM_END) {
        if (zs.total_out >= out.size()) out.resize(out.size() * 2);
        zs.next_out  = out.data() + zs.total_out;
        zs.avail_out = uInt(std::min<size_t>(out.size() - zs.total_out,
                                             std::numeric_limits<uInt>::max()));
        const uLong before = zs.total_in;
        rc = inflate(&zs, Z_NO_FLUSH);
        consumed += qint64(zs.total_in - before);
        if (zs.avail_in == 0 && consumed < size) {
            zs.next_in  = const_cast<Bytef*>(data + consumed);
            zs.avail_in = uInt(std::min<qint64>(size - consumed, std::numeric_limits<uInt>::max()));
        }
        if (rc != Z_OK && rc != Z_STREAM_END && rc != Z_BUF_ERROR) {
            error = QString("Corrupt gzip data (%1)").arg(zs.msg ? zs.msg : "zlib error");
            inflateEnd(&zs);
            return false;
        }
        if (rc == Z_BUF_ERROR && zs.avail_in == 0 && consumed >= size) {
            error = "Truncated gzip data";
            inflateEnd(&zs);
            return false;
        }
    }
    out.resize(zs.total_out);
    inflateEnd(&zs);
    return true;
}

// Reads a version 4 .spz into `out` as the attribute arrays back to back. Each stream must
// decompress to exactly the size its attribute needs, so a bad table cannot make the
// reader allocate more than the header's point count implies.
static bool read_spz_v4(const uchar* data, qint64 size, std::vector<uchar>& out,
                        uint32_t& version, uint32_t& count, int& degree, int& frac_bits,
                        QString& error) {
    static constexpr size_t kHeader = 32;
    static constexpr size_t kEntry  = 16;
    if (size_t(size) < kHeader) {
        error = ".spz header is truncated";
        return false;
    }
    uint32_t toc = 0;
    std::memcpy(&version, data + 4, 4);
    std::memcpy(&count, data + 8, 4);
    degree    = data[12];
    frac_bits = data[13];
    const int streams = data[15];
    std::memcpy(&toc, data + 16, 4);
    if (version != 4) {
        error = QString("Unsupported .spz version %1").arg(version);
        return false;
    }
    if (degree > 4 || count == 0 ||
        count > uint32_t(std::numeric_limits<int>::max() / SplatCloud::kGeomWords)) {
        error = ".spz header is out of range";
        return false;
    }
    const size_t n   = count;
    const size_t dim = size_t((degree + 1) * (degree + 1) - 1);
    // positions, alphas, colours, scales, rotations, SH; empty streams are left out.
    const size_t sizes[6] = {n * 9, n, n * 3, n * 3, n * 4, n * dim * 3};
    const int expected = degree > 0 ? 6 : 5;
    if (streams != expected || toc < kHeader ||
        uint64_t(toc) + uint64_t(streams) * kEntry > uint64_t(size)) {
        error = ".spz stream table is invalid";
        return false;
    }
    size_t total = 0;
    for (int i = 0; i < expected; ++i) total += sizes[i];
    out.resize(total);
    uint64_t offset = uint64_t(toc) + uint64_t(streams) * kEntry;
    size_t written = 0;
    for (int i = 0; i < expected; ++i) {
        uint64_t csize = 0, usize = 0;
        std::memcpy(&csize, data + toc + size_t(i) * kEntry, 8);
        std::memcpy(&usize, data + toc + size_t(i) * kEntry + 8, 8);
        if (usize != sizes[i] || csize > uint64_t(size) - offset) {
            error = QString(".spz stream %1 has the wrong size").arg(i);
            return false;
        }
        // The last stream may be followed by extension data in zstd skippable frames, which
        // ZSTD_decompress steps over.
        const size_t got = ZSTD_decompress(out.data() + written, sizes[i], data + offset,
                                           size_t(csize));
        if (ZSTD_isError(got) || got != sizes[i]) {
            error = QString(".spz stream %1 is corrupt (%2)")
                        .arg(i)
                        .arg(ZSTD_isError(got) ? ZSTD_getErrorName(got) : "short");
            return false;
        }
        written += sizes[i];
        offset += csize;
    }
    return true;
}

static SplatCloud load_spz(const QString& path) {
    static constexpr float kColorScale = 0.15f;
    SplatCloud cloud;
    cloud.source_path = path;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        cloud.error = "Cannot open " + path;
        return cloud;
    }
    const qint64 size = file.size();
    const uchar* data = file.map(0, size);
    if (!data || size < 4) {
        cloud.error = "Cannot read " + path;
        return cloud;
    }
    // Both layouts are read into one buffer: the header fields, then the attribute arrays
    // back to back from `base`, in file order.
    std::vector<uchar> buf;
    size_t base = 0;
    uint32_t magic = 0, version = 0, count = 0;
    int file_degree = 0, frac_bits = 0;
    if (std::memcmp(data, "NGSP", 4) == 0) {
        // Version 4: a plain 32-byte header, optional extension records, a table of
        // [compressed size, decompressed size] u64 pairs, then one zstd stream per attribute.
        const bool ok = read_spz_v4(data, size, buf, version, count, file_degree, frac_bits,
                                    cloud.error);
        file.unmap(const_cast<uchar*>(data));
        if (!ok) return cloud;
        magic = 0x5053474eu;
    } else if (data[0] == 0x1f && data[1] == 0x8b) {
        const bool ok = gunzip(data, size, buf, cloud.error);
        file.unmap(const_cast<uchar*>(data));
        if (!ok) return cloud;
        if (buf.size() < 16) {
            cloud.error = ".spz header is truncated";
            return cloud;
        }
        std::memcpy(&magic, buf.data(), 4);
        std::memcpy(&version, buf.data() + 4, 4);
        std::memcpy(&count, buf.data() + 8, 4);
        file_degree = buf[12];
        frac_bits   = buf[13];
        base        = 16;
        if (version < 1 || version > 3) {
            cloud.error = QString("Unsupported .spz version %1").arg(version);
            return cloud;
        }
    } else {
        file.unmap(const_cast<uchar*>(data));
        cloud.error = "Not an .spz file";
        return cloud;
    }
    if (magic != 0x5053474eu) {
        cloud.error = "Not an .spz file (bad magic)";
        return cloud;
    }
    if (file_degree > 4 || frac_bits > 24 || count == 0 ||
        count > uint32_t(std::numeric_limits<int>::max() / SplatCloud::kGeomWords)) {
        cloud.error = ".spz header is out of range";
        return cloud;
    }
    const size_t n        = count;
    const size_t file_dim = size_t((file_degree + 1) * (file_degree + 1) - 1);   // per channel
    const size_t pos_b    = n * 3 * (version == 1 ? 2 : 3);
    const size_t rot_b    = n * (version >= 3 ? 4 : 3);
    const size_t need     = base + pos_b + n + n * 3 + n * 3 + rot_b + n * file_dim * 3;
    if (buf.size() < need) {
        cloud.error = ".spz data is truncated";
        return cloud;
    }
    const uchar* pos   = buf.data() + base;
    const uchar* alpha = pos + pos_b;
    const uchar* color = alpha + n;
    const uchar* scale = color + n * 3;
    const uchar* rot   = scale + n * 3;
    const uchar* sh    = rot + rot_b;

    const int degree = std::min(file_degree, 3);   // degree 4 terms are dropped
    allocate(cloud, int(n), degree);
    const float fixed_scale = 1.f / float(1 << frac_bits);
    RawSplat raw{};
    for (size_t i = 0; i < n; ++i) {
        for (int a = 0; a < 3; ++a) {
            const size_t k = i * 3 + size_t(a);
            if (version == 1) {
                uint16_t h;
                std::memcpy(&h, pos + k * 2, 2);
                qfloat16 f;
                std::memcpy(static_cast<void*>(&f), &h, 2);
                raw.pos[a] = float(f);
            } else {
                int32_t v = int32_t(pos[k * 3]) | (int32_t(pos[k * 3 + 1]) << 8) |
                            (int32_t(pos[k * 3 + 2]) << 16);
                if (v & 0x800000) v |= int32_t(0xff000000u);
                raw.pos[a] = float(v) * fixed_scale;
            }
            raw.log_scale[a] = float(scale[k]) / 16.f - 10.f;
            raw.sh[a]        = (float(color[k]) / 255.f - 0.5f) / kColorScale;
        }
        raw.opacity = float(alpha[i]) / 255.f;

        float q[4];   // x y z w
        if (version >= 3) {
            const uchar* r = rot + i * 4;
            uint32_t comp = uint32_t(r[0]) | (uint32_t(r[1]) << 8) | (uint32_t(r[2]) << 16) |
                            (uint32_t(r[3]) << 24);
            static constexpr uint32_t kMask = (1u << 9) - 1u;
            const int largest = int(comp >> 30);
            float sum = 0.f;
            for (int c = 3; c >= 0; --c) {
                if (c == largest) continue;
                const uint32_t mag = comp & kMask;
                const bool neg = (comp >> 9) & 1u;
                comp >>= 10;
                q[c] = float(std::numbers::sqrt2 * 0.5) * float(mag) / float(kMask);
                if (neg) q[c] = -q[c];
                sum += q[c] * q[c];
            }
            q[largest] = std::sqrt(std::max(0.f, 1.f - sum));
        } else {
            const uchar* r = rot + i * 3;
            float sum = 0.f;
            for (int c = 0; c < 3; ++c) {
                q[c] = float(r[c]) / 127.5f - 1.f;
                sum += q[c] * q[c];
            }
            q[3] = std::sqrt(std::max(0.f, 1.f - sum));
        }
        raw.rot[0] = q[3]; raw.rot[1] = q[0]; raw.rot[2] = q[1]; raw.rot[3] = q[2];

        const uchar* s_i = sh + i * file_dim * 3;
        for (int k = 1; k < cloud.sh_coeffs; ++k)
            for (int c = 0; c < 3; ++c)
                raw.sh[k * 3 + c] = (float(s_i[size_t(k - 1) * 3 + size_t(c)]) - 128.f) / 128.f;
        pack(cloud, int(i), raw);
    }
    normalize(cloud);
    return cloud;
}

SplatCloud SplatLoader::load(const QString& path) {
    const QString ext = QFileInfo(path).suffix().toLower();
    if (ext == "ply")   return load_ply(path);
    if (ext == "splat") return load_splat(path);
    if (ext == "spz")   return load_spz(path);
    SplatCloud cloud;
    cloud.source_path = path;
    cloud.error = "Unsupported splat format: " + ext;
    return cloud;
}

} // namespace kaos::reactor
