#pragma once

#include <cstdint>
#include <vector>

#include <raylib.h>

#include "core/constants.h"
#include "game/game_types.h"

struct KillTimelinePoint {
    float elapsed_seconds = 0.0f;
    int red_team_kills = 0;
    int blue_team_kills = 0;
};

struct ChargeTimelinePoint {
    float elapsed_seconds = 0.0f;
    float red_energy = 0.0f;
    float blue_energy = 0.0f;
};

struct MatchState {
    int round_time_seconds = Constants::kDefaultMatchDurationSeconds;
    double time_remaining = static_cast<double>(Constants::kDefaultMatchDurationSeconds);
    MatchModeType mode_type = MatchModeType::MostKillsTimed;
    int best_of_target_kills = Constants::kDefaultBestOfTargetKills;
    bool zone_enabled = true;
    float shrink_tiles_per_second = Constants::kDefaultShrinkTilesPerSecond;
    float shrink_start_seconds = Constants::kDefaultShrinkStartSeconds;
    float min_arena_radius_tiles = Constants::kDefaultMinArenaRadiusTiles;
    float arena_radius_tiles = 0.0f;
    float arena_radius_world = 0.0f;
    Vector2 arena_center_world = {0.0f, 0.0f};
    float elapsed_seconds = 0.0f;

    bool match_running = false;
    bool match_finished = false;

    // The host sends this clock and the movement lock in the same snapshot.
    uint16_t start_countdown_ticks = 0;

    int StartCountdownSeconds() const {
        return (start_countdown_ticks + Constants::kTicksPerSecond - 1) / Constants::kTicksPerSecond;
    }

    void BeginStartCountdown() {
        start_countdown_ticks = Constants::kMatchStartCountdownSeconds * Constants::kTicksPerSecond;
        match_running = false;
    }

    void TickStartCountdown() {
        if (start_countdown_ticks > 0 && --start_countdown_ticks == 0) {
            match_running = true;
        }
    }

    int red_team_kills = 0;
    int blue_team_kills = 0;
    std::vector<KillTimelinePoint> kill_timeline;
    std::vector<ChargeTimelinePoint> charge_timeline;
};
