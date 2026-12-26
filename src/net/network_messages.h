#pragma once

#include <optional>
#include <cstdint>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "game/breach.h"
#include "game/staff_orb.h"
#include "game/rolling_band.h"
#include "game/game_types.h"
#include "game/healing_field.h"
#include "game/match_state.h"
#include "game/player.h"

struct ClientInputMessage {
    int player_id = -1;
    int tick = 0;
    float move_x = 0.0f;
    float move_y = 0.0f;
    float aim_x = 0.0f;
    float aim_y = 0.0f;
    bool primary_pressed = false;
    bool primary_held = false;
    bool cancel_primary = false;
    bool grappling_pressed = false;
    int request_rune_type = -1;
    std::string request_item_id;
    int remote_action_seq = -1; // Derived by the host, never sent as a separate field.
    int observed_press_seq = -1;
    int observed_hold_ticks = 0;
    int ticks_since_move = -1; // Host-side lifetime of the last received movement.
    bool toggle_inventory_mode = false;
    int seq = 0;
    float local_dt = 0.0f;
};

struct ClientMoveMessage {
    int match_id = 0;
    int held_since_seq = -1;
    int player_id = -1;
    int seq = 0;
    int tick = 0;
    int last_received_snapshot_id = 0;
    float move_x = 0.0f;
    float move_y = 0.0f;
    float aim_x = 0.0f;
    float aim_y = 0.0f;
};

struct ClientActionMessage {
    int match_id = 0;
    int player_id = -1;
    int seq = 0;
    int last_received_snapshot_id = 0;
    bool primary_pressed = false;
    bool primary_held = false;
    bool cancel_primary = false;
    bool grappling_pressed = false;
    int request_rune_type = -1;
    std::string request_item_id;
    bool inventory_open = false;
    float aim_x = 0.0f;
    float aim_y = 0.0f;
    bool has_inventory_layout_sync = false;
    bool weapon_mastery = false;
    StatUpgrades stat_upgrades;
    int selected_rune_slot = 0;
    std::vector<int> rune_slots;
    std::vector<std::string> item_slots;
    std::vector<int> item_slot_counts;
    std::vector<float> item_slot_cooldown_remaining;
    std::vector<float> item_slot_cooldown_total;
    bool request_world_drop = false;
    int world_drop_slot_family = 0;
    int world_drop_slot_index = -1;
    bool world_drop_single_instance = false;
};

enum class ChatChannel : int {
    Global = 0,
    Team = 1,
    Private = 2,
};

struct ChatSubmitMessage {
    int sender_player_id = -1;
    ChatChannel channel = ChatChannel::Global;
    int target_player_id = -1;
    std::string text;
};

struct ConsoleTextSpanMessage {
    std::string text;
    uint8_t r = 255;
    uint8_t g = 255;
    uint8_t b = 255;
    uint8_t a = 255;
};

struct ConsoleMessage {
    std::vector<ConsoleTextSpanMessage> spans;
    float lifetime_seconds = 5.0f;
};

