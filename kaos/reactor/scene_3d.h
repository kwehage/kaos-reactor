#pragma once

#include <QMatrix4x4>
#include <QVector3D>
#include <cstdint>
#include <vector>

namespace kaos::reactor {

struct Vertex3D {
    float x, y, z;
    float nx, ny, nz;
    float u, v;
};

struct Camera3D {
    QVector3D target{0.f, 0.f, 0.f};
    float     distance{3.f};
    float     azimuth{0.f};
    float     elevation{0.4f};
    float     fov_y{45.f};

    QVector3D  position() const;
    QMatrix4x4 view_matrix() const;
};

struct Light3D {
    QVector3D direction{0.577f, -0.577f, -0.577f};
    QVector3D color{1.f, 1.f, 1.f};
    float     intensity{3.f};
};

struct Scene3D {
    Camera3D  camera;
    Light3D   light;
    QVector3D mesh_albedo{0.7f, 0.5f, 0.9f};
    float     mesh_metallic{0.1f};
    float     mesh_roughness{0.4f};
};

struct alignas(16) Scene3DUBO {
    float model[16]{};
    float view[16]{};
    float proj[16]{};
    float camera_pos[4]{};
    float light_dir[4]{};
    float light_color[4]{};  // [3] = intensity
    float albedo[4]{};
    float material[4]{};     // [0]=metallic, [1]=roughness, [2]=ao
    float audio[4]{};        // [0]=rms, [1]=bass, [2]=beat, [3]=onset
};
static_assert(sizeof(Scene3DUBO) == 288);

void make_sphere(std::vector<Vertex3D>& verts, std::vector<uint32_t>& indices,
                 int sectors = 48, int stacks = 24);

} // namespace kaos::reactor
