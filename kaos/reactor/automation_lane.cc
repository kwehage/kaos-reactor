#include "kaos/reactor/automation_lane.h"

#include <algorithm>
#include <cmath>

namespace kaos::reactor {

static float catmull_rom(float p0, float p1, float p2, float p3, float t) {
    return 0.5f * ((2.f * p1)
        + (-p0 + p2) * t
        + (2.f * p0 - 5.f * p1 + 4.f * p2 - p3) * (t * t)
        + (-p0 + 3.f * p1 - 3.f * p2 + p3) * (t * t * t));
}

float AutomationLane::evaluate(float t) const {
    if (points_.empty()) return 0.f;
    if (points_.size() == 1) return points_[0].v;

    t = std::clamp(t, 0.f, 1.f);

    if (t <= points_.front().t) return points_.front().v;
    if (t >= points_.back().t)  return points_.back().v;

    int i = 1;
    while (i < (int)points_.size() && points_[i].t < t) ++i;

    const float t0      = points_[i - 1].t;
    const float t1      = points_[i].t;
    const float local_t = (t - t0) / (t1 - t0);

    const float p0 = (i >= 2)                        ? points_[i - 2].v : points_[i - 1].v;
    const float p1 = points_[i - 1].v;
    const float p2 = points_[i].v;
    const float p3 = (i + 1 < (int)points_.size()) ? points_[i + 1].v : points_[i].v;

    return std::clamp(catmull_rom(p0, p1, p2, p3, local_t), 0.f, 1.f);
}

void AutomationLane::add_point(float t, float v) {
    t = std::clamp(t, 0.f, 1.f);
    v = std::clamp(v, 0.f, 1.f);
    ControlPoint cp{t, v};
    auto it = std::lower_bound(points_.begin(), points_.end(), cp,
        [](const ControlPoint& a, const ControlPoint& b) { return a.t < b.t; });
    points_.insert(it, cp);
}

void AutomationLane::remove_point(int idx) {
    if (idx >= 0 && idx < (int)points_.size())
        points_.erase(points_.begin() + idx);
}

int AutomationLane::move_point(int idx, float t, float v) {
    if (idx < 0 || idx >= (int)points_.size()) return -1;
    points_.erase(points_.begin() + idx);
    t = std::clamp(t, 0.f, 1.f);
    v = std::clamp(v, 0.f, 1.f);
    ControlPoint cp{t, v};
    auto it = std::lower_bound(points_.begin(), points_.end(), cp,
        [](const ControlPoint& a, const ControlPoint& b) { return a.t < b.t; });
    auto inserted = points_.insert(it, cp);
    return static_cast<int>(inserted - points_.begin());
}

void AutomationLane::set_points(std::vector<ControlPoint> pts) {
    std::sort(pts.begin(), pts.end(),
        [](const ControlPoint& a, const ControlPoint& b) { return a.t < b.t; });
    points_ = std::move(pts);
}

} // namespace kaos::reactor
