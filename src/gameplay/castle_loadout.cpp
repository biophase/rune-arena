#include "core/game_app.h"

#include <algorithm>
#include <cmath>

#include "gameplay/rune_rules.h"

bool GameApp::IsCastleEquippableRune(RuneType rune_type) const {
    return GetRuneRequiredCastleLevel(rune_type) > 0;
}

int GameApp::GetRuneRequiredCastleLevel(RuneType rune_type) const {
    switch (rune_type) {
        case RuneType::Fire:
        case RuneType::Water:
            return 1;
        case RuneType::Earth:
        case RuneType::Arcane:
            return 2;
        case RuneType::Catalyst:
        case RuneType::FireStormDummy:
        case RuneType::None:
            return 0;
    }
    return 0;
}

int GameApp::GetCastleLoadoutCapacity(int castle_level) const {
    if (castle_level <= 1) {
        return 1;
    }
    if (castle_level == 2) {
        return 2;
    }
    return 3;
}

int GameApp::GetUsedCastleLoadoutPoints(const Player& player) const {
    const auto runes = std::count_if(player.rune_slots.begin(), player.rune_slots.end(),
                                     [&](RuneType rune) { return IsCastleEquippableRune(rune); });
    const bool dragging_rune = player.ui_dragging_slot && player.ui_drag_source_family == SlotFamily::Rune &&
                               IsCastleEquippableRune(player.ui_drag_rune_type);
    return static_cast<int>(runes) + (dragging_rune ? 1 : 0) + (player.weapon_mastery ? 1 : 0) +
           player.stat_upgrades.Points();
}

void Player::SetStatUpgrades(StatUpgrades upgrades) {
    // Keep the same fraction of each resource. Swapping skills at the castle
    // must not refill an injured wizard or grant mana after spending it.
    const int old_hp_cap = MaxHp();
    const float old_mana_cap = max_mana;
    const int mana_change = int(upgrades.mana) - int(stat_upgrades.mana);
    stat_upgrades = upgrades;
    if (MaxHp() != old_hp_cap && hp > 0) {
        hp = std::clamp(int(std::lround(double(hp) * MaxHp() / old_hp_cap)), 1, MaxHp());
    }
    if (mana_change != 0) {
        max_mana += mana_change * Constants::kCastleManaBonus;
        mana = std::clamp(mana / old_mana_cap, 0.f, 1.f) * max_mana;
    }
}

bool GameApp::SetCastleStatUpgrades(Player& player, StatUpgrades upgrades) {
    const CastleState* castle = GetAlliedCastleForPlayer(player);
    if (!player.alive || !castle || !IsPlayerWithinCastleRange(player, *castle) ||
        player.stat_upgrades == upgrades || (upgrades.Points() && castle->level < Constants::kCastleStatUnlockLevel))
        return false;
    const int other_points = GetUsedCastleLoadoutPoints(player) - player.stat_upgrades.Points();
    if (other_points + upgrades.Points() > GetCastleLoadoutCapacity(castle->level)) return false;
    player.SetStatUpgrades(upgrades);
    return true;
}

bool GameApp::UnequipCastleLoadout(Player& player) {
    const CastleState* castle = GetAlliedCastleForPlayer(player);
    if (!player.alive || !castle || !IsPlayerWithinCastleRange(player, *castle) ||
        player.ui_dragging_slot || !GetUsedCastleLoadoutPoints(player)) return false;
    player.rune_slots.fill(RuneType::None);
    player.weapon_mastery = false;
    player.mastery_charge_seconds = 0;
    player.SetStatUpgrades({});
    NormalizePlayerRuneLoadout(player); // Restores the permanent Catalyst slot.
    return true;
}

bool GameApp::SetCastleWeaponMastery(Player& player, bool equipped) {
    const CastleState* castle = GetAlliedCastleForPlayer(player);
    if (!player.alive || !castle || !IsPlayerWithinCastleRange(player, *castle) ||
        player.weapon_mastery == equipped ||
        (equipped && GetUsedCastleLoadoutPoints(player) >= GetCastleLoadoutCapacity(castle->level))) {
        return false;
    }
    player.weapon_mastery = equipped;
    player.mastery_charge_seconds = 0.0f;
    return true;
}

void GameApp::NormalizePlayerRuneLoadout(Player& player) const {
    std::array<RuneType, 4> normalized = {RuneType::None, RuneType::None, RuneType::Catalyst, RuneType::None};
    int insert_index = 0;
    for (RuneType rune_type : player.rune_slots) {
        if (!IsCastleEquippableRune(rune_type)) {
            continue;
        }
        while (insert_index == 2) {
            ++insert_index;
        }
        if (insert_index >= static_cast<int>(normalized.size())) {
            break;
        }
        normalized[static_cast<size_t>(insert_index)] = rune_type;
        ++insert_index;
    }
    player.rune_slots = normalized;
    if (player.selected_rune_slot < 0 || player.selected_rune_slot >= static_cast<int>(player.rune_slots.size())) {
        player.selected_rune_slot = 2;
    }
    if (!IsCastleManagedRuneSlot(player.selected_rune_slot) &&
        player.rune_slots[static_cast<size_t>(player.selected_rune_slot)] != RuneType::Catalyst) {
        player.selected_rune_slot = 2;
    }
    player.selected_rune_type = player.rune_slots[static_cast<size_t>(player.selected_rune_slot)];
    player.rune_placing_mode = !player.inventory_mode && player.selected_rune_type != RuneType::None &&
                               GetPlayerRuneCooldownRemaining(player, player.selected_rune_type) <= 0.0f &&
                               player.mana >= GetRuneManaCost(player.selected_rune_type);
}

