#pragma once

namespace kaos::reactor {

struct Effect3DParams {
    float beat_pulse_amount{0.5f};
    float rms_scale{0.3f};
    float shake_amount{0.15f};
    float disp_scale{0.04f};
    float emissive_intensity{0.6f};
    float treble_roughness{0.4f};
    float fill_light_intensity{0.6f};
};

} // namespace kaos::reactor
