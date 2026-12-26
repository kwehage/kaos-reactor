#include "kaos/reactor/camera_controller.h"

#include <algorithm>
#include <cmath>

namespace kaos::reactor {

// Projects a screen pixel to a point on the arcball unit sphere.
// Screen centre = sphere centre; Y is flipped (screen Y-down → sphere Y-up).
static QVector3D arcball_project(QPoint p, QSize vp) {
    float r  = float(std::min(vp.width(), vp.height())) * 0.5f;
    float x  = (float(p.x()) - float(vp.width())  * 0.5f) / r;
    float y  = -(float(p.y()) - float(vp.height()) * 0.5f) / r;
    float r2 = x * x + y * y;
    if (r2 <= 1.f)
        return {x, y, std::sqrt(1.f - r2)};
    float s = 1.f / std::sqrt(r2);
    return {x * s, y * s, 0.f};
}

void CameraController::mouse_press(QPoint pos) {
    dragging_ = true;
    last_pos_ = pos;
}

void CameraController::mouse_move(QPoint pos, Camera3D& camera) {
    if (!dragging_) return;
    QVector3D v1 = arcball_project(last_pos_, viewport_size_);
    QVector3D v2 = arcball_project(pos,       viewport_size_);
    last_pos_ = pos;
    if ((v2 - v1).lengthSquared() < 1e-10f) return;
    // Convert screen-space arcball vectors to world space so the rotation
    // axes are always world-aligned regardless of current camera orientation.
    QVector3D v1w = camera.orientation.rotatedVector(v1);
    QVector3D v2w = camera.orientation.rotatedVector(v2);
    QQuaternion q = QQuaternion::rotationTo(v1w, v2w);
    camera.orientation = (q.conjugated() * camera.orientation).normalized();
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

void CameraController::mouse_press_right(QPoint pos) {
    panning_      = true;
    last_pan_pos_ = pos;
}

void CameraController::mouse_move_right(QPoint pos, Camera3D& camera) {
    if (!panning_) return;
    QPoint delta  = pos - last_pan_pos_;
    last_pan_pos_ = pos;
    // Derive right/up directly from orientation so pan axes are always
    // screen-aligned regardless of how the camera has been orbited.
    QVector3D right = camera.orientation.rotatedVector({1.f, 0.f, 0.f});
    QVector3D up    = camera.orientation.rotatedVector({0.f, 1.f, 0.f});
    float scale = camera.distance * 0.002f;
    camera.target -= right * float(delta.x()) * scale;
    camera.target += up   * float(delta.y()) * scale;
}

void CameraController::mouse_release_right() {
    panning_ = false;
}

} // namespace kaos::reactor
