#pragma once

#include <raylib.h>

#include "game/game_types.h"

// The host sweeps each flight. The same record stays around briefly after
// impact so even a point-blank shot can color the wave and pop on clients.
struct StaffOrb {
    enum class Impact { Flying, Pop, RestoreMana, Shock, Heal, Blink, IgniteObject };

    static constexpr float kManaCost = 1.f;
    static constexpr float kArcaneManaCost = 5.f;
    static constexpr float kSpeed = 320.f;
    static constexpr float kRangeTiles = 8.f;
    static constexpr float kArcaneRangeTiles = 4.f;
    static constexpr float kRadius = 6.f;
    static constexpr int kFireDamage = 8;
    static constexpr int kManaRestore = 6;
    static constexpr int kManaDrain = 5;
    static constexpr int kHeal = 10;
    static constexpr int kBurnSource = -2;  // Shared across staff users. Spirit IDs are positive.
    static constexpr float kWaveSeconds = .54f;
    static constexpr float kAfterglow = .4f;

    int id = -1;
    int owner_player_id = -1;
    int team = 0;
    RuneType element = RuneType::None;
    Vector2 origin{};
    Vector2 direction{};
    float age = 0;
    Impact impact = Impact::Flying;
    float impact_age = -1;
    int target_id = -1;
    Vector2 departure{}, landing{};  // Only for a successful blink.
    int owner_deaths = 0;           // Host only. A blink cannot carry over to another life.

    static bool IsElement(RuneType rune);
    static constexpr float ManaCost(RuneType rune) {
        return rune == RuneType::Arcane ? kArcaneManaCost : kManaCost;
    }
    constexpr float MaxFlightSeconds(float tile_size) const {
        return tile_size * (element == RuneType::Arcane ? kArcaneRangeTiles : kRangeTiles) / kSpeed;
    }
    bool Valid() const;
    Vector2 Position(float seconds) const;
};
