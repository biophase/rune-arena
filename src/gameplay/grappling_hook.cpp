#include "core/game_app.h"

#include <algorithm>
#include <cmath>

#include <raymath.h>

#include "collision/collision_world.h"
#include "gameplay/weapon_mastery.h"

namespace {

using Target = GrapplingHookLatchTargetType;
using Mode = GrapplingHookMode;
using Phase = GrapplingHookPhase;

// Intersect just this tick's swept segment. A moving wizard may enter or
// leave the line of fire after launch. A solid wins ties at its surface.
struct Contact {
    Target type = Target::None;
    int id = -1;
    GridCoord cell = {};
    float fraction = 1.0f;

    void Consider(Vector2 start, Vector2 delta, Rectangle bounds, Target candidate, int candidate_id,
                  GridCoord candidate_cell = {}) {
        const auto enter = CollisionWorld::SegmentAabb(start, delta, bounds);
        if (!enter || (type != Target::None && *enter >= fraction)) return;
        *this = {candidate, candidate_id, candidate_cell, *enter};
    }
};

bool CanAnchor(const MapObjectInstance& object) {
    return object.alive && object.stops_projectiles && object.collision_enabled;
}

bool CanAnchor(const IceWallPiece& wall) {
    return wall.alive && wall.state != IceWallState::Dying;
}

}  // namespace

bool GameApp::IsPlayerBeingPulled(int player_id) const {
    return player_id >= 0 && std::any_of(state_.grappling_hooks.begin(), state_.grappling_hooks.end(),
                                        [&](const GrapplingHook& hook) { return hook.PulledPlayerId() == player_id; });
}

bool GameApp::HasActiveGrapple(int player_id) const {
    return std::any_of(state_.grappling_hooks.begin(), state_.grappling_hooks.end(),
                       [&](const GrapplingHook& hook) { return hook.alive && hook.owner_player_id == player_id; });
}

bool GameApp::TryStartGrapplingHook(Player& player, Vector2 target_world, GrappleTrigger trigger) {
    const bool reel_in = trigger == GrappleTrigger::WeaponMastery;
    const MobilityProfile* mobility = GetEquippedMobility(player);
    const AttackProfile* attack = GetPrimaryAttack(player);
    if (!player.alive || player.mastery_strike != MasteryAction::None ||
        !mobility || mobility->kind != EquipmentActionKind::GrapplingHook ||
        IsPlayerBeingPulled(player.id) || HasActiveGrapple(player.id)) return false;
    if (reel_in) {
        if (!player.MasteryCharged() ||
            ReadyWeaponMastery(player, equipment_registry_, state_) != MasteryAction::ReelIn) return false;
    } else if (player.grappling_cooldown_remaining > 0.0f) {
        return false;
    }

    const Vector2 start = GrappleAttachmentPoint(player.pos);
    Vector2 direction = Vector2Subtract(target_world, start);
    if (Vector2LengthSqr(direction) < 0.0001f) direction = {1.0f, 0.0f};
    direction = Vector2Normalize(direction);
    const float range = GetPlayerGrapplingRangeWorld(player);

    GrapplingHook hook;
    hook.id = IsSimulationHost() ? state_.next_entity_id++ : next_predicted_entity_id_--;
    hook.owner_player_id = player.id;
    hook.owner_team = player.team;
    hook.head_pos = start;
    hook.target_pos = Vector2Add(start, Vector2Scale(direction, range));
    hook.max_pull_duration_seconds = range / Constants::kGrapplingHookPullSpeed;
    hook.pull_distance_remaining = range;
    if (attack && attack->family_type == "tide_hook") {
        player.RevealAction();
        hook.mode = reel_in ? Mode::ReelIn : Mode::TideHook;
        hook.contact_damage = attack->damage;
    }

    if (reel_in) {
        if (auto* stats = bot_director_.Stats(player.id)) ++stats->mastery["reel"];
        player.mastery_cooldown_remaining = player.mastery_cooldown_total = attack->mastery_cooldown_seconds;
        player.melee_cooldown_remaining = 0.0f;
    } else {
        player.grappling_cooldown_remaining = player.grappling_cooldown_total = mobility->cooldown_seconds;
    }
    player.mastery_charge_seconds = 0.0f;
    player.rune_placing_mode = false;
    player.inventory_mode = false;
    state_.grappling_hooks.push_back(hook);
    // Predicted throws get their sound from the first authoritative snapshot.
    if (IsSimulationHost()) PlaySfxIfVisible(sfx_grappling_throw_.sound, sfx_grappling_throw_.loaded, player.pos);
    return true;
}

