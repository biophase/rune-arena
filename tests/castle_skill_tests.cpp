#include "core/game_app.h"

#include <cmath>
#include <iostream>
#include <stdexcept>

#include "gameplay/rune_rules.h"
#include "gameplay/snapshot_translation.h"
#include "net/binary_protocol.h"

#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(std::to_string(__LINE__) + " " #expr); } while (false)

struct CastleSkillTests {
    GameApp game{false, true};
    GameState& state = game.state_;

    CastleSkillTests() {
        game.InitializeHeadlessAssets();
        state.map.width = state.map.height = 24;
        state.map.tiles.assign(24 * 24, TileType::Grass);
        state.map.spawn_points = {{4, 10}, {19, 10}};
        state.match.match_running = true;
        state.match.zone_enabled = false;
        state.players.resize(2);
        game.InitializeCastlesFromSpawnPoints();
        for (int i = 0; i < 2; ++i) {
            auto& p = state.players[i];
            p.id = i;
            p.team = state.castles.at(i).team;
            p.spawn_cell = state.castles[i].cell;
            p.pos = state.map.CellCenterWorld({p.spawn_cell.x, p.spawn_cell.y + 3});
        }
    }

    void TestRewards(MatchModeType mode) {
        state.match.mode_type = mode;
        auto& winner = state.players[0];
        auto& victim = state.players[1];
        auto& castle = state.castles[0];
        SetPlayerRuneChargeCount(winner, RuneType::Catalyst, 1);
        for (int i = 1; i <= 2; ++i) {
            CHECK(game.ApplyDamageToPlayer(victim, winner.id, 100, "test", true));
            game.HandlePlayerDeath(victim, winner.id, true); // Repeat delivery must not credit a dead player.
            CHECK(castle.total_energy == i * 50 && winner.castle_energy == castle.total_energy);
            CHECK(winner.kills == i && castle.level == i);
            CHECK(GetPlayerRuneChargeCount(winner, RuneType::Catalyst) == 1);
            CHECK(state.castles[1].total_energy == 0);
            game.UpdateRespawns(11);
        }
        game.HandlePlayerDeath(victim, -1, false);
        game.UpdateRespawns(11);
        game.HandlePlayerDeath(victim, victim.id, true);
        game.UpdateRespawns(11);
        game.HandlePlayerDeath(victim, winner.id, false);
        game.UpdateRespawns(11);
        victim.team = winner.team;
        game.HandlePlayerDeath(victim, winner.id, true);
        CHECK(castle.total_energy == 100 && winner.castle_energy == 100 && state.castles[1].total_energy == 0);
    }

    void TestVictory() {
        state.match.mode_type = MatchModeType::CastleCharge;
        auto& castle = state.castles[0];
        castle.total_energy = 1950;
        game.RefreshCastleDerivedState(castle);
        CHECK(castle.level == 4);
        game.HandlePlayerDeath(state.players[1], 0, true);
        CHECK(castle.level == 5 && castle.total_energy == 2000);
        game.CurrentMode().Update(state, game.event_queue_, float(Constants::kFixedDt));
        CHECK(state.match.match_finished && game.CurrentMode().GetWinningTeam(state) == castle.team);
    }

