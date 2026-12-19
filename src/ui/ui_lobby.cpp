#include "ui/ui_lobby.h"

#include <algorithm>

#include <raylib.h>
#include <raygui.h>

#include "game/game_types.h"

namespace {

std::string FormatMmSs(int total_seconds) {
    const int minutes = total_seconds / 60;
    const int seconds = total_seconds % 60;
    return TextFormat("%d:%02d", minutes, seconds);
}

}  // namespace

LobbyUiResult DrawLobby(const std::vector<LobbyPlayerInfo>& players, bool is_host, const std::string& host_display_ip,
                        int mode_type, int round_time_seconds, int best_of_target_kills,
                        bool zone_enabled, bool allow_cheats, float shrink_tiles_per_second, float shrink_start_seconds,
                        float min_arena_radius_tiles,
                        const std::string& mode_name, const std::string& connection_status,
                        const std::string& selected_map_label, const std::string& map_options_text,
                        int selected_map_index, bool map_dropdown_edit_mode, const Texture2D* preview_texture,
                        bool has_preview_texture, const std::string& preview_status_text) {
    LobbyUiResult result;
    result.selected_map_index = selected_map_index;
    result.map_dropdown_edit_mode = map_dropdown_edit_mode;

    const int panel_w = std::clamp(GetScreenWidth() - 32, 740, 1120);
    const int panel_h = std::clamp(GetScreenHeight() - 32, 480, 620);
    const int panel_x = (GetScreenWidth() - panel_w) / 2;
    const int panel_y = (GetScreenHeight() - panel_h) / 2;
    const bool compact = panel_w < 960;
    const int pad = compact ? 16 : 26;
    const int left = panel_x + pad;
    const int right = panel_x + panel_w - pad;
    const int inner_w = right - left;
    const int rules_w = inner_w * 44 / 100;
    const int map_w = inner_w * 28 / 100;
    const int map_x = right - map_w;
    const int players_x = left + rules_w + pad;
    const int players_w = map_x - pad - players_x;
    const int heading_y = panel_y + 86;
    const int body_y = heading_y + 36;
    const int footer_y = panel_y + panel_h - 76;
    const int body_h = footer_y - body_y - 12;
    const int row_h = body_h / 7;
    const int button_h = std::min(36, row_h - 8);
    const int font = compact ? 16 : 18;
    const Color muted = {170, 180, 201, 255};
    const Color divider = {75, 82, 95, 255};
    const int old_size = GuiGetStyle(DEFAULT, TEXT_SIZE);
    GuiSetStyle(DEFAULT, TEXT_SIZE, 16);
    const auto bounds = [](int x, int y, int w, int h) {
        return Rectangle{static_cast<float>(x), static_cast<float>(y), static_cast<float>(w), static_cast<float>(h)};
    };

    DrawRectangle(panel_x, panel_y, panel_w, panel_h, Color{20, 23, 30, 255});
    DrawRectangleLines(panel_x, panel_y, panel_w, panel_h, divider);
    DrawText("Lobby", left, panel_y + 19, 30, RAYWHITE);
    DrawText(TextFormat("Host: %s", host_display_ip.c_str()), left + 122, panel_y + 27, font, muted);
    DrawText(connection_status.c_str(), right - MeasureText(connection_status.c_str(), 16), panel_y + 27, 16,
             Color{168, 220, 188, 255});
    DrawLine(left, panel_y + 66, right, panel_y + 66, divider);
    DrawLine(left, footer_y, right, footer_y, divider);

    DrawText("Match Settings", left, heading_y, 22, RAYWHITE);
    const int controls_w = compact ? 84 : 110;
    const int controls_x = left + rules_w - controls_w;
    const auto row = [&](int index, const char* label, const char* value) {
        const int center = body_y + index * row_h + row_h / 2;
        DrawText(label, left, center - font / 2, font, muted);
        DrawText(value, left + rules_w * 41 / 100, center - font / 2, font, RAYWHITE);
        return center - button_h / 2;
    };
    const auto toggle = [&](int y) {
        return is_host && GuiButton(bounds(controls_x, y, controls_w, button_h), "Toggle");
    };
    const auto stepper = [&](int y, bool& decrease, bool& increase) {
        if (!is_host) return;
        const int width = (controls_w - 8) / 2;
        decrease = GuiButton(bounds(controls_x, y, width, button_h), "-");
        increase = GuiButton(bounds(controls_x + width + 8, y, width, button_h), "+");
    };

    const bool castle = mode_type == static_cast<int>(MatchModeType::CastleCharge);
    result.request_toggle_mode_type = toggle(row(0, "Mode", compact && castle ? "Castle" : mode_name.c_str()));
    if (mode_type != static_cast<int>(MatchModeType::BestOfKills)) {
        stepper(row(1, "Round Time", FormatMmSs(round_time_seconds).c_str()),
                result.request_decrease_round_time, result.request_increase_round_time);
    } else {
        stepper(row(1, "Best Of Kills", TextFormat("%d", best_of_target_kills)),
                result.request_decrease_best_of, result.request_increase_best_of);
    }
    result.request_toggle_allow_cheats = toggle(row(2, "Allow Cheats", allow_cheats ? "Enabled" : "Disabled"));
    if (castle) {
        const int text_y = body_y + 3 * row_h + 8;
        DrawLine(left, text_y, left + rules_w, text_y, divider);
        DrawText("Castle Charge", left, text_y + 14, 20, RAYWHITE);
        DrawText("Fill altar slots with runes.", left, text_y + 48, 16, muted);
        DrawText("Bring Catalysts to your castle.", left, text_y + 71, 16, muted);
        DrawText("First to level 5 wins.", left, text_y + 94, 16, RAYWHITE);
        DrawText("At timeout, highest charge wins.", left, text_y + 117, 16, RAYWHITE);
    } else {
        result.request_toggle_zone_enabled = toggle(row(3, "Zone", zone_enabled ? "Enabled" : "Disabled"));
    }
    if (!castle && zone_enabled) {
        stepper(row(4, "Shrink Rate", TextFormat("%.2f tiles/s", shrink_tiles_per_second)),
                result.request_decrease_shrink_rate, result.request_increase_shrink_rate);
        stepper(row(5, "Shrink Starts", FormatMmSs(static_cast<int>(shrink_start_seconds)).c_str()),
                result.request_decrease_shrink_start, result.request_increase_shrink_start);
        stepper(row(6, "Min Radius", TextFormat("%.0f tiles", min_arena_radius_tiles)),
                result.request_decrease_min_radius, result.request_increase_min_radius);
    }

    const int count = static_cast<int>(players.size());
    DrawText(TextFormat("Players (%d)", count), players_x, heading_y, 22, RAYWHITE);
    const int player_h = 36;
    const int capacity = body_h / player_h;
    static int first_player = 0;
    const int visible = capacity - (count > capacity ? 1 : 0);
    if (count > capacity) {
        if (CheckCollisionPointRec(GetMousePosition(), bounds(players_x, body_y, players_w, body_h))) {
            first_player -= static_cast<int>(GetMouseWheelMove());
        }
        if (GuiButton(bounds(players_x, body_y + capacity * player_h - 30, players_w / 2 - 4, 30), "Up")) --first_player;
        if (GuiButton(bounds(players_x + players_w / 2 + 4, body_y + capacity * player_h - 30,
                             players_w / 2 - 4, 30), "Down")) ++first_player;
    }
    first_player = std::clamp(first_player, 0, std::max(0, count - visible));
    BeginScissorMode(players_x, body_y, players_w, body_h);
    for (int i = first_player; i < std::min(count, first_player + visible); ++i) {
        const int y = body_y + (i - first_player) * player_h;
        DrawRectangle(players_x, y, players_w, 30, Color{39, 43, 53, 255});
        DrawRectangle(players_x, y, 4, 30, players[i].team == Constants::kTeamRed ?
                      Color{255, 120, 120, 255} : Color{120, 170, 255, 255});
        DrawText(players[i].name.c_str(), players_x + 10, y + 7, 16, RAYWHITE);
    }
    EndScissorMode();
    if (count == 0) DrawText("No players yet", players_x, body_y + 7, 16, muted);

    DrawText("Map", map_x, heading_y, 22, RAYWHITE);
    const int side = std::min(map_w, body_h - 80);
    const Rectangle preview_bounds = bounds(map_x + (map_w - side) / 2, body_y + 48, side, side);
    DrawRectangleRec(preview_bounds, Color{28, 31, 39, 255});
    DrawRectangleLinesEx(preview_bounds, 1.0f, divider);
    if (has_preview_texture && preview_texture != nullptr && preview_texture->id != 0) {
        const float texture_w = static_cast<float>(preview_texture->width);
        const float texture_h = static_cast<float>(preview_texture->height);
        const float scale =
            std::min(preview_bounds.width / std::max(1.0f, texture_w), preview_bounds.height / std::max(1.0f, texture_h));
        const float draw_w = texture_w * scale;
        const float draw_h = texture_h * scale;
        const Rectangle src = {0.0f, 0.0f, texture_w, texture_h};
        const Rectangle dst = {preview_bounds.x + (preview_bounds.width - draw_w) * 0.5f,
                               preview_bounds.y + (preview_bounds.height - draw_h) * 0.5f, draw_w, draw_h};
        DrawTexturePro(*preview_texture, src, dst, {0.0f, 0.0f}, 0.0f, WHITE);
    } else {
        DrawText("No preview", map_x + (map_w - MeasureText("No preview", 18)) / 2,
                 body_y + 48 + side / 2 - 9, 18, muted);
    }
    if (!preview_status_text.empty()) {
        DrawText(preview_status_text.c_str(), map_x, body_y + 58 + side, compact ? 14 : 16, muted);
    }

    const bool lock_actions = is_host && map_dropdown_edit_mode && !GuiIsLocked();
    if (lock_actions) GuiLock();
    result.request_leave = GuiButton(bounds(left, footer_y + 18, 132, 40), "Leave");
    if (is_host) {
        result.manage_bots = GuiButton(bounds(players_x, footer_y + 18, players_w, 40), "Manage Bots");
        result.request_start_match = GuiButton(bounds(map_x, footer_y + 18, map_w, 40), "Start Match");
        if (lock_actions) GuiUnlock();
        // Draw the open list over the preview.
        if (GuiDropdownBox(bounds(map_x, body_y, map_w, 34), map_options_text.c_str(),
                           &result.selected_map_index, result.map_dropdown_edit_mode)) {
            result.map_dropdown_edit_mode = !result.map_dropdown_edit_mode;
            result.selected_map_changed = !result.map_dropdown_edit_mode && result.selected_map_index != selected_map_index;
        }
    } else {
        BeginScissorMode(map_x, body_y, map_w, 34);
        DrawText(selected_map_label.c_str(), map_x, body_y + 8, font, RAYWHITE);
        EndScissorMode();
        const char* waiting = "Waiting for host to start...";
        DrawText(waiting, right - MeasureText(waiting, 16), footer_y + 30, 16, muted);
    }
    GuiSetStyle(DEFAULT, TEXT_SIZE, old_size);
    return result;
}
