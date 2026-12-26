#include "net/network_messages.h"

#include <cmath>

namespace {

float Quantize2(float value) { return std::round(value * 100.0f) / 100.0f; }

}  // namespace

nlohmann::json ToJson(const ClientInputMessage& message) {
    return {
        {"player_id", message.player_id},
        {"tick", message.tick},
        {"move_x", message.move_x},
        {"move_y", message.move_y},
        {"aim_x", message.aim_x},
        {"aim_y", message.aim_y},
        {"primary_pressed", message.primary_pressed},
        {"primary_held", message.primary_held},
        {"cancel_primary", message.cancel_primary},
        {"grappling_pressed", message.grappling_pressed},
        {"request_rune_type", message.request_rune_type},
        {"request_item_id", message.request_item_id},
        {"toggle_inventory_mode", message.toggle_inventory_mode},
        {"seq", message.seq},
    };
}

std::optional<ClientInputMessage> ClientInputFromJson(const nlohmann::json& json) {
    ClientInputMessage out;
    out.player_id = json.value("player_id", -1);
    out.tick = json.value("tick", 0);
    out.move_x = json.value("move_x", 0.0f);
    out.move_y = json.value("move_y", 0.0f);
    out.aim_x = json.value("aim_x", 0.0f);
    out.aim_y = json.value("aim_y", 0.0f);
    out.primary_pressed = json.value("primary_pressed", false);
    out.primary_held = json.value("primary_held", false);
    out.cancel_primary = json.value("cancel_primary", false);
    out.grappling_pressed = json.value("grappling_pressed", false);
    out.request_rune_type = json.value("request_rune_type", -1);
    out.request_item_id = json.value("request_item_id", std::string{});
    out.toggle_inventory_mode = json.value("toggle_inventory_mode", false);
    out.seq = json.value("seq", 0);
    return out;
}

nlohmann::json ToJson(const ClientMoveMessage& message) {
    return {
        {"player_id", message.player_id}, {"seq", message.seq}, {"tick", message.tick},
        {"held_since_seq", message.held_since_seq}, {"match_id", message.match_id}, {"last_received_snapshot_id", message.last_received_snapshot_id},
        {"move_x", Quantize2(message.move_x)}, {"move_y", Quantize2(message.move_y)},
        {"aim_x", Quantize2(message.aim_x)},   {"aim_y", Quantize2(message.aim_y)},
    };
}

std::optional<ClientMoveMessage> ClientMoveFromJson(const nlohmann::json& json) {
    ClientMoveMessage out;
    out.player_id = json.value("player_id", -1);
    out.seq = json.value("seq", 0);
    out.tick = json.value("tick", 0);
    out.held_since_seq = json.value("held_since_seq", -1);
    out.match_id = json.value("match_id", 0);
    out.last_received_snapshot_id = json.value("last_received_snapshot_id", 0);
    out.move_x = json.value("move_x", 0.0f);
    out.move_y = json.value("move_y", 0.0f);
    out.aim_x = json.value("aim_x", 0.0f);
    out.aim_y = json.value("aim_y", 0.0f);
    return out;
}

nlohmann::json ToJson(const ClientActionMessage& message) {
    return {
        {"player_id", message.player_id},
        {"seq", message.seq},
        {"match_id", message.match_id}, {"last_received_snapshot_id", message.last_received_snapshot_id},
        {"primary_pressed", message.primary_pressed},
        {"primary_held", message.primary_held},
        {"cancel_primary", message.cancel_primary},
        {"grappling_pressed", message.grappling_pressed},
        {"request_rune_type", message.request_rune_type},
        {"request_item_id", message.request_item_id},
        {"inventory_open", message.inventory_open},
        {"has_inventory_layout_sync", message.has_inventory_layout_sync},
        {"aim_x", message.aim_x},
        {"aim_y", message.aim_y},
        {"weapon_mastery", message.weapon_mastery},
        {"health_upgrade", message.stat_upgrades.health},
        {"mana_upgrade", message.stat_upgrades.mana},
        {"selected_rune_slot", message.selected_rune_slot},
        {"rune_slots", message.rune_slots},
        {"item_slots", message.item_slots},
        {"item_slot_counts", message.item_slot_counts},
        {"item_slot_cooldown_remaining", message.item_slot_cooldown_remaining},
        {"item_slot_cooldown_total", message.item_slot_cooldown_total},
        {"request_world_drop", message.request_world_drop},
        {"world_drop_slot_family", message.world_drop_slot_family},
        {"world_drop_slot_index", message.world_drop_slot_index},
        {"world_drop_single_instance", message.world_drop_single_instance},
    };
}

std::optional<ClientActionMessage> ClientActionFromJson(const nlohmann::json& json) {
    ClientActionMessage out;
    out.player_id = json.value("player_id", -1);
    out.seq = json.value("seq", 0);
    out.match_id = json.value("match_id", 0);
    out.last_received_snapshot_id = json.value("last_received_snapshot_id", 0);
    out.primary_pressed = json.value("primary_pressed", false);
    out.primary_held = json.value("primary_held", false);
    out.cancel_primary = json.value("cancel_primary", false);
    out.grappling_pressed = json.value("grappling_pressed", false);
    out.request_rune_type = json.value("request_rune_type", -1);
    out.request_item_id = json.value("request_item_id", std::string{});
    out.inventory_open = json.value("inventory_open", false);
    out.has_inventory_layout_sync = json.value("has_inventory_layout_sync", false);
    out.aim_x = json.value("aim_x", 0.0f);
    out.aim_y = json.value("aim_y", 0.0f);
    out.weapon_mastery = json.value("weapon_mastery", false);
    out.stat_upgrades = {json.value("health_upgrade", false), json.value("mana_upgrade", false)};
    out.selected_rune_slot = json.value("selected_rune_slot", 0);
    out.rune_slots = json.value("rune_slots", std::vector<int>{});
    out.item_slots = json.value("item_slots", std::vector<std::string>{});
    out.item_slot_counts = json.value("item_slot_counts", std::vector<int>{});
    out.item_slot_cooldown_remaining = json.value("item_slot_cooldown_remaining", std::vector<float>{});
    out.item_slot_cooldown_total = json.value("item_slot_cooldown_total", std::vector<float>{});
    out.request_world_drop = json.value("request_world_drop", false);
    out.world_drop_slot_family = json.value("world_drop_slot_family", 0);
    out.world_drop_slot_index = json.value("world_drop_slot_index", -1);
    out.world_drop_single_instance = json.value("world_drop_single_instance", false);
    return out;
}

nlohmann::json ToJson(const ChatSubmitMessage& message) {
    return {
        {"sender_player_id", message.sender_player_id},
        {"channel", static_cast<int>(message.channel)},
        {"target_player_id", message.target_player_id},
        {"text", message.text},
    };
}

std::optional<ChatSubmitMessage> ChatSubmitFromJson(const nlohmann::json& json) {
    ChatSubmitMessage out;
    out.sender_player_id = json.value("sender_player_id", -1);
    out.channel = static_cast<ChatChannel>(json.value("channel", 0));
    out.target_player_id = json.value("target_player_id", -1);
    out.text = json.value("text", std::string{});
    return out;
}

nlohmann::json ToJson(const ConsoleMessage& message) {
    nlohmann::json out;
    out["lifetime_seconds"] = Quantize2(message.lifetime_seconds);
    out["spans"] = nlohmann::json::array();
    for (const auto& span : message.spans) {
        out["spans"].push_back({
            {"text", span.text},
            {"r", span.r},
            {"g", span.g},
            {"b", span.b},
            {"a", span.a},
        });
    }
    return out;
}

std::optional<ConsoleMessage> ConsoleMessageFromJson(const nlohmann::json& json) {
    ConsoleMessage out;
    out.lifetime_seconds = json.value("lifetime_seconds", 5.0f);
    if (const auto it = json.find("spans"); it != json.end() && it->is_array()) {
        for (const auto& span_json : *it) {
            ConsoleTextSpanMessage span;
            span.text = span_json.value("text", std::string{});
            span.r = span_json.value("r", 255);
            span.g = span_json.value("g", 255);
            span.b = span_json.value("b", 255);
            span.a = span_json.value("a", 255);
            out.spans.push_back(std::move(span));
        }
    }
    return out;
}

nlohmann::json ToJson(const ConsoleMessageNet& message) {
    return {{"message", ToJson(message.message)}};
}

