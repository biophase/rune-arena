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
    const float now = state.match.elapsed_seconds;
    // Estimate the bonus the team can actually use over the next six
    // seconds. Save the Catalyst if there is no teammate to share it with.
    const auto bonus_mana = [](const Player& wizard) {
        if (wizard.ManaRegenPerSecond() > wizard.mana_regen_per_second) return 0.f;
        const float passive = 6.f * wizard.mana_regen_per_second;
        return std::clamp(wizard.max_mana - wizard.mana - passive, 0.f,
                          passive * (Constants::kManaCrystalRegenMultiplier - 1.f));
    };
    const auto crystal_value = [&](GridCoord cell) {
        const auto center = map.CellCenterWorld(cell);
        const float radius = Constants::kManaCrystalRadiusTiles * map.cell_size;
        if (Vector2DistanceSqr(center, p.pos) > radius * radius) return 0.f;
        for (size_t index : game.mana_crystal_indices_) {
            const auto& crystal = state.map_objects[index];
            if (crystal.alive && crystal.owner_team == p.team && crystal.hp > 0 &&
                Vector2DistanceSqr(center, map.CellCenterWorld(crystal.cell)) <= radius * radius) return 0.f;
        }
        float shared = 0.f;
        for (const auto& ally : state.players) {
            if (!ally.alive || ally.team != p.team || ally.id == p.id ||
                Vector2DistanceSqr(ally.pos, center) > radius * radius) continue;
            shared += bonus_mana(ally);
        }
        if (shared < GetRuneManaCost(RuneType::Water)) return 0.f;
        return (bonus_mana(p) + shared) * (0.5f + b.traits.control + b.traits.water);
    };
    const auto feasible = [&](int index, GridCoord center, bool execute, float& cost) {
        const auto& recipe = area_recipes_[index];
        if (execute && recipe.name == Constants::kManaCrystalId && crystal_value(center) <= 0) return false;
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
    if (p.hp < 32 || (enemy && Vector2Distance(enemy->pos, p.pos) < 1.65f * map.cell_size)) return false;
    const auto intercept = enemy ? Vector2Add(enemy->pos, Vector2Scale(enemy->vel, 0.6f * b.traits.prediction)) : p.pos;
    const auto attack_point = game.WorldToCell(Vector2Lerp(p.pos, intercept, 0.55f));
    float best = -1e6f;
    for (int i = 0; i < int(area_recipes_.size()); ++i) {
        const auto& recipe = area_recipes_[i];
        const bool storm = recipe.name == "fire_storm";
        const bool crystal = recipe.name == Constants::kManaCrystalId;
        if (!crystal && !enemy) continue;
        if (!game.IsRuneAvailableToPlayer(p, crystal ? RuneType::Water : RuneType::Fire)) continue;
        if (!storm && !crystal && !game.IsRuneAvailableToPlayer(p, RuneType::Earth)) continue;
        if (storm && b.traits.combo < 0.65f) continue;
        // A flower can reach across the lane. Shelter the base on our
        // side of the fight instead of building under the enemy's feet.
        const auto point = storm ? attack_point : game.WorldToCell(p.pos);
        const float attack_value = storm
            ? b.traits.combo * (Constants::kProjectileDamage + Constants::kStaticFireBoltStunSeconds * 6)
            : (0.5f + b.traits.control) * (Constants::kFireSpiritExplosionDamage +
                Constants::kBurningDamagePerSecond * Constants::kBurningStatusDurationSeconds);
        for (int y = -2; y <= 2; ++y) {
            for (int x = -2; x <= 2; ++x) {
                const GridCoord center{point.x + x, point.y + y};
                const auto position = map.CellCenterWorld(center);
                if (game.IsOutsideArena(position)) continue;
                if (std::any_of(state.castles.begin(), state.castles.end(), [&](const CastleState& castle) {
                    return Vector2Distance(position, map.CellCenterWorld(castle.cell)) <=
                           Constants::kCastleInteractionRangeTiles * map.cell_size;
                })) continue;
                if (!storm && (x == 0 && y == 0)) continue;
                if (!storm && !crystal) {
                    const auto base = map.CellCenterWorld({center.x, center.y + 1});
                    if (Vector2Distance(base, p.pos) < map.cell_size ||
                        Vector2Distance(base, intercept) > Constants::kFireSpiritTargetRangeTiles * map.cell_size) continue;
                }
                const float value = crystal ? crystal_value(center) : attack_value;
                if (value <= 0 || !feasible(i, center, false, cost)) continue;
                const float score = value - ManaPenalty(p, b.traits, cost) - (x*x + y*y) * (storm ? 4 : 1)
                                     - nav_.Danger(position, p.team) * 3;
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
