#include "kaos/reactor/scene_3d.h"

#include <cmath>

namespace kaos::reactor {

static constexpr float kPi = 3.14159265358979f;

QVector3D Camera3D::position() const {
    float cos_el = std::cos(elevation);
    return target + QVector3D(
        distance * std::sin(azimuth) * cos_el,
        distance * std::sin(elevation),
        distance * std::cos(azimuth) * cos_el);
}

QMatrix4x4 Camera3D::view_matrix() const {
    QMatrix4x4 m;
    m.lookAt(position(), target, {0.f, 1.f, 0.f});
    return m;
}

void make_sphere(std::vector<Vertex3D>& verts, std::vector<uint32_t>& indices,
                 int sectors, int stacks) {
    verts.clear();
    indices.clear();

    for (int st = 0; st <= stacks; ++st) {
        float phi = kPi / 2.f - kPi * float(st) / float(stacks);
        float y   = std::sin(phi);
        float r   = std::cos(phi);

        for (int se = 0; se <= sectors; ++se) {
            float theta = 2.f * kPi * float(se) / float(sectors);
            float x = r * std::sin(theta);
            float z = r * std::cos(theta);
            float u = float(se) / float(sectors);
            float v = float(st) / float(stacks);
            verts.push_back({x, y, z, x, y, z, u, v});
        }
    }

    for (int st = 0; st < stacks; ++st) {
        for (int se = 0; se < sectors; ++se) {
            uint32_t v0 = static_cast<uint32_t>(st * (sectors + 1) + se);
            uint32_t v1 = v0 + 1;
            uint32_t v2 = v0 + static_cast<uint32_t>(sectors + 1);
            uint32_t v3 = v2 + 1;
            indices.insert(indices.end(), {v0, v2, v1, v1, v2, v3});
        }
    }
}

} // namespace kaos::reactor
