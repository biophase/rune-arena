#include "net/network_manager.h"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <memory>
#include <map>
#include <tuple>
#include <unordered_map>

#include "core/constants.h"
#include "net/binary_protocol.h"
#include "net/build_id.h"
#include "net/enet_transport.h"

namespace {

constexpr uint8_t kChannelReliable = 0;
constexpr uint8_t kChannelRealtime = 1;

void NetLog(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    std::vprintf(fmt, args);
    std::printf("\n");
    va_end(args);
}

// Fields that change even during an otherwise uneventful walk. Use the
// same list for comparison and reconstruction so a skipped update is safe.
template <class PlayerState>
auto FrameFields(PlayerState& p) {
    return std::tie(p.pos_x, p.pos_y, p.vel_x, p.vel_y, p.knockback_ticks, p.knockback_x, p.knockback_y,
                    p.aim_dir_x, p.aim_dir_y, p.facing, p.action_state, p.mana, p.melee_active_remaining,
                    p.melee_cooldown_remaining, p.mastery_charge_seconds, p.mastery_cooldown_remaining,
                    p.grappling_cooldown_remaining, p.last_processed_move_seq);
}

bool SamePlayerDetails(const PlayerSnapshot& a, const PlayerSnapshot& b) {
    return a.id == b.id && a.team == b.team && a.hp == b.hp &&
           a.riding_band == b.riding_band && a.opponent_opacity == b.opponent_opacity &&
           a.kills == b.kills && a.deaths == b.deaths && a.assists == b.assists &&
           a.castle_energy == b.castle_energy && a.alive == b.alive &&
           a.last_swing.start_seconds == b.last_swing.start_seconds &&
           a.mastery_strike == b.mastery_strike &&
           a.dash_start_x == b.dash_start_x && a.dash_start_y == b.dash_start_y &&
           a.dash_end_x == b.dash_end_x && a.dash_end_y == b.dash_end_y &&
           a.weapon_mastery == b.weapon_mastery && a.stat_upgrades == b.stat_upgrades &&
           a.mastery_cooldown_total == b.mastery_cooldown_total && a.last_inventory_sync_seq == b.last_inventory_sync_seq &&
           a.rune_placing_mode == b.rune_placing_mode &&
           a.selected_rune_slot == b.selected_rune_slot &&
           a.selected_rune_type == b.selected_rune_type &&
           a.rune_slots == b.rune_slots &&
           a.max_mana == b.max_mana &&
           a.grappling_cooldown_total == b.grappling_cooldown_total &&
           a.rune_cooldown_remaining == b.rune_cooldown_remaining &&
           a.rune_cooldown_total == b.rune_cooldown_total &&
           a.rune_charge_counts == b.rune_charge_counts && a.status_effects == b.status_effects &&
           a.item_slots == b.item_slots &&
           a.item_slot_counts == b.item_slot_counts &&
           a.item_slot_cooldown_remaining == b.item_slot_cooldown_remaining &&
           a.item_slot_cooldown_total == b.item_slot_cooldown_total &&
           a.weapon_slots == b.weapon_slots &&
           a.awaiting_respawn == b.awaiting_respawn && a.respawn_remaining == b.respawn_remaining;
}

bool AreEqual(const GrapplingHookSnapshot& a, const GrapplingHookSnapshot& b) {
    return a.id == b.id && a.owner_player_id == b.owner_player_id && a.owner_team == b.owner_team &&
           a.head_pos_x == b.head_pos_x && a.head_pos_y == b.head_pos_y &&
           a.target_pos_x == b.target_pos_x && a.target_pos_y == b.target_pos_y &&
           a.latch_point_x == b.latch_point_x && a.latch_point_y == b.latch_point_y &&
           a.pull_destination_x == b.pull_destination_x && a.pull_destination_y == b.pull_destination_y &&
           a.mode == b.mode && a.pull_distance_remaining == b.pull_distance_remaining &&
           a.phase == b.phase && a.latch_target_type == b.latch_target_type &&
           a.latch_target_id == b.latch_target_id && a.latch_cell_x == b.latch_cell_x &&
           a.latch_cell_y == b.latch_cell_y && a.latched == b.latched &&
           a.animation_time == b.animation_time &&
           a.pull_elapsed_seconds == b.pull_elapsed_seconds &&
           a.max_pull_duration_seconds == b.max_pull_duration_seconds &&
           a.alive == b.alive;
}

bool AreEqual(const RuneSnapshot& a, const RuneSnapshot& b) {
    return a.id == b.id && a.owner_player_id == b.owner_player_id && a.owner_team == b.owner_team && a.x == b.x &&
           a.y == b.y && a.rune_type == b.rune_type && a.placement_order == b.placement_order &&
           a.active == b.active && a.volatile_cast == b.volatile_cast &&
           a.activation_total_seconds == b.activation_total_seconds &&
           a.activation_remaining_seconds == b.activation_remaining_seconds &&
           a.creates_influence_zone == b.creates_influence_zone &&
           a.earth_trap_state == b.earth_trap_state &&
           a.earth_state_time == b.earth_state_time &&
           a.earth_state_duration == b.earth_state_duration &&
           a.earth_roots_spawned == b.earth_roots_spawned &&
           a.earth_roots_group_id == b.earth_roots_group_id &&
           a.fire_storm_original_owner_player_id == b.fire_storm_original_owner_player_id &&
           a.fire_storm_original_owner_team == b.fire_storm_original_owner_team &&
           a.fire_storm_original_rune_type == b.fire_storm_original_rune_type &&
           a.fire_storm_temporary == b.fire_storm_temporary &&
           a.fire_storm_source_rune == b.fire_storm_source_rune &&
           a.fire_storm_remaining_seconds == b.fire_storm_remaining_seconds &&
           a.fire_storm_visual_state == b.fire_storm_visual_state &&
           a.fire_storm_visual_state_time == b.fire_storm_visual_state_time &&
           a.fire_storm_visual_state_duration == b.fire_storm_visual_state_duration &&
           a.fire_storm_revert_after_death == b.fire_storm_revert_after_death &&
           a.fire_storm_pending_removal == b.fire_storm_pending_removal &&
           a.castle_charging == b.castle_charging && a.castle_id == b.castle_id &&
           a.castle_charge_elapsed_seconds == b.castle_charge_elapsed_seconds;
}

bool AreEqual(const CastleSnapshot& a, const CastleSnapshot& b) {
    return a.id == b.id && a.team == b.team && a.cell_x == b.cell_x && a.cell_y == b.cell_y &&
           a.map_object_id == b.map_object_id && a.level == b.level && a.total_energy == b.total_energy &&
           a.energy_into_current_level == b.energy_into_current_level &&
           a.energy_needed_for_next_level == b.energy_needed_for_next_level &&
           a.charge_port_offset_x == b.charge_port_offset_x &&
           a.charge_port_offset_y == b.charge_port_offset_y;
}

// The host and receiver start at the same acknowledged checkpoint. Advance
// only positional data, using the same fixed steps as UpdateProjectiles.
// Any divergence, including drag, upgrades, pauses and hits, is sent verbatim.
int FlightTicks(const ServerSnapshotMessage& base, const ServerSnapshotMessage& current) {
    const float elapsed = current.simulation_time_seconds - base.simulation_time_seconds;
    if (!(elapsed > 0.f && elapsed <= 4.f)) return 0;
    return int(std::round(elapsed * Constants::kTicksPerSecond));
}

void AdvanceFlight(ProjectileSnapshot& shot, int ticks) {
    const float dx = shot.vel_x * float(Constants::kFixedDt);
    const float dy = shot.vel_y * float(Constants::kFixedDt);
    for (int i = 0; i < ticks; ++i) {
        shot.pos_x += dx;
        shot.pos_y += dy;
    }
}

bool AreEqual(const ProjectileSnapshot& a, const ProjectileSnapshot& b) {
    return a.id == b.id && a.owner_player_id == b.owner_player_id && a.owner_team == b.owner_team &&
           a.pos_x == b.pos_x && a.pos_y == b.pos_y && a.vel_x == b.vel_x && a.vel_y == b.vel_y &&
           a.radius == b.radius && a.damage == b.damage && a.animation_key == b.animation_key &&
           a.emitter_enabled == b.emitter_enabled && a.emitter_emit_every_frames == b.emitter_emit_every_frames &&
           a.emitter_frame_counter == b.emitter_frame_counter && a.alive == b.alive;
}

bool AreEqual(const FireSpiritSnapshot& a, const FireSpiritSnapshot& b) {
    return a.id == b.id && a.flower_object_id == b.flower_object_id &&
           a.owner_player_id == b.owner_player_id && a.owner_team == b.owner_team &&
           a.state == b.state && a.pos_x == b.pos_x && a.pos_y == b.pos_y &&
           a.vel_x == b.vel_x && a.vel_y == b.vel_y &&
           a.target_world_x == b.target_world_x && a.target_world_y == b.target_world_y &&
           a.spawn_order == b.spawn_order && a.age_seconds == b.age_seconds &&
           a.launch_world_x == b.launch_world_x && a.launch_world_y == b.launch_world_y &&
           a.impact_world_x == b.impact_world_x && a.impact_world_y == b.impact_world_y &&
           a.launch_time_seconds == b.launch_time_seconds && a.impact_time_seconds == b.impact_time_seconds &&
           a.travel_duration_seconds == b.travel_duration_seconds && a.peak_height == b.peak_height &&
           a.projectile_animation_time == b.projectile_animation_time && a.alive == b.alive;
}

bool AreEqual(const FireWaveSegmentSnapshot& a, const FireWaveSegmentSnapshot& b) {
    return a.id == b.id && a.source_spirit_id == b.source_spirit_id &&
           a.owner_player_id == b.owner_player_id && a.owner_team == b.owner_team &&
           a.segment_index == b.segment_index && a.origin_world_x == b.origin_world_x &&
           a.origin_world_y == b.origin_world_y && a.direction_radians == b.direction_radians &&
           a.start_time_seconds == b.start_time_seconds && a.duration_seconds == b.duration_seconds &&
           a.range_world == b.range_world && a.alive == b.alive;
}

bool AreEqual(const EmbersTileModifierSnapshot& a, const EmbersTileModifierSnapshot& b) {
    return a.id == b.id && a.source_spirit_id == b.source_spirit_id &&
           a.owner_player_id == b.owner_player_id && a.owner_team == b.owner_team &&
           a.cell_x == b.cell_x && a.cell_y == b.cell_y &&
           a.remaining_seconds == b.remaining_seconds && a.total_seconds == b.total_seconds &&
           a.alive == b.alive;
}

bool AreEqual(const IceWallSnapshot& a, const IceWallSnapshot& b) {
    return a.id == b.id && a.owner_player_id == b.owner_player_id && a.owner_team == b.owner_team &&
           a.cell_x == b.cell_x && a.cell_y == b.cell_y && a.state == b.state && a.state_time == b.state_time &&
           a.hp == b.hp && a.alive == b.alive;
}

bool AreEqual(const MapObjectSnapshot& a, const MapObjectSnapshot& b) {
    return a.id == b.id && a.owner_player_id == b.owner_player_id && a.owner_team == b.owner_team &&
           a.prototype_id == b.prototype_id && a.cell_x == b.cell_x && a.cell_y == b.cell_y &&
           a.object_type == b.object_type && a.hp == b.hp && a.stunned_until == b.stunned_until && a.state == b.state &&
           a.state_time == b.state_time && a.death_duration == b.death_duration &&
           a.collision_enabled == b.collision_enabled && a.alive == b.alive;
}

bool AreEqual(const FireStormDummySnapshot& a, const FireStormDummySnapshot& b) {
    return a.id == b.id && a.owner_player_id == b.owner_player_id && a.owner_team == b.owner_team &&
           a.cell_x == b.cell_x && a.cell_y == b.cell_y && a.state == b.state &&
           a.state_time == b.state_time && a.state_duration == b.state_duration &&
           a.idle_lifetime_remaining_seconds == b.idle_lifetime_remaining_seconds && a.alive == b.alive;
}

bool AreEqual(const FireStormCastSnapshot& a, const FireStormCastSnapshot& b) {
    return a.id == b.id && a.owner_player_id == b.owner_player_id && a.owner_team == b.owner_team &&
           a.center_cell_x == b.center_cell_x && a.center_cell_y == b.center_cell_y &&
           a.source_cell_x == b.source_cell_x && a.source_cell_y == b.source_cell_y &&
           a.target_cell_x == b.target_cell_x && a.target_cell_y == b.target_cell_y &&
           a.elapsed_seconds == b.elapsed_seconds && a.duration_seconds == b.duration_seconds && a.alive == b.alive;
}

bool AreEqual(const EarthRootsGroupSnapshot& a, const EarthRootsGroupSnapshot& b) {
    return a.id == b.id && a.owner_player_id == b.owner_player_id && a.owner_team == b.owner_team &&
           a.center_cell_x == b.center_cell_x && a.center_cell_y == b.center_cell_y &&
           a.state == b.state && a.state_time == b.state_time && a.state_duration == b.state_duration &&
           a.idle_lifetime_remaining_seconds == b.idle_lifetime_remaining_seconds &&
           a.active_for_gameplay == b.active_for_gameplay && a.alive == b.alive;
}

template <typename T>
std::unordered_map<int, const T*> BuildIdMap(const std::vector<T>& entities) {
    std::unordered_map<int, const T*> by_id;
    by_id.reserve(entities.size());
    for (const auto& entity : entities) {
        by_id[entity.id] = &entity;
    }
    return by_id;
}

template <typename T>
void UpsertById(std::vector<T>& entities, const T& incoming) {
    for (auto& entity : entities) {
        if (entity.id == incoming.id) {
            entity = incoming;
            return;
        }
    }
    entities.push_back(incoming);
}

template <typename T>
void RemoveByIds(std::vector<T>& entities, const std::vector<int>& removed_ids) {
    if (removed_ids.empty()) {
        return;
    }
    entities.erase(std::remove_if(entities.begin(), entities.end(),
                                  [&](const T& entity) {
                                      return std::find(removed_ids.begin(), removed_ids.end(), entity.id) !=
                                             removed_ids.end();
                                  }),
                   entities.end());
}

ServerSnapshotMessage BuildDeltaSnapshot(const ServerSnapshotMessage& base, const ServerSnapshotMessage& current) {
    ServerSnapshotMessage delta = current;
    delta.is_delta = true;
    delta.base_snapshot_id = base.snapshot_id;

    // The scoreboard only appends points within a round. A repeated history
    // would otherwise consume more bandwidth with each kill for every guest.
    if (current.kill_timeline.size() == base.kill_timeline.size()) delta.kill_timeline.clear();
    delta.players.clear();
    delta.removed_player_ids.clear();
    delta.runes.clear();
    delta.removed_rune_ids.clear();
    delta.projectiles.clear();
    delta.removed_projectile_ids.clear();
    delta.fire_spirits.clear();
    delta.removed_fire_spirit_ids.clear();
    delta.fire_wave_segments.clear();
    delta.removed_fire_wave_segment_ids.clear();
    delta.embers_tile_modifiers.clear();
    delta.removed_embers_tile_modifier_ids.clear();
    delta.ice_walls.clear();
    delta.removed_ice_wall_ids.clear();
    delta.map_objects.clear();
    delta.removed_map_object_ids.clear();
    delta.castles.clear();
    delta.removed_castle_ids.clear();
    delta.fire_storm_dummies.clear();
    delta.removed_fire_storm_dummy_ids.clear();
    delta.fire_storm_casts.clear();
    delta.removed_fire_storm_cast_ids.clear();
    delta.earth_roots_groups.clear();
    delta.removed_earth_roots_group_ids.clear();
    delta.grappling_hooks.clear();
    delta.removed_grappling_hook_ids.clear();

    // The flight path is immutable. New shots, impacts and expiry need
    // updates, while an unchanged orb can advance with the match clock.
    delta.staff_orbs.clear();
    delta.removed_staff_orb_ids.clear();
    if (!base.staff_orbs.empty() || !current.staff_orbs.empty()) {
        const auto old_orbs = BuildIdMap(base.staff_orbs);
        const auto new_orbs = BuildIdMap(current.staff_orbs);
        const float elapsed = current.simulation_time_seconds - base.simulation_time_seconds;
        for (const auto& orb : current.staff_orbs) {
            const auto it = old_orbs.find(orb.id);
            if (it == old_orbs.end() || it->second->impact != orb.impact ||
                std::abs(orb.age - it->second->age - elapsed) > .0005f) delta.staff_orbs.push_back(orb);
        }
        for (const auto& orb : base.staff_orbs) {
            if (!new_orbs.count(orb.id)) delta.removed_staff_orb_ids.push_back(orb.id);
        }
    }

    // Bands can outlive thousands of snapshots. Only a new cast, an
    // obstruction shortening a lane, or its removal needs to be sent.
    delta.rolling_bands.clear();
    delta.removed_rolling_band_ids.clear();
    if (!base.rolling_bands.empty() || !current.rolling_bands.empty()) {
        const auto old_bands = BuildIdMap(base.rolling_bands);
        const auto new_bands = BuildIdMap(current.rolling_bands);
        for (const auto& band : current.rolling_bands) {
            const auto it = old_bands.find(band.id);
            if (it == old_bands.end() || it->second->tiles != band.tiles) delta.rolling_bands.push_back(band);
        }
        for (const auto& band : base.rolling_bands) {
            if (!new_bands.count(band.id)) delta.removed_rolling_band_ids.push_back(band.id);
        }
    }

    const auto base_players = BuildIdMap(base.players);
    const auto current_players = BuildIdMap(current.players);
    for (const auto& player : current.players) {
        auto it = base_players.find(player.id);
        if (it == base_players.end() || !SamePlayerDetails(player, *it->second)) {
            delta.players.push_back(player);
        } else if (FrameFields(player) != FrameFields(*it->second)) {
            delta.players.push_back(player);
            delta.players.back().frame_only = true;
        }
    }
    for (const auto& player : base.players) {
        if (current_players.find(player.id) == current_players.end()) {
            delta.removed_player_ids.push_back(player.id);
        }
    }

    const auto base_runes = BuildIdMap(base.runes);
    const auto current_runes = BuildIdMap(current.runes);
    for (const auto& rune : current.runes) {
        auto it = base_runes.find(rune.id);
        if (it == base_runes.end() || !AreEqual(rune, *it->second)) {
            delta.runes.push_back(rune);
        }
    }
    for (const auto& rune : base.runes) {
        if (current_runes.find(rune.id) == current_runes.end()) {
            delta.removed_rune_ids.push_back(rune.id);
        }
    }

    const auto base_projectiles = BuildIdMap(base.projectiles);
    const auto current_projectiles = BuildIdMap(current.projectiles);
    const int flight_ticks = FlightTicks(base, current);
    for (const auto& projectile : current.projectiles) {
        const auto it = base_projectiles.find(projectile.id);
        if (it != base_projectiles.end()) {
            auto expected = *it->second;
            AdvanceFlight(expected, flight_ticks);
            if (AreEqual(projectile, expected)) continue;
        }
        delta.projectiles.push_back(projectile);
    }
    for (const auto& projectile : base.projectiles) {
        if (current_projectiles.find(projectile.id) == current_projectiles.end()) {
            delta.removed_projectile_ids.push_back(projectile.id);
        }
    }

    const auto base_fire_spirits = BuildIdMap(base.fire_spirits);
    const auto current_fire_spirits = BuildIdMap(current.fire_spirits);
    for (const auto& spirit : current.fire_spirits) {
        auto it = base_fire_spirits.find(spirit.id);
        if (it == base_fire_spirits.end() || !AreEqual(spirit, *it->second)) {
            delta.fire_spirits.push_back(spirit);
        }
    }
    for (const auto& spirit : base.fire_spirits) {
        if (current_fire_spirits.find(spirit.id) == current_fire_spirits.end()) {
            delta.removed_fire_spirit_ids.push_back(spirit.id);
        }
    }

    const auto base_fire_wave_segments = BuildIdMap(base.fire_wave_segments);
    const auto current_fire_wave_segments = BuildIdMap(current.fire_wave_segments);
    for (const auto& segment : current.fire_wave_segments) {
        auto it = base_fire_wave_segments.find(segment.id);
        if (it == base_fire_wave_segments.end() || !AreEqual(segment, *it->second)) {
            delta.fire_wave_segments.push_back(segment);
        }
    }
    for (const auto& segment : base.fire_wave_segments) {
        if (current_fire_wave_segments.find(segment.id) == current_fire_wave_segments.end()) {
            delta.removed_fire_wave_segment_ids.push_back(segment.id);
        }
    }

    const auto base_embers = BuildIdMap(base.embers_tile_modifiers);
    const auto current_embers = BuildIdMap(current.embers_tile_modifiers);
    for (const auto& modifier : current.embers_tile_modifiers) {
        auto it = base_embers.find(modifier.id);
        if (it == base_embers.end() || !AreEqual(modifier, *it->second)) {
            delta.embers_tile_modifiers.push_back(modifier);
        }
    }
    for (const auto& modifier : base.embers_tile_modifiers) {
        if (current_embers.find(modifier.id) == current_embers.end()) {
            delta.removed_embers_tile_modifier_ids.push_back(modifier.id);
        }
    }

    const auto base_walls = BuildIdMap(base.ice_walls);
    const auto current_walls = BuildIdMap(current.ice_walls);
    for (const auto& wall : current.ice_walls) {
        auto it = base_walls.find(wall.id);
        if (it == base_walls.end() || !AreEqual(wall, *it->second)) {
            delta.ice_walls.push_back(wall);
        }
    }
    for (const auto& wall : base.ice_walls) {
        if (current_walls.find(wall.id) == current_walls.end()) {
            delta.removed_ice_wall_ids.push_back(wall.id);
        }
    }

    const auto base_objects = BuildIdMap(base.map_objects);
    const auto current_objects = BuildIdMap(current.map_objects);
    for (const auto& object : current.map_objects) {
        auto it = base_objects.find(object.id);
        if (it == base_objects.end() || !AreEqual(object, *it->second)) {
            delta.map_objects.push_back(object);
        }
    }
    for (const auto& object : base.map_objects) {
        if (current_objects.find(object.id) == current_objects.end()) {
            delta.removed_map_object_ids.push_back(object.id);
        }
    }

    const auto base_castles = BuildIdMap(base.castles);
    const auto current_castles = BuildIdMap(current.castles);
    for (const auto& castle : current.castles) {
        auto it = base_castles.find(castle.id);
        if (it == base_castles.end() || !AreEqual(castle, *it->second)) {
            delta.castles.push_back(castle);
        }
    }
    for (const auto& castle : base.castles) {
        if (current_castles.find(castle.id) == current_castles.end()) {
            delta.removed_castle_ids.push_back(castle.id);
        }
    }

    const auto base_dummies = BuildIdMap(base.fire_storm_dummies);
    const auto current_dummies = BuildIdMap(current.fire_storm_dummies);
    for (const auto& dummy : current.fire_storm_dummies) {
        auto it = base_dummies.find(dummy.id);
        if (it == base_dummies.end() || !AreEqual(dummy, *it->second)) {
            delta.fire_storm_dummies.push_back(dummy);
        }
    }
    for (const auto& dummy : base.fire_storm_dummies) {
        if (current_dummies.find(dummy.id) == current_dummies.end()) {
            delta.removed_fire_storm_dummy_ids.push_back(dummy.id);
        }
    }

    const auto base_casts = BuildIdMap(base.fire_storm_casts);
    const auto current_casts = BuildIdMap(current.fire_storm_casts);
    for (const auto& cast : current.fire_storm_casts) {
        auto it = base_casts.find(cast.id);
        if (it == base_casts.end() || !AreEqual(cast, *it->second)) {
            delta.fire_storm_casts.push_back(cast);
        }
    }
    for (const auto& cast : base.fire_storm_casts) {
        if (current_casts.find(cast.id) == current_casts.end()) {
            delta.removed_fire_storm_cast_ids.push_back(cast.id);
        }
    }

    const auto base_roots = BuildIdMap(base.earth_roots_groups);
    const auto current_roots = BuildIdMap(current.earth_roots_groups);
    for (const auto& group : current.earth_roots_groups) {
        auto it = base_roots.find(group.id);
        if (it == base_roots.end() || !AreEqual(group, *it->second)) {
            delta.earth_roots_groups.push_back(group);
        }
    }
    for (const auto& group : base.earth_roots_groups) {
        if (current_roots.find(group.id) == current_roots.end()) {
            delta.removed_earth_roots_group_ids.push_back(group.id);
        }
    }

    const auto base_hooks = BuildIdMap(base.grappling_hooks);
    const auto current_hooks = BuildIdMap(current.grappling_hooks);
    for (const auto& hook : current.grappling_hooks) {
        auto it = base_hooks.find(hook.id);
        if (it == base_hooks.end() || !AreEqual(hook, *it->second)) {
            delta.grappling_hooks.push_back(hook);
        }
    }
    for (const auto& hook : base.grappling_hooks) {
        if (current_hooks.find(hook.id) == current_hooks.end()) {
            delta.removed_grappling_hook_ids.push_back(hook.id);
        }
    }

    return delta;
}

std::optional<ServerSnapshotMessage> ApplyDeltaSnapshot(const ServerSnapshotMessage& base,
                                                        const ServerSnapshotMessage& delta) {
    if (!delta.is_delta || delta.base_snapshot_id != base.snapshot_id) {
        return std::nullopt;
    }

    ServerSnapshotMessage out = base;
    out.server_tick = delta.server_tick;
    out.snapshot_id = delta.snapshot_id;
    out.base_snapshot_id = 0;
    out.is_delta = false;
    out.simulation_time_seconds = delta.simulation_time_seconds;
    // Small, complete list of active casts, including an empty list on expiry.
    out.healing_fields = delta.healing_fields;
    out.breaches = delta.breaches;
    RemoveByIds(out.staff_orbs, delta.removed_staff_orb_ids);
    for (auto& orb : out.staff_orbs) orb.age += delta.simulation_time_seconds - base.simulation_time_seconds;
    for (const auto& orb : delta.staff_orbs) UpsertById(out.staff_orbs, orb);
    RemoveByIds(out.rolling_bands, delta.removed_rolling_band_ids);
    for (const auto& band : delta.rolling_bands) UpsertById(out.rolling_bands, band);
    out.time_remaining = delta.time_remaining;
    out.zone_enabled = delta.zone_enabled;
    out.shrink_tiles_per_second = delta.shrink_tiles_per_second;
    out.min_arena_radius_tiles = delta.min_arena_radius_tiles;
    out.arena_radius_tiles = delta.arena_radius_tiles;
    out.arena_radius_world = delta.arena_radius_world;
    out.arena_center_world_x = delta.arena_center_world_x;
    out.arena_center_world_y = delta.arena_center_world_y;
    out.start_countdown_ticks = delta.start_countdown_ticks;
    out.match_running = delta.match_running;
    out.match_finished = delta.match_finished;
    out.red_team_kills = delta.red_team_kills;
    out.blue_team_kills = delta.blue_team_kills;
    if (!delta.kill_timeline.empty()) out.kill_timeline = delta.kill_timeline;

    RemoveByIds(out.players, delta.removed_player_ids);
    for (const auto& player : delta.players) {
        if (player.frame_only) {
            auto it = std::find_if(out.players.begin(), out.players.end(),
                                   [&](const PlayerSnapshot& p) { return p.id == player.id; });
            if (it == out.players.end() || it->team != player.team) return std::nullopt;
            FrameFields(*it) = FrameFields(player);
        } else {
            UpsertById(out.players, player);
        }
    }

    RemoveByIds(out.runes, delta.removed_rune_ids);
    for (const auto& rune : delta.runes) {
        UpsertById(out.runes, rune);
    }

    RemoveByIds(out.projectiles, delta.removed_projectile_ids);
    const int flight_ticks = FlightTicks(base, delta);
    for (auto& projectile : out.projectiles) AdvanceFlight(projectile, flight_ticks);
    for (const auto& projectile : delta.projectiles) {
        UpsertById(out.projectiles, projectile);
    }

    RemoveByIds(out.fire_spirits, delta.removed_fire_spirit_ids);
    for (const auto& spirit : delta.fire_spirits) {
        UpsertById(out.fire_spirits, spirit);
    }

    RemoveByIds(out.fire_wave_segments, delta.removed_fire_wave_segment_ids);
    for (const auto& segment : delta.fire_wave_segments) {
        UpsertById(out.fire_wave_segments, segment);
    }

    RemoveByIds(out.embers_tile_modifiers, delta.removed_embers_tile_modifier_ids);
    for (const auto& modifier : delta.embers_tile_modifiers) {
        UpsertById(out.embers_tile_modifiers, modifier);
    }

    RemoveByIds(out.ice_walls, delta.removed_ice_wall_ids);
    for (const auto& wall : delta.ice_walls) {
        UpsertById(out.ice_walls, wall);
    }

    RemoveByIds(out.map_objects, delta.removed_map_object_ids);
    for (const auto& object : delta.map_objects) {
        UpsertById(out.map_objects, object);
    }
    RemoveByIds(out.castles, delta.removed_castle_ids);
    for (const auto& castle : delta.castles) {
        UpsertById(out.castles, castle);
    }
    RemoveByIds(out.fire_storm_dummies, delta.removed_fire_storm_dummy_ids);
    for (const auto& dummy : delta.fire_storm_dummies) {
        UpsertById(out.fire_storm_dummies, dummy);
    }
    RemoveByIds(out.fire_storm_casts, delta.removed_fire_storm_cast_ids);
    for (const auto& cast : delta.fire_storm_casts) {
        UpsertById(out.fire_storm_casts, cast);
    }
    RemoveByIds(out.earth_roots_groups, delta.removed_earth_roots_group_ids);
    for (const auto& group : delta.earth_roots_groups) {
        UpsertById(out.earth_roots_groups, group);
    }
    RemoveByIds(out.grappling_hooks, delta.removed_grappling_hook_ids);
    for (const auto& hook : delta.grappling_hooks) {
        UpsertById(out.grappling_hooks, hook);
    }

    out.removed_player_ids.clear();
    out.removed_rune_ids.clear();
    out.removed_projectile_ids.clear();
    out.removed_fire_spirit_ids.clear();
    out.removed_fire_wave_segment_ids.clear();
    out.removed_embers_tile_modifier_ids.clear();
    out.removed_ice_wall_ids.clear();
    out.removed_map_object_ids.clear();
    out.removed_castle_ids.clear();
    out.removed_fire_storm_dummy_ids.clear();
    out.removed_fire_storm_cast_ids.clear();
    out.removed_earth_roots_group_ids.clear();
    out.removed_grappling_hook_ids.clear();
    out.removed_rolling_band_ids.clear();
    return out;
}

int ViewerTeam(const ServerSnapshotMessage& state, int player_id) {
    for (const auto& player : state.players) {
        if (player.id == player_id) return player.team;
    }
    return -1;
}

void TrimSnapshotHistory(std::unordered_map<int, ServerSnapshotMessage>& history, int newest_snapshot_id) {
    const int min_snapshot_id = newest_snapshot_id - Constants::kNetworkSnapshotHistorySize;
    for (auto it = history.begin(); it != history.end();) {
        if (it->first < min_snapshot_id) {
            it = history.erase(it);
        } else {
            ++it;
        }
    }
}

}  // namespace

