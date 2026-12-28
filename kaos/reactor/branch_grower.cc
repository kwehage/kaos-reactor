#include "kaos/reactor/branch_grower.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace kaos::reactor {

namespace {
constexpr float kSpeed     = 0.34f;   // radii per second at growth 1, full music
constexpr int   kMaxDepth  = 9;
constexpr float kExtent    = 1.3f;    // half size of the crowding grid
constexpr float kNodeGap   = 0.02f;   // seconds between remembered nodes
} // namespace

void BranchGrower::reset() { *this = BranchGrower(); }

float BranchGrower::uniform() { return float(rng_()) * (1.f / 4294967296.f); }

QVector3D BranchGrower::random_dir() {
    const float z = uniform() * 2.f - 1.f;
    const float a = uniform() * 2.f * std::numbers::pi_v<float>;
    const float r = std::sqrt(std::max(0.f, 1.f - z * z));
    return {r * std::cos(a), r * std::sin(a), z};
}

QVector3D BranchGrower::cone(const QVector3D& axis, float half_angle) {
    const float c = 1.f - uniform() * (1.f - std::cos(std::min(half_angle, 3.1416f)));
    const float s = std::sqrt(std::max(0.f, 1.f - c * c));
    QVector3D side = QVector3D::crossProduct(axis, random_dir());
    if (side.lengthSquared() < 1e-6f) side = QVector3D::crossProduct(axis, {0.3f, 0.5f, 0.8f});
    return axis * c + side.normalized() * s;
}

float& BranchGrower::crowd(const QVector3D& p) {
    auto cell = [](float v) {
        return std::clamp(int((v / kExtent * 0.5f + 0.5f) * kGrid), 0, kGrid - 1);
    };
    return crowd_[size_t((cell(p.z()) * kGrid + cell(p.y())) * kGrid + cell(p.x()))];
}

void BranchGrower::add_segment(const QVector3D& a, const QVector3D& b, int generation,
                               bool thread) {
    if (segments_.size() >= size_t(kMaxSegments)) return;
    Segment s{};
    for (int i = 0; i < 3; ++i) { s.from[i] = a[i]; s.to[i] = b[i]; }
    s.radius = thread ? 0.0008f : 0.016f * std::pow(0.74f, float(generation));
    s.tone   = std::min(1.f, float(generation) / 6.f);
    s.thread = thread ? 1.f : 0.f;
    segments_.push_back(s);
}

void BranchGrower::sprout(const Params& p, bool from_root) {
    if (tips_.size() >= size_t(kMaxTips)) return;
    Tip t{};
    if (from_root || nodes_.empty()) {
        t.dir = cone(p.direction, p.spread);
    } else {
        const Node& n = nodes_[size_t(uniform() * float(nodes_.size()))];
        t.pos        = n.pos;
        t.dir        = cone(n.dir, 1.3f);
        t.generation = std::min(n.generation + 1, kMaxDepth);
    }
    t.energy      = (0.7f + uniform() * 0.8f) * std::pow(0.82f, float(t.generation));
    t.until_split = 0.10f + uniform() * 0.25f;
    tips_.push_back(t);
}

void BranchGrower::split(size_t i) {
    if (tips_.size() >= size_t(kMaxTips) || tips_[i].generation >= kMaxDepth) return;
    Tip& t = tips_[i];
    Tip  child = t;
    child.dir         = cone(t.dir, 1.0f);
    child.drift       = {};
    child.generation  = t.generation + 1;
    child.energy      = t.energy * (0.45f + 0.5f * uniform());
    child.until_split = 0.12f + uniform() * 0.25f;
    t.dir = (t.dir * 1.6f - child.dir * 0.4f).normalized();   // the fork pushes both apart
    if (uniform() < 0.35f) t.generation++;
    tips_.push_back(child);
}

