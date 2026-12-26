#pragma once

#include <array>
#include <string>
#include <vector>

#include <raylib.h>

#include "core/constants.h"
#include "game/game_types.h"
#include "game/status_effect.h"

// Short history for clients that miss the entire active window between two
// snapshots. It describes presentation only and never creates another hit.
struct RecentSwing {
    float start_seconds = -1.f;
    float aim_x = 0.f;
    float aim_y = 0.f;
    MasteryAction mastery = MasteryAction::None;
    std::string weapon;
};

struct Player {
    int id = -1;
    std::string name;
    int team = 0;

    Vector2 pos = {0.0f, 0.0f};
    Vector2 vel = {0.0f, 0.0f};
    bool riding_band = false;
    Vector2 knockback_remaining = {};
    int knockback_ticks = 0;
    Vector2 aim_dir = {1.0f, 0.0f};

    FacingDirection facing = FacingDirection::Right;
    PlayerActionState action_state = PlayerActionState::Idle;

    int hp = Constants::kMaxHp;
    int kills = 0;
    int deaths = 0;
    int assists = 0;
    // Host-only damage history for the current life.
    struct RecentAttacker { int player_id; float time; };
    std::vector<RecentAttacker> recent_attackers;
    double castle_energy = 0.0;
    bool alive = true;
    // The host computes shared sight once per tick. The two sides of a
    // match need just one opacity byte per wizard, including the fade.
    unsigned char opponent_opacity = 255;
    float grass_reveal_remaining = 0.f;
    void RevealAction() {
        grass_reveal_remaining = Constants::kGrassRevealSeconds;
        opponent_opacity = 255;
    }
    unsigned char OpacityTo(int viewer_team) const {
        return viewer_team == team ? 255 : opponent_opacity;
    }
    bool NotVisibleTo(int viewer_team) const { return OpacityTo(viewer_team) == 0; }

    bool awaiting_respawn = false;
    bool LeftMatch() const { return !alive && !awaiting_respawn; }
    float respawn_remaining = 0.0f;
    GridCoord spawn_cell = {0, 0};
    float outside_zone_damage_accumulator = 0.0f;

    bool rune_placing_mode = false;
    RuneType selected_rune_type = RuneType::Catalyst;
    int selected_rune_slot = 2;
    std::array<RuneType, 4> rune_slots = {RuneType::None, RuneType::None, RuneType::Catalyst, RuneType::None};
    std::array<float, kCastableRuneTypes.size()> rune_cooldown_remaining{};
    std::array<float, kCastableRuneTypes.size()> rune_cooldown_total{};
    std::array<int, kCastableRuneTypes.size()> rune_charge_counts{};

    std::array<std::string, 4> item_slots = {"", "", "", ""};
    std::array<int, 4> item_slot_counts = {0, 0, 0, 0};
    std::array<float, 4> item_slot_cooldown_remaining = {0.0f, 0.0f, 0.0f, 0.0f};
    std::array<float, 4> item_slot_cooldown_total = {0.0f, 0.0f, 0.0f, 0.0f};
    std::array<std::string, 2> weapon_slots = {"", ""};

    bool inventory_mode = false;
    bool ui_dragging_slot = false;
    SlotFamily ui_drag_source_family = SlotFamily::Rune;
    int ui_drag_source_index = -1;
    RuneType ui_drag_rune_type = RuneType::None;
    std::string ui_drag_item_id;
    int ui_drag_item_count = 0;
    float ui_drag_item_cooldown_remaining = 0.0f;
    float ui_drag_item_cooldown_total = 0.0f;

    float mana = Constants::kDefaultPlayerMaxMana;
    float max_mana = Constants::kDefaultPlayerMaxMana;
    StatUpgrades stat_upgrades;
    int MaxHp() const { return Constants::kMaxHp + (stat_upgrades.health ? Constants::kCastleHealthBonus : 0); }
    void SetStatUpgrades(StatUpgrades upgrades);

    float mana_regen_per_second = Constants::kDefaultManaRegenPerSecond;
    std::vector<StatusEffectInstance> status_effects;

    float ManaRegenPerSecond() const {
        for (const auto& status : status_effects) {
            if (status.type == StatusEffectType::ManaCrystal && status.IsActive()) {
                return mana_regen_per_second * Constants::kManaCrystalRegenMultiplier;
            }
        }
        return mana_regen_per_second;
    }

    float melee_cooldown_remaining = 0.0f;
    bool weapon_mastery = false;
    float mastery_charge_seconds = 0.0f;
    int mastery_press_seq = -1; // Host-only, paired with a reliable remote release.
    RecentSwing last_swing;
    bool remote_swing_pending = false;
    float mastery_cooldown_remaining = 0.0f;
    float mastery_cooldown_total = 0.0f;
    int last_inventory_sync_seq = 0;

    bool MasteryCharged() const { return mastery_charge_seconds >= Constants::kMasteryChargeSeconds; }

    MasteryAction mastery_strike = MasteryAction::None;
    Vector2 dash_start = {};
    Vector2 dash_end = {};
    Vector2 dash_previous = {}; // Host-only start of this tick's swept hit test.
    float dash_clearance = 0.0f;

    std::string melee_profile_id; // Host locks the attack through equipment changes during windup.
    bool staff_wave_pending = false; // At most one rune activation per staff swing.
    float melee_active_remaining = 0.0f;
    float grappling_cooldown_remaining = 0.0f;
    float grappling_cooldown_total = Constants::kGrapplingHookCooldownSeconds;
    std::vector<int> melee_hit_target_ids;
    std::vector<int> melee_hit_object_ids;

    // Emitter-capable state (currently not active on players).
    bool emitter_enabled = false;
    int emitter_emit_every_frames = 6;
    int emitter_frame_counter = 0;

    int last_input_tick = 0;
    int last_processed_move_seq = 0;
};