NetworkManager::NetworkManager(std::unique_ptr<INetworkTransport> transport)
    : transport_(transport != nullptr ? std::move(transport) : std::make_unique<ENetTransport>()) {}

NetworkManager::~NetworkManager() { Stop(); }

void NetworkManager::SetTransport(std::unique_ptr<INetworkTransport> transport) {
    Stop();
    transport_ = transport ? std::move(transport) : std::make_unique<ENetTransport>();
}

void NetworkManager::StartLocal() {
    Stop();
    is_host_ = connected_ = local_ = true;
    assigned_local_player_id_ = 0;
    last_debug_message_ = "local game";
}

bool NetworkManager::StartHost(const NetworkEndpoint& endpoint) {
    Stop();
    if (!transport_->StartHost(endpoint)) {
        last_debug_message_ = transport_->GetLastError();
        NetLog("[NET] Host start failed: %s", last_debug_message_.c_str());
        return false;
    }

    is_host_ = true;
    connected_ = true;
    assigned_local_player_id_ = 0;
    client_connection_state_ = ClientConnectionState::Idle;
    lobby_id_ = endpoint.lobby_id;
    last_debug_message_ = "host listening";
    NetLog("[NET] Host ready");
    return true;
}

bool NetworkManager::StartClient() {
    Stop();
    if (!transport_->StartClient()) {
        last_debug_message_ = transport_->GetLastError();
        NetLog("[NET] Client start failed: %s", last_debug_message_.c_str());
        return false;
    }

    is_host_ = false;
    connected_ = false;
    client_connection_state_ = ClientConnectionState::Disconnected;
    last_debug_message_ = "client initialized";
    return true;
}

