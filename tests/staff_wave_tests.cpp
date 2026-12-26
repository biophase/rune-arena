#include "core/game_app.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

#include <raymath.h>

#include "collision/collision_world.h"
#include "gameplay/snapshot_translation.h"
#include "net/binary_protocol.h"

#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(std::to_string(__LINE__) + " " #expr); } while (false)

struct StaffWaveTests {
    using Impact = StaffOrb::Impact;
    static constexpr float dt = float(Constants::kFixedDt);
    GameApp game{false, true};
    GameState& state = game.state_;

    StaffWaveTests() {
        game.InitializeHeadlessAssets();
        state.map.width = state.map.height = 24;
        state.map.tiles.assign(24 * 24, TileType::Grass);
        state.match.match_running = true;
        state.match.zone_enabled = false;
        state.match.elapsed_seconds = 10;
        state.players.resize(3);
        for (auto& p : state.players) {
            p.id = int(&p - state.players.data());
            p.team = p.id == 2 ? Constants::kTeamRed : Constants::kTeamBlue;
            p.pos = Cell(4 + p.id, 4);
            p.mana_regen_per_second = 0;
            p.mana = 10;
        }
        auto& caster = state.players[0];
        caster.pos = Cell(10, 10);
        caster.pos.y -= 3;  // Put the wave pivot in the center of the tile.
        caster.weapon_slots[0] = "staff_item";
    }

    Vector2 Cell(int x, int y) const { return state.map.CellCenterWorld({x, y}); }

    Rune& Place(RuneType type, GridCoord cell = {11, 10}, int owner = 2) {
        Rune& rune = state.runes.emplace_back();
        rune.id = state.next_entity_id++;
        rune.cell = cell;
        rune.active = true;
        rune.rune_type = type;
        rune.owner_player_id = owner;
        rune.owner_team = state.players[owner].team;
        return rune;
    }

    void TickAttack(Vector2 aim, bool press) {
        auto& caster = state.players[0];
        ClientInputMessage input;
        input.player_id = caster.id;
        input.primary_pressed = press;
        input.aim_x = caster.pos.x + aim.x * 200;
        input.aim_y = caster.pos.y + aim.y * 200;
        game.SimulatePlayerFromInput(caster, input, dt);
        if (caster.melee_active_remaining > 0) game.HandleMeleeHit(caster);
    }

    void Swing(Vector2 aim = {1, 0}) {
        TickAttack(aim, true);
        for (int i = 0; i < 14; ++i) TickAttack({-1, 0}, false);
        CHECK(state.staff_orbs.empty());  // The windup can't activate a rune.
        for (int i = 0; i < 6; ++i) TickAttack({-1, 0}, false);
    }

    StaffOrb& Shoot(RuneType element, int caster = 0, Vector2 aim = {1, 0}) {
        auto& orb = state.staff_orbs.emplace_back();
        orb.id = state.next_entity_id++;
        orb.owner_player_id = caster;
        orb.owner_deaths = state.players[caster].deaths;
        orb.team = state.players[caster].team;
        orb.element = element;
        orb.direction = Vector2Normalize(aim);
        orb.origin = game.GetPlayerMeleeRotationOrigin(state.players[caster]);
        return orb;
    }

    static void CheckSelection() {
        for (GridCoord axis : {GridCoord{1, 0}, {-1, 0}, {0, 1}, {0, -1}}) {
            for (bool reverse : {true, false}) {
                StaffWaveTests t;
                const GridCoord middle{10 + axis.x, 10 + axis.y};
                t.Place(RuneType::Fire, middle, 0);
                t.Place(RuneType::Earth, {middle.x + axis.y, middle.y - axis.x}, 1);
                t.Place(RuneType::Water, {middle.x - axis.y, middle.y + axis.x}, 2);
                auto& s = t.state;
                if (reverse) std::reverse(s.runes.begin(), s.runes.end());
                t.Swing({float(axis.x), float(axis.y)});
                CHECK(s.players[0].mana == 9 && s.runes.size() == 3 && s.staff_orbs.size() == 1);
                const auto& orb = s.staff_orbs.front();
                CHECK(orb.element == RuneType::Water && orb.Valid() && orb.team == s.players[0].team);
                CHECK(std::abs(orb.direction.x - axis.x) < .001f && std::abs(orb.direction.y - axis.y) < .001f);
                CHECK(std::all_of(s.runes.begin(), s.runes.end(), [](const auto& r) { return r.active; }));
            }
        }
        for (int owner = 0; owner <= 2; ++owner) {
            StaffWaveTests t;
            t.Place(RuneType::Arcane, {11, 11}, owner);
            t.state.players[0].mana = 5;
            t.Swing({2, 1});
            CHECK(t.state.players[0].mana == 0 && t.state.staff_orbs.size() == 1);
            const auto& orb = t.state.staff_orbs[0];
            CHECK(orb.element == RuneType::Arcane && std::abs(orb.direction.x - 2 * orb.direction.y) < .001f);
            t.game.UpdateStaffOrbs(.41f);
            CHECK(orb.impact == Impact::Blink && orb.Valid());
            CHECK(std::abs(Vector2Distance(orb.origin, orb.landing) - 4 * t.state.map.cell_size) < .001f);
        }
    }

