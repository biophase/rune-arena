#include "modes/castle_charge_mode.h"

#include <algorithm>
#include <cmath>

int CastleChargeMode::GetWinningTeam(const GameState& state) const {
    // All charging runes for a tick are processed together, irrespective of map or roster order.
    int reached = -1;
    int score[Constants::kTeamCount] = {};
    for (const auto& castle : state.castles) {
        if (castle.team != Constants::kTeamBlue && castle.team != Constants::kTeamRed) continue;
        if (castle.level >= Constants::kCastleVictoryLevel) {
            if (reached != -1) return -1;  // simultaneous level 5
            reached = castle.team;
        }
        // One charge tick is 0.0556. Comparing hundredths removes network float noise.
        score[castle.team] = static_cast<int>(std::lround(100.0 * castle.total_energy));
    }
    if (reached != -1) return reached;
    if (score[Constants::kTeamRed] == score[Constants::kTeamBlue]) return -1;
    return score[Constants::kTeamRed] > score[Constants::kTeamBlue] ? Constants::kTeamRed : Constants::kTeamBlue;
}

void CastleChargeMode::RecordProgress(GameState& state) {
    // Both sides sample the authoritative energy locally, keeping the plot out of network packets.
    auto& history = state.match.charge_timeline;
    if (history.empty()) history.emplace_back();
    const float now = state.match.elapsed_seconds;
    if (now < history.back().elapsed_seconds + 1.0f && !state.match.match_finished) return;
    ChargeTimelinePoint point;
    point.elapsed_seconds = now;
    for (const auto& castle : state.castles) {
        if (castle.team == Constants::kTeamRed) point.red_energy = static_cast<float>(castle.total_energy);
        if (castle.team == Constants::kTeamBlue) point.blue_energy = static_cast<float>(castle.total_energy);
    }
    history.push_back(point);
}

void CastleChargeMode::Update(GameState& state, EventQueue& events, float dt) {
    auto& match = state.match;
    if (!match.match_running || match.match_finished) return;
    match.elapsed_seconds += dt;
    match.time_remaining = std::max(0.0, match.time_remaining - dt);
    const bool reached_goal = std::any_of(state.castles.begin(), state.castles.end(), [](const CastleState& castle) {
        return castle.level >= Constants::kCastleVictoryLevel;
    });
    if (reached_goal || match.time_remaining <= 0.0) {
        match.match_finished = true;
        match.match_running = false;
        events.Push(MatchEndedEvent{GetWinningTeam(state)});
    }
    RecordProgress(state);
}
