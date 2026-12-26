#include "core/game_app.h"

#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

#include "gameplay/rune_rules.h"
#include "net/binary_protocol.h"

#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(std::to_string(__LINE__) + " " #expr); } while (false)

struct BreachTests {
    GameApp game{false, true};
    GameState& state = game.state_;
    static constexpr GridCoord earth{10, 10};
    static constexpr GridCoord fire{9, 10};

    BreachTests() {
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
            p.pos = state.map.CellCenterWorld({9 + p.id, 9});
            p.rune_slots[0] = RuneType::Fire;
            p.rune_slots[1] = RuneType::Earth;
            p.mana = p.max_mana;
        }
    }

    void Place(GridCoord cell, RuneType type) {
        auto& caster = state.players[0];
        caster.rune_cooldown_remaining.fill(0);
        caster.selected_rune_type = type;
        CHECK(game.TryPlaceRune(caster, state.map.CellCenterWorld(cell)));
        game.UpdateRunes(GetRuneActivationSeconds(type) + .001f);
        game.HandleEventsHost();
    }

    void Cast() {
        CHECK(game.CastRuntimeSpell({"breach", 0, Constants::kTeamRed, SpellDirection::Right, fire, {fire, earth}}));
    }

    BreachDrill& Drill() { return state.breach_drills.at(0); }

    void Step(int ticks = 1) {
        for (int i = 0; i < ticks; ++i) game.UpdateBreaches(Constants::kFixedDt);
    }

    int MaxRangeTick() const {
        const float distance = BreachCast::kRangeTiles * state.map.cell_size;
        return int(std::ceil((BreachCast::kFormation + BreachCast::FlightTimeTo(distance)) / Constants::kFixedDt));
    }

    void AwaitContact() {
        const int timeout = MaxRangeTick();
        for (int i = 0; i < timeout && Drill().cast.contact_age < 0 && Drill().cast.end_age < 0; ++i) Step();
        CHECK(Drill().cast.contact_age >= BreachCast::kFormation);
    }

    void Impact() {
        Cast();
        Step(47);
        CHECK(Drill().cast.age < BreachCast::kFormation && Drill().cast.contact_age == -1);
        Step();
        CHECK(Drill().cast.age == BreachCast::kFormation);
        AwaitContact();
    }

    MapObjectInstance& Spawn(const char* type, GridCoord cell, int owner = 2) {
        const int id = game.SpawnObjectInstanceAtCell(type, cell);
        auto* o = game.FindMapObjectById(id);
        CHECK(o);
        o->owner_team = state.players[owner].team;
        o->owner_player_id = owner;
        game.FinishMapObjectSpawn(*o);
        return *o;
    }

    static void CheckRecipes() {
        for (auto dir : {SpellDirection::Left, SpellDirection::Right, SpellDirection::Top, SpellDirection::Bottom}) {
            BreachTests t;
            const auto axis = BreachCast{1, earth, dir}.Axis();
            t.Place(earth, RuneType::Earth);
            t.Place({earth.x - int(axis.x), earth.y - int(axis.y)}, RuneType::Fire);
            CHECK(t.state.breach_drills.size() == 1 && t.state.runes.empty());
            CHECK(t.Drill().cast.direction == dir && t.Drill().cast.earth == earth);
            CHECK(t.Drill().owner_player_id == 0 && t.Drill().owner_team == Constants::kTeamRed);
        }
        BreachTests diagonal;
        diagonal.Place(earth, RuneType::Earth);
        diagonal.Place({9, 9}, RuneType::Fire);
        CHECK(diagonal.state.runes.size() == 2 && diagonal.state.breach_drills.empty());
        BreachTests spray;
        spray.Place(fire, RuneType::Fire);
        spray.Place(earth, RuneType::Earth);
        CHECK(spray.state.breach_drills.empty() && spray.state.runes.empty());
        CHECK(spray.state.map_objects.at(0).prototype_id == "hot-earth-emitter(earth)");
    }

    void CheckFullHit() {
        auto& ally = state.players[1];
        auto& enemy = state.players[2];
        ally.pos = state.map.CellCenterWorld({11, 10});
        enemy.pos = state.map.CellCenterWorld({14, 10});
        Impact();
        CHECK(Drill().cast.target == BreachCast::Target::Player && Drill().cast.target_id == enemy.id);
        const float expected = 4 * state.map.cell_size - Constants::kPlayerHitboxWidth / 2;
        CHECK(std::abs(Drill().cast.stop_distance - expected) < .001f);
        CHECK(ally.hp == 100 && enemy.hp == 97);
        Step(227);
        CHECK(enemy.hp > 25 && Drill().cast.end_age < 0);
        Step();
        CHECK(std::abs(Drill().cast.end_age - Drill().cast.contact_age - 3.8f) < .0001f);
        CHECK(enemy.hp == 25 && Drill().cast.damage == 75);
        Step(60);
        CHECK(state.breach_drills.empty() && enemy.hp == 25);
    }

    void CheckDodge() {
        auto& enemy = state.players[2];
        enemy.pos = state.map.CellCenterWorld({12, 10});
        auto& behind = Spawn("training_dummy", {13, 10});
        Impact();
        Step(35);
        const int hp = enemy.hp;
        CHECK(hp < 97 && hp > 25);
        enemy.pos.y += 32;
        Step();  // A pulse would be due on this tick.
        CHECK(Drill().cast.end_age == Drill().cast.age && enemy.hp == hp);
        enemy.pos.y -= 32;
        Step(300);
        CHECK(enemy.hp == hp && behind.hp == 1000 && state.breach_drills.empty());
    }

    void CheckLethal() {
        auto& enemy = state.players[2];
        enemy.pos = state.map.CellCenterWorld({13, 10});
        enemy.hp = 5;
        Impact();
        Step(12);
        CHECK(!enemy.alive && state.players[0].kills == 1 && Drill().cast.damage == 5);
        CHECK(Drill().cast.end_age == Drill().cast.age);
        enemy.alive = true;
        enemy.hp = 100;
        Step(25);
        CHECK(enemy.hp == 100 && state.breach_drills.empty());
    }

    void CheckBotEscape() {
        game.bot_profiles_ = ai::LoadProfiles("assets/bot_profiles.json");
        game.bot_slots_ = {{Constants::kTeamBlue, 0}};
        state.match.arena_center_world = state.map.CellCenterWorld(earth);
        auto& victim = state.players[2];
        victim.id = ai::kBotIdBase;
        victim.pos = state.map.CellCenterWorld({13, 10});
        victim.mana = 0;
        game.bot_director_.Reset(game, 42);
        Impact();
        for (int i = 0; i < 90; ++i) game.SimulateHostGameplay(Constants::kFixedDt);
        CHECK(game.bot_director_.Bots()[0].metrics.dodges > 0);
        CHECK(victim.hp > 75 && state.breach_drills.empty());
    }

    void CheckBotSiege(bool friendly) {
        game.bot_profiles_ = ai::LoadProfiles("assets/bot_profiles.json");
        game.bot_slots_ = {{Constants::kTeamRed, ai::ProfileIndex(game.bot_profiles_, "guardian")}};
        state.match.arena_center_world = state.map.CellCenterWorld(earth);
        auto& crystal = Spawn("mana_crystal", {16, 10}, friendly ? 1 : 2);
        const int id = crystal.id;
        state.players.resize(1);
        state.players.front().id = ai::kBotIdBase;
        game.bot_director_.Reset(game, 42);
        for (int i = 0; i < 245; ++i) game.SimulateHostGameplay(Constants::kFixedDt);
        const auto& spells = game.bot_director_.Bots()[0].metrics.spells;
        if (friendly) {
            CHECK(spells.count("breach") == 0 && game.FindMapObjectById(id)->hp == 300);
        } else {
            CHECK(spells.at("breach") == 1 && game.FindMapObjectById(id)->hp < 300);
        }
    }

    void CheckStructures() {
        auto& crystal = Spawn("mana_crystal", {14, 10});
        Impact();
        CHECK(crystal.hp == 294);
        Step(228);
        CHECK(crystal.hp == 150 && Drill().cast.end_age > 0 && Drill().cast.damage == 150);
        Step(30);
        Cast();
        Step(300);
        CHECK(crystal.hp == 0 && crystal.state == MapObjectState::Dying);

        BreachTests flower;
        // The flower's vulnerable base occupies the bottom cell of its two-tile footprint.
        auto& bloom = flower.Spawn("fire_flower", {12, 9});
        flower.Impact();
        CHECK(bloom.hp == 94);
        flower.Step(156);
        CHECK(bloom.hp == 0 && flower.Drill().cast.end_age >= 0);

        BreachTests wall;
        auto& w = wall.state.ice_walls.emplace_back();
        w.cell = {12, 10};
        w.id = wall.state.next_entity_id++;
        w.owner_team = Constants::kTeamBlue;
        w.state = IceWallState::Active;
        wall.state.players[2].pos = wall.state.map.CellCenterWorld({12, 10});
        wall.Impact();
        CHECK(wall.Drill().cast.target == BreachCast::Target::Wall && w.hp == Constants::kIceWallMaxHp - 6);
        wall.Step(160);
        CHECK(w.hp == 0 && w.state == IceWallState::Dying && wall.state.players[2].hp == 100);
    }

    void CheckObstacles() {
        for (const char* type : {"column_1", "mana_crystal", "castle"}) {
            BreachTests t;
            auto& o = t.Spawn(type, {12, 10}, 0);
            t.state.players[2].pos = t.state.map.CellCenterWorld({14, 10});
            const int hp = o.hp;
            t.Impact();
            CHECK(t.Drill().cast.end_age == t.Drill().cast.contact_age);
            t.Step(300);
            CHECK(t.state.players[2].hp == 100 && o.hp == hp);
        }
        auto& dummy = Spawn("training_dummy", {13, 10});
        Impact();
        Step(228);
        CHECK(dummy.hp == 925);
    }

    void CheckBrokenTarget() {
        const int id = Spawn("vase_1", {12, 10}).id;
        Impact();
        CHECK(game.FindMapObjectById(id)->hp == 47);
        CHECK(game.ApplyObjectDamage(id, 50, 0, "melee"));
        const int replacement = Spawn("training_dummy", {12, 10}).id;
        Step(20);
        CHECK(Drill().cast.end_age > 0 && Drill().cast.damage == 3);
        CHECK(game.FindMapObjectById(replacement)->hp == 1000);
    }

    void CheckMiss() {
        CHECK(BreachCast::Speed(0) < Constants::kProjectileSpeed);
        CHECK(BreachCast::Speed(.2f) == Constants::kProjectileSpeed * 1.25f);
        CHECK(BreachCast::Speed(.5f) == BreachCast::Speed(.2f));
        CHECK(std::abs(BreachCast::Travel(.7f) - BreachCast::Travel(.2f) -
                       .5f * Constants::kProjectileSpeed * 1.25f) < .001f);
        CHECK(BreachCast::Travel(.2f) > 4 * BreachCast::Travel(.1f));
        for (float seconds : {.05f, .18f, .20f, .40f, .51f}) {
            const float tip = BreachCast::kNose + BreachCast::Travel(seconds);
            CHECK(std::abs(BreachCast::FlightTimeTo(tip) - seconds) < .001f);
        }
        state.players[2].pos = state.map.CellCenterWorld({21, 10});
        CHECK(game.CastRuntimeSpell({"breach", 0, Constants::kTeamRed, SpellDirection::Right, {3, 10},
                                     {{3, 10}, {4, 10}}}));
        Step(MaxRangeTick() - 1);
        CHECK(Drill().cast.end_age < 0);
        Step();
        CHECK(Drill().cast.stop_distance == 16 * state.map.cell_size && Drill().cast.end_age > 0);
        CHECK(Drill().cast.contact_age < 0 && state.players[2].hp == 100);
        Step(22);
        CHECK(state.breach_drills.empty());
        CHECK(game.CastRuntimeSpell({"breach", 0, Constants::kTeamRed, SpellDirection::Right, {22, 10},
                                     {{22, 10}, {23, 10}}}));
        Step(55);
        CHECK(Drill().cast.end_age > 0 && Drill().cast.stop_distance == state.map.cell_size / 2);
    }

    void CheckWire() {
        auto& target = Spawn("mana_crystal", {20, 10});
        CHECK(game.CastRuntimeSpell({"breach", 0, Constants::kTeamRed, SpellDirection::Right, {3, 10},
                                     {{3, 10}, {4, 10}}}));
        AwaitContact();
        CHECK(Drill().cast.stop_distance > 15 * state.map.cell_size && target.hp == 294);
        Step(60);
        Cast();
        ServerSnapshotMessage snapshot;
        for (const auto& d : state.breach_drills) snapshot.breaches.push_back(d.cast);
        auto binaryCopy = [&]() {
            const auto packet = binary::EncodeSnapshotPacket(snapshot);
            binary::DecodedPacketHeader header;
            CHECK(binary::DecodePacketHeader(packet.data(), packet.size(), header));
            return binary::DecodeSnapshotPayload(header.payload, header.payload_size);
        };
        for (const auto& copy : {binaryCopy(), ServerSnapshotFromJson(ToJson(snapshot))}) {
            CHECK(copy && copy->breaches.size() == snapshot.breaches.size());
            for (size_t i = 0; i < copy->breaches.size(); ++i) {
                const auto& a = snapshot.breaches[i];
                const auto& b = copy->breaches[i];
                CHECK(a.id == b.id && a.earth == b.earth && a.direction == b.direction);
                CHECK(a.age == b.age && a.contact_age == b.contact_age && a.end_age == b.end_age);
                CHECK(a.stop_distance == b.stop_distance);
                CHECK(a.target == b.target && a.target_id == b.target_id && a.damage == b.damage);
            }
        }
        snapshot.breaches[0].direction = SpellDirection::TopLeft;
        CHECK(!binaryCopy() && !ServerSnapshotFromJson(ToJson(snapshot)));
        snapshot.breaches[0] = Drill().cast;
        snapshot.breaches[0].age = std::numeric_limits<float>::infinity();
        CHECK(!binaryCopy());
    }

    static void CheckArt() {
        SpriteMetadataLoader sheet;
        CHECK(sheet.LoadFromFile("assets/sprite_sheet_96x96.json", false));
        int frames = 0;
        float fps = 0;
        CHECK(sheet.GetAnimationStats("breach_formation", "default", frames, fps));
        CHECK(frames / fps == BreachCast::kFormation);
        CHECK(sheet.GetAnimationStats("breach_break", "default", frames, fps));
        CHECK(frames / fps == BreachCast::kBreakup);
        for (auto tag : {"breach_launch", "breach_tail", "breach_drill", "breach_spray", "fire_storm_spell_effect"})
            CHECK(sheet.HasAnimation(tag));
    }
};

int main() {
    try {
        BreachTests::CheckArt();
        BreachTests::CheckRecipes();
        BreachTests().CheckFullHit();
        BreachTests().CheckDodge();
        BreachTests().CheckLethal();
        BreachTests().CheckBotEscape();
        BreachTests().CheckBotSiege(false);
        BreachTests().CheckBotSiege(true);
        BreachTests().CheckStructures();
        BreachTests().CheckObstacles();
        BreachTests().CheckBrokenTarget();
        BreachTests().CheckMiss();
        BreachTests().CheckWire();
        std::cout << "Breach tests passed\n";
    } catch (const std::exception& e) {
        std::cerr << "Breach test failed at " << e.what() << '\n';
        return 1;
    }
}
