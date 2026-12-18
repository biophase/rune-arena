#pragma once

#include <string>

#include "core/constants.h"
#include "game/game_types.h"

struct UserSettings {
    std::string player_name = "Player";
    int window_width = 1280;
    int window_height = 720;
    bool fullscreen = true;
    float master_volume = 1.0f;
    float music_volume = 1.0f;
    float sfx_volume = 1.0f;
    int target_fps = 144;
    bool show_fps = true;
    bool show_collision_shapes = false;
    bool show_trail_geometry = false;
    bool show_network_debug_panel = true;
    bool auto_pick_replace_equipment = true;
    bool hide_own_influence_zones = false;
    bool enable_influence_zone_system = true;
    bool lobby_zone_enabled = true;
    float lobby_shrink_tiles_per_second = Constants::kDefaultShrinkTilesPerSecond;
    float lobby_min_arena_radius_tiles = Constants::kDefaultMinArenaRadiusTiles;
    int lobby_mode_type = static_cast<int>(MatchModeType::MostKillsTimed);
    int lobby_match_length_seconds = Constants::kDefaultMatchDurationSeconds;
    int lobby_best_of_target_kills = Constants::kDefaultBestOfTargetKills;
    float lobby_shrink_start_seconds = Constants::kDefaultShrinkStartSeconds;
};