bool NetworkManager::ConnectToHost(const NetworkEndpoint& endpoint) {
    if (transport_ == nullptr || !transport_->IsRunning() || is_host_) {
        return false;
    }

    assigned_local_player_id_ = -1;
    latest_lobby_state_.reset();
    latest_snapshot_.reset();
    client_snapshot_history_.clear();
    last_client_applied_snapshot_id_ = 0;
    client_received_lobby_state_ = false;
    pending_match_start_.reset();
    latest_map_transfer_begin_.reset();
    pending_map_transfer_chunks_.clear();
    latest_map_transfer_complete_.reset();
    client_connection_state_ = ClientConnectionState::ConnectingTransport;
    last_debug_message_ = "connecting transport";
    server_peer_id_ = 0;

    lobby_id_ = endpoint.lobby_id;
    connect_started_ms_ = last_packet_ms_ = transport_->GetTimeMilliseconds();
    if (!transport_->ConnectToHost(endpoint)) {
        client_connection_state_ = ClientConnectionState::Disconnected;
        last_debug_message_ = transport_->GetLastError();
    }
    return client_connection_state_ != ClientConnectionState::Disconnected;
}

void NetworkManager::Stop() {
    if (transport_ != nullptr) {
        transport_->Stop();
    }

    server_peer_id_ = 0;
    peers_.clear();
    lobby_id_ = 0;
    guest_limit_ = Constants::kNetworkMaxPlayers - 1;
    ResetRound(0);
    local_ = false;
    last_lobby_packet_.clear();
    lobby_revision_ = 0;
    latest_lobby_state_.reset();
    pending_match_start_.reset();
    client_received_lobby_state_ = false;

    is_host_ = false;
    connected_ = false;
    assigned_local_player_id_ = -1;
    next_remote_player_id_ = 1;
    client_connection_state_ = ClientConnectionState::Idle;
    last_debug_message_ = "stopped";
    last_received_snapshot_tick_ = -1;
    rate_window_bytes_sent_ = 0;
    rate_window_bytes_received_ = 0;
    rate_window_packets_sent_ = 0;
    rate_window_packets_received_ = 0;
    rate_window_reconciliation_corrections_ = 0;
    last_rate_update_ms_ = transport_ != nullptr ? transport_->GetTimeMilliseconds() : 0;
    telemetry_ = NetTelemetry{};
}

