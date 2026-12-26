#include "game/game_state.h"

#include <algorithm>

void GameState::UpdatePlayerVisibility() {
    // Only living wizards share sight. A rune, summon or influence zone
    // can cover this exact tile without spotting its occupant.
    for (Player& subject : players) {
        subject.opponent_opacity = 255;
        if (!map.InTallGrass(subject.pos)) continue;
        const auto tile = map.WorldToCell(subject.pos);
        const bool spotted = std::any_of(players.begin(), players.end(), [&](const Player& observer) {
            if (!observer.alive || observer.team == subject.team) return false;
            const auto eye = map.WorldToCell(observer.pos);
            return std::abs(eye.x - tile.x) <= 1 && std::abs(eye.y - tile.y) <= 1;
        });
        if (spotted) continue;

        const float left = subject.grass_reveal_remaining;
        if (left <= 0.f) subject.opponent_opacity = 0;
        else if (left < Constants::kGrassFadeSeconds) {
            const float t = left / Constants::kGrassFadeSeconds;
            subject.opponent_opacity = static_cast<unsigned char>(std::max(1L, std::lround(255 * t * t * (3 - 2 * t))));
        }
    }
}
