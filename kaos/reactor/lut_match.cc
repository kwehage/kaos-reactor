#include "kaos/reactor/lut_match.h"

#include <QFile>
#include <QFileInfo>
#include <QStringList>
#include <QTextStream>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace kaos::reactor {

// Colours in Oklab (Ottosson 2020): L lightness 0..1, a green-red, b blue-yellow.
struct Lab { float L, a, b; };

static float Decode(float c) {
    return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
}

static float Encode(float c) {
    c = std::clamp(c, 0.f, 1.f);
    return c <= 0.0031308f ? 12.92f * c : 1.055f * std::pow(c, 1.f / 2.4f) - 0.055f;
}

// Display colour (sRGB-encoded, 0..1) to Oklab.
static Lab ToLab(float r8, float g8, float b8) {
    const float r = Decode(r8), g = Decode(g8), b = Decode(b8);
    const float l = std::cbrt(0.4122214708f * r + 0.5363325363f * g + 0.0514459929f * b);
    const float m = std::cbrt(0.2119034982f * r + 0.6806995451f * g + 0.1073969566f * b);
    const float s = std::cbrt(0.0883024619f * r + 0.2817188376f * g + 0.6299787005f * b);
    return {0.2104542553f * l + 0.7936177850f * m - 0.0040720468f * s,
            1.9779984951f * l - 2.4285922050f * m + 0.4505937099f * s,
            0.0259040371f * l + 0.7827717662f * m - 0.8086757660f * s};
}

// Oklab to linear sRGB (not clamped).
static std::array<float, 3> ToLinear(const Lab& c) {
    const float l = c.L + 0.3963377774f * c.a + 0.2158037573f * c.b;
    const float m = c.L - 0.1055613458f * c.a - 0.0638541728f * c.b;
    const float s = c.L - 0.0894841775f * c.a - 1.2914855480f * c.b;
    const float l3 = l * l * l, m3 = m * m * m, s3 = s * s * s;
    return {+4.0767416621f * l3 - 3.3077115913f * m3 + 0.2309699292f * s3,
            -1.2684380046f * l3 + 2.6097574011f * m3 - 0.3413193965f * s3,
            -0.0041960863f * l3 - 0.7034186147f * m3 + 1.7076147010f * s3};
}

static bool InGamut(const std::array<float, 3>& rgb) {
    const float tol = 1e-4f;
    for (float v : rgb)
        if (v < -tol || v > 1.f + tol) return false;
    return true;
}

// Oklab to a display colour, keeping lightness and hue and giving up chroma until it
// fits in sRGB.
static std::array<float, 3> ToDisplay(Lab c) {
    c.L = std::clamp(c.L, 0.f, 1.f);
    std::array<float, 3> rgb = ToLinear(c);
    if (!InGamut(rgb)) {
        float lo = 0.f, hi = 1.f;
        for (int i = 0; i < 14; ++i) {
            const float k = 0.5f * (lo + hi);
            if (InGamut(ToLinear({c.L, c.a * k, c.b * k}))) lo = k;
            else hi = k;
        }
        rgb = ToLinear({c.L, c.a * lo, c.b * lo});
    }
    return {Encode(rgb[0]), Encode(rgb[1]), Encode(rgb[2])};
}

std::vector<float> IdentityLut(int size) {
    std::vector<float> t(size_t(size) * size_t(size) * size_t(size) * 4);
    const float s = 1.f / float(size - 1);
    size_t i = 0;
    for (int b = 0; b < size; ++b)
        for (int g = 0; g < size; ++g)
            for (int r = 0; r < size; ++r) {
                t[i++] = float(r) * s;
                t[i++] = float(g) * s;
                t[i++] = float(b) * s;
                t[i++] = 1.f;
            }
    return t;
}

