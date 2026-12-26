#include "core/game_app.h"

#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

#include <raymath.h>

#include "gameplay/rune_rules.h"
#include "gameplay/snapshot_translation.h"
#include "net/binary_protocol.h"

#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(std::to_string(__LINE__) + " " #expr); } while (false)

struct RollingBandTests {
    GameApp game{false, true};
    GameState& state = game.state_;
    static constexpr GridCoord start{9, 9};
    static constexpr int team = Constants::kTeamBlue;
    static constexpr float dt = float(Constants::kFixedDt);

    RollingBandTests() {
        game.InitializeHeadlessAssets();
        state.map.width = state.map.height = 20;
        state.map.tiles.assign(400, TileType::Grass);
        state.match.match_running = true;
        state.match.zone_enabled = false;
        state.match.elapsed_seconds = 10;
        state.players.resize(3);
        for (auto& p : state.players) {
            p.id = int(&p - state.players.data());
            p.team = p.id == 2 ? Constants::kTeamRed : team;
            p.pos = state.map.CellCenterWorld({7 + p.id, 7});
            p.rune_slots[0] = RuneType::Earth;
            p.rune_slots[1] = RuneType::Arcane;
            p.mana = p.max_mana;
        }
    }

    void Place(GridCoord cell, RuneType type) {
        auto& p = state.players.front();
        p.rune_cooldown_remaining.fill(0);
        p.selected_rune_type = type;
        CHECK(game.TryPlaceRune(p, state.map.CellCenterWorld(cell)));
        game.UpdateRunes(GetRuneActivationSeconds(type) + .001f);
        game.HandleEventsHost();
    }

    void Cast(SpellDirection dir = SpellDirection::Right) {
        const auto step = CardinalStep(dir);
        const GridCoord earth{start.x + step.x, start.y + step.y};
        CHECK(game.CastRuntimeSpell({"rolling_band", 0, team, dir, start, {earth, start}}));
    }

    static void CheckRecipes() {
        for (const auto dir : {SpellDirection::Left, SpellDirection::Right, SpellDirection::Top, SpellDirection::Bottom}) {
            RollingBandTests t;
            const auto step = CardinalStep(dir);
            const GridCoord earth{start.x + step.x, start.y + step.y};
            t.Place(earth, RuneType::Earth);
            t.Place(start, RuneType::Arcane);
            CHECK(t.state.runes.empty() && t.state.rolling_bands.size() == 1);
            const auto& b = t.state.rolling_bands.front();
            CHECK(b.Valid() && b.team == team && b.start == start && b.Cell(1) == earth && b.direction == dir);
            CHECK(b.tiles == 6 && b.start_seconds == 10);
            const auto end = t.state.map.CellCenterWorld(b.Cell(5));
            CHECK(!b.Contains(end, 32, 10.25f) && b.Contains(end, 32, 10.6f));
            CHECK(!b.Contains(t.state.map.CellCenterWorld(b.Cell(6)), 32, 11));
            CHECK(b.Contains(end, 32, 54.99f) && !b.Contains(end, 32, 55));
            const Vector2 axis = b.Axis();
            const auto travel = t.Step(1, axis);
            const auto normal = t.Step(2, axis);
            CHECK(std::abs(Vector2DotProduct(axis, travel) - 3.25f * Vector2DotProduct(axis, normal)) < .001f);
        }
        RollingBandTests diagonal;
        diagonal.Place({10, 10}, RuneType::Earth);
        diagonal.Place(start, RuneType::Arcane);
        CHECK(diagonal.state.runes.size() == 2 && diagonal.state.rolling_bands.empty());
        RollingBandTests reverse;
        reverse.Place(start, RuneType::Arcane);
        reverse.Place({10, 9}, RuneType::Earth);
        CHECK(reverse.state.runes.size() == 2 && reverse.state.rolling_bands.empty());
        RollingBandTests fork;
        fork.Place({9, 10}, RuneType::Earth);
        fork.Place({10, 9}, RuneType::Earth);
        fork.Place(start, RuneType::Arcane);
        CHECK(fork.state.rolling_bands.size() == 2 && fork.state.runes.empty());
    }

    // One full-speed walking step, starting with feet at the Arcane cell.
    Vector2 Step(int rider, Vector2 move, int charges = 0) {
        auto& p = state.players[rider];
        p.pos = state.map.CellCenterWorld(start);
        p.pos.y -= Constants::kPlayerHitboxOffsetY;
        const auto before = p.pos;
        p.rune_charge_counts[GetRuneCooldownIndex(RuneType::Catalyst)] = charges;
        p.vel = Vector2Scale(Vector2Normalize(move), Constants::kPlayerMaxSpeed);
        state.match.elapsed_seconds = 11;
        ClientInputMessage input;
        input.player_id = p.id;
        input.move_x = move.x;
        input.move_y = move.y;
        game.SimulatePlayerFromInput(p, input, dt);
        return Vector2Subtract(p.pos, before);
    }

