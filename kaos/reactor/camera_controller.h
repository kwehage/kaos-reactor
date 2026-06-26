#pragma once

#include "kaos/reactor/scene_3d.h"
#include <QPoint>
#include <QSize>

namespace kaos::reactor {

class CameraController {
public:
    void set_viewport_size(QSize s) { viewport_size_ = s; }
    void mouse_press(QPoint pos);
    void mouse_move(QPoint pos, Camera3D& camera);
    void mouse_release();
    void wheel(float steps, Camera3D& camera);
    void set_distance_limits(float min, float max);
    void mouse_press_right(QPoint pos);
    void mouse_move_right(QPoint pos, Camera3D& camera);
    void mouse_release_right();

private:
    bool   dragging_{false};
    QPoint last_pos_{};
    float  dist_min_{0.01f};
    float  dist_max_{50.f};
    bool   panning_{false};
    QPoint last_pan_pos_{};
    QSize  viewport_size_{800, 600};
};

} // namespace kaos::reactor
