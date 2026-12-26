#include "core/game_app.h"

#include <algorithm>
#include <iostream>
#include <stdexcept>

#include "gameplay/action_intent.h"
#include "gameplay/rune_rules.h"
#include "gameplay/snapshot_translation.h"
#include "net/binary_protocol.h"

#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(std::to_string(__LINE__) + " " #expr); } while (false)

struct TallGrassTests {
    static void CheckLayout() {
        TallGrassRenderer grass;
        TallGrassGrid patch;
        for (int x = 0; x < 6; ++x)
            patch.Mark(6, 2, x, 0, x < 3 ? GrassSpecies::Broadleaf : GrassSpecies::Fineblade);
        const auto layout = [&](TileType south) {
            grass.Layout(patch, {-1, -1}, {6, 2}, [&](GridCoord cell) {
                CHECK(cell.x >= 0 && cell.x < 6 && cell.y == 1);
                return south;
            });
            const auto& clumps = grass.Clumps();
            CHECK(!clumps.empty());
            CHECK(std::is_sorted(clumps.begin(), clumps.end(), [](const auto& a, const auto& b) {
                return a.root.y < b.root.y;
            }));
            return clumps;
        };
        const auto land = layout(TileType::Grass);
        const auto bank = layout(TileType::Water);
        CHECK(land.size() == bank.size());
        bool inset[2] = {};
        for (const auto& clump : land) {
            const auto found = std::find_if(bank.begin(), bank.end(), [&](const auto& other) {
                return other.bits == clump.bits && other.root.x == clump.root.x;
            });
            CHECK(found != bank.end() && clump.frame == found->frame && clump.species == found->species);
            CHECK(found->root.y <= Constants::kRuneCellSize);
            if (clump.root.y >= Constants::kRuneCellSize) {
                CHECK(clump.frame >= 3 && found->root.y == clump.root.y - 4.f);
                inset[clump.species] = true;
            } else {
                CHECK(found->root.y == clump.root.y);
            }
        }
        CHECK(inset[0] && inset[1]);
        // A patch at the bottom of the map has no southern tile to sample.
        patch.Mark(6, 2, 0, 1, GrassSpecies::Fineblade);
        grass.Layout(patch, {0, 1}, {0, 1}, [](GridCoord) -> TileType {
            throw std::runtime_error("Off-map shore lookup");
        });
        CHECK(!grass.Clumps().empty());
    }

    GameApp game{false, true};
    GameState& state = game.state_;
    static constexpr int blue = Constants::kTeamBlue;
    static constexpr int red = Constants::kTeamRed;
    static constexpr float dt = float(Constants::kFixedDt);

    TallGrassTests() {
        game.InitializeHeadlessAssets();
        state.map.width = state.map.height = 20;
        state.map.tiles.assign(400, TileType::Grass);
        state.map.tall_grass.Mark(20, 20, 9, 9, GrassSpecies::Broadleaf);
        state.map.tall_grass.Mark(20, 20, 9, 10, GrassSpecies::Fineblade);
        state.local_player_id = 0;
        state.match.match_running = true;
        state.match.zone_enabled = false;
        state.match.elapsed_seconds = 10;
        state.players.resize(3);
        for (auto& p : state.players) {
            p.id = int(&p - state.players.data());
            p.team = p.id == 1 ? red : blue;
            p.pos = state.map.CellCenterWorld({4 + 5 * p.id, 9});
            p.rune_slots[0] = p.selected_rune_type = RuneType::Fire;
        }
        state.UpdatePlayerVisibility();
    }

    void CheckSight() {
        auto& self = state.players[0];
        auto& foe = state.players[1];
        auto& scout = state.players[2];
        CHECK(foe.NotVisibleTo(state.LocalTeam()) && foe.OpacityTo(red) == 255);
        CHECK(game.TryPlaceRune(self, foe.pos));
        game.UpdateRunes(GetRuneActivationSeconds(RuneType::Fire) * Constants::kRuneVolatileActivationMultiplier + .01f);
        state.UpdatePlayerVisibility();
        CHECK(state.runes.front().active && foe.NotVisibleTo(blue));
        for (int y : {9, 10}) {
            foe.pos = state.map.CellCenterWorld({9, y});
            for (int dy = -2; dy <= 2; ++dy) {
                for (int dx = -2; dx <= 2; ++dx) {
                    scout.pos = state.map.CellCenterWorld({9 + dx, y + dy});
                    state.UpdatePlayerVisibility();
                    CHECK(foe.NotVisibleTo(blue) == (std::abs(dx) > 1 || std::abs(dy) > 1));
                    CHECK(scout.OpacityTo(blue) == 255);
                }
            }
        }
        scout.pos = foe.pos;
        scout.alive = false;
        state.UpdatePlayerVisibility();
        CHECK(foe.NotVisibleTo(blue));
        self.pos = state.map.CellCenterWorld({8, 11});
        state.UpdatePlayerVisibility();
        CHECK(foe.OpacityTo(blue) == 255);
        foe.pos = state.map.CellCenterWorld({12, 9});
        state.UpdatePlayerVisibility();
        CHECK(!foe.NotVisibleTo(blue));
    }

