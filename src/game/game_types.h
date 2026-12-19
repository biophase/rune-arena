#pragma once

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

enum class RuneType {
    Fire = 0,
    Water = 1,
    Catalyst = 2,
    Earth = 3,
    FireStormDummy = 4,
    None = -1,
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
};

struct GridCoord {
    int x = 0;
    int y = 0;

    bool operator==(const GridCoord& other) const { return x == other.x && y == other.y; }
};