void NetworkManager::ResetRound(int match_id) {
    match_id_ = match_id;
    held_since_seq_ = -1;
    match_started_ms_ = transport_->GetTimeMilliseconds();
    finished_ = baseline_requested_ = false;
    final_snapshot_id_ = 0;
    last_received_snapshot_tick_ = -1;
    last_snapshot_ms_ = 0;
    host_snapshot_history_.clear();
    client_snapshot_history_.clear();
    last_client_applied_snapshot_id_ = 0;
    disconnected_remote_players_.clear();
    pending_host_moves_.clear();
    pending_host_actions_.clear();
    pending_host_chat_submits_.clear();
    latest_snapshot_.reset();
    pending_console_messages_.clear();
    pending_fire_spirit_launches_.clear();
    pending_fire_wave_starts_.clear();
    pending_arcane_puffs_.clear();
    latest_map_transfer_begin_.reset();
    pending_map_transfer_chunks_.clear();
    latest_map_transfer_complete_.reset();
    for (auto& [_, peer] : peers_) {
        peer.map_ready = peer.result_received = false;
        peer.result_retries = 0;
        peer.fast_result.clear();
        peer.last_move_seq = peer.last_action_seq = -1;
        peer.last_acked_snapshot_id = peer.last_keyframe_snapshot_id_sent = 0;
        peer.last_lobby_revision = -1;
    }
}

