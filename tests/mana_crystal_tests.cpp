#include "core/game_app.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>

#include "gameplay/rune_rules.h"
#include "gameplay/snapshot_translation.h"
#include "net/binary_protocol.h"

#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(std::to_string(__LINE__) + " " #expr); } while (false)

struct ManaCrystalTests {
    GameApp game{false, true};
    GameState& state = game.state_;
    const GridCoord center{11, 11};

    ManaCrystalTests() {
        game.InitializeHeadlessAssets();
        state.map.width = state.map.height = 24;
        state.map.tiles.assign(24 * 24, TileType::Grass);
        state.match.match_running = true;
        state.match.zone_enabled = false;
        state.players.resize(3);
        for (int i = 0; i < 3; ++i) {
            auto& p = state.players[i];
            p.id = i;
            p.team = p.id == 2 ? Constants::kTeamBlue : Constants::kTeamRed;
            p.pos = state.map.CellCenterWorld({10 + p.id, 10});
            p.rune_slots[0] = RuneType::Water;
            p.mana = p.max_mana;
            SetPlayerRuneChargeCount(p, RuneType::Catalyst, 1);
        }
    }

    void Place(GridCoord cell, RuneType type) {
        Player& caster = state.players.front();
        caster.rune_cooldown_remaining.fill(0);
        caster.selected_rune_type = type;
        CHECK(game.TryPlaceRune(caster, state.map.CellCenterWorld(cell)));
        game.UpdateRunes(GetRuneActivationSeconds(type) + 0.001f);
        game.HandleEventsHost();
    }

    void Summon(std::array<int, 3> order = {-1, 0, 1}) {
        for (int dy : order) {
            CHECK(state.map_objects.empty());
            Place({center.x, center.y + dy}, dy == 0 ? RuneType::Catalyst : RuneType::Water);
        }
        CHECK(state.map_objects.size() == 1 && state.runes.empty() && state.projectiles.empty());
        const auto& crystal = state.map_objects.front();
        CHECK(crystal.cell == center && crystal.prototype_id == "mana_crystal");
        CHECK(crystal.type == ObjectType::Unit && crystal.hp == 300 && crystal.owner_player_id == 0);
        CHECK(crystal.state == MapObjectState::Spawning && !crystal.collision_enabled);
        CHECK(crystal.owner_team == Constants::kTeamRed && !game.IsTileRunePlaceable(center));
        CHECK(GetPlayerRuneChargeCount(state.players.front(), RuneType::Catalyst) == 0);
        CHECK(state.players.front().mana == state.players.front().max_mana -
              2 * GetRuneManaCost(RuneType::Water) - GetRuneManaCost(RuneType::Catalyst));
    }

    static void CheckLayouts() {
        std::array<int, 3> order{-1, 0, 1};
        do {
            ManaCrystalTests test;
            test.Summon(order);
        } while (std::next_permutation(order.begin(), order.end()));
        for (auto axis : {GridCoord{1, 0}, GridCoord{1, 1}, GridCoord{0, 2}}) {
            ManaCrystalTests test;
            test.Place(test.center, RuneType::Catalyst);
            test.Place({11 - axis.x, 11 - axis.y}, RuneType::Water);
            test.Place({11 + axis.x, 11 + axis.y}, RuneType::Water);
            CHECK(test.state.map_objects.empty() && test.state.runes.size() == 3);
        }
        ManaCrystalTests wave;
        wave.Place({11, 10}, RuneType::Catalyst);
        wave.Place({11, 11}, RuneType::Water);
        wave.Place({11, 12}, RuneType::Water);
        CHECK(wave.state.map_objects.empty() && wave.state.runes.size() == 1);
        CHECK(wave.state.runes.front().rune_type == RuneType::Catalyst);
        CHECK(wave.state.projectiles.size() == Constants::kIceWaveShardCount);
        for (const auto& shard : wave.state.projectiles) {
            CHECK(shard.animation_key == "ice_shard_projectile_idle" && shard.damage == 4);
        }
        // Isolate two shards from that cast. Water still repairs connected
        // ice at the original rate, independent of its combat damage.
        auto& shots = wave.state.projectiles;
        shots.resize(2);
        auto& enemy = wave.state.players[2];
        shots[0].pos = enemy.pos;
        shots[0].pos.y += Constants::kPlayerHitboxOffsetY;
        auto& walls = wave.state.ice_walls;
        for (int x : {5, 6}) {
            auto& wall = walls.emplace_back();
            wall.cell = {x, 5};
            wall.state = IceWallState::Active;
            wall.hp = 50;
        }
        shots[1].pos = wave.state.map.CellCenterWorld(walls.front().cell);
        const int before = enemy.hp;
        wave.game.UpdateProjectiles(.001f);
        CHECK(shots.empty() && enemy.hp == before - 4);
        CHECK(walls[0].hp == 56 && walls[1].hp == 54.5f);
    }

