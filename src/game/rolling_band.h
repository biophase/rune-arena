#pragma once

#include <raylib.h>

#include "game/game_types.h"

// A single straight, walkable strip. Clients animate the stones and sparks
// from this cast, including when they join a game after it has unfolded.
struct RollingBand {
    static constexpr int kMaxTiles = 6;
    static constexpr float kDuration = 45.0f;
    static constexpr float kRetract = 0.36f;
    static constexpr float kSpeedMultiplier = 3.25f;
    static constexpr float kRise = 0.09f;
    static constexpr float kSecondsPerTile = 0.08f;

    int id = -1;
    GridCoord start{};  // Arcane. Cell one is Earth.
    int team = 0;
    SpellDirection direction = SpellDirection::Right;
    int tiles = kMaxTiles;
    float start_seconds = 0;

    bool Valid() const;
    GridCoord Cell(int index) const;
    Vector2 Axis() const;
    float ImpactAge() const { return kRise + tiles * kSecondsPerTile; }
    float UnrolledTiles(float age) const;
    bool Contains(Vector2 feet, float tile, float now) const;
};
