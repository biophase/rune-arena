#include "core/game_app.h"

#include <cmath>
#include <iostream>
#include <stdexcept>

#include <raymath.h>

#include "collision/collision_world.h"
#include "gameplay/weapon_mastery.h"
#include "gameplay/snapshot_translation.h"
#include "net/binary_protocol.h"

#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(std::to_string(__LINE__) + " " #expr); } while (false)

struct TideHookTests {
    static constexpr float dt = float(Constants::kFixedDt);
    GameApp game{false, true};
    GameState& state = game.state_;

    TideHookTests() {
        game.InitializeHeadlessAssets();
        state.map.width = state.map.height = 24;
        state.map.tiles.assign(24 * 24, TileType::Grass);
        state.match.match_running = true;
        state.match.zone_enabled = false;
    }

    Player& Caster() { return state.players.at(0); }
    Player& Target() { return state.players.at(1); }

    void Reset(bool friendly = false) {
        state.grappling_hooks.clear();
        state.ice_walls.clear();
        state.map_objects.clear();
        state.castles.clear();
        state.players.assign(2, Player{});
        Caster().id = 0;
        Caster().team = Constants::kTeamBlue;
        Caster().pos = state.map.CellCenterWorld({5, 6});
        Caster().weapon_mastery = true;
        CHECK(game.TryEquipItem(Caster(), "tide_hook_item"));
        CHECK(game.TryEquipItem(Caster(), "grappling_hook_item"));
        Target().id = 1;
        Target().team = friendly ? Caster().team : Constants::kTeamRed;
        Target().pos = state.map.CellCenterWorld({10, 6});
    }

    ClientInputMessage Aim() {
        ClientInputMessage input;
        const auto destination = GrappleAttachmentPoint(Target().pos);
        input.aim_x = destination.x;
        input.aim_y = destination.y;
        return input;
    }

    void Hold(int ticks) {
        auto input = Aim();
        input.primary_held = true;
        for (int t = 0; t < ticks; ++t) {
            input.primary_pressed = t == 0;
            game.SimulatePlayerFromInput(Caster(), input, dt);
        }
    }

    void Fire(bool special) {
        if (special) {
            Hold(90);
            CHECK(Caster().MasteryCharged() && state.grappling_hooks.empty());
        }
        auto input = Aim();
        input.grappling_pressed = !special;
        game.SimulatePlayerFromInput(Caster(), input, dt);
        CHECK(state.grappling_hooks.size() == 1 && Caster().mastery_charge_seconds == 0);
        CHECK((state.grappling_hooks.front().mode == GrapplingHookMode::ReelIn) == special);
    }

    void AdvanceFlight() {
        for (int n = 0; n < 60 && !state.grappling_hooks.empty() &&
            state.grappling_hooks.front().phase == GrapplingHookPhase::Firing; ++n) game.UpdateGrapplingHooks(dt);
    }

    void Finish() {
        for (int n = 0; n < 155 && !state.grappling_hooks.empty(); ++n) game.UpdateGrapplingHooks(dt);
        CHECK(state.grappling_hooks.empty());
    }

