#pragma once

#include <algorithm>
#include <vector>

#include "game/player.h"

namespace CombatStats {
constexpr float kAssistWindowSeconds = 10.0f;

inline void RecordDamage(Player& victim, const Player& attacker, float now) {
    if (attacker.team == victim.team) return;
    for (auto& hit : victim.recent_attackers) {
        if (hit.player_id == attacker.id) {
            hit.time = now;
            return;
        }
    }
    victim.recent_attackers.push_back({attacker.id, now});
}

inline void RecordDeath(Player& victim, const Player* killer, std::vector<Player>& players, float now) {
    ++victim.deaths;
    if (killer && killer->team != victim.team) {
        for (const auto& hit : victim.recent_attackers) {
            if (hit.player_id == killer->id || now - hit.time > kAssistWindowSeconds) continue;
            const auto teammate = std::find_if(players.begin(), players.end(), [&](const Player& p) {
                return p.id == hit.player_id && p.team == killer->team;
            });
            if (teammate != players.end()) ++teammate->assists;
        }
    }
    victim.recent_attackers.clear();
}
}  // namespace CombatStats
