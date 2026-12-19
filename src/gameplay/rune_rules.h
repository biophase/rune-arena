#pragma once

#include <algorithm>
#include <optional>

#include "game/player.h"

inline float GetRuneManaCost(RuneType rune_type) {
    switch (rune_type) {
        case RuneType::Fire:
            return Constants::kRuneManaCostFire;
        case RuneType::Water:
            return Constants::kRuneManaCostWater;
        case RuneType::Catalyst:
            return Constants::kRuneManaCostCatalyst;
        case RuneType::Earth:
            return Constants::kRuneManaCostEarth;
        case RuneType::FireStormDummy:
            return Constants::kRuneManaCostFireStormDummy;
        case RuneType::None:
            return 0.0f;
    }
    return 0.0f;
}

inline float GetRuneCooldownSeconds(RuneType rune_type) {
    switch (rune_type) {
        case RuneType::Fire:
            return Constants::kRuneCooldownFireSeconds;
        case RuneType::Water:
            return Constants::kRuneCooldownWaterSeconds;
        case RuneType::Catalyst:
            return Constants::kRuneCooldownCatalystSeconds;
        case RuneType::Earth:
            return Constants::kRuneCooldownEarthSeconds;
        case RuneType::FireStormDummy:
            return Constants::kRuneCooldownFireStormDummySeconds;
        case RuneType::None:
            return 0.0f;
    }
    return 0.0f;
}

inline float GetRuneActivationSeconds(RuneType rune_type) {
    switch (rune_type) {
        case RuneType::Fire:
            return Constants::kRuneActivationFireSeconds;
        case RuneType::Water:
            return Constants::kRuneActivationWaterSeconds;
        case RuneType::Catalyst:
            return Constants::kRuneActivationCatalystSeconds;
        case RuneType::Earth:
            return Constants::kRuneActivationEarthSeconds;
        case RuneType::FireStormDummy:
            return Constants::kRuneActivationFireStormDummySeconds;
        case RuneType::None:
            return 0.0f;
    }
    return 0.0f;
}

inline const std::array<RuneType, 5>& GetAllCastableRuneTypes() {
    static const std::array<RuneType, 5> kRunes = {
        RuneType::Fire,
        RuneType::Water,
        RuneType::Catalyst,
        RuneType::Earth,
        RuneType::FireStormDummy,
    };
    return kRunes;
}

inline size_t GetRuneCooldownIndex(RuneType rune_type) {
    switch (rune_type) {
        case RuneType::Fire:
            return 0;
        case RuneType::Water:
            return 1;
        case RuneType::Catalyst:
            return 2;
        case RuneType::Earth:
            return 3;
        case RuneType::FireStormDummy:
            return 4;
        case RuneType::None:
            break;
    }
    return 0;
}

inline bool RuneUsesCharges(RuneType rune_type) {
    return rune_type == RuneType::Catalyst;
}

inline int GetInitialRuneCharges(RuneType rune_type) {
    switch (rune_type) {
        case RuneType::Catalyst:
            return 0;
        case RuneType::Fire:
        case RuneType::Water:
        case RuneType::Earth:
        case RuneType::FireStormDummy:
        case RuneType::None:
            return 0;
    }
    return 0;
}

inline const char* GetRuneChargePickupObjectId(RuneType rune_type) {
    switch (rune_type) {
        case RuneType::Catalyst:
            return "catalyst_charge_pickup";
        case RuneType::Fire:
        case RuneType::Water:
        case RuneType::Earth:
        case RuneType::FireStormDummy:
        case RuneType::None:
            return nullptr;
    }
    return nullptr;
}

inline std::optional<RuneType> GetRuneTypeForChargePickupPrototype(const std::string& prototype_id) {
    if (prototype_id == "catalyst_charge_pickup") {
        return RuneType::Catalyst;
    }
    return std::nullopt;
}

inline int GetPlayerRuneChargeCount(const Player& player, RuneType rune_type) {
    if (rune_type == RuneType::None || !RuneUsesCharges(rune_type)) {
        return 0;
    }
    return player.rune_charge_counts[GetRuneCooldownIndex(rune_type)];
}

inline int GetMaxRuneCharges(RuneType rune_type) {
    switch (rune_type) {
        case RuneType::Catalyst:
            return Constants::kCatalystChargeMaxHeld;
        case RuneType::Fire:
        case RuneType::Water:
        case RuneType::Earth:
        case RuneType::FireStormDummy:
        case RuneType::None:
            return 0;
    }
    return 0;
}

inline void SetPlayerRuneChargeCount(Player& player, RuneType rune_type, int count) {
    if (rune_type == RuneType::None || !RuneUsesCharges(rune_type)) {
        return;
    }
    player.rune_charge_counts[GetRuneCooldownIndex(rune_type)] =
        std::clamp(count, 0, std::max(0, GetMaxRuneCharges(rune_type)));
}

inline float GetPlayerRuneCooldownRemaining(const Player& player, RuneType rune_type) {
    if (rune_type == RuneType::None) {
        return 0.0f;
    }
    return player.rune_cooldown_remaining[GetRuneCooldownIndex(rune_type)];
}

inline float GetPlayerRuneCooldownTotal(const Player& player, RuneType rune_type) {
    if (rune_type == RuneType::None) {
        return 0.0f;
    }
    return player.rune_cooldown_total[GetRuneCooldownIndex(rune_type)];
}

inline void SetPlayerRuneCooldown(Player& player, RuneType rune_type, float remaining, float total) {
    if (rune_type == RuneType::None) {
        return;
    }
    const size_t index = GetRuneCooldownIndex(rune_type);
    player.rune_cooldown_remaining[index] = remaining;
    player.rune_cooldown_total[index] = total;
}

inline void ApplyRuneCooldownsAfterCast(Player& player, RuneType selected_rune_type) {
    const float selected_cooldown = GetRuneCooldownSeconds(selected_rune_type);
    for (RuneType rune_type : GetAllCastableRuneTypes()) {
        if (rune_type == selected_rune_type) {
            SetPlayerRuneCooldown(player, rune_type, selected_cooldown, selected_cooldown);
            continue;
        }

        const float clamped_remaining =
            std::max(GetPlayerRuneCooldownRemaining(player, rune_type), Constants::kRuneMinCrossCooldownSeconds);
        const float clamped_total =
            std::max(GetPlayerRuneCooldownTotal(player, rune_type), Constants::kRuneMinCrossCooldownSeconds);
        SetPlayerRuneCooldown(player, rune_type, clamped_remaining, clamped_total);
    }
}