std::optional<ConsoleMessageNet> ConsoleMessageNetFromJson(const nlohmann::json& json) {
    ConsoleMessageNet out;
    const auto it = json.find("message");
    if (it == json.end()) {
        return std::nullopt;
    }
    auto decoded = ConsoleMessageFromJson(*it);
    if (!decoded.has_value()) {
        return std::nullopt;
    }
    out.message = std::move(*decoded);
    return out;
}

nlohmann::json ToJson(const FireSpiritLaunchMessage& message) {
    return {
        {"spirit_id", message.spirit_id},
        {"flower_object_id", message.flower_object_id},
        {"owner_player_id", message.owner_player_id},
        {"owner_team", message.owner_team},
        {"launch_world_x", Quantize2(message.launch_world_x)},
        {"launch_world_y", Quantize2(message.launch_world_y)},
        {"impact_world_x", Quantize2(message.impact_world_x)},
        {"impact_world_y", Quantize2(message.impact_world_y)},
        {"launch_time_seconds", Quantize2(message.launch_time_seconds)},
        {"travel_duration_seconds", Quantize2(message.travel_duration_seconds)},
        {"peak_height", Quantize2(message.peak_height)},
    };
}

std::optional<FireSpiritLaunchMessage> FireSpiritLaunchFromJson(const nlohmann::json& json) {
    FireSpiritLaunchMessage out;
    out.spirit_id = json.value("spirit_id", -1);
    out.flower_object_id = json.value("flower_object_id", -1);
    out.owner_player_id = json.value("owner_player_id", -1);
    out.owner_team = json.value("owner_team", 0);
    out.launch_world_x = json.value("launch_world_x", 0.0f);
    out.launch_world_y = json.value("launch_world_y", 0.0f);
    out.impact_world_x = json.value("impact_world_x", 0.0f);
    out.impact_world_y = json.value("impact_world_y", 0.0f);
    out.launch_time_seconds = json.value("launch_time_seconds", 0.0f);
    out.travel_duration_seconds = json.value("travel_duration_seconds", 0.0f);
    out.peak_height = json.value("peak_height", 0.0f);
    return out;
}

nlohmann::json ToJson(const FireWaveStartMessage& message) {
    nlohmann::json out = {
        {"source_spirit_id", message.source_spirit_id},
        {"owner_player_id", message.owner_player_id},
        {"owner_team", message.owner_team},
        {"origin_world_x", Quantize2(message.origin_world_x)},
        {"origin_world_y", Quantize2(message.origin_world_y)},
        {"start_time_seconds", Quantize2(message.start_time_seconds)},
        {"duration_seconds", Quantize2(message.duration_seconds)},
        {"range_world", Quantize2(message.range_world)},
    };
    if (message.teleport) {
        out["teleport"] = {{"from_x", Quantize2(message.teleport->from_x)},
                           {"from_y", Quantize2(message.teleport->from_y)},
                           {"duration_seconds", Quantize2(message.teleport->duration_seconds)}};
    }
    return out;
}

std::optional<FireWaveStartMessage> FireWaveStartFromJson(const nlohmann::json& json) {
    if (!json.is_object()) return std::nullopt;
    FireWaveStartMessage out;
    out.source_spirit_id = json.value("source_spirit_id", -1);
    out.owner_player_id = json.value("owner_player_id", -1);
    out.owner_team = json.value("owner_team", 0);
    out.origin_world_x = json.value("origin_world_x", 0.0f);
    out.origin_world_y = json.value("origin_world_y", 0.0f);
    out.start_time_seconds = json.value("start_time_seconds", 0.0f);
    out.duration_seconds = json.value("duration_seconds", 0.0f);
    out.range_world = json.value("range_world", 0.0f);
    if (const auto it = json.find("teleport"); it != json.end()) {
        if (!it->is_object()) return std::nullopt;
        for (const char* name : {"from_x", "from_y", "duration_seconds"}) {
            if (!it->contains(name) || !it->at(name).is_number()) return std::nullopt;
        }
        auto& lead = out.teleport.emplace();
        lead.from_x = it->at("from_x").get<float>();
        lead.from_y = it->at("from_y").get<float>();
        lead.duration_seconds = it->at("duration_seconds").get<float>();
        if (lead.duration_seconds <= 0.0f || !std::isfinite(lead.duration_seconds) ||
            !std::isfinite(lead.from_x) || !std::isfinite(lead.from_y)) return std::nullopt;
    }
    return out;
}