    void CheckLoadout() {
        Reset();
        auto& p = Caster();
        auto& castle = state.castles.emplace_back();
        castle.cell = {5, 6};
        castle.team = p.team;
        castle.level = 1;
        p.inventory_mode = true;
        p.weapon_mastery = false;
        CHECK(game.SetCastleWeaponMastery(p, true));
        CHECK(game.GetUsedCastleLoadoutPoints(p) == 1 && p.rune_slots[2] == RuneType::Catalyst);
        CHECK(!game.EquipRuneToCastleLoadout(p, RuneType::Fire, 1));
        CHECK(game.SetCastleWeaponMastery(p, false));
        CHECK(game.EquipRuneToCastleLoadout(p, RuneType::Water, 1));
        CHECK(!game.SetCastleWeaponMastery(p, true));
        game.BeginInventoryDrag(p, SlotFamily::Rune, 0);
        CHECK(game.GetUsedCastleLoadoutPoints(p) == 1 && !game.SetCastleWeaponMastery(p, true));
        game.CancelInventoryDrag(p);
        ClientActionMessage edit;
        edit.seq = 13;
        edit.has_inventory_layout_sync = true;
        edit.weapon_mastery = true;
        edit.rune_slots = SnapshotTranslation::BuildPlayerSnapshot(p).rune_slots;
        edit.item_slots.resize(4);
        edit.item_slot_counts.resize(4);
        edit.item_slot_cooldown_remaining.resize(4);
        edit.item_slot_cooldown_total.resize(4);
        game.ApplyInventoryLayoutSync(p, edit);
        CHECK(!p.weapon_mastery && p.rune_slots[0] == RuneType::Water && p.last_inventory_sync_seq == edit.seq);
        castle.level = 2;
        p.pos = state.map.CellCenterWorld({20, 20});
        game.ApplyInventoryLayoutSync(p, edit);
        CHECK(!p.weapon_mastery);
        p.pos = state.map.CellCenterWorld(castle.cell);
        game.ApplyInventoryLayoutSync(p, edit);
        CHECK(p.weapon_mastery && game.GetUsedCastleLoadoutPoints(p) == 2);
        p.mastery_cooldown_remaining = 6;
        CHECK(game.SetCastleWeaponMastery(p, false) && game.SetCastleWeaponMastery(p, true));
        CHECK(p.mastery_cooldown_remaining == 6);
    }

    void CheckSwing() {
        Reset();
        auto& p = Caster();
        CHECK(game.ResolveSpawnCheatPrototypeId("tide_hook") == "tide_hook_item");
        const auto* hook = game.GetPrimaryAttack(p);
        const auto* sword = game.equipment_registry_.FindAttack("sword_slash_basic");
        CHECK(sword && hook && hook->damage == 7 && hook->damage < sword->damage);
        CHECK(hook->hit_shape_id == sword->hit_shape_id && hook->range == sword->range);
        CHECK(hook->playback_speed == .75f && hook->cooldown_seconds == 1.5f * sword->cooldown_seconds);
        CHECK(std::abs(hook->hit_start_seconds * hook->playback_speed - sword->hit_start_seconds) < 1e-5f);
        Target().pos.x = p.pos.x + 32;
        Hold(89);
        CHECK(!p.MasteryCharged() && p.melee_active_remaining == 0);
        game.SimulatePlayerFromInput(p, Aim(), dt);
        CHECK(p.melee_profile_id == hook->id && p.melee_cooldown_remaining == .75f);
        CHECK(state.grappling_hooks.empty() && p.mastery_cooldown_remaining == 0);
        game.UpdateActiveModularAttackVisuals(0);
        const auto* swing = game.FindActiveModularAttackVisual(p.id);
        CHECK(swing && !swing->uses_wave_fx && swing->playback_speed == .75f);
        const float initial = Target().pos.x;
        for (int i = 0; i < 45; ++i) {
            game.SimulatePlayerFromInput(p, Aim(), dt);
            if (p.melee_active_remaining > 0) game.HandleMeleeHit(p);
            game.AdvanceKnockback(Target());
            if (i < 18) CHECK(Target().hp == 100);
            if (i == 21) CHECK(Target().pos.x < initial && Target().pos.x > initial - 10);
        }
        CHECK(Target().hp == 93 && std::abs(Target().pos.x - initial + 10) < .001f);
        CHECK(Target().status_effects.empty());
        CHECK(p.melee_cooldown_remaining == 0 && p.mastery_cooldown_remaining == 0);
        const auto start = p.pos;
        Target().pos.x = start.x + 18;
        p.melee_active_remaining = .05f;
        p.melee_hit_target_ids.clear();
        game.HandleMeleeHit(p);
        for (int i = 0; i < Constants::kKnockbackTicks; ++i) {
            game.AdvanceKnockback(Target());
            game.ResolvePlayerCollisions();
        }
        CHECK(std::abs(p.pos.x - start.x) < .001f);
        CHECK(std::abs(Target().pos.x - start.x - Constants::kPlayerHitboxWidth) < .001f);
    }

