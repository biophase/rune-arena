#pragma once

#include <cstddef>
#include <vector>
#include <raylib.h>

// Only the cast is replicated. Clients derive the pillars from its ID.
struct HealingFieldCast {
    int id = -1;
    int team = 0;
    Vector2 center{};
    bool descending = false;
    float start_seconds = 0;
};

struct HealingPillar {
    Vector2 base;
    float height_scale;
    float frequency;
    float phase;
    float animation_offset;
    float end_age;
};

struct HealingField {
    static constexpr float kTotalHeal = 20.0f;
    static constexpr float kDuration = 6.0f;
    static constexpr float kPillarCycle = 13.0f / 10.0f;
    static constexpr float kVisualDuration = kDuration + kPillarCycle;
    HealingFieldCast cast;
    std::vector<int> recipients;
    std::vector<HealingPillar> pillars;

    int caster_id = -1;  // Host-only attribution.
    static HealingField Between(Vector2 a, Vector2 b);
    bool CanHeal(int player_id, int team, float now) const;
    bool Contains(Vector2 position, float tile) const;
    void GeneratePillars(float tile);
    bool UsesTeamColor(std::size_t index, float age) const;
    void DrawGlow(float tile, float age) const;
};