    void CheckMovement() {
        Cast();
        auto& rider = state.players[1];
        const float base = Step(2, {1, 0}).x;
        CHECK(base > 0 && !state.players[2].riding_band);
        CHECK(std::abs(Step(1, {1, 0}).x - 3.25f * base) < .001f && rider.riding_band);
        const float carrying = Step(2, {1, 0}, 1).x;
        CHECK(carrying < base && std::abs(Step(0, {1, 0}, 1).x - 3.25f * carrying) < .001f);
        CHECK(std::abs(Step(1, {-1, 0}).x + base) < .001f && !rider.riding_band);
        CHECK(std::abs(Step(1, {0, 1}).y - base) < .001f && !rider.riding_band);
        CHECK(Vector2LengthSqr(Step(1, {})) == 0 && !rider.riding_band);
        CHECK(Vector2LengthSqr(game.RollingBandBoost(rider, {1, 0}, 11)) == 0);
        const auto diagonal = Step(1, {1, 1});
        CHECK(std::abs(diagonal.x - 3.25f * diagonal.y) < .001f);
        state.match.elapsed_seconds = 10;
        Cast();  // A second identical strip must never stack.
        Cast(SpellDirection::Bottom);
        CHECK(std::abs(Step(1, {1, 0}).x - 3.25f * base) < .001f);
        const auto crossing = Step(1, {.6f, .8f});
        CHECK(std::abs(crossing.x - .6f * base) < .001f && std::abs(crossing.y - 3.25f * .8f * base) < .001f);
        rider.vel = {100, 0};
        game.AdvancePlayerWalk(rider, {1, 0}, true, dt, 11);
        CHECK(!rider.riding_band);
        game.AdvancePlayerWalk(rider, {}, false, dt, 11);
        CHECK(!rider.riding_band);  // Coasting
        rider.pos.y += 32;
        game.AdvancePlayerWalk(rider, {1, 0}, false, dt, 11);
        CHECK(!rider.riding_band);
        state.match.elapsed_seconds = 55;
        game.UpdateRollingBands();
        CHECK(state.rolling_bands.size() == 3);  // Cosmetic retraction only
        state.match.elapsed_seconds += RollingBand::kRetract + dt;
        game.UpdateRollingBands();
        CHECK(state.rolling_bands.empty());
    }

    void CheckExitAndCollision() {
        Cast();
        auto& p = state.players[1];
        const auto forward = [&](Vector2 move) {
            const auto before = p.pos;
            game.AdvancePlayerWalk(p, move, false, dt, state.match.elapsed_seconds);
            return Vector2Subtract(p.pos, before);
        };
        Step(1, {1, 0});
        for (int tick = 0; tick < 90 && p.riding_band; ++tick) forward({1, 0});
        CHECK(p.pos.x >= 15 * 32 && !p.riding_band);
        const auto after = forward({1, 0});
        CHECK(std::abs(after.x - p.vel.x * dt) < .001f);
        CHECK(p.vel.x <= Constants::kPlayerMaxSpeed);

        Step(1, {1, 0});
        const auto turn = forward({0, 1});
        CHECK(!p.riding_band && turn.y > 0 && std::abs(turn.x - p.vel.x * dt) < .001f);
        Step(1, {1, 0});
        state.match.elapsed_seconds = 55.f;
        const auto expired = forward({1, 0});
        CHECK(!p.riding_band && std::abs(expired.x - p.vel.x * dt) < .001f);

        auto& wall = state.ice_walls.emplace_back();
        wall.cell = {12, 9};
        wall.state = IceWallState::Active;
        Step(1, {1, 0});
        game.UpdateRollingBands();
        CHECK(state.rolling_bands.at(0).tiles == 3);
        for (int tick = 0; tick < 60; ++tick) forward({1, 0});
        CHECK(std::abs(p.pos.x + Constants::kPlayerHitboxWidth * .5f - 12 * 32) < .001f);
        CHECK(!p.riding_band && p.vel.x == 0);
    }

