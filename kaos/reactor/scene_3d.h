#pragma once

#include <QMatrix4x4>
#include <QString>
#include <QVector3D>
#include <cstdint>
#include <vector>

namespace kaos::reactor {

struct Vertex3D {
    float x, y, z;
    float nx, ny, nz;
    float u, v;
};

struct Material3D {
    QVector3D albedo{0.7f, 0.5f, 0.9f};
    float     metallic{0.0f};
    float     roughness{0.5f};
};

struct Mesh3D {
    std::vector<Vertex3D>  vertices;
    std::vector<uint32_t>  indices;
    Material3D             material;
    QString                name;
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
    Camera3D            camera;
    Light3D             light;
    std::vector<Mesh3D> meshes;
    QString             source_path;
};

struct alignas(16) Scene3DUBO {
    float model[16]{};
    float view[16]{};
    float proj[16]{};
    float camera_pos[4]{};
    float light_dir[4]{};
    float light_color[4]{};
    float albedo[4]{};
    float material[4]{};
    float audio[4]{};
};
static_assert(sizeof(Scene3DUBO) == 288);

Mesh3D make_sphere(int sectors = 48, int stacks = 24);

} // namespace kaos::reactor