    static void CheckOrbCostsAndRanges() {
        StaffWaveTests low;
        auto& caster = low.state.players[0];
        caster.mana = 4.99f;
        low.state.players[2].pos = low.Cell(11, 10);
        low.Place(RuneType::Fire);
        low.Place(RuneType::Arcane, {11, 11}); // First counterclockwise, even when unaffordable.
        low.Swing();
        CHECK(low.state.staff_orbs.empty() && caster.mana == 4.99f);
        CHECK(low.state.players[2].hp == Constants::kMaxHp - 5);

        for (auto element : {RuneType::Fire, RuneType::Water, RuneType::Earth}) {
            StaffWaveTests t;
            t.Place(element);
            t.state.players[0].mana = 1;
            t.Swing();
            CHECK(t.state.staff_orbs.size() == 1 && t.state.players[0].mana == 0);
            t.game.UpdateStaffOrbs(.81f);
            const auto& orb = t.state.staff_orbs.at(0);
            CHECK(orb.impact == Impact::Pop && orb.Valid());
            CHECK(Vector2Equals(orb.Position(orb.age), t.Cell(18, 10)));
        }
    }

    static void CheckGuards() {
        for (int mode = 0; mode < 10; ++mode) {
            StaffWaveTests t;
            auto& caster = t.state.players[0];
            auto& enemy = t.state.players[2];
            enemy.pos = t.Cell(11, 10);
            auto& rune = t.Place(RuneType::Fire);
            switch (mode) {
                case 0: caster.mana = 0; break;
                case 1: caster.mana = .99f; break;
                case 2: caster.weapon_slots[0].clear(); break;
                case 3: rune.active = false; break;
                case 4: rune.rune_type = RuneType::Catalyst; break;
                case 5: rune.fire_storm_temporary = true; break;
                case 6: rune.castle_charging = true; break;
                case 7: rune.rune_type = RuneType::Earth; rune.earth_trap_state = EarthRuneTrapState::RootedIdle; break;
                case 8: rune.cell.x = 12; break;
                case 9: rune.rune_type = RuneType::FireStormDummy; break;
            }
            const auto before = caster.mana;
            t.Swing();
            CHECK(caster.mana == before && t.state.staff_orbs.empty());
            CHECK(enemy.hp == Constants::kMaxHp - 5 && enemy.knockback_ticks > 0);
        }
        for (bool start_unarmed : {true, false}) {
            StaffWaveTests t;
            auto& slot = t.state.players[0].weapon_slots[0];
            t.Place(RuneType::Earth);
            if (start_unarmed) slot.clear();
            t.TickAttack({1, 0}, true);
            slot = start_unarmed ? "staff_item" : "";
            for (int i = 0; i < 19; ++i) t.TickAttack({1, 0}, false);
            CHECK(t.state.staff_orbs.size() == (start_unarmed ? 0u : 1u));
        }
    }

    void CheckHostMatch() {
        // Activate an opponent's real tile twice through the normal fixed-step
        // input path. Neither placement cost nor cooldown is paid by the staff.
        auto& caster = state.players[0];
        auto& enemy = state.players[2];
        enemy.rune_slots[0] = enemy.selected_rune_type = RuneType::Water;
        enemy.mana = enemy.max_mana;
        enemy.pos = Cell(13, 10);
        CHECK(game.TryPlaceRune(enemy, Cell(11, 10)));
        const int rune_id = state.runes.at(0).id;
        CHECK(!state.runes[0].active);
        for (auto& player : state.players) {
            auto& input = game.latest_remote_inputs_[player.id];
            input.player_id = player.id;
            input.aim_x = player.pos.x + 200;
            input.aim_y = player.pos.y;
        }
        for (int i = 0; i < 240 && !state.runes.at(0).active; ++i) game.SimulateHostGameplay(dt);
        CHECK(state.runes.at(0).active);
        enemy.pos = Cell(15, 10);
        enemy.mana = 20;
        for (int i = 0; i < 2; ++i) {
            game.latest_remote_inputs_.at(caster.id).primary_pressed = true;
            for (int tick = 0; tick < 95; ++tick) game.SimulateHostGameplay(dt);
            CHECK(caster.mana == 10 - (i + 1));
            CHECK(enemy.mana == 20 - 5 * (i + 1));
            CHECK(state.runes.size() == 1 && state.runes[0].active && state.runes[0].id == rune_id);
            CHECK(state.staff_orbs.empty() && enemy.status_effects.size() == 1);
        }
    }

