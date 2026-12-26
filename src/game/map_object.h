#pragma once

#include <string>
#include <vector>

#include "game/game_types.h"

enum class ObjectType {
    Terrain,
    Decoration,
    Destructible,
    Consumable,
    Unit,
};

enum class SpriteSheetType {
    Base32,
    Tall32x64,
    Large128x128,
};

enum class MapObjectSpriteAnchor {
    CellTopLeft,
    CellCenter,
};

enum class WaterContact { None, Floating, Bloom, Bud, Upright, Tiny, Submerged };

enum class EffectType {
    IncreaseCurrentHealth,
    IncreaseCurrentMana,
    SpawnObject,
};

struct DropEntry {
    std::string object_id;
    float chance = 1.0f;
    int min_count = 1;
    int max_count = 1;
};

struct EffectSpec {
    EffectType type = EffectType::IncreaseCurrentHealth;
    int amount = 0;
    std::string object_id;
    int min_count = 1;
    int max_count = 1;
};

struct ObjectPrototype {
    std::string id;
    std::string editor_group;
    std::string editor_name;
    ObjectType type = ObjectType::Terrain;

    bool has_map_key = false;
    unsigned char map_r = 0;
    unsigned char map_g = 0;
    unsigned char map_b = 0;

    SpriteSheetType sprite_sheet = SpriteSheetType::Base32;
    SpriteSheetType shadow_sheet = SpriteSheetType::Base32;
    MapObjectSpriteAnchor sprite_anchor = MapObjectSpriteAnchor::CellTopLeft;
    int sprite_offset_x = 0;
    int sprite_offset_y = 0;
    int sprite_sort_offset_y = 0;
    std::string idle_animation;
    std::string charging_animation;
    std::string born_animation;
    std::string death_animation;
    std::string shadow_animation;

    bool walkable = true;
    bool stops_projectiles = false;
    bool masked_occluder = false;
    bool flat_render = false;
    WaterContact water_contact = WaterContact::None;
    bool casts_shadow = true;
    bool has_collision_box_override = false;
    int collision_box_x = 0;
    int collision_box_y = 0;
    int collision_box_w = 0;
    int collision_box_h = 0;
    int charge_port_offset_x = 0;
    int charge_port_offset_y = 0;
    std::vector<GridCoord> blocked_tiles;

    TileType terrain_tile = TileType::Grass;
    bool has_terrain_tile_override = false;
    bool terrain_is_spawn_point = false;
    bool IsDeepWater() const { return id == "deep_water"; }
    GrassSpecies tall_grass = GrassSpecies::None;

    float wind_strength_pixels = 0.0f;
    float wind_speed_multiplier = 1.0f;
    float wind_gradient_start = 0.3f;

    int destructible_hp = 0;
    int unit_hp = 0;
    std::vector<DropEntry> on_destroy_drops;
    std::vector<EffectSpec> consumable_effects;
};

struct MapObjectSeed {
    std::string prototype_id;
    GridCoord cell;
};

enum class MapObjectState {
    Spawning,
    Active,
    Dying,
};

struct MapObjectInstance {
    int id = -1;
    int owner_player_id = -1;
    int owner_team = 0;
    std::string prototype_id;
    GridCoord cell;

    ObjectType type = ObjectType::Decoration;
    bool walkable = true;
    bool stops_projectiles = false;
    bool collision_enabled = true;

    int hp = 0;
    float stunned_until = 0.0f;  // Match clock. Only units can be stunned.
    MapObjectState state = MapObjectState::Active;
    // Birth/death use elapsed seconds. An active Mana Crystal holds its activation time.
    float state_time = 0.0f;
    float death_duration = 0.0f;

    bool alive = true;
};
