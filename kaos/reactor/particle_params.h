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

// Starting settings for each mode (index into kParticleModeNames), chosen so that a
// newly added effect shows its shape from the default 3D camera within a few seconds.
inline ParticleParams default_particle_params(int mode) {
    ParticleParams p;
    p.enabled = true;
    p.mode    = mode;
    auto sizes = [&p](float lo, float hi) { p.size_min = lo; p.size_max = hi; };
    auto lives = [&p](float lo, float hi) { p.lifetime_min = lo; p.lifetime_max = hi; };
    auto speeds = [&p](float lo, float hi) { p.speed_min = lo; p.speed_max = hi; };
    // The strange attractors: long-lived, small streaks, so that the particles have
    // time to settle onto the attractor.
    auto attractor = [&](float field, float scale) {
        p.spawn_rate = 3000.f; lives(10.f, 20.f); sizes(0.004f, 0.01f);
        p.stretch = 1.f; p.field_strength = field; p.lorenz_scale = scale;
    };
    switch (mode) {
    case 0:   // Dust
        p.spawn_rate = 1500.f; sizes(0.005f, 0.02f); p.spread = 0.6f; lives(3.f, 6.f);
        p.pos_y = -0.8f; break;
    case 1: attractor(1.5f, 0.04f); break;    // Lorenz
    case 2:   // Plasma
        lives(6.f, 10.f); sizes(0.008f, 0.02f); p.field_strength = 2.f; p.stretch = 1.f; break;
    case 3:   // Gravity Wells
        p.spawn_rate = 3000.f; sizes(0.005f, 0.015f); lives(4.f, 8.f);
        p.field_strength = 1.5f; p.stretch = 1.5f; break;
    case 4: attractor(10.f, 0.02f); break;    // Rössler
    case 5: attractor(5.f, 0.04f); break;     // Aizawa
    case 6: attractor(4.f, 0.04f); break;     // Thomas
    case 7: attractor(12.f, 0.02f); break;    // Halvorsen
    case 8: attractor(4.f, 0.04f); break;     // Dadras
    case 9: sizes(0.006f, 0.02f); break;      // Chen-Lee
    case 10:  // Wave Surface
        p.spawn_rate = 8000.f; lives(4.f, 8.f); sizes(0.02f, 0.05f); p.pos_y = -0.5f; break;
    case 11:  // Magnetic Dipole
        p.spawn_rate = 3000.f; sizes(0.006f, 0.014f); lives(5.f, 10.f);
        p.stretch = 2.f; p.field_strength = 2.f; break;
    case 12:  // Nebula
        p.spawn_rate = 4000.f; sizes(0.01f, 0.04f); lives(6.f, 12.f); p.noise_freq = 2.f; break;
    case 13:  // Cloud/Fog
        p.spawn_rate = 3000.f; sizes(0.03f, 0.08f); p.noise_freq = 2.f; break;
    case 14:  // Fire
        p.spawn_rate = 3000.f; sizes(0.01f, 0.04f); speeds(0.5f, 1.5f); lives(0.8f, 1.6f);
        p.spread = 0.3f; p.pos_y = -0.8f; break;
    case 15:  // Smoke
        p.spawn_rate = 3000.f; lives(3.f, 6.f); sizes(0.04f, 0.1f); p.pos_y = -0.8f; break;
    case 16:  // Rain
        p.spawn_rate = 4000.f; speeds(3.f, 5.f); lives(2.f, 3.f); sizes(0.004f, 0.008f);
        p.stretch = 3.f; p.pos_y = -1.5f; break;
    case 17:  // Snow
        p.spawn_rate = 2000.f; speeds(4.f, 6.f); lives(10.f, 15.f); sizes(0.008f, 0.02f);
        p.pos_y = -2.f; break;
    case 18:  // Lightning
        p.spawn_rate = 4000.f; sizes(0.004f, 0.01f); p.stretch = 2.f; p.pos_y = 1.f; break;
    case 20:  // Wormhole
    case 21:  // Black Hole
        p.spawn_rate = 4000.f; sizes(0.005f, 0.015f); p.stretch = 1.f; break;
    case 23:  // Galaxy
        p.spawn_rate = 4000.f; sizes(0.005f, 0.015f); break;
    case 24:  // Aurora
        sizes(0.03f, 0.06f); p.stretch = 4.f; break;
    case 27:  // Liquid: a fixed tank, moved back so that the whole of it is in view
        p.pos_y = -0.6f; p.pos_z = -4.f; break;
    case kParticleModeBranches: {
        p.spawn_rate = 2500.f; speeds(1.f, 1.f); p.lifetime_max = 12.f;
        sizes(0.002f, 0.007f); p.spread = 3.14f; p.lorenz_scale = 0.05f; p.audio_react = 0.8f;
        const float a[4]{1.f, 1.f, 1.f, 0.45f}, b[4]{0.7f, 0.82f, 1.f, 0.45f};
        for (int i = 0; i < 4; ++i) { p.color_a[i] = a[i]; p.color_b[i] = b[i]; }
        break;
    }
    default: break;   // Plasma Arc, Ice Plumes, Electron, Solar Plasma
    }
    return p;
}

} // namespace kaos::reactor