    static void CheckSweeps() {
        const Rectangle box{10, 10, 10, 10};
        const auto corner = CollisionWorld::SweptCircleEntry({0, 0}, {20, 20}, 2, box);
        CHECK(corner && std::abs(*corner - (10.f - std::sqrt(2.f)) / 20) < .0001f);
        CHECK(!CollisionWorld::SweptCircleVsAabb({0, 0}, {8.5f, 8.5f}, 2, box));
        CHECK(CollisionWorld::SweptCircleEntry({12, 12}, {12, 12}, 2, box) == 0.f);
        CHECK(CollisionWorld::SweptCircleEntry({0, 15}, {8, 15}, 2, box) == 1.f);
        CHECK(CollisionWorld::SweptCircleEntry({30, 15}, {10, 15}, 2, box) == .4f);
    }

    void CheckWaterAndEarth() {
        auto& ally = state.players[1];
        auto& enemy = state.players[2];
        enemy.pos = Cell(13, 10);
        ally.pos = Cell(15, 10);
        ally.hp = 80;
        Shoot(RuneType::Water);
        game.UpdateStaffOrbs(.6f);  // One long tick crosses both wizards.
        CHECK(enemy.mana == 5 && ally.mana == 10 && enemy.hp == Constants::kMaxHp);
        CHECK(state.staff_orbs.back().impact == Impact::Shock && state.staff_orbs.back().target_id == enemy.id);
        CHECK(game.GetPlayerMovementSpeedMultiplier(enemy) == Constants::kFrozenMovementSpeedMultiplier);
        CHECK(enemy.status_effects.size() == 1 && enemy.status_effects.front().type == StatusEffectType::Frozen);
        CHECK(enemy.status_effects.front().remaining_seconds == Constants::kFrozenStatusDurationSeconds);
        enemy.mana = 1;
        Shoot(RuneType::Water);
        game.UpdateStaffOrbs(.3f);
        CHECK(enemy.mana == 0 && enemy.status_effects.size() == 1);
        game.UpdatePlayerStatusEffects(enemy, Constants::kFrozenStatusDurationSeconds);
        CHECK(game.GetPlayerMovementSpeedMultiplier(enemy) == 1);
        Shoot(RuneType::Earth);
        game.UpdateStaffOrbs(.55f);
        CHECK(ally.hp == 90 && state.staff_orbs.back().impact == Impact::Heal);
        enemy.pos.y -= 64;
        Shoot(RuneType::Water);
        game.UpdateStaffOrbs(.55f);
        CHECK(ally.mana == 16 && state.staff_orbs.back().impact == Impact::RestoreMana);
        CHECK(ally.status_effects.empty());
        ally.mana = ally.max_mana - 1;
        ally.hp = Constants::kMaxHp - 1;
        Shoot(RuneType::Water);
        Shoot(RuneType::Earth);
        game.UpdateStaffOrbs(.55f);
        CHECK(ally.mana == ally.max_mana && ally.hp == Constants::kMaxHp);
    }

    void CheckFire() {
        auto& ally = state.players[1];
        auto& enemy = state.players[2];
        ally.pos = Cell(12, 10);
        enemy.pos = Cell(14, 10);
        Shoot(RuneType::Fire);
        game.UpdateStaffOrbs(.5f);
        CHECK(enemy.hp == 92 && ally.hp == Constants::kMaxHp);
        game.UpdatePlayerStatusEffects(enemy, 1.f);
        CHECK(enemy.hp == 90 && enemy.status_effects.size() == 1);
        Shoot(RuneType::Fire, ally.id);
        game.UpdateStaffOrbs(.3f);
        CHECK(enemy.hp == 82 && enemy.status_effects.size() == 1);
        CHECK(enemy.status_effects[0].source_owner_player_id == ally.id);
        CHECK(enemy.status_effects[0].remaining_seconds == Constants::kBurningStatusDurationSeconds);
        for (int i = 0; i <= 240; ++i) game.UpdatePlayerStatusEffects(enemy, dt);
        CHECK(enemy.hp == 74 && enemy.status_effects.empty());
        enemy.hp = 9;
        Shoot(RuneType::Fire);
        game.UpdateStaffOrbs(.43f);
        game.UpdatePlayerStatusEffects(enemy, .5f);
        CHECK(!enemy.alive && state.players[0].kills == 1 && enemy.status_effects.empty());
    }