bool GameApp::EquipRuneToCastleLoadout(Player& player, RuneType rune_type, int castle_level) {
    if (!IsCastleEquippableRune(rune_type) || castle_level < GetRuneRequiredCastleLevel(rune_type)) {
        return false;
    }
    if (std::find(player.rune_slots.begin(), player.rune_slots.end(), rune_type) != player.rune_slots.end()) {
        return false;
    }
    if (GetUsedCastleLoadoutPoints(player) >= GetCastleLoadoutCapacity(castle_level)) {
        return false;
    }
    for (int slot_index : {0, 1, 3}) {
        if (player.rune_slots[static_cast<size_t>(slot_index)] == RuneType::None) {
            player.rune_slots[static_cast<size_t>(slot_index)] = rune_type;
            NormalizePlayerRuneLoadout(player);
            return true;
        }
    }
    return false;
}

bool GameApp::UnequipRuneFromCastleLoadout(Player& player, RuneType rune_type) {
    bool removed = false;
    for (RuneType& slot_rune : player.rune_slots) {
        if (slot_rune == rune_type && IsCastleEquippableRune(slot_rune)) {
            slot_rune = RuneType::None;
            removed = true;
        }
    }
    if (removed) {
        NormalizePlayerRuneLoadout(player);
    }
    return removed;
}

bool GameApp::IsCastleManagedRuneSlot(int slot_index) const {
    return slot_index >= 0 && slot_index < Constants::kHudRuneSlotCount && slot_index != 2;
}

void GameApp::ApplyInventoryLayoutSync(Player& player, const ClientActionMessage& action) {
    if (!action.has_inventory_layout_sync) {
        return;
    }
    player.last_inventory_sync_seq = action.seq;
    if (action.rune_slots.size() != player.rune_slots.size() || action.item_slots.size() != player.item_slots.size() ||
        action.item_slot_counts.size() != player.item_slot_counts.size() ||
        action.item_slot_cooldown_remaining.size() != player.item_slot_cooldown_remaining.size() ||
        action.item_slot_cooldown_total.size() != player.item_slot_cooldown_total.size()) {
        return;
    }

    const CastleState* castle = GetAlliedCastleForPlayer(player);
    const bool change_mastery = player.weapon_mastery != action.weapon_mastery;
    const bool change_stats = !(player.stat_upgrades == action.stat_upgrades);
    if (action.stat_upgrades.Points() && (!castle || castle->level < Constants::kCastleStatUnlockLevel)) return;

    // Validate the entire proposed loadout before spending or refunding a point.
    // Several layout changes can arrive together on the reliable channel.
    auto runes = player.rune_slots;
    int points = action.stat_upgrades.Points() + (action.weapon_mastery ? 1 : 0);
    for (size_t i = 0; i < runes.size(); ++i) {
        if (i == 2) {
            runes[i] = RuneType::Catalyst;
            continue;
        }
        runes[i] = static_cast<RuneType>(action.rune_slots[i]);
        if (runes[i] == RuneType::None) continue;
        if (!IsCastleEquippableRune(runes[i]) || (castle && castle->level < GetRuneRequiredCastleLevel(runes[i])) ||
            std::find(runes.begin(), runes.begin() + i, runes[i]) != runes.begin() + i) {
            runes[i] = RuneType::None;
            continue;
        }
        ++points;
    }
    if (castle && points > GetCastleLoadoutCapacity(castle->level)) return;

    // Reordering slots is allowed in the field. Changing the skills that
    // occupy them, including a rune-only refund, requires the allied castle.
    const bool change_runes = !std::is_permutation(runes.begin(), runes.end(), player.rune_slots.begin());
    if ((change_runes || change_mastery || change_stats) &&
        (!player.alive || !castle || !IsPlayerWithinCastleRange(player, *castle))) return;

    player.rune_slots = runes;
    // The final layout has passed validation. A refund and a purchase can
    // share one packet, so never re-check capacity against intermediate steps.
    if (change_stats) player.SetStatUpgrades(action.stat_upgrades);
    if (change_mastery) {
        player.weapon_mastery = action.weapon_mastery;
        player.mastery_charge_seconds = 0;
    }
    player.selected_rune_slot = std::clamp(action.selected_rune_slot, 0, static_cast<int>(player.rune_slots.size()) - 1);
    NormalizePlayerRuneLoadout(player);

    for (size_t i = 0; i < player.item_slots.size(); ++i) {
        player.item_slots[i] = action.item_slots[i];
        player.item_slot_counts[i] = action.item_slot_counts[i];
        player.item_slot_cooldown_remaining[i] = action.item_slot_cooldown_remaining[i];
        player.item_slot_cooldown_total[i] = action.item_slot_cooldown_total[i];
    }
}