struct PlayerSnapshot {
    // Internal binary delta flag. Always expanded before gameplay sees the state.
    bool frame_only = false;
    uint8_t knockback_ticks = 0;
    float knockback_x = 0.0f;
    float knockback_y = 0.0f;
    int id = -1;
    int team = 0;
    float pos_x = 0.0f;
    float pos_y = 0.0f;
    float vel_x = 0.0f;
    float vel_y = 0.0f;
    bool riding_band = false;
    uint8_t opponent_opacity = 255;
    float aim_dir_x = 1.0f;
    float aim_dir_y = 0.0f;
    int hp = 100;
    int kills = 0;
    int deaths = 0;
    int assists = 0;
    float castle_energy = 0.0f;
    bool alive = true;
    int facing = 0;
    int action_state = 0;
    RecentSwing last_swing;
    float melee_active_remaining = 0.0f;
    float melee_cooldown_remaining = 0.0f;
    bool weapon_mastery = false;
    StatUpgrades stat_upgrades;
    float mastery_charge_seconds = 0.0f;
    float mastery_cooldown_remaining = 0.0f;
    float mastery_cooldown_total = 0.0f;
    MasteryAction mastery_strike = MasteryAction::None;
    float dash_start_x = 0, dash_start_y = 0, dash_end_x = 0, dash_end_y = 0;
    int last_inventory_sync_seq = 0;
    bool rune_placing_mode = false;
    int selected_rune_slot = 0;
    int selected_rune_type = 0;
    std::vector<int> rune_slots;
    float mana = 0.0f;
    float max_mana = 0.0f;
    float grappling_cooldown_remaining = 0.0f;
    float grappling_cooldown_total = 0.0f;
    std::vector<float> rune_cooldown_remaining;
    std::vector<float> rune_cooldown_total;
    std::vector<int> rune_charge_counts;
    struct StatusEffectSnapshot {
        int type = 0;
        float remaining_seconds = 0.0f;
        float total_seconds = 0.0f;
        float magnitude_per_second = 0.0f;
        bool visible = true;
        bool is_buff = false;
        int source_id = -1;
        float progress = 0.0f;
        float source_elapsed_seconds = 0.0f;
        float burn_duration_seconds = 0.0f;
        float movement_speed_multiplier = 1.0f;
        bool source_active = false;
        int origin_source_id = -1;
        int source_owner_player_id = -1;
        std::string composite_effect_id;

        bool operator==(const StatusEffectSnapshot& other) const {
            return type == other.type && remaining_seconds == other.remaining_seconds &&
                   total_seconds == other.total_seconds && magnitude_per_second == other.magnitude_per_second &&
                   visible == other.visible && is_buff == other.is_buff && source_id == other.source_id &&
                   progress == other.progress && source_elapsed_seconds == other.source_elapsed_seconds &&
                   burn_duration_seconds == other.burn_duration_seconds &&
                   movement_speed_multiplier == other.movement_speed_multiplier &&
                   source_active == other.source_active && origin_source_id == other.origin_source_id &&
                   source_owner_player_id == other.source_owner_player_id &&
                   composite_effect_id == other.composite_effect_id;
        }
    };
    std::vector<StatusEffectSnapshot> status_effects;
    std::vector<std::string> item_slots;
    std::vector<int> item_slot_counts;
    std::vector<float> item_slot_cooldown_remaining;
    std::vector<float> item_slot_cooldown_total;
    std::vector<std::string> weapon_slots;
    bool awaiting_respawn = false;
    float respawn_remaining = 0.0f;
    int last_processed_move_seq = 0;
};

struct RuneSnapshot {
    int id = -1;
    int owner_player_id = -1;
    int owner_team = 0;
    int x = 0;
    int y = 0;
    int rune_type = 0;
    int placement_order = 0;
    bool active = false;
    bool volatile_cast = false;
    float activation_total_seconds = 0.0f;
    float activation_remaining_seconds = 0.0f;
    bool creates_influence_zone = true;
    int earth_trap_state = 0;
    float earth_state_time = 0.0f;
    float earth_state_duration = 0.0f;
    bool earth_roots_spawned = false;
    int earth_roots_group_id = -1;
    int fire_storm_original_owner_player_id = -1;
    int fire_storm_original_owner_team = 0;
    int fire_storm_original_rune_type = -1;
    bool fire_storm_temporary = false;
    bool fire_storm_source_rune = false;
    float fire_storm_remaining_seconds = 0.0f;
    int fire_storm_visual_state = 0;
    float fire_storm_visual_state_time = 0.0f;
    float fire_storm_visual_state_duration = 0.0f;
    bool fire_storm_revert_after_death = false;
    bool fire_storm_pending_removal = false;
    bool castle_charging = false;
    int castle_id = -1;
    float castle_charge_elapsed_seconds = 0.0f;
};

struct CastleSnapshot {
    int id = -1;
    int team = 0;
    int cell_x = 0;
    int cell_y = 0;
    int map_object_id = -1;
    int level = 1;
    float total_energy = 0.0f;
    float energy_into_current_level = 0.0f;
    float energy_needed_for_next_level = 100.0f;
    int charge_port_offset_x = 0;
    int charge_port_offset_y = 0;
};