// The pixels of a picture in Oklab, from a copy no bigger than 256 x 256.
static std::vector<Lab> Pixels(const QImage& image) {
    QImage small = image;
    if (small.width() > 256 || small.height() > 256)
        small = small.scaled(256, 256, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    small = small.convertToFormat(QImage::Format_RGB888);
    std::vector<Lab> px;
    px.reserve(size_t(small.width()) * size_t(small.height()));
    for (int y = 0; y < small.height(); ++y) {
        const uchar* row = small.constScanLine(y);
        for (int x = 0; x < small.width(); ++x)
            px.push_back(ToLab(row[3 * x] / 255.f, row[3 * x + 1] / 255.f, row[3 * x + 2] / 255.f));
    }
    return px;
}

// ── Lightness: histogram matching ───────────────────────────────────────────

static constexpr int kLBins = 256;

// Cumulative share of the pixels at or below each of kLBins + 1 evenly spaced
// lightness nodes. The histogram is blurred a little, and every bin gets a small
// floor, so the distribution is smooth and strictly increasing.
static std::vector<double> LightnessCdf(const std::vector<Lab>& px) {
    std::vector<double> h(kLBins, 0.0);
    for (const Lab& c : px)
        h[size_t(std::clamp(int(c.L * kLBins), 0, kLBins - 1))] += 1.0;
    std::vector<double> blurred(kLBins, 0.0);
    const int r = 4;
    const double sigma = 1.5;
    for (int i = 0; i < kLBins; ++i) {
        double sum = 0.0, wsum = 0.0;
        for (int k = -r; k <= r; ++k) {
            const int j = i + k;
            if (j < 0 || j >= kLBins) continue;
            const double w = std::exp(-0.5 * k * k / (sigma * sigma));
            sum += w * h[size_t(j)];
            wsum += w;
        }
        blurred[size_t(i)] = sum / wsum + 0.002 * double(px.size()) / kLBins;
    }
    std::vector<double> cdf(kLBins + 1, 0.0);
    for (int i = 0; i < kLBins; ++i) cdf[size_t(i + 1)] = cdf[size_t(i)] + blurred[size_t(i)];
    for (double& v : cdf) v /= cdf.back();
    return cdf;
}

// The lightness curve at kLBins + 1 nodes: the reference's lightness at the same
// share of pixels as the source's. Its slope is kept between 1/3 and 3, so no range
// of tones is crushed or stretched into bands, and it is smoothed.
static std::vector<float> LightnessCurve(const std::vector<Lab>& src, const std::vector<Lab>& ref) {
    const std::vector<double> fs = LightnessCdf(src), fr = LightnessCdf(ref);
    std::vector<double> f(kLBins + 1);
    size_t j = 0;
    for (int i = 0; i <= kLBins; ++i) {
        const double p = fs[size_t(i)];
        while (j + 1 < size_t(kLBins) && fr[j + 1] < p) ++j;
        const double d = fr[j + 1] - fr[j];
        const double u = d > 0.0 ? std::clamp((p - fr[j]) / d, 0.0, 1.0) : 0.0;
        f[size_t(i)] = (double(j) + u) / kLBins;
    }
    // Limit the slope, keeping the ends.
    const double h = 1.0 / kLBins;
    std::vector<double> step(kLBins);
    double total = 0.0;
    for (int i = 0; i < kLBins; ++i) {
        step[size_t(i)] = std::clamp(f[size_t(i + 1)] - f[size_t(i)], h / 3.0, 3.0 * h);
        total += step[size_t(i)];
    }
    const double span = f.back() - f.front();
    for (int i = 0; i < kLBins; ++i)
        f[size_t(i + 1)] = f[size_t(i)] + step[size_t(i)] * span / total;
    // Smooth with a moving average; the curve is extended past its ends by odd
    // reflection, so a straight line stays straight and the curve stays monotonic.
    for (int pass = 0; pass < 3; ++pass) {
        std::vector<double> g(f.size());
        const int r = 3;
        for (int i = 0; i <= kLBins; ++i) {
            double sum = 0.0;
            for (int k = -r; k <= r; ++k) {
                const int x = i + k;
                if (x < 0) sum += 2.0 * f.front() - f[size_t(-x)];
                else if (x > kLBins) sum += 2.0 * f.back() - f[size_t(2 * kLBins - x)];
                else sum += f[size_t(x)];
            }
            g[size_t(i)] = sum / (2 * r + 1);
        }
        f = std::move(g);
    }
    std::vector<float> out(f.size());
    for (size_t i = 0; i < f.size(); ++i) out[i] = float(std::clamp(f[i], 0.0, 1.0));
    return out;
}

static float Curve(const std::vector<float>& f, float L) {
    const float x = std::clamp(L, 0.f, 1.f) * kLBins;
    const int   i = std::min(int(x), kLBins - 1);
    return f[size_t(i)] + (f[size_t(i + 1)] - f[size_t(i)]) * (x - float(i));
}

// ── Colour: mean and spread of a/b at each lightness ─────────────────────────

struct ChromaStats {
    double ma{0}, mb{0};             // mean
    double caa{0}, cab{0}, cbb{0};   // covariance
};

static constexpr int kChromaBins = 9;   // at lightness 0, 1/8, ..., 1

struct ChromaTable {
    std::array<ChromaStats, kChromaBins> bins;
};

static ChromaTable MeasureChroma(const std::vector<Lab>& px) {
    const double sigma = 0.1;
    std::array<double, kChromaBins> w{};
    std::array<ChromaStats, kChromaBins> s{};
    ChromaStats all;
    for (const Lab& c : px) {
        all.ma += c.a;
        all.mb += c.b;
        for (int k = 0; k < kChromaBins; ++k) {
            const double d = c.L - double(k) / (kChromaBins - 1);
            const double wk = std::exp(-0.5 * d * d / (sigma * sigma));
            w[size_t(k)] += wk;
            s[size_t(k)].ma += wk * c.a;
            s[size_t(k)].mb += wk * c.b;
        }
    }
    const double n = double(std::max<size_t>(px.size(), 1));
    all.ma /= n;
    all.mb /= n;
    for (int k = 0; k < kChromaBins; ++k)
        if (w[size_t(k)] > 0.0) {
            s[size_t(k)].ma /= w[size_t(k)];
            s[size_t(k)].mb /= w[size_t(k)];
        }
    for (const Lab& c : px) {
        const double da = c.a - all.ma, db = c.b - all.mb;
        all.caa += da * da;
        all.cab += da * db;
        all.cbb += db * db;
        for (int k = 0; k < kChromaBins; ++k) {
            const double d = c.L - double(k) / (kChromaBins - 1);
            const double wk = std::exp(-0.5 * d * d / (sigma * sigma));
            const double ea = c.a - s[size_t(k)].ma, eb = c.b - s[size_t(k)].mb;
            s[size_t(k)].caa += wk * ea * ea;
            s[size_t(k)].cab += wk * ea * eb;
            s[size_t(k)].cbb += wk * eb * eb;
        }
    }
    all.caa /= n;
    all.cab /= n;
    all.cbb /= n;
    // Lightnesses with few pixels lean on the whole picture's statistics.
    const double n0 = 0.02 * n;
    ChromaTable t;
    for (int k = 0; k < kChromaBins; ++k) {
        ChromaStats& o = t.bins[size_t(k)];
        const double wk = w[size_t(k)];
        if (wk > 0.0) {
            s[size_t(k)].caa /= wk;
            s[size_t(k)].cab /= wk;
            s[size_t(k)].cbb /= wk;
        }
        const double lam = wk / (wk + n0);
        o.ma  = lam * s[size_t(k)].ma + (1 - lam) * all.ma;
        o.mb  = lam * s[size_t(k)].mb + (1 - lam) * all.mb;
        o.caa = lam * s[size_t(k)].caa + (1 - lam) * all.caa + 1e-4;
        o.cab = lam * s[size_t(k)].cab + (1 - lam) * all.cab;
        o.cbb = lam * s[size_t(k)].cbb + (1 - lam) * all.cbb + 1e-4;
    }
    return t;
}

static ChromaStats ChromaAt(const ChromaTable& t, float L) {
    const float x = std::clamp(L, 0.f, 1.f) * (kChromaBins - 1);
    const int   i = std::min(int(x), kChromaBins - 2);
    const double u = double(x) - i;
    const ChromaStats& p = t.bins[size_t(i)];
    const ChromaStats& q = t.bins[size_t(i + 1)];
    return {p.ma + u * (q.ma - p.ma), p.mb + u * (q.mb - p.mb), p.caa + u * (q.caa - p.caa),
            p.cab + u * (q.cab - p.cab), p.cbb + u * (q.cbb - p.cbb)};
}

// A symmetric 2 x 2 matrix [x y; y z].
struct Sym { double x, y, z; };

static Sym Mul(const Sym& p, const Sym& q, const Sym& r) {
    // p q r for symmetric p, r and symmetric product (p q r is symmetric when r = p).
    const double a = p.x * q.x + p.y * q.y, b = p.x * q.y + p.y * q.z;
    const double c = p.y * q.x + p.z * q.y, d = p.y * q.y + p.z * q.z;
    return {a * r.x + b * r.y, a * r.y + b * r.z, c * r.y + d * r.z};
}

// Square root of a symmetric positive definite matrix: (M + sqrt(det) I) / sqrt(tr + 2 sqrt(det)).
static Sym Sqrt(const Sym& m) {
    const double s = std::sqrt(std::max(m.x * m.z - m.y * m.y, 0.0));
    const double t = std::sqrt(std::max(m.x + m.z + 2.0 * s, 1e-30));
    return {(m.x + s) / t, m.y / t, (m.z + s) / t};
}

static Sym Inverse(const Sym& m) {
    const double d = std::max(m.x * m.z - m.y * m.y, 1e-30);
    return {m.z / d, -m.y / d, m.x / d};
}

// The linear map that carries a spread `a` onto a spread `b` with the least movement
// (the Monge-Kantorovich solution a^-1/2 (a^1/2 b a^1/2)^1/2 a^-1/2), its gains
// capped at 2.5 so a nearly grey source is not blown up into noise.
static Sym Transport(const Sym& a, const Sym& b) {
    const Sym ah = Sqrt(a), ahi = Inverse(ah);
    Sym t = Mul(ahi, Sqrt(Mul(ah, b, ah)), ahi);
    // Clamp the eigenvalues.
    const double tr = t.x + t.z, det = t.x * t.z - t.y * t.y;
    const double disc = std::sqrt(std::max(0.25 * tr * tr - det, 0.0));
    const double l1 = 0.5 * tr + disc, l2 = 0.5 * tr - disc;
    const double c1 = std::clamp(l1, 0.0, 2.5), c2 = std::clamp(l2, 0.0, 2.5);
    if (c1 == l1 && c2 == l2) return t;
    double vx = t.y, vy = l1 - t.x;   // eigenvector of l1
    if (std::abs(vx) + std::abs(vy) < 1e-12) { vx = 1.0; vy = 0.0; if (t.x < t.z) { vx = 0.0; vy = 1.0; } }
    const double n = std::hypot(vx, vy);
    vx /= n;
    vy /= n;
    return {c1 * vx * vx + c2 * vy * vy, (c1 - c2) * vx * vy, c1 * vy * vy + c2 * vx * vx};
}

// Smooths the table's change of colour (its output minus its input) with a [1 2 1]
// filter along each axis, so neighbouring entries cannot disagree sharply.
static void SmoothDisplacement(std::vector<float>& t, int n) {
    const std::vector<float> id = IdentityLut(n);
    std::vector<float> d(t.size());
    for (size_t i = 0; i < t.size(); ++i) d[i] = t[i] - id[i];
    auto at = [n](int r, int g, int b) { return (size_t(b) * size_t(n) * size_t(n) + size_t(g) * size_t(n) + size_t(r)) * 4; };
    for (int axis = 0; axis < 3; ++axis) {
        std::vector<float> e(d.size());
        for (int b = 0; b < n; ++b)
            for (int g = 0; g < n; ++g)
                for (int r = 0; r < n; ++r) {
                    int p[3] = {r, g, b}, q[3] = {r, g, b};
                    p[axis] = std::max(p[axis] - 1, 0);
                    q[axis] = std::min(q[axis] + 1, n - 1);
                    const size_t i = at(r, g, b), ip = at(p[0], p[1], p[2]), iq = at(q[0], q[1], q[2]);
                    for (int c = 0; c < 3; ++c)
                        e[i + size_t(c)] = 0.25f * d[ip + size_t(c)] + 0.5f * d[i + size_t(c)] + 0.25f * d[iq + size_t(c)];
                }
        d = std::move(e);
    }
    for (size_t i = 0; i < t.size(); ++i)
        t[i] = (i % 4 == 3) ? 1.f : std::clamp(id[i] + d[i], 0.f, 1.f);
}

std::vector<float> MatchLut(const QImage& source, const QImage& reference, int size) {
    const std::vector<Lab> src = Pixels(source), ref = Pixels(reference);
    if (src.empty() || ref.empty()) return IdentityLut(size);
    const std::vector<float> curve = LightnessCurve(src, ref);
    const ChromaTable cs = MeasureChroma(src), cr = MeasureChroma(ref);
    std::vector<float> t = IdentityLut(size);
    for (size_t i = 0; i < t.size(); i += 4) {
        const Lab c = ToLab(t[i], t[i + 1], t[i + 2]);
        const float L2 = Curve(curve, c.L);
        const ChromaStats s = ChromaAt(cs, c.L), r = ChromaAt(cr, L2);
        const Sym m = Transport({s.caa, s.cab, s.cbb}, {r.caa, r.cab, r.cbb});
        const double da = c.a - s.ma, db = c.b - s.mb;
        const Lab o{L2, float(r.ma + m.x * da + m.y * db), float(r.mb + m.y * da + m.z * db)};
        const std::array<float, 3> rgb = ToDisplay(o);
        t[i] = rgb[0];
        t[i + 1] = rgb[1];
        t[i + 2] = rgb[2];
    }
    SmoothDisplacement(t, size);
    return t;
}

std::vector<float> BlendLut(const std::vector<float>& full, int size, float amount) {
    if (amount >= 1.f) return full;
    std::vector<float> t = IdentityLut(size);
    if (amount <= 0.f || full.size() != t.size()) return t;
    for (size_t i = 0; i < t.size(); i += 4) {
        const Lab a = ToLab(t[i], t[i + 1], t[i + 2]);
        const Lab b = ToLab(full[i], full[i + 1], full[i + 2]);
        const std::array<float, 3> rgb = ToDisplay({a.L + amount * (b.L - a.L), a.a + amount * (b.a - a.a),
                                                    a.b + amount * (b.b - a.b)});
        t[i] = rgb[0];
        t[i + 1] = rgb[1];
        t[i + 2] = rgb[2];
    }
    return t;
}

QImage ApplyLut(const QImage& image, const std::vector<float>& t, int n) {
    QImage out = image.convertToFormat(QImage::Format_RGB888);
    if (n < 2 || t.size() != size_t(n) * size_t(n) * size_t(n) * 4) return out;
    auto at = [&](int r, int g, int b, int c) {
        return t[(size_t(b) * size_t(n) * size_t(n) + size_t(g) * size_t(n) + size_t(r)) * 4 + size_t(c)];
    };
    for (int y = 0; y < out.height(); ++y) {
        uchar* row = out.scanLine(y);
        for (int x = 0; x < out.width(); ++x) {
            float p[3];
            int   i0[3];
            float f[3];
            for (int c = 0; c < 3; ++c) {
                p[c]  = row[3 * x + c] / 255.f * float(n - 1);
                i0[c] = std::min(int(p[c]), n - 2);
                f[c]  = p[c] - float(i0[c]);
            }
            for (int c = 0; c < 3; ++c) {
                float v = 0.f;
                for (int k = 0; k < 8; ++k) {
                    const int dr = k & 1, dg = (k >> 1) & 1, db = (k >> 2) & 1;
                    const float w = (dr ? f[0] : 1.f - f[0]) * (dg ? f[1] : 1.f - f[1]) * (db ? f[2] : 1.f - f[2]);
                    v += w * at(i0[0] + dr, i0[1] + dg, i0[2] + db, c);
                }
                row[3 * x + c] = uchar(std::clamp(int(std::lround(v * 255.f)), 0, 255));
            }
        }
    }
    return out;
}

bool ReadCubeLut(const QString& path, std::vector<float>& rgba, int& size, QString& error) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        error = "Could not open " + path;
        return false;
    }
    size = 0;
    float lo[3] = {0.f, 0.f, 0.f}, hi[3] = {1.f, 1.f, 1.f};
    std::vector<float> rgb;
    while (!file.atEnd()) {
        const QString line = QString::fromUtf8(file.readLine()).trimmed();
        if (line.isEmpty() || line.startsWith('#')) continue;
        const QStringList f = line.split(' ', Qt::SkipEmptyParts);
        if (f[0] == "LUT_3D_SIZE" && f.size() > 1) {
            size = f[1].toInt();
        } else if (f[0] == "LUT_1D_SIZE") {
            error = "1D LUTs are not supported, only 3D (.cube with LUT_3D_SIZE).";
            return false;
        } else if (f[0] == "DOMAIN_MIN" && f.size() > 3) {
            for (int i = 0; i < 3; ++i) lo[i] = f[i + 1].toFloat();
        } else if (f[0] == "DOMAIN_MAX" && f.size() > 3) {
            for (int i = 0; i < 3; ++i) hi[i] = f[i + 1].toFloat();
        } else if (f.size() == 3) {
            bool ok0 = false, ok1 = false, ok2 = false;
            const float r = f[0].toFloat(&ok0), g = f[1].toFloat(&ok1), b = f[2].toFloat(&ok2);
            if (ok0 && ok1 && ok2) rgb.insert(rgb.end(), {r, g, b});
        }
    }
    if (size < 2 || size > 128) {
        error = "Missing or unsupported LUT_3D_SIZE.";
        return false;
    }
    const size_t count = size_t(size) * size_t(size) * size_t(size);
    if (rgb.size() != count * 3) {
        error = QString("Expected %1 entries, found %2.").arg(count).arg(rgb.size() / 3);
        return false;
    }
    // The shader looks the table up with colours in 0..1; outputs are mapped from the
    // file's domain to 0..1 as well.
    rgba.resize(count * 4);
    for (size_t i = 0; i < count; ++i) {
        for (int c = 0; c < 3; ++c)
            rgba[i * 4 + size_t(c)] = (rgb[i * 3 + size_t(c)] - lo[c]) / std::max(1e-6f, hi[c] - lo[c]);
        rgba[i * 4 + 3] = 1.f;
    }
    return true;
}