    void CheckSolids() {
        auto& enemy = state.players[2];
        enemy.pos = Cell(16, 10);
        const int id = game.SpawnObjectInstanceAtCell("training_dummy", {13, 10});
        auto* dummy = game.FindMapObjectById(id);
        CHECK(dummy);
        game.FinishMapObjectSpawn(*dummy);
        const int before = dummy->hp;
        Shoot(RuneType::Fire);
        game.UpdateStaffOrbs(.5f);
        CHECK(enemy.hp == Constants::kMaxHp && dummy->hp == before - 8);
        CHECK(state.staff_orbs.back().impact == Impact::IgniteObject);
        game.UpdateStaffOrbs(.5f);
        CHECK(dummy->hp == before - 9);
        Shoot(RuneType::Fire);
        game.UpdateStaffOrbs(.3f);
        for (int i = 0; i < 250; ++i) game.UpdateStaffOrbs(dt);
        CHECK(dummy->hp == before - 26 && state.staff_orbs.empty());
        auto& wall = state.ice_walls.emplace_back();
        wall.cell = {12, 10};
        wall.id = state.next_entity_id++;
        wall.state = IceWallState::Active;
        wall.owner_team = enemy.team;
        const float hp = wall.hp;
        Shoot(RuneType::Fire);
        game.UpdateStaffOrbs(.35f);
        CHECK(wall.hp == hp - 8 && state.staff_orbs.back().impact == Impact::Pop);
        Shoot(RuneType::Arcane);
        game.UpdateStaffOrbs(.35f);
        const auto& p = state.players[0];
        CHECK(p.pos.x + Constants::kPlayerHitboxWidth * .5f <= 12 * 32);
        CHECK(p.pos.x > 11 * 32 && game.StaffLandingClear(p.pos, p.id));
    }

    void CheckBlink() {
        auto& caster = state.players.front();
        const auto origin = caster.pos;
        const auto water = [&](int x) -> TileType& { return state.map.tiles[10 * state.map.width + x]; };
        water(14) = TileType::Water;
        Shoot(RuneType::Arcane);
        game.UpdateStaffOrbs(.41f);
        CHECK(state.staff_orbs.back().impact == Impact::Pop && Vector2Equals(caster.pos, origin));
        water(14) = TileType::Grass;
        water(12) = TileType::Water;
        Shoot(RuneType::Arcane);
        caster.deaths++;
        game.UpdateStaffOrbs(.41f);
        CHECK(state.staff_orbs.back().impact == Impact::Pop && Vector2Equals(caster.pos, origin));
        Shoot(RuneType::Arcane);
        caster.pos.y -= 9;
        caster.knockback_ticks = 2;
        caster.riding_band = true;
        auto& hook = state.grappling_hooks.emplace_back();
        hook.owner_player_id = caster.id;
        game.UpdateStaffOrbs(.41f);
        auto orb = state.staff_orbs.back();
        CHECK(orb.impact == Impact::Blink && orb.Valid() && orb.departure.y == origin.y - 9);
        CHECK(Vector2Equals(caster.pos, Cell(14, 10)) && Vector2Equals(caster.pos, orb.landing));
        CHECK(!hook.alive && !caster.riding_band && !caster.knockback_ticks);
        water(12) = TileType::Grass;
        caster.pos = origin;
        auto& enemy = state.players[2];
        enemy.pos = Cell(13, 10);
        Shoot(RuneType::Arcane);
        game.UpdateStaffOrbs(.3f);
        CHECK(state.staff_orbs.back().impact == Impact::Blink);
        CHECK(!CheckCollisionRecs(game.GetPlayerCollisionRect(caster), game.GetPlayerCollisionRect(enemy)));
        CHECK(enemy.pos.x - caster.pos.x >= 15 && enemy.pos.x - caster.pos.x <= 16);
        caster.pos = Cell(23, 10);
        Shoot(RuneType::Arcane);
        game.UpdateStaffOrbs(.1f);
        CHECK(game.StaffLandingClear(caster.pos, caster.id) && caster.pos.x < 24 * 32);
        game.UpdateStaffOrbs(1.f);
        CHECK(state.staff_orbs.empty());
    }