nlohmann::json ToJson(const ServerSnapshotMessage& message) {
    nlohmann::json out;
    out["match_id"] = message.match_id;
    out["server_tick"] = message.server_tick;
    out["snapshot_id"] = message.snapshot_id;
    out["base_snapshot_id"] = message.base_snapshot_id;
    out["is_delta"] = message.is_delta;
    out["simulation_time_seconds"] = Quantize2(message.simulation_time_seconds);
    out["healing_fields"] = nlohmann::json::array();
    for (const auto& cast : message.healing_fields) {
        out["healing_fields"].push_back({{"id", cast.id}, {"team", cast.team}, {"x", cast.center.x},
                                         {"y", cast.center.y}, {"descending", cast.descending},
                                         {"start_seconds", cast.start_seconds}});
    }
    out["breaches"] = nlohmann::json::array();
    for (const auto& cast : message.breaches) {
        out["breaches"].push_back({{"id", cast.id}, {"x", cast.earth.x}, {"y", cast.earth.y},
                                   {"direction", static_cast<int>(cast.direction)}, {"age", cast.age},
                                   {"contact_age", cast.contact_age}, {"end_age", cast.end_age},
                                   {"stop_distance", cast.stop_distance}, {"target", static_cast<int>(cast.target)},
                                   {"target_id", cast.target_id}, {"damage", cast.damage}});
    }
    out["staff_orbs"] = nlohmann::json::array();
    for (const auto& orb : message.staff_orbs) {
        out["staff_orbs"].push_back({
            {"id", orb.id}, {"owner", orb.owner_player_id}, {"team", orb.team},
            {"element", static_cast<int>(orb.element)}, {"x", orb.origin.x}, {"y", orb.origin.y},
            {"dx", orb.direction.x}, {"dy", orb.direction.y}, {"age", orb.age},
            {"impact", static_cast<int>(orb.impact)}, {"impact_age", orb.impact_age}, {"target", orb.target_id},
            {"from_x", orb.departure.x}, {"from_y", orb.departure.y}, {"to_x", orb.landing.x}, {"to_y", orb.landing.y}});
    }
    out["rolling_bands"] = nlohmann::json::array();
    for (const auto& band : message.rolling_bands) {
        out["rolling_bands"].push_back({{"id", band.id}, {"x", band.start.x}, {"y", band.start.y},
                                        {"team", band.team}, {"direction", static_cast<int>(band.direction)},
                                        {"tiles", band.tiles}, {"start_seconds", band.start_seconds}});
    }
    out["time_remaining"] = message.time_remaining;
    out["zone_enabled"] = message.zone_enabled;
    out["shrink_tiles_per_second"] = message.shrink_tiles_per_second;
    out["min_arena_radius_tiles"] = message.min_arena_radius_tiles;
    out["arena_radius_tiles"] = message.arena_radius_tiles;
    out["arena_radius_world"] = message.arena_radius_world;
    out["arena_center_world_x"] = message.arena_center_world_x;
    out["arena_center_world_y"] = message.arena_center_world_y;
    out["start_countdown_ticks"] = message.start_countdown_ticks;
    out["match_running"] = message.match_running;
    out["match_finished"] = message.match_finished;
    out["red_team_kills"] = message.red_team_kills;
    out["blue_team_kills"] = message.blue_team_kills;
    out["kill_timeline"] = nlohmann::json::array();
    for (const auto& point : message.kill_timeline) {
        out["kill_timeline"].push_back({
            {"elapsed_seconds", Quantize2(point.elapsed_seconds)},
            {"red_team_kills", point.red_team_kills},
            {"blue_team_kills", point.blue_team_kills},
        });
    }

    out["players"] = nlohmann::json::array();
    for (const auto& player : message.players) {
        out["players"].push_back({
            {"id", player.id},
            {"team", player.team},
            {"frame_only", message.is_delta && player.frame_only},
            {"pos_x", Quantize2(player.pos_x)},
            {"pos_y", Quantize2(player.pos_y)},
            {"vel_x", Quantize2(player.vel_x)},
            {"vel_y", Quantize2(player.vel_y)},
            {"knockback_ticks", player.knockback_ticks},
            {"knockback_x", player.knockback_x},
            {"knockback_y", player.knockback_y},
            {"aim_dir_x", Quantize2(player.aim_dir_x)},
            {"aim_dir_y", Quantize2(player.aim_dir_y)},
            {"hp", player.hp},
            {"kills", player.kills},
            {"deaths", player.deaths},
            {"assists", player.assists},
            {"castle_energy", player.castle_energy},
            {"alive", player.alive},
            {"riding_band", player.riding_band},
            {"opponent_opacity", player.opponent_opacity},
            {"facing", player.facing},
            {"action_state", player.action_state},
            {"swing_start", player.last_swing.start_seconds},
            {"swing_aim_x", player.last_swing.aim_x},
            {"swing_aim_y", player.last_swing.aim_y},
            {"swing_mastery", static_cast<int>(player.last_swing.mastery)},
            {"swing_weapon", player.last_swing.weapon},
            {"melee_active_remaining", player.melee_active_remaining},
            {"melee_cooldown_remaining", player.melee_cooldown_remaining},
            {"weapon_mastery", player.weapon_mastery},
            {"health_upgrade", player.stat_upgrades.health},
            {"mana_upgrade", player.stat_upgrades.mana},
            {"mastery_charge_seconds", player.mastery_charge_seconds},
            {"mastery_cooldown_remaining", player.mastery_cooldown_remaining},
            {"mastery_cooldown_total", player.mastery_cooldown_total},
            {"mastery_strike", static_cast<int>(player.mastery_strike)},
            {"dash_start_x", player.dash_start_x}, {"dash_start_y", player.dash_start_y},
            {"dash_end_x", player.dash_end_x}, {"dash_end_y", player.dash_end_y},
            {"last_inventory_sync_seq", player.last_inventory_sync_seq},
            {"rune_placing_mode", player.rune_placing_mode},
            {"selected_rune_slot", player.selected_rune_slot},
            {"selected_rune_type", player.selected_rune_type},
            {"rune_slots", player.rune_slots},
            {"mana", Quantize2(player.mana)},
            {"max_mana", Quantize2(player.max_mana)},
            {"grappling_cooldown_remaining", Quantize2(player.grappling_cooldown_remaining)},
            {"grappling_cooldown_total", Quantize2(player.grappling_cooldown_total)},
            {"rune_cooldown_remaining", player.rune_cooldown_remaining},
            {"rune_cooldown_total", player.rune_cooldown_total},
            {"rune_charge_counts", player.rune_charge_counts},
            {"status_effects", nlohmann::json::array()},
            {"item_slots", player.item_slots},
            {"item_slot_counts", player.item_slot_counts},
            {"item_slot_cooldown_remaining", player.item_slot_cooldown_remaining},
            {"item_slot_cooldown_total", player.item_slot_cooldown_total},
            {"weapon_slots", player.weapon_slots},
            {"awaiting_respawn", player.awaiting_respawn},
            {"respawn_remaining", player.respawn_remaining},
            {"last_processed_move_seq", player.last_processed_move_seq},
        });
        auto& status_array = out["players"].back()["status_effects"];
        for (const auto& status : player.status_effects) {
            status_array.push_back({
                {"type", status.type},
                {"remaining_seconds", Quantize2(status.remaining_seconds)},
                {"total_seconds", Quantize2(status.total_seconds)},
                {"magnitude_per_second", Quantize2(status.magnitude_per_second)},
                {"visible", status.visible},
                {"is_buff", status.is_buff},
                {"source_id", status.source_id},
                {"progress", Quantize2(status.progress)},
                {"source_elapsed_seconds", Quantize2(status.source_elapsed_seconds)},
                {"burn_duration_seconds", Quantize2(status.burn_duration_seconds)},
                {"movement_speed_multiplier", Quantize2(status.movement_speed_multiplier)},
                {"source_active", status.source_active},
                {"origin_source_id", status.origin_source_id},
                {"source_owner_player_id", status.source_owner_player_id},
                {"composite_effect_id", status.composite_effect_id},
            });
        }
    }

    out["runes"] = nlohmann::json::array();
    for (const auto& rune : message.runes) {
        out["runes"].push_back({
            {"id", rune.id},
            {"owner_player_id", rune.owner_player_id},
            {"owner_team", rune.owner_team},
            {"x", rune.x},
            {"y", rune.y},
            {"rune_type", rune.rune_type},
            {"placement_order", rune.placement_order},
            {"active", rune.active},
            {"volatile_cast", rune.volatile_cast},
            {"activation_total_seconds", Quantize2(rune.activation_total_seconds)},
            {"activation_remaining_seconds", Quantize2(rune.activation_remaining_seconds)},
            {"creates_influence_zone", rune.creates_influence_zone},
            {"earth_trap_state", rune.earth_trap_state},
            {"earth_state_time", Quantize2(rune.earth_state_time)},
            {"earth_state_duration", Quantize2(rune.earth_state_duration)},
            {"earth_roots_spawned", rune.earth_roots_spawned},
            {"earth_roots_group_id", rune.earth_roots_group_id},
            {"fire_storm_original_owner_player_id", rune.fire_storm_original_owner_player_id},
            {"fire_storm_original_owner_team", rune.fire_storm_original_owner_team},
            {"fire_storm_original_rune_type", rune.fire_storm_original_rune_type},
            {"fire_storm_temporary", rune.fire_storm_temporary},
            {"fire_storm_source_rune", rune.fire_storm_source_rune},
            {"fire_storm_remaining_seconds", Quantize2(rune.fire_storm_remaining_seconds)},
            {"fire_storm_visual_state", rune.fire_storm_visual_state},
            {"fire_storm_visual_state_time", Quantize2(rune.fire_storm_visual_state_time)},
            {"fire_storm_visual_state_duration", Quantize2(rune.fire_storm_visual_state_duration)},
            {"fire_storm_revert_after_death", rune.fire_storm_revert_after_death},
            {"fire_storm_pending_removal", rune.fire_storm_pending_removal},
            {"castle_charging", rune.castle_charging},
            {"castle_id", rune.castle_id},
            {"castle_charge_elapsed_seconds", Quantize2(rune.castle_charge_elapsed_seconds)},
        });
    }

    out["projectiles"] = nlohmann::json::array();
    for (const auto& projectile : message.projectiles) {
        out["projectiles"].push_back({
            {"id", projectile.id},
            {"owner_player_id", projectile.owner_player_id},
            {"owner_team", projectile.owner_team},
            {"pos_x", Quantize2(projectile.pos_x)},
            {"pos_y", Quantize2(projectile.pos_y)},
            {"vel_x", Quantize2(projectile.vel_x)},
            {"vel_y", Quantize2(projectile.vel_y)},
            {"radius", Quantize2(projectile.radius)},
            {"damage", projectile.damage},
            {"animation_key", projectile.animation_key},
            {"emitter_enabled", projectile.emitter_enabled},
            {"emitter_emit_every_frames", projectile.emitter_emit_every_frames},
            {"emitter_frame_counter", projectile.emitter_frame_counter},
            {"alive", projectile.alive},
        });
    }

    out["fire_spirits"] = nlohmann::json::array();
    for (const auto& spirit : message.fire_spirits) {
        out["fire_spirits"].push_back({
            {"id", spirit.id},
            {"flower_object_id", spirit.flower_object_id},
            {"owner_player_id", spirit.owner_player_id},
            {"owner_team", spirit.owner_team},
            {"state", spirit.state},
            {"pos_x", Quantize2(spirit.pos_x)},
            {"pos_y", Quantize2(spirit.pos_y)},
            {"vel_x", Quantize2(spirit.vel_x)},
            {"vel_y", Quantize2(spirit.vel_y)},
            {"target_world_x", Quantize2(spirit.target_world_x)},
            {"target_world_y", Quantize2(spirit.target_world_y)},
            {"spawn_order", spirit.spawn_order},
            {"age_seconds", Quantize2(spirit.age_seconds)},
            {"launch_world_x", Quantize2(spirit.launch_world_x)},
            {"launch_world_y", Quantize2(spirit.launch_world_y)},
            {"impact_world_x", Quantize2(spirit.impact_world_x)},
            {"impact_world_y", Quantize2(spirit.impact_world_y)},
            {"launch_time_seconds", Quantize2(spirit.launch_time_seconds)},
            {"impact_time_seconds", Quantize2(spirit.impact_time_seconds)},
            {"travel_duration_seconds", Quantize2(spirit.travel_duration_seconds)},
            {"peak_height", Quantize2(spirit.peak_height)},
            {"projectile_animation_time", Quantize2(spirit.projectile_animation_time)},
            {"alive", spirit.alive},
        });
    }

    out["fire_wave_segments"] = nlohmann::json::array();
    for (const auto& segment : message.fire_wave_segments) {
        out["fire_wave_segments"].push_back({
            {"id", segment.id},
            {"source_spirit_id", segment.source_spirit_id},
            {"owner_player_id", segment.owner_player_id},
            {"owner_team", segment.owner_team},
            {"segment_index", segment.segment_index},
            {"origin_world_x", Quantize2(segment.origin_world_x)},
            {"origin_world_y", Quantize2(segment.origin_world_y)},
            {"direction_radians", Quantize2(segment.direction_radians)},
            {"start_time_seconds", Quantize2(segment.start_time_seconds)},
            {"duration_seconds", Quantize2(segment.duration_seconds)},
            {"range_world", Quantize2(segment.range_world)},
            {"alive", segment.alive},
        });
    }

    out["embers_tile_modifiers"] = nlohmann::json::array();
    for (const auto& modifier : message.embers_tile_modifiers) {
        out["embers_tile_modifiers"].push_back({
            {"id", modifier.id},
            {"source_spirit_id", modifier.source_spirit_id},
            {"owner_player_id", modifier.owner_player_id},
            {"owner_team", modifier.owner_team},
            {"cell_x", modifier.cell_x},
            {"cell_y", modifier.cell_y},
            {"remaining_seconds", Quantize2(modifier.remaining_seconds)},
            {"total_seconds", Quantize2(modifier.total_seconds)},
            {"alive", modifier.alive},
        });
    }

    out["ice_walls"] = nlohmann::json::array();
    for (const auto& wall : message.ice_walls) {
        out["ice_walls"].push_back({
            {"id", wall.id},
            {"owner_player_id", wall.owner_player_id},
            {"owner_team", wall.owner_team},
            {"cell_x", wall.cell_x},
            {"cell_y", wall.cell_y},
            {"state", wall.state},
            {"state_time", Quantize2(wall.state_time)},
            {"hp", Quantize2(wall.hp)},
            {"alive", wall.alive},
        });
    }

    out["map_objects"] = nlohmann::json::array();
    for (const auto& object : message.map_objects) {
        out["map_objects"].push_back({
            {"id", object.id},
            {"owner_player_id", object.owner_player_id},
            {"owner_team", object.owner_team},
            {"prototype_id", object.prototype_id},
            {"cell_x", object.cell_x},
            {"cell_y", object.cell_y},
            {"object_type", object.object_type},
            {"hp", object.hp},
            {"stunned_until", object.stunned_until},
            {"state", object.state},
            {"state_time", Quantize2(object.state_time)},
            {"death_duration", Quantize2(object.death_duration)},
            {"collision_enabled", object.collision_enabled},
            {"alive", object.alive},
        });
    }

    out["castles"] = nlohmann::json::array();
    for (const auto& castle : message.castles) {
        out["castles"].push_back({
            {"id", castle.id},
            {"team", castle.team},
            {"cell_x", castle.cell_x},
            {"cell_y", castle.cell_y},
            {"map_object_id", castle.map_object_id},
            {"level", castle.level},
            {"total_energy", Quantize2(castle.total_energy)},
            {"energy_into_current_level", Quantize2(castle.energy_into_current_level)},
            {"energy_needed_for_next_level", Quantize2(castle.energy_needed_for_next_level)},
            {"charge_port_offset_x", castle.charge_port_offset_x},
            {"charge_port_offset_y", castle.charge_port_offset_y},
        });
    }

    out["fire_storm_dummies"] = nlohmann::json::array();
    for (const auto& dummy : message.fire_storm_dummies) {
        out["fire_storm_dummies"].push_back({
            {"id", dummy.id},
            {"owner_player_id", dummy.owner_player_id},
            {"owner_team", dummy.owner_team},
            {"cell_x", dummy.cell_x},
            {"cell_y", dummy.cell_y},
            {"state", dummy.state},
            {"state_time", Quantize2(dummy.state_time)},
            {"state_duration", Quantize2(dummy.state_duration)},
            {"idle_lifetime_remaining_seconds", Quantize2(dummy.idle_lifetime_remaining_seconds)},
            {"alive", dummy.alive},
        });
    }
    out["fire_storm_casts"] = nlohmann::json::array();
    for (const auto& cast : message.fire_storm_casts) {
        out["fire_storm_casts"].push_back({
            {"id", cast.id},
            {"owner_player_id", cast.owner_player_id},
            {"owner_team", cast.owner_team},
            {"center_cell_x", cast.center_cell_x},
            {"center_cell_y", cast.center_cell_y},
            {"source_cell_x", cast.source_cell_x},
            {"source_cell_y", cast.source_cell_y},
            {"target_cell_x", cast.target_cell_x},
            {"target_cell_y", cast.target_cell_y},
            {"elapsed_seconds", Quantize2(cast.elapsed_seconds)},
            {"duration_seconds", Quantize2(cast.duration_seconds)},
            {"alive", cast.alive},
        });
    }
    out["earth_roots_groups"] = nlohmann::json::array();
    for (const auto& group : message.earth_roots_groups) {
        out["earth_roots_groups"].push_back({
            {"id", group.id},
            {"owner_player_id", group.owner_player_id},
            {"owner_team", group.owner_team},
            {"center_cell_x", group.center_cell_x},
            {"center_cell_y", group.center_cell_y},
            {"state", group.state},
            {"state_time", Quantize2(group.state_time)},
            {"state_duration", Quantize2(group.state_duration)},
            {"idle_lifetime_remaining_seconds", Quantize2(group.idle_lifetime_remaining_seconds)},
            {"active_for_gameplay", group.active_for_gameplay},
            {"alive", group.alive},
        });
    }
    out["grappling_hooks"] = nlohmann::json::array();
    for (const auto& hook : message.grappling_hooks) {
        out["grappling_hooks"].push_back({
            {"id", hook.id},
            {"owner_player_id", hook.owner_player_id},
            {"owner_team", hook.owner_team},
            {"head_pos_x", Quantize2(hook.head_pos_x)},
            {"head_pos_y", Quantize2(hook.head_pos_y)},
            {"target_pos_x", Quantize2(hook.target_pos_x)},
            {"target_pos_y", Quantize2(hook.target_pos_y)},
            {"latch_point_x", Quantize2(hook.latch_point_x)},
            {"latch_point_y", Quantize2(hook.latch_point_y)},
            {"pull_destination_x", Quantize2(hook.pull_destination_x)},
            {"pull_destination_y", Quantize2(hook.pull_destination_y)},
            {"phase", hook.phase},
            {"latch_target_type", hook.latch_target_type},
            {"mode", hook.mode},
            {"pull_distance_remaining", hook.pull_distance_remaining},
            {"latch_target_id", hook.latch_target_id},
            {"latch_cell_x", hook.latch_cell_x},
            {"latch_cell_y", hook.latch_cell_y},
            {"latched", hook.latched},
            {"animation_time", Quantize2(hook.animation_time)},
            {"pull_elapsed_seconds", Quantize2(hook.pull_elapsed_seconds)},
            {"max_pull_duration_seconds", Quantize2(hook.max_pull_duration_seconds)},
            {"alive", hook.alive},
        });
    }

    out["removed_player_ids"] = message.removed_player_ids;
    out["removed_rune_ids"] = message.removed_rune_ids;
    out["removed_projectile_ids"] = message.removed_projectile_ids;
    out["removed_fire_spirit_ids"] = message.removed_fire_spirit_ids;
    out["removed_ice_wall_ids"] = message.removed_ice_wall_ids;
    out["removed_map_object_ids"] = message.removed_map_object_ids;
    out["removed_castle_ids"] = message.removed_castle_ids;
    out["removed_fire_storm_dummy_ids"] = message.removed_fire_storm_dummy_ids;
    out["removed_fire_storm_cast_ids"] = message.removed_fire_storm_cast_ids;
    out["removed_earth_roots_group_ids"] = message.removed_earth_roots_group_ids;
    out["removed_grappling_hook_ids"] = message.removed_grappling_hook_ids;
    out["removed_rolling_band_ids"] = message.removed_rolling_band_ids;
    out["removed_staff_orb_ids"] = message.removed_staff_orb_ids;

    return out;
}