    void CheckAnimationAndSoundTiming() {
        Summon();
        using Cue = GameApp::CrystalCue;
        auto& crystal = state.map_objects.front();
        const auto* proto = game.FindObjectPrototype(crystal.prototype_id);
        CHECK(proto);
        Cue last = Cue::None;
        for (int tick = 0; tick < 84; ++tick) {
            const auto cue = game.AdvanceCrystalCue(crystal, last);
            if (tick == 0) CHECK(cue == Cue::Start);
            else if (tick == 15) CHECK(cue == Cue::Merge);
            else if (tick == 24) CHECK(cue == Cue::Form);
            else CHECK(cue == Cue::None);
            CHECK(game.AdvanceCrystalCue(crystal, last) == Cue::None);
            state.match.elapsed_seconds = 42.f + tick * float(Constants::kFixedDt);
            game.UpdateMapObjects(Constants::kFixedDt);
        }
        game.UpdateMapObjects(Constants::kFixedDt);
        CHECK(crystal.state == MapObjectState::Active);
        float time = -1;
        CHECK(game.ResolveMapObjectAnimation(crystal, *proto, game.sprite_metadata_tall_, &time) == "mana_crystal_idle");
        CHECK(time == 0.f);
        state.match.elapsed_seconds += 0.5f;
        game.UpdateMapObjects(0.5f);
        game.ResolveMapObjectAnimation(crystal, *proto, game.sprite_metadata_tall_, &time);
        CHECK(std::fabs(time - 0.5f) < 0.0001f);

        // A late join, then a corrected time, must not restart formation.
        Cue remote = Cue::None;
        CHECK(game.AdvanceCrystalCue(crystal, remote) == Cue::None);
        auto copy = crystal;
        copy.state = MapObjectState::Spawning;
        copy.state_time = 0.42f;
        CHECK(game.AdvanceCrystalCue(copy, remote) == Cue::None);
        remote = Cue::None;
        copy.state_time = 7.f / 60.f;
        CHECK(game.AdvanceCrystalCue(copy, remote) == Cue::Start);
        CHECK(game.AdvanceCrystalCue(copy, remote) == Cue::None);
        remote = Cue::None;
        copy.state_time = 0.305f;
        CHECK(game.AdvanceCrystalCue(copy, remote) == Cue::Merge);
        copy.state_time = 0.22f;
        CHECK(game.AdvanceCrystalCue(copy, remote) == Cue::None);
        copy.state_time = 0.25f;
        CHECK(game.AdvanceCrystalCue(copy, remote) == Cue::None);
        copy.state_time = 0.46f;
        CHECK(game.AdvanceCrystalCue(copy, remote) == Cue::Form);
        CHECK(game.ApplyObjectDamage(crystal.id, 300, 2, "melee"));
        CHECK(game.AdvanceCrystalCue(crystal, last) == Cue::Crack);
        CHECK(game.AdvanceCrystalCue(crystal, last) == Cue::None);
        // The guest receives the first dying snapshot ten ticks late.
        game.UpdateMapObjects(10.f / 60.f);
        CHECK(game.AdvanceCrystalCue(crystal, last) == Cue::Shatter);
        CHECK(game.AdvanceCrystalCue(crystal, remote) == Cue::Shatter);
        CHECK(game.AdvanceCrystalCue(crystal, last) == Cue::None);
        CHECK(game.AdvanceCrystalCue(crystal, remote) == Cue::None);
        game.UpdateMapObjects(0.25f);
        remote = Cue::None;
        CHECK(game.AdvanceCrystalCue(crystal, remote) == Cue::None);
    }

    void CheckSnapshot() {
        ServerSnapshotMessage snapshot;
        snapshot.players.push_back(SnapshotTranslation::BuildPlayerSnapshot(state.players[0]));
        const auto& crystal = state.map_objects.front();
        snapshot.map_objects.push_back(SnapshotTranslation::BuildMapObjectSnapshot(crystal));
        const auto packet = binary::EncodeSnapshotPacket(snapshot);
        binary::DecodedPacketHeader header;
        CHECK(binary::DecodePacketHeader(packet.data(), packet.size(), header));
        const auto binary = binary::DecodeSnapshotPayload(header.payload, header.payload_size);
        const auto json = ServerSnapshotFromJson(ToJson(snapshot));
        for (const auto* wire : {&binary, &json}) {
            CHECK(wire->has_value());
            Player replica;
            SnapshotTranslation::ApplyPlayerSnapshot(&replica, wire->value().players.at(0), "Wizard");
            CHECK(replica.ManaRegenPerSecond() == state.players[0].ManaRegenPerSecond());
            if (crystal.state == MapObjectState::Active) {
                CHECK(replica.status_effects.size() == 1);
                CHECK(replica.status_effects.front().composite_effect_id == "mana_regen_effect");
                CHECK(replica.status_effects.front().source_id == crystal.id);
            }
            const auto& object = wire->value().map_objects.at(0);
            CHECK(object.prototype_id == crystal.prototype_id && object.owner_team == crystal.owner_team);
            CHECK(object.state == int(crystal.state) && object.hp == crystal.hp);
            CHECK(object.state_time == crystal.state_time && object.death_duration == crystal.death_duration);
        }
    }

