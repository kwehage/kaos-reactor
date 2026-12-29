// The 3D scene in a project file: meshes and primitives, the environment, the
// lights, the 3D effects, the 3D automation lanes and the camera's view settings.
// Particle effects and splat scenes are saved with the rest of the project (app.cc).

#include "kaos/reactor/app.h"
#include "kaos/reactor/automation_lane_widget.h"
#include "kaos/reactor/color_auto_lane_widget.h"
#include "kaos/reactor/preview_widget.h"
#include "kaos/reactor/scene_3d.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFileInfo>
#include <QJsonArray>
#include <QListWidget>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSlider>
#include <QStatusBar>

#include <algorithm>
#include <cmath>

namespace kaos::reactor {

// Values in the panels and in the asset list carry these item roles.
static constexpr int kRoleType    = Qt::UserRole;       // kAsset*
static constexpr int kRoleVisible = Qt::UserRole + 2;
static constexpr int kRoleObject  = Qt::UserRole + 3;
static constexpr int kTypeMesh = 0, kTypePrim = 1, kTypeEnvironment = 3;

static QJsonArray Vec3ToJson(const QVector3D& v) { return QJsonArray{v.x(), v.y(), v.z()}; }

static QVector3D Vec3FromJson(const QJsonValue& v, const QVector3D& fallback) {
    const QJsonArray a = v.toArray();
    if (a.size() != 3) return fallback;
    return QVector3D(float(a[0].toDouble()), float(a[1].toDouble()), float(a[2].toDouble()));
}

static QJsonObject TransformToJson(const Transform3D& t) {
    return QJsonObject{{"position", Vec3ToJson(t.position)}, {"pitch", t.pitch},
                       {"yaw", t.yaw}, {"roll", t.roll}, {"scale", t.scale}};
}

static Transform3D TransformFromJson(const QJsonObject& o) {
    Transform3D t;
    t.position = Vec3FromJson(o["position"], t.position);
    t.pitch    = float(o["pitch"].toDouble(t.pitch));
    t.yaw      = float(o["yaw"].toDouble(t.yaw));
    t.roll     = float(o["roll"].toDouble(t.roll));
    t.scale    = float(o["scale"].toDouble(t.scale));
    return t;
}

// The environment, field by field, so every value (also those without a control)
// comes back exactly.
static QJsonObject EnvironmentToJson(const EnvironmentParams& e) {
    const SkyParams&   s = e.sky;
    const CloudParams& c = e.clouds;
    const FloorParams& f = e.floor;
    return QJsonObject{
        {"sky", QJsonObject{
            {"sun_elevation", s.sun_elevation}, {"sun_azimuth", s.sun_azimuth},
            {"turbidity", s.turbidity}, {"sun_intensity", s.sun_intensity},
            {"exposure", s.exposure}, {"sun_disk_degrees", s.sun_disk_degrees},
            {"zenith", QJsonArray{s.zenith_r, s.zenith_g, s.zenith_b}},
            {"horizon", QJsonArray{s.horizon_r, s.horizon_g, s.horizon_b}},
            {"turbidity_auto", s.turbidity_auto}, {"sun_elevation_auto", s.sun_elevation_auto},
            {"exposure_auto", s.exposure_auto}}},
        {"clouds", QJsonObject{
            {"enabled", c.enabled}, {"coverage", c.coverage}, {"density", c.density},
            {"absorption", c.absorption}, {"anisotropy_g", c.anisotropy_g},
            {"base_altitude", c.base_altitude}, {"top_altitude", c.top_altitude},
            {"scale", c.scale}, {"wind_x", c.wind_x}, {"wind_y", c.wind_y},
            {"color", QJsonArray{c.cloud_color_r, c.cloud_color_g, c.cloud_color_b}},
            {"coverage_auto", c.coverage_auto}, {"density_auto", c.density_auto}}},
        {"floor", QJsonObject{
            {"enabled", f.enabled}, {"y_pos", f.y_pos}, {"tile_scale", f.tile_scale},
            {"roughness", f.roughness}, {"metallic", f.metallic},
            {"albedo", QJsonArray{f.albedo_r, f.albedo_g, f.albedo_b}},
            {"roughness_auto", f.roughness_auto}}},
    };
}

static void Rgb(const QJsonValue& v, float* r, float* g, float* b) {
    const QJsonArray a = v.toArray();
    if (a.size() != 3) return;
    *r = float(a[0].toDouble());
    *g = float(a[1].toDouble());
    *b = float(a[2].toDouble());
}

static void EnvironmentFromJson(const QJsonObject& o, EnvironmentParams* e) {
    const auto get = [](const QJsonObject& j, const char* k, float* v) {
        *v = float(j[k].toDouble(*v));
    };
    SkyParams& s = e->sky;
    const QJsonObject sky = o["sky"].toObject();
    get(sky, "sun_elevation", &s.sun_elevation);
    get(sky, "sun_azimuth", &s.sun_azimuth);
    get(sky, "turbidity", &s.turbidity);
    get(sky, "sun_intensity", &s.sun_intensity);
    get(sky, "exposure", &s.exposure);
    get(sky, "sun_disk_degrees", &s.sun_disk_degrees);
    Rgb(sky["zenith"], &s.zenith_r, &s.zenith_g, &s.zenith_b);
    Rgb(sky["horizon"], &s.horizon_r, &s.horizon_g, &s.horizon_b);
    get(sky, "turbidity_auto", &s.turbidity_auto);
    get(sky, "sun_elevation_auto", &s.sun_elevation_auto);
    get(sky, "exposure_auto", &s.exposure_auto);
    CloudParams& c = e->clouds;
    const QJsonObject cl = o["clouds"].toObject();
    c.enabled = cl["enabled"].toBool(c.enabled);
    get(cl, "coverage", &c.coverage);
    get(cl, "density", &c.density);
    get(cl, "absorption", &c.absorption);
    get(cl, "anisotropy_g", &c.anisotropy_g);
    get(cl, "base_altitude", &c.base_altitude);
    get(cl, "top_altitude", &c.top_altitude);
    get(cl, "scale", &c.scale);
    get(cl, "wind_x", &c.wind_x);
    get(cl, "wind_y", &c.wind_y);
    Rgb(cl["color"], &c.cloud_color_r, &c.cloud_color_g, &c.cloud_color_b);
    get(cl, "coverage_auto", &c.coverage_auto);
    get(cl, "density_auto", &c.density_auto);
    FloorParams& f = e->floor;
    const QJsonObject fl = o["floor"].toObject();
    f.enabled = fl["enabled"].toBool(f.enabled);
    get(fl, "y_pos", &f.y_pos);
    get(fl, "tile_scale", &f.tile_scale);
    get(fl, "roughness", &f.roughness);
    get(fl, "metallic", &f.metallic);
    Rgb(fl["albedo"], &f.albedo_r, &f.albedo_g, &f.albedo_b);
    get(fl, "roughness_auto", &f.roughness_auto);
}

// ── Assets ───────────────────────────────────────────────────────────────────

void App::set_asset_visible(QListWidgetItem* item, bool visible) {
    if (!item || item->data(kRoleVisible).toBool() == visible) return;
    // The eye button toggles the entry and tells the preview.
    if (QWidget* w = asset_browser_->itemWidget(item))
        for (QPushButton* b : w->findChildren<QPushButton*>()) {
            b->click();
            return;
        }
}

int App::add_primitive(int type) {
    Scene3D s;
    s.meshes = {type == 1 ? make_cube() : make_sphere()};
    if (!has_custom_scene_) {
        has_custom_scene_ = true;
        preview_widget_->clear_all_objects();
    }
    const int object_id = next_object_id_++;
    selected_object_id_ = object_id;
    mesh_materials_     = {s.meshes[0].material};
    object_materials_[object_id] = mesh_materials_;
    if (mesh_list_) {
        mesh_list_->clear();
        mesh_list_->setVisible(false);
    }
    preview_widget_->add_scene_object(s, object_id);
    preview_widget_->set_selected_object(object_id);

    const QString icon       = type == 1 ? "■" : "●";
    const QString icon_style = type == 1 ? "color: #fc8; font-size: 11px;"
                                         : "color: #afa; font-size: 11px;";
    const QString label      = type == 1 ? "Cube" : "Sphere";
    auto* item = new QListWidgetItem();
    item->setData(kRoleType, kTypePrim);
    item->setData(Qt::UserRole + 1, label);
    item->setData(kRoleVisible, true);
    item->setData(kRoleObject, object_id);
    auto* iw = make_asset_eye_item(icon, icon_style, label, item, [this, item](bool vis) {
        preview_widget_->set_object_visible(item->data(kRoleObject).toInt(), vis);
    });
    asset_browser_->addItem(item);
    asset_browser_->setItemWidget(item, iw);
    item->setSizeHint(iw->sizeHint());

    MeshAsset a;
    a.primitive = type;
    a.materials = mesh_materials_;
    apply_mesh_asset(object_id, a);
    asset_browser_->setCurrentItem(item);
    return object_id;
}

void App::add_environment_entry() {
    env_params_.active = true;
    env_active_        = true;
    preview_widget_->set_environment(env_params_);
    load_env_btn_->setEnabled(false);

    auto* item = new QListWidgetItem();
    item->setData(kRoleType, kTypeEnvironment);
    item->setData(kRoleVisible, true);
    auto* iw = make_asset_eye_item("☁", "color: #adf; font-size: 11px;", "Environment", item,
                                   [this](bool vis) {
        env_params_.active = vis;
        env_active_        = vis;
        if (vis) preview_widget_->set_environment(env_params_);
        else     preview_widget_->clear_environment();
    });
    asset_browser_->addItem(item);
    asset_browser_->setItemWidget(item, iw);
    item->setSizeHint(iw->sizeHint());
    asset_browser_->setCurrentItem(item);
}

void App::apply_mesh_asset(int object_id, const MeshAsset& saved) {
    MeshAsset& a = mesh_assets_[object_id];
    a = saved;
    preview_widget_->set_selected_object(object_id);
    selected_object_id_ = object_id;
    preview_widget_->set_object_transform(a.transform);
    preview_widget_->set_mesh_flat_shading(object_id, a.flat);
    for (int i = 0; i < int(a.materials.size()); ++i)
        preview_widget_->set_mesh_material(i, a.materials[size_t(i)]);
    object_materials_[object_id] = a.materials;
    mesh_materials_              = a.materials;
    for (int i = 0; i < asset_browser_->count(); ++i) {
        QListWidgetItem* it = asset_browser_->item(i);
        const int type = it->data(kRoleType).toInt();
        if ((type == kTypeMesh || type == kTypePrim) && it->data(kRoleObject).toInt() == object_id)
            set_asset_visible(it, a.visible);
    }
    show_mesh_settings(object_id);
}

void App::show_mesh_settings(int object_id) {
    auto it = mesh_assets_.find(object_id);
    if (it == mesh_assets_.end()) return;
    // Copy first: setting a slider pushes its value back into the asset.
    const MeshAsset a = it->second;
    const Transform3D& t = a.transform;
    live_pos_x_ = t.position.x();
    live_pos_y_ = t.position.y();
    live_pos_z_ = t.position.z();
    live_pitch_ = t.pitch;
    live_yaw_   = t.yaw;
    live_roll_  = t.roll;
    live_scale_ = t.scale;
    if (sl_pos_x_) {
        sl_pos_x_->setValue(int(std::lround(t.position.x())));
        sl_pos_y_->setValue(int(std::lround(t.position.y())));
        sl_pos_z_->setValue(int(std::lround(t.position.z())));
        sl_pitch_->setValue(int(std::lround(t.pitch)));
        sl_yaw_->setValue(int(std::lround(t.yaw)));
        sl_roll_->setValue(int(std::lround(t.roll)));
        sl_obj_scale_->setValue(int(std::lround(t.scale * 100.f)));
    }
    if (mesh_shading_combo_) {
        const QSignalBlocker block(mesh_shading_combo_);
        mesh_shading_combo_->setCurrentIndex(a.flat ? 1 : 0);
    }
    // Sliders move in whole units; keep the stored values exact.
    it->second = a;
    preview_widget_->set_object_transform(a.transform);
}

void App::remove_all_meshes() {
    for (int i = asset_browser_->count() - 1; i >= 0; --i) {
        QListWidgetItem* it = asset_browser_->item(i);
        const int type = it->data(kRoleType).toInt();
        if (type == kTypeMesh || type == kTypePrim) {
            preview_widget_->remove_scene_object(it->data(kRoleObject).toInt());
            delete asset_browser_->takeItem(i);
        } else if (type == kTypeEnvironment) {
            delete asset_browser_->takeItem(i);
        }
    }
    mesh_assets_.clear();
    object_materials_.clear();
    object_mesh_names_.clear();
    // The model loading now finishes, but is not added.
    mesh_queue_.erase(mesh_queue_.begin() + (scene_watcher_->isRunning() ? 1 : 0), mesh_queue_.end());
    if (scene_watcher_->isRunning() && !mesh_queue_.empty()) mesh_queue_.front().discard = true;
    has_custom_scene_   = false;
    selected_object_id_ = -1;
    env_active_         = false;
    env_params_         = EnvironmentParams{};
    preview_widget_->clear_environment();
    load_env_btn_->setEnabled(true);
    for (const auto& sync : env_sync_) sync();
}

// ── Lights ───────────────────────────────────────────────────────────────────

void App::apply_lights() {
    static constexpr float kPi = 3.14159265358979f;
    for (int i = 0; i < 2; ++i) {
        const float az = live_light_az_[i] * kPi / 180.f;
        const float el = live_light_el_[i] * kPi / 180.f;
        light_configs_[i].direction =
            QVector3D{std::cos(el) * std::sin(az), -std::sin(el), std::cos(el) * std::cos(az)}
                .normalized();
        light_configs_[i].color     = QVector3D{live_light_r_[i], live_light_g_[i], live_light_b_[i]};
        light_configs_[i].intensity = live_light_int_[i];
    }
    preview_widget_->set_key_light(light_configs_[0]);
    preview_widget_->set_fill_light(light_configs_[1]);
    preview_widget_->set_ambient_light(QVector3D{live_ambient_r_, live_ambient_g_, live_ambient_b_},
                                       live_ambient_int_);
}

// ── Project file ─────────────────────────────────────────────────────────────

QJsonObject App::scene_to_json() const {
    QJsonObject o;

    // Meshes and primitives, in list order.
    QJsonArray meshes;
    for (int i = 0; i < asset_browser_->count(); ++i) {
        const QListWidgetItem* it = asset_browser_->item(i);
        const int type = it->data(kRoleType).toInt();
        if (type != kTypeMesh && type != kTypePrim) continue;
        auto a = mesh_assets_.find(it->data(kRoleObject).toInt());
        if (a == mesh_assets_.end()) continue;
        QJsonArray materials;
        for (const Material3D& m : a->second.materials)
            materials.append(QJsonObject{{"albedo", Vec3ToJson(m.albedo)},
                                         {"metallic", m.metallic}, {"roughness", m.roughness}});
        QJsonObject mo{{"transform", TransformToJson(a->second.transform)},
                       {"flat", a->second.flat},
                       {"visible", it->data(kRoleVisible).toBool()},
                       {"materials", materials}};
        if (type == kTypePrim) mo["primitive"] = a->second.primitive == 1 ? "cube" : "sphere";
        else                   mo["path"]      = a->second.path;
        meshes.append(mo);
    }
    o["meshes"] = meshes;

    bool has_env = false;
    for (int i = 0; i < asset_browser_->count(); ++i)
        if (asset_browser_->item(i)->data(kRoleType).toInt() == kTypeEnvironment) has_env = true;
    if (has_env) {
        QJsonObject env = EnvironmentToJson(env_params_);
        env["visible"]  = env_active_;
        o["environment"] = env;
    }

    QJsonArray lights;
    for (int i = 0; i < 2; ++i)
        lights.append(QJsonObject{{"azimuth", live_light_az_[i]}, {"elevation", live_light_el_[i]},
                                  {"intensity", live_light_int_[i]},
                                  {"color", QJsonArray{live_light_r_[i], live_light_g_[i], live_light_b_[i]}}});
    o["lights"]  = lights;
    o["ambient"] = QJsonObject{
        {"color", QJsonArray{live_ambient_r_, live_ambient_g_, live_ambient_b_}},
        // The slider's value: with Auto on, the lane sets the live one.
        {"intensity", sl_ambient_int_ ? sl_ambient_int_->value() / 100.0 : double(live_ambient_int_)}};

    QJsonObject effects;
    for (const auto& [label, slider] : fx3d_sliders_) effects[label] = slider->value();
    o["effects"] = effects;

    // Automation lanes of the 3D panels (and the others made the same way), by
    // label and, where labels repeat, by which of them. Particle lanes are saved
    // with their particle effect.
    QJsonArray lanes, colour_lanes;
    QMap<QString, int> seen;
    for (const Auto3DEntry& e : auto_3d_entries_) {
        if (e.is_ptl) continue;
        QJsonArray pts;
        for (const ControlPoint& p : e.widget->points()) pts.append(QJsonArray{p.t, p.v});
        lanes.append(QJsonObject{{"label", e.widget->label()},
                                 {"index", seen[e.widget->label()]++},
                                 {"auto", e.auto_cb && e.auto_cb->isChecked()},
                                 {"points", pts}});
    }
    for (const ColorAutoEntry& e : color_auto_entries_) {
        if (e.is_ptl) continue;
        QJsonArray keys;
        for (const ColorKeyframe& k : e.lane->keyframes())
            keys.append(QJsonArray{k.t, k.color.name(QColor::HexArgb)});
        colour_lanes.append(QJsonObject{{"label", e.lane->label()},
                                        {"index", seen["colour " + e.lane->label()]++},
                                        {"auto", e.auto_cb && e.auto_cb->isChecked()},
                                        {"keys", keys}});
    }
    o["lanes"]        = lanes;
    o["colour_lanes"] = colour_lanes;

    if (particle_budget_combo_) o["max_particles"] = particle_budget_combo_->currentIndex();
    if (fov_slider_) o["fov"] = fov_slider_->value();
    if (frustum_slider_) o["frustum_depth"] = frustum_slider_->value();
    return o;
}

void App::scene_from_json(const QJsonObject& o, const QString& project_path) {
    remove_all_meshes();
    for (const QJsonValue& v : o["meshes"].toArray()) {
        const QJsonObject mo = v.toObject();
        MeshAsset a;
        a.transform = TransformFromJson(mo["transform"].toObject());
        a.flat      = mo["flat"].toBool();
        a.visible   = mo["visible"].toBool(true);
        for (const QJsonValue& m : mo["materials"].toArray()) {
            const QJsonObject mj = m.toObject();
            Material3D mat;
            mat.albedo    = Vec3FromJson(mj["albedo"], mat.albedo);
            mat.metallic  = float(mj["metallic"].toDouble(mat.metallic));
            mat.roughness = float(mj["roughness"].toDouble(mat.roughness));
            a.materials.push_back(mat);
        }
        if (mo.contains("primitive")) {
            a.primitive = mo["primitive"].toString() == "cube" ? 1 : 0;
            mesh_queue_.push_back(a);
        } else {
            a.path = mo["path"].toString();
            if (QFileInfo(a.path).isRelative())
                a.path = QFileInfo(project_path).absoluteDir().filePath(a.path);
            if (!QFileInfo::exists(a.path)) {
                statusBar()->showMessage("Missing 3D asset: " + a.path);
                continue;
            }
            mesh_queue_.push_back(a);
        }
    }
    if (!scene_watcher_->isRunning()) start_next_mesh_load();

    if (o.contains("environment")) {
        const QJsonObject env = o["environment"].toObject();
        EnvironmentFromJson(env, &env_params_);
        for (const auto& sync : env_sync_) sync();
        add_environment_entry();
        if (!env["visible"].toBool(true)) {
            for (int i = 0; i < asset_browser_->count(); ++i)
                if (asset_browser_->item(i)->data(kRoleType).toInt() == kTypeEnvironment)
                    set_asset_visible(asset_browser_->item(i), false);
        }
    }

    // Lights: the live values, then the panel of the light on show.
    const QJsonArray lights = o["lights"].toArray();
    for (int i = 0; i < 2 && i < lights.size(); ++i) {
        const QJsonObject l = lights[i].toObject();
        live_light_az_[i]  = float(l["azimuth"].toDouble(live_light_az_[i]));
        live_light_el_[i]  = float(l["elevation"].toDouble(live_light_el_[i]));
        live_light_int_[i] = float(l["intensity"].toDouble(live_light_int_[i]));
        Rgb(l["color"], &live_light_r_[i], &live_light_g_[i], &live_light_b_[i]);
    }
    const QJsonObject amb = o["ambient"].toObject();
    if (!amb.isEmpty()) {
        Rgb(amb["color"], &live_ambient_r_, &live_ambient_g_, &live_ambient_b_);
        live_ambient_int_ = float(amb["intensity"].toDouble(live_ambient_int_));
    }
    apply_lights();
    if (sl_ambient_int_) set_slider_quietly(sl_ambient_int_, int(std::lround(live_ambient_int_ * 100.f)));
    if (ambient_color_swatch_)
        ambient_color_swatch_->setStyleSheet(
            QString("background: %1; border: 1px solid #555; border-radius: 3px;")
                .arg(QColor::fromRgbF(live_ambient_r_, live_ambient_g_, live_ambient_b_).name()));
    if (light_list_) {
        const int row = light_list_->currentRow();
        light_list_->setCurrentRow(-1);
        light_list_->setCurrentRow(row);
    }

    const QJsonObject effects = o["effects"].toObject();
    for (const auto& [label, slider] : fx3d_sliders_) slider->setValue(effects[label].toInt(0));

    // Lanes: those the file names get its points, the others are cleared.
    const auto key = [](const QJsonObject& l) {
        return l["label"].toString() + '#' + QString::number(l["index"].toInt());
    };
    QMap<QString, QJsonObject> lanes, colour_lanes;
    for (const QJsonValue& v : o["lanes"].toArray()) lanes[key(v.toObject())] = v.toObject();
    for (const QJsonValue& v : o["colour_lanes"].toArray())
        colour_lanes[key(v.toObject())] = v.toObject();
    QMap<QString, int> seen;
    for (const Auto3DEntry& e : auto_3d_entries_) {
        if (e.is_ptl) continue;
        const QString label = e.widget->label();
        const QJsonObject l = lanes.value(label + '#' + QString::number(seen[label]++));
        std::vector<ControlPoint> pts;
        for (const QJsonValue& p : l["points"].toArray()) {
            const QJsonArray a = p.toArray();
            pts.push_back({float(a.at(0).toDouble()), float(a.at(1).toDouble())});
        }
        e.widget->set_points(std::move(pts));
        if (e.auto_cb) e.auto_cb->setChecked(l["auto"].toBool(false));
    }
    for (const ColorAutoEntry& e : color_auto_entries_) {
        if (e.is_ptl) continue;
        const QString label = e.lane->label();
        const QJsonObject l =
            colour_lanes.value(label + '#' + QString::number(seen["colour " + label]++));
        std::vector<ColorKeyframe> keys;
        for (const QJsonValue& k : l["keys"].toArray()) {
            const QJsonArray a = k.toArray();
            keys.push_back({float(a.at(0).toDouble()), QColor(a.at(1).toString())});
        }
        e.lane->set_keyframes(std::move(keys));
        if (e.auto_cb) e.auto_cb->setChecked(l["auto"].toBool(false));
    }

    if (particle_budget_combo_)
        particle_budget_combo_->setCurrentIndex(
            std::clamp(o["max_particles"].toInt(0), 0, particle_budget_combo_->count() - 1));
    if (fov_slider_) fov_slider_->setValue(o["fov"].toInt(45));
    if (frustum_slider_) frustum_slider_->setValue(o["frustum_depth"].toInt(50));
}

} // namespace kaos::reactor