std::optional<ServerSnapshotMessage> ServerSnapshotFromJson(const nlohmann::json& json) {
    ServerSnapshotMessage out;
    out.match_id = json.value("match_id", 0);
    out.server_tick = json.value("server_tick", 0);
    out.snapshot_id = json.value("snapshot_id", 0);
    out.base_snapshot_id = json.value("base_snapshot_id", 0);
    out.is_delta = json.value("is_delta", false);
    out.simulation_time_seconds = json.value("simulation_time_seconds", 0.0f);
    if (json.contains("healing_fields") && json["healing_fields"].is_array()) {
        for (const auto& cast : json["healing_fields"]) {
            out.healing_fields.push_back({cast.value("id", -1), cast.value("team", 0),
                                          {cast.value("x", 0.0f), cast.value("y", 0.0f)},
                                          cast.value("descending", false), cast.value("start_seconds", 0.0f)});
        }
    }
    if (json.contains("breaches") && json["breaches"].is_array()) {
        for (const auto& row : json["breaches"]) {
            BreachCast cast{row.value("id", -1), {row.value("x", -1), row.value("y", -1)},
                            static_cast<SpellDirection>(row.value("direction", -1)), row.value("age", -1.0f),
                            row.value("contact_age", -1.0f), row.value("end_age", -1.0f),
                            row.value("stop_distance", 0.0f), static_cast<BreachCast::Target>(row.value("target", 0)),
                            row.value("target_id", -1), row.value("damage", 0)};
            if (!cast.Valid()) return std::nullopt;
            out.breaches.push_back(cast);
        }
    }
    if (json.contains("staff_orbs")) {
        if (!json["staff_orbs"].is_array()) return std::nullopt;
        for (const auto& row : json["staff_orbs"]) {
            if (!row.is_object()) return std::nullopt;
            StaffOrb orb{row.value("id", -1), row.value("owner", -1), row.value("team", -1),
                         static_cast<RuneType>(row.value("element", -1)), {row.value("x", 0.f), row.value("y", 0.f)},
                         {row.value("dx", 0.f), row.value("dy", 0.f)}, row.value("age", -1.f),
                         static_cast<StaffOrb::Impact>(row.value("impact", -1)), row.value("impact_age", -1.f),
                         row.value("target", -1), {row.value("from_x", 0.f), row.value("from_y", 0.f)},
                         {row.value("to_x", 0.f), row.value("to_y", 0.f)}};
            if (!orb.Valid()) return std::nullopt;
            out.staff_orbs.push_back(orb);
        }
    }
    if (json.contains("rolling_bands")) {
        if (!json["rolling_bands"].is_array()) return std::nullopt;
        for (const auto& row : json["rolling_bands"]) {
            if (!row.is_object()) return std::nullopt;
            RollingBand band{row.value("id", -1), {row.value("x", -1), row.value("y", -1)},
                             row.value("team", -1), static_cast<SpellDirection>(row.value("direction", -1)),
                             row.value("tiles", 0), row.value("start_seconds", -1.0f)};
            if (!band.Valid()) return std::nullopt;
            out.rolling_bands.push_back(band);
        }
    }
    out.time_remaining = json.value("time_remaining", 0.0f);
    out.zone_enabled = json.value("zone_enabled", true);
    out.shrink_tiles_per_second = json.value("shrink_tiles_per_second", 0.0f);
    out.min_arena_radius_tiles = json.value("min_arena_radius_tiles", 0.0f);
    out.arena_radius_tiles = json.value("arena_radius_tiles", 0.0f);
    out.arena_radius_world = json.value("arena_radius_world", 0.0f);
    out.arena_center_world_x = json.value("arena_center_world_x", 0.0f);
    out.arena_center_world_y = json.value("arena_center_world_y", 0.0f);
    out.start_countdown_ticks = json.value("start_countdown_ticks", uint16_t{0});
    out.match_running = json.value("match_running", false);
    out.match_finished = json.value("match_finished", false);
    out.red_team_kills = json.value("red_team_kills", 0);
    out.blue_team_kills = json.value("blue_team_kills", 0);
    if (const auto timeline_it = json.find("kill_timeline"); timeline_it != json.end() && timeline_it->is_array()) {
        for (const auto& point_item : *timeline_it) {
            KillTimelinePoint point;
            point.elapsed_seconds = point_item.value("elapsed_seconds", 0.0f);
            point.red_team_kills = point_item.value("red_team_kills", 0);
            point.blue_team_kills = point_item.value("blue_team_kills", 0);
            out.kill_timeline.push_back(point);
        }
    }

    const auto players_it = json.find("players");
    if (players_it != json.end() && players_it->is_array()) {
        for (const auto& item : *players_it) {
            PlayerSnapshot player;
            player.id = item.value("id", -1);
            player.team = item.value("team", 0);
            player.frame_only = out.is_delta && item.value("frame_only", false);
            player.pos_x = item.value("pos_x", 0.0f);
            player.pos_y = item.value("pos_y", 0.0f);
            player.vel_x = item.value("vel_x", 0.0f);
            player.vel_y = item.value("vel_y", 0.0f);
            player.knockback_ticks = item.value("knockback_ticks", uint8_t{0});
            player.knockback_x = item.value("knockback_x", 0.0f);
            player.knockback_y = item.value("knockback_y", 0.0f);
            player.aim_dir_x = item.value("aim_dir_x", 1.0f);
            player.aim_dir_y = item.value("aim_dir_y", 0.0f);
            player.hp = item.value("hp", 100);
            player.kills = item.value("kills", 0);
            player.deaths = item.value("deaths", 0);
            player.assists = item.value("assists", 0);
            player.castle_energy = item.value("castle_energy", 0.0f);
            player.alive = item.value("alive", true);
            player.riding_band = item.value("riding_band", false);
            player.opponent_opacity = item.value("opponent_opacity", uint8_t{255});
            player.facing = item.value("facing", 0);
            player.action_state = item.value("action_state", 0);
            player.last_swing = {item.value("swing_start", -1.f), item.value("swing_aim_x", 0.f),
                                 item.value("swing_aim_y", 0.f), static_cast<MasteryAction>(item.value("swing_mastery", 0)),
                                 item.value("swing_weapon", std::string{})};
            player.melee_active_remaining = item.value("melee_active_remaining", 0.0f);
            player.melee_cooldown_remaining = item.value("melee_cooldown_remaining", 0.0f);
            player.weapon_mastery = item.value("weapon_mastery", false);
            player.stat_upgrades = {item.value("health_upgrade", false), item.value("mana_upgrade", false)};
            player.mastery_charge_seconds = item.value("mastery_charge_seconds", 0.0f);
            player.mastery_cooldown_remaining = item.value("mastery_cooldown_remaining", 0.0f);
            player.mastery_cooldown_total = item.value("mastery_cooldown_total", 0.0f);
            player.mastery_strike = static_cast<MasteryAction>(item.value("mastery_strike", 0));
            player.dash_start_x = item.value("dash_start_x", 0.f);
            player.dash_start_y = item.value("dash_start_y", 0.f);
            player.dash_end_x = item.value("dash_end_x", 0.f);
            player.dash_end_y = item.value("dash_end_y", 0.f);
            player.last_inventory_sync_seq = item.value("last_inventory_sync_seq", 0);
            player.rune_placing_mode = item.value("rune_placing_mode", false);
            player.selected_rune_slot = item.value("selected_rune_slot", 0);
            player.selected_rune_type = item.value("selected_rune_type", 0);
            player.rune_slots = item.value("rune_slots", std::vector<int>{});
            player.mana = item.value("mana", 0.0f);
            player.max_mana = item.value("max_mana", 0.0f);
            player.grappling_cooldown_remaining = item.value("grappling_cooldown_remaining", 0.0f);
            player.grappling_cooldown_total = item.value("grappling_cooldown_total", 0.0f);
            player.rune_cooldown_remaining = item.value("rune_cooldown_remaining", std::vector<float>{});
            player.rune_cooldown_total = item.value("rune_cooldown_total", std::vector<float>{});
            player.rune_charge_counts = item.value("rune_charge_counts", std::vector<int>{});
            const auto status_it = item.find("status_effects");
            if (status_it != item.end() && status_it->is_array()) {
                for (const auto& status_item : *status_it) {
                    PlayerSnapshot::StatusEffectSnapshot status;
                    status.type = status_item.value("type", 0);
                    status.remaining_seconds = status_item.value("remaining_seconds", 0.0f);
                    status.total_seconds = status_item.value("total_seconds", 0.0f);
                    status.magnitude_per_second = status_item.value("magnitude_per_second", 0.0f);
                    status.visible = status_item.value("visible", true);
                    status.is_buff = status_item.value("is_buff", false);
                    status.source_id = status_item.value("source_id", -1);
                    status.progress = status_item.value("progress", 0.0f);
                    status.source_elapsed_seconds = status_item.value("source_elapsed_seconds", 0.0f);
                    status.burn_duration_seconds = status_item.value("burn_duration_seconds", 0.0f);
                    status.movement_speed_multiplier = status_item.value("movement_speed_multiplier", 1.0f);
                    status.source_active = status_item.value("source_active", false);
                    status.origin_source_id = status_item.value("origin_source_id", -1);
                    status.source_owner_player_id = status_item.value("source_owner_player_id", -1);
                    status.composite_effect_id = status_item.value("composite_effect_id", std::string{});
                    player.status_effects.push_back(status);
                }
            }
            player.item_slots = item.value("item_slots", std::vector<std::string>{});
            player.item_slot_counts = item.value("item_slot_counts", std::vector<int>{});
            player.item_slot_cooldown_remaining =
                item.value("item_slot_cooldown_remaining", std::vector<float>{});
            player.item_slot_cooldown_total = item.value("item_slot_cooldown_total", std::vector<float>{});
            player.weapon_slots = item.value("weapon_slots", std::vector<std::string>{});
            player.awaiting_respawn = item.value("awaiting_respawn", false);
            player.respawn_remaining = item.value("respawn_remaining", 0.0f);
            player.last_processed_move_seq = item.value("last_processed_move_seq", 0);
            out.players.push_back(player);
        }
    }

    const auto runes_it = json.find("runes");
    if (runes_it != json.end() && runes_it->is_array()) {
        for (const auto& item : *runes_it) {
            RuneSnapshot rune;
            rune.id = item.value("id", -1);
            rune.owner_player_id = item.value("owner_player_id", -1);
            rune.owner_team = item.value("owner_team", 0);
            rune.x = item.value("x", 0);
            rune.y = item.value("y", 0);
            rune.rune_type = item.value("rune_type", 0);
            rune.placement_order = item.value("placement_order", 0);
            rune.active = item.value("active", false);
            rune.volatile_cast = item.value("volatile_cast", false);
            rune.activation_total_seconds = item.value("activation_total_seconds", 0.0f);
            rune.activation_remaining_seconds = item.value("activation_remaining_seconds", 0.0f);
            rune.creates_influence_zone = item.value("creates_influence_zone", true);
            rune.earth_trap_state = item.value("earth_trap_state", 0);
            rune.earth_state_time = item.value("earth_state_time", 0.0f);
            rune.earth_state_duration = item.value("earth_state_duration", 0.0f);
            rune.earth_roots_spawned = item.value("earth_roots_spawned", false);
            rune.earth_roots_group_id = item.value("earth_roots_group_id", -1);
            rune.fire_storm_original_owner_player_id = item.value("fire_storm_original_owner_player_id", -1);
            rune.fire_storm_original_owner_team = item.value("fire_storm_original_owner_team", 0);
            rune.fire_storm_original_rune_type = item.value("fire_storm_original_rune_type", -1);
            rune.fire_storm_temporary = item.value("fire_storm_temporary", false);
            rune.fire_storm_source_rune = item.value("fire_storm_source_rune", false);
            rune.fire_storm_remaining_seconds = item.value("fire_storm_remaining_seconds", 0.0f);
            rune.fire_storm_visual_state = item.value("fire_storm_visual_state", 0);
            rune.fire_storm_visual_state_time = item.value("fire_storm_visual_state_time", 0.0f);
            rune.fire_storm_visual_state_duration = item.value("fire_storm_visual_state_duration", 0.0f);
            rune.fire_storm_revert_after_death = item.value("fire_storm_revert_after_death", false);
            rune.fire_storm_pending_removal = item.value("fire_storm_pending_removal", false);
            rune.castle_charging = item.value("castle_charging", false);
            rune.castle_id = item.value("castle_id", -1);
            rune.castle_charge_elapsed_seconds = item.value("castle_charge_elapsed_seconds", 0.0f);
            out.runes.push_back(rune);
        }
    }

    const auto projectiles_it = json.find("projectiles");
    if (projectiles_it != json.end() && projectiles_it->is_array()) {
        for (const auto& item : *projectiles_it) {
            ProjectileSnapshot projectile;
            projectile.id = item.value("id", -1);
            projectile.owner_player_id = item.value("owner_player_id", -1);
            projectile.owner_team = item.value("owner_team", 0);
            projectile.pos_x = item.value("pos_x", 0.0f);
            projectile.pos_y = item.value("pos_y", 0.0f);
            projectile.vel_x = item.value("vel_x", 0.0f);
            projectile.vel_y = item.value("vel_y", 0.0f);
            projectile.radius = item.value("radius", 0.0f);
            projectile.damage = item.value("damage", 0);
            projectile.animation_key = item.value("animation_key", std::string("projectile_fire_bolt"));
            projectile.emitter_enabled = item.value("emitter_enabled", false);
            projectile.emitter_emit_every_frames = item.value("emitter_emit_every_frames", 0);
            projectile.emitter_frame_counter = item.value("emitter_frame_counter", 0);
            projectile.alive = item.value("alive", true);
            out.projectiles.push_back(projectile);
        }
    }

    const auto fire_spirits_it = json.find("fire_spirits");
    if (fire_spirits_it != json.end() && fire_spirits_it->is_array()) {
        for (const auto& item : *fire_spirits_it) {
            FireSpiritSnapshot spirit;
            spirit.id = item.value("id", -1);
            spirit.flower_object_id = item.value("flower_object_id", -1);
            spirit.owner_player_id = item.value("owner_player_id", -1);
            spirit.owner_team = item.value("owner_team", 0);
            spirit.state = item.value("state", 0);
            spirit.pos_x = item.value("pos_x", 0.0f);
            spirit.pos_y = item.value("pos_y", 0.0f);
            spirit.vel_x = item.value("vel_x", 0.0f);
            spirit.vel_y = item.value("vel_y", 0.0f);
            spirit.target_world_x = item.value("target_world_x", 0.0f);
            spirit.target_world_y = item.value("target_world_y", 0.0f);
            spirit.spawn_order = item.value("spawn_order", 0);
            spirit.age_seconds = item.value("age_seconds", 0.0f);
            spirit.launch_world_x = item.value("launch_world_x", 0.0f);
            spirit.launch_world_y = item.value("launch_world_y", 0.0f);
            spirit.impact_world_x = item.value("impact_world_x", 0.0f);
            spirit.impact_world_y = item.value("impact_world_y", 0.0f);
            spirit.launch_time_seconds = item.value("launch_time_seconds", 0.0f);
            spirit.impact_time_seconds = item.value("impact_time_seconds", 0.0f);
            spirit.travel_duration_seconds = item.value("travel_duration_seconds", 0.0f);
            spirit.peak_height = item.value("peak_height", 0.0f);
            spirit.projectile_animation_time = item.value("projectile_animation_time", 0.0f);
            spirit.alive = item.value("alive", true);
            out.fire_spirits.push_back(spirit);
        }
    }

    const auto fire_wave_segments_it = json.find("fire_wave_segments");
    if (fire_wave_segments_it != json.end() && fire_wave_segments_it->is_array()) {
        for (const auto& item : *fire_wave_segments_it) {
            FireWaveSegmentSnapshot segment;
            segment.id = item.value("id", -1);
            segment.source_spirit_id = item.value("source_spirit_id", -1);
            segment.owner_player_id = item.value("owner_player_id", -1);
            segment.owner_team = item.value("owner_team", 0);
            segment.segment_index = item.value("segment_index", 0);
            segment.origin_world_x = item.value("origin_world_x", 0.0f);
            segment.origin_world_y = item.value("origin_world_y", 0.0f);
            segment.direction_radians = item.value("direction_radians", 0.0f);
            segment.start_time_seconds = item.value("start_time_seconds", 0.0f);
            segment.duration_seconds = item.value("duration_seconds", 0.0f);
            segment.range_world = item.value("range_world", 0.0f);
            segment.alive = item.value("alive", true);
            out.fire_wave_segments.push_back(segment);
        }
    }

    const auto embers_tile_modifiers_it = json.find("embers_tile_modifiers");
    if (embers_tile_modifiers_it != json.end() && embers_tile_modifiers_it->is_array()) {
        for (const auto& item : *embers_tile_modifiers_it) {
            EmbersTileModifierSnapshot modifier;
            modifier.id = item.value("id", -1);
            modifier.source_spirit_id = item.value("source_spirit_id", -1);
            modifier.owner_player_id = item.value("owner_player_id", -1);
            modifier.owner_team = item.value("owner_team", 0);
            modifier.cell_x = item.value("cell_x", 0);
            modifier.cell_y = item.value("cell_y", 0);
            modifier.remaining_seconds = item.value("remaining_seconds", 0.0f);
            modifier.total_seconds = item.value("total_seconds", 0.0f);
            modifier.alive = item.value("alive", true);
            out.embers_tile_modifiers.push_back(modifier);
        }
    }

    const auto walls_it = json.find("ice_walls");
    if (walls_it != json.end() && walls_it->is_array()) {
        for (const auto& item : *walls_it) {
            IceWallSnapshot wall;
            wall.id = item.value("id", -1);
            wall.owner_player_id = item.value("owner_player_id", -1);
            wall.owner_team = item.value("owner_team", 0);
            wall.cell_x = item.value("cell_x", 0);
            wall.cell_y = item.value("cell_y", 0);
            wall.state = item.value("state", 0);
            wall.state_time = item.value("state_time", 0.0f);
            wall.hp = item.value("hp", 0.0f);
            wall.alive = item.value("alive", true);
            out.ice_walls.push_back(wall);
        }
    }

    const auto objects_it = json.find("map_objects");
    if (objects_it != json.end() && objects_it->is_array()) {
        for (const auto& item : *objects_it) {
            MapObjectSnapshot object;
            object.id = item.value("id", -1);
            object.owner_player_id = item.value("owner_player_id", -1);
            object.owner_team = item.value("owner_team", 0);
            object.prototype_id = item.value("prototype_id", std::string{});
            object.cell_x = item.value("cell_x", 0);
            object.cell_y = item.value("cell_y", 0);
            object.object_type = item.value("object_type", 0);
            object.hp = item.value("hp", 0);
            object.stunned_until = item.value("stunned_until", 0.f);
            object.state = item.value("state", 0);
            object.state_time = item.value("state_time", 0.0f);
            object.death_duration = item.value("death_duration", 0.0f);
            object.collision_enabled = item.value("collision_enabled", false);
            object.alive = item.value("alive", true);
            out.map_objects.push_back(object);
        }
    }

    const auto castles_it = json.find("castles");
    if (castles_it != json.end() && castles_it->is_array()) {
        for (const auto& item : *castles_it) {
            CastleSnapshot castle;
            castle.id = item.value("id", -1);
            castle.team = item.value("team", 0);
            castle.cell_x = item.value("cell_x", 0);
            castle.cell_y = item.value("cell_y", 0);
            castle.map_object_id = item.value("map_object_id", -1);
            castle.level = item.value("level", 1);
            castle.total_energy = item.value("total_energy", 0.0f);
            castle.energy_into_current_level = item.value("energy_into_current_level", 0.0f);
            castle.energy_needed_for_next_level = item.value("energy_needed_for_next_level", 100.0f);
            castle.charge_port_offset_x = item.value("charge_port_offset_x", 0);
            castle.charge_port_offset_y = item.value("charge_port_offset_y", 0);
            out.castles.push_back(castle);
        }
    }

    const auto dummies_it = json.find("fire_storm_dummies");
    if (dummies_it != json.end() && dummies_it->is_array()) {
        for (const auto& item : *dummies_it) {
            FireStormDummySnapshot dummy;
            dummy.id = item.value("id", -1);
            dummy.owner_player_id = item.value("owner_player_id", -1);
            dummy.owner_team = item.value("owner_team", 0);
            dummy.cell_x = item.value("cell_x", 0);
            dummy.cell_y = item.value("cell_y", 0);
            dummy.state = item.value("state", 0);
            dummy.state_time = item.value("state_time", 0.0f);
            dummy.state_duration = item.value("state_duration", 0.0f);
            dummy.idle_lifetime_remaining_seconds = item.value("idle_lifetime_remaining_seconds", -1.0f);
            dummy.alive = item.value("alive", true);
            out.fire_storm_dummies.push_back(dummy);
        }
    }
    const auto casts_it = json.find("fire_storm_casts");
    if (casts_it != json.end() && casts_it->is_array()) {
        for (const auto& item : *casts_it) {
            FireStormCastSnapshot cast;
            cast.id = item.value("id", -1);
            cast.owner_player_id = item.value("owner_player_id", -1);
            cast.owner_team = item.value("owner_team", 0);
            cast.center_cell_x = item.value("center_cell_x", 0);
            cast.center_cell_y = item.value("center_cell_y", 0);
            cast.elapsed_seconds = item.value("elapsed_seconds", 0.0f);
            cast.duration_seconds = item.value("duration_seconds", 0.0f);
            cast.alive = item.value("alive", true);
            out.fire_storm_casts.push_back(cast);
        }
    }
    const auto roots_it = json.find("earth_roots_groups");
    if (roots_it != json.end() && roots_it->is_array()) {
        for (const auto& item : *roots_it) {
            EarthRootsGroupSnapshot group;
            group.id = item.value("id", -1);
            group.owner_player_id = item.value("owner_player_id", -1);
            group.owner_team = item.value("owner_team", 0);
            group.center_cell_x = item.value("center_cell_x", 0);
            group.center_cell_y = item.value("center_cell_y", 0);
            group.state = item.value("state", 0);
            group.state_time = item.value("state_time", 0.0f);
            group.state_duration = item.value("state_duration", 0.0f);
            group.idle_lifetime_remaining_seconds = item.value("idle_lifetime_remaining_seconds", 0.0f);
            group.active_for_gameplay = item.value("active_for_gameplay", false);
            group.alive = item.value("alive", true);
            out.earth_roots_groups.push_back(group);
        }
    }
    const auto hooks_it = json.find("grappling_hooks");
    if (hooks_it != json.end() && hooks_it->is_array()) {
        for (const auto& item : *hooks_it) {
            GrapplingHookSnapshot hook;
            hook.id = item.value("id", -1);
            hook.owner_player_id = item.value("owner_player_id", -1);
            hook.owner_team = item.value("owner_team", 0);
            hook.head_pos_x = item.value("head_pos_x", 0.0f);
            hook.head_pos_y = item.value("head_pos_y", 0.0f);
            hook.target_pos_x = item.value("target_pos_x", 0.0f);
            hook.target_pos_y = item.value("target_pos_y", 0.0f);
            hook.latch_point_x = item.value("latch_point_x", 0.0f);
            hook.latch_point_y = item.value("latch_point_y", 0.0f);
            hook.pull_destination_x = item.value("pull_destination_x", 0.0f);
            hook.pull_destination_y = item.value("pull_destination_y", 0.0f);
            hook.phase = item.value("phase", 0);
            hook.latch_target_type = item.value("latch_target_type", 0);
            hook.mode = item.value("mode", 0);
            hook.pull_distance_remaining = item.value("pull_distance_remaining", 0.0f);
            hook.latch_target_id = item.value("latch_target_id", -1);
            hook.latch_cell_x = item.value("latch_cell_x", 0);
            hook.latch_cell_y = item.value("latch_cell_y", 0);
            hook.latched = item.value("latched", false);
            hook.animation_time = item.value("animation_time", 0.0f);
            hook.pull_elapsed_seconds = item.value("pull_elapsed_seconds", 0.0f);
            hook.max_pull_duration_seconds = item.value("max_pull_duration_seconds", 0.0f);
            hook.alive = item.value("alive", true);
            out.grappling_hooks.push_back(hook);
        }
    }

    const auto removed_players_it = json.find("removed_player_ids");
    if (removed_players_it != json.end() && removed_players_it->is_array()) {
        for (const auto& item : *removed_players_it) {
            out.removed_player_ids.push_back(item.get<int>());
        }
    }
    const auto removed_runes_it = json.find("removed_rune_ids");
    if (removed_runes_it != json.end() && removed_runes_it->is_array()) {
        for (const auto& item : *removed_runes_it) {
            out.removed_rune_ids.push_back(item.get<int>());
        }
    }
    const auto removed_projectiles_it = json.find("removed_projectile_ids");
    if (removed_projectiles_it != json.end() && removed_projectiles_it->is_array()) {
        for (const auto& item : *removed_projectiles_it) {
            out.removed_projectile_ids.push_back(item.get<int>());
        }
    }
    const auto removed_fire_spirits_it = json.find("removed_fire_spirit_ids");
    if (removed_fire_spirits_it != json.end() && removed_fire_spirits_it->is_array()) {
        for (const auto& item : *removed_fire_spirits_it) {
            out.removed_fire_spirit_ids.push_back(item.get<int>());
        }
    }
    const auto removed_walls_it = json.find("removed_ice_wall_ids");
    if (removed_walls_it != json.end() && removed_walls_it->is_array()) {
        for (const auto& item : *removed_walls_it) {
            out.removed_ice_wall_ids.push_back(item.get<int>());
        }
    }
    const auto removed_objects_it = json.find("removed_map_object_ids");
    if (removed_objects_it != json.end() && removed_objects_it->is_array()) {
        for (const auto& item : *removed_objects_it) {
            out.removed_map_object_ids.push_back(item.get<int>());
        }
    }
    const auto removed_castles_it = json.find("removed_castle_ids");
    if (removed_castles_it != json.end() && removed_castles_it->is_array()) {
        for (const auto& item : *removed_castles_it) {
            out.removed_castle_ids.push_back(item.get<int>());
        }
    }
    const auto removed_dummies_it = json.find("removed_fire_storm_dummy_ids");
    if (removed_dummies_it != json.end() && removed_dummies_it->is_array()) {
        for (const auto& item : *removed_dummies_it) {
            out.removed_fire_storm_dummy_ids.push_back(item.get<int>());
        }
    }
    const auto removed_casts_it = json.find("removed_fire_storm_cast_ids");
    if (removed_casts_it != json.end() && removed_casts_it->is_array()) {
        for (const auto& item : *removed_casts_it) {
            out.removed_fire_storm_cast_ids.push_back(item.get<int>());
        }
    }
    const auto removed_roots_it = json.find("removed_earth_roots_group_ids");
    if (removed_roots_it != json.end() && removed_roots_it->is_array()) {
        for (const auto& item : *removed_roots_it) {
            out.removed_earth_roots_group_ids.push_back(item.get<int>());
        }
    }
    out.removed_rolling_band_ids = json.value("removed_rolling_band_ids", std::vector<int>{});
    out.removed_staff_orb_ids = json.value("removed_staff_orb_ids", std::vector<int>{});
    const auto removed_hooks_it = json.find("removed_grappling_hook_ids");
    if (removed_hooks_it != json.end() && removed_hooks_it->is_array()) {
        for (const auto& item : *removed_hooks_it) {
            out.removed_grappling_hook_ids.push_back(item.get<int>());
        }
    }

    return out;
}

