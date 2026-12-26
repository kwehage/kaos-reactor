#include "kaos/reactor/scene_loader.h"

#include <QFileInfo>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <numeric>
#include <string>

// ── tinygltf (single-header, implementation in this TU) ──────────────────────
#include <nlohmann/json.hpp>
#define TINYGLTF_NO_INCLUDE_JSON
#define TINYGLTF_NO_STB_IMAGE
#define TINYGLTF_NO_STB_IMAGE_WRITE
#define TINYGLTF_IMPLEMENTATION
#include "tiny_gltf.h"

// ── tinyobjloader (single-header, implementation in this TU) ─────────────────
#define TINYOBJLOADER_IMPLEMENTATION
#include <MaterialXRender/External/TinyObjLoader/tiny_obj_loader.h>

namespace kaos::reactor {

// ── Camera auto-fit ──────────────────────────────────────────────────────────

static void fit_camera(Scene3D& scene) {
    if (scene.meshes.empty()) return;

    float min_x = FLT_MAX, min_y = FLT_MAX, min_z = FLT_MAX;
    float max_x = -FLT_MAX, max_y = -FLT_MAX, max_z = -FLT_MAX;

    for (const auto& mesh : scene.meshes) {
        for (const auto& v : mesh.vertices) {
            min_x = std::min(min_x, v.x); max_x = std::max(max_x, v.x);
            min_y = std::min(min_y, v.y); max_y = std::max(max_y, v.y);
            min_z = std::min(min_z, v.z); max_z = std::max(max_z, v.z);
        }
    }

    float cx = (min_x + max_x) * 0.5f;
    float cy = (min_y + max_y) * 0.5f;
    float cz = (min_z + max_z) * 0.5f;

    float dx = max_x - min_x;
    float dy = max_y - min_y;
    float dz = max_z - min_z;
    float radius = std::sqrt(dx*dx + dy*dy + dz*dz) * 0.5f;

    scene.camera.target   = {cx, cy, cz};
    scene.camera.distance = std::max(radius * 2.5f, 0.1f);
}

// ── glTF loader ──────────────────────────────────────────────────────────────

static Mesh3D extract_primitive(const tinygltf::Model& model,
                                const tinygltf::Primitive& prim,
                                const std::string& mesh_name) {
    Mesh3D out;
    out.name = QString::fromStdString(mesh_name);

    auto pos_it = prim.attributes.find("POSITION");
    if (pos_it == prim.attributes.end()) return out;

    auto accessor_data = [&](int idx) -> std::pair<const uint8_t*, int> {
        const auto& acc = model.accessors[idx];
        const auto& bv  = model.bufferViews[acc.bufferView];
        const uint8_t* ptr = model.buffers[bv.buffer].data.data()
                           + bv.byteOffset + acc.byteOffset;
        return {ptr, acc.ByteStride(bv)};
    };

    const auto& pos_acc   = model.accessors[pos_it->second];
    auto [pos_ptr, pos_s] = accessor_data(pos_it->second);
    int n = int(pos_acc.count);
    out.vertices.resize(n);

    for (int i = 0; i < n; ++i) {
        const float* p = reinterpret_cast<const float*>(pos_ptr + i * pos_s);
        out.vertices[i].x = p[0];
        out.vertices[i].y = p[1];
        out.vertices[i].z = p[2];
    }

    auto norm_it = prim.attributes.find("NORMAL");
    if (norm_it != prim.attributes.end()) {
        auto [np, ns] = accessor_data(norm_it->second);
        for (int i = 0; i < n; ++i) {
            const float* p = reinterpret_cast<const float*>(np + i * ns);
            out.vertices[i].nx = p[0];
            out.vertices[i].ny = p[1];
            out.vertices[i].nz = p[2];
        }
    } else {
        for (auto& v : out.vertices) { v.nx = 0.f; v.ny = 1.f; v.nz = 0.f; }
    }

    auto uv_it = prim.attributes.find("TEXCOORD_0");
    if (uv_it != prim.attributes.end()) {
        auto [up, us] = accessor_data(uv_it->second);
        for (int i = 0; i < n; ++i) {
            const float* p = reinterpret_cast<const float*>(up + i * us);
            out.vertices[i].u = p[0];
            out.vertices[i].v = p[1];
        }
    }

    if (prim.indices >= 0) {
        const auto& idx_acc = model.accessors[prim.indices];
        const auto& bv      = model.bufferViews[idx_acc.bufferView];
        const uint8_t* dp   = model.buffers[bv.buffer].data.data()
                            + bv.byteOffset + idx_acc.byteOffset;
        int count = int(idx_acc.count);
        out.indices.resize(count);
        if (idx_acc.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT) {
            for (int i = 0; i < count; ++i)
                out.indices[i] = *reinterpret_cast<const uint32_t*>(dp + i * 4);
        } else if (idx_acc.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT) {
            for (int i = 0; i < count; ++i)
                out.indices[i] = *reinterpret_cast<const uint16_t*>(dp + i * 2);
        } else if (idx_acc.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE) {
            for (int i = 0; i < count; ++i)
                out.indices[i] = uint32_t(dp[i]);
        }
    } else {
        out.indices.resize(n);
        std::iota(out.indices.begin(), out.indices.end(), 0u);
    }

    if (prim.material >= 0 && prim.material < int(model.materials.size())) {
        const auto& pbr  = model.materials[prim.material].pbrMetallicRoughness;
        out.material.albedo = QVector3D(
            float(pbr.baseColorFactor[0]),
            float(pbr.baseColorFactor[1]),
            float(pbr.baseColorFactor[2]));
        out.material.metallic  = float(pbr.metallicFactor);
        out.material.roughness = float(pbr.roughnessFactor);
    }

    return out;
}

static Scene3D load_gltf(const QString& path) {
    tinygltf::Model    model;
    tinygltf::TinyGLTF loader;
    std::string err, warn;

    std::string p = path.toStdString();
    bool ok = path.endsWith(".glb", Qt::CaseInsensitive)
        ? loader.LoadBinaryFromFile(&model, &err, &warn, p)
        : loader.LoadASCIIFromFile(&model, &err, &warn, p);

    if (!ok) return {};

    Scene3D scene;
    scene.source_path = path;

    for (const auto& mesh : model.meshes) {
        for (const auto& prim : mesh.primitives) {
            Mesh3D m = extract_primitive(model, prim, mesh.name);
            if (!m.vertices.empty())
                scene.meshes.push_back(std::move(m));
        }
    }

    fit_camera(scene);
    return scene;
}

// ── OBJ loader ───────────────────────────────────────────────────────────────

static Scene3D load_obj(const QString& path) {
    tinyobj::attrib_t              attrib;
    std::vector<tinyobj::shape_t>    shapes;
    std::vector<tinyobj::material_t> materials;
    std::string warn, err;

    std::string p        = path.toStdString();
    std::string base_dir = p.substr(0, p.find_last_of("/\\") + 1);

    if (!tinyobj::LoadObj(&attrib, &shapes, &materials, &warn, &err,
                          p.c_str(), base_dir.c_str()))
        return {};

    Scene3D scene;
    scene.source_path = path;

    for (const auto& shape : shapes) {
        Mesh3D mesh;
        mesh.name = QString::fromStdString(shape.name);

        // Tracks original position index per expanded vertex (needed for smooth normal gen).
        std::vector<int> vertex_pos_idx;

        size_t index_offset = 0;
        for (size_t f = 0; f < shape.mesh.num_face_vertices.size(); ++f) {
            int fv = int(shape.mesh.num_face_vertices[f]);
            // Fan-triangulate: (0,1,2), (0,2,3), ...
            for (int t = 1; t < fv - 1; ++t) {
                for (int vi : {0, t, t + 1}) {
                    tinyobj::index_t idx = shape.mesh.indices[index_offset + vi];
                    Vertex3D v{};
                    v.x = float(attrib.vertices[3 * idx.vertex_index + 0]);
                    v.y = float(attrib.vertices[3 * idx.vertex_index + 1]);
                    v.z = float(attrib.vertices[3 * idx.vertex_index + 2]);
                    if (idx.normal_index >= 0) {
                        v.nx = float(attrib.normals[3 * idx.normal_index + 0]);
                        v.ny = float(attrib.normals[3 * idx.normal_index + 1]);
                        v.nz = float(attrib.normals[3 * idx.normal_index + 2]);
                    }
                    if (idx.texcoord_index >= 0) {
                        v.u =        float(attrib.texcoords[2 * idx.texcoord_index + 0]);
                        v.v = 1.f  - float(attrib.texcoords[2 * idx.texcoord_index + 1]);
                    }
                    vertex_pos_idx.push_back(idx.vertex_index);
                    mesh.indices.push_back(uint32_t(mesh.vertices.size()));
                    mesh.vertices.push_back(v);
                }
            }
            index_offset += fv;
        }

        // If the file had no normals, generate smooth (area-weighted Phong) normals.
        // Accumulate the unweighted cross-product for each face into its three
        // original vertex positions, then normalize — this is area-weighted averaging.
        if (attrib.normals.empty()) {
            const int n_pos = int(attrib.vertices.size() / 3);
            std::vector<float> accum(n_pos * 3, 0.f);
            for (size_t t = 0; t + 2 < mesh.indices.size(); t += 3) {
                const auto& v0 = mesh.vertices[mesh.indices[t]];
                const auto& v1 = mesh.vertices[mesh.indices[t + 1]];
                const auto& v2 = mesh.vertices[mesh.indices[t + 2]];
                float ax = v1.x-v0.x, ay = v1.y-v0.y, az = v1.z-v0.z;
                float bx = v2.x-v0.x, by = v2.y-v0.y, bz = v2.z-v0.z;
                float nx = ay*bz - az*by;
                float ny = az*bx - ax*bz;
                float nz = ax*by - ay*bx;
                for (uint32_t vi : {mesh.indices[t], mesh.indices[t+1], mesh.indices[t+2]}) {
                    int pi = vertex_pos_idx[vi];
                    accum[pi*3+0] += nx;
                    accum[pi*3+1] += ny;
                    accum[pi*3+2] += nz;
                }
            }
            for (size_t i = 0; i < mesh.vertices.size(); i++) {
                int pi = vertex_pos_idx[i];
                float nx = accum[pi*3+0], ny = accum[pi*3+1], nz = accum[pi*3+2];
                float len = std::sqrt(nx*nx + ny*ny + nz*nz);
                if (len > 1e-6f) { nx /= len; ny /= len; nz /= len; }
                mesh.vertices[i].nx = nx;
                mesh.vertices[i].ny = ny;
                mesh.vertices[i].nz = nz;
            }
        }

        int mat_id = shape.mesh.material_ids.empty() ? -1 : shape.mesh.material_ids[0];
        if (mat_id >= 0 && mat_id < int(materials.size())) {
            const auto& m = materials[mat_id];
            mesh.material.albedo    = {m.diffuse[0], m.diffuse[1], m.diffuse[2]};
            mesh.material.metallic  = m.metallic;
            mesh.material.roughness = m.roughness > 0.f ? m.roughness : 0.5f;
        }

        if (!mesh.vertices.empty())
            scene.meshes.push_back(std::move(mesh));
    }

    fit_camera(scene);
    return scene;
}

// ── Public dispatch ───────────────────────────────────────────────────────────

Scene3D SceneLoader::load(const QString& path) {
    const QString ext = QFileInfo(path).suffix().toLower();
    if (ext == "gltf" || ext == "glb") return load_gltf(path);
    if (ext == "obj")                  return load_obj(path);
    return {};
}

} // namespace kaos::reactor
