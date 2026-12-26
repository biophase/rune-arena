#include "core/game_app.h"
#include "ui/game_theme.h"

#include <algorithm>
#include <cmath>
#include <raygui.h>

void GameApp::RenderBotSetup() {
    RefreshHostRoster();
    const int width = std::min(960, GetScreenWidth() - 32);
    const int height = std::min(600, GetScreenHeight() - 24);
    const int x = (GetScreenWidth() - width) / 2;
    const int y = (GetScreenHeight() - height) / 2;
    const int left = x + 24, right = x + width - 24;
    const int top = y + 120;
    const int row = (height - 212) / ai::kMaxBots;
    const int profile_x = left + 76;
    const int skill_x = profile_x + (width - 100) * 34 / 100;
    const int team_x = skill_x + (width - 100) * 21 / 100;
    const int remove_x = right - 94;
    const Color divider{75, 82, 95, 255}, muted{170, 180, 201, 255};
    const int old_size = GuiGetStyle(DEFAULT, TEXT_SIZE);
    GuiSetStyle(DEFAULT, TEXT_SIZE, 20);
    const auto button = [](int bx, int by, int w, int h, const char* text) {
        return GameUi::Button({float(bx), float(by), float(w), float(h)}, text) != 0;
    };

    GameUi::Panel({float(x), float(y), float(width), float(height)});
    DrawText("Manage Bots", left, y + 18, 30, RAYWHITE);
    std::string hint = "Click a setting to cycle it. Auto balances teams as players join.";
    DrawLine(left, y + 84, right, y + 84, divider);
    DrawText("Bot", left, y + 94, 20, muted);
    DrawText("Personality", profile_x, y + 94, 20, muted);
    DrawText("Difficulty", skill_x, y + 94, 20, muted);
    DrawText("Team", team_x, y + 94, 20, muted);
    for (size_t i = 0; i < bot_slots_.size(); ++i) {
        auto& slot = bot_slots_[i];
        const int ry = top + row * static_cast<int>(i);
        DrawText(TextFormat("AI %d", static_cast<int>(i + 1)), left, ry + (row - 22) / 2, 20, RAYWHITE);
        const auto mouse = GetMousePosition();
        const auto over = [&](int start, int end) {
            return mouse.y >= ry && mouse.y < ry + row - 6 && mouse.x >= start && mouse.x < end - 12;
        };
        if (button(profile_x, ry, skill_x - profile_x - 12, row - 6, bot_profiles_[slot.profile].name.c_str())) {
            slot.profile = (slot.profile + 1) % static_cast<int>(bot_profiles_.size());
        }
        if (button(skill_x, ry, team_x - skill_x - 12, row - 6, ai::SkillName(slot.skill))) {
            slot.skill = static_cast<ai::Skill>((static_cast<int>(slot.skill) + 1) % 3);
        }
        const int team = lobby_players_[lobby_players_.size() - bot_slots_.size() + i].team;
        const char* label = team == Constants::kTeamRed ? "Red" : "Blue";
        if (button(team_x, ry, remove_x - team_x - 12, row - 6,
                   slot.team == ai::kAutoTeam ? TextFormat("Auto (%s)", label) : label)) {
            slot.team = slot.team == ai::kAutoTeam ? Constants::kTeamBlue :
                        slot.team == Constants::kTeamBlue ? Constants::kTeamRed : ai::kAutoTeam;
        }
        if (over(profile_x, skill_x)) {
            const auto& profile = bot_profiles_[slot.profile];
            hint = TextFormat("Prefers %s   Objective %ld/100   Control %ld/100   Aggression %ld/100",
                              profile.water >= 0.5f ? "Water" : "Fire", std::lround(100 * profile.objective),
                              std::lround(100 * profile.control), std::lround(100 * profile.aggression));
        } else if (over(skill_x, team_x)) {
            hint = "Difficulty affects reaction time, aim and dodge timing.";
        } else if (over(team_x, remove_x)) {
            hint = "Choose Red or Blue to keep this bot on a fixed team as players join.";
        }
        DrawRectangle(team_x + 4, ry + 4, 4, row - 14, team == Constants::kTeamRed ?
                      Color{255, 120, 120, 255} : Color{120, 170, 255, 255});
        if (button(remove_x, ry, 94, row - 6, "Remove")) {
            bot_slots_.erase(bot_slots_.begin() + i);
            break;
        }
    }
    DrawText(hint.c_str(), left, y + 58, GameUi::FitText(hint.c_str(), right - left), muted);
    if (bot_slots_.empty()) DrawText("Add a bot to play solo or fill out a team.", left, top + 18, 20, muted);

    const int footer = y + height - 60;
    DrawLine(left, footer - 16, right, footer - 16, divider);
    if (button(left, footer, 132, 38, "Back")) bot_setup_open_ = false;
    const int max_bots = MaxLobbyBots();
    if (button(left + 150, footer, std::min(236, right - left - 458), 38,
               fill_empty_seats_ ? "Fill to 8 at start: On" : "Fill to 8 at start: Off"))
        fill_empty_seats_ = !fill_empty_seats_;
    DrawText(TextFormat("%d / %d bots", static_cast<int>(bot_slots_.size()), max_bots), right - 280,
             footer + 9, 20, muted);
    if (int(bot_slots_.size()) < max_bots && button(right - 142, footer, 142, 38, "Add Bot")) {
        ai::BotSlot slot;
        slot.profile = static_cast<int>(bot_slots_.size() % bot_profiles_.size());
        bot_slots_.push_back(slot);
        RefreshHostRoster();
    }
    GuiSetStyle(DEFAULT, TEXT_SIZE, old_size);
}
