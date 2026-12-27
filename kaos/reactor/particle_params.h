#pragma once

#include "kaos/reactor/audio_pick.h"

namespace kaos::reactor {

struct ParticleParams {
    bool  enabled{false};
    int   mode{0};              // index into kParticleModeNames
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
    // Audio inputs (kAudioParticles in kAudioRoles): loudness, swell, pulse, shimmer.
    AudioPick audio[4]{{kSourceFull, kSignalLevel}, {kSourceLows, kSignalLevel},
                       {kSourceFull, kSignalHit}, {kSourceHighs, kSignalLevel}};
    float stretch{0.0f};        // velocity-stretch multiplier (0 = circular billboard)
    float color_a[4]{0.3f, 0.6f, 1.0f, 1.0f};
    float color_b[4]{1.0f, 0.3f, 0.8f, 1.0f};
    // World-space transform for the emitter.
    // pitch=90 matches the pre-refactor default (emitter fires upward).
    float pos_x{0.f}, pos_y{0.f}, pos_z{0.f};
    float pitch{90.f}, yaw{0.f}, roll{0.f};   // degrees
};

// Grown by BranchGrower. It reuses the shared fields: speed_max = growth, speed_min =
// branching, lifetime_max = history, spawn_rate = density, lorenz_scale = tree size,
// field_strength / noise_freq = how far and how finely points are displaced.
inline constexpr int kParticleModeBranches = 28;

inline ParticleParams default_particle_params(int mode) {
    ParticleParams p;
    p.enabled = true;
    p.mode    = mode;
    if (mode == kParticleModeBranches) {
        p.spawn_rate   = 2500.f;
        p.speed_min    = 1.f;
        p.speed_max    = 1.f;
        p.lifetime_max = 12.f;
        p.size_min     = 0.002f;
        p.size_max     = 0.007f;
        p.spread       = 3.14f;
        p.lorenz_scale = 0.05f;
        p.audio_react  = 0.8f;
        const float a[4]{1.f, 1.f, 1.f, 0.45f}, b[4]{0.7f, 0.82f, 1.f, 0.45f};
        for (int i = 0; i < 4; ++i) { p.color_a[i] = a[i]; p.color_b[i] = b[i]; }
    }
    return p;
}

} // namespace kaos::reactor