bool WriteCubeLut(const QString& path, const std::vector<float>& rgba, int size,
                  const QString& title, QString& error) {
    const size_t count = size_t(size) * size_t(size) * size_t(size);
    if (size < 2 || rgba.size() != count * 4) {
        error = "No table to save.";
        return false;
    }
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        error = "Could not write " + path;
        return false;
    }
    QTextStream out(&file);
    QString name = title;
    name.remove('"');
    out << "TITLE \"" << name << "\"\n";
    out << "# Made by kaos::reactor from a reference picture\n";
    out << "LUT_3D_SIZE " << size << "\n";
    out << "DOMAIN_MIN 0.0 0.0 0.0\nDOMAIN_MAX 1.0 1.0 1.0\n";
    for (size_t i = 0; i < count; ++i)
        out << QString::number(rgba[i * 4], 'f', 6) << ' ' << QString::number(rgba[i * 4 + 1], 'f', 6)
            << ' ' << QString::number(rgba[i * 4 + 2], 'f', 6) << '\n';
    out.flush();
    if (file.error() != QFileDevice::NoError) {
        error = "Could not write " + path;
        return false;
    }
    return true;
}

QByteArray PackLut(const std::vector<float>& rgba, int size) {
    const size_t count = size_t(size) * size_t(size) * size_t(size);
    if (size < 2 || rgba.size() != count * 4) return {};
    QByteArray raw;
    raw.resize(qsizetype(count * 6));
    auto* p = reinterpret_cast<uchar*>(raw.data());
    for (size_t i = 0; i < count; ++i)
        for (int c = 0; c < 3; ++c) {
            const auto v = uint16_t(std::lround(std::clamp(rgba[i * 4 + size_t(c)], 0.f, 1.f) * 65535.f));
            *p++ = uchar(v & 0xff);
            *p++ = uchar(v >> 8);
        }
    return raw.toBase64();
}

std::vector<float> UnpackLut(const QByteArray& packed, int size) {
    if (size < 2 || size > 128) return {};
    const size_t count = size_t(size) * size_t(size) * size_t(size);
    const QByteArray raw = QByteArray::fromBase64(packed);
    if (size_t(raw.size()) != count * 6) return {};
    const auto* p = reinterpret_cast<const uchar*>(raw.constData());
    std::vector<float> t(count * 4);
    for (size_t i = 0; i < count; ++i) {
        for (int c = 0; c < 3; ++c, p += 2) t[i * 4 + size_t(c)] = float(p[0] | (p[1] << 8)) / 65535.f;
        t[i * 4 + 3] = 1.f;
    }
    return t;
}

} // namespace kaos::reactor