void NetworkManager::EnterLobby() {
    if (!is_host_) return;
    if (match_id_ != 0) {
        BroadcastPacket(binary::EncodeSessionPacket({binary::SessionCode::ReturnToLobby, match_id_}),
                        NetworkPacketReliability::Reliable, kChannelReliable, false);
    }
    ResetRound(0);
}

void NetworkManager::NotifyMapReady() {
    if (is_host_ || !connected_) return;
    SendPacketToPeer(server_peer_id_, binary::EncodeSessionPacket({binary::SessionCode::MapReady, match_id_}),
                     NetworkPacketReliability::Reliable, kChannelReliable, false);
}

bool NetworkManager::AllMapsReady() const {
    return std::all_of(peers_.begin(), peers_.end(), [](const auto& pair) {
        return !pair.second.joined || pair.second.map_ready;
    });
}

uint32_t NetworkManager::SnapshotAgeMs() const {
    if (!last_client_applied_snapshot_id_ || finished_ || !connected_) return 0;
    return transport_->GetTimeMilliseconds() - last_snapshot_ms_;
}

bool NetworkManager::AwaitingResults() const {
    return is_host_ && finished_ && std::any_of(peers_.begin(), peers_.end(), [](const auto& pair) {
        return pair.second.joined && !pair.second.result_received;
    });
}

void NetworkManager::SetGuestLimit(int guests) {
    guest_limit_ = std::clamp(guests, 0, Constants::kNetworkMaxPlayers - 1);
}

bool NetworkManager::HasPeers() const {
    return std::any_of(peers_.begin(), peers_.end(), [](const auto& pair) { return pair.second.joined; });
}

void NetworkManager::FailClient(const std::string& message) {
    connected_ = false;
    server_peer_id_ = 0;
    client_connection_state_ = ClientConnectionState::Disconnected;
    last_debug_message_ = message;
    transport_->Stop();
}

void NetworkManager::AcceptAck(PeerInfo& peer, int snapshot_id) {
    // Never use a future ID as a delta base. A very late reliable baseline ACK
    // can arrive after it has left the history, in which case we refresh it.
    if (snapshot_id > peer.last_acked_snapshot_id &&
        (host_snapshot_history_.count(snapshot_id) || snapshot_id == peer.last_keyframe_snapshot_id_sent))
        peer.last_acked_snapshot_id = snapshot_id;
}

void NetworkManager::SetLocalPlayerName(const std::string& player_name) { local_player_name_ = player_name; }

void NetworkManager::ReceiveSnapshot(const uint8_t* payload, size_t size) {
    auto snapshot = binary::DecodeSnapshotPayload(payload, size);
    if (!snapshot) {
        ++telemetry_.dropped_snapshots_total;
        last_debug_message_ = "Invalid world update.";
        return;
    }
    if (finished_ || snapshot->match_id != match_id_ || snapshot->snapshot_id <= last_client_applied_snapshot_id_ ||
        snapshot->server_tick < last_received_snapshot_tick_) {
        ++telemetry_.stale_snapshots_total;
        return;
    }

    if (snapshot->is_delta) {
        ++telemetry_.delta_snapshots_received_total;
        const auto base = client_snapshot_history_.find(snapshot->base_snapshot_id);
        if (base == client_snapshot_history_.end()) {
            ++telemetry_.dropped_delta_missing_base_total;
            if (!baseline_requested_ && server_peer_id_) {
                baseline_requested_ = SendPacketToPeer(server_peer_id_, binary::EncodeSessionPacket(
                    {binary::SessionCode::NeedBaseline, match_id_, last_client_applied_snapshot_id_}),
                    NetworkPacketReliability::Reliable, kChannelReliable, false);
            }
            return;
        }
        snapshot = ApplyDeltaSnapshot(base->second, *snapshot);
        if (!snapshot) return;
    } else {
        ++telemetry_.keyframe_snapshots_received_total;
        baseline_requested_ = false;
        if (server_peer_id_ && !snapshot->match_finished) {
            SendPacketToPeer(server_peer_id_, binary::EncodeSessionPacket(
                {binary::SessionCode::BaselineReceived, match_id_, snapshot->snapshot_id}),
                NetworkPacketReliability::Reliable, kChannelReliable, false);
        }
    }

    const uint32_t now = transport_->GetTimeMilliseconds();
    const int id = snapshot->snapshot_id;
    if (last_client_applied_snapshot_id_) {
        telemetry_.last_snapshot_gap_ms = now - last_snapshot_ms_;
        telemetry_.longest_snapshot_gap_ms = std::max(telemetry_.longest_snapshot_gap_ms,
                                                       telemetry_.last_snapshot_gap_ms);
        telemetry_.dropped_snapshots_total += id - last_client_applied_snapshot_id_ - 1;
    }
    last_snapshot_ms_ = now;
    last_received_snapshot_tick_ = snapshot->server_tick;
    last_client_applied_snapshot_id_ = id;
    finished_ = snapshot->match_finished;
    if (finished_ && server_peer_id_) {
        SendPacketToPeer(server_peer_id_, binary::EncodeSessionPacket(
            {binary::SessionCode::ResultReceived, match_id_, id}), NetworkPacketReliability::Reliable,
            kChannelReliable, false);
    }
    client_snapshot_history_[id] = *snapshot;
    TrimSnapshotHistory(client_snapshot_history_, id);
    latest_snapshot_ = std::move(snapshot);
}