    void CheckControls() {
        for (int missing : {0, 2, 3}) {
            Reset();
            auto& p = Caster();
            if (missing == 0) p.weapon_mastery = false;
            if (missing == 2) p.weapon_slots[0] = "staff_item";
            if (missing == 3) p.mastery_cooldown_remaining = 2;
            CHECK(ReadyWeaponMastery(p, game.equipment_registry_, state) == MasteryAction::None);
            Hold(1);
            CHECK(p.mastery_charge_seconds == 0 && p.melee_active_remaining > 0);
        }
        Reset();
        Caster().melee_cooldown_remaining = .25f;
        CHECK(ReadyWeaponMastery(Caster(), game.equipment_registry_, state) == MasteryAction::None);
        Hold(120);
        CHECK(Caster().mastery_charge_seconds == 0 && state.grappling_hooks.empty());
        Hold(120);
        auto cancel = Aim();
        cancel.cancel_primary = true;
        game.SimulatePlayerFromInput(Caster(), cancel, dt);
        CHECK(Caster().mastery_charge_seconds == 0 && Caster().melee_active_remaining == 0);
        CHECK(state.grappling_hooks.empty());
        Caster().grappling_cooldown_remaining = 4;
        CHECK(ReadyWeaponMastery(Caster(), game.equipment_registry_, state) == MasteryAction::ReelIn);
        Fire(true);
        CHECK(Caster().melee_cooldown_remaining == 0 && Caster().mastery_cooldown_remaining == 10);
        CHECK(Caster().grappling_cooldown_remaining > 2 && Caster().grappling_cooldown_remaining < 3);
        Hold(1);
        CHECK(Caster().melee_cooldown_remaining == .75f && Caster().mastery_cooldown_remaining > 9);
        Finish();
        for (int i = 1; i < 600; ++i) game.SimulatePlayerFromInput(Caster(), Aim(), dt);
        CHECK(Caster().mastery_cooldown_remaining == 0);
        Hold(90);
        game.HandlePlayerDeath(Caster(), -1, false);
        CHECK(!Caster().alive && Caster().mastery_charge_seconds == 0 && Caster().weapon_mastery);
    }

    void CheckMovingTargets() {
        for (bool special : {false, true}) {
            for (bool friendly : {false, true}) {
                Reset(friendly);
                if (friendly) Target().id = 1001; // Bots use the same Player path.
                Fire(special);
                AdvanceFlight();
                auto& mover = special ? Target() : Caster();
                auto& anchor = special ? Caster() : Target();
                CHECK(game.IsPlayerBeingPulled(mover.id) && !game.IsPlayerBeingPulled(anchor.id));
                CHECK(Target().hp == (friendly ? 100 : 93));
                CHECK(anchor.status_effects.empty());
                ClientInputMessage walk;
                walk.move_y = 1;
                walk.aim_x = anchor.pos.x + 10;
                walk.aim_y = anchor.pos.y;
                const auto initial = anchor.pos;
                for (int i = 0; i < 16; ++i) {
                    game.SimulatePlayerFromInput(anchor, walk, dt);
                    game.UpdateGrapplingHooks(dt);
                    CHECK(state.grappling_hooks.size() == 1);
                    const auto& rope = state.grappling_hooks.front();
                    CHECK(rope.latch_target_type == GrapplingHookLatchTargetType::Player);
                    CHECK(rope.latch_target_id == Target().id);
                    CHECK(Vector2Distance(rope.head_pos, GrappleAttachmentPoint(Target().pos)) < .01f);
                }
                CHECK(anchor.pos.y > initial.y + 3 && mover.pos.y > initial.y);
                Finish();
                const float end_distance = Vector2Distance(mover.pos, anchor.pos);
                CHECK(end_distance >= 14.99f && end_distance < 22);
                CHECK(Target().hp == (friendly ? 100 : 93));
            }
        }

        Reset();
        Caster().weapon_slots[0] = "sword_item";
        Fire(false);
        Finish();
        CHECK(Target().hp == 100 && Caster().pos.x == state.map.CellCenterWorld({5, 6}).x);

        Reset();
        Fire(false);
        Target().pos.y += 48; // Dodged while in flight.
        Finish();
        CHECK(Target().hp == 100);
        Reset();
        Fire(false);
        auto& closer = state.players.emplace_back();
        closer.id = 2;
        closer.team = Target().team;
        closer.pos = state.map.CellCenterWorld({8, 6});
        game.UpdateGrapplingHooks(.6f); // Cross both hitboxes in one step.
        CHECK(closer.hp == 93 && Target().hp == 100);
        closer.alive = false;
        game.UpdateGrapplingHooks(dt);
        CHECK(state.grappling_hooks.empty());

        Reset();
        Target().hp = 7;
        Fire(true);
        Finish();
        CHECK(!Target().alive && Caster().kills == 1 && Target().deaths == 1);
    }

