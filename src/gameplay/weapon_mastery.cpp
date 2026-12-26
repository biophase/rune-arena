#include "core/game_app.h"

#include <algorithm>
#include <cmath>
#include <random>
#include <raymath.h>

#include "collision/collision_world.h"
#include "gameplay/action_intent.h"
#include "gameplay/weapon_mastery.h"

MasteryAction ReadyWeaponMastery(const Player& player, const EquipmentRegistry& equipment, const GameState& state) {
    if (!player.weapon_mastery || !player.alive || player.inventory_mode || player.rune_placing_mode ||
        player.melee_cooldown_remaining > 0 || player.mastery_cooldown_remaining > 0 ||
        player.melee_active_remaining > 0) return MasteryAction::None;
    const auto* attack = equipment.ResolvePrimaryAttack(player);
    if (!attack || attack->mastery_cooldown_seconds <= 0) return MasteryAction::None;
    for (const auto& status : player.status_effects) {
        if (status.type == StatusEffectType::Stunned && status.remaining_seconds > 0) return MasteryAction::None;
    }
    for (const auto& hook : state.grappling_hooks) {
        if (hook.alive && (hook.owner_player_id == player.id || hook.PulledPlayerId() == player.id))
            return MasteryAction::None;
    }
    if (attack->mastery == MasteryAction::ReelIn) {
        const auto* mobility = equipment.ResolveMobility(player);
        if (!mobility || mobility->kind != EquipmentActionKind::GrapplingHook) return MasteryAction::WideSwing;
    }
    return attack->mastery;
}

void GameApp::ApplyMaimed(Player& target, int attacker_id) {
    auto& effects = target.status_effects;
    auto it = std::find_if(effects.begin(), effects.end(), [](const auto& effect) {
        return effect.type == StatusEffectType::Maimed;
    });
    auto& status = it == effects.end() ? effects.emplace_back() : *it;
    status.type = StatusEffectType::Maimed;
    status.remaining_seconds = status.total_seconds = mastery::kMaimSeconds;
    status.movement_speed_multiplier = mastery::kMaimSpeed;
    status.source_owner_player_id = attacker_id;
}

// Only the authoritative walk and dash paths contribute. Chain pulls, knockback,
// teleports and client reconciliation cannot inflict extra damage.
void GameApp::DamageMaimedMovement(Player& player, Vector2 start) {
    for (auto& status : player.status_effects) {
        if (status.type != StatusEffectType::Maimed || !status.IsActive()) continue;
        status.accumulated_magnitude += Vector2Distance(start, player.pos) *
                                        mastery::kMaimDamagePerTile / state_.map.cell_size;
        const int damage = int(status.accumulated_magnitude);
        if (damage > 0) {
            status.accumulated_magnitude -= damage;
            ApplyDamageToPlayer(player, status.source_owner_player_id, damage, "maimed", true,
                                player.pos, DamageApplicationOptions{false});
        }
        return; // Death can clear status_effects.
    }
}

