#pragma once

#include <QMatrix4x4>
#include <QQuaternion>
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
    QVector3D   target{0.f, 0.f, 0.f};
    float       distance{3.f};
    float       fov_y{45.f};
    // Initial pose: camera at (0, sin(0.4), cos(0.4))*3, looking at origin.
    QQuaternion orientation = QQuaternion::fromAxisAndAngle(
        1.f, 0.f, 0.f, -0.4f * (180.f / 3.14159265358979f));

    QVector3D  position() const;
    QMatrix4x4 view_matrix() const;
};

struct Light3D {
    QVector3D direction{0.577f, -0.577f, -0.577f};
    QVector3D color{1.f, 1.f, 1.f};
    float     intensity{3.f};
};

struct Transform3D {
    QVector3D position{0.f, 0.f, 0.f};
    float pitch{0.f};
    float yaw{0.f};
    float roll{0.f};
    float scale{1.f};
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
    float light_color[4]{};   // w = intensity
    float albedo[4]{};
    float material[4]{};      // x=metallic, y=roughness
    float audio[4]{};         // x = Clouds input (kAudioScene), rest unused
    float audio2[4]{};        // y = Roughness input (kAudioScene), rest unused
    float light2_dir[4]{};
    float light2_color[4]{};  // w = intensity
    float emissive[4]{};      // rgb = color, w = Pulse envelope
    float params[4]{};        // x=pulse_amount, y=disp_scale, z=emissive_amount, w=roughness_amount
    float ambient[4]{};       // rgb = color, w = intensity
};
static_assert(sizeof(Scene3DUBO) == 384);

Mesh3D make_sphere(int sectors = 48, int stacks = 24);
Mesh3D make_cube();

} // namespace kaos::reactor