    void CheckObstaclesAndLimits() {
        for (const std::string kind : {"training_dummy", "fire_flower", "ice"}) {
            for (bool special : {false, true}) {
                Reset();
                const GridCoord cell = kind == "fire_flower" ? GridCoord{8, 5} : GridCoord{8, 6};
                if (kind == "ice") {
                    auto& wall = state.ice_walls.emplace_back();
                    wall.cell = cell;
                    wall.id = 15;
                    wall.state = IceWallState::Active;
                } else {
                    CHECK(game.SpawnObjectInstanceAtCell(kind, cell) >= 0);
                }
                const auto before = Caster().pos;
                Fire(special);
                AdvanceFlight();
                CHECK(game.IsPlayerBeingPulled(Caster().id) == !special);
                CHECK(!game.IsPlayerBeingPulled(Target().id) && Target().hp == 100);
                Finish();
                if (special) CHECK(Caster().pos.x == before.x);
                else CHECK(Caster().pos.x > before.x && Caster().pos.x < Target().pos.x);
                if (kind != "ice") CHECK(state.map_objects.front().cell.x == cell.x);
            }
        }
        for (bool special : {true, false}) {
            for (bool friendly : {true, false}) {
                Reset();
                CHECK(game.SpawnObjectInstanceAtCell("fire_flower", {8, 5}) > 0);
                auto& flower = state.map_objects.front();
                flower.owner_team = friendly ? Caster().team : Target().team;
                Fire(special);
                Finish();
                CHECK(flower.hp == (friendly ? 100 : 93));
                CHECK(flower.cell.x == 8 && flower.cell.y == 5 && Target().hp == 100);
            }
            Reset();
            CHECK(game.SpawnObjectInstanceAtCell("training_dummy", {8, 6}) > 0);
            auto& dummy = state.map_objects.front();
            dummy.owner_team = Target().team;
            dummy.hp = 7;
            const auto before = Caster().pos;
            Fire(special);
            Finish();
            CHECK(!dummy.alive && Caster().pos.x == before.x);
        }
        for (bool time_limit : {true, false}) {
            Reset();
            Fire(false);
            AdvanceFlight();
            auto& rope = state.grappling_hooks.at(0);
            if (time_limit) rope.max_pull_duration_seconds = .05f;
            else rope.pull_distance_remaining = 10;
            const auto before = Caster().pos;
            Finish();
            CHECK(std::abs(Caster().pos.x - before.x - 10) < .01f);
        }
    }