void NetworkManager::Poll() {
    if (transport_ == nullptr || !transport_->IsRunning()) {
        return;
    }

    NetworkEvent event;
    while (transport_->PollEvent(&event)) {
        switch (event.type) {
            case NetworkEventType::Connected: {
                if (is_host_) {
                    peers_[event.peer_id].connected_ms = transport_->GetTimeMilliseconds();
                } else {
                    server_peer_id_ = event.peer_id;
                    connected_ = true;
                    client_connection_state_ = ClientConnectionState::WaitingJoinAck;
                    last_debug_message_ = "transport connected, waiting join_ack";
                    SendPacketToPeer(server_peer_id_, binary::EncodeJoinPacket(local_player_name_, lobby_id_),
                                     NetworkPacketReliability::Reliable, kChannelReliable, false);
                    NetLog("[NET] Waiting for lobby admission");
                }
                break;
            }
            case NetworkEventType::Received: {
                binary::DecodedPacketHeader header;
                if (!binary::DecodePacketHeader(event.payload.data(), event.payload.size(), header)) {
                    NetLog("[NET] Dropped malformed packet (%zu bytes)", event.payload.size());
                    break;
                }
                if (is_host_ && (!peers_.count(event.peer_id) || peers_.at(event.peer_id).rejected)) break;
                using Code = binary::SessionCode;
                const auto reject = [&](Code code) {
                    SendPacketToPeer(event.peer_id, binary::EncodeSessionPacket({code}),
                                     NetworkPacketReliability::Reliable, kChannelReliable, false);
                    // Allow time for the reason to arrive before closing. Some
                    // transports deliver the close callback before queued data.
                    auto& peer = peers_.at(event.peer_id);
                    peer.rejected = true;
                    peer.connected_ms = transport_->GetTimeMilliseconds();
                };
                if (!header.version_ok) {
                    if (is_host_) {
                        if (!peers_.at(event.peer_id).joined) reject(Code::Incompatible);
                    } else FailClient("Incompatible game versions. Update both games.");
                    break;
                }

                if (is_host_) {
                    auto it = peers_.find(event.peer_id);
                    if (it == peers_.end() || event.payload.size() > 8192) break;
                    PeerInfo& peer = it->second;
                    if (!peer.joined && header.type != binary::PacketType::Join) break;
                    switch (header.type) {
                        case binary::PacketType::Join: {
                            if (peer.joined) break;
                            const auto request = binary::DecodeJoinPayload(header.payload, header.payload_size);
                            if (!request || request->lobby_id != lobby_id_ || request->name.empty() ||
                                request->name.size() > 64 || std::any_of(request->name.begin(), request->name.end(),
                                                                         [](unsigned char c) { return c < 32; })) {
                                reject(Code::InvalidJoin);
                            } else if (request->build != OganBuildId()) {
                                reject(Code::Incompatible);
                            } else if (match_id_ != 0) {
                                reject(Code::AlreadyPlaying);
                            } else if (static_cast<int>(GetRemotePlayers().size()) >= guest_limit_) {
                                reject(Code::Full);
                            } else {
                                peer.name = request->name;
                                peer.player_id = next_remote_player_id_++;
                                peer.joined = true;
                                SendPacketToPeer(event.peer_id, binary::EncodeJoinAckPacket(peer.player_id),
                                                 NetworkPacketReliability::Reliable, kChannelReliable, false);
                                NetLog("[NET] Guest admitted, seat %d", peer.player_id);
                            }
                            break;
                        }
                        case binary::PacketType::Session: {
                            const auto signal = binary::DecodeSessionPayload(header.payload, header.payload_size);
                            if (!signal || signal->match_id != match_id_) break;
                            if (signal->code == Code::BaselineReceived &&
                                signal->snapshot_id == peer.last_keyframe_snapshot_id_sent) {
                                AcceptAck(peer, signal->snapshot_id);
                            } else if (signal->code == Code::NeedBaseline && finished_) {
                                // No further regular updates follow a result. Recover a
                                // missing base once, using this peer's visibility mask.
                                if (!peer.result_received && peer.last_keyframe_snapshot_id_sent != final_snapshot_id_) {
                                    const auto& final = host_snapshot_history_.at(final_snapshot_id_);
                                    const auto packet = binary::EncodeSnapshotPacket(final, ViewerTeam(final, peer.player_id));
                                    if (SendPacketToPeer(event.peer_id, packet, NetworkPacketReliability::Reliable,
                                                         kChannelReliable, true)) {
                                        ++telemetry_.keyframe_snapshots_sent_total;
                                        peer.last_keyframe_snapshot_id_sent = final_snapshot_id_;
                                        peer.fast_result.clear();
                                    }
                                }
                            } else if (signal->code == Code::NeedBaseline &&
                                       signal->snapshot_id >= peer.last_keyframe_snapshot_id_sent &&
                                       host_snapshot_history_.count(signal->snapshot_id)) {
                                peer.last_keyframe_snapshot_id_sent = peer.last_acked_snapshot_id = 0;
                            } else if (signal->code == Code::MapReady) {
                                peer.map_ready = true;
                                peer.last_input_ms = transport_->GetTimeMilliseconds();
                            } else if (signal->code == Code::ResultReceived && finished_ &&
                                       signal->snapshot_id == final_snapshot_id_) {
                                peer.result_received = true;
                                peer.fast_result.clear();
                            }
                            break;
                        }
                        case binary::PacketType::ClientMove: {
                            auto move = binary::DecodeClientMovePayload(header.payload, header.payload_size);
                            if (!move || finished_ || move->match_id != match_id_ || move->player_id != peer.player_id ||
                                move->seq <= peer.last_move_seq || move->held_since_seq > move->seq ||
                                std::abs(move->move_x) > 1.01f ||
                                std::abs(move->move_y) > 1.01f || std::abs(move->aim_x) > 1e6f ||
                                std::abs(move->aim_y) > 1e6f) {
                                ++telemetry_.ignored_inputs_total;
                                break;
                            }
                            AcceptAck(peer, move->last_received_snapshot_id);
                            peer.last_input_ms = transport_->GetTimeMilliseconds();
                            peer.last_move_seq = move->seq;
                            pending_host_moves_.push_back(*move);
                            break;
                        }
                        case binary::PacketType::ClientAction: {
                            auto action = binary::DecodeClientActionPayload(header.payload, header.payload_size);
                            if (!action || finished_ || action->match_id != match_id_ ||
                                action->player_id != peer.player_id || action->seq <= peer.last_action_seq ||
                                std::abs(action->aim_x) > 1e6f || std::abs(action->aim_y) > 1e6f) {
                                ++telemetry_.ignored_inputs_total;
                                break;
                            }
                            AcceptAck(peer, action->last_received_snapshot_id);
                            peer.last_action_seq = action->seq;
                            pending_host_actions_.push_back(std::move(*action));
                            break;
                        }
                        case binary::PacketType::ChatSubmit: {
                            auto message = binary::DecodeChatSubmitPayload(header.payload, header.payload_size);
                            if (message && message->text.size() <= 512) {
                                message->sender_player_id = peer.player_id;
                                pending_host_chat_submits_.push_back(std::move(*message));
                            }
                            break;
                        }
                        default: break;
                    }
                } else {
                    if (event.peer_id != server_peer_id_) break;
                    last_packet_ms_ = transport_->GetTimeMilliseconds();
                    switch (header.type) {
                        case binary::PacketType::Session: {
                            const auto signal = binary::DecodeSessionPayload(header.payload, header.payload_size);
                            if (!signal) break;
                            switch (signal->code) {
                                case Code::Incompatible: FailClient("Incompatible game versions. Update both games."); break;
                                case Code::Full: FailClient("This lobby is full."); break;
                                case Code::AlreadyPlaying: FailClient("This match has already started."); break;
                                case Code::InvalidJoin: FailClient("Check your player name and try again."); break;
                                case Code::ServerClosing: FailClient("The host closed the room."); break;
                                case Code::ReturnToLobby:
                                    // Keep the result available until the guest closes the statistics.
                                    if (signal->match_id == match_id_) finished_ = true;
                                    break;
                                default: break;
                            }
                            break;
                        }
                        case binary::PacketType::JoinAck: {
                            const auto player_id = binary::DecodeJoinAckPayload(header.payload, header.payload_size);
                            if (!player_id.has_value()) {
                                break;
                            }
                            assigned_local_player_id_ = *player_id;
                            client_connection_state_ =
                                client_received_lobby_state_ ? ClientConnectionState::ReadyInLobby
                                                             : ClientConnectionState::WaitingLobbyState;
                            last_debug_message_ =
                                client_received_lobby_state_ ? "join_ack + lobby_state received" : "join_ack received";
                            NetLog("[NET] Client received join_ack player_id=%d", assigned_local_player_id_);
                            break;
                        }
                        case binary::PacketType::Snapshot: {
                            ReceiveSnapshot(header.payload, header.payload_size);
                            break;
                        }
                        case binary::PacketType::LobbyState: {
                            auto lobby = binary::DecodeLobbyStatePayload(header.payload, header.payload_size);
                            if (!lobby) break;
                            if (latest_lobby_state_ && lobby->preview_png_bytes.empty() &&
                                latest_lobby_state_->preview_generation == lobby->preview_generation &&
                                latest_lobby_state_->selected_map_key == lobby->selected_map_key)
                                lobby->preview_png_bytes = std::move(latest_lobby_state_->preview_png_bytes);
                            latest_lobby_state_ = std::move(lobby);
                            client_received_lobby_state_ = true;
                            if (assigned_local_player_id_ >= 0) {
                                client_connection_state_ = ClientConnectionState::ReadyInLobby;
                                last_debug_message_ = "lobby_state received";
                            } else if (connected_) {
                                client_connection_state_ = ClientConnectionState::WaitingJoinAck;
                                last_debug_message_ = "lobby_state received before join_ack";
                            }
                            if (latest_lobby_state_.has_value()) {
                                NetLog("[NET] Client received lobby_state with %zu players",
                                       latest_lobby_state_->players.size());
                            }
                            break;
                        }
                        case binary::PacketType::MatchStart: {
                            const auto match_start =
                                binary::DecodeMatchStartPayload(header.payload, header.payload_size);
                            if (match_start && match_start->start && match_start->transfer_id > match_id_) {
                                ResetRound(match_start->transfer_id);
                                pending_match_start_ = *match_start;
                                NetLog("[NET] Client received match_start");
                            }
                            break;
                        }
                        case binary::PacketType::MapTransferBegin: {
                            latest_map_transfer_begin_ =
                                binary::DecodeMapTransferBeginPayload(header.payload, header.payload_size);
                            break;
                        }
                        case binary::PacketType::MapTransferChunk: {
                            auto chunk = binary::DecodeMapTransferChunkPayload(header.payload, header.payload_size);
                            if (chunk.has_value()) {
                                pending_map_transfer_chunks_.push_back(std::move(*chunk));
                            }
                            break;
                        }
                        case binary::PacketType::MapTransferComplete: {
                            latest_map_transfer_complete_ =
                                binary::DecodeMapTransferCompletePayload(header.payload, header.payload_size);
                            break;
                        }
                        case binary::PacketType::ConsoleMessage: {
                            auto message = binary::DecodeConsoleMessagePayload(header.payload, header.payload_size);
                            if (message.has_value()) {
                                pending_console_messages_.push_back(std::move(*message));
                            }
                            break;
                        }
                        case binary::PacketType::FireSpiritLaunch: {
                            auto message = binary::DecodeFireSpiritLaunchPayload(header.payload, header.payload_size);
                            if (message.has_value()) {
                                pending_fire_spirit_launches_.push_back(std::move(*message));
                            }
                            break;
                        }
                        case binary::PacketType::FireWaveStart: {
                            auto message = binary::DecodeFireWaveStartPayload(header.payload, header.payload_size);
                            if (message.has_value()) {
                                pending_fire_wave_starts_.push_back(std::move(*message));
                            }
                            break;
                        }
                        case binary::PacketType::ArcanePuff: {
                            if (auto message = binary::DecodeArcanePuffPayload(header.payload, header.payload_size)) {
                                pending_arcane_puffs_.push_back(*message);
                            }
                            break;
                        }
                        default:
                            break;
                    }
                }

                RegisterIncomingPacket(event.payload.size(), header.type == binary::PacketType::Snapshot);
                break;
            }
            case NetworkEventType::Disconnected: {
                if (is_host_) {
                    NetLog("[NET] Guest disconnected");
                    const auto it = peers_.find(event.peer_id);
                    if (it != peers_.end()) {
                        if (it->second.joined)
                            disconnected_remote_players_.push_back({it->second.player_id, it->second.name});
                        peers_.erase(it);
                    }
                } else {
                    FailClient(event.closed_by_peer ? "The host closed the room." : "Lost connection to the host.");
                }
                break;
            }
        }
    }
    const uint32_t now = transport_->GetTimeMilliseconds();
    if (is_host_) {
        for (auto it = peers_.begin(); it != peers_.end();) {
            auto& peer = it->second;
            // A short duplicate on the realtime channel can beat a reliable
            // retransmission or older queued events. Stop as soon as acknowledged.
            if (finished_ && !peer.fast_result.empty() && peer.result_retries < 2 &&
                now - peer.last_result_ms >= 50u * (peer.result_retries + 1)) {
                if (SendPacketToPeer(it->first, peer.fast_result, NetworkPacketReliability::Unreliable,
                                     kChannelRealtime, true)) ++telemetry_.delta_snapshots_sent_total;
                peer.last_result_ms = now;
                ++peer.result_retries;
            }
            const bool join_timeout = !peer.joined && now - peer.connected_ms >=
                                      (peer.rejected ? 1500u : Constants::kNetworkJoinTimeoutMs);
            const bool map_timeout = peer.joined && match_id_ && !peer.map_ready &&
                                     now - match_started_ms_ >= Constants::kNetworkMapTimeoutMs;
            // During play even an idle client sends a move every tick. ENet's
            // exponential retry timer alone can miss the intended deadline.
            const bool silent = peer.map_ready && match_id_ && !finished_ &&
                                now - peer.last_input_ms >= Constants::kNetworkSilenceTimeoutMs;
            if (join_timeout || map_timeout || silent) {
                if (peer.joined) disconnected_remote_players_.push_back({peer.player_id, peer.name});
                transport_->Disconnect(it->first);
                it = peers_.erase(it);
            } else {
                ++it;
            }
        }
    } else if (client_connection_state_ != ClientConnectionState::Disconnected &&
               client_connection_state_ != ClientConnectionState::ReadyInLobby &&
               now - connect_started_ms_ >= Constants::kNetworkJoinTimeoutMs) {
        FailClient("Could not join in time. Refresh the list and try again.");
    } else if (connected_ && match_id_ && !finished_ &&
               (SnapshotAgeMs() >= Constants::kNetworkSilenceTimeoutMs ||
                now - last_packet_ms_ >= Constants::kNetworkMapTimeoutMs)) {
        FailClient("The host stopped sending match data.");
    }
    UpdateRateTelemetry();
}