struct ProjectileSnapshot {
    int id = -1;
    int owner_player_id = -1;
    int owner_team = 0;
    float pos_x = 0.0f;
    float pos_y = 0.0f;
    float vel_x = 0.0f;
    float vel_y = 0.0f;
    float radius = 0.0f;
    int damage = 0;
    std::string animation_key;
    bool emitter_enabled = false;
    int emitter_emit_every_frames = 0;
    int emitter_frame_counter = 0;
    bool alive = true;
};

struct FireSpiritSnapshot {
    int id = -1;
    int flower_object_id = -1;
    int owner_player_id = -1;
    int owner_team = 0;
    int state = 0;
    float pos_x = 0.0f;
    float pos_y = 0.0f;
    float vel_x = 0.0f;
    float vel_y = 0.0f;
    float target_world_x = 0.0f;
    float target_world_y = 0.0f;
    int spawn_order = 0;
    float age_seconds = 0.0f;
    float launch_world_x = 0.0f;
    float launch_world_y = 0.0f;
    float impact_world_x = 0.0f;
    float impact_world_y = 0.0f;
    float launch_time_seconds = 0.0f;
    float impact_time_seconds = 0.0f;
    float travel_duration_seconds = 0.0f;
    float peak_height = 0.0f;
    float projectile_animation_time = 0.0f;
    bool alive = true;
};

struct FireWaveSegmentSnapshot {
    int id = -1;
    int source_spirit_id = -1;
    int owner_player_id = -1;
    int owner_team = 0;
    int segment_index = 0;
    float origin_world_x = 0.0f;
    float origin_world_y = 0.0f;
    float direction_radians = 0.0f;
    float start_time_seconds = 0.0f;
    float duration_seconds = 0.0f;
    float range_world = 0.0f;
    bool alive = true;
};

struct EmbersTileModifierSnapshot {
    int id = -1;
    int source_spirit_id = -1;
    int owner_player_id = -1;
    int owner_team = 0;
    int cell_x = 0;
    int cell_y = 0;
    float remaining_seconds = 0.0f;
    float total_seconds = 0.0f;
    bool alive = true;
};

struct IceWallSnapshot {
    int id = -1;
    int owner_player_id = -1;
    int owner_team = 0;
    int cell_x = 0;
    int cell_y = 0;
    int state = 0;
    float state_time = 0.0f;
    float hp = 0.0f;
    bool alive = true;
};

struct MapObjectSnapshot {
    int id = -1;
    int owner_player_id = -1;
    int owner_team = 0;
    std::string prototype_id;
    int cell_x = 0;
    int cell_y = 0;
    int object_type = 0;
    int hp = 0;
    float stunned_until = 0.0f;
    int state = 0;
    float state_time = 0.0f;
    float death_duration = 0.0f;
    bool collision_enabled = false;
    bool alive = true;
};

struct FireStormDummySnapshot {
    int id = -1;
    int owner_player_id = -1;
    int owner_team = 0;
    int cell_x = 0;
    int cell_y = 0;
    int state = 0;
    float state_time = 0.0f;
    float state_duration = 0.0f;
    float idle_lifetime_remaining_seconds = -1.0f;
    bool alive = true;
};

struct FireStormCastSnapshot {
    int id = -1;
    int owner_player_id = -1;
    int owner_team = 0;
    int center_cell_x = 0;
    int center_cell_y = 0;
    std::vector<int> source_cell_x;
    std::vector<int> source_cell_y;
    std::vector<int> target_cell_x;
    std::vector<int> target_cell_y;
    float elapsed_seconds = 0.0f;
    float duration_seconds = 0.0f;
    bool alive = true;
};

struct EarthRootsGroupSnapshot {
    int id = -1;
    int owner_player_id = -1;
    int owner_team = 0;
    int center_cell_x = 0;
    int center_cell_y = 0;
    int state = 0;
    float state_time = 0.0f;
    float state_duration = 0.0f;
    float idle_lifetime_remaining_seconds = 0.0f;
    bool active_for_gameplay = false;
    bool alive = true;
};