    void TestStats() {
        auto& p = state.players[0];
        auto& castle = state.castles[0];
        p.inventory_mode = true;
        p.mana = 25;
        CHECK(!game.SetCastleStatUpgrades(p, {true, false}));
        CHECK(!game.SetCastleStatUpgrades(p, {false, true}));
        game.AddCastleEnergy(castle, &p, 100);
        CHECK(game.SetCastleStatUpgrades(p, {true, false}));
        CHECK(p.hp == 130 && p.MaxHp() == 130 && p.mana == 25 && p.max_mana == 50);
        CHECK(game.SetCastleStatUpgrades(p, {true, true}));
        CHECK(p.mana == 32.5f && p.max_mana == 65 && game.GetUsedCastleLoadoutPoints(p) == 2);
        CHECK(!game.EquipRuneToCastleLoadout(p, RuneType::Fire, castle.level));
        CHECK(!game.SetCastleWeaponMastery(p, true));
        p.hp = 65;
        for (int n = 0; n < 20; ++n) {
            CHECK(game.SetCastleStatUpgrades(p, {}));
            CHECK(p.hp == 50 && p.mana == 25);
            CHECK(game.SetCastleStatUpgrades(p, {true, true}));
            CHECK(p.hp == 65 && p.mana == 32.5f);
        }
        game.ApplyImmediateHeal(p, 100);
        game.ApplyImmediateManaRestore(p, 100);
        CHECK(p.hp == 130 && p.mana == 65);
        game.HandlePlayerDeath(p, -1, false);
        CHECK(!game.UnequipCastleLoadout(p) && p.hp == 0);
        game.UpdateRespawns(11);
        CHECK(p.alive && p.hp == 130 && p.mana == 32.5f);
        p.pos = state.map.CellCenterWorld({castle.cell.x, castle.cell.y + 3});
        CHECK(game.SetCastleStatUpgrades(p, {false, true}));
        CHECK(p.hp == 100 && p.max_mana == 65 && game.GetUsedCastleLoadoutPoints(p) == 1);
        game.AddCastleEnergy(castle, &p, 300);
        CHECK(game.SetCastleWeaponMastery(p, true));
        CHECK(game.EquipRuneToCastleLoadout(p, RuneType::Earth, castle.level));
        p.weapon_slots = {"sword_item", "grappling_hook_item"};
        p.item_slots[0] = "health_small";
        p.item_slot_counts[0] = 2;
        p.mastery_cooldown_remaining = 12;
        SetPlayerRuneChargeCount(p, RuneType::Catalyst, 2);
        SetPlayerRuneCooldown(p, RuneType::Earth, 2, 4);
        CHECK(game.UnequipCastleLoadout(p) && !game.UnequipCastleLoadout(p));
        CHECK(game.GetUsedCastleLoadoutPoints(p) == 0 && !p.weapon_mastery && p.max_mana == 50);
        CHECK(p.rune_slots[2] == RuneType::Catalyst && GetPlayerRuneChargeCount(p, RuneType::Catalyst) == 2);
        CHECK(GetPlayerRuneCooldownRemaining(p, RuneType::Earth) == 2 && p.mastery_cooldown_remaining == 12);
        CHECK(p.weapon_slots[0] == "sword_item" && p.weapon_slots[1] == "grappling_hook_item");
        CHECK(p.item_slot_counts[0] == 2 && p.item_slots[0] == "health_small");
        HealthDamageBar bar;
        CHECK(!bar.Observe(130, 0, 130) && !bar.Observe(100, 1, 100) && bar.Edge(1) == 100);
        CHECK(bar.Observe(90, 2, 100) && bar.Edge(2) == 100);
    }

