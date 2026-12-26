#pragma once

#include <vector>

namespace kaos::reactor {

struct ControlPoint {
    float t{0.f};
    float v{0.f};
};

class AutomationLane {
public:
    float evaluate(float t) const;

    void add_point(float t, float v);
    void remove_point(int idx);
    int  move_point(int idx, float t, float v);  // returns new index

    void set_points(std::vector<ControlPoint> pts);

    const std::vector<ControlPoint>& points() const { return points_; }
    bool empty() const { return points_.empty(); }

private:
    std::vector<ControlPoint> points_;
};

} // namespace kaos::reactor