bool NetworkManager::IsHost() const { return is_host_; }

bool NetworkManager::IsConnected() const {
    if (is_host_) {
        return local_ || (transport_ != nullptr && transport_->IsRunning());
    }
    return connected_;
}

ClientConnectionState NetworkManager::GetClientConnectionState() const { return client_connection_state_; }

bool NetworkManager::HasReceivedJoinAck() const { return assigned_local_player_id_ >= 0; }

bool NetworkManager::HasReceivedLobbyState() const { return client_received_lobby_state_; }

const std::string& NetworkManager::GetLastDebugMessage() const { return last_debug_message_; }

void NetworkManager::SendClientMove(const ClientMoveMessage& message) {
    if (is_host_ || server_peer_id_ == 0) {
        return;
    }
    ClientMoveMessage outbound = message;
    outbound.held_since_seq = held_since_seq_;
    outbound.match_id = match_id_;
    outbound.last_received_snapshot_id = last_client_applied_snapshot_id_;
    SendPacketToPeer(server_peer_id_, binary::EncodeClientMovePacket(outbound), NetworkPacketReliability::Unreliable,
                     kChannelRealtime, false);
}

void NetworkManager::SendClientAction(const ClientActionMessage& message) {
    if (is_host_ || server_peer_id_ == 0) {
        return;
    }
    if (!message.primary_held || message.cancel_primary) held_since_seq_ = -1;
    else if (message.primary_pressed) held_since_seq_ = message.seq;
    ClientActionMessage outbound = message;
    outbound.match_id = match_id_;
    outbound.last_received_snapshot_id = last_client_applied_snapshot_id_;
    SendPacketToPeer(server_peer_id_, binary::EncodeClientActionPacket(outbound), NetworkPacketReliability::Reliable,
                     kChannelReliable, false);
}

std::vector<ClientMoveMessage> NetworkManager::ConsumeHostMoveInputs() {
    std::vector<ClientMoveMessage> out;
    out.swap(pending_host_moves_);
    return out;
}

std::vector<ClientActionMessage> NetworkManager::ConsumeHostActionInputs() {
    std::vector<ClientActionMessage> out;
    out.swap(pending_host_actions_);
    return out;
}

void NetworkManager::BroadcastSnapshot(const ServerSnapshotMessage& message) {
    if (!is_host_ || finished_ || !HasPeers()) return;

    ServerSnapshotMessage full = message;
    full.match_id = match_id_;
    if (full.snapshot_id <= 0) {
        full.snapshot_id = full.server_tick;
    }
    if (full.snapshot_id <= 0) {
        return;
    }
    full.base_snapshot_id = 0;
    full.is_delta = false;
    full.removed_player_ids.clear();
    full.removed_rune_ids.clear();
    full.removed_projectile_ids.clear();
    full.removed_ice_wall_ids.clear();
    full.removed_map_object_ids.clear();

    host_snapshot_history_[full.snapshot_id] = full;
    TrimSnapshotHistory(host_snapshot_history_, full.snapshot_id);

    // Group guests by acknowledged baseline and visibility. With a clean
    // connection all seven guests can usually share one encoded delta.
    const bool has_hidden = std::any_of(full.players.begin(), full.players.end(),
                                        [](const auto& p) { return p.opponent_opacity == 0; });
    std::map<std::pair<int, int>, std::vector<uint8_t>> packets;
    for (auto& [peer_id, peer] : peers_) {
        if (!peer.joined) continue;
        const int team = has_hidden ? ViewerTeam(full, peer.player_id) : -1;
        const auto base = host_snapshot_history_.find(peer.last_acked_snapshot_id);
        const bool need_baseline = !peer.last_keyframe_snapshot_id_sent || base == host_snapshot_history_.end() ||
                                   base->first >= full.snapshot_id;
        // The initial checkpoint travels reliably behind the map. Do not send
        // another copy every tick while the first one is still in flight.
        if (!full.match_finished && peer.last_keyframe_snapshot_id_sent > peer.last_acked_snapshot_id) continue;
        auto& packet = packets[{need_baseline ? 0 : base->first, team}];
        if (packet.empty()) {
            packet = need_baseline ? binary::EncodeSnapshotPacket(full, team)
                                   : binary::EncodeSnapshotPacket(BuildDeltaSnapshot(base->second, full), team);
        }
        if (need_baseline) {
            if (SendPacketToPeer(peer_id, packet, NetworkPacketReliability::Reliable, kChannelReliable, true)) {
                ++telemetry_.keyframe_snapshots_sent_total;
                peer.last_keyframe_snapshot_id_sent = full.snapshot_id;
            }
        } else {
            // The final update is reliable, but an acknowledged base also works
            // here. Seven simultaneous full states could overflow a home uplink.
            const auto reliability = full.match_finished ? NetworkPacketReliability::Reliable
                                                         : NetworkPacketReliability::Unreliable;
            const auto channel = full.match_finished ? kChannelReliable : kChannelRealtime;
            if (SendPacketToPeer(peer_id, packet, reliability, channel, true))
                ++telemetry_.delta_snapshots_sent_total;
            if (full.match_finished && packet.size() <= 3 * 1200) {
                peer.fast_result = packet;
                peer.last_result_ms = transport_->GetTimeMilliseconds();
            }
        }
    }
    if (full.match_finished) final_snapshot_id_ = full.snapshot_id;
    finished_ = full.match_finished;
}

std::optional<ServerSnapshotMessage> NetworkManager::ConsumeLatestSnapshot() {
    auto out = std::move(latest_snapshot_);
    latest_snapshot_.reset();
    return out;
}

void NetworkManager::BroadcastLobbyState(const LobbyStateMessage& message) {
    if (!is_host_) {
        return;
    }
    LobbyStateMessage summary = message;
    summary.preview_png_bytes.clear();
    auto compact = binary::EncodeLobbyStatePacket(summary);
    if (compact != last_lobby_packet_) {
        last_lobby_packet_ = std::move(compact);
        ++lobby_revision_;
    }
    std::vector<uint8_t> with_preview;
    for (auto& [id, peer] : peers_) {
        if (!peer.joined) continue;
        const bool send_preview = peer.last_preview_generation != message.preview_generation &&
                                  !message.preview_png_bytes.empty();
        if (!send_preview && peer.last_lobby_revision == lobby_revision_) continue;
        if (send_preview && with_preview.empty()) with_preview = binary::EncodeLobbyStatePacket(message);
        if (SendPacketToPeer(id, send_preview ? with_preview : last_lobby_packet_,
                             NetworkPacketReliability::Reliable, kChannelReliable, false)) {
            if (send_preview) peer.last_preview_generation = message.preview_generation;
            peer.last_lobby_revision = lobby_revision_;
        }
    }
}

std::optional<LobbyStateMessage> NetworkManager::ConsumeLobbyState() {
    auto out = std::move(latest_lobby_state_);
    latest_lobby_state_.reset();
    return out;
}

void NetworkManager::BroadcastMatchStart(const MatchStartMessage& message) {
    if (!is_host_) {
        return;
    }
    ResetRound(message.transfer_id);
    BroadcastPacket(binary::EncodeMatchStartPacket(message), NetworkPacketReliability::Reliable, kChannelReliable,
                    false);
}

std::optional<MatchStartMessage> NetworkManager::ConsumeMatchStart() {
    auto out = pending_match_start_;
    pending_match_start_.reset();
    return out;
}