    void CheckClipping() {
        state.map.tiles[9 * 20 + 10] = TileType::StoneTiles;
        state.map.tiles[9 * 20 + 13] = TileType::Water;
        Cast();
        CHECK(state.rolling_bands.at(0).tiles == 4);
        const auto length = [&](GridCoord cell, SpellDirection dir) {
            RollingBand band{0, cell, team, dir};
            game.ClipRollingBand(band, true);
            return band.tiles;
        };
        CHECK(length({17, 7}, SpellDirection::Right) == 3);
        CHECK(length({9, 3}, SpellDirection::Top) == 4);
        CHECK(length({1, 5}, SpellDirection::Left) == 2);
        CHECK(length({9, 17}, SpellDirection::Bottom) == 3);
        auto& wall = state.ice_walls.emplace_back();
        wall.cell = {11, 9};
        game.UpdateRollingBands();
        CHECK(state.rolling_bands.front().tiles == 4);
        wall.state = IceWallState::Active;
        game.UpdateRollingBands();
        CHECK(state.rolling_bands.front().tiles == 2);
        wall.state = IceWallState::Dying;
        game.UpdateRollingBands();
        CHECK(state.rolling_bands.front().tiles == 2);
        Cast(SpellDirection::Bottom);
        game.UpdateRollingBands();
        CHECK(state.rolling_bands.back().tiles == 6);
        const auto id = game.SpawnObjectInstanceAtCell("column_1", {9, 12});
        auto* column = game.FindMapObjectById(id);
        CHECK(column);
        column->collision_enabled = false;
        game.UpdateRollingBands();
        CHECK(state.rolling_bands.back().tiles == 6);
        game.FinishMapObjectSpawn(*column);
        game.UpdateRollingBands();
        CHECK(state.rolling_bands.back().tiles == 3);
        CHECK(length(start, SpellDirection::Bottom) == 3);
        wall.cell = start;
        wall.state = IceWallState::Active;
        game.UpdateRollingBands();
        CHECK(state.rolling_bands.empty());
        CHECK(!game.CastRuntimeSpell({"rolling_band", 0, team, SpellDirection::Bottom, start, {start, {9, 10}}}));
        CHECK(!game.CastRuntimeSpell({"rolling_band", 0, team, SpellDirection::TopLeft, start, {start, {8, 8}}}));
    }

    void CheckWire() {
        Cast();
        Cast(SpellDirection::Top);
        Step(1, {1, 0});
        ServerSnapshotMessage snapshot;
        snapshot.rolling_bands = state.rolling_bands;
        snapshot.removed_rolling_band_ids = {123, 456};
        snapshot.players.push_back(SnapshotTranslation::BuildPlayerSnapshot(state.players[1]));
        const auto binaryCopy = [&]() {
            auto bytes = binary::EncodeSnapshotPacket(snapshot);
            binary::DecodedPacketHeader header;
            CHECK(binary::DecodePacketHeader(bytes.data(), bytes.size(), header) && header.version_ok);
            return binary::DecodeSnapshotPayload(header.payload, header.payload_size);
        };
        for (const auto& copy : {binaryCopy(), ServerSnapshotFromJson(ToJson(snapshot))}) {
            CHECK(copy && copy->rolling_bands.size() == 2 && copy->players.size() == 1);
            CHECK(copy->removed_rolling_band_ids == snapshot.removed_rolling_band_ids);
            Player recipient;
            SnapshotTranslation::ApplyPlayerSnapshot(&recipient, copy->players.front(), "Test");
            CHECK(recipient.riding_band);
            for (size_t i = 0; i < state.rolling_bands.size(); ++i) {
                const auto& b = copy->rolling_bands[i];
                const auto& a = state.rolling_bands[i];
                CHECK(b.id == a.id && b.start == a.start && b.team == a.team && b.direction == a.direction);
                CHECK(b.tiles == a.tiles && b.start_seconds == a.start_seconds);
            }
        }
        auto& b = snapshot.rolling_bands[0];
        b.tiles = 7;
        CHECK(!binaryCopy() && !ServerSnapshotFromJson(ToJson(snapshot)));
        b.tiles = 0;
        CHECK(!binaryCopy() && !ServerSnapshotFromJson(ToJson(snapshot)));
        b.tiles = 1;
        b.direction = SpellDirection::TopLeft;
        CHECK(!binaryCopy() && !ServerSnapshotFromJson(ToJson(snapshot)));
        b.direction = SpellDirection::Left;
        b.start_seconds = std::numeric_limits<float>::quiet_NaN();
        CHECK(!binaryCopy());
    }

    static void CheckAssets() {
        SpriteMetadataLoader sheet;
        CHECK(sheet.LoadFromFile("assets/sprite_sheet.json", false));
        int frames;
        float rate;
        for (auto tag : {"rolling_band_stone", "rolling_band_rise", "rolling_band_fall"}) {
            CHECK(sheet.GetAnimationStats(tag, "default", frames, rate) && frames == 6);
        }
        for (auto tag : {"rolling_band_vent", "rolling_band_bed", "rolling_band_mote", "arcane_puff",
                         "earth_rune_object", "arcane_rune_object", "mana_crystal_icon"})
            CHECK(sheet.HasAnimation(tag));
        for (auto path : {Constants::kBandUnrollPath, Constants::kBandImpactPath,
                          Constants::kBandLoopPath, Constants::kBandRetractPath, Constants::kBandTrailShaderPath})
            CHECK(FileExists(path));
    }
};

int main() {
    try {
        RollingBandTests::CheckAssets();
        RollingBandTests::CheckRecipes();
        RollingBandTests().CheckMovement();
        RollingBandTests().CheckExitAndCollision();
        RollingBandTests().CheckClipping();
        RollingBandTests().CheckWire();
        std::cout << "Rolling Band tests passed\n";
    } catch (const std::exception& e) {
        std::cerr << "Rolling Band test failed at " << e.what() << '\n';
        return 1;
    }
}
