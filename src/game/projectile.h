#pragma once

#include <string>
#include <vector>

#include <raylib.h>

#include "core/constants.h"

struct ProjectileTrailSample {
    Vector2 world = {0.0f, 0.0f};
    float age_seconds = 0.0f;
};

struct FireBoltImpactTrail {
    Vector2 impact;
    std::vector<ProjectileTrailSample> samples;
    float remaining = 1.0f;
};

struct Projectile {
    int id = -1;
    int owner_player_id = -1;
    int owner_team = 0;
    Vector2 pos = {0.0f, 0.0f};
    Vector2 vel = {0.0f, 0.0f};
    Vector2 acc = {0.0f, 0.0f};
    float drag = 0.0f;
    float radius = Constants::kFireBoltCollisionRadius;
    int damage = Constants::kProjectileDamage;
    std::string animation_key = "projectile_fire_bolt";
    float distance_to_fire_emitter = 0.0f;
    float upgrade_pause_remaining = 0.0f;
    Vector2 resume_vel = {0.0f, 0.0f};

    bool emitter_enabled = false;
    int emitter_emit_every_frames = Constants::kProjectileSmokeEmitEveryFrames;
    int emitter_frame_counter = 0;
    float lifetime_remaining = -1.0f;
    std::vector<ProjectileTrailSample> trail_samples;
    float trail_distance_accumulator = 0.0f;
    Vector2 last_trail_sample_world = {0.0f, 0.0f};
    bool has_last_trail_sample_world = false;

    bool alive = true;
};

inline void ConfigureLargeStaticFireBolt(Projectile& projectile, bool with_upgrade_pause) {
    projectile.animation_key = "fire_storm_static_large";
    projectile.radius *= Constants::kStaticFireBoltScaleMultiplier;
    projectile.resume_vel = {projectile.vel.x * Constants::kStaticFireBoltSpeedMultiplier,
                             projectile.vel.y * Constants::kStaticFireBoltSpeedMultiplier};
    if (with_upgrade_pause) {
        projectile.vel = {0.0f, 0.0f};
        projectile.upgrade_pause_remaining = Constants::kStaticFireBoltUpgradePauseSeconds;
    } else {
        projectile.vel = projectile.resume_vel;
        projectile.upgrade_pause_remaining = 0.0f;
    }
}