    void CheckAuraAndDamage() {
        Summon();
        Player& caster = state.players[0];
        Player& ally = state.players[1];
        Player& enemy = state.players[2];
        auto& crystal = state.map_objects.front();
        const Vector2 origin = state.map.CellCenterWorld(center);
        ally.pos = {origin.x + 1.5f * state.map.cell_size, origin.y + 2 * state.map.cell_size};
        game.UpdateMapObjects(0.12f);
        game.UpdateManaCrystalAuras();
        CHECK(caster.status_effects.empty() && !game.ApplyObjectDamage(crystal.id, 300, 2, "melee"));
        CheckSnapshot();
        game.UpdateMapObjects(1.3f);
        game.UpdateManaCrystalAuras();
        CHECK(crystal.state == MapObjectState::Active && crystal.collision_enabled);
        const auto& aura = caster.status_effects.at(0);
        CHECK(aura.IsActive() && aura.type == StatusEffectType::ManaCrystal && aura.is_buff && aura.visible);
        CHECK(aura.total_seconds == 0 && aura.remaining_seconds == 0 && aura.AnimationTime(2.5f) == 2.5f);
        CHECK(ally.status_effects.size() == 1 && enemy.status_effects.empty());
        CheckSnapshot();
        ally.pos.x += 0.01f;
        game.UpdateManaCrystalAuras();
        CHECK(ally.status_effects.empty());
        caster.mana = enemy.mana = 0;
        for (int tick = 0; tick < Constants::kTicksPerSecond; ++tick) {
            game.SimulatePlayerFromInput(caster, {}, Constants::kFixedDt);
            game.SimulatePlayerFromInput(enemy, {}, Constants::kFixedDt);
            game.UpdateManaCrystalAuras();
        }
        const float boosted_rate = 1.75f * caster.mana_regen_per_second;
        CHECK(std::fabs(caster.mana - boosted_rate) < 0.001f);
        CHECK(std::fabs(enemy.mana - enemy.mana_regen_per_second) < 0.001f);
        game.AddManaRegenerationStatus(caster, 6, 2);
        game.SimulatePlayerFromInput(caster, {}, 1.f);
        CHECK(std::fabs(caster.mana - (2 * boosted_rate + 2)) < 0.001f);
        game.CancelRegenerationStatuses(caster);
        game.UpdatePlayerStatusEffects(caster, 0.1f);
        CHECK(caster.status_effects.size() == 1 && caster.status_effects[0].IsActive());
        game.UpdateMapObjects(3600);
        CHECK(crystal.hp == 300 && crystal.state == MapObjectState::Active);
        CHECK(!game.ApplyObjectDamage(crystal.id, 10, ally.id, "melee"));
        CHECK(game.ApplyObjectDamage(crystal.id, 299, enemy.id, "melee"));
        CHECK(crystal.hp == 1 && crystal.collision_enabled);
        CHECK(game.ApplyObjectDamage(crystal.id, 1, enemy.id, "projectile"));
        game.UpdateManaCrystalAuras();
        CHECK(caster.status_effects.empty() && crystal.state == MapObjectState::Dying);
        CHECK(!crystal.collision_enabled && game.IsTileRunePlaceable(center));
        CHECK(crystal.death_duration > 1.5f);
        game.UpdateMapObjects(0.5f);
        CheckSnapshot();
        game.UpdateMapObjects(crystal.death_duration);
        CHECK(state.map_objects.empty() && game.mana_crystal_indices_.empty());
    }

