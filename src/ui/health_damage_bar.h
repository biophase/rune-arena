#pragma once

#include <algorithm>

class HealthDamageBar {
public:
    // Share hit detection with the sprite flash, including on network snapshots.
    bool Observe(int hp, float now) {
        const bool damaged = hp < last_hp_;
        if (damaged) {
            start_hp_ = Edge(now);
            hit_hp_ = hp;
            hit_time_ = now;
        }
        last_hp_ = hp;
        return damaged;
    }

    float Edge(float now) const {
        constexpr float hold = 0.10f;
        constexpr float drain = 0.55f;
        const float t = std::clamp((now - hit_time_ - hold) / drain, 0.0f, 1.0f);
        // Healing covers the white segment without restarting its timer.
        return std::max(static_cast<float>(last_hp_), start_hp_ + (hit_hp_ - start_hp_) * t * t);
    }

private:
    int last_hp_ = -1;
    float start_hp_ = 0;
    float hit_hp_ = 0;
    float hit_time_ = 0;
};