    void TestRemoteLayout() {
        auto& p = state.players[1];
        const Vector2 home = p.pos;
        ClientActionMessage action;
        action.has_inventory_layout_sync = true;
        action.player_id = p.id;
        action.seq = 5;
        action.rune_slots = SnapshotTranslation::BuildPlayerSnapshot(p).rune_slots;
        action.item_slots.resize(4);
        action.item_slot_counts.resize(4);
        action.item_slot_cooldown_remaining.resize(4);
        action.item_slot_cooldown_total.resize(4);
        action.stat_upgrades = {true, false};
        game.ApplyInventoryLayoutSync(p, action);
        CHECK(!p.stat_upgrades.health && p.last_inventory_sync_seq == 5);
        game.AddCastleEnergy(state.castles[1], &p, 100);
        p.pos = state.players[0].pos;
        game.ApplyInventoryLayoutSync(p, action);
        CHECK(!p.stat_upgrades.health);
        p.pos = home;
        action.stat_upgrades = {true, true};
        action.weapon_mastery = true;
        game.ApplyInventoryLayoutSync(p, action);
        CHECK(!game.GetUsedCastleLoadoutPoints(p));
        action.weapon_mastery = false;
        game.ApplyInventoryLayoutSync(p, action);
        CHECK(p.hp == 130 && p.mana == 65);
        // Exchange both points for a rune and mastery in a single action.
        action.stat_upgrades = {};
        action.rune_slots[0] = int(RuneType::Earth);
        action.weapon_mastery = true;
        game.ApplyInventoryLayoutSync(p, action);
        CHECK(p.hp == 100 && p.mana == 50 && p.weapon_mastery && p.rune_slots[0] == RuneType::Earth);

        // The inventory can reorder runes anywhere. Even when only runes are
        // equipped, buying or refunding them requires castle range.
        action.weapon_mastery = false;
        action.rune_slots[1] = int(RuneType::Water);
        game.ApplyInventoryLayoutSync(p, action);
        CHECK(!p.weapon_mastery && p.rune_slots[1] == RuneType::Water);
        p.pos = state.players[0].pos;
        std::swap(action.rune_slots[0], action.rune_slots[1]);
        game.ApplyInventoryLayoutSync(p, action);
        CHECK(p.rune_slots[0] == RuneType::Water && p.rune_slots[1] == RuneType::Earth);
        action.rune_slots[0] = action.rune_slots[1] = int(RuneType::None);
        game.ApplyInventoryLayoutSync(p, action);
        CHECK(game.GetUsedCastleLoadoutPoints(p) == 2);
        p.pos = home;
        game.ApplyInventoryLayoutSync(p, action);
        CHECK(game.GetUsedCastleLoadoutPoints(p) == 0 && p.rune_slots[2] == RuneType::Catalyst);

        for (int flags = 0; flags < 8; ++flags) {
            action.weapon_mastery = (flags & 1) != 0;
            action.stat_upgrades = {(flags & 2) != 0, (flags & 4) != 0};
            auto packet = binary::EncodeClientActionPacket(action);
            binary::DecodedPacketHeader header;
            CHECK(binary::DecodePacketHeader(packet.data(), packet.size(), header) && header.version_ok);
            for (const auto& copy : {binary::DecodeClientActionPayload(header.payload, header.payload_size),
                                     ClientActionFromJson(ToJson(action))}) {
                CHECK(copy && copy->stat_upgrades == action.stat_upgrades && copy->weapon_mastery == action.weapon_mastery);
            }
            p.SetStatUpgrades(action.stat_upgrades);
            p.weapon_mastery = action.weapon_mastery;
            ServerSnapshotMessage snapshot;
            snapshot.players.push_back(SnapshotTranslation::BuildPlayerSnapshot(p));
            packet = binary::EncodeSnapshotPacket(snapshot);
            CHECK(binary::DecodePacketHeader(packet.data(), packet.size(), header) && header.version_ok);
            for (const auto& copy : {binary::DecodeSnapshotPayload(header.payload, header.payload_size),
                                     ServerSnapshotFromJson(ToJson(snapshot))}) {
                CHECK(copy && copy->players.size() == 1);
                Player guest;
                SnapshotTranslation::ApplyPlayerSnapshot(&guest, copy->players[0], "Guest");
                CHECK(guest.weapon_mastery == p.weapon_mastery && guest.stat_upgrades == p.stat_upgrades);
                CHECK(guest.hp == p.hp && guest.MaxHp() == p.MaxHp() && guest.max_mana == p.max_mana);
            }
        }
    }
};

int main() {
    try {
        for (auto mode : {MatchModeType::CastleCharge, MatchModeType::MostKillsTimed, MatchModeType::BestOfKills})
            CastleSkillTests().TestRewards(mode);
        CastleSkillTests().TestVictory();
        CastleSkillTests().TestStats();
        CastleSkillTests().TestRemoteLayout();
        std::cout << "Castle skill tests passed\n";
    } catch (const std::exception& e) {
        std::cerr << "Castle skill test failed at " << e.what() << '\n';
        return 1;
    }
}
