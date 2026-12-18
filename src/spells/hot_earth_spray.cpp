#include "core/game_app.h"

#include <algorithm>
#include <raymath.h>

namespace {

constexpr double kSprayDuration = 10.0;
constexpr double kShotInterval = 0.25;

void EmitEarthShot(GameState& state, const MapObjectInstance& earth, const MapObjectInstance& fire) {
    Projectile shot;
    shot.id = state.next_entity_id++;
    shot.owner_player_id = earth.owner_player_id;
    shot.owner_team = earth.owner_team;
    shot.pos = state.map.CellCenterWorld(earth.cell);
    const Vector2 offset = Vector2Subtract(state.map.CellCenterWorld(fire.cell), shot.pos);
    shot.distance_to_fire_emitter = Vector2Length(offset);
    shot.vel = Vector2Scale(Vector2Normalize(offset), Constants::kProjectileSpeed);
    shot.animation_key = "earth_projectile";
    shot.radius = 4.0f;
    shot.damage = 3;
    state.projectiles.push_back(std::move(shot));
}

}  // namespace

bool GameApp::CastHotEarthSpray(const SpellRuntimeMatch& match) {
    if (match.matched_cells.size() != 2 || !FindObjectPrototype("hot-earth-emitter(earth)") ||
        !FindObjectPrototype("hot-earth-emitter(fire)")) {
        return false;
    }
    const GridCoord earth_cell = match.cast_origin;
    const GridCoord fire_cell = match.matched_cells[0] == earth_cell ? match.matched_cells[1] : match.matched_cells[0];

    // One Earth placement can complete multiple patterns. Share its emitter across those streams.
    int earth_id = -1;
    for (const auto& spray : state_.hot_earth_sprays) {
        const auto* earth = FindMapObjectById(spray.earth_id);
        if (earth && earth->cell == earth_cell) {
            earth_id = earth->id;
            break;
        }
    }
    if (earth_id < 0) {
        earth_id = SpawnObjectInstanceAtCell("hot-earth-emitter(earth)", earth_cell);
    }
    const int fire_id = SpawnObjectInstanceAtCell("hot-earth-emitter(fire)", fire_cell);
    auto* earth = FindMapObjectById(earth_id);
    auto* fire = FindMapObjectById(fire_id);
    if (!earth || !fire) return false;

    earth->owner_player_id = fire->owner_player_id = match.caster_player_id;
    earth->owner_team = fire->owner_team = match.caster_team;
    state_.hot_earth_sprays.push_back({earth_id, fire_id, 0.0, 1});
    EmitEarthShot(state_, *earth, *fire);
    event_queue_.Push(SpellCastEvent{match.caster_player_id, match.spell_name, CellToWorldCenter(earth_cell), match.direction});
    return true;
}

void GameApp::UpdateHotEarthSprays(float dt) {
    auto& sprays = state_.hot_earth_sprays;
    for (auto& spray : sprays) {
        auto* earth = FindMapObjectById(spray.earth_id);
        auto* fire = FindMapObjectById(spray.fire_id);
        spray.elapsed += dt;
        if (earth && fire) {
            // Fire at 0, 0.25, ... 9.75 seconds, even if a step straddles a deadline.
            while (spray.shots_fired * kShotInterval < kSprayDuration &&
                   spray.shots_fired * kShotInterval <= spray.elapsed) {
                EmitEarthShot(state_, *earth, *fire);
                ++spray.shots_fired;
            }
        }
        if (!earth || !fire || spray.elapsed >= kSprayDuration) {
            if (earth) earth->alive = false;
            if (fire) fire->alive = false;
            spray.elapsed = kSprayDuration;
        }
    }
    sprays.erase(std::remove_if(sprays.begin(), sprays.end(), [](const HotEarthSpray& spray) {
        return spray.elapsed >= kSprayDuration;
    }), sprays.end());
}