struct GrapplingHookSnapshot {
    int id = -1;
    int owner_player_id = -1;
    int owner_team = 0;
    float head_pos_x = 0.0f;
    float head_pos_y = 0.0f;
    float target_pos_x = 0.0f;
    float target_pos_y = 0.0f;
    float latch_point_x = 0.0f;
    float latch_point_y = 0.0f;
    float pull_destination_x = 0.0f;
    float pull_destination_y = 0.0f;
    int phase = 0;
    int latch_target_type = 0;
    int mode = 0;
    float pull_distance_remaining = 0.0f;
    int latch_target_id = -1;
    int latch_cell_x = 0;
    int latch_cell_y = 0;
    bool latched = false;
    float animation_time = 0.0f;
    float pull_elapsed_seconds = 0.0f;
    float max_pull_duration_seconds = 0.0f;
    bool alive = true;
};

struct ServerSnapshotMessage {
    int match_id = 0;
    int server_tick = 0;
    int snapshot_id = 0;
    int base_snapshot_id = 0;
    bool is_delta = false;
    float simulation_time_seconds = 0.0f;
    float time_remaining = 0.0f;
    bool zone_enabled = true;
    float shrink_tiles_per_second = 0.0f;
    float min_arena_radius_tiles = 0.0f;
    float arena_radius_tiles = 0.0f;
    float arena_radius_world = 0.0f;
    float arena_center_world_x = 0.0f;
    float arena_center_world_y = 0.0f;
    uint16_t start_countdown_ticks = 0;
    bool match_running = false;
    bool match_finished = false;
    int red_team_kills = 0;
    int blue_team_kills = 0;
    std::vector<KillTimelinePoint> kill_timeline;

    std::vector<PlayerSnapshot> players;
    std::vector<int> removed_player_ids;
    std::vector<RuneSnapshot> runes;
    std::vector<int> removed_rune_ids;
    std::vector<ProjectileSnapshot> projectiles;
    std::vector<int> removed_projectile_ids;
    std::vector<FireSpiritSnapshot> fire_spirits;
    std::vector<int> removed_fire_spirit_ids;
    std::vector<HealingFieldCast> healing_fields;
    std::vector<BreachCast> breaches;
    std::vector<StaffOrb> staff_orbs;
    std::vector<int> removed_staff_orb_ids;
    std::vector<RollingBand> rolling_bands;
    std::vector<int> removed_rolling_band_ids;
    std::vector<FireWaveSegmentSnapshot> fire_wave_segments;
    std::vector<int> removed_fire_wave_segment_ids;
    std::vector<EmbersTileModifierSnapshot> embers_tile_modifiers;
    std::vector<int> removed_embers_tile_modifier_ids;
    std::vector<IceWallSnapshot> ice_walls;
    std::vector<int> removed_ice_wall_ids;
    std::vector<MapObjectSnapshot> map_objects;
    std::vector<int> removed_map_object_ids;
    std::vector<CastleSnapshot> castles;
    std::vector<int> removed_castle_ids;
    std::vector<FireStormDummySnapshot> fire_storm_dummies;
    std::vector<int> removed_fire_storm_dummy_ids;
    std::vector<FireStormCastSnapshot> fire_storm_casts;
    std::vector<int> removed_fire_storm_cast_ids;
    std::vector<EarthRootsGroupSnapshot> earth_roots_groups;
    std::vector<int> removed_earth_roots_group_ids;
    std::vector<GrapplingHookSnapshot> grappling_hooks;
    std::vector<int> removed_grappling_hook_ids;
};

struct LobbyPlayerInfo {
    int player_id = -1;
    std::string name;
    int team = Constants::kTeamRed;
};

struct LobbyStateMessage {
    std::vector<LobbyPlayerInfo> players;
    bool host_can_start = false;
    bool auto_fill = false;
    bool allow_cheats = false;
    int mode_type = 0;
    int round_time_seconds = 0;
    int best_of_target_kills = 0;
    bool zone_enabled = true;
    float shrink_tiles_per_second = 0.0f;
    float shrink_start_seconds = 0.0f;
    float min_arena_radius_tiles = 0.0f;
    std::string selected_map_key;
    std::string selected_map_label;
    int preview_generation = 0;
    std::vector<uint8_t> preview_png_bytes;
};

struct MatchStartMessage {
    bool start = true;
    int transfer_id = 0;
    std::string map_key;
};

