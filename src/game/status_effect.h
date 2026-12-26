#pragma once

#include <string>

enum class StatusEffectType {
    Regeneration = 0,
    ManaRegeneration = 1,
    Stunned = 2,
    Rooted = 3,
    RootedRecovery = 4,
    Frozen = 5,
    Burning = 6,
    ManaCrystal = 7,
    SwordHaste = 8,
    Maimed = 9,
};

struct StatusEffectInstance {
    StatusEffectType type = StatusEffectType::Regeneration;
    float remaining_seconds = 0.0f;
    float total_seconds = 0.0f;
    float magnitude_per_second = 0.0f;
    float accumulated_magnitude = 0.0f;
    bool visible = true;
    bool is_buff = false;
    int source_id = -1;
    float progress = 0.0f;
    float source_elapsed_seconds = 0.0f;
    float burn_duration_seconds = 0.0f;
    float movement_speed_multiplier = 1.0f;
    bool source_active = false;
    int origin_source_id = -1;
    int source_owner_player_id = -1;
    std::string composite_effect_id;

    // A Mana Crystal aura is bound to its source, with no countdown.
    bool IsActive() const {
        return type == StatusEffectType::ManaCrystal ? source_active : remaining_seconds > 0.0f;
    }

    float AnimationTime(float now) const {
        return type == StatusEffectType::ManaCrystal ? now : total_seconds - remaining_seconds;
    }
};
