#include "core/game_app.h"

#include <algorithm>
#include <raymath.h>

void GameApp::EmitEarthShot(const MapObjectInstance& earth, const MapObjectInstance& fire) {
    Projectile shot;
    shot.id = state_.next_entity_id++;
    shot.owner_player_id = earth.owner_player_id;
    shot.owner_team = earth.owner_team;
    shot.pos = state_.map.CellCenterWorld(earth.cell);
    const Vector2 offset = Vector2Subtract(state_.map.CellCenterWorld(fire.cell), shot.pos);
    shot.distance_to_fire_emitter = Vector2Length(offset);
    shot.vel = Vector2Scale(Vector2Normalize(offset), Constants::kProjectileSpeed);
    shot.animation_key = "earth_projectile";
    // A 15 px player hitbox centered at the edge of a 32 px lane leaves an 8.5 px gap.
    shot.radius = Constants::kEarthShotRadius;
    shot.damage = Constants::kEarthShotDamage;
    SpawnEarthProjectileOverlay(shot.pos, shot.vel);
    state_.projectiles.push_back(std::move(shot));
}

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

    fire->state = MapObjectState::Spawning;
    earth->owner_player_id = fire->owner_player_id = match.caster_player_id;
    earth->owner_team = fire->owner_team = match.caster_team;
    state_.hot_earth_sprays.push_back({earth_id, fire_id, 0.0, 1});
    EmitEarthShot(*earth, *fire);
    event_queue_.Push(SpellCastEvent{match.caster_player_id, match.spell_name, CellToWorldCenter(earth_cell), match.direction});
    return true;
}

void GameApp::UpdateHotEarthSprays(float dt) {
    const auto expire = [this](MapObjectInstance* emitter) {
        if (!emitter || emitter->state == MapObjectState::Dying) return;
        const auto* proto = FindObjectPrototype(emitter->prototype_id);
        emitter->death_duration = proto ? GetMapObjectAnimationDurationSeconds(*proto, proto->death_animation) : 0.0f;
        emitter->state = MapObjectState::Dying;
        emitter->state_time = 0.0f;
        MarkMapObjectRenderCachesDirty();
    };
    auto& sprays = state_.hot_earth_sprays;
    for (auto& spray : sprays) {
        auto* earth = FindMapObjectById(spray.earth_id);
        auto* fire = FindMapObjectById(spray.fire_id);
        spray.elapsed += dt;
        if (earth && fire) {
            // Fire at 0, 0.25, ... 9.75 seconds, even if a step straddles a deadline.
            while (spray.shots_fired * Constants::kSprayShotInterval < Constants::kSprayDuration &&
                   spray.shots_fired * Constants::kSprayShotInterval <= spray.elapsed) {
                EmitEarthShot(*earth, *fire);
                ++spray.shots_fired;
            }
        }
        if (!earth || !fire || spray.elapsed >= Constants::kSprayDuration) {
            expire(earth);
            expire(fire);
            spray.elapsed = Constants::kSprayDuration;
        }
    }
    sprays.erase(std::remove_if(sprays.begin(), sprays.end(), [](const HotEarthSpray& spray) {
        return spray.elapsed >= Constants::kSprayDuration;
    }), sprays.end());
}