struct MapTransferBeginMessage {
    int transfer_id = 0;
    std::string map_key;
    std::string map_filename;
    uint32_t total_bytes = 0;
    uint32_t chunk_count = 0;
    uint32_t checksum = 0;
};

struct MapTransferChunkMessage {
    int transfer_id = 0;
    uint32_t chunk_index = 0;
    std::vector<uint8_t> bytes;
};

struct MapTransferCompleteMessage {
    int transfer_id = 0;
    uint32_t checksum = 0;
};

struct ConsoleMessageNet {
    ConsoleMessage message;
};

struct FireSpiritLaunchMessage {
    int spirit_id = -1;
    int flower_object_id = -1;
    int owner_player_id = -1;
    int owner_team = 0;
    float launch_world_x = 0.0f;
    float launch_world_y = 0.0f;
    float impact_world_x = 0.0f;
    float impact_world_y = 0.0f;
    float launch_time_seconds = 0.0f;
    float travel_duration_seconds = 0.0f;
    float peak_height = 0.0f;
};

// Optional lead-in to a fire wave. The wave's origin and start time are
// already the teleport destination and arrival time.
struct FireWaveTeleport {
    float from_x = 0.0f;
    float from_y = 0.0f;
    float duration_seconds = 0.0f;
};

struct FireWaveStartMessage {
    int source_spirit_id = -1;
    int owner_player_id = -1;
    int owner_team = 0;
    float origin_world_x = 0.0f;
    float origin_world_y = 0.0f;
    float start_time_seconds = 0.0f;
    float duration_seconds = 0.0f;
    float range_world = 0.0f;
    std::optional<FireWaveTeleport> teleport = std::nullopt;
};

// Sent once per consumed Arcane cell, even when it completes multiple spells.
struct ArcanePuffMessage {
    int cell_x = 0;
    int cell_y = 0;
    float start_time_seconds = 0.0f;
};

nlohmann::json ToJson(const ClientInputMessage& message);
std::optional<ClientInputMessage> ClientInputFromJson(const nlohmann::json& json);
nlohmann::json ToJson(const ClientMoveMessage& message);
std::optional<ClientMoveMessage> ClientMoveFromJson(const nlohmann::json& json);
nlohmann::json ToJson(const ClientActionMessage& message);
std::optional<ClientActionMessage> ClientActionFromJson(const nlohmann::json& json);
nlohmann::json ToJson(const ChatSubmitMessage& message);
std::optional<ChatSubmitMessage> ChatSubmitFromJson(const nlohmann::json& json);
nlohmann::json ToJson(const ConsoleMessage& message);
std::optional<ConsoleMessage> ConsoleMessageFromJson(const nlohmann::json& json);
nlohmann::json ToJson(const ConsoleMessageNet& message);
std::optional<ConsoleMessageNet> ConsoleMessageNetFromJson(const nlohmann::json& json);
nlohmann::json ToJson(const FireSpiritLaunchMessage& message);
std::optional<FireSpiritLaunchMessage> FireSpiritLaunchFromJson(const nlohmann::json& json);
nlohmann::json ToJson(const FireWaveStartMessage& message);
std::optional<FireWaveStartMessage> FireWaveStartFromJson(const nlohmann::json& json);

nlohmann::json ToJson(const ServerSnapshotMessage& message);
std::optional<ServerSnapshotMessage> ServerSnapshotFromJson(const nlohmann::json& json);

nlohmann::json ToJson(const LobbyStateMessage& message);
std::optional<LobbyStateMessage> LobbyStateFromJson(const nlohmann::json& json);

nlohmann::json ToJson(const MatchStartMessage& message);
std::optional<MatchStartMessage> MatchStartFromJson(const nlohmann::json& json);

nlohmann::json ToJson(const MapTransferBeginMessage& message);
std::optional<MapTransferBeginMessage> MapTransferBeginFromJson(const nlohmann::json& json);
nlohmann::json ToJson(const MapTransferChunkMessage& message);
std::optional<MapTransferChunkMessage> MapTransferChunkFromJson(const nlohmann::json& json);
nlohmann::json ToJson(const MapTransferCompleteMessage& message);
std::optional<MapTransferCompleteMessage> MapTransferCompleteFromJson(const nlohmann::json& json);
