#include "ai/bot_director.h"

#include <algorithm>
#include <cmath>
#include <raymath.h>

#include "core/game_app.h"

namespace ai {

void BotDirector::Evade(const GameApp& game, Brain& b, const Player& p) {
    const float now = game.state_.match.elapsed_seconds;
    if (now < b.dodge_until) return;
    const auto hitbox = game.GetPlayerCollisionRect(p);
    const Vector2 center{hitbox.x + hitbox.width / 2, hitbox.y + hitbox.height / 2};
    const float horizon = (b.skill == Skill::Easy ? 0.18f : 0.33f) + 0.16f * b.traits.dodge;
    float soonest = horizon;
    Vector2 side{};
    for (const auto& shot : game.state_.projectiles) {
        if (!shot.alive || shot.owner_team == p.team) continue;
        const auto velocity = Vector2Subtract(shot.vel, p.vel);
        const float speed2 = Vector2LengthSqr(velocity);
        if (speed2 < 1) continue;
        const auto to_player = Vector2Subtract(center, shot.pos);
        const float eta = Vector2DotProduct(to_player, velocity) / speed2;
        if (eta <= 0 || eta >= soonest || (shot.lifetime_remaining > 0 && eta > shot.lifetime_remaining)) continue;
        const auto miss = Vector2Subtract(to_player, Vector2Scale(velocity, eta));
        if (Vector2Length(miss) > shot.radius + 11.0f) continue;
        soonest = eta;
        side = Vector2Normalize({-velocity.y, velocity.x});
        if (Vector2DotProduct(side, miss) < 0) side = Vector2Negate(side);
    }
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

void BotDirector::Move(const GameApp& game, Brain& b, const Player& p, ClientInputMessage& input) {
    const float now = game.state_.match.elapsed_seconds;
    const float distance = Vector2Distance(p.pos, b.goal.point);
    const bool precise = b.goal.task == Task::Heal || b.goal.task == Task::Collect || b.goal.task == Task::Attune || b.goal.task == Task::Loot;
    const float arrive = precise ? 7.0f : 14.0f;
    // Short, clear approaches need no waypoint snapping. This also keeps up with
    // moving targets that change direction between two full path searches.
    const bool direct = distance < 96 && nav_.Clear(p.pos, b.goal.point) &&
        nav_.Danger(Vector2Lerp(p.pos, b.goal.point, 0.5f), p.team) < 1.5f;
    if (direct) {
        b.path.clear();
        b.next_path = now;
    } else if (b.revision != nav_.Revision() || now >= b.next_path ||
        Vector2DistanceSqr(b.destination, b.goal.point) > 30 * 30) {
        b.path = nav_.Path(p.pos, b.goal.point, p.team, b.traits.dodge);
        b.waypoint = 0;
        b.revision = nav_.Revision();
        b.destination = b.goal.point;
        b.next_path = now + (b.goal.task == Task::Hunt ? 0.35f : 1.1f);
        ++b.metrics.replans;
    }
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
    } else if (!b.path.empty() && !nav_.Clear(p.pos, target)) {
        target = b.path.back();
    }
    auto delta = Vector2Subtract(target, p.pos);
    const bool needs_move = distance > arrive && Vector2LengthSqr(delta) > 3 * 3;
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
            if (other.id == p.id || !other.alive) continue;
            const auto away = Vector2Subtract(p.pos, other.pos);
            const float length = Vector2Length(away);
            if (length <= 0 || length > 36) continue;
            const float amount = (other.team == p.team ? 1.1f : 0.45f) * (36.0f - length) / 22.0f;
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
    if (!input.primary_pressed && p.grappling_cooldown_remaining <= 0 && distance > 180 &&
        now >= b.dodge_until && game.GetPlayerGrapplingRangeWorld(p) > 0 && tick_ % 12 == 0) {
        const float range = game.GetPlayerGrapplingRangeWorld(p);
        for (const auto& box : projectile_blocks_) {
            const Vector2 point{box.x + box.width / 2, box.y + box.height / 2 + game.state_.map.cell_size * 0.5f};
            const auto ray = Vector2Subtract(point, p.pos);
            const float span = Vector2Length(ray);
            if (span < 118 || span > range || Vector2DotProduct(Vector2Normalize(ray), steer) < 0.95f) continue;
            const auto landing = Vector2Subtract(point, Vector2Scale(Vector2Normalize(ray), box.width / 2 + 14));
            if (Vector2Distance(landing, b.goal.point) + 70 >= distance || game.IsOutsideArena(landing) ||
                !nav_.Reachable(p.pos, landing, 20)) continue;
            b.aim = point;
            input.grappling_pressed = true;
            break;
        }
    }
    input.move_x = steer.x;
    input.move_y = steer.y;
}
}  // namespace ai