    void CheckOverlap() {
        Summon();
        auto& caster = state.players[0];
        CHECK(game.CastRuntimeSpell({"mana_crystal", 1, caster.team, SpellDirection::Right, {9, 11}}));
        game.UpdateMapObjects(2.f);
        game.UpdateManaCrystalAuras();
        CHECK(caster.status_effects.size() == 1);
        CHECK(caster.ManaRegenPerSecond() == Constants::kManaCrystalRegenMultiplier * caster.mana_regen_per_second);
        CHECK(game.ApplyObjectDamage(caster.status_effects[0].source_id, 300, 2, "melee"));
        game.UpdateMapObjects(2.f);
        game.UpdateManaCrystalAuras();
        CHECK(caster.status_effects.size() == 1 && caster.status_effects[0].source_owner_player_id == 1);
        caster.alive = false;
        game.UpdateManaCrystalAuras();
        CHECK(caster.status_effects.empty() && state.map_objects.size() == 1);
        caster.alive = true;
        game.UpdateManaCrystalAuras();
        CHECK(caster.status_effects.size() == 1);
    }

    enum class BotScenario { NeedsMana, FullMana, AllyLeaves, OtherCrystalForms, CastleCharge };

    void CheckBotSupport(BotScenario scenario) {
        game.bot_profiles_ = ai::LoadProfiles("assets/bot_profiles.json");
        game.bot_slots_ = {{Constants::kTeamRed, ai::ProfileIndex(game.bot_profiles_, "guardian")}};
        state.match.mode_type = scenario == BotScenario::CastleCharge ? MatchModeType::CastleCharge
                                                                    : MatchModeType::MostKillsTimed;
        state.match.arena_center_world = state.map.CellCenterWorld(center);
        auto& home = state.castles.emplace_back();
        home.team = Constants::kTeamRed;
        home.cell = {1, 10};
        home.total_energy = game.GetCastleEnergyRequirementForLevel(1) + game.GetCastleEnergyRequirementForLevel(2);
        game.RefreshCastleDerivedState(home);
        auto& bot = state.players[0];
        auto& ally = state.players[1];
        bot.id = ai::kBotIdBase;
        bot.mana = 25;
        ally.mana = scenario == BotScenario::FullMana ? ally.max_mana : 4;
        state.players[2].pos = state.map.CellCenterWorld({18, 11});
        game.bot_director_.Reset(game, 42);
        bool setup = false;
        for (int tick = 0; tick < 220; ++tick) {
            game.SimulateHostGameplay(Constants::kFixedDt);
            const auto& brain = game.bot_director_.Bots()[0];
            if (setup || brain.goal.task != ai::Task::Setup) continue;
            setup = true;
            if (scenario == BotScenario::AllyLeaves) ally.pos = state.map.CellCenterWorld({22, 21});
            if (scenario == BotScenario::OtherCrystalForms) {
                // A teammate casts next to the recipe, leaving all three of the
                // bot's planned cells available. Save the unused Catalyst.
                const auto cell = brain.area.center;
                const int dx = ally.pos.x < state.map.CellCenterWorld(cell).x ? -1 : 1;
                CHECK(game.CastRuntimeSpell({"mana_crystal", ally.id, ally.team, SpellDirection::Right,
                                             {cell.x + dx, cell.y}}));
            }
        }
        CHECK(setup == (scenario != BotScenario::CastleCharge && scenario != BotScenario::FullMana));
        if (scenario != BotScenario::NeedsMana) {
            // After abandoning the plan the bot can deliver its charge home.
            const auto& metrics = game.bot_director_.Bots()[0].metrics;
            CHECK(GetPlayerRuneChargeCount(bot, RuneType::Catalyst) + metrics.deposits == 1);
            CHECK(metrics.spells.count("mana_crystal") == 0);
            if (scenario == BotScenario::OtherCrystalForms) {
                CHECK(game.mana_crystal_indices_.size() == 1);
                CHECK(state.map_objects.at(game.mana_crystal_indices_.front()).owner_player_id == ally.id);
            } else {
                CHECK(game.mana_crystal_indices_.empty());
            }
            return;
        }
        CHECK(game.bot_director_.Bots()[0].metrics.spells.at("mana_crystal") == 1);
        CHECK(game.mana_crystal_indices_.size() == 1);
        CHECK(ally.ManaRegenPerSecond() == Constants::kManaCrystalRegenMultiplier * ally.mana_regen_per_second);
    }
};

int main() {
    try {
        ManaCrystalTests::CheckLayouts();
        ManaCrystalTests{}.CheckAnimationAndSoundTiming();
        ManaCrystalTests{}.CheckAuraAndDamage();
        ManaCrystalTests{}.CheckOverlap();
        using Scenario = ManaCrystalTests::BotScenario;
        for (auto scenario : {Scenario::NeedsMana, Scenario::FullMana, Scenario::AllyLeaves,
                              Scenario::OtherCrystalForms, Scenario::CastleCharge}) {
            ManaCrystalTests{}.CheckBotSupport(scenario);
        }
        std::cout << "Mana Crystal tests passed\n";
    } catch (const std::exception& e) {
        std::cerr << "Mana Crystal test failed at " << e.what() << '\n';
        return 1;
    }
}
