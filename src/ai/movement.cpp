#include "ai/bot_director.h"

#include <algorithm>
#include <cmath>
#include <raymath.h>

#include "collision/collision_world.h"
#include "core/game_app.h"
#include "gameplay/weapon_mastery.h"

namespace ai {

bool BotDirector::EscapeIce(const GameApp& game, Brain& b, const Player& p) const {
    const auto& state = game.state_;
    const float size = float(state.map.cell_size);
    // Waiting for ice to solidify can leave a slow wizard wedged between
    // the wall and the shore. Two visible runes already give its footprint.
    std::vector<Rectangle> forming;
    if (b.skill != Skill::Easy) {
        for (const auto& cast : state.runes) {
            if (cast.active || cast.activation_remaining_seconds <= 0 ||
                (cast.rune_type != RuneType::Water && cast.rune_type != RuneType::Earth)) continue;
            if (Vector2Distance(game.CellToWorldCenter(cast.cell), p.pos) > 5 * size) continue;
            const auto other = cast.rune_type == RuneType::Water ? RuneType::Earth : RuneType::Water;
            for (const auto& anchor : state.runes) {
                if (!anchor.active || anchor.castle_charging || anchor.rune_type != other ||
                    std::abs(anchor.cell.x - cast.cell.x) + std::abs(anchor.cell.y - cast.cell.y) != 1) continue;
                forming.push_back(IceWallFootprint(anchor.cell, cast.cell, size));
            }
        }
    }
    if (forming.empty() && state.ice_walls.empty()) return false;
    const auto in_ice = [&](Vector2 point) {
        const auto bounds = game.GetPlayerCollisionRect(point);
        for (auto footprint : forming) if (CheckCollisionRecs(bounds, footprint)) return true;
        for (const auto& w : state.ice_walls) {
            if (w.alive && w.state == IceWallState::Materializing &&
                CheckCollisionRecs(bounds, {w.cell.x * size, w.cell.y * size, size, size})) return true;
        }
        return false;
    };
    if (!in_ice(p.pos) && !in_ice(Vector2Add(p.pos, Vector2Scale(p.vel, .23f)))) return false;
    // Test both banks and the two ends of the wall. The closest edge can
    // push our feet onto water. Try to leave the wall on walkable ground.
    float best = -1e6f, duration = 0;
    for (int i = 0; i < 8; ++i) {
        const auto dir = Vector2Rotate({1, 0}, i * PI / 4);
        for (float distance = 12; distance < 3 * size; distance += 8) {
            const auto escape = Vector2Add(p.pos, Vector2Scale(dir, distance));
            if (!nav_.Clear(p.pos, escape, true)) break;
            // The input changes acceleration. A point just outside the ice
            // won't be safe if inertia carries our feet back onto the wall.
            const auto glide = Vector2Add(escape, Vector2Scale(p.vel, .17f));
            if (in_ice(escape) || in_ice(glide) || !nav_.Clear(escape, escape)) continue;
            const float score = -distance + .09f * Vector2DotProduct(dir, p.vel) -
                .1f * Vector2Distance(escape, b.goal.point) - 2 * nav_.Danger(escape, p.team);
            if (score > best) {
                best = score;
                duration = std::min(distance / Constants::kPlayerMaxSpeed + .05f, .35f);
                b.dodge = dir;
            }
            break;
        }
    }
    if (duration == 0) return false;
    b.dodge_until = state.match.elapsed_seconds + duration;
    ++b.metrics.tactics["avoid_ice"];
    return true;
}

// Both the Arcane teleport and the falling spirit publicly advertise
// the center of the same expanding fire wave. Run out along an open
// radius. A perpendicular projectile dodge would stay inside the ring.
bool BotDirector::EscapeFireWave(const GameApp& game, Brain& b, const Player& p, Vector2 center,
                                 float horizon) const {
    const float now = game.state_.match.elapsed_seconds;
    const auto escape_wave = [&](Vector2 origin, float delay) {
        if (delay > horizon) return false;
        const auto away = Vector2Subtract(center, origin);
        const float distance = Vector2Length(away);
        const float limit = Constants::kFireWaveRangeWorld + Constants::kFireWaveFinalDiameterWorld / 2 + 12;
        const float speed = Constants::kPlayerMaxSpeed * game.GetPlayerMovementSpeedMultiplier(p);
        const float remaining = delay + Constants::kFireWaveDurationSeconds;
        // Don't give up position after the front has passed or when
        // even an unobstructed sprint would be too late.
        if (distance < 1 || distance + speed * remaining < limit || distance > limit + 15 ||
            (distance >= limit && Vector2DotProduct(away, p.vel) >= 0)) return false;
        float best = -1e6f;
        const auto axis = Vector2Normalize(away);
        for (float angle : {0.f, .65f, -.65f, 1.15f, -1.15f}) {
            const auto dir = Vector2Rotate(axis, angle);
            const float advance = std::min(speed * .34f, std::max(16.f, limit - distance + 6));
            const auto point = Vector2Add(p.pos, Vector2Scale(dir, advance));
            if (game.IsOutsideArena(point) || !nav_.Clear(p.pos, point)) continue;
            const float score = Vector2DotProduct(dir, axis) * 30 + .08f * Vector2DotProduct(dir, p.vel)
                - 1.5f * nav_.Danger(point, p.team) - .08f * Vector2Distance(point, b.goal.point);
            if (score > best) {
                b.dodge = dir;
                best = score;
            }
        }
        if (best == -1e6f) return false;
        b.dodge_until = now + .23f;
        ++b.metrics.dodges;
        if (game.headless_) ++b.metrics.tactics["avoid_wave"];
        return true;
    };
    for (const auto& pending : game.pending_fire_explosions_) {
        const auto& wave = pending.wave;
        if (wave.owner_team != p.team && escape_wave({wave.origin_world_x, wave.origin_world_y},
                                                     wave.start_time_seconds - now)) return true;
    }
    for (const auto& spirit : game.state_.fire_spirits) {
        if (spirit.alive && spirit.owner_team != p.team && spirit.state == FireSpiritState::Projectile &&
            escape_wave(spirit.target_world, spirit.impact_time_seconds - now)) return true;
    }
    for (const auto& ring : game.state_.fire_wave_segments) {
        if (ring.alive && ring.segment_index == 0 && ring.owner_team != p.team &&
            escape_wave(ring.origin_world, ring.start_time_seconds - now)) return true;
    }
    return false;
}

void BotDirector::Evade(const GameApp& game, Brain& b, const Player& p) {
    const float now = game.state_.match.elapsed_seconds;
    if (EscapeIce(game, b, p)) return;
    if (now < b.dodge_until) return;
    const auto hitbox = game.GetPlayerCollisionRect(p);
    const Vector2 center{hitbox.x + hitbox.width / 2, hitbox.y + hitbox.height / 2};
    const float horizon = (b.skill == Skill::Easy ? 0.18f : 0.33f) + 0.16f * b.traits.dodge;
    float soonest = horizon;
    Vector2 side{};
    const auto incoming = [&](Vector2 origin, Vector2 motion, float radius, float remaining, float delay = 0.f) {
        const auto velocity = Vector2Subtract(motion, p.vel);
        const float speed2 = Vector2LengthSqr(velocity);
        if (speed2 < 1) return;
        const auto to_player = Vector2Subtract(Vector2Add(center, Vector2Scale(p.vel, delay)), origin);
        const float flight = std::max(0.f, Vector2DotProduct(to_player, velocity) / speed2);
        if (flight + delay <= 0 || flight + delay >= soonest || (remaining > 0 && flight > remaining)) return;
        const auto miss = Vector2Subtract(to_player, Vector2Scale(velocity, flight));
        if (Vector2Length(miss) > radius + 11.0f) return;
        soonest = flight + delay;
        side = Vector2Normalize({-velocity.y, velocity.x});
        if (Vector2DotProduct(side, miss) < 0) side = Vector2Negate(side);
    };
    for (const auto& shot : game.state_.projectiles) {
        if (!shot.alive || shot.owner_team == p.team) continue;
        incoming(shot.pos, shot.vel, shot.radius, shot.lifetime_remaining);
    }
    // At point blank range a bolt is already too close when it spawns.
    // Read the two visible runes during the second one's birth animation.
    // A lone rune or a hidden caster's movement cannot trigger this dodge.
    const auto& state = game.state_;
    for (const auto& cast : state.runes) {
        if (cast.active || cast.owner_team == p.team || cast.rune_type != RuneType::Fire ||
            cast.activation_remaining_seconds <= 0 || b.skill == Skill::Easy) continue;
        const float delay = cast.activation_remaining_seconds;
        const auto origin = game.CellToWorldCenter(cast.cell);
        const float reach = (Constants::kProjectileSpeed + Constants::kPlayerMaxSpeed) * (soonest - delay) + 22;
        if (Vector2Distance(origin, center) > reach) continue;
        for (const auto& anchor : state.runes) {
            if (!anchor.active || anchor.castle_charging || anchor.rune_type != RuneType::Fire) continue;
            const int dx = anchor.cell.x - cast.cell.x, dy = anchor.cell.y - cast.cell.y;
            if (std::abs(dx) + std::abs(dy) != 1) continue;
            const float previous = soonest;
            incoming(origin, {dx * Constants::kProjectileSpeed, dy * Constants::kProjectileSpeed},
                     Constants::kFireBoltCollisionRadius * Constants::kFireBoltScale, 0, delay);
            if (game.headless_ && soonest < previous) ++b.metrics.tactics["read_bolt"];
        }
    }
    for (const auto& orb : game.state_.staff_orbs) {
        if (orb.team == p.team || orb.impact != StaffOrb::Impact::Flying ||
            (orb.element != RuneType::Fire && orb.element != RuneType::Water)) continue;
        incoming(orb.Position(orb.age), Vector2Scale(orb.direction, StaffOrb::kSpeed), StaffOrb::kRadius,
                 orb.MaxFlightSeconds(game.state_.map.cell_size) - orb.age);
    }
    for (const auto& hook : game.state_.grappling_hooks) {
        if (!hook.alive || hook.owner_team == p.team || hook.phase != GrapplingHookPhase::Firing ||
            hook.mode == GrapplingHookMode::Standard || !game.IsGrappleVisible(hook, p.team)) continue;
        const auto ray = Vector2Subtract(hook.target_pos, hook.head_pos);
        incoming(hook.head_pos, Vector2Scale(Vector2Normalize(ray), Constants::kGrapplingHookFireSpeed),
                 Constants::kTideHookContactRadius, Vector2Length(ray) / Constants::kGrapplingHookFireSpeed);
    }
    // Step off the most dangerous visible windups. The hammer's facing is
    // locked, so the closest exit is often past the attacker.
    for (const auto& opponent : game.state_.players) {
        if (!opponent.alive || opponent.team == p.team || opponent.NotVisibleTo(p.team)) continue;
        if (opponent.melee_active_remaining > 0) {
            const auto* attack = game.equipment_registry_.FindAttack(opponent.melee_profile_id);
            if (!attack || attack->family_type != "hammer") continue;
            const float eta = opponent.melee_active_remaining - attack->active_window_seconds + attack->hit_start_seconds;
            if (eta <= 0 || eta > soonest + .2f || soonest < horizon) continue;
            const auto slam = Vector2Add(game.GetPlayerMeleeRotationOrigin(opponent),
                                         Vector2Scale(opponent.aim_dir, Constants::kHammerImpactOffsetPixels));
            const auto away = Vector2Subtract(center, slam);
            if (Vector2Length(away) > Constants::kHammerImpactRadiusPixels + 12) continue;
            const auto direction = Vector2Normalize(away);
            const auto point = Vector2Add(p.pos, Vector2Scale(direction, 32));
            if (!game.IsOutsideArena(point) && nav_.Clear(p.pos, point)) {
                b.dodge = direction;
                b.dodge_until = now + std::min(.55f, eta + .1f);
                ++b.metrics.dodges;
                return;
            }
        } else if (opponent.MasteryCharged() && b.skill != Skill::Easy &&
                   opponent.weapon_slots[0] == "sword_item" && Vector2Distance(p.pos, opponent.pos) < 4 * game.state_.map.cell_size) {
            incoming(opponent.pos, Vector2Scale(opponent.aim_dir, Constants::kSwordDashTiles *
                game.state_.map.cell_size / Constants::kSwordDashSeconds), 16, Constants::kSwordDashSeconds);
        }
    }
    // A latched bit stays put. Even in a narrow lane a step along the axis
    // can break contact, so allow all four exits after the initial impact.
    for (const auto& drill : game.state_.breach_drills) {
        const auto& c = drill.cast;
        if (drill.owner_team == p.team || c.end_age >= 0) continue;
        const Vector2 axis = c.Axis();
        const Vector2 origin = game.CellToWorldCenter(c.earth);
        const float tile = game.state_.map.cell_size;
        if (c.target == BreachCast::Target::Player && c.target_id == p.id) {
            const auto away = Vector2Subtract(center, c.Tip(origin, c.age, tile));
            float best = -1e6f;
            for (Vector2 dir : {Vector2{1, 0}, Vector2{-1, 0}, Vector2{0, 1}, Vector2{0, -1}}) {
                const auto point = Vector2Add(p.pos, Vector2Scale(dir, tile * .7f));
                if (!nav_.Clear(p.pos, point) || game.IsOutsideArena(point)) continue;
                const float score = Vector2DotProduct(dir, away) - nav_.Danger(point, p.team);
                if (score > best) {
                    b.dodge = dir;
                    best = score;
                }
            }
            if (best > -1e6f) {
                b.dodge_until = now + .23f;
                ++b.metrics.dodges;
                return;
            }
        } else if (c.contact_age < 0 && b.skill != Skill::Easy) {
            const auto offset = Vector2Subtract(center, origin);
            const float along = Vector2DotProduct(offset, axis);
            const float across = axis.x * offset.y - axis.y * offset.x;
            if (along < 0 || along > tile * BreachCast::kRangeTiles || std::abs(across) > BreachCast::kRadius + 8)
                continue;
            const float eta = BreachCast::kFormation - c.age + BreachCast::FlightTimeTo(along);
            if (eta < 0 || eta >= soonest) continue;
            soonest = std::max(.12f, eta);
            side = Vector2Scale({-axis.y, axis.x}, across < 0 ? -1.f : 1.f);
        }
    }
    if (soonest > .16f && b.skill != Skill::Easy && EscapeFireWave(game, b, p, center, horizon)) return;

    // Dodge the telegraphed 3x3 slam before the slow builds. A projectile already
    // about to hit takes precedence. Choose the closest open edge, including corners
    // when the adjacent lane is blocked.
    if (soonest > 0.16f) {
        const float tile = float(game.state_.map.cell_size);
        const float extent = 1.5f * tile + 6;
        float best = -1e6f;
        Vector2 escape{};
        for (const auto& rune : game.state_.runes) {
            if (rune.owner_team == p.team || rune.rune_type != RuneType::Earth || !rune.active ||
                (rune.earth_trap_state != EarthRuneTrapState::Slamming &&
                 rune.earth_trap_state != EarthRuneTrapState::RootedIdle)) continue;
            const auto origin = game.CellToWorldCenter(rune.cell);
            const auto delta = Vector2Subtract(p.pos, origin);
            if (std::abs(delta.x) > extent || std::abs(delta.y) > extent) continue;
            for (Vector2 edge : {Vector2{-extent, delta.y}, Vector2{extent, delta.y},
                                 Vector2{delta.x, -extent}, Vector2{delta.x, extent}}) {
                const auto point = Vector2Add(origin, edge);
                if (game.IsOutsideArena(point) || !nav_.Clear(p.pos, point)) continue;
                const auto dir = Vector2Normalize(Vector2Subtract(point, p.pos));
                const float score = -Vector2Distance(point, p.pos) + 0.2f * Vector2DotProduct(dir, p.vel) -
                                    8 * nav_.Danger(point, p.team) - 0.2f * Vector2Distance(point, b.goal.point);
                if (score > best) {
                    best = score;
                    escape = dir;
                }
            }
        }
        if (best > -1e6f) {
            b.dodge = escape;
            b.dodge_until = now + 0.30f;
            ++b.metrics.dodges;
            return;
        }
    }
    if (Vector2LengthSqr(side) < 0.1f) return;
    float best = -1000;
    for (float sign : {1.f, -1.f}) {
        const auto dir = Vector2Scale(side, sign);
        const auto point = Vector2Add(p.pos, Vector2Scale(dir, 33));
        if (!nav_.Clear(p.pos, point) || game.IsOutsideArena(point)) continue;
        const float score = sign + Vector2DotProduct(dir, p.vel) * 0.025f - nav_.Danger(point, p.team);
        if (score > best) {
            b.dodge = dir;
            best = score;
        }
    }
    if (best > -1000) {
        b.dodge_until = now + std::min(0.42f, soonest + 0.07f);
        ++b.metrics.dodges;
    }
}

// The last circle can split the map into islands. If a hunt stops
// at the bank and we cannot land a shot, try a short walk round
// the edge. Never change which terrain or obstacles are traversable.
void BotDirector::TryShortFlank(const GameApp& game, Brain& b, const Player& p) const {
    const auto& match = game.state_.match;
    const float tile = float(game.state_.map.cell_size);
    // Only risk a timed detour when waiting out the clock would lose.
    if (match.mode_type == MatchModeType::MostKillsTimed) {
        const int lead = match.red_team_kills - match.blue_team_kills;
        if ((p.team == Constants::kTeamRed ? lead : -lead) >= 0) return;
    } else if (match.mode_type != MatchModeType::BestOfKills) {
        return;
    }
    if ((b.goal.task != Task::Hunt && b.goal.task != Task::Loot) ||
        match.arena_radius_world > match.min_arena_radius_tiles * tile + 1 ||
        b.focus < 0 || b.path.empty() || Vector2Distance(b.path.back(), b.goal.point) < 1.5f * tile) return;

    // If badly outmatched, wait for a full volley or let the healthier
    // opponent advance first. A player wasting mana on misses might
    // never reach a full bar, so also count time without a visible hit.
    const float patience = p.hp + 40 < b.seen_hp ? 30.f : 12.f;
    if (p.mana < .95f * p.max_mana && match.elapsed_seconds - b.focus_progress < patience) return;

    // Terminal walking speed after friction. A hammer can make even
    // a short detour unsafe. Budget some extra time for cornering.
    const float terminal = game.GetPlayerBaseAcceleration(p) * (1.f / Constants::kPlayerFriction - float(Constants::kFixedDt));
    const float speed = std::min(terminal, Constants::kPlayerMaxSpeed) * game.GetPlayerMovementSpeedMultiplier(p);
    if (speed < 1) return;
    auto path = nav_.Path(p.pos, b.goal.point, p.team, 0);
    float travel = 0, exposure = .35f;
    bool left = false, outside = false;
    auto previous = p.pos;
    const float tick = Constants::kArenaUnsafeDamageTickSeconds;
    for (size_t i = 0; i < path.size(); ++i) {
        const float depth = match.arena_radius_world - Vector2Distance(path[i], match.arena_center_world);
        if (depth < -2 * tile) return;
        const float leg = Vector2Distance(previous, path[i]) / speed;
        travel += leg;
        if (depth < 0 || outside) exposure += leg;
        outside = depth < 0;
        if (outside) left = true;
        if (travel > 5.5f || exposure > 1.5f * tick ||
            (exposure >= tick && p.hp <= tick * Constants::kArenaUnsafeDamagePerSecond)) return;
        previous = path[i];
        if (!left || outside) continue;
        // A path across two gaps may only graze a safe pocket. Step
        // inside to fight from there before trying the next crossing.
        if (depth < .55f * tile) {
            const auto inland = Vector2MoveTowards(path[i], match.arena_center_world, .6f * tile);
            if (!nav_.Clear(path[i], inland)) continue;
            path.resize(i + 1);
            path.push_back(inland);
        } else path.resize(i + 1);
        b.goal = {Task::Flank, path.back()};
        b.steer_until = match.elapsed_seconds + travel + 1.f;
        b.path = std::move(path);
        return;
    }
}

void BotDirector::Move(const GameApp& game, Brain& b, const Player& p, ClientInputMessage& input) {
    const float now = game.state_.match.elapsed_seconds;
    const auto& match = game.state_.match;
    const float tile = float(game.state_.map.cell_size);
    const bool confined = match.zone_enabled && match.arena_radius_world < 14 * tile &&
                          b.goal.task != Task::Escape && b.goal.task != Task::Flank && !game.IsOutsideArena(p.pos);
    const float limit = confined ? std::max(1.f, match.arena_radius_world - .85f * tile) : 0;
    const bool precise = b.goal.task == Task::Heal || b.goal.task == Task::Collect || b.goal.task == Task::Attune || b.goal.task == Task::Loot;
    const float arrive = precise ? 7.0f : 14.0f;
    // Short, clear approaches need no waypoint snapping. This also keeps up with
    // moving targets that change direction between two full path searches.
    const bool direct = Vector2DistanceSqr(p.pos, b.goal.point) < 96 * 96 && nav_.Clear(p.pos, b.goal.point) &&
        nav_.Danger(Vector2Lerp(p.pos, b.goal.point, 0.5f), p.team) < 1.5f;
    if (direct) {
        b.path.clear();
        b.next_path = now;
    } else if (b.revision != nav_.Revision() || now >= b.next_path ||
        Vector2DistanceSqr(b.destination, b.goal.point) > 30 * 30) {
        b.path = nav_.Path(p.pos, b.goal.point, p.team, b.traits.dodge, match.arena_center_world, limit);
        if (confined) TryShortFlank(game, b, p);
        b.waypoint = 0;
        b.revision = nav_.Revision();
        b.destination = b.goal.point;
        b.next_path = b.goal.task == Task::Flank ? b.steer_until : now + (b.goal.task == Task::Hunt ? 0.35f : 1.1f);
        ++b.metrics.replans;
    }
    const float distance = Vector2Distance(p.pos, b.goal.point);
    // Commit the shortcut. Leaving the cursor at the first skipped node sends the bot
    // backwards as soon as the corner behind it drops out of line of sight.
    while (b.waypoint < b.path.size() && Vector2DistanceSqr(p.pos, b.path[b.waypoint]) < 10 * 10) ++b.waypoint;
    Vector2 target = b.goal.point;
    if (b.waypoint < b.path.size()) {
        while (b.waypoint + 1 < b.path.size()) {
            const auto next = b.path[b.waypoint + 1];
            if (Vector2DistanceSqr(p.pos, next) > 56 * 56 || !nav_.Clear(p.pos, next) ||
                nav_.Danger(next, p.team) >= 1.5f) break;
            ++b.waypoint;
        }
        target = b.path[b.waypoint];
    } else if (!b.path.empty() && (confined || !nav_.Clear(p.pos, target))) {
        target = b.path.back();
    }
    // Merge onto a friendly band only when it runs along our path. Aim
    // with the feet to stay on the strip as it accelerates the wizard.
    if (distance > 120 && now >= b.dodge_until) {
        const auto feet = GrappleAttachmentPoint(p.pos);
        const auto forward = Vector2Normalize(Vector2Subtract(b.goal.point, p.pos));
        for (const auto& band : game.state_.rolling_bands) {
            if (band.team != p.team || Vector2DotProduct(forward, band.Axis()) < .8f ||
                now - band.start_seconds > RollingBand::kDuration - .3f) continue;
            const auto entrance = game.CellToWorldCenter(band.start);
            const auto offset = Vector2Subtract(entrance, feet);
            const float along = Vector2DotProduct(offset, band.Axis());
            const float side = offset.x * band.Axis().y - offset.y * band.Axis().x;
            // Hand steering back to the route before reaching the last
            // stone. Braking at its center would stop the belt's boost
            // and keep choosing the same stationary waypoint.
            const float remaining = along + (band.tiles - 1) * tile;
            if (remaining < .65f * tile || along > tile * 3 || std::abs(side) > tile * 1.15f) continue;
            const auto aim = game.CellToWorldCenter(band.Cell(along > tile ? 0 : band.tiles - 1));
            const auto origin = Vector2Subtract(aim, {0, Constants::kPlayerHitboxOffsetY});
            if (!nav_.Clear(p.pos, origin) || game.IsOutsideArena(origin)) continue;
            target = origin;
            break;
        }
    }
    auto delta = Vector2Subtract(target, p.pos);
    const bool on_bank = confined && !b.path.empty() && Vector2Distance(p.pos, b.path.back()) <= arrive &&
                         Vector2Distance(b.destination, b.path.back()) > tile;
    const bool needs_move = !on_bank && (distance > arrive || (b.goal.task == Task::Escape && game.IsOutsideArena(p.pos))) &&
                            Vector2LengthSqr(delta) > 3 * 3;
    if (!needs_move || now < b.dodge_until || p.melee_active_remaining > 0 ||
        Vector2DistanceSqr(p.pos, b.progress_origin) > 14 * 14) {
        b.progress_at = now;
        b.progress_origin = p.pos;
    } else if (now - b.progress_at > 1.1f) {
        // Slide away from the contact and compute a fresh path. Never teleport a bot.
        b.metrics.stuck_seconds += now - b.progress_at;
        b.progress_at = now;
        b.progress_origin = p.pos;
        b.escape_until = now + 0.36f;
        b.next_path = b.escape_until;
        b.avoid_object = b.goal.target;
        b.avoid_task = b.goal.task;
        b.avoid_until = now + 2.0f;
        // Materializing ice may push the origin onto a blocked navigation node.
        // Test an exit point independently so the bot can slide around a corner.
        const auto forward = Vector2Normalize(delta);
        const float side = std::uniform_int_distribution<int>(0, 1)(b.random) ? 1.f : -1.f;
        b.dodge = Vector2Negate(forward);
        for (float angle : {1.57f, -1.57f, 0.78f, -0.78f, 2.36f, -2.36f}) {
            const auto candidate = Vector2Rotate(forward, angle * side);
            const auto point = Vector2Add(p.pos, Vector2Scale(candidate, 28));
            if (game.IsOutsideArena(point) || !nav_.Clear(point, point)) continue;
            b.dodge = candidate;
            break;
        }
    }

    Vector2 steer{};
    if (needs_move) {
        // Brake before corners. Input is normalized by the common player physics.
        steer = Vector2Normalize(Vector2Subtract(delta, Vector2Scale(p.vel, 0.15f)));
        for (const auto& other : game.state_.players) {
            if (other.id == p.id || !other.alive || other.NotVisibleTo(p.team)) continue;
            const auto away = Vector2Subtract(p.pos, other.pos);
            const float length = Vector2Length(away);
            if (length <= 0 || length > 36) continue;
            const bool narrow = !nav_.Clear(p.pos, Vector2Add(p.pos, Vector2Scale({-away.y, away.x}, 20.f / length))) &&
                                !nav_.Clear(p.pos, Vector2Add(p.pos, Vector2Scale({away.y, -away.x}, 20.f / length)));
            // Don't push each other backwards indefinitely on a one-tile bridge.
            const float amount = (other.team == p.team && !narrow ? 1.1f : 0.45f) * (36.0f - length) / 22.0f;
            steer = Vector2Add(steer, Vector2Scale(Vector2Normalize(away), amount));
            if (Vector2DotProduct(away, delta) < 0 && length < 27) {
                steer = Vector2Add(steer, Vector2Scale({-away.y, away.x}, 0.8f / length));
            }
        }
    } else if (Vector2LengthSqr(p.vel) > 16 * 16) {
        steer = Vector2Negate(p.vel);
    }
    if (now < b.escape_until || now < b.dodge_until) steer = b.dodge;

    // A hook only pulls when it catches a solid surface. Aim at one on the route.
    if (!input.primary_pressed && !input.primary_held && !input.grappling_pressed &&
        p.mastery_charge_seconds <= 0 && !game.HasActiveGrapple(p.id) &&
        p.grappling_cooldown_remaining <= 0 && distance > 180 &&
        now >= b.dodge_until && game.GetPlayerGrapplingRangeWorld(p) > 0 && tick_ % 12 == 0) {
        const float range = game.GetPlayerGrapplingRangeWorld(p);
        const auto start = GrappleAttachmentPoint(p.pos);
        for (const auto& box : projectile_blocks_) {
            const Vector2 point{box.x + box.width / 2, box.y + box.height / 2};
            const auto ray = Vector2Subtract(point, start);
            const float span = Vector2Length(ray);
            if (span < 118 || span > range || Vector2DotProduct(Vector2Normalize(ray), steer) < 0.95f) continue;
            // Match the chain's first contact and foot-box offset. The hook
            // may cross water, but a landing on the water side of a column
            // can strand a wizard even when land is only a tile away.
            const auto hit = CollisionWorld::SegmentAabb(start, ray, box);
            if (!hit || !ClearShot(start, point, 0, true)) continue;
            const auto axis = Vector2Normalize(ray);
            const float support = game.GetPlayerCollisionSupportDistance(axis);
            const auto landing = Vector2Add(p.pos, Vector2Scale(axis, span * *hit - support));
            if (Vector2Distance(landing, b.goal.point) + 70 >= distance || game.IsOutsideArena(landing) ||
                !nav_.Reachable(p.pos, landing, 16) ||
                !nav_.Clear(Vector2Subtract(landing, Vector2Scale(axis, 26)), Vector2Subtract(landing, Vector2Scale(axis, 7))))
                continue;
            b.aim = point;
            input.grappling_pressed = true;
            break;
        }
    }
    input.move_x = steer.x;
    input.move_y = steer.y;
}
}  // namespace ai
