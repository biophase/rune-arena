#include "ai/bot_director.h"

#include <cmath>
#include <raymath.h>

#include "collision/collision_world.h"
#include "core/game_app.h"
#include "gameplay/rune_rules.h"
#include "gameplay/weapon_mastery.h"

namespace ai {

bool BotDirector::ClearShot(Vector2 from, Vector2 to, float padding, bool target_is_obstacle) const {
    const auto delta = Vector2Subtract(to, from);
    for (auto box : projectile_blocks_) {
        if (target_is_obstacle && CheckCollisionPointRec(to, box)) continue;
        box.x -= padding;
        box.y -= padding;
        box.width += padding * 2;
        box.height += padding * 2;
        if (std::min(from.x, to.x) > box.x + box.width || std::max(from.x, to.x) < box.x ||
            std::min(from.y, to.y) > box.y + box.height || std::max(from.y, to.y) < box.y) continue;
        if (CollisionWorld::SegmentAabb(from, delta, box)) return false;
    }
    return true;
}

bool BotDirector::UseWeapon(const GameApp& game, Brain& b, const Player& p, const Player* enemy,
                            ClientInputMessage& input) {
    if (!p.weapon_mastery && p.weapon_slots[0] != "tide_hook_item") return false;
    const auto& state = game.state_;
    const float now = state.match.elapsed_seconds, tile = float(state.map.cell_size);
    const auto special = ReadyWeaponMastery(p, game.equipment_registry_, state);
    const bool holding = p.mastery_charge_seconds > 0;
    const bool delivering = b.goal.task == Task::Deliver;
    const bool banking = delivering && Vector2Distance(p.pos, b.goal.point) <
        game.GetPlayerRuneCastRangeWorld(p) + tile * Constants::kCastleInteractionRangeTiles;
    const float distance = enemy ? Vector2Distance(p.pos, enemy->pos) : 1e6f;
    const bool threatened = enemy && distance < tile * (5.5f + b.traits.mastery * 4);
    const bool fleeing = b.goal.task == Task::Escape || b.goal.task == Task::Recover;
    const bool rushing = special == MasteryAction::SwordDash && (fleeing || delivering);
    const auto chain_aim = [&] {
        const auto start = GrappleAttachmentPoint(p.pos);
        const auto aim = Vector2Add(GrappleAttachmentPoint(enemy->pos), Vector2Scale(enemy->vel,
            distance / Constants::kGrapplingHookFireSpeed * b.traits.prediction));
        const auto delta = Vector2Subtract(aim, start);
        if (Vector2Length(delta) > game.GetPlayerGrapplingRangeWorld(p) + 5 || !ClearShot(start, aim)) return false;
        // A friendly in the line of fire would also latch.
        for (const auto& ally : state.players) {
            if (ally.team != p.team || ally.id == p.id || !ally.alive) continue;
            if (CollisionWorld::SweptCircleVsAabb(start, aim, Constants::kTideHookContactRadius + 2,
                                                  game.GetPlayerCollisionRect(ally))) return false;
        }
        b.aim = aim;
        return true;
    };
    if (!holding) {
        const bool finishing = special != MasteryAction::None && enemy && distance <= 43 &&
                               enemy->hp <= game.GetPrimaryAttack(p)->damage;
        const bool approach = threatened && distance > (special == MasteryAction::HeavyStrike ? 75 : 45);
        const bool can_wait = b.goal.task != Task::Attune && !banking &&
            (b.combo.next == RuneType::None || b.combo.expires <= now);
        if (special != MasteryAction::None && can_wait && !finishing && now >= b.next_charge &&
            (approach || rushing || b.goal.task == Task::Search ||
             (threatened && special == MasteryAction::HeavyStrike && p.hp > 45))) {
            b.charge_started = now;
            input.primary_pressed = input.primary_held = true;
            return true;
        }
        if (enemy && !delivering && !fleeing && p.weapon_slots[0] == "tide_hook_item" && p.hp > p.MaxHp() * b.traits.retreat &&
            p.grappling_cooldown_remaining <= 0 && distance > 2.4f * tile && !game.HasActiveGrapple(p.id) &&
            p.melee_active_remaining <= 0 && !game.IsOutsideArena(enemy->pos) && chain_aim()) {
            input.grappling_pressed = true;
            return true;
        }
        return false;
    }

    const float elapsed = now - b.charge_started;
    const bool cancel = special == MasteryAction::None || banking || b.goal.task == Task::Attune ||
        (!threatened && !rushing && b.goal.task != Task::Search && elapsed > .7f) || elapsed > 3.8f;
    if (cancel) {
        input.cancel_primary = true;
        b.next_charge = now + .8f;
        return true;
    }
    if (!p.MasteryCharged()) {
        // A tap on release can still finish a nearly dead target immediately.
        input.primary_held = !(enemy && distance < 40 && enemy->hp <= game.GetPrimaryAttack(p)->damage);
        return true;
    }
    input.primary_held = true;
    if (special == MasteryAction::ReelIn) {
        if (enemy && !delivering && !fleeing && chain_aim()) input.primary_held = false;
    } else if (special == MasteryAction::SwordDash) {
        const float span = Constants::kSwordDashTiles * tile;
        const bool strike = enemy && distance < span + 38 && !delivering && !fleeing;
        if (strike || rushing) {
            const auto target = strike ? Vector2Add(enemy->pos, Vector2Scale(enemy->vel,
                b.traits.prediction * std::min(Constants::kSwordDashSeconds, distance / 350))) :
                b.waypoint < b.path.size() ? b.path[b.waypoint] : b.goal.point;
            Player sweep;
            sweep.pos = p.pos;
            sweep.aim_dir = Vector2Normalize(Vector2Subtract(target, p.pos));
            const float clear = game.SwordDashClearance(sweep, span + 38);
            const auto end = Vector2Add(p.pos, Vector2Scale(sweep.aim_dir, std::min(span, clear)));
            if ((strike ? clear + 10 >= distance : clear >= 2 * tile) &&
                (!game.IsOutsideArena(end) || (rushing && Vector2Distance(end, b.goal.point) <
                                                        Vector2Distance(p.pos, b.goal.point)))) {
                b.aim = target;
                input.primary_held = false;
            }
        }
    } else if (enemy) {
        const auto* attack = game.GetPrimaryAttack(p);
        const float reach = special == MasteryAction::HeavyStrike ? 124.f : attack->range * mastery::kWideScale + 12;
        const auto aim = Vector2Add(GrappleAttachmentPoint(enemy->pos),
                                    Vector2Scale(enemy->vel, attack->hit_start_seconds * b.traits.prediction));
        if (distance <= reach + 15 && Vector2Distance(aim, p.pos) <= reach + 20) {
            b.aim = aim;
            input.primary_held = false;
        }
    }
    return true;
}

bool BotDirector::UseStaff(const GameApp& game, Brain& b, const Player& p, const Player* enemy,
                           ClientInputMessage& input) {
    if (p.melee_cooldown_remaining > 0 || p.melee_active_remaining > 0 || p.mana < StaffOrb::kManaCost) return false;
    const auto* attack = game.GetPrimaryAttack(p);
    const auto* shape = attack ? game.hit_shape_library_.FindById(attack->hit_shape_id) : nullptr;
    if (!shape) return false;
    const auto& state = game.state_;
    const auto& map = state.map;
    const float tile = float(map.cell_size), now = state.match.elapsed_seconds;
    const float reserve = b.goal.task == Task::Deliver ? Constants::kRuneManaCostCatalyst : 0;
    const auto pivot = Vector2Add(game.GetPlayerMeleeRotationOrigin(p),
                                  Vector2Scale(p.vel, attack->hit_start_seconds * .8f));
    const auto in_swing = [&](Vector2 dir) {
        return game.SelectStaffRune(*shape, pivot, std::atan2(dir.y, dir.x));
    };
    float best = 0;
    Vector2 heading{};
    // The host chooses the first tile counterclockwise at the hit frame. Lead
    // both the caster during windup and the recipient during the orb flight.
    const auto consider = [&](const Player& target) {
        const auto center = GrappleAttachmentPoint(target.pos);
        const float distance = Vector2Distance(pivot, center);
        if (distance > StaffOrb::kRangeTiles * tile + 12) return;
        const float lead = attack->hit_start_seconds + distance / StaffOrb::kSpeed;
        const auto predicted = Vector2Add(center, Vector2Scale(target.vel, lead * b.traits.prediction));
        const auto delta = Vector2Subtract(predicted, pivot);
        if (Vector2Length(delta) > StaffOrb::kRangeTiles * tile + 12 || !ClearShot(pivot, predicted, StaffOrb::kRadius)) return;
        const auto* rune = in_swing(delta);
        if (!rune || p.mana < reserve + StaffOrb::ManaCost(rune->rune_type)) return;
        float value = 0;
        if (target.team != p.team) {
            if (rune->rune_type == RuneType::Fire) value = 12 + (target.hp <= StaffOrb::kFireDamage ? 12 : 0);
            if (rune->rune_type == RuneType::Water) value = 7 + std::min(target.mana, float(StaffOrb::kManaDrain));
            if (value && GetPlayerRuneChargeCount(target, RuneType::Catalyst)) value += 6;
        } else {
            if (rune->rune_type == RuneType::Earth)
                value = std::min(target.MaxHp() - target.hp, StaffOrb::kHeal) * (1 + b.traits.control);
            if (rune->rune_type == RuneType::Water && target.mana < .6f * target.max_mana)
                value = std::min(target.max_mana - target.mana, float(StaffOrb::kManaRestore)) * (1 + b.traits.control);
        }
        if (value > best) {
            best = value;
            heading = delta;
        }
    };
    if (enemy) consider(*enemy);
    for (const auto& ally : state.players) {
        if (ally.id != p.id && ally.alive && ally.team == p.team &&
            (ally.hp < ally.MaxHp() || ally.mana < .6f * ally.max_mana)) consider(ally);
    }
    const auto route = Vector2Subtract(b.goal.point, p.pos);
    const bool fleeing = b.goal.task == Task::Escape || b.goal.task == Task::Recover;
    const bool shortcut = fleeing || b.goal.task == Task::Deliver || b.goal.task == Task::Collect ||
                          (b.goal.task == Task::Upgrade && p.mana > 20);
    const auto safe_blink = [&](Vector2 dir) {
        const auto landing = Vector2Add(pivot, Vector2Scale(Vector2Normalize(dir), tile * StaffOrb::kArcaneRangeTiles));
        if (game.IsOutsideArena(landing) || !map.IsInside(map.WorldToCell(landing)) ||
            map.GetTile(map.WorldToCell(landing)) == TileType::Water || !nav_.Clear(landing, landing) ||
            !nav_.Reachable(landing, b.goal.point, tile * 2) ||
            nav_.Danger(landing, p.team) > 1 || !ClearShot(pivot, landing, StaffOrb::kRadius)) return false;
        // A player can make the orb pop early. Don't consult hidden positions.
        for (const auto& other : state.players) {
            if (!other.alive || other.id == p.id || other.NotVisibleTo(p.team)) continue;
            if (other.team != p.team && Vector2Distance(landing, other.pos) < 2 * tile) return false;
            if (CollisionWorld::SweptCircleVsAabb(pivot, landing, StaffOrb::kRadius + 2,
                                                  game.GetPlayerCollisionRect(other))) return false;
        }
        return true;
    };
    bool plant_blink = false;
    if (shortcut && best < 7 && Vector2Length(route) > 5 * tile &&
        p.mana >= StaffOrb::kArcaneManaCost + reserve && safe_blink(route)) {
        const auto* rune = in_swing(route);
        if (rune && rune->rune_type == RuneType::Arcane) {
            best = 7;
            heading = route;
        } else if (!rune && (fleeing || b.goal.task == Task::Deliver || !nav_.Clear(p.pos, b.goal.point))) {
            plant_blink = true;
        }
    }
    if (best > 0) {
        b.aim = Vector2Add(p.pos, heading);
        input.primary_pressed = true;
        return true;
    }
    if (now < b.wait_anchor_until) return true;
    if (now < b.next_anchor || b.goal.task == Task::Attune ||
        (b.combo.next != RuneType::None && now < b.combo.expires)) return false;
    // Leave the anchor in reach after activation. Never consume a slot rune
    // or accidentally form a different spell for an inexpensive orb.
    const auto anchor = [&](RuneType type, Vector2 toward) {
        if (!game.IsRuneAvailableToPlayer(p, type) ||
            p.mana < reserve + GetRuneManaCost(type) + StaffOrb::ManaCost(type) + 10 * (1 - b.traits.channel))
            return false;
        const auto origin = Vector2Add(pivot, Vector2Scale(p.vel, GetRuneActivationSeconds(type)));
        const auto cell = map.WorldToCell(Vector2Add(origin, Vector2Scale(Vector2Normalize(toward), .85f * tile)));
        if (IsAltarCell(cell) || !CanPlace(game, p, type, cell) || WouldTrigger(state, cell, type) ||
            game.IsVolatileCastCellForPlayer(p, cell)) return false;
        b.aim = map.CellCenterWorld(cell);
        input.primary_pressed = true;
        input.request_rune_type = int(type);
        b.wait_anchor_until = now + GetRuneActivationSeconds(type) + .1f;
        b.next_anchor = now + 6.f - 3 * b.traits.channel;
        ++b.metrics.tactics["staff_anchor"];
        return true;
    };
    if (plant_blink && anchor(RuneType::Arcane, route)) return true;
    if (b.goal.task == Task::Deliver) return false;
    if (!enemy || Vector2Distance(p.pos, enemy->pos) > 4 * tile) {
        for (const auto& ally : state.players) {
            if (!ally.alive || ally.team != p.team || ally.id == p.id || ally.hp > .65f * ally.MaxHp()) continue;
            const auto toward = Vector2Subtract(ally.pos, pivot);
            if (Vector2Length(toward) < 6 * tile && !in_swing(toward) && ClearShot(pivot, ally.pos) &&
                anchor(RuneType::Earth, toward)) return true;
        }
    }
    if (!enemy) return false;
    const auto toward = Vector2Subtract(enemy->pos, pivot);
    const float distance = Vector2Length(toward);
    if (distance < 1.8f * tile || distance > tile * StaffOrb::kRangeTiles ||
        in_swing(toward) || !ClearShot(pivot, enemy->pos)) return false;
    return anchor(RuneType::Fire, toward) || anchor(RuneType::Water, toward);
}
}  // namespace ai
