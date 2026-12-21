#include "ai/bot_director.h"

#include <algorithm>
#include <cmath>
#include <raymath.h>

#include "core/game_app.h"
#include "gameplay/rune_rules.h"

namespace ai {
namespace {

void Cast(Brain& brain, ClientInputMessage& input, RuneType rune, Vector2 center) {
    brain.aim = center;
    input.request_rune_type = int(rune);
    input.primary_pressed = true;
}

bool BlocksShot(const std::vector<Rectangle>& blocks, Vector2 from, Vector2 to) {
    for (auto box : blocks) {
        if (CheckCollisionPointRec(to, box)) continue;  // A vase can itself be the target.
        box.x -= 4;
        box.y -= 4;
        box.width += 8;
        box.height += 8;
        const Vector2 a{box.x, box.y}, b{box.x + box.width, box.y + box.height};
        Vector2 hit{};
        if (std::min(from.x, to.x) > b.x || std::max(from.x, to.x) < a.x ||
            std::min(from.y, to.y) > b.y || std::max(from.y, to.y) < a.y) continue;
        const Vector2 c{b.x, a.y}, d{a.x, b.y};
        if (CheckCollisionPointRec(from, box) || CheckCollisionLines(from, to, a, c, &hit) ||
            CheckCollisionLines(from, to, c, b, &hit) || CheckCollisionLines(from, to, b, d, &hit) ||
            CheckCollisionLines(from, to, d, a, &hit)) return true;
    }
    return false;
}

bool WallThreatensAlly(const GameState& state, int team, GridCoord first, GridCoord last, float delay) {
    // Match the wall spell's middle cell and direction, including the two end pieces.
    const bool horizontal = first.y == last.y;
    const int length = Constants::kIceWallLengthCells;
    const float size = float(state.map.cell_size);
    const int x = std::max(first.x, last.x) - (horizontal ? length / 2 : 0);
    const int y = std::max(first.y, last.y) - (horizontal ? 0 : length / 2);
    const Rectangle bounds{x * size - 12, y * size - 12, (horizontal ? length : 1) * size + 24,
                           (horizontal ? 1 : length) * size + 24};
    for (const auto& ally : state.players) {
        if (!ally.alive || ally.team != team) continue;
        const auto center = Vector2Add(ally.pos, {0, Constants::kPlayerHitboxOffsetY});
        const auto future = Vector2Add(center, Vector2Scale(ally.vel, std::min(delay + 0.3f, 0.8f)));
        if (CheckCollisionPointRec(center, bounds) || CheckCollisionPointRec(future, bounds)) return true;
    }
    return false;
}

}  // namespace

bool BotDirector::IsAltarCell(GridCoord cell) const {
    return std::find(altar_cells_.begin(), altar_cells_.end(), cell) != altar_cells_.end();
}

bool BotDirector::WouldTrigger(const GameState& state, GridCoord cell, RuneType rune, bool altar_only) const {
    for (const auto& other : state.runes) {
        if (std::abs(other.cell.x - cell.x) > 1 || std::abs(other.cell.y - cell.y) > 1) continue;
        if (altar_only && !IsAltarCell(other.cell)) continue;
        for (const auto& recipe : recipes_) {
            if (recipe.last == rune && recipe.first == other.rune_type &&
                other.cell == GridCoord{cell.x + recipe.offset.x, cell.y + recipe.offset.y}) return true;
        }
    }
    return false;
}

bool BotDirector::CanPlace(const GameApp& game, const Player& p, RuneType rune, GridCoord cell, bool ready) const {
    if (!game.state_.map.IsInside(cell) || !game.IsRuneAvailableToPlayer(p, rune)) return false;
    if (ready && GetPlayerRuneCooldownRemaining(p, rune) > 0) return false;
    if (RuneUsesCharges(rune) && GetPlayerRuneChargeCount(p, rune) == 0) return false;
    const auto distance = Vector2Distance(p.pos, game.CellToWorldCenter(cell));
    if (distance > game.GetPlayerRuneCastRangeWorld(p) || p.mana < game.GetRunePlacementManaCost(p, rune, cell)) return false;
    return !game.IsCellOccupiedByRune(cell) && !game.IsCellOccupiedByFireStormDummy(cell) && game.IsTileRunePlaceable(cell);
}

bool BotDirector::ControlCast(const GameApp& game, Brain& b, const Player& p, const Player* enemy,
                              ClientInputMessage& input) {
    const auto& state = game.state_;
    const auto& map = state.map;
    const float now = state.match.elapsed_seconds;
    const float size = float(map.cell_size);
    const auto task = b.goal.task;
    const bool covering = b.role == Role::Guard || b.role == Role::Support;
    if (now < b.next_control || (!covering && task != Task::Raid) ||
        (task != Task::Defend && task != Task::Escort && task != Task::Raid && task != Task::Attune) ||
        p.mana < 16 + b.traits.reserve * 14 || (enemy && Vector2Distance(p.pos, enemy->pos) < 3 * size) ||
        (b.combo.next != RuneType::None && b.combo.expires > now) || !game.IsInfluenceZoneSystemEnabled()) return false;
    const auto* away = game.FindCastleByTeam(1 - p.team);
    if (!away) return false;
    Vector2 center = b.goal.point;
    if (task == Task::Defend || task == Task::Attune) {
        const auto* output = game.FindMapObjectById(b.goal.target);
        if (!output) return false;
        center = map.CellCenterWorld(output->cell);
    }
    if (Vector2Distance(center, p.pos) > game.GetPlayerRuneCastRangeWorld(p)) return false;
    b.next_control = now + 0.8f;
    const auto toward = Vector2Normalize(Vector2Subtract(enemy ? enemy->pos : map.CellCenterWorld(away->cell), center));
    const auto origin = game.WorldToCell(center);
    float best = -1e6f;
    GridCoord chosen{};
    RuneType selected = RuneType::None;
    // Favor approach lanes and patches covering slots diagonally. Orthogonal
    // neighbors could consume the runner's next rune in an accidental combo.
    for (int dy = -3; dy <= 3; ++dy) {
        for (int dx = -3; dx <= 3; ++dx) {
            const GridCoord cell{origin.x + dx, origin.y + dy};
            if (!map.IsInside(cell) || IsAltarCell(cell) || game.IsVolatileCastCellForPlayer(p, cell)) continue;
            const Vector2 offset{float(dx), float(dy)};
            const float along = Vector2DotProduct(offset, toward);
            if (along < 0.5f || !nav_.Reachable(p.pos, map.CellCenterWorld(cell), size * 0.6f)) continue;
            int coverage = 0;
            bool adjacent = false;
            for (const auto& slot : altar_cells_) {
                const int x = std::abs(slot.x - cell.x), y = std::abs(slot.y - cell.y);
                if (x + y == 1) adjacent = true;
                if (x == 1 && y == 1) ++coverage;
            }
            if (adjacent) continue;
            int overlap = 0;
            for (const auto& patch : state.influence_zones) {
                if (patch.team == p.team && std::abs(cell.x - patch.cell.x) <= 1 &&
                    std::abs(cell.y - patch.cell.y) <= 1) ++overlap;
            }
            if (overlap >= 3) continue;
            const float lane = Vector2Distance(offset, Vector2Scale(toward, 2.5f));
            for (auto type : {RuneType::Earth, RuneType::Water, RuneType::Fire}) {
                const float score = 4 * coverage - lane - 2 * overlap + (type == RuneType::Earth ? 1 : 0);
                if (score <= best || WouldTrigger(state, cell, type) || !CanPlace(game, p, type, cell)) continue;
                chosen = cell;
                selected = type;
                best = score;
            }
        }
    }
    if (selected == RuneType::None) return false;
    Cast(b, input, selected, map.CellCenterWorld(chosen));
    b.placing_control = true;
    b.next_control = now + 16 - 10 * b.traits.control;
    return true;
}

bool BotDirector::ObjectiveCast(const GameApp& game, Brain& brain, const Player& p, ClientInputMessage& input) {
    const auto& state = game.state_;
    const auto& map = state.map;
    const float range = game.GetPlayerRuneCastRangeWorld(p);
    if (brain.goal.task == Task::Deliver) {
        const auto* castle = game.GetAlliedCastleForPlayer(p);
        if (!castle || GetPlayerRuneCooldownRemaining(p, RuneType::Catalyst) > 0 ||
            Vector2Distance(p.pos, brain.goal.point) > range + Constants::kCastleInteractionRangeTiles * map.cell_size) return false;
        // Favor cheap, reachable cells in the friendly charging circle. Avoid charging the other team.
        float best = 1e6f;
        GridCoord choice{};
        const int radius = int(Constants::kCastleInteractionRangeTiles);
        for (int dy = -radius; dy <= radius; ++dy) {
            for (int dx = -radius; dx <= radius; ++dx) {
                if (dx * dx + dy * dy > radius * radius) continue;
                const GridCoord cell{castle->cell.x + dx, castle->cell.y + dy};
                const auto point = map.CellCenterWorld(cell);
                const float score = Vector2Distance(p.pos, point) + 10 * std::hypot(float(dx), float(dy)) +
                                    (game.IsVolatileCastCellForPlayer(p, cell) ? 500 : 0);
                if (score >= best || !CanPlace(game, p, RuneType::Catalyst, cell)) continue;
                const auto* enemy = game.FindCastleByTeam(1 - p.team);
                if (enemy && Vector2Distance(point, map.CellCenterWorld(enemy->cell)) <= radius * map.cell_size) continue;
                best = score;
                choice = cell;
            }
        }
        if (best < 1e6f) {
            Cast(brain, input, RuneType::Catalyst, map.CellCenterWorld(choice));
            brain.combo = {};
            return true;
        }
    }
    if (brain.goal.task != Task::Attune && brain.goal.task != Task::Defend) return false;
    // Leave some mana for denial and defense while a nearby runner is already channeling.
    if (brain.goal.task == Task::Defend && p.mana < 20 + brain.traits.reserve * 10) {
        for (const auto& ally : bots_) {
            if (ally.goal.task != Task::Attune || ally.goal.target != brain.goal.target) continue;
            const auto* runner = game.FindPlayerById(ally.id);
            if (runner && runner->alive && runner->team == p.team && runner->mana >= 6) return false;
        }
    }
    for (const auto& altar : game.altars_) {
        if (altar.output_object_id != brain.goal.target) continue;
        const auto output = map.CellCenterWorld(altar.output_cell);
        if (Vector2Distance(p.pos, output) > range + 2 * map.cell_size) continue;
        for (int id : pickup_ids_) {
            const auto* object = game.FindMapObjectById(id);
            if (object && object->alive && object->cell == altar.output_cell &&
                object->prototype_id == "catalyst_charge_pickup") return false;
        }
        int empty = 0;
        for (int id : altar.slot_object_ids) {
            const auto* slot = game.FindMapObjectById(id);
            if (slot && !game.IsCellOccupiedByRune(slot->cell)) ++empty;
        }
        if (!empty) return false;
        if (empty == 1) {
            float friendly = Vector2Distance(p.pos, output), rival = 1e6f;
            for (const auto& other : state.players) {
                if (!other.alive) continue;
                const float d = Vector2Distance(other.pos, output);
                if (other.team == p.team) friendly = std::min(friendly, d);
                else if (d < map.cell_size * 12) rival = std::min(rival, d);
            }
            if (friendly > rival + 36) return false;
        }
        float best = 1e6f;
        RuneType type = RuneType::None;
        GridCoord choice{};
        for (int id : altar.slot_object_ids) {
            const auto* slot = game.FindMapObjectById(id);
            if (!slot) continue;
            for (const auto rune : {RuneType::Water, RuneType::Fire, RuneType::Earth}) {
                if (!CanPlace(game, p, rune, slot->cell)) continue;
                const float cost = game.GetRunePlacementManaCost(p, rune, slot->cell);
                const float score = cost + (WouldTrigger(state, slot->cell, rune) ? 20 : 0) +
                                    (rune == RuneType::Earth ? 1 : 0) +
                                    Vector2Distance(p.pos, map.CellCenterWorld(slot->cell)) * 0.001f;
                if (score < best) {
                    type = rune;
                    choice = slot->cell;
                    best = score;
                }
            }
        }
        if (type != RuneType::None) {
            Cast(brain, input, type, map.CellCenterWorld(choice));
            brain.combo = {};
            return true;
        }
    }
    return false;
}

void BotDirector::PlanCombat(const GameApp& game, Brain& b, const Player& p, const Player* enemy,
                             ClientInputMessage& input) {
    const auto& state = game.state_;
    const auto& map = state.map;
    const float now = state.match.elapsed_seconds;
    const float size = float(map.cell_size);
    const auto* loot = b.goal.task == Task::Loot ? game.FindMapObjectById(b.goal.target) : nullptr;
    const bool break_vase = !enemy && loot && loot->alive && loot->hp > 0 && loot->state == MapObjectState::Active;
    const auto& traits = b.traits;
    const bool delivering = b.goal.task == Task::Deliver;
    const auto* weapon = game.GetPrimaryAttack(p);
    const bool target_available = enemy || break_vase;
    const auto target = enemy ? Vector2Add(enemy->pos, {0, Constants::kPlayerHitboxOffsetY}) :
                        break_vase ? map.CellCenterWorld(loot->cell) : p.pos;
    const auto velocity = enemy ? enemy->vel : Vector2{};
    const float distance = Vector2Distance(target, p.pos);
    if (target_available && weapon && weapon->kind == EquipmentActionKind::Melee && p.melee_cooldown_remaining <= 0) {
        const auto future = Vector2Add(target, Vector2Scale(velocity, weapon->hit_start_seconds * traits.prediction));
        const float reach = weapon->range + (weapon->family_type == "hammer" ? 45 : 10);
        if (distance <= reach || (distance <= reach + 26 && Vector2Distance(future, p.pos) < reach)) {
            b.aim = future;
            input.primary_pressed = true;
            return;
        }
    }
    if (now < b.next_cast) return;
    const float reserve = delivering ? GetRuneManaCost(RuneType::Catalyst) * Constants::kRuneVolatileManaMultiplier :
                          (enemy && enemy->hp <= Constants::kProjectileDamage ? 0 : traits.reserve * 10);
    if (p.mana < reserve) return;
    const bool continuing = b.combo.next != RuneType::None && now < b.combo.expires &&
                            game.IsCellOccupiedByRune(b.combo.anchor);
    if (continuing && GetPlayerRuneCooldownRemaining(p, b.combo.next) > 0) return;
    if (!continuing) b.combo = {};

    // Compare useful healing and expected combat impact in HP-equivalent units.
    SpellChoice best = PlanHealing(game, b, p, input, reserve);
    const bool attack = target_available && !(break_vase && !p.weapon_slots[0].empty()) &&
                        !(delivering && distance > 4 * size);
    if (attack) {
        // Predict through setup, activation and flight. Evaluate both completing an existing
        // pattern (including a teammate's) and constructing one from two empty cells.
        const bool can_slow = enemy && std::none_of(enemy->status_effects.begin(), enemy->status_effects.end(),
            [](const auto& status) { return status.type == StatusEffectType::Frozen && status.remaining_seconds > 0; });
        const float error = !enemy ? 0 : b.skill == Skill::Easy ? 21 : b.skill == Skill::Normal ? 9 : 3;
        std::uniform_real_distribution<float> jitter(-error, error);
        const Vector2 aim = Vector2Add(target, {jitter(b.random), jitter(b.random)});
        for (const auto& recipe : recipes_) {
            const bool wave = recipe.name == "ice_wave";
            const bool spray = recipe.name == "hot_earth_spray";
            const bool wall = recipe.name == "ice_wall";
            if (!wave && !spray && !wall && recipe.name != "fire_bolt") continue;
            if (wall && (break_vase || (b.goal.task != Task::Recover && !delivering))) continue;
            if (!game.IsRuneAvailableToPlayer(p, recipe.last)) continue;
            const bool storm_anchor = recipe.first == RuneType::FireStormDummy;
            if (storm_anchor && recipe.name != "fire_bolt") continue;
            const auto off = recipe.offset;
            const Vector2 direction{float(off.x), float(off.y)};
            const auto evaluate = [&](GridCoord last, bool setup) {
                const GridCoord anchor{last.x + off.x, last.y + off.y};
                if (IsAltarCell(last) || IsAltarCell(anchor)) return;
                if (setup && (!CanPlace(game, p, recipe.first, anchor) ||
                              WouldTrigger(state, anchor, recipe.first))) return;
                if (!CanPlace(game, p, recipe.last, last, !setup) ||
                    WouldTrigger(state, last, recipe.last, true)) return;
                const float cost = game.GetRunePlacementManaCost(p, recipe.last, last) +
                                   (setup ? game.GetRunePlacementManaCost(p, recipe.first, anchor) : 0);
                if (cost + reserve > p.mana) return;
                auto origin = map.CellCenterWorld(last);
                if (wave) origin = Vector2Lerp(origin, map.CellCenterWorld(anchor), 0.5f);
                const float delay = setup ? std::max(GetPlayerRuneCooldownRemaining(p, recipe.last),
                    recipe.first == recipe.last ? GetRuneCooldownSeconds(recipe.first) : Constants::kRuneMinCrossCooldownSeconds) : 0;
                const float speed = wave ? Constants::kIceWaveShardSpeed : Constants::kProjectileSpeed *
                                    (storm_anchor ? Constants::kStaticFireBoltSpeedMultiplier : 1.0f);
                const float activation = GetRuneActivationSeconds(recipe.last) *
                    (game.IsVolatileCastCellForPlayer(p, last) ? Constants::kRuneVolatileActivationMultiplier : 1);
                const float travel = Vector2Distance(origin, aim) / speed;
                const auto predicted = Vector2Add(aim, Vector2Scale(velocity, (delay + activation + travel) * traits.prediction));
                const auto delta = Vector2Subtract(predicted, origin);
                const float along = Vector2DotProduct(delta, direction);
                const float miss = std::fabs(direction.x * delta.y - direction.y * delta.x);
                if (wall) {
                    if (Vector2Distance(origin, predicted) > size * 2.5f ||
                        WallThreatensAlly(state, p.team, anchor, last, delay + activation)) return;
                } else {
                    if (along < (wave ? 12 : -5) || along > (wave ? Constants::kIceWaveRangeTiles : 14) * size) return;
                    const float tolerance = wave ? Constants::kPlayerHitboxWidth / 2 + Constants::kIceWaveShardCollisionRadius +
                        along * std::tan(Constants::kIceWaveFanAngleDegrees * DEG2RAD * 0.5f) :
                        (spray ? Constants::kEarthShotRadius : Constants::kFireBoltCollisionRadius) +
                            Constants::kPlayerHitboxWidth / 2 + 5;
                    if (miss > tolerance || BlocksShot(projectile_blocks_, origin, predicted)) return;
                }
                float value = 0;
                if (wall) {
                    // A barrier buys time during a retreat, but cannot deal a finishing hit.
                    value = Constants::kIceWallMaxHp * 0.3f * (0.65f + traits.control);
                } else {
                    float damage = Constants::kProjectileDamage;
                    float control = storm_anchor ? Constants::kStaticFireBoltStunSeconds * 6 : 0;
                    if (wave) {
                        const float spread = along * std::tan(Constants::kIceWaveFanAngleDegrees * DEG2RAD * 0.5f);
                        const float radius = Constants::kPlayerHitboxWidth / 2 +
                                             Constants::kIceWaveShardCollisionRadius * Constants::kIceWaveShardScale;
                        const float fraction = std::min(1.0f, radius / std::max(radius, spread));
                        damage = Constants::kIceWaveShardDamage * Constants::kIceWaveShardCount * fraction;
                        if (can_slow)
                            control = Constants::kFrozenStatusDurationSeconds * (1 - Constants::kFrozenMovementSpeedMultiplier) * 9;
                    } else if (spray) {
                        const float lateral = std::abs(direction.x * velocity.y - direction.y * velocity.x);
                        const float dwell = break_vase ? 1.0f : std::min(0.65f, size / std::max(1.0f, lateral));
                        const float shots = 1 + std::min(dwell, float(Constants::kSprayDuration)) /
                                                  float(Constants::kSprayShotInterval);
                        damage = shots * (along < size ? Constants::kEarthShotDamage : Constants::kHotEarthShotDamage);
                        if (!break_vase) control = traits.control * (b.goal.task == Task::Defend ? 14 : 6);
                    }
                    const float hp = enemy ? float(enemy->hp) : loot->hp;
                    const float finish = damage >= hp ? 18.0f : 0.0f;
                    const float accuracy = std::clamp(1 - miss / (wave ? 50 + along * 0.3f : 28), 0.2f, 1.0f);
                    value = (std::min(damage, hp) + finish + control) * accuracy;
                    if (wave) value *= 0.85f + 0.4f * traits.water;
                    if (enemy) value *= 0.8f + 0.4f * traits.aggression;
                }
                // Long setups and flights give moving targets more time to change course.
                const float wait = delay + activation + (wall ? Constants::kIceWallMaterializeSeconds : travel);
                float score = value - ManaPenalty(p, traits, cost) -
                              wait * (enemy ? 6 - 3 * traits.combo : 1);
                if (!setup && continuing && anchor == b.combo.anchor && recipe.name == b.combo.spell)
                    score += last == b.combo.cell ? 4 : 2;
                if (score <= best.score) return;
                best = {score, setup ? recipe.first : recipe.last, setup ? anchor : last,
                        setup ? Combo{recipe.last, last, anchor, recipe.name, now + delay + 0.85f} : Combo{}};
            };
            for (const auto& rune : state.runes) {
                if (!rune.active || rune.castle_charging || rune.rune_type != recipe.first) continue;
                evaluate({rune.cell.x - off.x, rune.cell.y - off.y}, false);
            }
            if (storm_anchor) {
                for (const auto& dummy : state.fire_storm_dummies) {
                    if (dummy.alive && dummy.state != FireStormDummyState::Dying) {
                        evaluate({dummy.cell.x - off.x, dummy.cell.y - off.y}, false);
                    }
                }
                continue;
            }
            if (GetPlayerRuneCooldownRemaining(p, recipe.first) > 0) continue;
            const float setup = std::max(GetPlayerRuneCooldownRemaining(p, recipe.last),
                recipe.first == recipe.last ? GetRuneCooldownSeconds(recipe.first) : Constants::kRuneMinCrossCooldownSeconds);
            const float lead = setup + GetRuneActivationSeconds(recipe.last) + size / Constants::kProjectileSpeed;
            const auto predicted = Vector2Add(aim, Vector2Scale(velocity, lead * traits.prediction));
            const auto cell = game.WorldToCell(predicted);
            for (int back = 1; back <= 4; ++back) evaluate({cell.x - back * off.x, cell.y - back * off.y}, true);
        }
    }
    if (best.first != RuneType::None) {
        Cast(b, input, best.first, map.CellCenterWorld(best.cell));
        b.combo = best.followup;
        b.next_cast = now + 0.12f;
        return;
    }
    b.combo = {};
    if (enemy && !delivering) {
        const auto cell = game.WorldToCell(target);
        if (!IsAltarCell(cell) && !WouldTrigger(state, cell, RuneType::Earth) &&
            CanPlace(game, p, RuneType::Earth, cell) &&
            game.GetRunePlacementManaCost(p, RuneType::Earth, cell) + reserve <= p.mana)
            Cast(b, input, RuneType::Earth, map.CellCenterWorld(cell));
    }
}

}  // namespace ai
