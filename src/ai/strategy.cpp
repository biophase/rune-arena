#include "ai/bot_director.h"

#include <algorithm>
#include <cmath>
#include <raymath.h>

#include "ai/behavior_tree.h"
#include "core/game_app.h"
#include "gameplay/rune_rules.h"

namespace ai {
namespace {

// A wizard with only stat upgrades and mastery can still intercept a
// Catalyst. Keep such slots out of the list of affordable altar recipes.
constexpr float kNoAltarRune = 1e4f;

int Charges(const Player& p) { return GetPlayerRuneChargeCount(p, RuneType::Catalyst); }

// A downed team has no minimap dots either. A search needs a live
// opponent and ends as soon as the team can see someone.
bool AllOpponentsConcealed(const GameState& state, int team) {
    bool missing = false;
    for (const auto& other : state.players) {
        if (!other.alive || other.team == team) continue;
        if (!other.NotVisibleTo(team)) return false;
        missing = true;
    }
    return missing;
}

// Water orbs can keep someone slowed and below the cheapest rune cost
// indefinitely. The caster needs a damaging follow-up, and the defender
// can use a free melee swing even before mana has recovered.
bool StaffPin(const Player& caster, const Player& target) {
    return caster.weapon_slots[0] == "staff_item" && target.mana < Constants::kRuneManaCostWater &&
           std::any_of(target.status_effects.begin(), target.status_effects.end(), [](const auto& status) {
               return status.type == StatusEffectType::Frozen && status.IsActive();
           });
}

// Cost of a complete recipe on clear ground, including the Catalyst.
// Actual placement costs and existing anchors are checked in AreaCast.
float AttackRecipeCost(const Player& p, const Profile& traits) {
    const auto has = [&](RuneType type) {
        return std::find(p.rune_slots.begin(), p.rune_slots.end(), type) != p.rune_slots.end();
    };
    if (!has(RuneType::Fire)) return 0;
    if (has(RuneType::Earth)) return GetRuneManaCost(RuneType::Earth) +
        GetRuneManaCost(RuneType::Fire) + GetRuneManaCost(RuneType::Catalyst);
    if (traits.combo < .65f) return 0;
    return 4 * GetRuneManaCost(RuneType::Fire) + GetRuneManaCost(RuneType::Catalyst);
}

// A delivery still needs time to turn into a level and a return to the
// front. In a kill match, commit to the fight when either side is close.
bool TimeForUpgrades(const MatchState& match) {
    if (match.mode_type == MatchModeType::BestOfKills)
        return std::max(match.red_team_kills, match.blue_team_kills) + 1 < match.best_of_target_kills;
    return match.mode_type == MatchModeType::CastleCharge || match.time_remaining > 35;
}

Vector2 FeetTarget(Vector2 center) {
    return {center.x, center.y - Constants::kPlayerHitboxOffsetY};
}

}  // namespace

AltarRead BotDirector::ReadAltar(const GameApp& game, const Player& p, int output_id) const {
    AltarRead result;
    const auto& state = game.state_;
    const float tile = float(state.map.cell_size);
    const auto* home = game.GetAlliedCastleForPlayer(p);
    const auto* output = game.FindMapObjectById(output_id);
    if (!output) return result;
    const auto point = FeetTarget(game.CellToWorldCenter(output->cell));
    const float walk_speed = Constants::kPlayerMaxSpeed * std::max(.25f, game.GetPlayerMovementSpeedMultiplier(p));
    const float arrival = Vector2Distance(point, p.pos) / walk_speed;
    float cheapest = kNoAltarRune;
    for (auto rune : p.rune_slots) {
        if (game.IsCastleEquippableRune(rune)) cheapest = std::min(cheapest, GetRuneManaCost(rune));
    }
    for (const auto& altar : game.altars_) {
        if (altar.output_object_id != output_id) continue;
        for (int id : altar.slot_object_ids) {
            const auto* slot = game.FindMapObjectById(id);
            if (!slot || game.IsCellOccupiedByRune(slot->cell)) continue;
            ++result.empty;
            result.cost += cheapest * (game.IsVolatileCastCellForPlayer(p, slot->cell) ?
                                         Constants::kRuneVolatileManaMultiplier : 1.f);
        }
    }
    // Both teams can complete the same recipe. Only count assistance
    // from an ally in range already committed to this particular altar.
    float friendly = Vector2Distance(p.pos, point), rival = 1e6f, help = 0;
    for (const auto& other : state.players) {
        if (!other.alive || other.id == p.id || other.NotVisibleTo(p.team)) continue;
        const float d = Vector2Distance(other.pos, point);
        if (other.team != p.team) {
            rival = std::min(rival, d);
            if (d < 5 * tile) ++result.rivals;
            continue;
        }
        if (Charges(other)) continue;
        friendly = std::min(friendly, d);
        if (d < 5 * tile) ++result.allies;
        if (d < game.GetPlayerRuneCastRangeWorld(other) && other.id >= kBotIdBase &&
            other.id - kBotIdBase < int(bots_.size())) {
            const auto& goal = bots_[other.id - kBotIdBase].goal;
            if ((goal.task == Task::Attune || goal.task == Task::Defend) && goal.target == output_id)
                help += std::min(12.f, std::max(0.f, other.mana - Constants::kRuneManaCostCatalyst));
        }
    }
    result.pickup_lead = rival - friendly;
    const float stacks = std::min(Charges(p) + 1, Constants::kCatalystChargeMaxHeld);
    const float bank_range = Constants::kCastleInteractionRangeTiles + Constants::kRuneCastRangeTiles -
                             stacks * Constants::kCatalystChargeRangePenaltyTilesPerStack;
    const float carry_distance = home ? std::max(0.f, Vector2Distance(game.CellToWorldCenter(home->cell), point) -
        tile * bank_range) : 0.f;
    const float travel = carry_distance / (Constants::kPlayerMaxSpeed *
        (1 - stacks * Constants::kCatalystChargeMovementPenaltyPerStack));
    const float regen = p.ManaRegenPerSecond();
    const float budget = std::min(p.max_mana, p.mana + regen * std::max(arrival, result.empty * .65f));
    const float bank = std::max(0.f, Constants::kRuneManaCostCatalyst - regen * travel);
    result.shortfall = result.cost + bank - budget - help;
    // A kill scores half a charge immediately. Deposits trickle in over 30 s.
    result.scoring_time = state.match.time_remaining - arrival - travel - std::max(0.f, result.shortfall) /
                          std::max(.5f, regen);
    return result;
}

void BotDirector::AssignRoles(const GameApp& game) {
    const auto& state = game.state_;
    for (int team : {Constants::kTeamRed, Constants::kTeamBlue}) {
        // Re-auction roles as distances, resources, human carriers and deaths change.
        const auto* home = game.FindCastleByTeam(team);
        const bool castle = state.match.mode_type == MatchModeType::CastleCharge;
        const bool want_charge = !game.altars_.empty() && home &&
            (castle || (home->level < 3 && TimeForUpgrades(state.match) &&
                        !game.IsOutsideArena(game.CellToWorldCenter(home->cell))));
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
                if (!Charges(p) && std::none_of(p.rune_slots.begin(), p.rune_slots.end(),
                    [&](RuneType type) { return game.IsCastleEquippableRune(type); })) score -= 200;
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

Order BotDirector::DeliveryOrder(const GameApp& game, const Brain& b, const Player& p, const CastleState& home) const {
    const auto& walls = game.state_.ice_walls;
    const auto base = game.CellToWorldCenter(home.cell);
    const Order direct{Task::Deliver, base, home.id};
    if (walls.empty() || !game.IsRuneAvailableToPlayer(p, RuneType::Fire)) return direct;

    // We can deposit from cast range. Leave a margin for the grid-aligned
    // target inside the castle's influence circle.
    const float tile = float(game.state_.map.cell_size);
    const float reach = game.GetPlayerRuneCastRangeWorld(p) + (Constants::kCastleInteractionRangeTiles - .75f) * tile;
    if (nav_.Reachable(p.pos, base, reach)) return direct;
    if (b.goal.task == Task::ClearIce && b.revision == nav_.Revision() &&
        std::any_of(walls.begin(), walls.end(), [&](const auto& w) {
            return w.id == b.goal.target && w.alive && w.state != IceWallState::Dying;
        })) return b.goal;

    // Probe a route through ice, then stop on the last walkable tile and
    // target the segment that closes the crossing. Movement still uses
    // ordinary collision and will replan as soon as the wall opens.
    auto bank = p.pos;
    const auto route = nav_.Path(p.pos, base, p.team, b.traits.dodge, {}, 0, Navigation::Ice::PlanThrough);
    for (const auto point : route) {
        if (nav_.Clear(point, point)) {
            bank = point;
            continue;
        }
        const auto bounds = game.GetPlayerCollisionRect(point);
        for (const auto& wall : walls) {
            if (wall.alive && wall.state != IceWallState::Dying &&
                CheckCollisionRecs(bounds, {wall.cell.x * tile, wall.cell.y * tile, tile, tile}))
                return {Task::ClearIce, bank, wall.id};
        }
        break;
    }
    return direct;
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
    const bool upgrades = home && home->level < 3 && TimeForUpgrades(match) && !game.IsOutsideArena(base);

    // Movement and hands run independently. A retreating bot can still fight or heal.
    const auto move_to = [&](Order order) {
        b.goal = order;
        return Vector2DistanceSqr(p.pos, order.point) < 14 * 14 ? Status::Success : Status::Running;
    };
    const auto escape = [&] {
        // A smaller trigger than the refuge margin lets a bot resume
        // fighting once it reaches safety, even in the final circle.
        if (!match.zone_enabled) return Status::Failure;
        // Committing to the re-entry point prevents the ordinary escape
        // rule turning a wizard back at the edge on every decision.
        if (b.goal.task == Task::Flank && b.steer_until > match.elapsed_seconds &&
            b.revision == nav_.Revision() && !game.IsOutsideArena(b.goal.point) &&
            (game.IsOutsideArena(p.pos) || Vector2Distance(p.pos, b.goal.point) > 14)) return move_to(b.goal);
        const bool shrinking = match.arena_radius_world > match.min_arena_radius_tiles * tile + 1;
        const float trigger = shrinking ? tile : .35f * tile;
        const float depth = match.arena_radius_world - Vector2Distance(center, p.pos);
        if (depth >= trigger) {
            // Make room for a teammate entering the circle behind us.
            // A stationary caster can otherwise block a one-tile shore.
            if (depth > 1.65f * tile) return Status::Failure;
            const bool blocking = std::any_of(state.players.begin(), state.players.end(), [&](const auto& other) {
                if (other.id == p.id || !other.alive || other.team != p.team ||
                    Vector2DistanceSqr(p.pos, other.pos) > tile * tile) return false;
                const float behind = match.arena_radius_world - Vector2Distance(center, other.pos);
                return behind < trigger + .35f * tile && behind + 4 < depth;
            });
            if (!blocking) return Status::Failure;
        }
        if (b.goal.task == Task::Escape && b.revision == nav_.Revision() &&
            !game.IsOutsideArena(b.goal.point) && Vector2Distance(p.pos, b.goal.point) > tile)
            return move_to(b.goal);
        return move_to({Task::Escape, nav_.Refuge(state, p, match.arena_radius_world)});
    };
    const auto deliver = [&] {
        if (!home || game.IsOutsideArena(base) || !Charges(p) || (!castle && !upgrades)) return Status::Failure;
        // In a kill match, a fleeting chance to finish a wounded opponent
        // can be more valuable than the trip home for another skill point.
        if (!castle && !enemy && b.focus >= 0 && b.seen_hp <= Constants::kProjectileDamage &&
            p.hp > b.seen_hp && p.mana >= 2 * Constants::kRuneManaCostWater) {
            const auto follow = SearchGrass(game, b, p);
            if (follow.task == Task::Search) return move_to(follow);
        }
        // A safe second pickup can save a long round trip, but costs speed and cast range.
        if (castle && !enemy && Charges(p) == 1 && p.hp > 65 && match.time_remaining > 40 &&
            Vector2Distance(p.pos, base) > 22 * tile) {
            for (const auto& altar : game.altars_) {
                const auto point = FeetTarget(game.CellToWorldCenter(altar.output_cell));
                if (altar.required_slot_count <= 0 || Vector2Distance(p.pos, point) > 2 * tile) continue;
                const auto read = ReadAltar(game, p, altar.output_object_id);
                if (b.extra_charge_altar != altar.output_object_id &&
                    !read.rivals && p.mana >= read.cost + 2 * Constants::kRuneManaCostCatalyst + 2) {
                    b.extra_charge_altar = altar.output_object_id;
                    b.extra_charge_until = match.elapsed_seconds + 6.0f;
                }
                if (b.extra_charge_altar == altar.output_object_id && match.elapsed_seconds < b.extra_charge_until) {
                    return move_to({Task::Attune, point, altar.output_object_id});
                }
            }
        }
        b.extra_charge_altar = -1;
        return move_to(DeliveryOrder(game, b, p, *home));
    };
    const auto heal = [&] {
        const auto order = SeekHealing(game, b, p, enemy);
        return order.task == Task::Heal ? move_to(order) : Status::Failure;
    };
    const auto recover = [&] {
        if (p.hp > p.MaxHp() * std::max(.18f, b.traits.retreat)) return Status::Failure;
        // Backing up a few steps cannot regenerate HP. At an altar
        // that just invites the opponent to take the last slot each
        // time we return. Look for actual heals, loot or a side altar.
        if (castle && b.role == Role::Runner && match.time_remaining > 15) {
            for (const auto& altar : game.altars_) {
                if (altar.required_slot_count > 0 &&
                    Vector2Distance(p.pos, game.CellToWorldCenter(altar.output_cell)) < 6 * tile)
                    return Status::Failure;
            }
        }
        // Losing sight during a retreat isn't a reason to run straight
        // back into the last known enemy. Finish the short escape first.
        if (!enemy && (b.goal.task == Task::Recover || b.goal.task == Task::Cover) &&
            match.elapsed_seconds < b.steer_until && !game.IsOutsideArena(b.goal.point))
            return move_to(b.goal);
        if (!enemy || enemy->hp <= p.hp || Vector2Distance(p.pos, enemy->pos) >= 5 * tile) return Status::Failure;
        if (b.goal.task == Task::Recover && match.elapsed_seconds < b.steer_until && b.steer_target == enemy->id &&
            Vector2Distance(p.pos, b.steer_point) > tile && !game.IsOutsideArena(b.steer_point))
            return move_to({Task::Recover, b.steer_point});
        if (b.goal.task != Task::Cover || match.elapsed_seconds < b.steer_until) {
            const auto grass = SeekCover(game, b, p, *enemy);
            if (grass.task == Task::Cover) return move_to(grass);
        }
        // Running straight away lets a pursuing caster line up each
        // successive bolt. Keep strafing and trading when there's no
        // cover, melee weapon to escape from or late lead to protect.
        if (!castle && enemy->weapon_slots[0].empty() && p.hp > 15 &&
            (match.mode_type == MatchModeType::BestOfKills || match.time_remaining > 20))
            return Status::Failure;
        const bool desperate = p.hp <= 15 && p.mana < 2 * Constants::kRuneManaCostFire;
        if (!desperate && (Vector2Distance(p.pos, enemy->pos) >= 3.2f * tile || !p.weapon_slots[0].empty()))
            return Status::Failure;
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
        if (castle || !Charges(p) || p.mastery_charge_seconds > 0) return Status::Failure;
        // Early points normally beat a single spell. A planted flower can
        // cover an ongoing fight through several respawns.
        if (b.area.recipe < 0 && upgrades && b.traits.combo < .88f &&
            !(enemy && b.traits.control > .5f && game.IsRuneAvailableToPlayer(p, RuneType::Fire) &&
              game.IsRuneAvailableToPlayer(p, RuneType::Earth))) return Status::Failure;
        if (!AreaCast(game, b, p, enemy, input)) return Status::Failure;
        const auto origin = game.CellToWorldCenter(b.area.center);
        return move_to({Task::Setup, Vector2Distance(p.pos, origin) > 3 * tile ? origin : p.pos});
    };
    // Give fire specialists a short window to find a fight while carrying
    // a Catalyst. If no target appears, take the charge home for upgrades.
    const auto seek_cast = [&] {
        if (castle || !Charges(p) || enemy || !upgrades || b.traits.combo < .88f || p.hp < 60) return Status::Failure;
        const float mana = AttackRecipeCost(p, b.traits);
        if (!mana || p.mana + p.ManaRegenPerSecond() * 6 < mana) return Status::Failure;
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
        if ((p.item_slots[i] == "health_small" && p.hp < p.MaxHp() * 0.7f &&
             (b.goal.task != Task::Heal || p.hp <= p.MaxHp() * b.traits.retreat)) ||
            (p.item_slots[i] == "mana_small" && p.mana < p.max_mana * 0.45f)) {
            input.request_item_id = p.item_slots[i];
            break;
        }
    }
    if (b.goal.task == Task::Cover && (!enemy || Vector2Distance(enemy->pos, p.pos) > 2 * tile) &&
        state.map.InTallGrass(p.pos)) {
        input.cancel_primary = true;
        input.request_item_id.clear();
        return;
    }
    const auto* trapped = BlockingIce(game, b, p, enemy);
    Selector([&] { return b.goal.task == Task::Setup ? Status::Running : Status::Failure; }, [&] {
        return Check(p.mastery_charge_seconds > 0 && UseWeapon(game, b, p, enemy, input));
    }, [&] {
        // A pinned caster can still bank a Catalyst, but cannot fetch
        // another. Leave mana for an exit before feeding nearby altars.
        const bool returning = b.goal.task == Task::Deliver || b.goal.task == Task::ClearIce;
        if (trapped && !returning) return Status::Failure;
        return Sequence([&] { return Check(returning || b.goal.task == Task::Attune || b.goal.task == Task::Defend); },
                        [&] { return Check(ObjectiveCast(game, b, p, input)); });
    }, [&] {
        return Check(!trapped && ControlCast(game, b, p, enemy, input));
    }, [&] {
        PlanCombat(game, b, p, enemy, input, trapped);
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
    // A mastery or stat purchase can leave the wizard with no basic
    // ranged attack. A full mana bar doesn't mean we can kite.
    const bool melee_only = !HasRangedRune(game, p);
    const bool need_weapon = melee_only && !armed;
    const bool low_hp = p.hp <= p.MaxHp() * traits.retreat;
    const float enemy_distance = enemy ? Vector2Distance(p.pos, enemy->pos) : 1e6f;

    const bool want_charge = castle || (home && home->level < 3 && TimeForUpgrades(state.match) &&
                                       !game.IsOutsideArena(base));
    const float recipe = !want_charge && !Charges(p) && p.hp >= 50 && state.match.time_remaining > 12 ?
                         AttackRecipeCost(p, traits) : 0;
    const bool hunter = b.role == Role::Hunter;
    const Vector2 enemy_base = away ? game.CellToWorldCenter(away->cell) : center;
    const auto near_spawn = [&](Vector2 point) {
        return castle && away && Vector2Distance(point, enemy_base) < 7 * tile;
    };
    const bool leave_spawn = near_spawn(p.pos) || (enemy && !Charges(*enemy) && near_spawn(enemy->pos));
    const bool support = b.role == Role::Support;
    const bool multiple = castle && game.altars_.size() > 1;
    const bool has_teammate = std::any_of(state.players.begin(), state.players.end(),
        [&](const Player& other) { return other.id != p.id && other.team == p.team; });
    const bool can_split = multiple && has_teammate;
    const bool duel = !has_teammate && state.match.mode_type == MatchModeType::MostKillsTimed;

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
    const auto* weapon = game.GetPrimaryAttack(p);
    const bool fixed_loadout = !b.trial_loadout.empty() && home &&
        int(b.trial_loadout.size()) == game.GetCastleLoadoutCapacity(home->level) &&
        game.GetUsedCastleLoadoutPoints(p) == int(b.trial_loadout.size());
    const bool learn_special = !fixed_loadout && home && weapon && weapon->mastery_cooldown_seconds > 0 && !p.weapon_mastery &&
        home->level >= 2 && Skills(game, b, p, game.GetCastleLoadoutCapacity(home->level)).find('K') != std::string::npos;
    if (home && (TimeForUpgrades(state.match) || Vector2Distance(p.pos, base) < 7 * tile) &&
        (game.GetUsedCastleLoadoutPoints(p) < game.GetCastleLoadoutCapacity(home->level) || learn_special)) {
        const float tiles = Vector2Distance(p.pos, base) / tile;
        // A Catalyst can be deposited from outside the loadout radius.
        // On the return leg, prioritize unlocking cheaper altar casts.
        const bool returning = b.goal.task == Task::Deliver || b.goal.task == Task::Upgrade;
        const bool detour = castle && returning && state.match.time_remaining > 25 &&
                            tiles < Constants::kCastleInteractionRangeTiles + Constants::kRuneCastRangeTiles + 1;
        offer(Task::Upgrade, base, home->id, detour ? 129 : 118 + (learn_special ? 10 * traits.mastery : 0) - 1.6f * tiles);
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
            const bool can_use_in_combat = recipe > 0 && distance < 7 && p.mana >= recipe;
            if ((want_charge || can_use_in_combat) && nav_.Reachable(p.pos, position, 22)) {
                offer(Task::Collect, position, id, (castle ? 190 : 124) + (runner ? 16 : 0) - 1.5f * distance);
            }
            continue;
        }
        if (distance > 12 || (near_spawn(position) && distance > 2)) continue;
        float value = 0;
        if (item->prototype_id == "health_small") value = low_hp ? 165 : p.hp < 85 ? 106 : 55;
        if (item->prototype_id == "mana_small") value = p.mana < 16 ? 142 : 66;
        const auto* equipment = game.equipment_registry_.FindItem(item->prototype_id);
        const bool weapon = !armed && equipment && equipment->slot == EquipmentSlot::PrimaryWeapon;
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
            // Even a dedicated runner should pick up a nearby weapon
            // when the approach is clear. A contested charge still wins.
            const bool fetching = b.goal.task == Task::Loot && id == b.goal.target;
            const bool on_route = castle && runner && !enemy && distance <= (fetching ? 6 : 4);
            value = (need_weapon || on_route) ? 198 : 149;
        }
        if (!game.GetEquippedMobility(p) && item->prototype_id == "grappling_hook_item")
            value = p.weapon_slots[0] == "tide_hook_item" ? 140 : 90;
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
            const float loot_range = need_weapon ? 14 : (committed ? 13 : 10);
            if (distance > loot_range || (!armed && !melee_only && p.mana < (committed ? 5 : 14)) ||
                !nav_.Reachable(p.pos, position, 42)) continue;
            // Opening a vase with Magic Wave takes almost 24 seconds.
            // Avoid long detours when we can fight with a teammate.
            const bool fetch = need_weapon && !has_teammate;
            const bool exposed = enemy && (!fetch || enemy_distance < 4 * tile);
            const float value = (armed ? 50 : (fetch ? 147 : 74)) + traits.loot * 46 - distance * 4
                              - (exposed ? 45 : 0) + (committed && object->hp < 50 ? 22 : 0);
            offer(Task::Loot, position, id, value);
        }
    }

    // If a safe crystal is just off our path, fight from its aura until
    // we have enough mana for another spell. Keep the runner on the drop.
    if (!(castle && runner) && p.mana < (b.goal.task == Task::Replenish ? 14.f : 8.f) &&
        (!enemy || (enemy_distance > 3 * tile && enemy->hp > Constants::kProjectileDamage && !Charges(*enemy)))) {
        for (size_t i : game.mana_crystal_indices_) {
            const auto& crystal = state.map_objects[i];
            if (crystal.owner_team != p.team || !crystal.alive || crystal.hp <= 0 ||
                crystal.state != MapObjectState::Active) continue;
            const auto origin = game.CellToWorldCenter(crystal.cell);
            if (Vector2Distance(p.pos, origin) > 5 * tile) continue;
            for (int k = 0; k < 8; ++k) {
                const auto point = Vector2Add(origin, Vector2Rotate({1.7f * tile, 0}, k * PI / 4));
                if (!nav_.Clear(p.pos, point) || (enemy && Vector2Distance(point, enemy->pos) < 3 * tile)) continue;
                offer(Task::Replenish, point, crystal.id, 126 + 14 * traits.reserve -
                      Vector2Distance(p.pos, point) / tile * 7);
            }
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
    bool pressure = false;
    for (const auto& altar : game.altars_) {
        if ((!want_charge && !recipe) || altar.required_slot_count <= 0) continue;
        const auto point = FeetTarget(game.CellToWorldCenter(altar.output_cell));
        const float distance = Vector2Distance(p.pos, point) / tile;
        if (!nav_.Reachable(p.pos, point, 22)) continue;
        const auto read = ReadAltar(game, p, altar.output_object_id);
        if (!want_charge) {
            // Opportunistic late pickup. Avoid tying up a second teammate
            // or burning the mana needed to turn this into a threat.
            if (distance <= 6 && !enemy && !read.rivals && read.cost + recipe <= p.mana && !read.allies)
                offer(Task::Attune, point, altar.output_object_id, 113 + 8 * traits.combo - 2 * distance);
            continue;
        }
        const bool late = castle && read.scoring_time < 15;
        const bool outmatched = read.rivals > read.allies + 1;
        const bool threatened = enemy && Vector2Distance(enemy->pos, point) < 5 * tile;
        const bool deny = threatened && (read.shortfall > 1 || read.pickup_lead < 6 || late);
        if (deny && distance < 9 && !near_spawn(point)) pressure = true;
        // Without any elemental rune we can still steal an opponent's
        // next charge. Commit to an occupied altar, never an empty one.
        if (castle && !has_teammate && read.cost >= kNoAltarRune) {
            if (read.rivals && !outmatched && !near_spawn(point))
                offer(Task::Raid, point, altar.output_object_id, 148 - distance);
            continue;
        }
        if (castle && read.scoring_time <= 0) continue;
        bool claimed = false;
        for (const auto& other : bots_) {
            if (other.id == b.id || other.goal.task != Task::Attune || other.goal.target != altar.output_object_id) continue;
            const auto* ally = game.FindPlayerById(other.id);
            if (ally && ally->alive && ally->team == p.team && (other.role == Role::Runner || other.id < b.id)) claimed = true;
        }
        // Use the team's minimap information. Send one free fighter to
        // contest an occupied altar, keeping actual combat limited to local sight.
        const bool contesting = b.goal.task == Task::Raid && b.goal.target == altar.output_object_id;
        if (castle && !runner && (leave_spawn || contesting) && !claimed &&
            distance > 3 && distance <= 15 && !near_spawn(point)) {
            bool occupied = false, covered = false;
            for (const auto& other : state.players) {
                if (!other.alive || other.id == p.id || other.NotVisibleTo(p.team)) continue;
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
        // Keep the first upgrade accessible. Once level two is secured
        // a lone duelist gets more value from maintaining pressure.
        const float priority = duel && home && home->level > 1 ? traits.objective * .4f : traits.objective;
        float value = (castle ? 78.0f : 53.0f) + priority * 33 + (runner ? 10 : 0)
                      - distance * 1.1f - (claimed && !runner ? 51 : 0)
                      - std::clamp(read.shortfall * 2, 0.f, 42.f) - (late ? 27 : 0)
                      - (deny ? 15 + traits.contest * 23 : 0) - (outmatched ? 19 : 0);
        if (read.empty == 1 && read.CanFinish()) value += 18;
        // Contest the drop itself. Even with no mana a lone runner can
        // steal the opponent's charge or force them off with a free wave.
        // An escort or hunter can chase without abandoning the pickup.
        if (castle && runner && !late && !outmatched && !claimed) {
            // If nobody can cover a second altar, don't chase out of
            // pickup range between waves. A free charge still ranks higher.
            const float hold = (can_split ? 125 : 155) + 16 * traits.objective - 1.15f * distance +
                (read.empty <= 1 ? 18 : 0) - std::clamp(read.shortfall, 0.f, 14.f);
            value = std::max(value, hold);
        }
        if (multiple) {
            if (can_split) value += (4 - altar.required_slot_count) * (2 + 5 * traits.objective);
            // A solo runner has nobody to cover the return leg. Prefer
            // a short deposit route, especially with no spare mana.
            if (!can_split) {
                const float walk = Vector2Distance(point, base) / tile - Constants::kCastleInteractionRangeTiles -
                                   Constants::kRuneCastRangeTiles;
                value -= std::min(17.f, 1.8f * std::max(0.f, walk));
                if (threatened && low_hp && p.hp + 35 < enemy->hp && read.empty > 1 && !read.CanFinish())
                    value -= 18;
            }
            if (!runner && !claimed && !enemy && home && home->level == 1) value += 13;
            if (enemy && Vector2Distance(enemy->pos, point) < 3 * tile && distance > 5) value -= 14;
        }
        if (!hunter && (read.cost < kNoAltarRune || read.empty <= 1 || read.rivals))
            offer(Task::Attune, point, altar.output_object_id, value);
        // Turn a successful raid into a steal rather than waiting at an empty altar.
        if (castle && hunter && distance < 4 && !claimed && read.CanFinish() &&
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
    if (enemy && (carrier || pressure || pursue(enemy->pos) ||
                  (castle && state.match.time_remaining < 15 && !near_spawn(enemy->pos)))) {
        // A carrier slows down and loses cast range. Chase if we can
        // catch them before their deposit, without giving up a ready steal.
        const bool vulnerable = carrier && castle && away && enemy_distance < 6 * tile &&
            (armed || enemy->hp <= Constants::kProjectileDamage || p.mana >= 2 * Constants::kRuneManaCostWater) &&
            Vector2Distance(enemy->pos, enemy_base) > game.GetPlayerRuneCastRangeWorld(*enemy) +
                                                       Constants::kCastleInteractionRangeTiles * tile;
        const bool hold = castle && runner && state.match.time_remaining >= 15 &&
                          enemy->hp > Constants::kProjectileDamage && !vulnerable;
        const float intercept = hold ? 12.0f : vulnerable ? 104.f : castle && !runner ? 88.0f : 42.0f;
        const float score = (castle ? 56.0f : 97.0f) + traits.aggression * 38 - enemy_distance / tile * 1.4f +
                            (carrier ? intercept : 0) + (enemy->hp <= 30 ? 18 : 0) + (hunter ? 22 : 0) -
                            (runner && castle ? 20 : 0) + (pressure ? (hold ? 12 : 36) + traits.contest * 36 : 0);
        auto toward = Vector2Normalize(Vector2Subtract(p.pos, enemy->pos));
        const bool maimed = std::any_of(p.status_effects.begin(), p.status_effects.end(), [](const auto& status) {
            return status.type == StatusEffectType::Maimed && status.IsActive();
        });
        // Don't kite a badly hurt target indefinitely with a free wave
        // ready. Commit even before the last few mana have been spent.
        const bool finish = weapon && enemy->hp <= 3 * weapon->damage && p.hp > enemy->hp + 15 &&
                            p.melee_cooldown_remaining <= enemy_distance / Constants::kPlayerMaxSpeed;
        const bool ranged = p.weapon_slots[0] == "staff_item" && p.mana >= StaffOrb::kManaCost &&
                            b.traits.channel > .35f && !pressure && !carrier && enemy_distance > 1.65f * tile &&
                            (b.wait_anchor_until > now || p.mana >= 9 ||
                             std::any_of(state.runes.begin(), state.runes.end(), [&](const Rune& rune) {
                                 return rune.active && (rune.rune_type == RuneType::Fire || rune.rune_type == RuneType::Water) &&
                                     Vector2Distance(p.pos, game.CellToWorldCenter(rune.cell)) < 2 * tile;
                             }));
        // Step into reach while our free wave is ready, then make
        // space again during its cooldown. Avoid trading into a weapon.
        const bool counter = !castle && !armed && enemy->weapon_slots[0].empty() &&
                             enemy_distance < 2.8f * tile && p.melee_cooldown_remaining <= .4f;
        // Two cautious duelists can settle at casting distance on opposite
        // sides of cover, both convinced they have reached their destination.
        // If a stationary target hasn't lost HP in a while, take the fight
        // around the obstacle. Let the healthier wizard move first.
        const bool stalemate = state.match.mode_type == MatchModeType::BestOfKills && !maimed &&
            b.goal.task == Task::Hunt && b.focus == enemy->id && p.mana >= .95f * p.max_mana &&
            now - b.focus_progress >= (p.hp >= enemy->hp ? 12.f : 24.f) && Vector2LengthSqr(enemy->vel) < 12 * 12 &&
            Vector2LengthSqr(p.vel) < 12 * 12;
        const bool close_in = (armed && !ranged) || finish || counter || stalemate ||
            StaffPin(p, *enemy) || StaffPin(*enemy, p) ||
            ((pressure || carrier || melee_only || p.mana < Constants::kRuneManaCostWater) &&
             p.melee_cooldown_remaining < .45f && !low_hp);
        const float spacing = close_in ? 23.0f : (3.2f + 1.8f * (1 - traits.aggression)) * tile;
        if (!maimed && !close_in && enemy_distance < 2 * spacing) {
            // Keep the flank relative to a moving target. Pausing at an
            // old waypoint leaves a stationary target for the next bolt.
            const float beat = .74f + traits.dodge * .42f;
            const float sign = (int((now + (b.id % 7) * .07f) / beat) + b.id) % 2 ? 1.f : -1.f;
            for (float angle : {sign * .5f, -sign * .5f, sign * .9f, -sign * .9f}) {
                const auto flank = Vector2Rotate(toward, angle);
                const auto point = Vector2Add(enemy->pos, Vector2Scale(flank, spacing));
                if (!game.IsOutsideArena(point) && nav_.Clear(p.pos, point)) {
                    toward = flank;
                    break;
                }
            }
        }
        auto target = Vector2Add(enemy->pos, Vector2Scale(toward, spacing));
        // Maim charges health per tile. Stop circling if we already have
        // a clean attack. Dodging, leaving the zone and deliveries still win.
        if (maimed && !carrier && (enemy_distance < 36 || p.hp <= 3 ||
            (!close_in && enemy_distance < 5 * tile && ClearShot(p.pos, enemy->pos)))) target = p.pos;
        if (game.IsOutsideArena(target) || !nav_.Reachable(p.pos, target, tile)) target = enemy->pos;
        if (nav_.Reachable(p.pos, target, tile)) offer(Task::Hunt, target, enemy->id, score);
    } else if (!enemy && (b.seen_carrier || (!low_hp && p.hp > .18f * p.MaxHp())) && (b.seen_carrier || pursue(b.last_seen) ||
                           (!runner && !near_spawn(b.last_seen) && !leave_spawn))) {
        const auto search = SearchGrass(game, b, p);
        if (search.task == Task::Search) offer(search.task, search.point, search.target, search.utility);
        else if (b.focus >= 0 && b.seen_until > now && (b.seen_carrier || pursue(b.last_seen)))
            offer(Task::Hunt, b.last_seen, b.focus, 66 + traits.aggression * 12);
    }

    const float patrol_score = 60 + traits.aggression * 14;
    const bool exploring = best.task == Task::Idle ||
        (!castle && best.task == Task::Upgrade && best.utility < patrol_score);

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
        // The nearest safe place is often our current position. When
        // patrolling, head for reachable central ground instead.
        if (game.IsOutsideArena(destination)) destination = nav_.Refuge(state, p, 0);
        if (raid) offer(Task::Raid, destination, away->id, 92 + traits.aggression * 17);
        else offer(Task::Patrol, destination, away->id, patrol_score);
    }
    // Compare the public dot with the winning patrol, even when a
    // low-value pickup was also in range. Otherwise crossing its search
    // radius can send us back and forth between two empty spawns.
    // Use only the tile on the minimap, never aim or predict from it.
    if (!enemy && b.skill != Skill::Easy && (exploring || (!castle && best.task == Task::Patrol)) &&
        (!castle || hunter || state.match.time_remaining < 18)) {
        for (const auto& other : state.players) {
            if (!other.alive || other.team == p.team || other.NotVisibleTo(p.team)) continue;
            const auto point = state.map.CellCenterWorld(state.map.WorldToCell(other.pos));
            const float distance = Vector2Distance(p.pos, point) / tile;
            if (near_spawn(point) || !nav_.Reachable(p.pos, point, 1.5f * tile)) continue;
            offer(Task::Patrol, point, other.id, 95 + traits.aggression * 12 - .45f * distance);
        }
    }

    // Only interrupt an empty spawn patrol. A pickup, an upgrade or
    // a known contact can be worth more than a blind sweep.
    if (!castle && !enemy && !grass_cells_.empty() && (best.task == Task::Idle || best.task == Task::Patrol) &&
        (duel || exploring || Vector2Distance(p.pos, enemy_base) < 3 * tile) &&
        AllOpponentsConcealed(state, p.team)) {
        const auto patrol = PatrolGrass(game, b, p);
        if (patrol.task != Task::Idle) return patrol;
    }
    if (best.task != Task::Idle) return best;
    if (!castle && away && !game.IsOutsideArena(game.CellToWorldCenter(away->cell))) {
        return {Task::Patrol, game.CellToWorldCenter(away->cell), away->id};
    }
    return {Task::Patrol, nav_.Refuge(state, p, 0)};
}

}  // namespace ai
