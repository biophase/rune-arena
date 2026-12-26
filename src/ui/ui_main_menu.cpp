#include "ui/ui_main_menu.h"
#include "ui/game_theme.h"
#include "ui/menu_logo.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include <raylib.h>
#include <raygui.h>

namespace {

enum class MainMenuPage {
    Root,
    Play,
};

}  // namespace

MainMenuUiResult DrawMainMenu(MenuLogo& logo, char* player_name_buffer, int player_name_buffer_size, char* join_ip_buffer,
                              int join_ip_buffer_size, const std::vector<DiscoveredHost>& discovered_hosts,
                              const std::string& status_message, bool status_is_error) {
    MainMenuUiResult result;

    const int center_x = GetScreenWidth() / 2;
    static MainMenuPage page = MainMenuPage::Root;
    constexpr int panel_width = 560, panel_height = 460;
    const int panel_x = center_x - panel_width / 2;
    const int panel_y = (GetScreenHeight() - panel_height) / 2;
    const int old_size = GuiGetStyle(DEFAULT, TEXT_SIZE);
    GuiSetStyle(DEFAULT, TEXT_SIZE, 20);

    if (page != MainMenuPage::Root) {
        logo.Restart();
        GameUi::Panel({float(panel_x), float(panel_y), float(panel_width), float(panel_height)});
        DrawText("Play", panel_x + 20, panel_y + 14, 30, GameUi::paper);
    }

    static bool edit_name = false;
    static int selected_host_index = -1;
    if (selected_host_index >= static_cast<int>(discovered_hosts.size())) {
        selected_host_index = -1;
    }

    if (page == MainMenuPage::Root) {
        const int height = GetScreenHeight();
        // Match the 2560x1440 composition. Anchor vertically to the painted scene.
        const float scale = std::min(GetScreenWidth() / 2560.f, height / 1440.f);
        const auto px = [scale](int value) { return int(std::lround(value * scale)); };
        logo.Draw(center_x, int(std::lround(height * 166.f / 1440)), GetTime(), scale);

        const int w = std::max(96, px(256));
        const int h = std::max(24, px(64));
        const int step = h + px(24);
        const int middle = int(std::lround(height * 587.f / 1440));
        const auto action = [&](int row, const char* text) {
            return GameUi::Button({float(center_x - w / 2), float(middle + row * step - h / 2), float(w), float(h)},
                                  text, row == -1, std::max(12, px(30)), scale);
        };

        if (action(-1, "Play")) {
            page = MainMenuPage::Play;
        }
        if (action(0, "Settings")) {
            result.request_settings = true;
        }
        if (action(1, "Exit")) {
            result.request_exit_app = true;
        }

    } else if (page == MainMenuPage::Play) {
        if (IsKeyPressed(KEY_ESCAPE)) {
            page = MainMenuPage::Root;
        }

        Rectangle name_box = {static_cast<float>(panel_x + 20), static_cast<float>(panel_y + 70), 320, 32};
        Rectangle join_box = {static_cast<float>(panel_x + 20), static_cast<float>(panel_y + 138), 320, 32};

        GuiLabel({name_box.x, name_box.y - 22, 180, 20}, "Player Name");
        GuiTextBox(name_box, player_name_buffer, player_name_buffer_size, edit_name);
        if (GameUi::Button({name_box.x + name_box.width + 10, name_box.y, 84, 32}, edit_name ? "Lock" : "Edit")) {
            edit_name = !edit_name;
        }

        GuiLabel({join_box.x, join_box.y - 22, 240, 20}, "Selected Host IP");
        GuiTextBox(join_box, join_ip_buffer, join_ip_buffer_size, false);

        if (GameUi::Button({static_cast<float>(panel_x + 20), static_cast<float>(panel_y + 190), 180, 40}, "Host Game", true)) {
            result.request_host = true;
        }
        if (GameUi::Button({static_cast<float>(panel_x + 20), static_cast<float>(panel_y + 236), 180, 36}, "Back")) {
            page = MainMenuPage::Root;
        }

        const bool can_join =
            selected_host_index >= 0 && selected_host_index < static_cast<int>(discovered_hosts.size());
        if (!can_join) {
            GuiDisable();
        }
        if (GameUi::Button({static_cast<float>(panel_x + 220), static_cast<float>(panel_y + 190), 180, 40}, "Join Game") &&
            can_join) {
            result.request_join = true;
            result.selected_host_ip = discovered_hosts[static_cast<size_t>(selected_host_index)].ip;
            result.selected_host_port = discovered_hosts[static_cast<size_t>(selected_host_index)].port;
        }
        if (!can_join) {
            GuiEnable();
        }

        if (!status_message.empty()) {
            DrawText(status_message.c_str(), panel_x + 20, panel_y + 276, GameUi::FitText(status_message.c_str(), panel_width - 40),
                     status_is_error ? Color{255, 122, 122, 255} : Color{154, 214, 255, 255});
        }

        DrawText("Select a host to join.", panel_x + 220, panel_y + 244, 20,
                 can_join ? Color{150, 210, 150, 255} : Color{210, 180, 120, 255});
        DrawText("Discovered LAN Hosts", panel_x + 20, panel_y + 300, 20, Color{190, 198, 220, 255});
        int row = 0;
        for (const DiscoveredHost& host : discovered_hosts) {
            if (row >= 4) {
                break;
            }
            const int y = panel_y + 328 + row * 28;
            const Rectangle row_rect = {static_cast<float>(panel_x + 20), static_cast<float>(y), 520.0f, 24.0f};
            const bool selected = row == selected_host_index;
            DrawRectangleRec(row_rect, selected ? GameUi::hover : GameUi::slate);
            DrawRectangleLinesEx(row_rect, 1.0f, selected ? GameUi::gold : GameUi::edge);
            const std::string row_text = host.name + "  " + host.ip + ":" + std::to_string(host.port);
            DrawText(row_text.c_str(), panel_x + 28, y + 2, GameUi::FitText(row_text.c_str(), 504), RAYWHITE);

            if (CheckCollisionPointRec(GetMousePosition(), row_rect) && IsMouseButtonPressed(MOUSE_LEFT_BUTTON)) {
                selected_host_index = row;
                std::snprintf(join_ip_buffer, static_cast<size_t>(join_ip_buffer_size), "%s", host.ip.c_str());
            }
            ++row;
        }
    }

    GuiSetStyle(DEFAULT, TEXT_SIZE, old_size);
    return result;
}