    void CheckActions() {
        auto& p = state.players[1];
        p.mana = 0;
        CHECK(!game.TryPlaceRune(p, p.pos) && !game.TryActivateItemSlot(p, 0));
        CHECK(p.NotVisibleTo(blue));
        p.mana = p.max_mana;
        CHECK(game.TryPlaceRune(p, p.pos));
        CHECK(p.OpacityTo(blue) == 255 && p.grass_reveal_remaining == .8f);
        int previous = 255;
        for (int tick = 1; tick <= 48; ++tick) {
            game.SimulateHostGameplay(dt);
            const int opacity = p.OpacityTo(blue);
            CHECK(opacity <= previous && p.OpacityTo(red) == 255);
            CHECK((opacity > 0) == (tick < 48));
            if (tick <= 32) CHECK(opacity == 255);
            if (tick > 33) CHECK(opacity < previous);
            previous = opacity;
        }
        for (const char* potion : {"health_small", "mana_small"}) {
            p.item_slots[0] = potion;
            p.item_slot_counts[0] = 1;
            CHECK(game.TryActivateItemSlot(p, 0));
            CHECK(p.OpacityTo(blue) == 255 && p.grass_reveal_remaining == .8f);
            for (int i = 0; i < 40; ++i) {
                game.latest_remote_inputs_[p.id] = {};
                game.SimulateHostGameplay(dt);
            }
            CHECK(p.OpacityTo(blue) < 255 && !p.NotVisibleTo(blue));
        }
        ActionIntent attack;
        attack.primary_pressed = true;
        game.UpdatePrimaryAttack(p, attack, dt);
        CHECK(p.grass_reveal_remaining == .8f && p.melee_active_remaining > 0);
        p.grass_reveal_remaining = 0;
        game.UpdatePrimaryAttack(p, attack, dt);
        CHECK(p.grass_reveal_remaining == 0);

        p.melee_cooldown_remaining = p.melee_active_remaining = 0;
        p.weapon_mastery = true;
        CHECK(game.TryEquipItem(p, "sword_item"));
        attack.primary_held = true;
        game.UpdatePrimaryAttack(p, attack, dt);
        CHECK(p.mastery_charge_seconds > 0 && p.grass_reveal_remaining == 0);
        attack.primary_pressed = attack.primary_held = false;
        game.UpdatePrimaryAttack(p, attack, dt);
        CHECK(p.grass_reveal_remaining == .8f);
    }

    void CheckBlindHook() {
        auto& self = state.players[0];
        auto& foe = state.players[1];
        CHECK(game.TryEquipItem(self, "tide_hook_item"));
        CHECK(game.TryEquipItem(self, "grappling_hook_item"));
        CHECK(game.TryStartGrapplingHook(self, GrappleAttachmentPoint(foe.pos)));
        CHECK(self.grass_reveal_remaining == .8f);
        for (int i = 0; i < 60 && !state.grappling_hooks.empty() &&
                            state.grappling_hooks.front().phase == GrapplingHookPhase::Firing; ++i)
            game.UpdateGrapplingHooks(dt);
        CHECK(state.grappling_hooks.size() == 1);
        const auto& hook = state.grappling_hooks.front();
        CHECK(hook.latched && hook.latch_target_id == foe.id);
        CHECK(foe.hp < foe.MaxHp() && foe.NotVisibleTo(blue));
        CHECK(!game.IsGrappleVisible(hook, blue) && game.IsGrappleVisible(hook, red));
        // A remote client must never steer the pulled wizard towards a rustle.
        const auto origin = self.pos;
        game.headless_ = false;
        game.UpdateGrapplingHooks(dt);
        game.headless_ = true;
        CHECK(self.pos.x == origin.x && self.pos.y == origin.y);
        game.UpdateGrapplingHooks(dt);
        CHECK(self.pos.x > origin.x);
        foe.RevealAction();
        CHECK(game.IsGrappleVisible(hook, blue));
    }

