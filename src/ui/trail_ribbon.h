#pragma once

#include <algorithm>
#include <cstddef>
#include <vector>

#include <raymath.h>

#include "core/constants.h"
#include "game/projectile.h"

// The atlas frames are seamless strips. Close the open end even on the first
// tick, when the two launch samples are the same age.
inline float FireBoltTrailHalfWidth(const ProjectileTrailSample& sample, std::size_t index) {
    if (index == 0) return 0.0f;
    return Constants::kFireBoltTrailHalfWidth *
           std::clamp(1.0f - sample.age_seconds / Constants::kFireBoltTrailLifetimeSeconds, 0.0f, 1.0f);
}

// Draw through the current projectile position without inserting a short-lived
// point into the fixed-distance history used to sample the next frame.
template <typename Sample>
class TrailRibbonView {
  public:
    explicit TrailRibbonView(const std::vector<Sample>& history) : history_(history) {}

    TrailRibbonView(const std::vector<Sample>& history, Vector2 head, float spacing)
        : history_(history), head_{head, 0.0f} {
        if (!history.empty() && spacing > 0.0f) {
            const float distance = Vector2Distance(history.back().world, head);
            if (distance > 0.001f) head_fraction_ = std::min(distance / spacing, 1.0f);
        }
    }

    std::size_t size() const { return history_.size() + (head_fraction_ > 0.0f ? 1 : 0); }
    const Sample& operator[](std::size_t i) const { return i < history_.size() ? history_[i] : head_; }
    float SegmentFraction(std::size_t end) const { return end < history_.size() ? 1.0f : head_fraction_; }

  private:
    const std::vector<Sample>& history_;
    Sample head_{};
    float head_fraction_ = 0.0f;
};
