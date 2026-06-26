#pragma once

#include "kaos/reactor/scene_3d.h"
#include <QPoint>

namespace kaos::reactor {

class CameraController {
public:
    void mouse_press(QPoint pos);
    void mouse_move(QPoint pos, Camera3D& camera);
    void mouse_release();
    void wheel(float steps, Camera3D& camera);
    void set_distance_limits(float min, float max);

private:
    bool   dragging_{false};
    QPoint last_pos_{};
    float  dist_min_{0.01f};
    float  dist_max_{50.f};
};

} // namespace kaos::reactor