    void ReleaseStrike(MasteryAction action, Vector2 aim = {1, 0}) {
        auto& p = Caster();
        p.weapon_slots = {action == MasteryAction::SwordDash ? "sword_item" :
                          action == MasteryAction::WideSwing ? "tide_hook_item" : "hammer_item", ""};
        CHECK(ReadyWeaponMastery(p, game.equipment_registry_, state) == action);
        Hold(90);
        CHECK(p.MasteryCharged());
        ClientInputMessage input;
        input.aim_x = p.pos.x + aim.x * 80;
        input.aim_y = p.pos.y + aim.y * 80;
        game.SimulatePlayerFromInput(p, input, dt);
        CHECK(!p.MasteryCharged() && p.mastery_strike == action && p.melee_active_remaining > 0);
        CHECK(p.melee_cooldown_remaining == 0 && !p.melee_profile_id.empty());
        CHECK(p.mastery_cooldown_remaining == (action == MasteryAction::HeavyStrike ? 15 : 10));
        game.HandleMeleeHit(p);
    }

    void TickStrike(int count) {
        for (int i = 0; i < count; ++i) {
            ClientInputMessage input;
            input.aim_y = 33;  // Aiming away during a dash cannot redirect it.
            game.SimulatePlayerFromInput(Caster(), input, dt);
            game.ResolvePlayerCollisions();
            if (Caster().melee_active_remaining > 0) game.HandleMeleeHit(Caster());
        }
    }

    void CheckDash() {
        CHECK(CollisionWorld::SweptCircleVsAabb({0, 0}, {100, 0}, 4, {51, -1, 1, 1}));
        CHECK(!CollisionWorld::SweptCircleVsAabb({0, 0}, {2, 0}, 4, {5.9f, 3.9f, 2, 2}));
        for (int i = 0; i < 8; ++i) {
            Reset();
            state.players.resize(6);
            const auto start = Caster().pos;
            const auto dir = Vector2Rotate({1, 0}, i * PI / 4);
            for (int j = 1; j <= 5; ++j) {
                auto& target = state.players[j];
                target.id = j;
                target.team = j == 4 ? Caster().team : Target().team;
                target.pos = Vector2Add(start, Vector2Scale(dir, j == 5 ? 165.f : j * 21.f));
            }
            ReleaseStrike(MasteryAction::SwordDash, dir);
            CHECK(Target().hp == 92 && state.players[3].hp == 100);
            TickStrike(3);
            float first = Vector2Distance(Caster().pos, start);
            TickStrike(6);
            CHECK(first < 12 && std::abs(Vector2Distance(Caster().pos, start) - 48.f) < .05f);
            TickStrike(9);
            CHECK(Vector2Distance(Caster().pos, Vector2Add(start, Vector2Scale(dir, 96))) < .01f);
            CHECK(Target().hp == 92 && state.players[2].hp == 92 && state.players[3].hp == 92);
            CHECK(state.players[4].hp == 100 && state.players[5].hp == 100);
        }

        for (int obstacle = 0; obstacle < 3; ++obstacle) {
            Reset();
            const auto start = Caster().pos;
            Target().pos = state.map.CellCenterWorld({8, 6});
            if (obstacle == 0) state.map.tiles[6 * state.map.width + 7] = TileType::Water;
            if (obstacle == 1) {
                auto& wall = state.ice_walls.emplace_back();
                wall.cell = {7, 6};
                wall.state = IceWallState::Active;
            }
            if (obstacle == 2) CHECK(game.SpawnObjectInstanceAtCell("training_dummy", {7, 6}) > 0);
            ReleaseStrike(MasteryAction::SwordDash);
            TickStrike(21);
            const float distance = Caster().pos.x - start.x;
            CHECK(distance > 39 && distance < 50 && Caster().pos.y == start.y);
            CHECK(Target().hp == 100);
            if (obstacle == 2) CHECK(state.map_objects.front().hp == 992);
            state.map.tiles[6 * state.map.width + 7] = TileType::Grass;
        }
        Reset();
        state.map.tiles[7 * state.map.width + 7] = TileType::Water;
        ReleaseStrike(MasteryAction::SwordDash, {1, 1});
        TickStrike(21);
        CHECK(Caster().pos.x < 217.f && Caster().pos.y < 249.f);
        state.map.tiles[7 * state.map.width + 7] = TileType::Grass;
        Reset();
        ReleaseStrike(MasteryAction::SwordDash);
        TickStrike(599);
        CHECK(Caster().mastery_cooldown_remaining > 0);
        TickStrike(1);
        CHECK(Caster().mastery_cooldown_remaining == 0);
    }

