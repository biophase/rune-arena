#include "core/game_app.h"
#include "render/spell_glow.h"

#include <algorithm>
#include <cmath>

void GameApp::EmitEarthShot(const MapObjectInstance& earth, Vector2 velocity) {
    Projectile shot;
    shot.id = state_.next_entity_id++;
    shot.owner_player_id = earth.owner_player_id;
    shot.owner_team = earth.owner_team;
    shot.pos = CellToWorldCenter(earth.cell);
    shot.vel = velocity;
    shot.animation_key = HotEarthSpray::kProjectile;
    // A 15 px player hitbox centered at the edge of a 32 px lane leaves an 8.5 px gap.
    shot.radius = Constants::kEarthShotRadius;
    shot.damage = Constants::kHotEarthShotDamage;
    PlayEarthShotEffect(EarthShotEvent::Launch, shot.pos, shot.vel);
    state_.projectiles.push_back(std::move(shot));
}

bool GameApp::CastHotEarthSpray(const SpellRuntimeMatch& match) {
    if (match.matched_cells.size() != 2) return false;
    const GridCoord earth_cell = match.cast_origin;
    const auto& cells = match.matched_cells;
    if (!(cells[0] == earth_cell) && !(cells[1] == earth_cell)) return false;
    const GridCoord fire_cell = cells[0] == earth_cell ? cells[1] : cells[0];
    const int dx = fire_cell.x - earth_cell.x, dy = fire_cell.y - earth_cell.y;
    if (std::abs(dx) + std::abs(dy) != 1) return false;
    const Vector2 velocity{dx * Constants::kProjectileSpeed, dy * Constants::kProjectileSpeed};

    // The fire rune only sets the direction. Simultaneous matches share one
    // emitter and one firing schedule, with an immediate shot in each direction.
    HotEarthSpray* spray = nullptr;
    MapObjectInstance* earth = nullptr;
    for (auto& candidate : state_.hot_earth_sprays) {
        earth = FindMapObjectById(candidate.earth_id);
        if (earth && earth->cell == earth_cell) {
            if (candidate.elapsed > 0 || earth->owner_player_id != match.caster_player_id ||
                earth->owner_team != match.caster_team) return false;
            spray = &candidate;
            break;
        }
    }
    if (!spray) {
        const int id = SpawnObjectInstanceAtCell(HotEarthSpray::kEmitter, earth_cell);
        earth = FindMapObjectById(id);
        if (!earth) return false;
        earth->owner_player_id = match.caster_player_id;
        earth->owner_team = match.caster_team;
        spray = &state_.hot_earth_sprays.emplace_back();
        spray->earth_id = id;
    }
    spray->velocities.push_back(velocity);
    EmitEarthShot(*earth, velocity);
    event_queue_.Push(SpellCastEvent{match.caster_player_id, match.spell_name, CellToWorldCenter(earth_cell), match.direction});
    return true;
}

void GameApp::UpdateHotEarthSprays(float dt) {
    auto& sprays = state_.hot_earth_sprays;
    for (auto& spray : sprays) {
        auto* earth = FindMapObjectById(spray.earth_id);
        if (!earth || !earth->alive || earth->state == MapObjectState::Dying) {
            spray.elapsed = Constants::kSprayDuration;
            continue;
        }
        spray.elapsed += dt;
        // Replicate age on the existing emitter snapshot for the client's pulse.
        earth->state_time = static_cast<float>(spray.elapsed);
        // Fire at 0, 0.25, ... 9.75 seconds, even if a step straddles a deadline.
        while (spray.volleys_fired * Constants::kSprayShotInterval < Constants::kSprayDuration &&
               spray.volleys_fired * Constants::kSprayShotInterval <= spray.elapsed) {
            for (const Vector2 velocity : spray.velocities) EmitEarthShot(*earth, velocity);
            ++spray.volleys_fired;
        }
        if (spray.elapsed < Constants::kSprayDuration) continue;
        const auto* proto = FindObjectPrototype(earth->prototype_id);
        earth->death_duration = proto ? GetMapObjectAnimationDurationSeconds(*proto, proto->death_animation) : 0.0f;
        earth->state = MapObjectState::Dying;
        earth->state_time = 0.0f;
        MarkMapObjectRenderCachesDirty();
    }
    sprays.erase(std::remove_if(sprays.begin(), sprays.end(), [](const HotEarthSpray& spray) {
        return spray.elapsed >= Constants::kSprayDuration;
    }), sprays.end());
}

void GameApp::DrawHotEarthGlows(Rectangle view) const {
    if (hot_earth_emitter_indices_.empty()) return;
    const float tile = static_cast<float>(state_.map.cell_size);
    const float between_snapshots = GetVisualSimulationTimeSeconds() - state_.match.elapsed_seconds;
    constexpr Color lava{225, 114, 7, 0};  // #e17207 in the earth_emitter fissures.
    constexpr float duration = static_cast<float>(Constants::kSprayDuration);
    spell_glow::Begin();
    for (const size_t index : hot_earth_emitter_indices_) {
        const auto& object = state_.map_objects[index];
        if (!object.alive) continue;
        Vector2 center = CellToWorldCenter(object.cell);
        center.y += 0.25f * tile;  // Center the light on the molten base.
        const float age = object.state_time + between_snapshots + (object.state == MapObjectState::Dying ? duration : 0);
        const auto pulse = spell_glow::Sample(age, duration + 0.3f);
        const float radius = tile * (0.84f + 0.54f * pulse.intensity);
        if (pulse.alpha <= 0 || !CheckCollisionCircleRec(center, radius, view)) continue;
        Color inner = lava;
        inner.a = static_cast<unsigned char>(1.35f * pulse.alpha);
        DrawCircleGradient(static_cast<int>(center.x), static_cast<int>(center.y), radius, inner, lava);
    }
    EndBlendMode();
}

void GameApp::UpdateHotEarthAudio(float dt) {
    if (app_screen_ != AppScreen::InMatch) {
        for (const auto* clip : {&sfx_hot_earth_launch_, &sfx_hot_earth_impact_}) {
            if (clip->loaded && IsSoundPlaying(clip->sound)) StopSound(clip->sound);
        }
    } else if (hot_earth_loop_.loaded) {
        EnsureMapObjectRenderCaches();
    }
    UpdateObjectAudioLoop(hot_earth_loop_, hot_earth_emitter_indices_, Constants::kHotEarthLoopVolume, dt);
}
