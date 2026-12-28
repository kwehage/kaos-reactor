#pragma once

namespace kaos::reactor {

// How the music moves a Gaussian splat scene. All 0 (and opacity 1) draws it as captured.
struct SplatEffectParams {
    float scale_pulse{0.f};    // Gaussians swell with the Swell and Pulse inputs
    float opacity{1.f};        // overall opacity
    float opacity_react{0.f};  // quiet passages fade, loud ones fill in
    float breathing{0.f};      // the spectrum pushes shells of the scene outward, lows inside
    float scatter{0.f};        // Scatter hits throw the Gaussians apart; they drift back
    float color_shift{0.f};    // hue follows the Colour input, Pulse hits brighten
};

} // namespace kaos::reactor
