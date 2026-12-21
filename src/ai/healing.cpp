#include "ai/bot_director.h"

#include <algorithm>
#include <raymath.h>

#include "core/game_app.h"
#include "gameplay/rune_rules.h"

namespace ai {
namespace {

// Only value HP the recipient can use after their current regeneration finishes.
float UsefulHeal(const Player& player) {
    float missing = float(Constants::kMaxHp - player.hp);
    for (const auto& status : player.status_effects) {
        if (status.type == StatusEffectType::Regeneration && status.remaining_seconds > 0) {
            missing -= status.remaining_seconds * status.magnitude_per_second + status.accumulated_magnitude;
        }
    }
    return std::clamp(missing, 0.0f, HealingField::kTotalHeal);
}

}  // namespace

Order BotDirector::SeekHealing(const GameApp& game, const Brain& b, const Player& p, const Player* enemy) const {
    const auto& state = game.state_;
    Order best;
    if (state.healing_fields.empty() || p.hp >= Constants::kMaxHp) return best;
    const float hp = UsefulHeal(p);
    const float speed = Constants::kPlayerMaxSpeed * game.GetPlayerMovementSpeedMultiplier(p);
    if (hp < 1 || speed < 1) return best;
    const float tile = state.map.cell_size;
    const float now = state.match.elapsed_seconds;
    for (const auto& field : state.healing_fields) {
        if (!field.CanHeal(p.id, p.team, now) || field.Contains(p.pos, tile)) continue;
        if (b.avoid_task == Task::Heal && b.avoid_object == field.cast.id && now < b.avoid_until) continue;
        // Approach from either end. The midpoint can be blocked even when a tip is clear.
        const Vector2 diagonal{tile, field.cast.descending ? tile : -tile};
        for (float offset : {0.0f, -0.5f, 0.5f, -1.0f, 1.0f}) {
            const auto point = Vector2Add(field.cast.center, Vector2Scale(diagonal, offset));
            const float distance = Vector2Distance(point, p.pos);
            const float eta = distance / speed + 0.12f;
            if (distance > 6 * tile || !field.CanHeal(p.id, p.team, now + eta) || game.IsOutsideArena(point) ||
                !nav_.Clear(p.pos, point)) continue;
            const float danger = nav_.Danger(point, p.team) + nav_.Danger(Vector2Lerp(p.pos, point, 0.5f), p.team);
            const float exposure = enemy ? std::max(0.0f, 3 - Vector2Distance(point, enemy->pos) / tile) : 0;
            const float value = hp - 9 * eta - 4 * danger - 6 * exposure;
            if (value > best.utility) best = {Task::Heal, point, field.cast.id, value};
        }
    }
    return best;
}

SpellChoice BotDirector::PlanHealing(const GameApp& game, const Brain& b, const Player& p,
                                    const ClientInputMessage& input, float reserve) const {
    SpellChoice best;
    const auto& state = game.state_;
    const auto& map = state.map;
    const float now = state.match.elapsed_seconds;
    const float earth_cd = GetPlayerRuneCooldownRemaining(p, RuneType::Earth);
    if (!game.IsRuneAvailableToPlayer(p, RuneType::Earth) || earth_cd > Constants::kRuneMinCrossCooldownSeconds ||
        p.mana < reserve + GetRuneManaCost(RuneType::Earth) || b.goal.task == Task::Escape) return best;

    struct Patient { Vector2 position, velocity; float value; };
    std::vector<Patient> patients;
    for (const auto& ally : state.players) {
        if (!ally.alive || ally.team != p.team || ally.hp >= Constants::kMaxHp) continue;
        const bool self = p.id == ally.id;
        if (!self && ally.id >= kBotIdBase && ally.id - kBotIdBase < int(bots_.size()) &&
            bots_[ally.id - kBotIdBase].goal.task == Task::Heal) continue;
        if (self && (input.request_item_id == "health_small" || b.goal.task == Task::Heal)) continue;
        const float useful = UsefulHeal(ally);
        if (useful < 1 || Vector2Distance(p.pos, ally.pos) > game.GetPlayerRuneCastRangeWorld(p) + map.cell_size)
            continue;
        const auto future = Vector2Add(ally.pos, Vector2Scale(ally.vel, Constants::kRuneMinCrossCooldownSeconds));
        const auto covers = [&](const HealingField& field) {
            return field.Contains(ally.pos, map.cell_size) || field.Contains(future, map.cell_size);
        };
        bool covered = std::any_of(state.healing_fields.begin(), state.healing_fields.end(), [&](const auto& field) {
            return field.CanHeal(ally.id, ally.team, now) && covers(field);
        });
        // A teammate may already have committed Water and be waiting on Earth.
        for (const auto& other : bots_) {
            if (other.id == p.id || other.combo.spell != "healing_field" || other.combo.expires <= now) continue;
            const auto* caster = game.FindPlayerById(other.id);
            if (caster && caster->alive && caster->team == p.team &&
                covers(HealingField::Between(map.CellCenterWorld(other.combo.anchor), map.CellCenterWorld(other.combo.cell))))
                covered = true;
        }
        if (covered) continue;
        const float urgency = 1 + (1 - float(ally.hp) / Constants::kMaxHp) * b.traits.retreat;
        const float support = self ? 1.0f : (b.role == Role::Support ? 1.2f : 0.65f + 0.4f * b.traits.control);
        patients.push_back({ally.pos, ally.vel, useful * urgency * support});
    }
    if (patients.empty()) return best;

    for (const auto& recipe : recipes_) {
        if (recipe.name != "healing_field") continue;
        const auto off = recipe.offset;
        const auto evaluate = [&](GridCoord last, bool setup) {
            const GridCoord anchor{last.x + off.x, last.y + off.y};
            if (IsAltarCell(anchor) || IsAltarCell(last) || !CanPlace(game, p, recipe.last, last, !setup) ||
                WouldTrigger(state, last, recipe.last, true)) return;
            if (setup && (!CanPlace(game, p, recipe.first, anchor) || WouldTrigger(state, anchor, recipe.first) ||
                          WouldTrigger(state, last, recipe.last))) return;
            // Do not wall in the patient by also completing an orthogonal Ice Wall.
            for (const auto& rune : state.runes) {
                if (rune.rune_type == RuneType::Water &&
                    std::abs(last.x - rune.cell.x) + std::abs(last.y - rune.cell.y) == 1) return;
            }
            const float cost = game.GetRunePlacementManaCost(p, recipe.last, last) +
                               (setup ? game.GetRunePlacementManaCost(p, recipe.first, anchor) : 0);
            if (cost + reserve > p.mana) return;
            const auto field = HealingField::Between(map.CellCenterWorld(anchor), map.CellCenterWorld(last));
            const float delay = setup ? Constants::kRuneMinCrossCooldownSeconds : 0;
            const float activation = GetRuneActivationSeconds(recipe.last) *
                (game.IsVolatileCastCellForPlayer(p, last) ? Constants::kRuneVolatileActivationMultiplier : 1);
            float score = 0;
            for (const auto& patient : patients) {
                const auto predicted = Vector2Add(patient.position, Vector2Scale(patient.velocity, delay + activation));
                if (!field.Contains(predicted, map.cell_size)) continue;
                // Favor a little room for a direction change during setup.
                const float offset = Vector2Distance(predicted, field.cast.center) / map.cell_size;
                score += patient.value * (1 - 0.12f * offset);
            }
            score -= ManaPenalty(p, b.traits, cost) + (delay + activation) * 5;
            if (!setup && b.combo.spell == recipe.name && b.combo.anchor == anchor) score += 1;
            if (score <= best.score) return;
            best = {score, setup ? recipe.first : recipe.last, setup ? anchor : last,
                    setup ? Combo{recipe.last, last, anchor, recipe.name, now + delay + 0.85f} : Combo{}};
        };
        for (const auto& rune : state.runes) {
            if (rune.active && !rune.castle_charging && rune.rune_type == recipe.first)
                evaluate({rune.cell.x - off.x, rune.cell.y - off.y}, false);
        }
        if (!game.IsRuneAvailableToPlayer(p, recipe.first) || GetPlayerRuneCooldownRemaining(p, recipe.first) > 0)
            continue;
        for (const auto& patient : patients) {
            const float delay = Constants::kRuneMinCrossCooldownSeconds + GetRuneActivationSeconds(recipe.last);
            const auto target = game.WorldToCell(Vector2Add(patient.position, Vector2Scale(patient.velocity, delay)));
            for (int y = -1; y <= 1; ++y)
                for (int x = -1; x <= 1; ++x) evaluate({target.x + x, target.y + y}, true);
        }
    }
    return best;
}

}  // namespace ai