    void CheckSnapshots() {
        auto& foe = state.players[1];
        foe.vel = {51.f, 18.f};
        foe.knockback_ticks = 3;
        const auto hint = GrassRustleAnchor(foe.pos);
        CHECK(hint.x != foe.pos.x && hint.y != foe.pos.y);
        CHECK(GrassRustleAnchor(hint).x == hint.x && GrassRustleAnchor(hint).y == hint.y);
        ServerSnapshotMessage snapshot;
        snapshot.match_running = true;
        for (const auto& p : state.players) snapshot.players.push_back(SnapshotTranslation::BuildPlayerSnapshot(p));
        const auto json = ServerSnapshotFromJson(ToJson(snapshot));
        CHECK(json && json->players.at(1).opponent_opacity == 0);
        for (const int team : {red, blue}) {
            for (const int opacity : {0, 128, 255}) {
                snapshot.is_delta = opacity != 0;
                snapshot.players[1].opponent_opacity = opacity;
                const auto bytes = binary::EncodeSnapshotPacket(snapshot, team);
                binary::DecodedPacketHeader header;
                CHECK(binary::DecodePacketHeader(bytes.data(), bytes.size(), header) && header.version_ok);
                const auto copy = binary::DecodeSnapshotPayload(header.payload, header.payload_size);
                CHECK(copy && copy->players.size() == 3 && copy->is_delta == snapshot.is_delta);
                Player guest;
                SnapshotTranslation::ApplyPlayerSnapshot(&guest, copy->players.at(1), "Guest");
                const bool hidden = team == blue && opacity == 0;
                CHECK(guest.NotVisibleTo(team) == hidden && guest.OpacityTo(red) == 255);
                CHECK(guest.OpacityTo(blue) == opacity);
                CHECK(guest.pos.x == (hidden ? hint.x : foe.pos.x) && guest.pos.y == (hidden ? hint.y : foe.pos.y));
                CHECK(guest.vel.x == (hidden ? 0 : foe.vel.x) && guest.knockback_ticks == (hidden ? 0 : 3));
            }
        }
        // A newly spotted player must appear at the reported position, without
        // gliding in from the coarse hint that the opponent previously received.
        snapshot.is_delta = false;
        for (const int opacity : {255, 0, 255}) {
            snapshot.players[1].opponent_opacity = opacity;
            snapshot.players[1].pos_x = opacity ? 317.f : hint.x;
            snapshot.simulation_time_seconds += dt;
            game.ApplySnapshotToClientState(snapshot);
            game.UpdateClientVisualSmoothing(dt);
            CHECK(game.GetRenderPlayerPosition(1).x == snapshot.players[1].pos_x);
            CHECK(game.remote_position_samples_.at(1).size() == 1);
        }
    }

    void CheckBots() {
        game.bot_profiles_ = ai::LoadProfiles("assets/bot_profiles.json");
        game.bot_slots_ = {{red, 0}, {blue, 0}};
        CHECK(game.map_loader_.Load("assets/maps/twinlane_grass", &game.objects_database_, state.map));
        CHECK(game.BeginHostSimulation(42));
        const auto& brain = game.bot_director_.Bots().at(0);
        auto& observer = *game.FindPlayerById(brain.id);
        auto& enemy = *game.FindPlayerById(game.bot_director_.Bots().at(1).id);
        observer.pos = state.map.CellCenterWorld({19, 18});
        enemy.pos = state.map.CellCenterWorld({15, 16});
        const auto think = [&]() {
            state.match.elapsed_seconds += .5;
            state.UpdatePlayerVisibility();
            game.bot_director_.Tick(game, dt);
        };
        think();
        CHECK(brain.focus == -1);
        enemy.RevealAction();
        think();
        CHECK(brain.focus == enemy.id && brain.last_seen.x == enemy.pos.x);
        enemy.grass_reveal_remaining = 0.f;
        enemy.pos = state.map.CellCenterWorld({14, 16});
        think();
        CHECK(enemy.NotVisibleTo(observer.team) && brain.last_seen.x != enemy.pos.x);
        state.match.elapsed_seconds += 3;
        think();
        CHECK(brain.focus == -1);
    }
};

int main() {
    try {
        TallGrassTests::CheckLayout();
        TallGrassTests{}.CheckSight();
        TallGrassTests{}.CheckActions();
        TallGrassTests{}.CheckBlindHook();
        TallGrassTests{}.CheckSnapshots();
        TallGrassTests{}.CheckBots();
        std::cout << "Tall grass sight, reveals, snapshots and bots passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
