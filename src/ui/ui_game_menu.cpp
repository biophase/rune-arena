#include "core/game_app.h"
#include "ui/game_theme.h"

#include <algorithm>
#include <cmath>

#include <raygui.h>

void GameApp::BackFromGameMenu() {
    if (rebinding_action_ >= 0) {
        rebinding_action_ = -1;
        return;
    }
    if (dragging_volume_ >= 0) {
        dragging_volume_ = -1;
        config_manager_.Save(settings_);
    }
    if (game_menu_page_ == GameMenuPage::Home) {
        in_game_menu_open_ = false;
    } else {
        game_menu_page_ = game_menu_page_ == GameMenuPage::Settings ? GameMenuPage::Home
                                                                           : GameMenuPage::Settings;
    }
}

void GameApp::RenderGameMenu() {
    if (app_screen_ == AppScreen::InMatch && !in_game_menu_open_) {
        return;
    }

    using Page = GameMenuPage;
    const Page page = game_menu_page_;
    struct Category {
        Page page;
        const char* title;
    };
    constexpr Category categories[] = {{Page::Audio, "Audio"}, {Page::Video, "Video"}, {Page::Gameplay, "Gameplay"},
                                       {Page::Controls, "Controls"}, {Page::Debug, "Debug"}};
    const char* title = page == Page::Home ? "Game Menu" : "Settings";
    for (const auto& category : categories) {
        if (category.page == page) {
            title = category.title;
        }
    }

    const float width = page == Page::Controls ? 752 : 436;
    const float height = page == Page::Controls ? 456 : (page == Page::Settings || page == Page::Debug ? 364 : 306);
    const float x = std::floor((GetScreenWidth() - width) / 2);
    const float y = std::floor((GetScreenHeight() - height) / 2);
    const float left = x + 24;
    const float inner = width - 48;
    const Color accent = GameUi::gold;
    const Color muted = {172, 186, 208, 255};
    DrawRectangle(0, 0, GetScreenWidth(), GetScreenHeight(), Color{0, 0, 0, 145});
    GameUi::Panel({x, y, width, height}, 2);
    DrawText(title, left, y + 20, 30, RAYWHITE);
    DrawLine(left, y + 58, left + inner, y + 58, Color{68, 78, 96, 255});

    const int old_size = GuiGetStyle(DEFAULT, TEXT_SIZE);
    GuiSetStyle(DEFAULT, TEXT_SIZE, 20);
    const auto button = [&](int row, const char* label) {
        return GameUi::Button({left, y + 76 + row * 46, inner, 38}, label, page == Page::Home && row == 0, 20);
    };
    const auto check = [&](int row, const char* label, bool& value) {
        return GuiCheckBox({left, y + 82 + row * 46, 22, 22}, label, &value);
    };

    bool save = false;
    const bool capturing = rebinding_action_ >= 0;
    const bool dragging = dragging_volume_ >= 0;
    switch (page) {
        case Page::Home:
            if (button(0, "Return to Game")) in_game_menu_open_ = false;
            if (button(1, "Settings")) game_menu_page_ = Page::Settings;
            if (button(3, "Leave Game")) ReturnToMainMenu();
            break;
        case Page::Settings: {
            int row = 0;
            for (const auto& category : categories) {
                if (button(row++, category.title)) game_menu_page_ = category.page;
            }
            break;
        }
        case Page::Audio: {
            const Vector2 mouse = GetMousePosition();
            const auto slider = [&](int row, const char* label, float& volume) {
                const float top = y + 74 + row * 56;
                const Rectangle hit = {left, top + 20, inner, 24};
                const bool hover = CheckCollisionPointRec(mouse, hit);
                if (hover && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) dragging_volume_ = row;
                const bool active = dragging_volume_ == row;
                const float before = volume;
                if (active) {
                    volume = std::round(100 * std::clamp((mouse.x - left) / inner, 0.0f, 1.0f)) / 100;
                }
                DrawText(label, left, top, 20, RAYWHITE);
                const char* percent = TextFormat("%d%%", static_cast<int>(std::round(volume * 100)));
                DrawText(percent, left + inner - MeasureText(percent, 20), top, 20, accent);
                DrawRectangleRec({left, top + 29, inner, 6}, Color{63, 76, 94, 255});
                DrawRectangleRec({left, top + 29, inner * volume, 6}, accent);
                DrawRectangleRec({left + inner * volume - 5, top + 23, 10, 18}, active || hover ? WHITE : accent);
                return volume != before;
            };
            if (slider(0, "Master", settings_.master_volume) && audio_device_ready_) {
                SetMasterVolume(settings_.master_volume);
            }
            slider(1, "Music", settings_.music_volume);
            if (slider(2, "Sound Effects", settings_.sfx_volume) && audio_device_ready_) {
                for (const auto& effect : effect_volumes_) {
                    SetSoundVolume(effect.sound, effect.base_volume * settings_.sfx_volume);
                }
            }
            // The music and looping effects read their gains in UpdateAudioFrame.
            if (dragging_volume_ >= 0 && !IsMouseButtonDown(MOUSE_BUTTON_LEFT)) {
                dragging_volume_ = -1;
                save = true;
            }
            break;
        }
        case Page::Video: {
            bool fullscreen = IsWindowFullscreen();
            if (check(0, "Fullscreen", fullscreen)) {
                ToggleFullscreen();
                settings_.fullscreen = IsWindowFullscreen();
                save = true;
            }
            if (check(1, "Show FPS", settings_.show_fps)) save = true;
            DrawText("Frame rate limit", left, y + 177, 20, RAYWHITE);
            constexpr int rates[] = {30, 60, 90, 120, 144, 240};
            int column = 0;
            for (int rate : rates) {
                const Rectangle bounds = {left + column++ * 66, y + 202, 58, 32};
                if (GameUi::Button(bounds, TextFormat("%d", rate))) {
                    settings_.target_fps = rate;
                    SetTargetFPS(rate);
                    save = true;
                }
                if (rate == settings_.target_fps) DrawRectangleLinesEx(bounds, 2, accent);
            }
            break;
        }
        case Page::Gameplay:
            if (check(0, "Enable Influence Zone System", settings_.enable_influence_zone_system)) {
                if (settings_.enable_influence_zone_system) RebuildInfluenceZones();
                else ClearInfluenceZoneVisuals();
                save = true;
            }
            if (check(1, "Hide Own Influence Zones", settings_.hide_own_influence_zones)) save = true;
            break;
        case Page::Controls: {
            for (size_t i = 0; i < kActionRows.size(); ++i) {
                const auto& action = kActionRows[i];
                const float col = left + (i / 8) * 360;
                const float top = y + 75 + (i % 8) * 36;
                DrawText(action.label, col, top + 5, 20, RAYWHITE);
                const bool waiting = rebinding_action_ == static_cast<int>(i);
                const std::string label = waiting ? "Press key" : BindingToString(controls_bindings_.*action.member);
                if (GameUi::Button({col + 194, top, 150, 30}, label.c_str()) && !capturing) {
                    rebinding_action_ = static_cast<int>(i);
                }
            }
            DrawText(capturing ? "Press a key or mouse button. Esc cancels." : "Select a binding to change it.",
                     left, y + 372, 20, muted);
            if (capturing && !pending_escape_pressed_) {
                // Consume the release so a left-click binding cannot also start another rebind.
                auto key = PollAnyBindingPressed();
                if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) {
                    key = EncodeMouseBinding(MOUSE_BUTTON_LEFT);
                } else if (key == EncodeMouseBinding(MOUSE_BUTTON_LEFT)) {
                    key.reset();
                }
                if (key && *key != KEY_ESCAPE) {
                    controls_bindings_.*kActionRows[rebinding_action_].member = *key;
                    controls_manager_.Save(controls_bindings_);
                    rebinding_action_ = -1;
                }
            }
            break;
        }
        case Page::Debug:
            if (check(0, "Show Network Debug Panel", show_network_debug_panel_)) {
                settings_.show_network_debug_panel = show_network_debug_panel_;
                save = true;
            }
            if (check(1, "Show Collision Shapes", settings_.show_collision_shapes)) save = true;
            if (check(2, "Show Trail Geometry", settings_.show_trail_geometry)) save = true;
            DrawText("Show solid colors instead of flames.", left, y + 205, 20, muted);
            if (GameUi::Button({left, y + 239, inner, 38}, GetTime() < report_copied_until_ ?
                               "Report copied" : "Copy playtest report", false, 20)) {
                SamplePlaytest(true);
                SetClipboardText(playtest_log_.Report().c_str());
                report_copied_until_ = GetTime() + 1.5;
            }
            DrawText("Build, FPS and network data only. No chat, names or IPs.", left, y + 285, 10, muted);
            break;
    }
    if (page != Page::Home && !dragging && !capturing &&
        GameUi::Button({left, y + height - 52, 118, 32}, "Back")) {
        BackFromGameMenu();
    }
    if (save) config_manager_.Save(settings_);
    GuiSetStyle(DEFAULT, TEXT_SIZE, old_size);
}
