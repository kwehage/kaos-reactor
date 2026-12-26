#include "kaos/reactor/scene_3d.h"

#include <cmath>

namespace kaos::reactor {

static constexpr float kPi = 3.14159265358979f;

QVector3D Camera3D::position() const {
    return target + orientation.rotatedVector(QVector3D{0.f, 0.f, 1.f}) * distance;
}

QMatrix4x4 Camera3D::view_matrix() const {
    QVector3D up = orientation.rotatedVector(QVector3D{0.f, 1.f, 0.f});
    QMatrix4x4 m;
    m.lookAt(position(), target, up);
    return m;
}

Mesh3D make_sphere(int sectors, int stacks) {
    Mesh3D mesh;
    mesh.name = "Sphere";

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
            mesh.vertices.push_back({x, y, z, x, y, z, u, v});
        }
    }

    for (int st = 0; st < stacks; ++st) {
        for (int se = 0; se < sectors; ++se) {
            uint32_t v0 = uint32_t(st * (sectors + 1) + se);
            uint32_t v1 = v0 + 1;
            uint32_t v2 = v0 + uint32_t(sectors + 1);
            uint32_t v3 = v2 + 1;
            mesh.indices.insert(mesh.indices.end(), {v0, v2, v1, v1, v2, v3});
        }
    }

    return mesh;
}

Mesh3D make_cube() {
    Mesh3D mesh;
    mesh.name = "Cube";

    // 6 faces: normal, right, up, corner at (0,0)
    struct FaceDef { float nx, ny, nz, rx, ry, rz, ux, uy, uz, bx, by, bz; };
    static const FaceDef kFaces[6] = {
        { 0, 0, 1,  1, 0, 0,  0, 1, 0,  -0.5f,-0.5f, 0.5f}, // +Z front
        { 0, 0,-1, -1, 0, 0,  0, 1, 0,   0.5f,-0.5f,-0.5f}, // -Z back
        { 1, 0, 0,  0, 0,-1,  0, 1, 0,   0.5f,-0.5f, 0.5f}, // +X right
        {-1, 0, 0,  0, 0, 1,  0, 1, 0,  -0.5f,-0.5f,-0.5f}, // -X left
        { 0, 1, 0,  1, 0, 0,  0, 0,-1,  -0.5f, 0.5f, 0.5f}, // +Y top
        { 0,-1, 0,  1, 0, 0,  0, 0, 1,  -0.5f,-0.5f,-0.5f}, // -Y bottom
    };

    for (const auto& f : kFaces) {
        const uint32_t base = uint32_t(mesh.vertices.size());
        for (int j = 0; j < 4; ++j) {
            float s = (j & 1) ? 1.f : 0.f;
            float t = (j & 2) ? 1.f : 0.f;
            float px = f.bx + f.rx*s + f.ux*t;
            float py = f.by + f.ry*s + f.uy*t;
            float pz = f.bz + f.rz*s + f.uz*t;
            mesh.vertices.push_back({px, py, pz, f.nx, f.ny, f.nz, s, t});
        }
        mesh.indices.insert(mesh.indices.end(),
            {base, base+2, base+1, base+1, base+2, base+3});
    }
    return mesh;
}

} // namespace kaos::reactor