nlohmann::json ToJson(const LobbyStateMessage& message) {
    nlohmann::json out;
    out["host_can_start"] = message.host_can_start;
    out["auto_fill"] = message.auto_fill;
    out["allow_cheats"] = message.allow_cheats;
    out["mode_type"] = message.mode_type;
    out["round_time_seconds"] = message.round_time_seconds;
    out["best_of_target_kills"] = message.best_of_target_kills;
    out["zone_enabled"] = message.zone_enabled;
    out["shrink_tiles_per_second"] = message.shrink_tiles_per_second;
    out["shrink_start_seconds"] = message.shrink_start_seconds;
    out["min_arena_radius_tiles"] = message.min_arena_radius_tiles;
    out["selected_map_key"] = message.selected_map_key;
    out["selected_map_label"] = message.selected_map_label;
    out["preview_generation"] = message.preview_generation;
    out["preview_png_bytes"] = nlohmann::json::array();
    for (uint8_t byte : message.preview_png_bytes) {
        out["preview_png_bytes"].push_back(byte);
    }
    out["players"] = nlohmann::json::array();
    for (const auto& player : message.players) {
        out["players"].push_back({{"player_id", player.player_id}, {"name", player.name}, {"team", player.team}});
    }
    return out;
}

std::optional<LobbyStateMessage> LobbyStateFromJson(const nlohmann::json& json) {
    LobbyStateMessage out;
    out.host_can_start = json.value("host_can_start", false);
    out.auto_fill = json.value("auto_fill", false);
    out.allow_cheats = json.value("allow_cheats", false);
    out.mode_type = json.value("mode_type", 0);
    out.round_time_seconds = json.value("round_time_seconds", 0);
    out.best_of_target_kills = json.value("best_of_target_kills", 0);
    out.zone_enabled = json.value("zone_enabled", true);
    out.shrink_tiles_per_second = json.value("shrink_tiles_per_second", 0.0f);
    out.shrink_start_seconds = json.value("shrink_start_seconds", 0.0f);
    out.min_arena_radius_tiles = json.value("min_arena_radius_tiles", 0.0f);
    out.selected_map_key = json.value("selected_map_key", std::string{});
    out.selected_map_label = json.value("selected_map_label", std::string{});
    out.preview_generation = json.value("preview_generation", 0);

    const auto players_it = json.find("players");
    if (players_it != json.end() && players_it->is_array()) {
        for (const auto& item : *players_it) {
            LobbyPlayerInfo info;
            info.player_id = item.value("player_id", -1);
            info.name = item.value("name", std::string{});
            info.team = item.value("team", Constants::kTeamRed);
            out.players.push_back(info);
        }
    }
    const auto preview_it = json.find("preview_png_bytes");
    if (preview_it != json.end() && preview_it->is_array()) {
        out.preview_png_bytes.reserve(preview_it->size());
        for (const auto& item : *preview_it) {
            out.preview_png_bytes.push_back(item.get<uint8_t>());
        }
    }

    return out;
}

