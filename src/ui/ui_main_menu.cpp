#include "ui/ui_main_menu.h"

#include "net/build_id.h"
#include "ui/game_theme.h"
#include "ui/menu_logo.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace {
constexpr Color muted{171, 190, 218, 255}, green{144, 225, 178, 255}, red{255, 148, 129, 255};

Rectangle Box(int x, int y, int width, int height) {
    return {float(x), float(y), float(width), float(height)};
}

void Label(const char* label, int x, int center_y, int width, Color color, int size = 20) {
    size = GameUi::FitText(label, width, size);
    if (MeasureText(label, size) <= width) {
        DrawText(label, x, center_y - size / 2, size, color);
    } else {
        BeginScissorMode(x, center_y - size / 2, width, size);
        DrawText(label, x, center_y - size / 2, size, color);
        EndScissorMode();
    }
}

void Wizard(int x, int y, Color robe) {
    // A small local portrait while the room has no Steam profile.
    DrawRectangle(x + 2, y + 11, 12, 8, GameUi::ink);
    DrawRectangle(x + 4, y + 11, 8, 6, {241, 199, 144, 255});
    for (int eye : {5, 10}) DrawRectangle(x + eye, y + 12, 1, 2, GameUi::ink);
    DrawRectangle(x, y + 8, 16, 4, robe);
    DrawRectangle(x + 3, y + 5, 10, 4, robe);
    DrawRectangle(x + 5, y + 2, 6, 3, robe);
    DrawRectangle(x + 7, y, 4, 2, robe);
    DrawRectangle(x + 4, y + 7, 8, 1, GameUi::gold);
}

void Browser(MainMenuState& menu, const std::vector<DiscoveredHost>& rooms, int x, int y, int w, int bottom,
             MainMenuUiResult& result) {
    const bool preview = menu.mode == PlayMode::Preview;
    const int filter_w = (w - 36) / 4;
    if (preview && GameUi::Button(Box(x, y, filter_w, 36), menu.friends_only ? "Friends only" : "All rooms",
                                  menu.friends_only)) {
        menu.friends_only = !menu.friends_only;
        menu.scroll = 0;
    }
    const char* mode = menu.mode_filter < 0 ? "All modes" : RoomModeName(MatchModeType(menu.mode_filter));
    if (GameUi::Button(Box(preview ? x + filter_w + 12 : x, y, preview ? filter_w : filter_w * 2 + 12, 36),
                       mode, menu.mode_filter >= 0)) {
        if (++menu.mode_filter > int(MatchModeType::CastleCharge)) menu.mode_filter = -1;
        menu.scroll = 0;
    }
    if (GameUi::Button(Box(x + 2 * (filter_w + 12), y, filter_w, 36),
                       menu.open_only ? "Open only" : "All states", menu.open_only)) {
        menu.open_only = !menu.open_only;
        menu.scroll = 0;
    }
    if (GameUi::Button(Box(x + w - filter_w, y, filter_w, 36), "Refresh")) result.request_refresh = true;

    std::vector<const DiscoveredHost*> visible;
    const DiscoveredHost* selection = nullptr;
    for (const auto& room : rooms) {
        if ((preview && menu.friends_only && room.access != RoomAccess::Friends) ||
            (menu.open_only && !room.CanJoin()) ||
            (menu.mode_filter != -1 && int(room.mode) != menu.mode_filter)) continue;
        visible.push_back(&room);
        if (room.Key() == menu.selection) selection = &room;
    }
    if (!selection) menu.selection.clear();

    const int column[] = {x + 10, x + w * 25 / 100, x + w * 50 / 100, x + w * 69 / 100, x + w * 81 / 100, x + w - 4};
    const auto cell = [&](int i, const char* text, int cy, Color color, int offset = 0) {
        Label(text, column[i] + offset, cy, column[i + 1] - column[i] - 8 - offset, color);
    };
    const char* headings[] = {"Host", "Map", "Mode", "Seats", "Status"};
    for (int i = 0; i < 5; ++i) cell(i, headings[i], y + 66, GameUi::trim);
    DrawLine(x, y + 83, x + w, y + 83, GameUi::hover);
    constexpr int row_h = 40;
    const int rows = std::max(1, (bottom - y - 120) / row_h);
    const int top = y + 90;
    menu.scroll = std::clamp(menu.scroll - int(GetMouseWheelMove()), 0, std::max(0, int(visible.size()) - rows));
    if (visible.empty()) {
        const char* message = !rooms.empty() ? "No rooms match your filters." :
                              preview ? "Host a room in a second copy of OGAN to see it here." :
                                        "Looking for rooms on the local network...";
        int size = GameUi::FitText(message, w - 16);
        DrawText(message, x + (w - MeasureText(message, size)) / 2, top + (rows * row_h - size) / 2, size, muted);
    }

    for (int row = 0; row < rows && menu.scroll + row < int(visible.size()); ++row) {
        const auto* room = visible[menu.scroll + row];
        const Rectangle bounds = Box(x, top + row * row_h, w, row_h - 4);
        const bool hot = CheckCollisionPointRec(GetMousePosition(), bounds);
        if (hot && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
            selection = room;
            menu.selection = room->Key();
        }
        const int cy = int(bounds.y + bounds.height / 2);
        DrawRectangleRec(bounds, hot || selection == room ? GameUi::hover : GameUi::slate);
        if (selection == room) DrawRectangleLinesEx(bounds, 2, GameUi::gold);
        Wizard(column[0], cy - 10, room->access == RoomAccess::Friends ? green : GameUi::trim);
        cell(0, room->name.c_str(), cy, GameUi::paper, 24);
        cell(1, room->map.c_str(), cy, muted);
        cell(2, RoomModeName(room->mode), cy, muted);
        cell(3, TextFormat("%d / %d", room->humans + room->bots, room->capacity), cy, GameUi::paper);
        const char* state = !room->compatible ? "Other build" : room->in_match ? "In match" :
                            !room->CanJoin() ? "Full" : preview ? RoomAccessName(room->access) : "Open";
        cell(4, state, cy, room->CanJoin() ? green : muted);
    }
    if (int(visible.size()) > rows) {
        DrawRectangle(x + w + 4, top + menu.scroll * rows * row_h / int(visible.size()), 3,
                      std::max(2, rows * rows * row_h / int(visible.size())), GameUi::trim);
    }
    if (selection) {
        const auto hint = TextFormat("%d %s   /   %d AI      %s", selection->humans,
                                     selection->humans == 1 ? "human" : "humans", selection->bots,
                                     !selection->compatible ? "Use the same game build and transport to join." :
                                     selection->in_match ? "Wait for the next round." :
                                     selection->CanJoin() ? "Ready to join" : "All seats occupied");
        Label(hint, x, bottom - 20, w, muted);
    }
    if (GameUi::Button(Box(x + filter_w + 12, bottom, filter_w, 40), preview ? "Enter code" : "Join by IP")) {
        menu.page = MainMenuPage::Join;
        menu.invite[0] = 0;
    }
    if (GameUi::Button(Box(x + 2 * (filter_w + 12), bottom, filter_w, 40), "Host room")) {
        if (preview) menu.page = MainMenuPage::Create;
        else result.request_host = true;
    }
    const Rectangle join = Box(x + w - filter_w, bottom, filter_w, 40);
    if (selection && selection->CanJoin()) {
        if (GameUi::Button(join, "Join", true) || IsKeyPressed(KEY_ENTER)) result.join = *selection;
    } else {
        GameUi::DrawButton(join, "Join", true, 20, false);
    }
}
}  // namespace

