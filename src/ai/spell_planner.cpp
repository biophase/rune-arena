#include "ai/bot_director.h"

#include <algorithm>
#include <cmath>
#include <raymath.h>

#include "collision/collision_world.h"
#include "core/game_app.h"
#include "gameplay/rune_rules.h"

namespace ai {
namespace {

void Cast(Brain& brain, ClientInputMessage& input, RuneType rune, Vector2 center) {
    brain.aim = center;
    input.request_rune_type = int(rune);
    input.primary_pressed = true;
}

bool WallThreatensAlly(const GameState& state, int team, GridCoord first, GridCoord last, float delay) {
    const float size = float(state.map.cell_size);
    const auto wall = IceWallFootprint(first, last, size);
    // Leave room to turn. A player pushed out of the wall can otherwise
    // be wedged between the end piece and a shore or a solid object.
    const float margin = size * .72f;
    const Rectangle bounds{wall.x - margin, wall.y - margin, wall.width + 2 * margin, wall.height + 2 * margin};
    for (const auto& ally : state.players) {
        if (!ally.alive || ally.team != team) continue;
        const auto center = Vector2Add(ally.pos, {0, Constants::kPlayerHitboxOffsetY});
        const auto movement = Vector2Scale(ally.vel, std::min(delay + Constants::kIceWallMaterializeSeconds, 0.8f));
        if (CheckCollisionPointRec(center, bounds) || CollisionWorld::SegmentAabb(center, movement, bounds)) return true;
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
    // Recheck even for unrelated casts. The host can complete multiple
    // patterns at once and either team's existing rune can become the wall.
    if (rune == RuneType::Water || rune == RuneType::Earth) {
        const RuneType other = rune == RuneType::Water ? RuneType::Earth : RuneType::Water;
        for (const auto& near : game.state_.runes) {
            if (near.rune_type != other || near.castle_charging ||
                std::abs(near.cell.x - cell.x) + std::abs(near.cell.y - cell.y) != 1) continue;
            if (WallThreatensAlly(game.state_, p.team, near.cell, cell, GetRuneActivationSeconds(rune))) return false;
        }
    }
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
    const bool setup = task == Task::Attune && b.traits.control >= .45f;
    if (now < b.next_control || (!covering && task != Task::Raid && !setup) ||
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
        const auto read = ReadAltar(game, p, b.goal.target);
        if (read.empty <= 1 || (setup && p.mana < read.cost + 9 && read.cost <= 18)) return false;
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
            int coverage = 0, disputed = 0;
            bool adjacent = false;
            for (const auto& slot : altar_cells_) {
                const int x = std::abs(slot.x - cell.x), y = std::abs(slot.y - cell.y);
                if (x + y == 1) adjacent = true;
                if (x == 1 && y == 1) {
                    ++coverage;
                    if (game.IsVolatileCastCellForPlayer(p, slot)) ++disputed;
                }
            }
            if (adjacent) continue;
            int overlap = 0;
            for (const auto& patch : state.influence_zones) {
                if (patch.team == p.team && std::abs(cell.x - patch.cell.x) <= 1 &&
                    std::abs(cell.y - patch.cell.y) <= 1) ++overlap;
            }
            if (overlap >= 3) continue;
            const float lane = Vector2Distance(offset, Vector2Scale(toward, 2.5f));
            for (auto type : {RuneType::Earth, RuneType::Water, RuneType::Fire, RuneType::Arcane}) {
                const float score = 4 * coverage + 6 * disputed - lane - 2 * overlap -
                                    .4f * GetRuneManaCost(type) + (type == RuneType::Earth && enemy ? 3 : 0);
                if (score <= best || !CanPlace(game, p, type, cell) || WouldTrigger(state, cell, type)) continue;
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
    if (brain.goal.task == Task::Deliver || brain.goal.task == Task::ClearIce) {
        const auto* castle = game.GetAlliedCastleForPlayer(p);
        if (!castle || GetPlayerRuneCooldownRemaining(p, RuneType::Catalyst) > 0) return false;
        const float reach = range + Constants::kCastleInteractionRangeTiles * map.cell_size;
        if (Vector2Distance(p.pos, map.CellCenterWorld(castle->cell)) > reach) return false;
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
        const auto read = ReadAltar(game, p, altar.output_object_id);
        if (!read.empty || (read.empty == 1 && read.pickup_lead < 6) ||
            (read.rivals && read.shortfall > 1) ||
            (state.match.mode_type == MatchModeType::CastleCharge && read.scoring_time <= 0)) return false;
        float best = 1e6f;
        RuneType type = RuneType::None;
        GridCoord choice{};
        for (int id : altar.slot_object_ids) {
            const auto* slot = game.FindMapObjectById(id);
            if (!slot) continue;
            for (const auto rune : {RuneType::Water, RuneType::Fire, RuneType::Earth, RuneType::Arcane}) {
                if (!CanPlace(game, p, rune, slot->cell)) continue;
                const float cost = game.GetRunePlacementManaCost(p, rune, slot->cell);
                // Wait for the cheap rune to come off cooldown if spending
                // more now would leave a half-finished altar for the enemy.
                if (cost > 6 && p.mana < read.cost + cost && read.empty > 1 &&
                    (game.IsRuneAvailableToPlayer(p, RuneType::Water) ||
                     game.IsRuneAvailableToPlayer(p, RuneType::Fire)) &&
                    !game.IsVolatileCastCellForPlayer(p, slot->cell)) continue;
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

void BotDirector::ConsiderBreach(const GameApp& game, const Brain& b, const Player& p, float reserve,
                                 SpellChoice& best) const {
    const auto& state = game.state_;
    if ((structure_ids_.empty() && state.ice_walls.empty()) || !game.IsRuneAvailableToPlayer(p, RuneType::Fire) ||
        GetPlayerRuneCooldownRemaining(p, RuneType::Fire) > Constants::kRuneMinCrossCooldownSeconds) return;
    const float size = float(state.map.cell_size);
    const auto consider = [&](Vector2 target, float value) {
        const auto cell = game.WorldToCell(target);
        for (const auto& recipe : recipes_) {
            if (recipe.name != "breach") continue;
            const auto off = recipe.offset;
            for (int tiles = 2; tiles <= BreachCast::kRangeTiles; ++tiles) {
                const GridCoord earth{cell.x - tiles * off.x, cell.y - tiles * off.y};
                const GridCoord fire{earth.x - off.x, earth.y - off.y};
                if (IsAltarCell(earth) || IsAltarCell(fire)) continue;
                const bool setup = std::none_of(state.runes.begin(), state.runes.end(), [&](const Rune& rune) {
                    return rune.cell == earth && rune.active && rune.rune_type == RuneType::Earth &&
                           !rune.castle_charging && rune.owner_team == p.team;
                });
                if (setup && (!CanPlace(game, p, RuneType::Earth, earth) ||
                              WouldTrigger(state, earth, RuneType::Earth))) continue;
                if (!CanPlace(game, p, RuneType::Fire, fire, !setup) ||
                    WouldTrigger(state, fire, RuneType::Fire, !setup)) continue;
                const float cost = game.GetRunePlacementManaCost(p, RuneType::Fire, fire) +
                                   (setup ? game.GetRunePlacementManaCost(p, RuneType::Earth, earth) : 0);
                if (cost + reserve > p.mana) continue;
                const auto from = game.CellToWorldCenter(earth);
                const float score = value - ManaPenalty(p, b.traits, cost) - tiles -
                                    Vector2Distance(from, p.pos) / size + (setup ? 0 : 6);
                if (score <= best.score || !ClearShot(from, target, 4, true)) continue;
                best = {score, setup ? RuneType::Earth : RuneType::Fire, setup ? earth : fire,
                        setup ? Combo{RuneType::Fire, fire, earth, "breach", state.match.elapsed_seconds + 1.4f}
                              : Combo{}};
            }
        }
    };
    for (int id : structure_ids_) {
        const auto* o = game.FindMapObjectById(id);
        if (!o || !o->alive || o->owner_team == p.team || o->state != MapObjectState::Active) continue;
        // Fire Flowers are vulnerable at their base, one cell below their seed.
        const auto box = game.GetMapObjectCollisionAabb(*o, game.FindObjectPrototype(o->prototype_id));
        consider({box.x + box.width / 2, box.y + box.height / 2}, o->hp <= 2 * BreachDrill::kDamage ? 52 : 35);
    }
    for (const auto& wall : state.ice_walls) {
        if (!wall.alive || wall.owner_team == p.team || wall.state != IceWallState::Active || wall.hp < 20) continue;
        // Open a path through the segment blocking our current objective.
        if (CollisionWorld::SegmentAabb(p.pos, Vector2Subtract(b.goal.point, p.pos),
                                        {wall.cell.x * size, wall.cell.y * size, size, size}))
            consider(game.CellToWorldCenter(wall.cell), 32);
    }
}

const IceWallPiece* BotDirector::BlockingIce(const GameApp& game, const Brain& b, const Player& p,
                                             const Player* enemy) const {
    // When pushed between ice and the shoreline, spend the last bolt on
    // an exit. Save it for the fight if an opponent is vulnerable or close.
    const auto& state = game.state_;
    const float size = float(state.map.cell_size);
    if (state.ice_walls.empty() || !game.IsRuneAvailableToPlayer(p, RuneType::Fire) ||
        (enemy && (enemy->hp <= Constants::kProjectileDamage || Vector2Distance(enemy->pos, p.pos) <= 2 * size)))
        return nullptr;
    if (b.goal.task == Task::ClearIce) {
        for (const auto& w : state.ice_walls) {
            if (w.id == b.goal.target && w.alive && w.state == IceWallState::Active && w.hp > 6 &&
                Vector2Distance(p.pos, game.CellToWorldCenter(w.cell)) <= game.GetPlayerRuneCastRangeWorld(p)) return &w;
        }
        return nullptr;
    }
    // Help a teammate who has been embedded in solid ice for at least a
    // second. Don't spend their chance to escape healing the ice with Water.
    const bool own_exit = b.avoid_until > state.match.elapsed_seconds;
    const bool rescuing = b.combo.spell == "fire_bolt" && b.combo.expires > state.match.elapsed_seconds;
    if (!own_exit && b.role != Role::Runner && (!enemy || Vector2Distance(enemy->pos, p.pos) > 5 * size) &&
        b.goal.task != Task::Deliver && b.goal.task != Task::Attune &&
        (rescuing || (b.combo.spell.empty() && p.mana >= 2 * Constants::kRuneManaCostFire + 6))) {
        const float reach = game.GetPlayerRuneCastRangeWorld(p);
        for (const auto& wall : state.ice_walls) {
            if (!wall.alive || wall.state != IceWallState::Active || wall.state_time < 1 || wall.hp <= 6 ||
                Vector2Distance(state.map.CellCenterWorld(wall.cell), p.pos) > reach) continue;
            const Rectangle inside{wall.cell.x * size + 2, wall.cell.y * size + 2, size - 4, size - 4};
            for (const auto& ally : state.players) {
                if (ally.team == p.team && ally.id != p.id && ally.alive && Vector2LengthSqr(ally.vel) < 1 &&
                    CheckCollisionRecs(inside, game.GetPlayerCollisionRect(ally.pos))) return &wall;
            }
        }
    }
    if (!own_exit && !rescuing) return nullptr;
    float nearest = size * 2;
    const IceWallPiece* result = nullptr;
    for (const auto& wall : state.ice_walls) {
        if (!wall.alive || wall.state != IceWallState::Active || wall.hp <= 6) continue;
        const float distance = Vector2Distance(p.pos, state.map.CellCenterWorld(wall.cell));
        if (distance < nearest) {
            nearest = distance;
            result = &wall;
        }
    }
    if (result && nav_.Clear(p.pos, p.pos) && nav_.Reachable(p.pos, b.goal.point, size)) return nullptr;
    return result;
}

bool BotDirector::HasRangedRune(const GameApp& game, const Player& player) {
    return game.IsRuneAvailableToPlayer(player, RuneType::Fire) ||
           game.IsRuneAvailableToPlayer(player, RuneType::Water);
}

void BotDirector::PlanCombat(const GameApp& game, Brain& b, const Player& p, const Player* enemy,
                             ClientInputMessage& input, const IceWallPiece* trapped) {
    const auto& state = game.state_;
    const auto& map = state.map;
    const float now = state.match.elapsed_seconds;
    const float size = float(map.cell_size);
    const auto* loot = b.goal.task == Task::Loot ? game.FindMapObjectById(b.goal.target) : nullptr;
    // A distant caster can stay visible across water for minutes. Keep
    // opening the vase when there's no ranged spell to trade with them.
    const bool vase = loot && loot->alive && loot->hp > 0 && loot->state == MapObjectState::Active;
    if (vase && enemy && !trapped && p.weapon_slots[0].empty() && !HasRangedRune(game, p) &&
        Vector2Distance(enemy->pos, p.pos) > 2.5f * size) enemy = nullptr;
    const bool break_vase = !enemy && vase;
    const auto& traits = b.traits;
    const bool delivering = b.goal.task == Task::Deliver;
    const auto* weapon = game.GetPrimaryAttack(p);
    // Water would heal the wall and ordinary swings cannot damage ice.
    if (trapped) enemy = nullptr;
    const bool target_available = enemy || break_vase || trapped;
    const auto target = enemy ? Vector2Add(enemy->pos, {0, Constants::kPlayerHitboxOffsetY}) :
                        trapped ? map.CellCenterWorld(trapped->cell) : break_vase ? map.CellCenterWorld(loot->cell) : p.pos;
    const auto velocity = enemy ? enemy->vel : Vector2{};
    const float distance = Vector2Distance(target, p.pos);
    if (p.weapon_slots[0] == "staff_item" && UseStaff(game, b, p, enemy, input)) return;
    if (UseWeapon(game, b, p, enemy, input)) return;
    if (target_available && !trapped && weapon && weapon->kind == EquipmentActionKind::Melee && p.melee_cooldown_remaining <= 0) {
        const auto future = Vector2Add(target, Vector2Scale(velocity, weapon->hit_start_seconds * traits.prediction));
        const float reach = weapon->range + (weapon->family_type == "hammer" ? 45 : 10);
        const auto would_blink = [&] {
            if (p.weapon_slots[0] != "staff_item" || p.mana < StaffOrb::kArcaneManaCost) return false;
            const auto* shape = game.hit_shape_library_.FindById(weapon->hit_shape_id);
            if (!shape) return false;
            const auto pivot = Vector2Add(game.GetPlayerMeleeRotationOrigin(p),
                                          Vector2Scale(p.vel, weapon->hit_start_seconds * .8f));
            const auto delta = Vector2Subtract(future, p.pos);
            const auto* rune = game.SelectStaffRune(*shape, pivot, std::atan2(delta.y, delta.x));
            return rune && rune->rune_type == RuneType::Arcane;
        };
        // UseStaff already considered safe blinks. A fallback swing must
        // not launch a second plan into water or the shrinking storm.
        if ((distance <= reach || (distance <= reach + 26 && Vector2Distance(future, p.pos) < reach)) &&
            !would_blink()) {
            b.aim = future;
            input.primary_pressed = true;
            return;
        }
    }
    if (now < b.next_cast) return;
    if (!enemy && !trapped && LayBand(game, b, p, input)) return;
    float reserve = delivering ? GetRuneManaCost(RuneType::Catalyst) * Constants::kRuneVolatileManaMultiplier :
                    (enemy && enemy->hp <= Constants::kProjectileDamage ? 0 : traits.reserve * 10);
    const bool running = state.match.mode_type == MatchModeType::CastleCharge && b.role == Role::Runner;
    if (running && !trapped && state.match.time_remaining > 20 &&
        (b.goal.task == Task::Attune || delivering || b.goal.task == Task::Collect) &&
        (!enemy || enemy->hp > Constants::kProjectileDamage)) {
        // A ranged exchange costs roughly another altar. Preserve a full
        // cycle on the way home too. Free knockback and staff shots have
        // already been considered, so we can still contest while saving.
        if (!enemy || distance > 2 * size) reserve = std::max(reserve, 18.f);
    }
    if (running && !trapped && b.goal.task == Task::Attune && (!enemy || enemy->hp > Constants::kProjectileDamage)) {
        const auto read = ReadAltar(game, p, b.goal.target);
        if (read.pickup_lead > 0 || !read.rivals || read.empty <= 1) {
            reserve = std::max(reserve, std::min(read.cost + Constants::kRuneManaCostCatalyst, 18.f));
        }
    }
    // A blocked exit is worth spending the last bolt. Two bolts plus
    // natural melting can cut a forty-second wait to thirteen seconds.
    if (trapped) reserve = 0;
    if (p.mana < reserve) return;
    const bool continuing = b.combo.next != RuneType::None && now < b.combo.expires &&
                            game.IsCellOccupiedByRune(b.combo.anchor);
    if (continuing && GetPlayerRuneCooldownRemaining(p, b.combo.next) > 0) return;
    if (!continuing) b.combo = {};

    // Compare useful healing and expected combat impact in HP-equivalent units.
    SpellChoice best = PlanHealing(game, b, p, input, reserve);
    if ((!delivering || now < b.avoid_until) && (!enemy || distance > 4 * size))
        ConsiderBreach(game, b, p, reserve, best);
    const bool attack = target_available && !(break_vase && !trapped && !p.weapon_slots[0].empty()) &&
                        !(delivering && distance > 4 * size);
    const auto consider = [&](const Player* rival, Vector2 point, Vector2 motion,
                              const MapObjectInstance* object = nullptr) {
        if (rival) ConsiderExplosion(game, b, p, *rival, reserve, best);
        // Predict through setup, activation and flight. Evaluate both completing an existing
        // pattern (including a teammate's) and constructing one from two empty cells.
        const bool can_slow = rival && std::none_of(rival->status_effects.begin(), rival->status_effects.end(),
            [](const auto& status) { return status.type == StatusEffectType::Frozen && status.remaining_seconds > 0; });
        const float error = !rival ? 0 : b.skill == Skill::Easy ? 21 : b.skill == Skill::Normal ? 9 : 3;
        std::uniform_real_distribution<float> jitter(-error, error);
        const Vector2 aim = Vector2Add(point, {jitter(b.random), jitter(b.random)});
        for (const auto& recipe : recipes_) {
            const bool wave = recipe.name == "ice_wave";
            const bool spray = recipe.name == "hot_earth_spray";
            const bool wall = recipe.name == "ice_wall";
            if ((trapped || (!wave && !spray && !wall)) && recipe.name != "fire_bolt") continue;
            if (wall && (object || (b.goal.task != Task::Recover && !delivering))) continue;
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
                const auto predicted = Vector2Add(aim, Vector2Scale(motion, (delay + activation + travel) * traits.prediction));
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
                    // Casting at a player pinned in ice can put the aim point
                    // inside the wall. A shard would heal that wall indefinitely.
                    if (miss > tolerance || !ClearShot(origin, predicted, 4, !rival)) return;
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
                        const float lateral = std::abs(direction.x * motion.y - direction.y * motion.x);
                        const float dwell = object ? 1.0f : std::min(0.65f, size / std::max(1.0f, lateral));
                        const float shots = 1 + std::min(dwell, float(Constants::kSprayDuration)) /
                                                  float(Constants::kSprayShotInterval);
                        damage = shots * Constants::kHotEarthShotDamage;
                        if (!object) control = traits.control * (b.goal.task == Task::Defend ? 14 : 6);
                    }
                    const float hp = rival ? float(rival->hp) : trapped ? trapped->hp : object->hp;
                    const float finish = damage >= hp ? 18.0f : 0.0f;
                    const float accuracy = std::clamp(1 - miss / (wave ? 50 + along * 0.3f : 28), 0.2f, 1.0f);
                    value = (std::min(damage, hp) + finish + control) * accuracy;
                    if (wave) value *= 0.85f + 0.4f * traits.water;
                    if (rival) value *= 0.8f + 0.4f * traits.aggression;
                }
                // Long setups and flights give moving targets more time to change course.
                const float wait = delay + activation + (wall ? Constants::kIceWallMaterializeSeconds : travel);
                float score = value - ManaPenalty(p, traits, cost) -
                              wait * (rival ? 6 - 3 * traits.combo : 1);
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
            const auto predicted = Vector2Add(aim, Vector2Scale(motion, lead * traits.prediction));
            const auto cell = game.WorldToCell(predicted);
            for (int back = trapped ? 0 : 1; back <= 4; ++back) evaluate({cell.x - back * off.x, cell.y - back * off.y}, true);
        }
    };
    if (attack) consider(enemy, target, velocity, break_vase ? loot : nullptr);
    // Opponents can shelter on a narrow bank, surrounded by water
    // and expensive hostile influence. Try another visible target
    // before waiting for a shot we cannot afford.
    const bool waiting = p.mana >= reserve + 2 * Constants::kRuneManaCostWater && Vector2LengthSqr(p.vel) < 10 * 10;
    if (attack && enemy && b.goal.task == Task::Hunt && state.match.mode_type != MatchModeType::CastleCharge &&
        best.first == RuneType::None && (continuing || waiting)) {
        const float sight = b.SightTiles() * size;
        for (const auto& other : state.players) {
            if (other.team == p.team || other.id == enemy->id || !other.alive ||
                other.NotVisibleTo(p.team) || Vector2Distance(p.pos, other.pos) > sight) continue;
            consider(&other, Vector2Add(other.pos, {0, Constants::kPlayerHitboxOffsetY}), other.vel);
        }
        if (game.headless_ && best.first != RuneType::None) ++b.metrics.tactics["alternate"];
    }
    // A stationary opponent can stand right on a vase. The vase stops
    // projectiles. When no direct attack works, break that cover first.
    if (attack && enemy && best.first == RuneType::None && Vector2LengthSqr(velocity) < 12 * 12) {
        const auto cell = map.WorldToCell(target);
        for (int id : breakable_ids_) {
            const auto* cover = game.FindMapObjectById(id);
            if (!cover || !(cover->cell == cell) || !cover->alive || cover->hp <= 0 ||
                !cover->walkable || !cover->stops_projectiles || cover->state != MapObjectState::Active) continue;
            const bool iced = std::any_of(state.ice_walls.begin(), state.ice_walls.end(), [&](const auto& wall) {
                return wall.alive && wall.state != IceWallState::Dying && wall.cell == cell;
            });
            if (!iced) consider(nullptr, map.CellCenterWorld(cell), {}, cover);
            break;
        }
    }
    if (best.first != RuneType::None) {
        if (game.headless_ && trapped && best.first == RuneType::Fire) {
            const char* tactic = b.goal.task == Task::ClearIce ? "route_ice" : distance > 2 * size ? "ally_ice" : "break_ice";
            ++b.metrics.tactics[tactic];
        }
        Cast(b, input, best.first, map.CellCenterWorld(best.cell));
        b.combo = best.followup;
        b.next_cast = now + 0.12f;
        return;
    }
    b.combo = {};
    if (!enemy || delivering || !game.IsRuneAvailableToPlayer(p, RuneType::Earth)) return;
    // Repeated traps can spend mana faster than it regenerates. Keep
    // enough for two ranged casts, including one after the target dodges.
    const float volley = game.IsRuneAvailableToPlayer(p, RuneType::Fire) ? 2 * Constants::kRuneManaCostFire :
                         game.IsRuneAvailableToPlayer(p, RuneType::Water) ? 2 * Constants::kRuneManaCostWater : 0;
    // A pressure trap should cover the enemy's path when it springs.
    // Melee-only builds still need to cover the immediate approach.
    const auto trap = volley > 0 ? Vector2Add(target, Vector2ClampValue(Vector2Scale(velocity, .55f), 0, 2 * size))
                                 : target;
    const auto cell = game.WorldToCell(trap);
    if (!CanPlace(game, p, RuneType::Earth, cell) || IsAltarCell(cell) ||
        WouldTrigger(state, cell, RuneType::Earth)) return;
    const float cost = game.GetRunePlacementManaCost(p, RuneType::Earth, cell);
    if (cost + (reserve + 2 * volley) <= p.mana)
        Cast(b, input, RuneType::Earth, map.CellCenterWorld(cell));
}

}  // namespace ai
