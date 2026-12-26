#pragma once

#include "game/game_types.h"

namespace mastery {
constexpr float kHasteSeconds = 3.f;
constexpr float kAttackSpeed = 1.5f;
constexpr float kWalkSpeed = 1.25f;
constexpr float kMaimSeconds = 8.f;
constexpr float kMaimSpeed = .75f;
constexpr float kMaimDamagePerTile = 1.f;
constexpr float kWideScale = 1.5f;
}  // namespace mastery

struct Player;
struct GameState;
class EquipmentRegistry;

// Shared by the host and both HUDs. A charged weapon is still eligible for
// release, but the readiness glint only plays before the button is held.
MasteryAction ReadyWeaponMastery(const Player& player, const EquipmentRegistry& equipment, const GameState& state);
