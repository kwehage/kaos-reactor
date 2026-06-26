#include "kaos/reactor/camera_controller.h"

#include <algorithm>
#include <cmath>

namespace kaos::reactor {

static constexpr float kPi = 3.14159265358979f;

void CameraController::mouse_press(QPoint pos) {
    dragging_ = true;
    last_pos_ = pos;
}

void CameraController::mouse_move(QPoint pos, Camera3D& camera) {
    if (!dragging_) return;
    QPoint delta = pos - last_pos_;
    last_pos_ = pos;

    camera.azimuth   -= float(delta.x()) * 0.005f;
    camera.elevation += float(delta.y()) * 0.005f;
    camera.elevation  = std::clamp(camera.elevation, -kPi * 0.49f, kPi * 0.49f);
}

void CameraController::mouse_release() {
    dragging_ = false;
}

void CameraController::wheel(float steps, Camera3D& camera) {
    camera.distance *= std::pow(0.88f, steps);
    camera.distance  = std::clamp(camera.distance, dist_min_, dist_max_);
}

void CameraController::set_distance_limits(float min, float max) {
    dist_min_ = min;
    dist_max_ = max;
}

} // namespace kaos::reactor