void BranchGrower::step(float dt, const Params& p, const Music& m) {
    segments_.clear();
    if (crowd_.empty()) {
        crowd_.assign(size_t(kGrid * kGrid * kGrid), 0.f);
        for (int i = 0; i < 6; ++i) sprout(p, true);
    }
    if (dt <= 0.f) return;
    time_ += dt;

    // Quiet recordings should grow as well as loud ones, so levels are relative to the
    // loudest passage of the last half minute.
    const float loud = std::max(m.loudness, m.swell);
    loudest_ = std::max({loud, 0.15f, loudest_ * std::exp(-dt / 30.f)});
    const float ease = 1.f - std::exp(-dt * 9.f);
    level_  += (loud / loudest_ - level_) * ease;
    shimmer_ += (std::min(m.shimmer / loudest_, 1.f) - shimmer_) * ease;
    const bool hit = m.pulse > last_pulse_ + 0.15f;
    last_pulse_ = m.pulse;
    surge_ = std::max(surge_ * std::exp(-dt * 5.f), hit ? m.pulse : 0.f);

    const float react = std::clamp(p.react, 0.f, 1.f);
    const float steady = 1.f - react;
    const float speed  = kSpeed * p.growth *
        (0.03f + 0.5f * steady + react * (1.1f * level_ * level_ + 1.6f * surge_));
    // Splits per radius grown, relative to a normal tip's spacing.
    const float bushy = p.branching *
        (0.35f * steady + react * (0.15f + 0.9f * shimmer_ + 0.4f * level_ + 2.5f * surge_));

    const float forget = std::exp(-dt / std::max(p.history, 0.1f));
    for (float& c : crowd_) c *= forget;
    while (!nodes_.empty() && time_ - nodes_.front().born > p.history * 0.7) nodes_.pop_front();

    // Keep something growing, and let hits push out new shoots from old wood.
    const int wanted = 3 + int(9.f * level_ * react + 4.f * steady);
    for (int i = int(tips_.size()); i < wanted; ++i) sprout(p, uniform() < 0.35f);
    if (hit) {
        const int shoots = int(std::round(p.branching * react * m.pulse * 3.f));
        for (int i = 0; i < shoots; ++i) sprout(p, uniform() < 0.25f);
        const float chance = std::min(0.5f, 0.12f * p.branching * react * m.pulse);
        for (size_t i = 0, n = tips_.size(); i < n; ++i)
            if (uniform() < chance) split(i);
    }

    node_gap_ += dt;
    const bool remember = node_gap_ >= kNodeGap;
    if (remember) node_gap_ = 0.f;

    const float cell = 2.f * kExtent / kGrid;
    for (size_t i = 0; i < tips_.size(); ++i) {
        Tip& t = tips_[i];
        const float ds = speed * dt * std::pow(0.93f, float(t.generation)) *
                         (0.75f + 0.5f * uniform());

        // A wandering bend that remembers itself for a while, so branches curve and
        // kink instead of jittering.
        const float keep = std::exp(-ds / 0.07f);
        t.drift = t.drift * keep + random_dir() * std::sqrt(std::max(0.f, 1.f - keep * keep));
        QVector3D away;
        for (int k = 0; k < 3; ++k) {
            QVector3D e;
            e[k] = cell;
            away[k] = crowd(t.pos + t.dir * cell - e) - crowd(t.pos + t.dir * cell + e);
        }
        if (away.lengthSquared() > 1.f) away.normalize();
        const float r = t.pos.length();
        QVector3D steer = t.drift * 6.f + away * 9.f;
        if (r > 1e-4f) steer += t.pos / r * (r < 0.8f ? 2.0f : -14.f * (r - 0.8f));
        t.dir = (t.dir + steer * ds).normalized();

        const QVector3D next = t.pos + t.dir * ds;
        add_segment(t.pos, next, t.generation, false);
        crowd(next) += ds * 12.f;
        if (remember && ds > 0.f && uniform() < 0.25f)
            nodes_.push_back({next, t.dir, t.generation, time_});
        t.pos          = next;
        t.energy      -= ds;
        t.until_split -= ds * bushy;
        if (t.until_split <= 0.f) {
            t.until_split = 0.10f + uniform() * 0.25f;
            split(i);   // may reallocate tips_: t is not used after this
        }
    }
    std::erase_if(tips_, [](const Tip& t) { return t.energy <= 0.f; });

    // Fine threads strung between neighbouring branches, mostly by highs and hits.
    if (nodes_.size() > 20) {
        const float rate = (4.f * steady + react * (50.f * shimmer_ + 140.f * surge_)) * dt;
        int count = int(rate) + (uniform() < rate - std::floor(rate) ? 1 : 0);
        while (count-- > 0) {
            const Node& a = nodes_[size_t(uniform() * float(nodes_.size()))];
            const Node& b = nodes_[size_t(uniform() * float(nodes_.size()))];
            if ((a.pos - b.pos).length() < 0.75f)
                add_segment(a.pos, b.pos, std::max(a.generation, b.generation), true);
        }
    }
}

uint32_t BranchGrower::assign_points(float points_per_length, uint32_t capacity, float history) {
    while (!spawned_.empty() && time_ - spawned_.front().first > history) {
        alive_ -= spawned_.front().second;
        spawned_.pop_front();
    }
    auto weight = [](const Segment& s) {
        const QVector3D d(s.to[0] - s.from[0], s.to[1] - s.from[1], s.to[2] - s.from[2]);
        return d.length() * (s.thread > 0.5f ? 0.035f : 1.f);
    };
    float total = 0.f;
    for (const auto& s : segments_) total += weight(s);
    if (total <= 0.f) return 0;

    const float room = 1.f - float(alive_) / float(capacity);
    owed_points_ += total * points_per_length * std::clamp(room * 3.f, 0.f, 1.f);
    const uint32_t n = std::min(uint32_t(owed_points_), capacity / 8);
    owed_points_ = std::min(owed_points_ - float(n), 1.f);
    if (n == 0) return 0;

    float at = 0.f;
    for (auto& s : segments_) {
        s.first_point = at / total * float(n);
        at += weight(s);
    }
    spawned_.emplace_back(time_, n);
    alive_ += n;
    return n;
}

} // namespace kaos::reactor
