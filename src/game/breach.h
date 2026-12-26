#pragma once

#include <raylib.h>
#include <string>

#include "core/constants.h"
#include "game/game_types.h"

// The flight curve and art share one clock. Only the host chooses a contact
// and applies damage. Clients display one running total for each contact.
struct BreachCast {
    enum class Target { None, Player, Object, Wall };
    static constexpr float kFormation = 0.8f;
    static constexpr float kAcceleration = 0.20f;
    static constexpr float kTopSpeed = 1.25f * Constants::kProjectileSpeed;
    static constexpr float kRangeTiles = 16.0f;
    static constexpr float kNose = 14.0f;
    static constexpr float kRadius = 6.0f;
    static constexpr float kDrilling = 3.8f;
    static constexpr float kBreakup = 0.32f;

    int id = -1;
    GridCoord earth{};
    SpellDirection direction = SpellDirection::Right;
    float age = 0;
    float contact_age = -1;
    float end_age = -1;
    float stop_distance = 0;  // Tip distance from the Earth rune, in world pixels.
    Target target = Target::None;
    int target_id = -1;
    int damage = 0;

    Vector2 Axis() const;
    bool Valid() const;
    static float Speed(float flight_seconds);
    static float Travel(float flight_seconds);
    static float FlightTimeTo(float tip_distance);
    Vector2 Tip(Vector2 origin, float visual_age, float tile) const;
};

struct BreachDrill {
    static bool IsStructure(const std::string& prototype_id);
    static constexpr int kDamage = 75;
    static constexpr int kPulses = 20;  // Contact, then every 0.2 s through 3.8 s.

    BreachCast cast;
    int owner_player_id = -1;
    int owner_team = -1;
    int dealt = 0;  // Base damage before structure bonus and overkill.
};