    void CheckHeavyStrike() {
        Reset();
        state.players.resize(4);
        for (int j = 1; j < 4; ++j) {
            auto& target = state.players[j];
            target.id = j;
            target.pos = state.map.CellCenterWorld({7, 4+j});
            target.team = j == 3 ? Caster().team : Target().team;
        }
        const int id = game.SpawnObjectInstanceAtCell("training_dummy", {8, 6});
        CHECK(id > 0);
        ReleaseStrike(MasteryAction::HeavyStrike);
        TickStrike(53);
        CHECK(Target().hp == 100 && Target().status_effects.empty());
        TickStrike(1);
        CHECK(Target().hp == 82);
        TickStrike(11);
        for (int j : {1, 2}) {
            auto& target = state.players[j];
            CHECK(target.hp == 82 && target.status_effects.size() == 1);
            const auto& effect = target.status_effects.front();
            CHECK(effect.type == StatusEffectType::Stunned && effect.remaining_seconds == 1.5f);
        }
        CHECK(state.players[3].hp == 100 && state.players[3].status_effects.empty());
        CHECK(game.FindMapObjectById(id)->hp == 982 && game.FindMapObjectById(id)->stunned_until > 0);
        // Tick the victim independently to check the full 1.5 s movement lock.
        ClientInputMessage move;
        move.move_x = 1;
        const auto initial = Target().pos;
        for (int tick = 0; tick < 90; ++tick) {
            CHECK(!Target().status_effects.empty());
            game.SimulatePlayerFromInput(Target(), move, dt);
            CHECK(Vector2Distance(initial, Target().pos) < .001f);
        }
        CHECK(Target().status_effects.empty());
        game.SimulatePlayerFromInput(Target(), move, dt);
        CHECK(Target().pos.x > initial.x);
        TickStrike(20);
        CHECK(Caster().mastery_strike == MasteryAction::None);
        auto input = Aim();
        input.primary_pressed = true;
        game.SimulatePlayerFromInput(Caster(), input, dt);
        CHECK(Caster().melee_cooldown_remaining == 2.4f && Caster().mastery_cooldown_remaining > 0);
        TickStrike(65);
        CHECK(Target().hp == 64 && Target().status_effects.empty());
        TickStrike(748);
        CHECK(Caster().mastery_cooldown_remaining > 0);
        TickStrike(1);
        CHECK(Caster().mastery_cooldown_remaining == 0);
    }

    void CheckInterruptedCharge() {
        Reset();
        Hold(95);
        CHECK(Caster().MasteryCharged());
        game.AddStunnedStatus(Caster(), Constants::kHeavyStrikeStunSeconds);
        CHECK(Caster().mastery_charge_seconds == 0);
        CHECK(ReadyWeaponMastery(Caster(), game.equipment_registry_, state) == MasteryAction::None);
        for (int i = 0; i < 95; ++i) game.SimulatePlayerFromInput(Caster(), Aim(), dt);
        CHECK(Caster().mastery_cooldown_remaining == 0 && state.grappling_hooks.empty());
        CHECK(ReadyWeaponMastery(Caster(), game.equipment_registry_, state) == MasteryAction::ReelIn);
    }

