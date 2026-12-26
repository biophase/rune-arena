#pragma once

#include <algorithm>
#include <cmath>
#include <raylib.h>
#include <rlgl.h>

namespace spell_glow {
struct Pulse {
    float intensity;
    float alpha;
};

// Two seconds per pulse, with a short fade at either end of the spell.
inline Pulse Sample(float age, float duration) {
    const float fade = std::clamp(std::min(age, duration - age) / 0.3f, 0.0f, 1.0f);
    const float intensity = 0.5f + 0.5f * std::sin(PI * age);
    return {intensity, fade * (19.0f + 44.0f * intensity)};
}

inline void Begin() {
    // Add light without changing the world render target's alpha.
    rlSetBlendFactorsSeparate(RL_SRC_ALPHA, RL_ONE, RL_ZERO, RL_ONE, RL_FUNC_ADD, RL_FUNC_ADD);
    BeginBlendMode(BLEND_CUSTOM_SEPARATE);
}
}  // namespace spell_glow
