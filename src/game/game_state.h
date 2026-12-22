#pragma once

#include <string>
#include <vector>

#include <raylib.h>

#include "game/game_types.h"
#include "game/terrain.h"
#include "game/castle.h"
#include "game/composite_effect.h"
#include "game/damage_popup.h"
#include "game/earth_roots_group.h"
#include "game/embers_tile_modifier.h"
#include "game/fire_spirit.h"
#include "game/fire_wave_segment.h"
#include "game/fire_storm_cast.h"
#include "game/fire_storm_dummy.h"
#include "game/grappling_hook.h"
#include "game/ice_wall.h"
#include "game/map_object.h"
#include "game/explosion.h"
#include "game/lightning_effect.h"
#include "game/healing_field.h"
#include "game/match_state.h"
#include "game/player.h"
#include "game/projectile.h"
#include "game/rune.h"
#include "particles/particle.h"
#include "gameplay/loot_tables.h"

struct MapData {
    int width = 0;
    int height = 0;
    int cell_size = 32;
    std::vector<TileType> tiles;
    WaterFloorGrid water_floor;
    std::vector<std::string> decorations;
    std::vector<MapObjectSeed> object_seeds;
    std::vector<GridCoord> spawn_points;
    LootTableLibrary::Overrides loot_overrides;

    bool IsInside(const GridCoord& cell) const {
        return cell.x >= 0 && cell.y >= 0 && cell.x < width && cell.y < height;
    }

    TileType GetTile(const GridCoord& cell) const {
        if (!IsInside(cell)) {
            return TileType::Unknown;
        }
        return tiles[static_cast<size_t>(cell.y * width + cell.x)];
    }

    Vector2 CellCenterWorld(const GridCoord& cell) const {
        return {
            (static_cast<float>(cell.x) + 0.5f) * static_cast<float>(cell_size),
            (static_cast<float>(cell.y) + 0.5f) * static_cast<float>(cell_size),
        };
    }
};

struct InfluenceZoneCell {
    int source_rune_id = -1;
    int team = 0;
    GridCoord cell;
};

// Host-only timing. Clients receive the emitter objects and shots through snapshots.
struct HotEarthSpray {
    int earth_id;
    int fire_id;
    double elapsed = 0.0;
    int shots_fired = 0;
};

struct GameState {
    MatchState match;
    std::vector<Player> players;
    std::vector<Rune> runes;
    std::vector<Projectile> projectiles;
    std::vector<FireBoltImpactTrail> fire_bolt_impact_trails;
    std::vector<HealingField> healing_fields;
    std::vector<HotEarthSpray> hot_earth_sprays;
    std::vector<FireSpirit> fire_spirits;
    std::vector<FireWaveSegment> fire_wave_segments;
    std::vector<EmbersTileModifier> embers_tile_modifiers;
    std::vector<Explosion> explosions;
    std::vector<LightningEffect> lightning_effects;
    std::vector<IceWallPiece> ice_walls;
    std::vector<MapObjectInstance> map_objects;
    std::vector<Particle> particles;
    std::vector<CompositeEffectInstance> composite_effects;
    std::vector<FireStormCast> fire_storm_casts;
    std::vector<FireStormDummy> fire_storm_dummies;
    std::vector<EarthRootsGroup> earth_roots_groups;
    std::vector<GrapplingHook> grappling_hooks;
    std::vector<DamagePopup> damage_popups;
    std::vector<InfluenceZoneCell> influence_zones;
    std::vector<CastleState> castles;
    MapData map;

    int local_player_id = -1;
    int next_entity_id = 1;
    int next_rune_placement_order = 1;
};
