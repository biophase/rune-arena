#include "ai/bot_director.h"

#include <algorithm>
#include <cmath>
#include <raymath.h>

#include "ai/behavior_tree.h"
#include "core/game_app.h"
#include "gameplay/rune_rules.h"

namespace ai {
namespace {

int Charges(const Player& p) { return GetPlayerRuneChargeCount(p, RuneType::Catalyst); }

Vector2 FeetTarget(Vector2 center) {
    return {center.x, center.y - Constants::kPlayerHitboxOffsetY};
}

int LoadoutSize(const Player& p) {
    return int(std::count_if(p.rune_slots.begin(), p.rune_slots.end(), [](RuneType type) {
        return type != RuneType::None && type != RuneType::Catalyst;
    }));
}

}  // namespace

void BotDirector::AssignRoles(const GameApp& game) {
    const auto& state = game.state_;
    for (int team : {Constants::kTeamRed, Constants::kTeamBlue}) {
        // Re-auction roles as distances, resources, human carriers and deaths change.
        const auto* home = game.FindCastleByTeam(team);
        const bool castle = state.match.mode_type == MatchModeType::CastleCharge;
        const bool want_charge = !game.altars_.empty() && home &&
            (castle || (home->level < 3 && !game.IsOutsideArena(game.CellToWorldCenter(home->cell))));
        int runner = -1, guard = -1;
        float best = -1e6f;
        for (const auto& p : state.players) {
            if (p.team != team || !p.alive) continue;
            const bool human = p.id < kBotIdBase;
            if (human && !Charges(p)) continue;
            float score = Charges(p) * 500.0f;
            if (!human) {
                const auto& b = bots_.at(p.id - kBotIdBase);
                float distance = 1e5f;
                for (const auto& altar : game.altars_) {
                    if (altar.required_slot_count <= 0) continue;
                    distance = std::min(distance, Vector2Distance(p.pos, game.CellToWorldCenter(altar.output_cell)));
                }
                score += b.traits.objective * 60 + p.mana + p.hp * 0.3f - distance * 0.09f;
                if (b.role == Role::Runner) score += 22;
            }
            if (score > best) {
                runner = p.id;
                best = score;
            }
        }
        best = -1e6f;
        for (const auto& b : bots_) {
            if (b.id == runner) continue;
            const auto* p = game.FindPlayerById(b.id);
            if (!p || p->team != team || !p->alive || Charges(*p)) continue;
            const float score = 75 * b.traits.control + p->mana + p->hp * 0.25f + (b.role == Role::Guard ? 20 : 0);
            if (score > best) {
                guard = b.id;
                best = score;
            }
        }
        bool supporting = false;
        for (auto& b : bots_) {
            const auto* p = game.FindPlayerById(b.id);
            if (!p || p->team != team || !p->alive) continue;
            Role next = Role::Hunter;
            if (Charges(*p) || (want_charge && b.id == runner)) next = Role::Runner;
            else if (want_charge && castle && b.id == guard) next = Role::Guard;
            else if (!supporting && want_charge && castle && b.traits.control > b.traits.aggression) {
                supporting = true;
                next = Role::Support;
            }
            if (b.role != next && tick_ > 1) ++b.metrics.role_changes;
            b.role = next;
        }
    }
}

void BotDirector::Decide(const GameApp& game, Brain& b, const Player& p, const Player* enemy,
                         ClientInputMessage& input) {
    using namespace bt;
    const auto& state = game.state_;
    const auto& match = state.match;
    const float tile = float(state.map.cell_size);
    const auto* home = game.GetAlliedCastleForPlayer(p);
    const auto center = match.arena_center_world;
    const auto base = home ? game.CellToWorldCenter(home->cell) : center;
    const bool castle = match.mode_type == MatchModeType::CastleCharge;

    // Movement and hands run independently. A retreating bot can still fight or heal.
    const auto move_to = [&](Order order) {
        b.goal = order;
        return Vector2DistanceSqr(p.pos, order.point) < 14 * 14 ? Status::Success : Status::Running;
    };
    const auto escape = [&] {
        if (!match.zone_enabled || match.arena_radius_world - Vector2Distance(center, p.pos) >= tile) {
            return Status::Failure;
        }
        return move_to({Task::Escape, center});
    };
    const auto deliver = [&] {
        if (!home || game.IsOutsideArena(base) || !Charges(p)) return Status::Failure;
        // A safe second pickup can save a long round trip, but costs speed and cast range.
        if (castle && !enemy && Charges(p) == 1 && p.hp > 65 && match.time_remaining > 40 &&
            Vector2Distance(p.pos, base) > 22 * tile) {
            for (const auto& altar : game.altars_) {
                const auto point = FeetTarget(game.CellToWorldCenter(altar.output_cell));
                if (altar.required_slot_count <= 0 || Vector2Distance(p.pos, point) > 2 * tile) continue;
                const float mana = game.IsRuneAvailableToPlayer(p, RuneType::Water) ?
                    Constants::kRuneManaCostWater : Constants::kRuneManaCostFire;
                if (b.extra_charge_altar != altar.output_object_id &&
                    p.mana >= mana * altar.required_slot_count + 2 * Constants::kRuneManaCostCatalyst + 2) {
                    b.extra_charge_altar = altar.output_object_id;
                    b.extra_charge_until = match.elapsed_seconds + 6.0f;
                }
                if (b.extra_charge_altar == altar.output_object_id && match.elapsed_seconds < b.extra_charge_until) {
                    return move_to({Task::Attune, point, altar.output_object_id});
                }
            }
        }
        b.extra_charge_altar = -1;
        return move_to({Task::Deliver, base, home->id});
    };
    const auto heal = [&] {
        const auto order = SeekHealing(game, b, p, enemy);
        return order.task == Task::Heal ? move_to(order) : Status::Failure;
    };
    const auto recover = [&] {
        if (!enemy || p.hp > Constants::kMaxHp * b.traits.retreat || enemy->hp <= p.hp ||
            Vector2Distance(p.pos, enemy->pos) >= 3.2f * tile || !p.weapon_slots[0].empty()) {
            return Status::Failure;
        }
        if (b.goal.task == Task::Recover && match.elapsed_seconds < b.steer_until && b.steer_target == enemy->id &&
            Vector2Distance(p.pos, b.steer_point) > tile && !game.IsOutsideArena(b.steer_point)) {
            return move_to({Task::Recover, b.steer_point});
        }
        // Sample escape routes instead of retreating into an impassable shoreline.
        const auto away = Vector2Normalize(Vector2Subtract(p.pos, enemy->pos));
        float best = -1e6f;
        Vector2 retreat{};
        for (float angle : {0.0f, 0.7f, -0.7f, 1.35f, -1.35f}) {
            const auto point = Vector2Add(p.pos, Vector2Scale(Vector2Rotate(away, angle), 3 * tile));
            if (game.IsOutsideArena(point) || !nav_.Clear(p.pos, point)) continue;
            const float score = Vector2Distance(enemy->pos, point) - 0.2f * Vector2Distance(point, base) -
                                nav_.Danger(point, p.team) * 12;
            if (score > best) {
                best = score;
                retreat = point;
            }
        }
        if (best == -1e6f) return Status::Failure;
        b.steer_point = retreat;
        b.steer_until = match.elapsed_seconds + 0.9f;
        b.steer_target = enemy->id;
        return move_to({Task::Recover, retreat});
    };
    const auto area_spell = [&] {
        if (castle || !Charges(p) || !AreaCast(game, b, p, enemy, input)) return Status::Failure;
        return move_to({Task::Setup, game.CellToWorldCenter(b.area.center)});
    };
    // Give fire specialists a short window to find a fight while carrying
    // a Catalyst. If no target appears, take the charge home for upgrades.
    const auto seek_cast = [&] {
        if (castle || !Charges(p) || enemy || b.traits.combo < 0.88f || p.hp < 60 ||
            !game.IsRuneAvailableToPlayer(p, RuneType::Fire)) return Status::Failure;
        const float mana = game.IsRuneAvailableToPlayer(p, RuneType::Earth) ?
            GetRuneManaCost(RuneType::Earth) + GetRuneManaCost(RuneType::Fire) + GetRuneManaCost(RuneType::Catalyst) :
            4 * GetRuneManaCost(RuneType::Fire) + GetRuneManaCost(RuneType::Catalyst);
        if (p.mana + p.mana_regen_per_second * 6 < mana) return Status::Failure;
        if (b.seek_cast_until == 0) b.seek_cast_until = match.elapsed_seconds + 14;
        if (match.elapsed_seconds >= b.seek_cast_until) return Status::Failure;
        const auto* away = game.FindCastleByTeam(1 - p.team);
        auto point = away ? game.CellToWorldCenter(away->cell) : center;
        if (game.IsOutsideArena(point)) point = center;
        return move_to({Task::Patrol, point});
    };
    if (!Charges(p)) {
        b.area = {};
        b.seek_cast_until = 0;
    }
    Selector(escape, area_spell, seek_cast, deliver, heal, recover, [&] { return move_to(ChooseGoal(game, b, p, enemy)); });

    if (!input.primary_pressed) b.aim = enemy ? enemy->pos : b.goal.point;
    for (size_t i = 0; i < p.item_slots.size(); ++i) {
        if (p.item_slot_counts[i] <= 0 || p.item_slot_cooldown_remaining[i] > 0) continue;
        if ((p.item_slots[i] == "health_small" && p.hp < Constants::kMaxHp * 0.7f &&
             (b.goal.task != Task::Heal || p.hp <= Constants::kMaxHp * b.traits.retreat)) ||
            (p.item_slots[i] == "mana_small" && p.mana < p.max_mana * 0.45f)) {
            input.request_item_id = p.item_slots[i];
            break;
        }
    }
    Selector([&] { return b.goal.task == Task::Setup ? Status::Running : Status::Failure; }, [&] {
        return Check(ControlCast(game, b, p, enemy, input));
    }, [&] {
        return Sequence([&] { return Check(b.goal.task == Task::Deliver || b.goal.task == Task::Attune ||
                                         b.goal.task == Task::Defend); },
                        [&] { return Check(ObjectiveCast(game, b, p, input)); });
    }, [&] {
        PlanCombat(game, b, p, enemy, input);
        return b.combo.next != RuneType::None ? Status::Running : Check(input.primary_pressed);
    });
}

Order BotDirector::ChooseGoal(const GameApp& game, Brain& b, const Player& p, const Player* enemy) {
    const auto& state = game.state_;
    const auto& traits = b.traits;
    const auto* home = game.GetAlliedCastleForPlayer(p);
    const auto* away = game.FindCastleByTeam(1 - p.team);
    const auto center = state.match.arena_center_world;
    const Vector2 base = home ? game.CellToWorldCenter(home->cell) : center;
    const float tile = float(state.map.cell_size);
    const float now = state.match.elapsed_seconds;
    const bool castle = state.match.mode_type == MatchModeType::CastleCharge;
    const bool runner = b.role == Role::Runner;
    const bool armed = !p.weapon_slots[0].empty();
    const bool low_hp = p.hp <= Constants::kMaxHp * traits.retreat;
    const float enemy_distance = enemy ? Vector2Distance(p.pos, enemy->pos) : 1e6f;

    const bool want_charge = castle || (home && home->level < 3 && !game.IsOutsideArena(base));
    const bool hunter = b.role == Role::Hunter;
    const Vector2 enemy_base = away ? game.CellToWorldCenter(away->cell) : center;
    const auto near_spawn = [&](Vector2 point) {
        return castle && away && Vector2Distance(point, enemy_base) < 7 * tile;
    };
    const bool leave_spawn = near_spawn(p.pos) || (enemy && !Charges(*enemy) && near_spawn(enemy->pos));
    const bool support = b.role == Role::Support;
    const bool multiple = castle && game.altars_.size() > 1;
    const bool can_split = multiple && std::any_of(state.players.begin(), state.players.end(),
        [&](const Player& other) { return other.id != p.id && other.team == p.team; });

    // Score feasible alternatives. A small bonus for the current goal prevents oscillation.
    Order best;
    const auto offer = [&](Task task, Vector2 point, int target, float score) {
        if (game.IsOutsideArena(point)) return;
        if (task != Task::Hunt && target >= 0 && target == b.avoid_object &&
            task == b.avoid_task && now < b.avoid_until) return;
        if (task == b.goal.task && target == b.goal.target) score += 7;
        score -= std::min(16.0f, nav_.Danger(point, p.team) * 2.0f);
        if (score > best.utility) best = {task, point, target, score};
    };
    if (home && LoadoutSize(p) < game.GetCastleLoadoutCapacity(home->level)) {
        const float tiles = Vector2Distance(p.pos, base) / tile;
        // A Catalyst can be deposited from outside the loadout radius.
        // On the return leg, prioritize unlocking cheaper altar casts.
        const bool returning = b.goal.task == Task::Deliver || b.goal.task == Task::Upgrade;
        const bool unlock_water = home->level >= 3 && !game.IsRuneAvailableToPlayer(p, RuneType::Water);
        const bool detour = castle && returning && unlock_water && state.match.time_remaining > 25 &&
                            tiles < Constants::kCastleInteractionRangeTiles + Constants::kRuneCastRangeTiles + 1;
        offer(Task::Upgrade, base, home->id, detour ? 127 : 118 - 1.6f * tiles);
    }
    for (int id : pickup_ids_) {
        const auto* item = game.FindMapObjectById(id);
        if (!item || !item->alive || !game.CanTargetPickup(p, *item)) continue;
        const auto position = FeetTarget(game.CellToWorldCenter(item->cell));
        const float distance = Vector2Distance(p.pos, position) / tile;
        if (item->prototype_id == "catalyst_charge_pickup") {
            // Don't abandon an altar for a pickup an opponent is about to take.
            if (enemy && Vector2Distance(enemy->pos, position) / tile + 2 < distance) continue;
            if (!runner && distance > 2) {
                bool covered = false;
                for (const auto& other : state.players) {
                    if (other.id == p.id || !other.alive || other.team != p.team || Charges(other)) continue;
                    if (Vector2Distance(other.pos, position) / tile + 1.5f < distance) covered = true;
                }
                if (covered) continue;
            }
            const bool can_use_in_combat = !castle && distance < 6 && p.mana >= 16 &&
                game.IsRuneAvailableToPlayer(p, RuneType::Fire) && traits.combo > 0.6f;
            if ((want_charge || can_use_in_combat) && nav_.Reachable(p.pos, position, 22)) {
                offer(Task::Collect, position, id, (castle ? 190 : 124) + (runner ? 16 : 0) - 1.5f * distance);
            }
            continue;
        }
        if (distance > 12 || (near_spawn(position) && distance > 2)) continue;
        float value = 0;
        if (item->prototype_id == "health_small") value = low_hp ? 165 : p.hp < 85 ? 106 : 55;
        if (item->prototype_id == "mana_small") value = p.mana < 16 ? 142 : 66;
        const bool weapon = !armed && (item->prototype_id == "sword_item" || item->prototype_id == "hammer_item");
        if (weapon) {
            // Prefer a nearby guaranteed weapon to another vase. Leave a claimed drop
            // to a closer teammate unless we can pick it up immediately.
            bool claimed = false;
            for (const auto& other : bots_) {
                if (other.id == b.id || other.goal.task != Task::Loot || other.goal.target != id) continue;
                const auto* ally = game.FindPlayerById(other.id);
                if (ally && ally->alive && ally->team == p.team && ally->weapon_slots[0].empty() &&
                    Vector2Distance(ally->pos, position) < distance * tile) claimed = true;
            }
            if (claimed && distance > 1) continue;
            value = 149;
        }
        if (!game.GetEquippedMobility(p) && item->prototype_id == "grappling_hook_item") value = 80;
        if (value > 0 && nav_.Reachable(p.pos, position, 22)) {
            offer(Task::Loot, position, id, value + traits.loot * (weapon ? 18 : 35) - distance * 6);
        }
    }
    if (!armed || p.mana < 16 || low_hp) {
        for (int id : breakable_ids_) {
            const auto* object = game.FindMapObjectById(id);
            if (!object || !object->alive || object->state != MapObjectState::Active || object->hp <= 0) continue;
            const auto position = FeetTarget(game.CellToWorldCenter(object->cell));
            const float distance = Vector2Distance(p.pos, position) / tile;
            if (near_spawn(position)) continue;
            const bool committed = b.goal.task == Task::Loot && id == b.goal.target;
            if (distance > (committed ? 13 : 10) || (!armed && p.mana < (committed ? 5 : 14)) ||
                !nav_.Reachable(p.pos, position, 42)) continue;
            const float value = (armed ? 50 : 74) + traits.loot * 46 - distance * 4 - (enemy ? 45 : 0)
                              + (committed && object->hp < 50 ? 22 : 0);
            offer(Task::Loot, position, id, value);
        }
    }

    // An escort stays between its carrier and the nearest threat. Allies without a charge
    // can work on a second altar or hold a flank without crowding the pickup.
    for (const auto& ally : state.players) {
        if (!ally.alive || ally.id == p.id || ally.team != p.team || !Charges(ally)) continue;
        if (!castle || hunter || (runner && game.altars_.size() > 1)) continue;
        if (!support && (!enemy || Vector2Distance(enemy->pos, ally.pos) > 9 * tile)) continue;
        const auto dir = Vector2Normalize(Vector2Subtract(enemy ? enemy->pos : center, ally.pos));
        offer(Task::Escort, Vector2Add(ally.pos, Vector2Scale(dir, 2 * tile)), ally.id,
              (support ? 123 : 109) + 22 * traits.control - 0.035f * Vector2Distance(p.pos, ally.pos));
    }
    for (const auto& altar : game.altars_) {
        if (!want_charge || altar.required_slot_count <= 0) continue;
        const auto point = FeetTarget(game.CellToWorldCenter(altar.output_cell));
        const float distance = Vector2Distance(p.pos, point) / tile;
        if (!nav_.Reachable(p.pos, point, 22)) continue;
        bool claimed = false;
        for (const auto& other : bots_) {
            if (other.id == b.id || other.goal.task != Task::Attune || other.goal.target != altar.output_object_id) continue;
            const auto* ally = game.FindPlayerById(other.id);
            if (ally && ally->alive && ally->team == p.team && (other.role == Role::Runner || other.id < b.id)) claimed = true;
        }
        // Enemy positions are public on the minimap. Send one free fighter to
        // contest an occupied altar, keeping actual combat limited to local sight.
        const bool contesting = b.goal.task == Task::Raid && b.goal.target == altar.output_object_id;
        if (castle && !runner && (leave_spawn || contesting) && !claimed &&
            distance > 3 && distance <= 15 && !near_spawn(point)) {
            bool occupied = false, covered = false;
            for (const auto& other : state.players) {
                if (!other.alive || other.id == p.id) continue;
                const float tiles = Vector2Distance(other.pos, point) / tile;
                if (other.team != p.team) {
                    if (tiles <= 3) occupied = true;
                } else if (tiles <= 3 || (other.id >= kBotIdBase && !Charges(other) &&
                           bots_.at(other.id - kBotIdBase).role != Role::Runner &&
                           (tiles < distance || (tiles == distance && other.id < b.id)))) {
                    covered = true;
                }
            }
            if (occupied && !covered) {
                offer(Task::Raid, point, altar.output_object_id, 132 - distance * 0.6f);
            }
        }
        // A teammate can hold the middle while we open a cheaper side altar.
        // Alone, favor the short route until an opponent controls the approach.
        float value = (castle ? 78.0f : 53.0f) + traits.objective * 33 + (runner ? 10 : 0)
                      - distance * 1.1f - (claimed && !runner ? 51 : 0);
        if (multiple) {
            if (can_split) value += (4 - altar.required_slot_count) * (2 + 5 * traits.objective);
            if (!runner && !claimed && !enemy && home && home->level == 1) value += 13;
            if (enemy && Vector2Distance(enemy->pos, point) < 3 * tile && distance > 5) value -= 14;
        }
        if (!hunter) offer(Task::Attune, point, altar.output_object_id, value);
        // Turn a successful raid into a steal rather than waiting at an empty altar.
        if (castle && hunter && distance < 4 && !claimed &&
            (!enemy || Vector2Distance(enemy->pos, point) > 4 * tile)) {
            offer(Task::Attune, point, altar.output_object_id, 121 - distance);
        }
        if (castle && !runner && !hunter) {
            const auto dir = Vector2Normalize(Vector2Subtract(away ? game.CellToWorldCenter(away->cell) : center, point));
            const Vector2 offset = support ? Vector2{-dir.y, dir.x} : dir;
            const auto flank = Vector2Add(point, Vector2Scale(offset, tile * (support ? 3.5f : 2.6f)));
            offer(Task::Defend, flank, altar.output_object_id,
                  69 + 21 * traits.control - distance + (claimed ? 12 : 0) - (multiple && !enemy ? 8 : 0));
        }
    }
    // The bot can still cast and swing while leaving a spawn fight.
    // Keep runners on their route and limit pursuit of empty-handed opponents.
    const auto pursue = [&](Vector2 point) {
        if (!castle) return true;
        if (near_spawn(point)) return false;
        if (runner) return Vector2Distance(point, base) < 6 * tile;
        for (const auto& altar : game.altars_) {
            if (altar.required_slot_count > 0 &&
                Vector2Distance(point, game.CellToWorldCenter(altar.output_cell)) < 6 * tile) return true;
        }
        return false;
    };
    const bool carrier = enemy && Charges(*enemy) > 0;
    if (enemy && (carrier || pursue(enemy->pos))) {
        const float intercept = castle && !runner ? 88.0f : 42.0f;
        const float score = (castle ? 56.0f : 97.0f) + traits.aggression * 38 - enemy_distance / tile * 1.4f +
                            (carrier ? intercept : 0) + (enemy->hp <= 30 ? 18 : 0) + (hunter ? 22 : 0) -
                            (runner && castle ? 20 : 0);
        auto toward = Vector2Normalize(Vector2Subtract(p.pos, enemy->pos));
        const float spacing = armed ? 23.0f : (2.5f + 2.0f * (1 - traits.aggression)) * tile;
        const bool keep_flank = !armed && b.goal.task == Task::Hunt && b.steer_target == enemy->id &&
            now < b.steer_until && Vector2Distance(p.pos, b.steer_point) > 18 &&
            Vector2Distance(enemy->pos, b.steer_point) > 1.5f * tile && !game.IsOutsideArena(b.steer_point);
        if (!armed && !keep_flank && enemy_distance < 1.4f * spacing) {
            // Strafe while waiting for mana, alternating sides over a longer engagement.
            const float sign = (int(now / 2.4f) + b.id) % 2 ? 1.0f : -1.0f;
            for (float angle : {sign * 0.65f, -sign * 0.65f}) {
                const auto flank = Vector2Rotate(toward, angle);
                const auto point = Vector2Add(enemy->pos, Vector2Scale(flank, spacing));
                if (!game.IsOutsideArena(point) && nav_.Clear(p.pos, point)) {
                    toward = flank;
                    b.steer_point = point;
                    b.steer_target = enemy->id;
                    b.steer_until = now + 0.82f;
                    break;
                }
            }
        }
        auto target = keep_flank ? b.steer_point : Vector2Add(enemy->pos, Vector2Scale(toward, spacing));
        if (game.IsOutsideArena(target) || !nav_.Reachable(p.pos, target, tile)) target = enemy->pos;
        if (nav_.Reachable(p.pos, target, tile)) offer(Task::Hunt, target, enemy->id, score);
    } else if (!enemy && b.focus >= 0 && b.seen_until > now && pursue(b.last_seen)) {
        offer(Task::Hunt, b.last_seen, b.focus, 66 + traits.aggression * 12);
    }

    // In a kill match, pressure the other team once the loadout is unlocked.
    // In Castle Charge, hunters raid the opponents' nearest altar to disrupt supply.
    const bool raid = castle && !runner && game.altars_.size() > 1 &&
                      (hunter || (b.role == Role::Guard && home && home->level >= 2 &&
                       (traits.aggression > 0.68f || (away && away->total_energy > home->total_energy + 180))));
    if (away && (hunter || raid || !want_charge)) {
        auto destination = castle ? center : enemy_base;
        if (castle) {
            float closest = 1e6f;
            for (const auto& altar : game.altars_) {
                if (altar.required_slot_count <= 0) continue;
                const auto point = FeetTarget(game.CellToWorldCenter(altar.output_cell));
                const float d = Vector2Distance(point, enemy_base);
                if (d < closest && nav_.Reachable(p.pos, point, 22)) {
                    closest = d;
                    destination = point;
                }
            }
        }
        if (game.IsOutsideArena(destination)) destination = center;
        if (raid) offer(Task::Raid, destination, away->id, 92 + traits.aggression * 17);
        else offer(Task::Patrol, destination, away->id, 60 + traits.aggression * 14);
    }
    if (best.task != Task::Idle) return best;
    if (!castle && away && !game.IsOutsideArena(game.CellToWorldCenter(away->cell))) {
        return {Task::Patrol, game.CellToWorldCenter(away->cell), away->id};
    }
    return {Task::Patrol, center};
}

}  // namespace ai
