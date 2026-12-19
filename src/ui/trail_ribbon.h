#pragma once

#include <algorithm>
#include <cstddef>
#include <vector>

#include <raymath.h>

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
