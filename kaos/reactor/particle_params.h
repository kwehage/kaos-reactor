#pragma once

namespace kaos::reactor {

struct ParticleParams {
    bool  enabled{false};
    int   mode{0};              // 0 = dust, 1 = lorenz, 2 = plasma
    float spawn_rate{1000.f};   // particles / second
    float speed_min{0.3f};
    float speed_max{1.5f};
    float lifetime_min{2.0f};
    float lifetime_max{5.0f};
    float size_min{0.02f};
    float size_max{0.06f};
    float spread{1.0f};         // cone half-angle in radians
    float field_strength{1.0f};
    float lorenz_scale{0.04f};  // world-space scale of Lorenz attractor
    float noise_freq{1.0f};     // plasma field frequency / gravity-well orbit radius
    float audio_react{0.5f};    // how strongly audio drives field + spawn
    float stretch{0.0f};        // velocity-stretch multiplier (0 = circular billboard)
    float color_a[4]{0.3f, 0.6f, 1.0f, 1.0f};
    float color_b[4]{1.0f, 0.3f, 0.8f, 1.0f};
    // World-space transform for the emitter.
    // pitch=90 matches the pre-refactor default (emitter fires upward).
    float pos_x{0.f}, pos_y{0.f}, pos_z{0.f};
    float pitch{90.f}, yaw{0.f}, roll{0.f};   // degrees
};

} // namespace kaos::reactor
