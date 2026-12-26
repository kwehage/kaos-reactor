#pragma once

#include <QString>
#include <QVector3D>

#include <cstdint>
#include <vector>

namespace kaos::reactor {

// A 3D Gaussian splat scene (Kerbl et al. 2023), packed the way the GPU reads it.
//
// Each Gaussian has a mean, an anisotropic scale, a rotation, an opacity and a colour
// given by spherical-harmonic coefficients up to degree 3. On load the scene is
// re-centred on its median and scaled so most of it fits a few units around the
// origin; the camera and transform sliders then work as they do for meshes.
struct SplatCloud {
    // Words per Gaussian in `geom`:
    //   0–2  mean (float bits), 3 opacity in [0, 1] (float bits)
    //   4    half2(log scale x, log scale y)
    //   5    half2(log scale z, rotation w)
    //   6    half2(rotation x, rotation y)
    //   7    half2(rotation z, 0)
    static constexpr int kGeomWords = 8;

    int count{0};
    int sh_degree{0};            // 0–3
    int sh_coeffs{1};            // (sh_degree + 1)^2
    int sh_words{2};             // words per Gaussian in `sh`: sh_coeffs * 3 halves, rounded up to even
    std::vector<uint32_t> geom;  // count * kGeomWords
    std::vector<uint32_t> sh;    // count * sh_words; halves ordered coefficient-major: [k * 3 + rgb]

    // Placement after normalization (object space).
    QVector3D center{0.f, 0.f, 0.f};  // median of the means (≈ origin after load)
    float     extent{1.f};            // median distance from `center`
    float     radius{1.f};            // largest distance from `center`

    // What was done to the source coordinates: object = (source - source_center) * source_scale.
    QVector3D source_center{0.f, 0.f, 0.f};
    float     source_scale{1.f};

    QString source_path;
    QString error;   // non-empty when loading failed

    bool empty() const { return count == 0; }
};

struct SplatLoader {
    // .ply (the 3DGS training output: x y z, f_dc_*, f_rest_*, opacity, scale_*, rot_*,
    // or the PlayCanvas / SuperSplat compressed layout), .splat (antimatter15: 32 bytes per
    // Gaussian, colour only) and .spz (Niantic, versions 1–3 gzip, version 4 zstd).
    static SplatCloud load(const QString& path);

    static bool is_splat_file(const QString& path);
    // True when the file's data is y-up (.spz is RUB); 3DGS captures are y-down.
    static bool is_y_up(const QString& path);
};

} // namespace kaos::reactor
