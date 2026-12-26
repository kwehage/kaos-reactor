#pragma once

namespace kaos::reactor {

// Discrete settings of the stained-glass stage. Everything automatable lives in
// EffectParams (glass_* fields).
struct StainedGlassSetup {
    bool  enabled{false};
    int   light_type{1};             // 0 directional, 1 spot
    int   detail{1};                 // 0 low, 1 medium, 2 high smoke resolution
    float light_color[3]{1.f, 0.93f, 0.80f};
    float smoke_color[3]{0.90f, 0.93f, 1.f};
};

} // namespace kaos::reactor
