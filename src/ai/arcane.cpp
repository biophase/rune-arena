#include "ai/bot_director.h"

#include <cmath>
#include <raymath.h>

#include "core/game_app.h"
#include "gameplay/rune_rules.h"

namespace ai {

void BotDirector::ConsiderExplosion(const GameApp& game, const Brain& b, const Player& p, const Player& enemy,
                                    float reserve, SpellChoice& best) const {
    const auto& state = game.state_;
    const auto& map = state.map;
    const auto& t = b.traits;
    const float now = state.match.elapsed_seconds;
    const float arcane_cd = GetPlayerRuneCooldownRemaining(p, RuneType::Arcane);
    if (!game.IsRuneAvailableToPlayer(p, RuneType::Arcane) || arcane_cd > Constants::kRuneMinCrossCooldownSeconds ||
        p.mana < reserve + GetRuneManaCost(RuneType::Arcane)) return;
    const bool can_start = game.IsRuneAvailableToPlayer(p, RuneType::Fire) &&
        GetPlayerRuneCooldownRemaining(p, RuneType::Fire) <= 0 &&
        p.mana >= reserve + GetRuneManaCost(RuneType::Fire) + GetRuneManaCost(RuneType::Arcane);
    const auto predict = [&](const Player& target, float delay) {
        return Vector2Add(GrappleAttachmentPoint(target.pos), Vector2Scale(target.vel, delay * t.prediction));
    };
    for (const auto& recipe : recipes_) {
        if (recipe.name != "fire_explosion") continue;
        const auto off = recipe.offset;
        // The rune teleports exactly five tiles, including on diagonals. Work
        // backwards from the desired impact. Walls do not block this spell.
        const auto flight = Vector2Scale(Vector2Normalize({float(off.x), float(off.y)}),
                                         map.cell_size * Constants::kFireExplosionRangeTiles);
        const float delay = GetRuneActivationSeconds(RuneType::Arcane) + Constants::kFireExplosionTeleportSeconds;
        const auto evaluate = [&](GridCoord fire, bool setup) {
            const GridCoord arcane{fire.x - off.x, fire.y - off.y};
            if (IsAltarCell(fire) || IsAltarCell(arcane)) return;
            const auto center = Vector2Add(map.CellCenterWorld(fire), flight);
            const float wait = delay + (setup ? Constants::kRuneMinCrossCooldownSeconds : 0);
            const float miss = Vector2Distance(center, predict(enemy, wait));
            if (miss > .85f * Constants::kFireWaveRangeWorld || !CanPlace(game, p, RuneType::Arcane, arcane, !setup) ||
                WouldTrigger(state, arcane, RuneType::Arcane, true)) return;
            if (setup && (!CanPlace(game, p, RuneType::Fire, fire) || WouldTrigger(state, fire, RuneType::Fire) ||
                          WouldTrigger(state, arcane, RuneType::Arcane))) return;
            const float cost = game.GetRunePlacementManaCost(p, RuneType::Arcane, arcane) +
                               (setup ? game.GetRunePlacementManaCost(p, RuneType::Fire, fire) : 0);
            if (cost + reserve > p.mana) return;
            float value = 0;
            int targets = 0;
            for (const auto& target : state.players) {
                if (!target.alive || target.team == p.team || target.NotVisibleTo(p.team)) continue;
                const float d = Vector2Distance(center, predict(target, wait));
                if (d >= Constants::kFireWaveRangeWorld) continue;
                ++targets;
                value += (std::min(target.hp, Constants::kFireExplosionDamage) +
                          (target.hp <= Constants::kFireExplosionDamage ? 18 : 5)) *
                         (1 - .55f * d / Constants::kFireWaveRangeWorld);
            }
            float score = value * (.78f + .44f * t.arcane) - ManaPenalty(p, t, cost) - wait * (5 - 2 * t.combo);
            // In an open duel, a direct bolt does more damage for less
            // mana. Prefer the teleport for cover, clusters and finishes.
            if (targets == 1 && enemy.hp > Constants::kFireExplosionDamage &&
                ClearShot(p.pos, enemy.pos) && Vector2Distance(p.pos, enemy.pos) < 8 * map.cell_size)
                score -= Constants::kProjectileDamage - Constants::kFireExplosionDamage;
            if (!setup && b.combo.spell == recipe.name && b.combo.anchor == fire && b.combo.expires > now) score += 5;
            if (score <= best.score) return;
            best = {score, setup ? RuneType::Fire : RuneType::Arcane, setup ? fire : arcane,
                    setup ? Combo{RuneType::Arcane, arcane, fire, recipe.name, now + 1.4f} : Combo{}};
        };
        if (arcane_cd <= 0) {
            for (const auto& rune : state.runes) {
                if (rune.rune_type == RuneType::Fire && rune.active && !rune.castle_charging)
                    evaluate(rune.cell, false);
            }
        }
        if (!can_start) continue;
        const auto fire = map.WorldToCell(Vector2Subtract(predict(enemy, delay + Constants::kRuneMinCrossCooldownSeconds), flight));
        evaluate(fire, true);
    }
}

bool BotDirector::LayBand(const GameApp& game, Brain& b, const Player& p, ClientInputMessage& input) {
    const auto& state = game.state_;
    const auto& map = state.map;
    const float now = state.match.elapsed_seconds;
    if (!game.IsRuneAvailableToPlayer(p, RuneType::Arcane)) return false;
    const auto place = [&](GridCoord cell, RuneType type) {
        input.request_rune_type = int(type);
        input.primary_pressed = true;
        b.aim = map.CellCenterWorld(cell);
    };
    if (b.combo.spell == "rolling_band" && now < b.combo.expires) {
        for (const auto& rune : state.runes) {
            if (!(rune.cell == b.combo.anchor) || rune.rune_type != RuneType::Earth) continue;
            if (!rune.active || GetPlayerRuneCooldownRemaining(p, RuneType::Arcane) > 0) return true;
            if (CanPlace(game, p, RuneType::Arcane, b.combo.cell) &&
                !WouldTrigger(state, b.combo.cell, RuneType::Arcane, true)) {
                place(b.combo.cell, RuneType::Arcane);
                b.combo = {};
                return true;
            }
        }
        b.combo = {};
    }
    const float tile = float(map.cell_size);
    const bool carrying = b.goal.task == Task::Deliver;
    if (now < b.next_band || !game.IsRuneAvailableToPlayer(p, RuneType::Earth) || p.riding_band ||
        (!carrying && b.goal.task != Task::Attune && b.goal.task != Task::Raid && b.goal.task != Task::Escape &&
         b.goal.task != Task::Patrol) || Vector2Distance(p.pos, b.goal.point) < (carrying ? 20 : 10) * tile ||
        GetPlayerRuneCooldownRemaining(p, RuneType::Earth) > 0 ||
        GetPlayerRuneCooldownRemaining(p, RuneType::Arcane) > Constants::kRuneMinCrossCooldownSeconds ||
        p.mana < 14 + (carrying ? 6 : 14) + 10 * (1 - b.traits.arcane)) return false;
    b.next_band = now + .85f;
    // Lay a lane a little ahead of our feet. Require four usable cells,
    // a clear entrance, and an exit that actually shortens the route.
    const auto feet = GrappleAttachmentPoint(p.pos);
    const auto direction = Vector2Normalize(Vector2Subtract(b.goal.point, p.pos));
    for (auto dir : {SpellDirection::Left, SpellDirection::Right, SpellDirection::Top, SpellDirection::Bottom}) {
        RollingBand lane;
        lane.direction = dir;
        const auto axis = lane.Axis();
        if (Vector2DotProduct(axis, direction) < .86f) continue;
        lane.start = map.WorldToCell(Vector2Add(feet, Vector2Scale(axis, 2.8f * tile)));
        const auto earth = lane.Cell(1);
        if (IsAltarCell(lane.start) || IsAltarCell(earth) ||
            !CanPlace(game, p, RuneType::Earth, earth) || !CanPlace(game, p, RuneType::Arcane, lane.start, false) ||
            WouldTrigger(state, earth, RuneType::Earth) || WouldTrigger(state, lane.start, RuneType::Arcane) ||
            game.IsVolatileCastCellForPlayer(p, lane.start) || game.IsVolatileCastCellForPlayer(p, earth)) continue;
        game.ClipRollingBand(lane, true);
        if (lane.tiles < 4) continue;
        const auto end = map.CellCenterWorld(lane.Cell(lane.tiles - 1));
        if (game.IsOutsideArena(end) || !nav_.Clear(p.pos, Vector2Subtract(end, {0, Constants::kPlayerHitboxOffsetY}))) continue;
        for (const auto& other : state.rolling_bands) {
            if (other.team == p.team && Vector2Distance(map.CellCenterWorld(other.start), feet) < 6 * tile)
                return false;
        }
        place(earth, RuneType::Earth);
        b.combo = {RuneType::Arcane, lane.start, earth, "rolling_band", now + 1.4f};
        b.next_band = now + 14;
        return true;
    }
    return false;
}
}  // namespace ai
