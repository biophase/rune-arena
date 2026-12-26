#pragma once

#include <cmath>
#include <string>
#include <vector>

#include <raylib.h>

#include "game/game_types.h"
#include "game/terrain.h"
#include "game/breach.h"
#include "game/rolling_band.h"
#include "game/staff_orb.h"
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
    TallGrassGrid tall_grass;
    std::vector<std::string> decorations;
    std::vector<MapObjectSeed> object_seeds;
    std::vector<GridCoord> spawn_points;
    LootTableLibrary::Overrides loot_overrides;

    bool IsInside(const GridCoord& cell) const {
        return cell.x >= 0 && cell.y >= 0 && cell.x < width && cell.y < height;
    }

    GridCoord WorldToCell(Vector2 world) const {
        return {static_cast<int>(std::floor(world.x / cell_size)), static_cast<int>(std::floor(world.y / cell_size))};
    }

    bool InTallGrass(Vector2 world) const {
        if (tall_grass.cells.empty()) return false;
        const auto tile = WorldToCell(world);
        return tall_grass.At(tile.x, tile.y) != GrassSpecies::None;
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

// One earth rune can match several adjacent fire runes on the same tick.
// Only the host needs this timer. Clients receive the emitter and its shots.
struct HotEarthSpray {
    static constexpr const char* kEmitter = "hot-earth-emitter(earth)";
    static constexpr const char* kProjectile = "hotEarth_projectile";
    int earth_id = -1;
    std::vector<Vector2> velocities;
    double elapsed = 0.0;
    int volleys_fired = 1;  // The cast fires the first volley immediately.
};

struct GameState {
    MatchState match;
    std::vector<Player> players;
    std::vector<Rune> runes;
    std::vector<Projectile> projectiles;
    std::vector<StaffOrb> staff_orbs;
    std::vector<FireBoltImpactTrail> fire_bolt_impact_trails;
    std::vector<HealingField> healing_fields;
    std::vector<BreachDrill> breach_drills;
    std::vector<RollingBand> rolling_bands;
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

    int LocalTeam() const {
        for (const Player& player : players)
            if (player.id == local_player_id) return player.team;
        return -1;
    }

    void UpdatePlayerVisibility();
};
