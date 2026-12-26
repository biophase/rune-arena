#include "ui/ui_lobby.h"
#include "ui/game_theme.h"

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

LobbyUiResult DrawLobby(const std::vector<LobbyPlayerInfo>& players, bool is_host, const std::string& room_label,
                        int mode_type, int round_time_seconds, int best_of_target_kills,
                        bool zone_enabled, bool allow_cheats, float shrink_tiles_per_second, float shrink_start_seconds,
                        float min_arena_radius_tiles,
                        const std::string& mode_name, const std::string& connection_status,
                        const std::string& selected_map_label, const std::string& map_options_text,
                        int selected_map_index, bool map_dropdown_edit_mode, const Texture2D* preview_texture,
                        bool has_preview_texture, const std::string& preview_status_text,
                        int local_id, bool show_code, bool code_copied, bool auto_fill) {
    LobbyUiResult result;
    result.selected_map_index = selected_map_index;
    result.map_dropdown_edit_mode = map_dropdown_edit_mode;

    const int panel_w = std::clamp(GetScreenWidth() - 32, 740, 1220);
    const int panel_h = std::clamp(GetScreenHeight() - 32, 480, 620);
    const int panel_x = (GetScreenWidth() - panel_w) / 2;
    const int panel_y = (GetScreenHeight() - panel_h) / 2;
    const bool compact = panel_w < 1100;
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
    constexpr int font = 20;
    const Color muted = {170, 180, 201, 255};
    const Color divider = {75, 82, 95, 255};
    const int old_size = GuiGetStyle(DEFAULT, TEXT_SIZE);
    GuiSetStyle(DEFAULT, TEXT_SIZE, 20);
    const auto bounds = [](int x, int y, int w, int h) {
        return Rectangle{static_cast<float>(x), static_cast<float>(y), static_cast<float>(w), static_cast<float>(h)};
    };

    GameUi::Panel({float(panel_x), float(panel_y), float(panel_w), float(panel_h)});
    DrawText("Lobby", left, panel_y + 19, 30, RAYWHITE);
    const int info_w = std::min(310, inner_w - (show_code ? 470 : 326));
    DrawText(room_label.c_str(), left + 122, panel_y + 27, GameUi::FitText(room_label.c_str(), info_w), muted);
    if (show_code)
        result.copy_code = GameUi::Button(bounds(left + 130 + info_w, panel_y + 17, 134, 36),
                                         code_copied ? "Copied" : "Copy code");
    const int status_size = GameUi::FitText(connection_status.c_str(), inner_w - 132 - info_w - (show_code ? 148 : 0));
    DrawText(connection_status.c_str(), right - MeasureText(connection_status.c_str(), status_size), panel_y + 27, status_size,
             Color{168, 220, 188, 255});
    DrawLine(left, panel_y + 66, right, panel_y + 66, divider);
    DrawLine(left, footer_y, right, footer_y, divider);

    DrawText("Match Settings", left, heading_y, 20, RAYWHITE);
    const int controls_w = compact ? 80 : 104;
    const int controls_x = left + rules_w - controls_w;
    const auto row = [&](int index, const char* label, const char* value) {
        const int center = body_y + index * row_h + row_h / 2;
        const int value_x = left + (controls_x - left) / 2;
        const int label_size = GameUi::FitText(label, value_x - left - 6);
        const int value_size = GameUi::FitText(value, controls_x - value_x - 8);
        DrawText(label, left, center - label_size / 2, label_size, muted);
        DrawText(value, value_x, center - value_size / 2, value_size, RAYWHITE);
        return center - button_h / 2;
    };
    const auto toggle = [&](int y) {
        return is_host && GameUi::Button(bounds(controls_x, y, controls_w, button_h), "Toggle");
    };
    const auto stepper = [&](int y, bool& decrease, bool& increase) {
        if (!is_host) return;
        const int width = (controls_w - 8) / 2;
        decrease = GameUi::Button(bounds(controls_x, y, width, button_h), "-");
        increase = GameUi::Button(bounds(controls_x + width + 8, y, width, button_h), "+");
    };

    const bool castle = mode_type == static_cast<int>(MatchModeType::CastleCharge);
    result.request_toggle_mode_type = toggle(row(0, "Mode", compact && castle ? "Castle" : mode_name.c_str()));
    if (mode_type != static_cast<int>(MatchModeType::BestOfKills)) {
        stepper(row(1, compact ? "Time" : "Round Time", FormatMmSs(round_time_seconds).c_str()),
                result.request_decrease_round_time, result.request_increase_round_time);
    } else {
        stepper(row(1, compact ? "Kill goal" : "Best Of Kills", TextFormat("%d", best_of_target_kills)),
                result.request_decrease_best_of, result.request_increase_best_of);
    }
    result.request_toggle_allow_cheats = toggle(row(2, compact ? "Cheats" : "Allow Cheats", allow_cheats ? "Enabled" : "Disabled"));
    if (castle) {
        const int text_y = body_y + 3 * row_h + 4;
        DrawLine(left, text_y, left + rules_w, text_y, divider);
        DrawText("Castle Charge", left, text_y + 14, 20, RAYWHITE);
        DrawText("Fill altar slots with runes.", left, text_y + 40, 20, muted);
        DrawText("Bring Catalysts to your castle.", left, text_y + 63, 20, muted);
        DrawText("First to level 5 wins.", left, text_y + 86, 20, RAYWHITE);
        DrawText("Most charge wins at timeout.", left, text_y + 109, 20, RAYWHITE);
    } else {
        result.request_toggle_zone_enabled = toggle(row(3, "Zone", zone_enabled ? "Enabled" : "Disabled"));
    }
    if (!castle && zone_enabled) {
        stepper(row(4, compact ? "Shrink" : "Shrink Rate", TextFormat(compact ? "%.2f t/s" : "%.2f tiles/s", shrink_tiles_per_second)),
                result.request_decrease_shrink_rate, result.request_increase_shrink_rate);
        stepper(row(5, compact ? "Starts" : "Shrink Starts", FormatMmSs(static_cast<int>(shrink_start_seconds)).c_str()),
                result.request_decrease_shrink_start, result.request_increase_shrink_start);
        stepper(row(6, "Min Radius", TextFormat("%.0f tiles", min_arena_radius_tiles)),
                result.request_decrease_min_radius, result.request_increase_min_radius);
    }

    const int count = static_cast<int>(players.size());
    DrawText(TextFormat("Players (%d)", count), players_x, heading_y, 20, RAYWHITE);
    const int player_h = 36;
    const int capacity = body_h / player_h;
    static int first_player = 0;
    const int visible = capacity - (count > capacity ? 1 : 0);
    if (count > capacity) {
        if (CheckCollisionPointRec(GetMousePosition(), bounds(players_x, body_y, players_w, body_h))) {
            first_player -= static_cast<int>(GetMouseWheelMove());
        }
        if (GameUi::Button(bounds(players_x, body_y + capacity * player_h - 30, players_w / 2 - 4, 30), "Up")) --first_player;
        if (GameUi::Button(bounds(players_x + players_w / 2 + 4, body_y + capacity * player_h - 30,
                             players_w / 2 - 4, 30), "Down")) ++first_player;
    }
    first_player = std::clamp(first_player, 0, std::max(0, count - visible));
    BeginScissorMode(players_x, body_y, players_w, body_h);
    for (int i = first_player; i < std::min(count, first_player + visible); ++i) {
        const int y = body_y + (i - first_player) * player_h;
        DrawRectangle(players_x, y, players_w, 30, GameUi::slate);
        DrawRectangle(players_x, y, 4, 30, players[i].team == Constants::kTeamRed ?
                      Color{255, 120, 120, 255} : Color{120, 170, 255, 255});
        const bool self = players[i].player_id == local_id;
        const auto label = players[i].name + (self ? " (you)" : "");
        const int size = GameUi::FitText(label.c_str(), players_w - 16);
        DrawText(label.c_str(), players_x + 10, y + (30 - size) / 2, size, self ? GameUi::gold : RAYWHITE);
    }
    EndScissorMode();
    if (count == 0) DrawText("No players yet", players_x, body_y + 5, 20, muted);
    if (auto_fill && count < Constants::kNetworkMaxPlayers && count < visible) {
        const int bots = Constants::kNetworkMaxPlayers - count;
        const char* text = TextFormat("+ %d bot%s at start", bots, bots == 1 ? "" : "s");
        DrawText(text, players_x + 10, body_y + count * player_h + 5, GameUi::FitText(text, players_w - 16), muted);
    }

    DrawText("Map", map_x, heading_y, 20, RAYWHITE);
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
        DrawText("No preview", map_x + (map_w - MeasureText("No preview", 20)) / 2,
                 body_y + 48 + side / 2 - 9, 20, muted);
    }
    if (!preview_status_text.empty()) {
        DrawText(preview_status_text.c_str(), map_x, body_y + 58 + side, GameUi::FitText(preview_status_text.c_str(), map_w), muted);
    }

    const bool lock_actions = is_host && map_dropdown_edit_mode && !GuiIsLocked();
    if (lock_actions) GuiLock();
    result.request_leave = GameUi::Button(bounds(left, footer_y + 18, 132, 40), "Leave");
    if (is_host) {
        result.manage_bots = GameUi::Button(bounds(players_x, footer_y + 18, players_w, 40), auto_fill ? "Bots   /   Auto" : "Manage Bots");
        result.request_start_match = GameUi::Button(bounds(map_x, footer_y + 18, map_w, 40), "Start Match", true);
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
        DrawText(waiting, right - MeasureText(waiting, 20), footer_y + 28, 20, muted);
    }
    GuiSetStyle(DEFAULT, TEXT_SIZE, old_size);
    return result;
}
