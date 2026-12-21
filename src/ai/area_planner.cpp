#include "ai/bot_director.h"

#include <algorithm>
#include <raymath.h>

#include "core/game_app.h"
#include "gameplay/rune_rules.h"

namespace ai {

// Catalyst recipes have no ordering constraint. Recheck every prerequisite after
// each placement because other players can react with or fill a cell mid-plan.
bool BotDirector::AreaCast(const GameApp& game, Brain& b, const Player& p, const Player* enemy,
                           ClientInputMessage& input) {
    const auto& state = game.state_;
    const auto& map = state.map;
    const auto* home = game.GetAlliedCastleForPlayer(p);
    const float now = state.match.elapsed_seconds;
    const auto feasible = [&](int index, GridCoord center, bool execute, float& cost) {
        const auto& recipe = area_recipes_[index];
        cost = 0;
        RuneType next = RuneType::None;
        GridCoord next_cell{};
        for (const auto& [rune, offset] : recipe.steps) {
            const GridCoord cell{center.x + offset.x, center.y + offset.y};
            if (!map.IsInside(cell) || IsAltarCell(cell)) return false;
            const auto prior = std::find_if(state.runes.begin(), state.runes.end(),
                                            [cell](const Rune& other) { return other.cell == cell; });
            if (prior != state.runes.end()) {
                if (prior->rune_type != rune || prior->castle_charging || rune == RuneType::Catalyst) return false;
                if (!prior->active && execute) return true;  // Wait for activation before advancing.
                continue;
            }
            if (!CanPlace(game, p, rune, cell, false) || WouldTrigger(state, cell, rune)) return false;
            cost += game.GetRunePlacementManaCost(p, rune, cell);
            if (next == RuneType::None) {
                next = rune;
                next_cell = cell;
            }
        }
        if (cost > p.mana || next == RuneType::None) return false;
        if (execute && GetPlayerRuneCooldownRemaining(p, next) <= 0) {
            b.aim = map.CellCenterWorld(next_cell);
            input.request_rune_type = int(next);
            input.primary_pressed = true;
        }
        return true;
    };
    float cost = 0;
    if (b.area.recipe >= 0) {
        if (now < b.area.expires && feasible(b.area.recipe, b.area.center, true, cost)) return true;
        b.area = {};
        return false;
    }
    if (!enemy || !home || p.hp < 32 || !game.IsRuneAvailableToPlayer(p, RuneType::Fire)) return false;
    // Leave early upgrades to the castle unless the circle already cut it off
    // or a specialist has enough mana for a full storm.
    if (!game.IsOutsideArena(map.CellCenterWorld(home->cell)) && home->level < 3 &&
        b.traits.combo < 0.88f) return false;
    const auto intercept = Vector2Add(enemy->pos, Vector2Scale(enemy->vel, 0.6f * b.traits.prediction));
    const auto point = game.WorldToCell(Vector2Lerp(p.pos, intercept, 0.55f));
    float best = -1e6f;
    for (int i = 0; i < int(area_recipes_.size()); ++i) {
        const auto& recipe = area_recipes_[i];
        const bool storm = recipe.name == "fire_storm";
        if (!storm && !game.IsRuneAvailableToPlayer(p, RuneType::Earth)) continue;
        if (storm && b.traits.combo < 0.65f) continue;
        for (int y = -2; y <= 2; ++y) {
            for (int x = -2; x <= 2; ++x) {
                const GridCoord center{point.x + x, point.y + y};
                const auto position = map.CellCenterWorld(center);
                if (game.IsOutsideArena(position)) continue;
                if (std::any_of(state.castles.begin(), state.castles.end(), [&](const CastleState& castle) {
                    return Vector2Distance(position, map.CellCenterWorld(castle.cell)) <=
                           Constants::kCastleInteractionRangeTiles * map.cell_size;
                })) continue;
                if (!feasible(i, center, false, cost)) continue;
                // Value one likely follow-up from the storm or the flower, then
                // charge only for missing runes, including volatile placement.
                const float value = storm
                    ? b.traits.combo * (Constants::kProjectileDamage + Constants::kStaticFireBoltStunSeconds * 6)
                    : (0.5f + b.traits.control) * (Constants::kFireSpiritExplosionDamage +
                        Constants::kBurningDamagePerSecond * Constants::kBurningStatusDurationSeconds);
                const float score = value - ManaPenalty(p, b.traits, cost) - (x*x + y*y) * 4;
                if (score <= 0 || score <= best) continue;
                best = score;
                b.area = {i, center, now + 8.0f};
            }
        }
    }
    if (b.area.recipe < 0) return false;
    b.combo = {};
    return feasible(b.area.recipe, b.area.center, true, cost);
}

}  // namespace ai
