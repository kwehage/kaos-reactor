#pragma once

namespace kaos::reactor {

struct SkyParams {
    float sun_elevation{45.f};   // degrees above horizon [0–90]
    float sun_azimuth{180.f};    // degrees clockwise from north [0–360]
    float turbidity{3.f};        // atmosphere haze [1=clear, 10=very hazy]
    float sun_intensity{8.f};
    float exposure{1.f};
    float sun_disk_degrees{0.5f}; // angular radius of sun disc
    float zenith_r{0.05f}, zenith_g{0.12f}, zenith_b{0.80f};
    float horizon_r{0.90f}, horizon_g{0.70f}, horizon_b{0.50f};
    // Audio automation [0=off, >0 scaled against the 3D Clouds input]
    float turbidity_auto{0.f};
    float sun_elevation_auto{0.f};
    float exposure_auto{0.f};
};

struct CloudParams {
    bool  enabled{false};
    float coverage{0.5f};       // cloud coverage [0=clear, 1=overcast]
    float density{1.5f};        // volume density multiplier
    float absorption{1.0f};     // extinction = scattering + absorption
    float anisotropy_g{0.70f};  // Henyey-Greenstein forward-scatter bias
    float base_altitude{600.f}; // world-space Y of cloud base
    float top_altitude{1200.f}; // world-space Y of cloud top
    float scale{0.0008f};       // world→noise space scale (smaller = larger clouds)
    float wind_x{0.02f};        // horizontal wind drift (noise offset per second)
    float wind_y{0.0f};
    float cloud_color_r{1.00f}, cloud_color_g{0.97f}, cloud_color_b{0.85f};
    // Audio automation
    float coverage_auto{0.f};
    float density_auto{0.f};
};

struct FloorParams {
    bool  enabled{false};
    float y_pos{0.f};          // world-space Y of the floor plane
    float tile_scale{0.5f};    // grid lines per world unit
    float roughness{0.70f};
    float metallic{0.00f};
    float albedo_r{0.55f}, albedo_g{0.55f}, albedo_b{0.55f};
    // Audio automation
    float roughness_auto{0.f};
};

struct EnvironmentParams {
    bool        active{false};
    SkyParams   sky{};
    CloudParams clouds{};
    FloorParams floor{};
};

} // namespace kaos::reactor