nlohmann::json ToJson(const MatchStartMessage& message) {
    return {{"start", message.start}, {"transfer_id", message.transfer_id}, {"map_key", message.map_key}};
}

std::optional<MatchStartMessage> MatchStartFromJson(const nlohmann::json& json) {
    MatchStartMessage out;
    out.start = json.value("start", true);
    out.transfer_id = json.value("transfer_id", 0);
    out.map_key = json.value("map_key", std::string{});
    return out;
}

nlohmann::json ToJson(const MapTransferBeginMessage& message) {
    return {{"transfer_id", message.transfer_id},
            {"map_key", message.map_key},
            {"map_filename", message.map_filename},
            {"total_bytes", message.total_bytes},
            {"chunk_count", message.chunk_count},
            {"checksum", message.checksum}};
}

std::optional<MapTransferBeginMessage> MapTransferBeginFromJson(const nlohmann::json& json) {
    MapTransferBeginMessage out;
    out.transfer_id = json.value("transfer_id", 0);
    out.map_key = json.value("map_key", std::string{});
    out.map_filename = json.value("map_filename", std::string{});
    out.total_bytes = json.value("total_bytes", 0u);
    out.chunk_count = json.value("chunk_count", 0u);
    out.checksum = json.value("checksum", 0u);
    return out;
}