void GameApp::AdvanceGrapplingHead(GrapplingHook& hook, const Player& owner, float dt) {
    const Vector2 remaining = Vector2Subtract(hook.target_pos, hook.head_pos);
    const float distance = Vector2Length(remaining);
    const Vector2 direction = Vector2Normalize(remaining);
    const float step = std::min(distance, Constants::kGrapplingHookFireSpeed * dt);
    const Vector2 delta = Vector2Scale(direction, step);
    Contact hit;
    const float size = static_cast<float>(state_.map.cell_size);
    for (const auto& wall : state_.ice_walls) {
        if (!CanAnchor(wall)) continue;
        hit.Consider(hook.head_pos, delta, {wall.cell.x * size, wall.cell.y * size, size, size},
                     Target::IceWall, wall.id, wall.cell);
    }
    for (const auto& object : state_.map_objects) {
        if (!CanAnchor(object)) continue;
        const Rectangle bounds = GetMapObjectCollisionAabb(object, FindObjectPrototype(object.prototype_id));
        hit.Consider(hook.head_pos, delta, bounds, Target::MapObject, object.id, object.cell);
    }
    if (hook.mode != Mode::Standard) {
        for (const auto& player : state_.players) {
            if (!player.alive || player.id == owner.id) continue;
            // A hidden opponent's network position is only a rustle hint.
            if (!IsSimulationHost() && player.NotVisibleTo(state_.LocalTeam())) continue;
            const Rectangle box = GetPlayerCollisionRect(player);
            constexpr float r = Constants::kTideHookContactRadius;
            hit.Consider(hook.head_pos, delta, {box.x - r, box.y - r, box.width + 2 * r, box.height + 2 * r},
                         Target::Player, player.id);
        }
    }

    hook.head_pos = Vector2Add(hook.head_pos, Vector2Scale(delta, hit.fraction));
    if (hit.type == Target::None) {
        if (distance <= step) hook.phase = Phase::Retracting;
        return;
    }
    if (hit.type == Target::Player) {
        // Clients may predict the head stopping, but only the host deals damage and chooses the mover.
        if (!IsSimulationHost()) return;
        Player* target = FindPlayerById(hit.id);
        if (target->team != hook.owner_team) {
            const bool hit_enemy = ApplyDamageToPlayer(*target, owner.id, hook.contact_damage, "tide_hook", true, owner.pos);
            if (hit_enemy && hook.mode == Mode::ReelIn) {
                if (auto* stats = bot_director_.Stats(owner.id)) ++stats->mastery["reel_hits"];
            }
            if (hit_enemy && target->alive && hook.mode == Mode::ReelIn) ApplyMaimed(*target, owner.id);
        }
        const int mover_id = hook.mode == Mode::ReelIn ? hit.id : owner.id;
        if (!target->alive || IsPlayerBeingPulled(mover_id)) {
            hook.phase = Phase::Retracting;
            return;
        }
        hook.head_pos = GrappleAttachmentPoint(target->pos);
    } else {
        // A rooted enemy still takes contact damage. Scenery is only an
        // anchor, and a unit destroyed by this hit cannot support the tether.
        if (hit.type == Target::MapObject && hook.contact_damage > 0 && IsSimulationHost()) {
            const auto* object = FindMapObjectById(hit.id);
            if (object && object->type == ObjectType::Unit && object->owner_team != hook.owner_team) {
                ApplyObjectDamage(hit.id, hook.contact_damage, owner.id, "tide_hook", hook.head_pos);
                if (!object->alive) {
                    hook.phase = Phase::Retracting;
                    return;
                }
            }
        }
        // The special can be intercepted by a solid, but can never reel in a fixed object.
        if (hook.mode == Mode::ReelIn || IsPlayerBeingPulled(owner.id)) {
            hook.phase = Phase::Retracting;
            return;
        }
        const float support = GetPlayerCollisionSupportDistance(direction);
        hook.pull_destination = Vector2Subtract(hook.head_pos, Vector2Scale(direction, support));
        hook.pull_destination.y -= Constants::kPlayerHitboxOffsetY;
    }
    hook.latch_target_type = hit.type;
    hook.latch_target_id = hit.id;
    hook.latch_cell = hit.cell;
    hook.latch_point = hook.head_pos;
    hook.latched = true;
    hook.phase = Phase::Pulling;
    if (hook.id >= 0) PlaySfxIfVisible(sfx_grappling_latch_.sound, sfx_grappling_latch_.loaded, hook.latch_point);
}