MainMenuUiResult DrawMainMenu(MenuLogo& logo, MainMenuState& menu, char* name, int name_size,
                              const std::vector<DiscoveredHost>& rooms, const std::string& status, bool error) {
    MainMenuUiResult result;
    const int center_x = GetScreenWidth() / 2;
    const int old_size = GuiGetStyle(DEFAULT, TEXT_SIZE);
    GuiSetStyle(DEFAULT, TEXT_SIZE, 20);
    const MainMenuPage page = menu.page;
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
            menu.page = MainMenuPage::Play;
        }
        if (action(0, "Settings")) {
            result.request_settings = true;
        }
        if (action(1, "Exit")) {
            result.request_exit_app = true;
        }

    } else {
        logo.Restart();
        const bool preview = menu.mode == PlayMode::Preview;
        const bool browser = page == MainMenuPage::Browser;
        const int width = std::min(GetScreenWidth() - 24, browser ? 948 : 696);
        const int height = std::min(GetScreenHeight() - 24, browser ? 570 : page == MainMenuPage::Join ? 340 : 456);
        const int left = center_x - width / 2, top = (GetScreenHeight() - height) / 2;
        const int x = left + 24, w = width - 48, bottom = top + height - 66;
        GameUi::Panel(Box(left, top, width, height));

        const char* title = page == MainMenuPage::Play ? "Play" : page == MainMenuPage::Create ? "Host a room" :
                            page == MainMenuPage::Join ? (preview ? "Join with a code" : "Join by IP") :
                            preview ? "Room preview" : "LAN games";
        Label(title, x, top + 36, w - 170, GameUi::paper, 30);
        const char* build = TextFormat("BUILD   %s", OganBuildId());
        DrawText(build, x + w - MeasureText(build, 10), top + 32, 10, GameUi::edge);
        DrawLine(x, top + 62, x + w, top + 62, GameUi::hover);
        if (!status.empty()) {
            Label(status.c_str(), x, page == MainMenuPage::Play ? bottom - 25 : top + 85,
                  w, error ? red : green);
        } else if (page != MainMenuPage::Play) {
            const char* hint = preview ? "This computer only. Internet play via Steam is in development." :
                                         "Discover hosts on your local network or join by address.";
            Label(hint, x, top + 85, w, muted);
        }

        if (page == MainMenuPage::Play) {
            const int name_y = top + 86;
            const auto field = Box(x + 148, name_y, w - 256, 36);
            Label("Player name", x, name_y + 18, 140, muted);
            const auto edit = Box(x + w - 96, name_y, 96, 36);
            const bool edit_hot = CheckCollisionPointRec(GetMousePosition(), edit);
            if (GuiTextBox(field, name, name_size, menu.edit_name) && !edit_hot) menu.edit_name = !menu.edit_name;
            if (GameUi::Button(edit, menu.edit_name ? "Done" : "Edit")) menu.edit_name = !menu.edit_name;
            const auto option = [&](int row, const char* label, const char* details) {
                const int cy = top + 182 + row * 67;
                Label(details, x + 238, cy, w - 238, muted);
                return GameUi::Button(Box(x, cy - 22, 216, 44), label, row == 0);
            };
            if (option(0, "Local game", "Play solo or practice with bots.")) {
                menu.mode = PlayMode::Local;
                result.request_host = true;
            }
            const bool browse = option(1, "Room preview", "Test rooms on this computer.");
            if (option(2, "LAN games", "Play on the same local network.") || browse) {
                menu.mode = browse ? PlayMode::Preview : PlayMode::Lan;
                menu.access = RoomAccess::Public;
                menu.friends_only = false;
                menu.open_only = false;
                menu.mode_filter = -1;
                menu.scroll = 0;
                menu.selection.clear();
                menu.page = MainMenuPage::Browser;
                result.request_browse = true;
            }
        } else if (browser) {
            Browser(menu, rooms, x, top + 110, w, bottom, result);
        } else if (page == MainMenuPage::Create) {
            const char* descriptions[] = {"Listed for every local instance.", "Listed under the Friends filter.",
                                          "Hidden from the list. Share a code."};
            for (int i = 0; i < 3; ++i) {
                const int cy = top + 154 + i * 64;
                if (GameUi::Button(Box(x, cy - 21, 190, 42), RoomAccessName(RoomAccess(i)), int(menu.access) == i))
                    menu.access = RoomAccess(i);
                Label(descriptions[i], x + 212, cy, w - 212, muted);
            }
            Label("Friends are simulated by other copies under your account.", x, bottom - 48, w, GameUi::trim);
            if (GameUi::Button(Box(x + w - 190, bottom, 190, 40), "Create room", true)) result.request_host = true;
        } else if (page == MainMenuPage::Join) {
            Label(preview ? "Six-digit room code" : "IPv4 address and optional port", x, top + 144, w, muted);
            auto* input = preview ? menu.invite : menu.address;
            const size_t capacity = preview ? sizeof(menu.invite) : sizeof(menu.address);
            const std::string before = input;
            GuiTextBox(Box(x, top + 166, w - 122, 44), input, int(capacity), true);
            if (GameUi::Button(Box(x + w - 110, top + 166, 110, 44), "Paste")) {
                const char* text = GetClipboardText();
                const std::string value = text ? text : "";
                const bool valid = preview ? value.size() == 6 && value.find_first_not_of("0123456789") == std::string::npos
                                           : ParseLanAddress(value).has_value();
                if (valid && value.size() < capacity) std::memcpy(input, value.c_str(), value.size() + 1);
                else result.invalid_clipboard = true;
            }
            result.edited_address = before != input;
            if (GameUi::Button(Box(x + w - 190, bottom, 190, 40), "Join", true) || IsKeyPressed(KEY_ENTER))
                result.request_direct = true;
        }
        if (GameUi::Button(Box(x, bottom, browser ? (w - 36) / 4 : 136, 40), "Back")) result.request_back = true;
    }
    GuiSetStyle(DEFAULT, TEXT_SIZE, old_size);
    return result;
}

bool DrawConnecting(const std::string& status, double elapsed) {
    const int x = GetScreenWidth() / 2 - 246, y = GetScreenHeight() / 2 - 118;
    GameUi::Panel(Box(x, y, 492, 236));
    DrawText("Joining room", x + 24, y + 22, 30, GameUi::paper);
    Label(status.c_str(), x + 24, y + 90, 444, muted);
    for (int i = 0; i < 16; ++i) {
        DrawRectangle(x + 24 + 28 * i, y + 122, 24, 6,
                      (i + 16 - int(elapsed * 12) % 16) % 16 < 4 ? GameUi::gold : GameUi::slate);
    }
    DrawText(TextFormat("%.1f s", elapsed), x + 24, y + 179, 20, GameUi::trim);
    return GameUi::Button(Box(x + 302, y + 168, 164, 40), "Cancel", false, 20);
}
