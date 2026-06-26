#pragma once

namespace kaos::reactor {

struct Effect3DParams {
    float beat_pulse_amount{0.f};
    float rms_scale{0.f};
    float shake_amount{0.f};
    float disp_scale{0.f};
    float emissive_intensity{0.f};
    float treble_roughness{0.f};
    float fill_light_intensity{0.f};
};

} // namespace kaos::reactor