void GameApp::UpdatePrimaryAttack(Player& player, const ActionIntent& intent, float dt) {
    if (player.mastery_strike != MasteryAction::None) return;
    const bool charging = player.mastery_charge_seconds > 0.0f;
    if (!intent.primary_pressed && !charging) return;

    const AttackProfile* attack = GetPrimaryAttack(player);
    const auto special = ReadyWeaponMastery(player, equipment_registry_, state_);
    const bool can_charge = special != MasteryAction::None;
    if (charging && !can_charge) {
        player.mastery_charge_seconds = 0.0f;
        return;
    }
    if (can_charge && intent.primary_held) {
        if (!charging) {
            player.mastery_press_seq = intent.remote_action_seq;
            player.mastery_charge_seconds = intent.observed_hold_ticks * dt;
        }
        player.mastery_charge_seconds = std::min(player.mastery_charge_seconds + dt, Constants::kMasteryChargeSeconds);
        // The 90th 60 Hz tick can fall a microsecond short in single precision.
        if (!player.MasteryCharged() && player.mastery_charge_seconds + 0.00001f >= Constants::kMasteryChargeSeconds) {
            player.mastery_charge_seconds = Constants::kMasteryChargeSeconds;
        }
        return;
    }

    // Only the release of a fully charged attack spends mastery. Short taps
    // swing once, as do presses with no special available for this loadout.
    bool release = player.MasteryCharged();
    if (charging && player.mastery_press_seq >= 0 && intent.remote_action_seq >= 0) {
        // Both button edges use the client's fixed-step input sequence. Bound
        // jitter compensation by the time the host actually saw a legal hold.
        // Eligibility and cancellations are still checked on every host tick.
        constexpr int required = int(Constants::kMasteryChargeSeconds * Constants::kTicksPerSecond + .5f);
        constexpr int max_credit = Constants::kTicksPerSecond / 5;
        const int observed = int(player.mastery_charge_seconds * Constants::kTicksPerSecond + .5f);
        const int held = intent.remote_action_seq - player.mastery_press_seq;
        release = held >= required && observed + max_credit >= required;
    }
    if (release && special == MasteryAction::ReelIn) {
        TryStartGrapplingHook(player, intent.aim_world, GrappleTrigger::WeaponMastery);
        player.mastery_charge_seconds = 0.0f;
        return;
    }
    player.mastery_charge_seconds = 0.0f;
    if (!attack || attack->kind != EquipmentActionKind::Melee || player.melee_cooldown_remaining > 0.0f) return;
    player.RevealAction();
    if (auto* stats = bot_director_.Stats(player.id)) ++stats->swings;
    if (release) {
        if (auto* stats = bot_director_.Stats(player.id))
            ++stats->mastery[special == MasteryAction::SwordDash ? "dash" :
                             special == MasteryAction::HeavyStrike ? "heavy" : "wide"];
        player.mastery_strike = special;
        player.mastery_cooldown_remaining = player.mastery_cooldown_total = attack->mastery_cooldown_seconds;
        player.melee_cooldown_remaining = 0;
        if (special == MasteryAction::SwordDash) {
            const float distance = state_.map.cell_size * Constants::kSwordDashTiles;
            // Also clip the blade's reach at the first blocker, so a stopped
            // dash can't damage an enemy on the other side of a wall.
            const auto* shape = hit_shape_library_.FindById(attack->hit_shape_id);
            const float reach = shape ? Vector2Length(shape->center) + shape->radius : attack->range;
            player.dash_clearance = SwordDashClearance(player, distance + reach);
            player.dash_start = player.dash_previous = player.pos;
            player.dash_end = Vector2Add(player.pos, Vector2Scale(player.aim_dir,
                                                                std::min(distance, player.dash_clearance)));
            player.vel = {};
        }
    } else {
        player.melee_cooldown_remaining = attack->cooldown_seconds;
    }
    player.last_swing = {state_.match.elapsed_seconds, player.aim_dir.x, player.aim_dir.y,
                         player.mastery_strike, player.weapon_slots[0]};
    player.melee_profile_id = attack->id;
    player.staff_wave_pending = attack->family_type == "magic_wave" && player.weapon_slots[0] == "staff_item";
    player.melee_active_remaining = attack->active_window_seconds;
    player.melee_hit_target_ids.clear();
    player.melee_hit_object_ids.clear();
    player.action_state = attack->action_state;
    PlayMeleeSwingSfx(attack, player.pos);
}

