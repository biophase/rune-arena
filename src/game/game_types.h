#pragma once

#include <array>

enum class GrassSpecies : unsigned char { None, Broadleaf, Fineblade };

enum class FacingDirection {
    Left,
    TopLeft,
    Right,
    TopRight,
    Top,
    BottomRight,
    Bottom,
    BottomLeft,
};

enum class PlayerActionState {
    Idle,
    Walking,
    Slashing,
    RunePlacing,
};

enum class MasteryAction {
    None = 0,
    ReelIn = 1,
    SwordDash = 2,
    HeavyStrike = 3,
    WideSwing = 4,
};

struct StatUpgrades {
    bool health = false;
    bool mana = false;

    int Points() const { return int(health) + int(mana); }
    bool operator==(const StatUpgrades& other) const { return health == other.health && mana == other.mana; }
};

enum class RuneType {
    Fire = 0,
    Water = 1,
    Catalyst = 2,
    Earth = 3,
    FireStormDummy = 4,
    Arcane = 5,
    None = -1,
};

// Keep existing wire IDs and cooldown slots stable when adding a rune.
inline constexpr std::array kCastableRuneTypes = {
    RuneType::Fire, RuneType::Water, RuneType::Catalyst, RuneType::Earth, RuneType::FireStormDummy, RuneType::Arcane,
};

enum class MatchModeType {
    MostKillsTimed = 0,
    BestOfKills = 1,
    CastleCharge = 2,
};

enum class SlotFamily {
    Rune,
    Item,
    Weapon,
};

enum class EquipmentSlot {
    PrimaryWeapon,
    Mobility,
    Inventory,
};

enum class TileType {
    Grass,
    Water,
    StoneTiles,
    SpawnPoint,
    Unknown,
};

enum class SpellDirection {
    Left,
    Right,
    Top,
    Bottom,
    Horizontal,
    Vertical,
    TopLeft,
    TopRight,
    BottomLeft,
    BottomRight,
};

struct GridCoord {
    int x = 0;
    int y = 0;

    bool operator==(const GridCoord& other) const { return x == other.x && y == other.y; }
};

constexpr GridCoord CardinalStep(SpellDirection direction) {
    switch (direction) {
        case SpellDirection::Left: return {-1, 0};
        case SpellDirection::Right: return {1, 0};
        case SpellDirection::Top: return {0, -1};
        case SpellDirection::Bottom: return {0, 1};
        default: return {};
    }
}
