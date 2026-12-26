#include "ai/bot_director.h"

#include <algorithm>
#include <cmath>
#include <raymath.h>

#include "core/game_app.h"

namespace ai {
namespace {

// Living teammates already reveal this entire neighborhood.
bool Spotted(const GameState& state, int team, GridCoord cell) {
    for (const auto& ally : state.players) {
        if (ally.team != team || !ally.alive) continue;
        const auto eye = state.map.WorldToCell(ally.pos);
        if (std::abs(eye.x - cell.x) <= 1 && std::abs(eye.y - cell.y) <= 1) return true;
    }
    return false;
}
}  // namespace

Order BotDirector::SearchGrass(const GameApp& game, Brain& b, const Player& p) const {
    const auto& state = game.state_;
    const auto& map = state.map;
    const float now = state.match.elapsed_seconds, tile = float(map.cell_size);
    if (now >= b.search_until || map.tall_grass.cells.empty() || p.hp < p.MaxHp() * b.traits.retreat ||
        Vector2Distance(p.pos, b.last_seen) > (5 + 4 * b.traits.search) * tile) return {};

    // Follow the last visible heading, then sweep the nearest unchecked
    // part of the patch. Never track the hidden actor or aim a spell at it.
    if (now >= b.next_search || Spotted(state, p.team, map.WorldToCell(b.search_point))) {
        b.next_search = now + .55f;
        const auto origin = map.WorldToCell(b.last_seen);
        const auto direction = Vector2Normalize(b.seen_velocity);
        const float lead = std::min(tile * 2.7f, Vector2Length(b.seen_velocity) * (.5f + now - b.search_started));
        const auto guess = Vector2Add(b.last_seen, Vector2Scale(direction, lead));
        float best = 1e6f;
        bool near_cover = false;
        for (int dy = -3; dy <= 3; ++dy) {
            for (int dx = -3; dx <= 3; ++dx) {
                const GridCoord cell{origin.x + dx, origin.y + dy};
                if (map.tall_grass.At(cell.x, cell.y) == GrassSpecies::None) continue;
                if (std::abs(dx) <= 1 && std::abs(dy) <= 1) near_cover = true;
                const auto point = map.CellCenterWorld(cell);
                if (Spotted(state, p.team, cell) || game.IsOutsideArena(point)) continue;
                const float score = Vector2Distance(guess, point) + .36f * Vector2Distance(p.pos, point)
                                  + 14 * nav_.Danger(point, p.team);
                if (score >= best || !nav_.Reachable(p.pos, point, tile * .7f)) continue;
                best = score;
                b.search_point = point;
            }
        }
        if (!near_cover || best == 1e6f) {
            b.search_until = now;
            return {};
        }
    }
    const float bonus = b.seen_carrier ? 42.f : 0.f;
    return {Task::Search, b.search_point, -1, 84 + 32 * b.traits.search + bonus - 6 * (now - b.search_started)};
}

// No contact to follow. Check plausible ambush spots by walking into
// the team's reveal range, using terrain and our own patrol history.
Order BotDirector::PatrolGrass(const GameApp& game, Brain& b, const Player& p) const {
    const auto& state = game.state_;
    const auto& map = state.map;
    const float now = state.match.elapsed_seconds, tile = float(map.cell_size);
    auto& patrol = b.patrol;
    if (grass_cells_.empty() || b.skill == Skill::Easy) return {};
    // With no better play, even an injured wizard needs a kill to
    // recover a deficit. Protect a lead or a last-second draw in cover.
    const auto& match = state.match;
    const int lead = (p.team == Constants::kTeamRed ? 1 : -1) * (match.red_team_kills - match.blue_team_kills);
    const bool defend = p.hp < .3f * p.MaxHp() && match.mode_type == MatchModeType::MostKillsTimed &&
                        (lead > 0 || (lead == 0 && match.time_remaining < 20));
    if (defend) {
        patrol.until = 0;
        if (map.InTallGrass(p.pos)) return {Task::Cover, p.pos};
    } else if (patrol.until > 0) {
        if (now < patrol.until && !game.IsOutsideArena(patrol.point) &&
            !Spotted(state, p.team, map.WorldToCell(patrol.point)))
            return {Task::Patrol, patrol.point, -1, 86};
        patrol.checked[patrol.visited++ % patrol.checked.size()] = patrol.point;
        patrol.until = 0;
    }

    float best = 1e6f;
    for (auto cell : grass_cells_) {
        const auto point = map.CellCenterWorld(cell);
        const float distance = Vector2Distance(point, p.pos);
        const float score = distance + .35f * Vector2Distance(point, state.match.arena_center_world)
                            + 10 * nav_.Danger(point, p.team);
        if (score >= best || game.IsOutsideArena(point) || (!defend && Spotted(state, p.team, cell))) continue;
        if (!defend) {
            const auto checked_end = patrol.checked.begin() + std::min(patrol.visited, int(patrol.checked.size()));
            if (std::any_of(patrol.checked.begin(), checked_end, [&](Vector2 seen) {
                    return Vector2Distance(point, seen) < 2 * tile;
                })) continue;
        }
        if (!nav_.Reachable(p.pos, point, .6f * tile)) continue;
        best = score;
        patrol.point = point;
    }
    if (best == 1e6f) return {};
    if (defend) return {Task::Cover, patrol.point};
    patrol.until = now + 2 + Vector2Distance(patrol.point, p.pos) * 1.5f / Constants::kPlayerMaxSpeed;
    if (game.headless_) ++b.metrics.tactics["scout"];
    return {Task::Patrol, patrol.point, -1, 86};
}

Order BotDirector::SeekCover(const GameApp& game, Brain& b, const Player& p, const Player& enemy) const {
    const auto& state = game.state_;
    const auto& map = state.map;
    const float tile = float(map.cell_size);
    if (map.tall_grass.cells.empty() || Vector2Distance(p.pos, enemy.pos) < tile) return {};
    const auto origin = map.WorldToCell(p.pos);
    Order best;
    for (int dy = -4; dy <= 4; ++dy) {
        for (int dx = -4; dx <= 4; ++dx) {
            const GridCoord cell{origin.x + dx, origin.y + dy};
            if (map.tall_grass.At(cell.x, cell.y) == GrassSpecies::None) continue;
            const auto point = map.CellCenterWorld(cell);
            const float distance = Vector2Distance(point, p.pos);
            const float separation = Vector2Distance(point, enemy.pos);
            if (distance > 4 * tile || separation < 2.3f * tile || game.IsOutsideArena(point)) continue;
            const float score = std::min(5 * tile, separation) - .85f * distance - nav_.Danger(point, p.team) * 22;
            if (score > best.utility && nav_.Clear(p.pos, point)) best = {Task::Cover, point, -1, score};
        }
    }
    if (best.task == Task::Cover && b.goal.task != Task::Cover) {
        b.steer_until = state.match.elapsed_seconds + 1.25f;
        b.steer_target = enemy.id;
    }
    return best;
}
}  // namespace ai