float GameApp::SwordDashClearance(const Player& player, float max_distance) const {
    const auto& map = state_.map;
    if (map.cell_size <= 0 || max_distance <= 0) return 0;
    const float size = float(map.cell_size);
    const Vector2 delta = Vector2Scale(player.aim_dir, max_distance);
    const Vector2 end = Vector2Add(player.pos, delta);
    constexpr float hx = Constants::kPlayerHitboxWidth * .5f;
    constexpr float hy = Constants::kPlayerHitboxHeight * .5f;
    float fraction = 1.f;
    const auto check = [&](Rectangle bounds, Vector2 origin) {
        // Sweep the full box. Allow tangential motion along an edge we touch.
        constexpr float inset = .001f;
        const Rectangle expanded{bounds.x - hx + inset, bounds.y - hy + inset,
                                 bounds.width + 2 * (hx - inset), bounds.height + 2 * (hy - inset)};
        if (const auto t = CollisionWorld::SegmentAabb(origin, delta, expanded)) {
            fraction = std::min(fraction, *t);
        }
    };
    const auto limit = [&](float p, float d, float half, float extent) {
        if (d > 0) fraction = std::min(fraction, (extent - half - p) / d);
        if (d < 0) fraction = std::min(fraction, (half - p) / d);
    };
    limit(player.pos.x, delta.x, hx, map.width * size);
    limit(player.pos.y, delta.y, hy, map.height * size);

    // Terrain uses the character origin, while props and ice use the foot box.
    const int left = int(std::min(player.pos.x, end.x) / size) - 1;
    const int right = int(std::max(player.pos.x, end.x) / size) + 1;
    const int top = int(std::min(player.pos.y, end.y) / size) - 1;
    const int bottom = int(std::max(player.pos.y, end.y) / size) + 1;
    for (int y = top; y <= bottom; ++y) {
        for (int x = left; x <= right; ++x) {
            if (map.GetTile({x, y}) == TileType::Water)
                check(CollisionWorld::TerrainCellBounds({x, y}, map.cell_size), player.pos);
        }
    }
    const Vector2 feet{player.pos.x, player.pos.y + Constants::kPlayerHitboxOffsetY};
    for (const auto& wall : state_.ice_walls) {
        if (wall.alive && wall.state == IceWallState::Active)
            check({wall.cell.x * size, wall.cell.y * size, size, size}, feet);
    }
    for (const auto& object : state_.map_objects) {
        if (object.alive && object.collision_enabled && !object.walkable)
            check(GetMapObjectCollisionAabb(object, FindObjectPrototype(object.prototype_id)), feet);
    }
    return fraction < 1.f ? std::max(0.f, fraction * max_distance - .01f) : max_distance;
}

void GameApp::AdvanceSwordDash(Player& player, float elapsed) {
    player.dash_previous = player.pos;
    const auto sample = SampleSpriteTeleport(player.dash_start, player.dash_end, elapsed, Constants::kSwordDashSeconds);
    player.pos = sample.center;
    player.vel = {};
    // A wall may have formed since launch. Finish at this obstruction,
    // without teleporting through it on the next tick.
    ResolvePlayerVsIceWallsLocal(player);
    ResolvePlayerVsMapObjects(player);
    if (Vector2DistanceSqr(sample.center, player.pos) > .0001f) {
        player.dash_start = player.dash_end = player.pos;
        player.dash_clearance = 0.f;
    }
}

void GameApp::SpawnHeavyStrikeDebris(Vector2 center, float radius, int player_id) {
    if (headless_ || state_.map.cell_size <= 0) return;
    // Sample one jittered spiral over the hit circle on each machine. No
    // networked debris and no changes to the host's gameplay random sequence.
    const auto tile = WorldToCell(center);
    std::mt19937 rng(unsigned(player_id) ^ (unsigned(tile.x) * 73856093u) ^ (unsigned(tile.y) * 19349663u));
    const auto unit = [&]() { return (rng() >> 8) * (1.f / 16777216.f); };
    constexpr int count = 54;
    const float phase = unit() * 2 * PI;
    for (int i = 0; i < count; ++i) {
        const float fraction = std::sqrt((i + unit()) / count);
        const float angle = phase + 2.39996323f * i + .47f * unit();
        const Vector2 outward{std::cos(angle), std::sin(angle)};
        const auto origin = Vector2Add(center, Vector2Scale(outward, fraction * radius));
        const auto terrain = state_.map.GetTile(WorldToCell(origin));
        if (terrain == TileType::Water || terrain == TileType::Unknown) continue;

        auto& fragment = state_.particles.emplace_back();
        fragment.animation_key = terrain == TileType::StoneTiles ? "heavy_strike_stone"
                                 : unit() < .43f ? "heavy_strike_grass" : "heavy_strike_soil";
        fragment.fixed_frame = int(unit() * 4);
        fragment.pos = origin;
        fragment.vel = Vector2Scale(outward, 14.f + 36.f * unit());
        fragment.size = 24.f + 12.f * unit();
        fragment.alpha = 255;
        fragment.age_seconds = -.08f * fraction * fraction;
        fragment.use_visual_z = true;
        fragment.visual_z_velocity = (142.f + 120.f * unit()) * (1.f - .24f * fraction);
        fragment.gravity = 630.f;
        fragment.rotation_degrees = unit() * 360.f;
        fragment.spin_degrees_per_second = (unit() < .5f ? -1.f : 1.f) * (120.f + unit() * 380.f);
    }
}