    void CheckWire() {
        auto& enemy = state.players[2];
        enemy.pos = Cell(11, 10);
        Shoot(RuneType::Water);
        Shoot(RuneType::Fire);
        Shoot(RuneType::Arcane);
        game.UpdateStaffOrbs(.2f);
        Shoot(RuneType::Earth);
        ServerSnapshotMessage snapshot;
        snapshot.staff_orbs = state.staff_orbs;
        snapshot.removed_staff_orb_ids = {26, 42};
        snapshot.players.push_back(SnapshotTranslation::BuildPlayerSnapshot(enemy));
        const auto binaryCopy = [&]() {
            auto bytes = binary::EncodeSnapshotPacket(snapshot);
            binary::DecodedPacketHeader header;
            CHECK(binary::DecodePacketHeader(bytes.data(), bytes.size(), header) && header.version_ok);
            return binary::DecodeSnapshotPayload(header.payload, header.payload_size);
        };
        for (const auto& copy : {binaryCopy(), ServerSnapshotFromJson(ToJson(snapshot))}) {
            CHECK(copy && copy->staff_orbs.size() == 4 && copy->players.size() == 1);
            CHECK(copy->removed_staff_orb_ids == snapshot.removed_staff_orb_ids);
            const auto& orbs = copy->staff_orbs;
            CHECK(orbs[0].impact == Impact::Shock && orbs[0].target_id == enemy.id);
            CHECK(orbs[1].impact == Impact::Pop && orbs[1].element == RuneType::Fire);
            CHECK(orbs[2].impact == Impact::Blink && Vector2Equals(orbs[2].landing, state.players[0].pos));
            CHECK(orbs[3].impact == Impact::Flying && orbs[3].element == RuneType::Earth);
            Player recipient;
            SnapshotTranslation::ApplyPlayerSnapshot(&recipient, copy->players[0], "Guest");
            CHECK(recipient.status_effects.size() == 2 && recipient.mana == 5 && recipient.hp == 92);
            CHECK(recipient.status_effects.back().origin_source_id == StaffOrb::kBurnSource);
        }
        auto& orb = snapshot.staff_orbs.back();
        orb.element = RuneType::Arcane;
        orb.age = .41f;
        CHECK(!binaryCopy() && !ServerSnapshotFromJson(ToJson(snapshot)));
        orb.age = 0;
        orb.element = RuneType::Catalyst;
        CHECK(!binaryCopy() && !ServerSnapshotFromJson(ToJson(snapshot)));
        orb.element = RuneType::Water;
        orb.direction.x = 2;
        CHECK(!binaryCopy() && !ServerSnapshotFromJson(ToJson(snapshot)));
        orb.direction.x = 1;
        orb.age = std::numeric_limits<float>::quiet_NaN();
        CHECK(!binaryCopy());
        orb.age = 0;
        orb.impact = Impact::Blink;
        orb.impact_age = 0;
        CHECK(!binaryCopy() && !ServerSnapshotFromJson(ToJson(snapshot)));
    }

    static void CheckAssets() {
        SpriteMetadataLoader sheet;
        CHECK(sheet.LoadFromFile(Constants::kSpriteMetadataPath, false));
        for (const auto* key : {"fire_rune_border", "water_rune_border", "earth_rune_border", "arcane_rune_border",
                                "volatile_cast_effect", "arcane_puff", "arcane_spark", "arcane_shard"})
            CHECK(sheet.HasAnimation(key));
        CHECK(FileExists(Constants::kSfxVolatileCastPath) && FileExists(Constants::kStaffShineShaderPath));
        for (const auto* key : {"staff_wave", "staff_orb", "staff_glass", "staff_pop", "staff_flame", "staff_spark"}) {
            Image cel = LoadAsepriteTile(Constants::kStaffMagicPath, key);
            CHECK(cel.data && cel.width == 64 && cel.height == 64);
            UnloadImage(cel);
        }
    }
};

int main() {
    try {
        StaffWaveTests::CheckAssets();
        StaffWaveTests::CheckSelection();
        StaffWaveTests::CheckOrbCostsAndRanges();
        StaffWaveTests::CheckGuards();
        StaffWaveTests::CheckSweeps();
        StaffWaveTests().CheckHostMatch();
        StaffWaveTests().CheckWaterAndEarth();
        StaffWaveTests().CheckFire();
        StaffWaveTests().CheckSolids();
        StaffWaveTests().CheckBlink();
        StaffWaveTests().CheckWire();
        std::cout << "Staff wave tests passed\n";
    } catch (const std::exception& e) {
        std::cerr << "Staff wave test failed at " << e.what() << '\n';
        return 1;
    }
}
