#pragma once

#include <QVector3D>

#include <array>
#include <cstdint>
#include <deque>
#include <random>
#include <vector>

namespace kaos::reactor {

// Grows branches the way roots do: each tip feels its way forward, avoids space that is
// already taken, splits, and dies when it runs out of energy. Nothing is planned ahead;
// the music sets how fast tips advance and how often they split.
// Works in units of the tree's radius, relative to its root.
class BranchGrower {
public:
    static constexpr int kMaxTips     = 420;
    static constexpr int kMaxSegments = 2048;

    struct Params {
        float     growth{1.f};
        float     branching{1.f};
        float     history{10.f};   // seconds a branch stays before it fades
        float     react{0.8f};     // 0 grows evenly, 1 only the music makes it grow
        QVector3D direction{0.f, 1.f, 0.f};
        float     spread{3.14f};   // half-angle of the first shoots around `direction`
    };
    struct Music { float loudness{0.f}, swell{0.f}, shimmer{0.f}, pulse{0.f}; };   // levels, a hit envelope

    // What one tip covered this frame. Mirrors Segment in branches.comp.
    struct Segment {
        float from[3];
        float radius;
        float to[3];
        float tone;          // 0 trunk -> 1 outermost twig
        float first_point;   // set by assign_points()
        float thread;        // 1 = short-lived straight thread between two branches
        float pad[2];
    };
    static_assert(sizeof(Segment) == 48);

    void reset();
    void step(float dt, const Params& p, const Music& m);
    // Shares out points by length and returns how many are needed. At most `capacity`
    // are alive at once: near the limit branches get thinner instead of losing history.
    uint32_t assign_points(float points_per_length, uint32_t capacity, float history);

    const std::vector<Segment>& segments() const { return segments_; }
    int   tip_count() const { return int(tips_.size()); }
    float surge() const { return surge_; }
    float level() const { return level_; }

private:
    struct Tip {
        QVector3D pos, dir, drift;
        float     energy;       // length left to grow
        float     until_split;
        int       generation;
    };
    struct Node { QVector3D pos, dir; int generation; double born; };

    static constexpr int kGrid = 32;

    float     uniform();
    QVector3D random_dir();
    QVector3D cone(const QVector3D& axis, float half_angle);
    float&    crowd(const QVector3D& p);
    void      sprout(const Params& p, bool from_root);
    void      split(size_t tip);
    void      add_segment(const QVector3D& a, const QVector3D& b, int generation, bool thread);

    std::mt19937         rng_{7};
    std::vector<Tip>     tips_;
    std::deque<Node>     nodes_;
    std::vector<Segment> segments_;
    std::vector<float>   crowd_;
    double               time_{0.0};
    float                level_{0.f}, shimmer_{0.f}, surge_{0.f}, loudest_{0.2f};
    float                last_pulse_{0.f}, node_gap_{0.f}, owed_points_{0.f};
    std::deque<std::pair<double, uint32_t>> spawned_;
    uint32_t             alive_{0};
};

} // namespace kaos::reactor