    void CheckStrikeSnapshots() {
        for (auto action : {MasteryAction::SwordDash, MasteryAction::HeavyStrike, MasteryAction::WideSwing}) {
            Reset();
            ReleaseStrike(action);
            TickStrike(4);
            ServerSnapshotMessage snapshot;
            snapshot.players.push_back(SnapshotTranslation::BuildPlayerSnapshot(Caster()));
            auto& unit = snapshot.map_objects.emplace_back();
            unit.object_type = int(ObjectType::Unit);
            unit.stunned_until = 1.5f;
            const auto packet = binary::EncodeSnapshotPacket(snapshot);
            binary::DecodedPacketHeader header;
            CHECK(binary::DecodePacketHeader(packet.data(), packet.size(), header));
            auto decoded = binary::DecodeSnapshotPayload(header.payload, header.payload_size);
            auto json = ServerSnapshotFromJson(ToJson(snapshot));
            for (auto* message : {&decoded, &json}) {
                CHECK(*message);
                Player copy;
                SnapshotTranslation::ApplyPlayerSnapshot(&copy, message->value().players.at(0), "Caster");
                CHECK(copy.mastery_strike == action);
                CHECK(copy.dash_start.x == Caster().dash_start.x && copy.dash_end.y == Caster().dash_end.y);
                CHECK(copy.dash_end.x == Caster().dash_end.x && copy.dash_start.y == Caster().dash_start.y);
                CHECK(message->value().map_objects.at(0).stunned_until == 1.5f);
            }
        }
    }

    void CheckHasteAndMaim() {
        Reset();
        ReleaseStrike(MasteryAction::SwordDash);
        TickStrike(20);
        CHECK(Caster().status_effects.size() == 1);
        CHECK(Caster().status_effects.front().type == StatusEffectType::SwordHaste);
        CHECK(game.GetPlayerMovementSpeedMultiplier(Caster()) == 1.25f);
        auto input = Aim();
        input.primary_pressed = true;
        game.SimulatePlayerFromInput(Caster(), input, dt);
        TickStrike(19);
        CHECK(Caster().melee_cooldown_remaining > 0);
        TickStrike(1);
        CHECK(Caster().melee_cooldown_remaining == 0);
        TickStrike(158);
        CHECK(!Caster().status_effects.empty());
        TickStrike(1);
        CHECK(Caster().status_effects.empty() && game.GetPlayerMovementSpeedMultiplier(Caster()) == 1);

        for (bool friendly : {false, true}) {
            Reset(friendly);
            Fire(false);
            AdvanceFlight();
            CHECK(Target().status_effects.empty());
            Reset(friendly);
            Fire(true);
            AdvanceFlight();
            CHECK(Target().status_effects.empty() == friendly);
            Finish();
            CHECK(Target().hp == (friendly ? 100 : 93));
        }

        Reset();
        state.players.resize(5);
        for (int i = 2; i < 5; ++i) {
            state.players[i] = Target();
            state.players[i].id = i;
        }
        state.players[2].pos = Vector2Add(Caster().pos, {53, 0});
        state.players[3].pos = Vector2Add(Caster().pos, {-32, 0});
        state.players[4].pos = Vector2Add(Caster().pos, {36, -36});
        state.players[4].team = Caster().team;
        Target().pos = Vector2Add(Caster().pos, {36, 36});
        ReleaseStrike(MasteryAction::WideSwing);
        TickStrike(26);
        CHECK(state.players[2].hp == 93 && state.players[2].status_effects.size() == 1);
        for (int i : {3, 4}) CHECK(state.players[i].hp == 100 && state.players[i].status_effects.empty());
        CHECK(Target().hp == 93 && Target().status_effects.size() == 1);
        CHECK(Target().status_effects.front().type == StatusEffectType::Maimed);
        CHECK(game.GetPlayerMovementSpeedMultiplier(Target()) == .75f);
        for (int i = 0; i < 60; ++i) game.SimulatePlayerFromInput(Target(), {}, dt);
        CHECK(Target().hp == 93);
        const auto initial = Target().pos;
        ClientInputMessage walk;
        walk.move_x = 1;
        for (int i = 0; i < 60; ++i) game.SimulatePlayerFromInput(Target(), walk, dt);
        const int tiles = int(Vector2Distance(initial, Target().pos) / state.map.cell_size);
        CHECK(tiles > 0 && Target().hp == 93 - tiles);
        for (int i = 0; i < 359; ++i) game.SimulatePlayerFromInput(Target(), {}, dt);
        CHECK(!Target().status_effects.empty() && Target().hp == 93 - tiles);
        game.SimulatePlayerFromInput(Target(), {}, dt);
        CHECK(Target().status_effects.empty() && game.GetPlayerMovementSpeedMultiplier(Target()) == 1);
    }

