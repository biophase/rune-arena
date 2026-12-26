#pragma once

#include <string>
#include <vector>

#include <raylib.h>

#include "net/network_messages.h"

struct LobbyUiResult {
    bool manage_bots = false;
    bool copy_code = false;
    bool request_start_match = false;
    bool request_leave = false;
    bool request_toggle_mode_type = false;
    bool request_toggle_zone_enabled = false;
    bool request_toggle_allow_cheats = false;
    bool request_decrease_round_time = false;
    bool request_increase_round_time = false;
    bool request_decrease_best_of = false;
    bool request_increase_best_of = false;
    bool request_decrease_shrink_rate = false;
    bool request_increase_shrink_rate = false;
    bool request_decrease_shrink_start = false;
    bool request_increase_shrink_start = false;
    bool request_decrease_min_radius = false;
    bool request_increase_min_radius = false;
    bool selected_map_changed = false;
    int selected_map_index = 0;
    bool map_dropdown_edit_mode = false;
};

LobbyUiResult DrawLobby(const std::vector<LobbyPlayerInfo>& players, bool is_host, const std::string& room_label,
                        int mode_type, int round_time_seconds, int best_of_target_kills,
                        bool zone_enabled, bool allow_cheats, float shrink_tiles_per_second, float shrink_start_seconds,
                        float min_arena_radius_tiles,
                        const std::string& mode_name, const std::string& connection_status,
                        const std::string& selected_map_label, const std::string& map_options_text,
                        int selected_map_index, bool map_dropdown_edit_mode, const Texture2D* preview_texture,
                        bool has_preview_texture, const std::string& preview_status_text,
                        int local_id, bool show_code, bool code_copied, bool auto_fill);