void NetworkManager::SendChatSubmit(const ChatSubmitMessage& message) {
    if (is_host_ || !connected_ || server_peer_id_ == 0) {
        return;
    }
    SendPacketToPeer(server_peer_id_, binary::EncodeChatSubmitPacket(message), NetworkPacketReliability::Reliable,
                     kChannelReliable, false);
}

std::vector<ChatSubmitMessage> NetworkManager::ConsumeHostChatSubmits() {
    std::vector<ChatSubmitMessage> out;
    out.swap(pending_host_chat_submits_);
    return out;
}

void NetworkManager::BroadcastConsoleMessage(const ConsoleMessageNet& message) {
    if (!is_host_) {
        return;
    }
    BroadcastPacket(binary::EncodeConsoleMessagePacket(message), NetworkPacketReliability::Reliable, kChannelReliable,
                    false);
}

void NetworkManager::SendConsoleMessageToPlayer(int player_id, const ConsoleMessageNet& message) {
    if (!is_host_) {
        return;
    }
    for (const auto& [peer, info] : peers_) {
        if (info.player_id == player_id) {
            SendPacketToPeer(peer, binary::EncodeConsoleMessagePacket(message), NetworkPacketReliability::Reliable,
                             kChannelReliable, false);
            return;
        }
    }
}

std::vector<ConsoleMessageNet> NetworkManager::ConsumeConsoleMessages() {
    std::vector<ConsoleMessageNet> out;
    out.swap(pending_console_messages_);
    return out;
}

void NetworkManager::BroadcastFireSpiritLaunch(const FireSpiritLaunchMessage& message) {
    if (!is_host_) {
        return;
    }
    BroadcastPacket(binary::EncodeFireSpiritLaunchPacket(message), NetworkPacketReliability::Reliable, kChannelReliable,
                    false);
}

std::vector<FireSpiritLaunchMessage> NetworkManager::ConsumeFireSpiritLaunches() {
    std::vector<FireSpiritLaunchMessage> out;
    out.swap(pending_fire_spirit_launches_);
    return out;
}

void NetworkManager::BroadcastFireWaveStart(const FireWaveStartMessage& message) {
    if (!is_host_) {
        return;
    }
    BroadcastPacket(binary::EncodeFireWaveStartPacket(message), NetworkPacketReliability::Reliable, kChannelReliable,
                    false);
}

std::vector<FireWaveStartMessage> NetworkManager::ConsumeFireWaveStarts() {
    std::vector<FireWaveStartMessage> out;
    out.swap(pending_fire_wave_starts_);
    return out;
}

void NetworkManager::BroadcastArcanePuff(const ArcanePuffMessage& message) {
    if (!is_host_) return;
    BroadcastPacket(binary::EncodeArcanePuffPacket(message), NetworkPacketReliability::Reliable, kChannelReliable, false);
}

std::vector<ArcanePuffMessage> NetworkManager::ConsumeArcanePuffs() {
    std::vector<ArcanePuffMessage> out;
    out.swap(pending_arcane_puffs_);
    return out;
}

void NetworkManager::BroadcastMapTransferBegin(const MapTransferBeginMessage& message) {
    if (!is_host_) {
        return;
    }
    BroadcastPacket(binary::EncodeMapTransferBeginPacket(message), NetworkPacketReliability::Reliable,
                    kChannelReliable, false);
}

void NetworkManager::BroadcastMapTransferChunk(const MapTransferChunkMessage& message) {
    if (!is_host_) {
        return;
    }
    BroadcastPacket(binary::EncodeMapTransferChunkPacket(message), NetworkPacketReliability::Reliable,
                    kChannelReliable, false);
}

void NetworkManager::BroadcastMapTransferComplete(const MapTransferCompleteMessage& message) {
    if (!is_host_) {
        return;
    }
    BroadcastPacket(binary::EncodeMapTransferCompletePacket(message), NetworkPacketReliability::Reliable,
                    kChannelReliable, false);
}

std::optional<MapTransferBeginMessage> NetworkManager::ConsumeMapTransferBegin() {
    auto out = latest_map_transfer_begin_;
    latest_map_transfer_begin_.reset();
    return out;
}

std::vector<MapTransferChunkMessage> NetworkManager::ConsumeMapTransferChunks() {
    std::vector<MapTransferChunkMessage> out;
    out.swap(pending_map_transfer_chunks_);
    return out;
}

std::optional<MapTransferCompleteMessage> NetworkManager::ConsumeMapTransferComplete() {
    auto out = latest_map_transfer_complete_;
    latest_map_transfer_complete_.reset();
    return out;
}

int NetworkManager::GetAssignedLocalPlayerId() const { return assigned_local_player_id_; }

std::vector<RemotePlayerInfo> NetworkManager::GetRemotePlayers() const {
    std::vector<RemotePlayerInfo> result;
    for (const auto& [_, peer] : peers_) {
        if (peer.joined) result.push_back({peer.player_id, peer.name});
    }
    std::sort(result.begin(), result.end(), [](const auto& a, const auto& b) { return a.player_id < b.player_id; });
    return result;
}

std::vector<RemotePlayerInfo> NetworkManager::ConsumeDisconnectedRemotePlayers() {
    std::vector<RemotePlayerInfo> result;
    result.swap(disconnected_remote_players_);
    return result;
}

const NetTelemetry& NetworkManager::GetTelemetry() const { return telemetry_; }

void NetworkManager::AddReconciliationCorrection() {
    telemetry_.reconciliation_corrections_total += 1;
    rate_window_reconciliation_corrections_ += 1;
}

bool NetworkManager::SendPacketToPeer(NetworkPeerId peer_id, const std::vector<uint8_t>& packet_data,
                                      NetworkPacketReliability reliability, uint8_t channel, bool is_snapshot) {
    if (!peer_id || packet_data.empty() || !transport_->SendPacket(peer_id, packet_data, reliability, channel)) {
        telemetry_.send_failures_total++;
        return false;
    }
    RegisterOutgoingPacket(packet_data.size(), is_snapshot);
    return true;
}

void NetworkManager::BroadcastPacket(const std::vector<uint8_t>& packet_data, NetworkPacketReliability reliability,
                                     uint8_t channel, bool is_snapshot) {
    // Pending or rejected connections must never receive match data.
    for (const auto& [id, peer] : peers_) {
        if (peer.joined) SendPacketToPeer(id, packet_data, reliability, channel, is_snapshot);
    }
}

void NetworkManager::RegisterOutgoingPacket(size_t bytes, bool is_snapshot) {
    telemetry_.bytes_sent_total += static_cast<uint64_t>(bytes);
    telemetry_.packets_sent_total += 1;
    rate_window_bytes_sent_ += static_cast<uint64_t>(bytes);
    rate_window_packets_sent_ += 1;
    if (is_snapshot) {
        telemetry_.snapshot_bytes_sent_total += static_cast<uint64_t>(bytes);
        telemetry_.snapshots_sent_total += 1;
        telemetry_.average_snapshot_bytes_sent =
            static_cast<float>(telemetry_.snapshot_bytes_sent_total) /
            static_cast<float>(std::max<uint64_t>(1, telemetry_.snapshots_sent_total));
    }
}

void NetworkManager::RegisterIncomingPacket(size_t bytes, bool is_snapshot) {
    telemetry_.bytes_received_total += static_cast<uint64_t>(bytes);
    telemetry_.packets_received_total += 1;
    rate_window_bytes_received_ += static_cast<uint64_t>(bytes);
    rate_window_packets_received_ += 1;
    if (is_snapshot) {
        telemetry_.snapshot_bytes_received_total += static_cast<uint64_t>(bytes);
        telemetry_.snapshots_received_total += 1;
        telemetry_.average_snapshot_bytes_received =
            static_cast<float>(telemetry_.snapshot_bytes_received_total) /
            static_cast<float>(std::max<uint64_t>(1, telemetry_.snapshots_received_total));
    }
}

void NetworkManager::UpdateRateTelemetry() {
    const uint32_t now = transport_ != nullptr ? transport_->GetTimeMilliseconds() : 0;
    if (last_rate_update_ms_ == 0) {
        last_rate_update_ms_ = now;
        return;
    }
    const uint32_t elapsed_ms = now - last_rate_update_ms_;
    if (elapsed_ms < 1000) {
        return;
    }

    const float elapsed_seconds = static_cast<float>(elapsed_ms) / 1000.0f;
    telemetry_.bytes_per_sec_up = static_cast<float>(rate_window_bytes_sent_) / elapsed_seconds;
    telemetry_.bytes_per_sec_down = static_cast<float>(rate_window_bytes_received_) / elapsed_seconds;
    telemetry_.packets_per_sec_up = static_cast<float>(rate_window_packets_sent_) / elapsed_seconds;
    telemetry_.packets_per_sec_down = static_cast<float>(rate_window_packets_received_) / elapsed_seconds;
    telemetry_.reconciliation_corrections_per_sec =
        static_cast<float>(rate_window_reconciliation_corrections_) / elapsed_seconds;

    rate_window_bytes_sent_ = 0;
    rate_window_bytes_received_ = 0;
    rate_window_packets_sent_ = 0;
    rate_window_packets_received_ = 0;
    rate_window_reconciliation_corrections_ = 0;
    last_rate_update_ms_ = now;
}