    void CheckProtocol() {
        Reset();
        Fire(true);
        AdvanceFlight();
        game.UpdateGrapplingHooks(dt);
        ServerSnapshotMessage snapshot;
        Caster().last_inventory_sync_seq = 33;
        snapshot.players.push_back(SnapshotTranslation::BuildPlayerSnapshot(Caster()));
        snapshot.players.push_back(SnapshotTranslation::BuildPlayerSnapshot(Target()));
        snapshot.grappling_hooks.push_back(SnapshotTranslation::BuildGrapplingHookSnapshot(state.grappling_hooks.at(0)));
        const auto packet = binary::EncodeSnapshotPacket(snapshot);
        binary::DecodedPacketHeader header;
        CHECK(binary::DecodePacketHeader(packet.data(), packet.size(), header));
        auto decoded = binary::DecodeSnapshotPayload(header.payload, header.payload_size);
        auto json = ServerSnapshotFromJson(ToJson(snapshot));
        for (auto* message : {&decoded, &json}) {
            CHECK(*message);
            Player copy;
            SnapshotTranslation::ApplyPlayerSnapshot(&copy, message->value().players.at(0), "Caster");
            CHECK(copy.weapon_mastery && copy.last_inventory_sync_seq == 33);
            CHECK(copy.mastery_cooldown_remaining == 10 && copy.mastery_cooldown_total == 10);
            SnapshotTranslation::ApplyPlayerSnapshot(&copy, message->value().players.at(1), "Target");
            CHECK(copy.status_effects.size() == 1 && copy.status_effects.front().type == StatusEffectType::Maimed);
            CHECK(game.GetPlayerMovementSpeedMultiplier(copy) == .75f);
            const auto& hook = message->value().grappling_hooks.at(0);
            CHECK(hook.mode == int(GrapplingHookMode::ReelIn) && hook.latch_target_id == Target().id);
            CHECK(hook.pull_distance_remaining > 250 && hook.pull_distance_remaining < 256);
        }
        ClientActionMessage action;
        action.primary_pressed = action.primary_held = action.weapon_mastery = true;
        action.aim_x = 179;
        action.aim_y = 303;
        for (bool held : {true, false}) {
            action.primary_held = held;
            action.cancel_primary = !held;
            const auto request = binary::EncodeClientActionPacket(action);
            CHECK(binary::DecodePacketHeader(request.data(), request.size(), header));
            const auto wire = binary::DecodeClientActionPayload(header.payload, header.payload_size);
            const auto text = ClientActionFromJson(ToJson(action));
            for (const auto* copy : {&wire, &text}) {
                CHECK(*copy && copy->value().primary_held == held && copy->value().cancel_primary != held);
                CHECK(copy->value().weapon_mastery && copy->value().aim_x == 179 && copy->value().aim_y == 303);
            }
        }
    }
};

int main() {
    try {
        TideHookTests tests;
        tests.CheckLoadout();
        tests.CheckSwing();
        tests.CheckControls();
        tests.CheckMovingTargets();
        tests.CheckObstaclesAndLimits();
        tests.CheckProtocol();
        tests.CheckHasteAndMaim();
        tests.CheckDash();
        tests.CheckHeavyStrike();
        tests.CheckInterruptedCharge();
        tests.CheckStrikeSnapshots();
    } catch (const std::exception& e) {
        std::cerr << "Tide Hook test failed on line " << e.what() << '\n';
        return 1;
    }
}
