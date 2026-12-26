#include "core/game_app.h"

#include <algorithm>
#include <cmath>

#include <raymath.h>

bool GameApp::CastFireExplosion(const SpellRuntimeMatch& match) {
    if (!IsSimulationHost() || match.matched_cells.size() != 2) return false;
    const auto& cells = match.matched_cells;
    const GridCoord arcane = match.cast_origin;
    if (!(cells[0] == arcane) && !(cells[1] == arcane)) return false;
    const GridCoord fire = cells[0] == arcane ? cells[1] : cells[0];
    if (std::max(std::abs(fire.x - arcane.x), std::abs(fire.y - arcane.y)) != 1) return false;

    const Vector2 from = CellToWorldCenter(fire);
    const Vector2 direction = Vector2Normalize(Vector2Subtract(from, CellToWorldCenter(arcane)));
    const Vector2 to = Vector2Add(from, Vector2Scale(direction, Constants::kFireExplosionRangeTiles * state_.map.cell_size));
    const float arrival = state_.match.elapsed_seconds + Constants::kFireExplosionTeleportSeconds;
    const FireWaveStartMessage wave{state_.next_entity_id++, match.caster_player_id, match.caster_team,
                                    to.x, to.y, arrival, Constants::kFireWaveDurationSeconds,
                                    Constants::kFireWaveRangeWorld,
                                    FireWaveTeleport{from.x, from.y, Constants::kFireExplosionTeleportSeconds}};
    // Both runes are consumed by the pattern matcher. Only an impact deadline
    // remains in the simulation. There is no projectile to collide or replicate.
    QueueFireExplosion(wave, arrival);
    network_manager_.BroadcastFireWaveStart(wave);
    event_queue_.Push(SpellCastEvent{match.caster_player_id, match.spell_name, from, match.direction});
    return true;
}

void GameApp::QueueFireExplosion(const FireWaveStartMessage& wave, double arrival) {
    pending_fire_explosions_.push_back({wave, arrival});
    if (headless_) return;
    const auto& lead = *wave.teleport;
    teleport_renderer_.Play({"fire_rune_object", {lead.from_x, lead.from_y}, {wave.origin_world_x, wave.origin_world_y},
                             arrival, lead.duration_seconds, wave.source_spirit_id});
}

void GameApp::ReceiveFireWave(const FireWaveStartMessage& wave, float simulation_time) {
    if (!wave.teleport) {
        EnsureRemoteFireWaveVisual(wave, simulation_time);
        return;
    }
    // Anchor once to the local clock so later snapshot corrections cannot
    // rewind the effect. A late packet joins the flight at its current phase.
    const float until_impact = std::min(wave.teleport->duration_seconds, wave.start_time_seconds - simulation_time);
    QueueFireExplosion(wave, GetTime() + until_impact);
}

void GameApp::UpdateFireExplosions() {
    if (pending_fire_explosions_.empty()) return;
    const bool host = IsSimulationHost();
    const double now = host ? state_.match.elapsed_seconds : GetTime();
    auto& casts = pending_fire_explosions_;
    casts.erase(std::remove_if(casts.begin(), casts.end(), [&](const PendingFireExplosion& cast) {
        if (now < cast.arrival_seconds) return false;
        if (host) {
            SpawnFireWaveSegments(cast.wave, Constants::kFireExplosionDamage);
        } else {
            const float late = static_cast<float>(now - cast.arrival_seconds);
            EnsureRemoteFireWaveVisual(cast.wave, cast.wave.start_time_seconds + late);
        }
        return true;
    }), casts.end());
}