nlohmann::json ToJson(const MapTransferChunkMessage& message) {
    nlohmann::json out = {{"transfer_id", message.transfer_id}, {"chunk_index", message.chunk_index}};
    out["bytes"] = nlohmann::json::array();
    for (uint8_t byte : message.bytes) {
        out["bytes"].push_back(byte);
    }
    return out;
}

std::optional<MapTransferChunkMessage> MapTransferChunkFromJson(const nlohmann::json& json) {
    MapTransferChunkMessage out;
    out.transfer_id = json.value("transfer_id", 0);
    out.chunk_index = json.value("chunk_index", 0u);
    const auto bytes_it = json.find("bytes");
    if (bytes_it != json.end() && bytes_it->is_array()) {
        out.bytes.reserve(bytes_it->size());
        for (const auto& item : *bytes_it) {
            out.bytes.push_back(item.get<uint8_t>());
        }
    }
    return out;
}

nlohmann::json ToJson(const MapTransferCompleteMessage& message) {
    return {{"transfer_id", message.transfer_id}, {"checksum", message.checksum}};
}

std::optional<MapTransferCompleteMessage> MapTransferCompleteFromJson(const nlohmann::json& json) {
    MapTransferCompleteMessage out;
    out.transfer_id = json.value("transfer_id", 0);
    out.checksum = json.value("checksum", 0u);
    return out;
}