// Returns true while there is still a valid, reachable pull to simulate.
bool GameApp::AdvanceGrapplingPull(GrapplingHook& hook, Player& mover, const Player& owner, float dt) {
    if (hook.latch_target_type == Target::IceWall) {
        if (std::none_of(state_.ice_walls.begin(), state_.ice_walls.end(), [&](const IceWallPiece& wall) {
                return wall.id == hook.latch_target_id && CanAnchor(wall);
            })) return false;
    } else if (hook.latch_target_type == Target::MapObject) {
        if (std::none_of(state_.map_objects.begin(), state_.map_objects.end(), [&](const MapObjectInstance& object) {
                return object.id == hook.latch_target_id && CanAnchor(object);
            })) return false;
    } else if (hook.latch_target_type == Target::Player) {
        const Player* target = FindPlayerById(hook.latch_target_id);
        if (!target || !target->alive) return false;
        hook.head_pos = hook.latch_point = GrappleAttachmentPoint(target->pos);
        const Player& anchor = hook.mode == Mode::ReelIn ? owner : *target;
        const Vector2 delta = Vector2Subtract(anchor.pos, mover.pos);
        const Vector2 dir = Vector2Normalize(delta);
        // Stop with the two foot boxes just touching, including on diagonals.
        const float gap = 2.0f * GetPlayerCollisionSupportDistance(dir);
        if (Vector2LengthSqr(delta) <= gap * gap) return false;
        hook.pull_destination = Vector2Subtract(anchor.pos, Vector2Scale(dir, gap));
    } else {
        return false;
    }

    mover.vel = {};
    mover.rune_placing_mode = false;
    if (mover.id == state_.local_player_id && mover.inventory_mode) CloseLocalInventoryUi();
    mover.inventory_mode = false;
    mover.mastery_charge_seconds = 0.0f;
    mover.melee_active_remaining = 0.0f;
    mover.mastery_strike = MasteryAction::None;
    const float available = std::min(dt, hook.max_pull_duration_seconds - hook.pull_elapsed_seconds);
    const Vector2 remaining = Vector2Subtract(hook.pull_destination, mover.pos);
    const float distance = Vector2Length(remaining);
    const float step = std::min({distance, hook.pull_distance_remaining, Constants::kGrapplingHookPullSpeed * available});
    if (step <= 0.0001f) return false;
    const Vector2 previous = mover.pos;
    const Vector2 direction = Vector2Normalize(remaining);
    mover.pos = Vector2Add(previous, Vector2Scale(direction, step));
    CollisionWorld::ResolvePlayerVsWorldLocal(state_.map, mover, false);
    ResolvePlayerVsMapObjects(mover);
    ResolvePlayerVsIceWallsLocal(mover);
    if (hook.mode == Mode::ReelIn) hook.head_pos = hook.latch_point = GrappleAttachmentPoint(mover.pos);
    hook.pull_elapsed_seconds += available;
    hook.pull_distance_remaining = std::max(0.0f, hook.pull_distance_remaining - Vector2Distance(previous, mover.pos));
    const bool blocked = Vector2DotProduct(Vector2Subtract(mover.pos, previous), direction) <= 0.0001f;
    return !blocked && step < distance && hook.pull_distance_remaining > 0.0001f &&
           hook.pull_elapsed_seconds < hook.max_pull_duration_seconds;
}

void GameApp::UpdateGrapplingHooks(float dt) {
    for (auto& hook : state_.grappling_hooks) {
        if (!hook.alive) continue;
        const bool pulling = hook.phase == Phase::Pulling;
        // A remote thrower's special can move the local client. Never simulate someone
        // else's movement on this client, even when it owns the chain.
        if (!IsSimulationHost() && (pulling ? hook.PulledPlayerId() : hook.owner_player_id) != state_.local_player_id) {
            continue;
        }
        // Wait for the host's movement while a player anchor is concealed.
        // A rustle can be a whole tile away from the actual point of contact.
        if (pulling && !IsSimulationHost() && !IsGrappleVisible(hook, state_.LocalTeam())) continue;
        hook.animation_time += dt;
        Player* owner = FindPlayerById(hook.owner_player_id);
        if (pulling) {
            Player* mover = FindPlayerById(hook.PulledPlayerId());
            hook.alive = owner && owner->alive && mover && mover->alive && AdvanceGrapplingPull(hook, *mover, *owner, dt);
            if (!hook.alive && mover && mover->alive) {
                // Leaving the tether over water (including a vanished anchor or a spent
                // budget) needs the same shore resolution as a successful landing.
                mover->vel = {};
                CollisionWorld::ResolvePlayerVsWorld(state_.map, *mover);
                ResolvePlayerVsMapObjects(*mover);
                ResolvePlayerVsIceWalls(*mover);
            }
        } else if (!owner || !owner->alive) {
            hook.alive = false;
        } else if (hook.phase == Phase::Firing) {
            AdvanceGrapplingHead(hook, *owner, dt);
        } else {
            const Vector2 delta = Vector2Subtract(GrappleAttachmentPoint(owner->pos), hook.head_pos);
            const float step = Constants::kGrapplingHookFireSpeed * Constants::kGrapplingHookRetractSpeedMultiplier * dt;
            if (Vector2LengthSqr(delta) <= step * step) {
                hook.alive = false;
            } else {
                hook.head_pos = Vector2Add(hook.head_pos, Vector2Scale(Vector2Normalize(delta), step));
            }
        }
    }
    state_.grappling_hooks.erase(
        std::remove_if(state_.grappling_hooks.begin(), state_.grappling_hooks.end(),
                       [](const GrapplingHook& hook) { return !hook.alive; }),
        state_.grappling_hooks.end());
}
