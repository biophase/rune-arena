#include <algorithm>
#include <deque>
#include <iostream>
#include <raylib.h>
#include <raymath.h>
#include <stdexcept>

#include "core/game_app.h"
#include "ai/behavior_tree.h"
#include "ai/navigation.h"
#include "ai/profiles.h"
#include "gameplay/charge_pickup.h"
#include "gameplay/combat_stats.h"
#include "gameplay/snapshot_translation.h"
#include "gameplay/rune_rules.h"
#include "modes/castle_charge_mode.h"
#include "modes/most_kills_mode.h"
#include "net/binary_protocol.h"
#include "net/network_manager.h"
#include "ui/trail_ribbon.h"
#include "ui/ui_match.h"
#include "ui/menu_logo.h"

namespace {
#define CHECK(condition) do { if (!(condition)) throw std::runtime_error(#condition); } while (false)

void TestTree() {
    using namespace ai::bt;
    int count = 0;
    const auto action = [&] { ++count; return Status::Success; };
    const auto fail = [] { return Status::Failure; };
    const auto running = [] { return Status::Running; };
    CHECK(Selector(fail, running, action) == Status::Running);
    CHECK(Sequence(action, fail, action) == Status::Failure);
    CHECK(Sequence(running, action) == Status::Running);
    CHECK(count == 1);
    CHECK(Selector(action, action) == Status::Success);
    CHECK(count == 2);
}

void TestMatchStart() {
    constexpr float step = static_cast<float>(Constants::kFixedDt);
    for (const auto type : {MatchModeType::MostKillsTimed, MatchModeType::BestOfKills, MatchModeType::CastleCharge}) {
        GameState state;
        auto& match = state.match;
        match.mode_type = type;
        match.match_running = true;
        match.time_remaining = 45;
        match.BeginStartCountdown();
        EventQueue events;
        MostKillsMode kills;
        CastleChargeMode charge;
        const auto update = [&] {
            if (type == MatchModeType::CastleCharge) charge.Update(state, events, step);
            else kills.Update(state, events, step);
        };
        CHECK(match.start_countdown_ticks * Constants::kFixedDt == 10.0);
        for (int tick = 0; tick < 10 * Constants::kTicksPerSecond; ++tick) {
            CHECK(!match.match_running && !match.match_finished);
            CHECK(match.StartCountdownSeconds() == 10 - tick / Constants::kTicksPerSecond);
            update();
            match.TickStartCountdown();
        }
        CHECK(match.match_running && match.StartCountdownSeconds() == 0);
        CHECK(events.GetEvents().empty());
        CHECK(match.elapsed_seconds == 0 && match.time_remaining == 45);
        update();
        CHECK(match.elapsed_seconds == step);
        CHECK((match.time_remaining < 45) == (type != MatchModeType::BestOfKills));
    }
}

void TestMenuLogo() {
    MenuLogo logo;
    constexpr int start = 12345;
    constexpr int boundaries[] = {0, 3400, 3430, 3460, 3660, 3690, 3720};
    for (int pose = 0; pose < 6; ++pose) {
        CHECK(logo.PoseAt(start + boundaries[pose]) == pose);
        CHECK(logo.PoseAt(start + boundaries[pose + 1] - 1) == pose);
    }
    CHECK(logo.PoseAt(start + 3720) == 0);
    CHECK(logo.PoseAt(start + 5 * 3720 + 3440) == 2);
    logo.Restart();
    CHECK(logo.PoseAt(start + 5 * 3720 + 3450) == 0);
}

void TestPostMatch() {
    for (const int team : {Constants::kTeamBlue, Constants::kTeamRed}) {
        const int opponent = team == Constants::kTeamBlue ? Constants::kTeamRed : Constants::kTeamBlue;
        CHECK(std::string(MatchResultTitle(team, team)) == "VICTORY");
        CHECK(std::string(MatchResultTitle(team, opponent)) == "DEFEAT");
        CHECK(std::string(MatchResultTitle(-1, team)) == "DRAW");
    }
    CHECK(std::string(MatchResultTitle(-1, -1)) == "DRAW");
    CHECK(std::string(MatchResultTitle(Constants::kTeamRed, -1)) == "RED WINS");
    CHECK(std::string(MatchResultTitle(Constants::kTeamBlue, -1)) == "BLUE WINS");
    for (int width : {800, 1280, 1920, 2560}) {
        const int height = width * 9 / 16;
        for (bool statistics : {false, true}) {
            const auto layout = GetPostMatchLayout(width, height, statistics);
            const auto& left = layout.toggle_statistics;
            const auto& right = layout.main_menu;
            CHECK(left.x > 0 && left.x + left.width < right.x && right.x + right.width < width);
            CHECK(left.y == right.y && left.y + left.height < height);
            CHECK(left.y > (statistics ? height - 110 : layout.title_y + 8 * layout.unit));
        }
    }
}

void TestCombatStats() {
    std::vector<Player> players(5);
    for (int i = 0; i < 5; ++i) {
        players[i].id = 100 + i;
        players[i].team = i < 2 ? Constants::kTeamRed : Constants::kTeamBlue;
    }
    auto& victim = players[0];
    CombatStats::RecordDamage(victim, players[1], 19); // friendly
    CombatStats::RecordDamage(victim, players[2], 9);  // expired
    CombatStats::RecordDamage(victim, players[3], 8);
    CombatStats::RecordDamage(victim, players[3], 10); // refreshed
    CombatStats::RecordDamage(victim, players[4], 20);
    CombatStats::RecordDeath(victim, &players[4], players, 20);
    CHECK(victim.deaths == 1 && victim.recent_attackers.empty());
    CHECK(players[1].assists == 0 && players[2].assists == 0);
    CHECK(players[3].assists == 1 && players[4].assists == 0);
    CombatStats::RecordDamage(victim, players[3], 21);
    CombatStats::RecordDeath(victim, nullptr, players, 22);
    CHECK(victim.deaths == 2 && players[3].assists == 1 && victim.recent_attackers.empty());
}

void TestMinimap() {
    MapData map;
    map.width = 64;
    map.height = 32;
    for (int screen : {800, 1024, 1280, 1920}) {
        const float scale = MatchHudScale(screen);
        const float width = Constants::kHudPanelWidth * scale;
        Rectangle hud{(screen - width) / 2, 400, width, 84 * scale};
        for (int i = 0; i < 2; ++i) {
            const auto rect = MinimapBounds(map, hud);
            CHECK(rect.x >= 3 && rect.x + rect.width < hud.x && rect.height <= hud.height);
            CHECK(std::abs(rect.width - rect.height * map.width / map.height) <= 1);
            const auto center = MinimapPosition(map, rect, {float(map.width * 16), float(map.height * 16)});
            CHECK(center.x == rect.x + rect.width / 2 && center.y == rect.y + rect.height / 2);
            const auto edge = MinimapPosition(map, rect, {-1, 99999});
            CHECK(edge.x == rect.x && edge.y == rect.y + rect.height);
            std::swap(map.width, map.height);
        }
    }
}

void TestRosterLoadout() {
    SpriteMetadataLoader sprites;
    ObjectsDatabase objects;
    EquipmentRegistry equipment;
    CHECK(sprites.LoadFromFile(Constants::kSpriteMetadataPath, false));
    CHECK(objects.LoadFromFile(Constants::kObjectsConfigPath));
    CHECK(equipment.LoadFromFile(Constants::kEquipmentProfilesPath));
    const RosterAssets assets{sprites, objects, equipment};
    Player player;
    player.item_slots[0] = "health_small";
    CHECK(BuildRosterLoadout(player, assets).count == 0);
    player.weapon_slots[1] = "grappling_hook_item";
    CHECK(BuildRosterLoadout(player, assets).count == 1);

    player.rune_slots = {RuneType::Water, RuneType::Fire, RuneType::Catalyst, RuneType::Earth};
    SetPlayerRuneChargeCount(player, RuneType::Catalyst, 2);
    SetPlayerRuneCooldown(player, RuneType::Fire, 1, 2);
    player.item_slots[1] = "mana_small";
    player.item_slot_counts[1] = 3;
    player.item_slot_cooldown_remaining[1] = .5f;
    player.item_slot_cooldown_total[1] = 2;
    player.weapon_slots[0] = "hammer_item";
    player.melee_cooldown_remaining = equipment.ResolvePrimaryAttack(player)->cooldown_seconds / 2;
    player.grappling_cooldown_remaining = 4;
    player.grappling_cooldown_total = 8;
    const auto row = BuildRosterLoadout(player, assets);
    CHECK(row.count == 7);
    CHECK(row.mastery_icon == -1);
    player.weapon_mastery = true;
    CHECK(BuildRosterLoadout(player, assets).mastery_icon == 5);
    player.weapon_slots[0] = "tide_hook_item";
    const auto tide = BuildRosterLoadout(player, assets);
    CHECK(tide.count == 8 && tide.mastery_icon == 5);
    CHECK(tide.icons[5].source.y == sprites.GetFrameByIndex("tide_hook_item", "default", 0).y);
    CHECK(row.icons[0].cooldown == 0 && row.icons[1].cooldown == .5f);
    CHECK(row.icons[3].charges == 2 && row.icons[4].charges == 3);
    CHECK(row.icons[4].cooldown == .25f && row.icons[5].cooldown == .5f && row.icons[6].cooldown == .5f);
    const auto hook = sprites.GetFrameByIndex("grappling_hook_item", "default", 0);
    CHECK(row.icons[6].source.x == hook.x && row.icons[6].source.y == hook.y);
    player.weapon_slots[0] = "staff_item";
    player.melee_cooldown_remaining = .75f;
    const auto staff = sprites.GetFrameByIndex("staff_item", "default", 0);
    const auto equipped = BuildRosterLoadout(player, assets);
    CHECK(equipped.count == 8 && equipped.icons[5].cooldown == .5f);
    player.weapon_slots[0].clear();
    player.stat_upgrades = {true, true};
    player.mastery_cooldown_remaining = 5;
    player.mastery_cooldown_total = 10;
    const auto upgraded = BuildRosterLoadout(player, assets);
    CHECK(upgraded.count == 9 && upgraded.mastery_icon == -1);
    CHECK(upgraded.icons[6].cooldown == .5f && upgraded.icons[6].source.width > 0);
    CHECK(upgraded.icons[7].stat == RosterStat::Health && upgraded.icons[8].stat == RosterStat::Mana);
    CHECK(staff.width == 32 && equipped.icons[5].source.x == staff.x && equipped.icons[5].source.y == staff.y);
}

void TestCastlePanels() {
    GameState state;
    state.castles.resize(2);
    auto& red = state.castles[0];
    auto& blue = state.castles[1];
    red.team = Constants::kTeamRed;
    blue.team = Constants::kTeamBlue;
    const std::array<int, 2> classic{blue.team, red.team}, islands{red.team, blue.team};
    red.cell = {60, 15};
    blue.cell = {3, 15};
    CHECK(CastleTeamOrder(state) == classic);
    red.cell = {10, 38};
    blue.cell = {38, 10};
    CHECK(CastleTeamOrder(state) == islands);
    blue.cell = {10, 10};
    CHECK(CastleTeamOrder(state) == classic);
    red.cell.y = 5;
    std::reverse(state.castles.begin(), state.castles.end());
    CHECK(CastleTeamOrder(state) == islands);
}

void TestShallowWaterTile() {
    Image tile = LoadAsepriteTile("assets/sprite_sheet_aseprite.json", "shallow_water");
    CHECK(tile.data && tile.width == 32 && tile.height == 32);
    CHECK(GetImageAlphaBorder(tile, 0).width > 0);
    UnloadImage(tile);
}

void TestRuneParts() {
    SpriteMetadataLoader sprites;
    CHECK(sprites.LoadFromFile(Constants::kSpriteMetadataPath, false));
    Image sheet = LoadImage("assets/sprite_sheet.png");
    CHECK(sheet.data);
    for (const auto& [type, prefix] : std::array{
             std::pair{RuneType::Fire, "fire_rune_"}, std::pair{RuneType::Water, "water_rune_"},
             std::pair{RuneType::Earth, "earth_rune_"}, std::pair{RuneType::Arcane, "arcane_rune_"},
             std::pair{RuneType::Catalyst, "catalyst_rune_"}}) {
        const auto* idle = GetRuneSpriteAnimationKey(type);
        const std::string object = std::string(prefix) + "object";
        const std::string border = std::string(prefix) + "border";
        const std::string sparkles = std::string(prefix) + "sparkles";
        int frames, count;
        float fps, speed;
        CHECK(sprites.GetAnimationStats(idle, "default", frames, fps));
        CHECK(sprites.GetAnimationStats(sparkles, "default", count, speed) && frames == count && fps == speed);
        CHECK(sprites.HasAnimation(object) && sprites.HasAnimation(border));
        Image tile = LoadAsepriteTile("assets/sprite_sheet_aseprite.json", object);
        CHECK(tile.data && tile.width == 32 && tile.height == 32);
        for (int i = 0; i < frames; ++i) {
            const auto frame = [&](const std::string& key) { return sprites.GetFrame(key, "default", (i + .5f) / fps); };
            const auto all = frame(idle), core = frame(object), edge = frame(border), magic = frame(sparkles);
            for (int y = 0; y < 32; ++y) for (int x = 0; x < 32; ++x) {
                const auto pixel = [&](Rectangle r) { return GetImageColor(sheet, r.x + x, r.y + y); };
                const auto c = pixel(core), b = pixel(edge), s = pixel(magic);
                if (!i) CHECK(ColorIsEqual(c, GetImageColor(tile, x, y)));
                if (b.a) CHECK(!c.a && (x == 2 || x == 29 || y == 2 || y == 29));
                // Catalyst lightning glows behind its orb. Earth sparks pass over the leaves.
                const Color combined = b.a ? b : (type == RuneType::Catalyst ? (c.a ? c : s) : (s.a ? s : c));
                CHECK(ColorIsEqual(pixel(all), combined));
            }
        }
        UnloadImage(tile);
    }
    UnloadImage(sheet);
}

void TestSpriteTeleport() {
    const auto at = [](float t) { return SampleSpriteTeleport({5, 6}, {165, 6}, t, .30f); };
    CHECK(at(-1).center.x == 5 && at(0).velocity.x == 0);
    CHECK(at(.15f).center.x == 85 && at(.15f).center.y == 6);
    CHECK(at(.075f).center.x < 45 && at(.225f).center.x > 125);
    CHECK(at(.15f).velocity.x > at(.075f).velocity.x && at(.15f).velocity.x > at(.225f).velocity.x);
    CHECK(at(.30f).velocity.x == 0 && at(1).center.x == 165);
    CHECK(SampleSpriteTeleport({0, 0}, {18, 30}, 0, 0).center.y == 30);
}

void TestArcaneShine() {
    SpriteMetadataLoader sprites;
    CHECK(sprites.LoadFromFile(Constants::kSpriteMetadataPath, false));
    const char* base = GetRuneSpriteAnimationKey(RuneType::Arcane);
    int frames = 0;
    float fps = 0;
    CHECK(sprites.GetAnimationStats(base, "default", frames, fps) && frames == 4);
    CHECK(sprites.GetAnimationStats("arcane_rune_shine", "default", frames, fps) && frames == 12);
    CHECK(std::abs(frames / fps - 0.84f) < 0.001f);

    // The overlay shares the base's local coordinates, even after an atlas re-export.
    Image crystal = LoadAsepriteTile("assets/sprite_sheet_aseprite.json", base);
    Image atlas = LoadImage("assets/sprite_sheet.png");
    CHECK(crystal.data && atlas.data);
    const auto first = sprites.GetFrameByIndex(base, "default", 0);
    for (int i = 0; i < frames; ++i) {
        const auto src = sprites.GetFrameByIndex("arcane_rune_shine", "default", i);
        bool visible = false;
        for (int y = 0; y < crystal.height; ++y) {
            for (int x = 0; x < crystal.width; ++x) {
                const Color pixel = GetImageColor(crystal, x, y);
                if (i == 0) CHECK(ColorIsEqual(pixel, GetImageColor(atlas, first.x + x, first.y + y)));
                const Color shine = GetImageColor(atlas, src.x + x, src.y + y);
                if (!shine.a) continue;
                CHECK(pixel.a && shine.r == 255 && shine.g == 255 && shine.b == 255);
                visible = true;
            }
        }
        CHECK(visible);
    }
    UnloadImage(atlas);
    UnloadImage(crystal);
}

void TestSpellTeamColors() {
    const TeamPalette palette(Constants::kPlayerColorsMapPath, Constants::kTeamCount, Constants::kTeamBlue);
    const auto check = [&](const char* json, const char* tag, unsigned int accent, unsigned int replacement) {
        Image blue = LoadAsepriteTile(json, tag);
        CHECK(blue.data && !palette.Remap(blue, Constants::kTeamBlue).data);
        Image red = palette.Remap(blue, Constants::kTeamRed);
        CHECK(red.data && red.width == blue.width && red.height == blue.height);
        int found = 0;
        for (int y = 0; y < blue.height; ++y) {
            for (int x = 0; x < blue.width; ++x) {
                const Color from = GetImageColor(blue, x, y), to = GetImageColor(red, x, y);
                CHECK(from.a == to.a);
                if (ColorIsEqual(from, GetColor(accent))) {
                    ++found;
                    CHECK(ColorIsEqual(to, GetColor(replacement)));
                }
                // Fire and foliage retain their authored colors.
                if (from.b <= from.r || from.b <= from.g) CHECK(ColorIsEqual(from, to));
            }
        }
        CHECK(found > 0);
        UnloadImage(red);
        UnloadImage(blue);
    };
    check("assets/sprite_sheet_aseprite.json", "earth_emitter", 0x3c78a3ff, 0xa14141ff);
    check("assets/sprite_sheet_aseprite.json", "earth_emitter_death", 0x3c78a3ff, 0xa14141ff);
    check("assets/sprite_sheet_aseprite.json", "healing_field_pillar_team_color", 0x3299e3ff, 0xe33232ff);
    check("assets/sprite_sheet_128x128_aseprite.json", "fire_flower_idle", 0x184a6fff, 0x6f1818ff);
}

void TestWaterSampleTime() {
    water::Settings settings;
    settings.updateFps = 8;
    CHECK(settings.SampleTime(1.124f) == 1.0f);
    CHECK(settings.SampleTime(1.125f) == 1.125f);
    CHECK(settings.SampleTime(12.37f) == 12.25f);
    for (int fps : {1, 4, 8, 24, 60}) {
        settings.updateFps = float(fps);
        CHECK(settings.SampleTime(10.0f) == 10.0f);
        int changes = 0;
        for (int i = 1; i <= 120; ++i) {
            changes += settings.SampleTime(i / 120.f) != settings.SampleTime((i - 1) / 120.f);
        }
        CHECK(changes == fps);
    }
    settings.updateFps = 0;
    CHECK(settings.SampleTime(1.013f) == 1.013f);
}

void TestHealthDamageBar() {
    HealthDamageBar bar;
    CHECK(!bar.Observe(80, 0.0f));
    CHECK(bar.Edge(0.0f) == 80);
    CHECK(bar.Observe(40, 1.0f));
    CHECK(bar.Edge(1.09f) == 80);
    const float halfway = bar.Edge(1.375f);
    CHECK(std::fabs(halfway - 70.0f) < 0.01f);
    CHECK(bar.Observe(20, 1.375f));
    CHECK(bar.Edge(1.4f) == halfway);
    CHECK(!bar.Observe(35, 1.5f));
    CHECK(bar.Edge(2.1f) == 35);
    CHECK(bar.Observe(0, 2.2f));
    CHECK(!bar.Observe(100, 2.3f));
    CHECK(bar.Edge(2.3f) == 100);
}

void TestFireBoltTrail() {
    constexpr float spacing = Constants::kFireBoltTrailBasePointSpacing;
    const std::vector<ProjectileTrailSample> launch{{{-spacing, 0}, 0}, {{0, 0}, 0}};
    const TrailRibbonView initial{launch, Vector2{}, spacing};
    CHECK(initial.size() == 2);
    CHECK(FireBoltTrailHalfWidth(initial[0], 0) == 0);
    CHECK(FireBoltTrailHalfWidth(initial[1], 1) == Constants::kFireBoltTrailHalfWidth);
    CHECK(FireBoltTrailHalfWidth({{}, Constants::kFireBoltTrailLifetimeSeconds / 2}, 1) ==
          Constants::kFireBoltTrailHalfWidth / 2);
    const std::vector<ProjectileTrailSample> history{{{0, 0}, 0.1f}, {{spacing, 0}, 0.05f}};
    for (int i = 0; i < 32; ++i) {
        const float fraction = i / 32.0f;
        const Vector2 head{spacing * (1.0f + fraction), 0};
        const TrailRibbonView ribbon{history, head, spacing};
        CHECK(ribbon.size() == (i == 0 ? 2 : 3));
        CHECK(ribbon[ribbon.size() - 1].world.x == head.x);
        CHECK(FireBoltTrailHalfWidth(ribbon[0], 0) == 0);
        CHECK(ribbon.SegmentFraction(1) == 1.0f);
        if (i > 0) {
            CHECK(ribbon[2].age_seconds == 0);
            CHECK(std::abs(ribbon.SegmentFraction(2) - fraction) < 1e-6f);
        }
    }
    CHECK(history.size() == 2 && history.back().age_seconds == 0.05f);
    CHECK(TrailRibbonView{history}.size() == 2);
}

void TestMatchRules() {
    CastleChargeMode mode;
    EventQueue events;
    GameState state;
    state.match.mode_type = MatchModeType::CastleCharge;
    state.match.match_running = true;
    state.match.time_remaining = 1;
    state.match.red_team_kills = 99;
    state.castles.resize(2);
    auto& red = state.castles.front();
    auto& blue = state.castles.back();
    red.team = Constants::kTeamRed;
    blue.team = Constants::kTeamBlue;
    red.total_energy = 412.22;
    blue.total_energy = 412.28;
    mode.Update(state, events, 0.5f);
    CHECK(events.GetEvents().empty());
    CHECK(!mode.IsFinished(state));
    mode.Update(state, events, 0.5f);
    CHECK(mode.IsFinished(state));
    CHECK(!state.match.match_running);
    CHECK(std::get<MatchEndedEvent>(events.GetEvents().at(0)).winning_team == blue.team);
    CHECK(state.match.charge_timeline.back().blue_energy > state.match.charge_timeline.back().red_energy);
    mode.Update(state, events, 1);
    CHECK(events.GetEvents().size() == 1);
    red.total_energy = blue.total_energy;
    CHECK(mode.GetWinningTeam(state) == -1);

    events.Clear();
    state.match.match_running = true;
    state.match.match_finished = false;
    state.match.time_remaining = 20;
    red.level = 5;
    red.total_energy = 2000;
    mode.Update(state, events, 0.1f);
    CHECK(state.match.time_remaining > 19);
    CHECK(std::get<MatchEndedEvent>(events.GetEvents().at(0)).winning_team == red.team);
    blue.level = 5;
    blue.total_energy = 2000.1;
    CHECK(mode.GetWinningTeam(state) == -1);

    MostKillsMode kills;
    CHECK(kills.GetWinningTeam(state) == red.team);
    state.match.blue_team_kills = 100;
    CHECK(kills.GetWinningTeam(state) == blue.team);
}

void TestChargePickup() {
    Player player;
    CHECK(ChargePickup::CanCarry(player, RuneType::Catalyst));
    SetPlayerRuneChargeCount(player, RuneType::Catalyst, GetMaxRuneCharges(RuneType::Catalyst));
    CHECK(!ChargePickup::CanCarry(player, RuneType::Catalyst));

    std::mt19937 rng(43);
    constexpr Rectangle pickup{0, 0, 32, 32}, left{-4, 10, 12, 12}, right{24, 10, 12, 12}, center{10, 10, 12, 12};
    int left_wins = 0;
    for (int i = 0; i < 128; ++i) {
        ChargePickup contest;
        CHECK(contest.Recipient() < 0);
        contest.Consider(0, left, pickup, rng);
        contest.Consider(1, right, pickup, rng);
        CHECK(contest.Recipient() == 0 || contest.Recipient() == 1);
        left_wins += contest.Recipient() == 0;
        contest.Consider(2, center, pickup, rng);
        contest.Consider(3, left, pickup, rng);
        CHECK(contest.Recipient() == 2);
    }
    CHECK(left_wins > 0 && left_wins < 128);
}

void TestPathfinding() {
    GameState state;
    state.match.zone_enabled = false;
    auto& map = state.map;
    map.width = 9;
    map.height = 7;
    map.tiles.assign(map.width * map.height, TileType::Grass);
    for (int y = 0; y < map.height; ++y) {
        if (y != 4) map.tiles[y * map.width + 4] = TileType::Water;
    }
    ai::Navigation nav;
    nav.Build(map);
    nav.Update(state, {});
    const Vector2 start{48, 36}, end{240, 36};
    CHECK(!nav.Clear(start, end));
    CHECK(!nav.Reachable(start, {144, 36}, 8));
    CHECK(nav.Reachable(start, {144, 36}, 32));
    CHECK(nav.Reachable(start, end, 16));
    const auto route = nav.Path(start, end, Constants::kTeamRed, 0.5f);
    CHECK(route.size() > 10);
    for (size_t i = 1; i < route.size(); ++i) CHECK(nav.Clear(route[i-1], route[i]));
    CHECK(std::any_of(route.begin(), route.end(), [](Vector2 p) { return p.x == 144 && p.y == 132; }));
    const auto revision = nav.Revision();
    nav.Update(state, {});
    CHECK(nav.Revision() == revision);
    IceWallPiece wall;
    wall.cell = {4, 4};
    state.ice_walls.push_back(wall);
    nav.Update(state, {});
    CHECK(nav.Revision() > revision);
    CHECK(!nav.Reachable(start, end, 16));
    const auto probe = [&] {
        return nav.Path(start, end, Constants::kTeamRed, .5f, {}, 0, ai::Navigation::Ice::PlanThrough);
    };
    const auto crossing = probe();
    CHECK(!crossing.empty() && Vector2Distance(crossing.back(), end) < 1);
    CHECK(std::any_of(crossing.begin(), crossing.end(), [&](Vector2 p) { return !nav.Clear(p, p); }));
    nav.Update(state, {{128, 128, 32, 32}});
    CHECK(probe().empty()); // Ice on a column cannot turn it into a valid shortcut.
    state.ice_walls.clear();
    nav.Update(state, {{128, 128, 32, 32}});
    CHECK(!nav.Reachable(start, end, 16));
    Rune trap;
    trap.active = true;
    trap.cell = {1, 1};
    trap.rune_type = RuneType::Earth;
    trap.owner_team = Constants::kTeamBlue;
    state.runes.push_back(trap);
    nav.Update(state, {});
    CHECK(nav.Reachable(start, end, 16));
    CHECK(nav.Danger(start, Constants::kTeamRed) > 0);
    CHECK(nav.Danger(start, Constants::kTeamBlue) == 0);
}

void TestRosterAndPackets() {
    const auto profiles = ai::LoadProfiles("assets/bot_profiles.json");
    CHECK(profiles.at(ai::ProfileIndex(profiles, "guardian")).control > 0);
    LobbyStateMessage lobby;
    lobby.mode_type = int(MatchModeType::CastleCharge);
    lobby.players.push_back({0, "Host", Constants::kTeamRed});
    ai::AppendBots(lobby.players, {{ai::kAutoTeam, 0}, {Constants::kTeamRed, 1}, {ai::kAutoTeam, 2}}, profiles);
    CHECK(lobby.players.at(1).team == Constants::kTeamBlue);
    CHECK(lobby.players.at(2).team == Constants::kTeamRed);
    CHECK(lobby.players.at(3).team == Constants::kTeamBlue);
    const auto bytes = binary::EncodeLobbyStatePacket(lobby);
    binary::DecodedPacketHeader header;
    CHECK(binary::DecodePacketHeader(bytes.data(), bytes.size(), header));
    CHECK(header.version_ok);
    const auto received = binary::DecodeLobbyStatePayload(header.payload, header.payload_size);
    CHECK(received && received->mode_type == lobby.mode_type);
    CHECK(received->players.size() == lobby.players.size());
    for (size_t i = 1; i < lobby.players.size(); ++i) {
        CHECK(received->players[i].player_id == int(i) + ai::kBotIdBase - 1);
        CHECK(received->players[i].team == lobby.players[i].team);
        CHECK(received->players[i].name == lobby.players[i].name);
    }
}

// Exercise the actual network dispatcher without opening ports in the test suite.
struct Transport final : INetworkTransport {
    std::deque<NetworkEvent> events;
    std::vector<uint8_t> sent;
    NetworkPacketReliability reliability = NetworkPacketReliability::Unreliable;
    std::string error;
    bool host = false;
    bool StartHost(const NetworkEndpoint&) override { host = true; return true; }
    bool StartClient() override { host = false; return true; }
    bool ConnectToHost(const NetworkEndpoint&) override { return false; }
    void Disconnect(NetworkPeerId) override {}
    void Stop() override {}
    bool PollEvent(NetworkEvent* event) override {
        if (events.empty()) return false;
        *event = std::move(events.front());
        events.pop_front();
        return true;
    }
    bool SendPacket(NetworkPeerId, const std::vector<uint8_t>& bytes, NetworkPacketReliability type, uint8_t) override {
        sent = bytes;
        reliability = type;
        return true;
    }
    bool BroadcastPacket(const std::vector<uint8_t>&, NetworkPacketReliability, uint8_t) override { return false; }
    bool IsHost() const override { return host; }
    bool IsRunning() const override { return true; }
    uint32_t GetTimeMilliseconds() const override { return 100; }
    const std::string& GetLastError() const override { return error; }
};

void TestFireWavePackets() {
    auto transport = std::make_unique<Transport>();
    auto* loop = transport.get();
    NetworkManager client(std::move(transport));
    CHECK(client.StartClient());
    FireWaveStartMessage wave{47, 1, 0, 303, 208, 7.3f, .8f, 70};
    NetworkEvent event;
    event.type = NetworkEventType::Received;
    event.payload = binary::EncodeFireWaveStartPacket(wave);
    loop->events.push_back(event);
    const auto ordinary_size = event.payload.size();
    wave.teleport = FireWaveTeleport{143, 208, .3f};
    event.payload = binary::EncodeFireWaveStartPacket(wave);
    CHECK(event.payload.size() == ordinary_size + 3 * sizeof(float));
    loop->events.push_back(event);
    client.Poll();
    const auto messages = client.ConsumeFireWaveStarts();
    CHECK(messages.size() == 2 && !messages[0].teleport && messages[1].teleport);
    CHECK(messages[1].teleport->from_x == 143 && messages[1].teleport->from_y == 208);
    CHECK(messages[1].origin_world_x == 303 && messages[1].start_time_seconds == wave.start_time_seconds);
    const auto json = FireWaveStartFromJson(ToJson(wave));
    CHECK(json && json->teleport && json->teleport->duration_seconds == .3f);
    auto invalid = ToJson(wave);
    invalid["teleport"]["from_x"] = nullptr;
    CHECK(!FireWaveStartFromJson(invalid));
    binary::DecodedPacketHeader header;
    CHECK(binary::DecodePacketHeader(event.payload.data(), event.payload.size(), header));
    CHECK(!binary::DecodeFireWaveStartPayload(header.payload, header.payload_size - 1));

    event.payload = binary::EncodeArcanePuffPacket({6, 8, 7.0f});
    CHECK(binary::DecodePacketHeader(event.payload.data(), event.payload.size(), header));
    CHECK(!binary::DecodeArcanePuffPayload(header.payload, header.payload_size - 1));
    loop->events.push_back(event);
    client.Poll();
    const auto puffs = client.ConsumeArcanePuffs();
    CHECK(puffs.size() == 1 && puffs[0].cell_x == 6 && puffs[0].cell_y == 8 && puffs[0].start_time_seconds == 7.0f);
    CHECK(client.ConsumeArcanePuffs().empty());
}

void TestCountdownSnapshots() {
    auto transport = std::make_unique<Transport>();
    auto* loop = transport.get();
    NetworkManager client(std::move(transport));
    CHECK(client.StartClient());
    ServerSnapshotMessage snapshot;
    const auto send = [&](int id, int ticks) {
        snapshot.server_tick = snapshot.snapshot_id = id;
        snapshot.is_delta = id > 1;
        snapshot.base_snapshot_id = id - 1;
        snapshot.start_countdown_ticks = ticks;
        snapshot.match_running = ticks == 0;
        NetworkEvent event;
        event.type = NetworkEventType::Received;
        event.payload = binary::EncodeSnapshotPacket(snapshot);
        loop->events.push_back(std::move(event));
    };
    snapshot.healing_fields.push_back({18, 1, {64, 96}, true, 0.0f});
    send(1, 600);
    const auto json = ServerSnapshotFromJson(ToJson(snapshot));
    CHECK(json && json->start_countdown_ticks == 600);
    CHECK(json->healing_fields.size() == 1 && json->healing_fields[0].center.y == 96);
    // A client still loading the map can receive several snapshots at once.
    send(2, 419);
    client.Poll();
    const auto waiting = client.ConsumeLatestSnapshot();
    CHECK(waiting && !waiting->match_running && waiting->start_countdown_ticks == 419);
    CHECK(waiting->healing_fields.size() == 1 && waiting->healing_fields[0].id == 18);
    CHECK(waiting->healing_fields[0].descending && waiting->healing_fields[0].center.x == 64);
    snapshot.healing_fields.clear();
    snapshot.simulation_time_seconds = 0.1f;
    send(3, 0);
    client.Poll();
    const auto playing = client.ConsumeLatestSnapshot();
    CHECK(playing && playing->match_running && playing->start_countdown_ticks == 0);
    CHECK(playing->simulation_time_seconds == snapshot.simulation_time_seconds);
    CHECK(playing->healing_fields.empty());
}

void TestHostControl() {
    auto transport = std::make_unique<Transport>();
    auto* loop = transport.get();
    NetworkManager manager(std::move(transport));
    CHECK(manager.StartHost(0));
    NetworkEvent event;
    event.type = NetworkEventType::Connected;
    event.peer_id = 17;
    loop->events.push_back(event);
    event.type = NetworkEventType::Received;
    event.payload = binary::EncodeJoinPacket("Guest");
    loop->events.push_back(event);
    manager.Poll();
    const int human = manager.GetRemotePlayers().at(0).player_id;
    event.type = NetworkEventType::Received;
    for (int id : {human, ai::kBotIdBase, 0}) {
        ClientMoveMessage move;
        move.player_id = id;
        event.payload = binary::EncodeClientMovePacket(move);
        loop->events.push_back(event);
        ClientActionMessage action;
        action.player_id = id;
        event.payload = binary::EncodeClientActionPacket(action);
        loop->events.push_back(event);
    }
    manager.Poll();
    const auto moves = manager.ConsumeHostMoveInputs();
    const auto actions = manager.ConsumeHostActionInputs();
    CHECK(moves.size() == 1 && moves.front().player_id == human);
    CHECK(actions.size() == 1 && actions.front().player_id == human);

    ServerSnapshotMessage snapshot;
    Player contributor;
    contributor.id = ai::kBotIdBase;
    contributor.castle_energy = 153.25;
    contributor.kills = 4;
    contributor.deaths = 2;
    contributor.assists = 3;
    contributor.melee_cooldown_remaining = 1.25f;
    contributor.knockback_ticks = 7;
    contributor.knockback_remaining = {-12.5f, 4.25f};
    snapshot.players.push_back(SnapshotTranslation::BuildPlayerSnapshot(contributor));
    const auto json = ServerSnapshotFromJson(ToJson(snapshot));
    CHECK(json && json->players.at(0).castle_energy == contributor.castle_energy);
    CHECK(json->players.at(0).melee_cooldown_remaining == contributor.melee_cooldown_remaining);
    CHECK(json->players.at(0).knockback_ticks == 7 && json->players.at(0).knockback_x == -12.5f &&
          json->players.at(0).knockback_y == 4.25f);
    CHECK(json->players.at(0).deaths == 2 && json->players.at(0).assists == 3);
    snapshot.snapshot_id = 3;
    snapshot.match_finished = true;
    manager.BroadcastSnapshot(snapshot);
    CHECK(loop->reliability == NetworkPacketReliability::Reliable);
    binary::DecodedPacketHeader header;
    CHECK(binary::DecodePacketHeader(loop->sent.data(), loop->sent.size(), header));
    const auto final = binary::DecodeSnapshotPayload(header.payload, header.payload_size);
    CHECK(final && !final->is_delta && final->match_finished);
    Player remote;
    SnapshotTranslation::ApplyPlayerSnapshot(&remote, final->players.at(0), "Bot");
    CHECK(remote.castle_energy == contributor.castle_energy);
    CHECK(remote.melee_cooldown_remaining == contributor.melee_cooldown_remaining);
    CHECK(remote.knockback_ticks == 7 && remote.knockback_remaining.x == -12.5f && remote.knockback_remaining.y == 4.25f);
    CHECK(remote.kills == 4 && remote.deaths == 2 && remote.assists == 3);
}
}  // namespace

// Exercise the real host decisions and collision checks with controlled drops and opponents.
struct BotScenarioTests {
    static void CheckFireBoltTrailSpeed() {
        GameApp app(false, true);
        auto& bolt = app.state_.projectiles.emplace_back();
        bolt.vel = {Constants::kProjectileSpeed, 0};
        app.UpdateProjectileTrails(0);
        constexpr float distance = 28.0f;
        constexpr float dt = distance / Constants::kProjectileSpeed;
        for (int step = 1; step <= 2; ++step) {
            bolt.pos.x = step * distance;
            app.UpdateProjectileTrails(dt);
            CHECK(bolt.trail_samples.size() == (step == 1 ? 2u : 3u));
            const auto& start = bolt.trail_samples[1];
            CHECK(std::abs(bolt.pos.x - start.world.x - step * distance * 0.5f) < 1e-5f);
            CHECK(std::abs(start.age_seconds - step * dt * 0.5f) < 1e-6f);
        }
        bolt.pos.x += 3.0f;
        const auto impact = bolt.pos;
        app.FinishFireBoltTrail(bolt);
        app.state_.projectiles.clear();
        const auto& trails = app.state_.fire_bolt_impact_trails;
        CHECK(trails.size() == 1 && trails.front().samples.size() == 3);
        app.UpdateProjectileTrails(Constants::kFireBoltTrailLifetimeSeconds * 0.5f);
        CHECK(trails.size() == 1 && trails.front().remaining == 0.5f);
        CHECK(trails.front().impact.x == impact.x && trails.front().impact.y == impact.y);
        app.UpdateProjectileTrails(Constants::kFireBoltTrailLifetimeSeconds * 0.5f);
        CHECK(trails.empty());
    }

    static void CheckCastleZonesAndRespawns() {
        GameApp app(false, true);
        app.InitializeHeadlessAssets();
        app.bot_profiles_ = ai::LoadProfiles("assets/bot_profiles.json");
        auto& state = app.state_;
        MapData map;
        CHECK(app.map_loader_.Load("tests/fixtures/classic.png", &app.objects_database_, map));
        map.spawn_points = {{6, 7}, {24, 7}};
        app.bot_slots_ = {{Constants::kTeamRed, 0}};
        for (auto mode : {MatchModeType::MostKillsTimed, MatchModeType::BestOfKills, MatchModeType::CastleCharge}) {
            state.map = map;
            app.lobby_mode_type_ = mode;
            CHECK(app.BeginHostSimulation(42));
            CHECK(state.castles.size() == 2);
            CHECK(state.influence_zones.size() == 2 * 81);
            auto& player = state.players.front();
            for (const auto& castle : state.castles) {
                const GridCoord edge{castle.cell.x + 3, castle.cell.y + 4};
                const GridCoord outside{castle.cell.x + 4, castle.cell.y + 4};
                CHECK(app.IsVolatileCastCellForPlayer(player, edge) == (castle.team != player.team));
                CHECK(!app.IsVolatileCastCellForPlayer(player, outside));
            }
            const auto* enemy = app.FindCastleByTeam(Constants::kTeamBlue);
            CHECK(enemy);
            Rune rune;
            rune.id = 42;
            rune.active = rune.volatile_cast = true;
            rune.creates_influence_zone = false;
            rune.owner_team = player.team;
            rune.cell = {enemy->cell.x + 5, enemy->cell.y};
            state.runes.push_back(rune);
            app.RebuildInfluenceZones();
            CHECK(!app.IsVolatileCastCellForPlayer(player, rune.cell));
            state.runes.clear();
            app.RebuildInfluenceZones();
            CHECK(app.IsVolatileCastCellForPlayer(player, rune.cell));

            app.HandlePlayerDeath(player, -1, false);
            const float delay = mode == MatchModeType::CastleCharge ? 10.0f : 3.0f;
            CHECK(player.respawn_remaining == delay);
            app.UpdateRespawns(delay - 0.25f);
            CHECK(!player.alive && player.awaiting_respawn);
            app.UpdateRespawns(0.25f);
            CHECK(player.alive && !player.awaiting_respawn);
        }
    }

    static void CheckWeaponSwitching() {
        GameApp app(false, true);
        app.InitializeHeadlessAssets();
        auto& state = app.state_;
        state.map.width = state.map.height = 10;
        state.map.tiles.assign(100, TileType::Grass);
        state.match.match_running = true;
        Player& player = state.players.emplace_back();
        player.id = 1;
        const GridCoord cell{4, 4};
        player.pos = state.map.CellCenterWorld(cell);
        CHECK(app.TryEquipItem(player, "sword_item"));
        CHECK(app.TryEquipItem(player, "grappling_hook_item"));
        CHECK(!app.TryEquipItem(player, "hammer_item"));
        app.SpawnObjectInstanceAtCell("hammer_item", cell);
        app.UpdateMapObjects(.1f);
        CHECK(player.weapon_slots[0] == "sword_item" && state.map_objects.size() == 1);
        CHECK(!app.CanTargetPickup(player, state.map_objects.front()));

        CHECK(BindingToString(app.controls_bindings_.drop_main_weapon) == "F1");
        player.inventory_mode = true;
        app.pending_drop_main_weapon_ = true;
        app.BuildLocalInput(player.id);
        CHECK(!app.pending_drop_main_weapon_ && !app.pending_world_drop_request_);
        player.inventory_mode = false;
        app.pending_drop_main_weapon_ = true;
        app.BuildLocalInput(player.id);
        CHECK(app.pending_world_drop_request_ && app.pending_world_drop_family_ == SlotFamily::Weapon);
        CHECK(app.pending_world_drop_slot_index_ == 0 && !app.pending_world_drop_single_instance_);
        CHECK(app.TryDropSlotToWorld(player, app.pending_world_drop_family_, app.pending_world_drop_slot_index_, false));
        CHECK(!app.TryDropSlotToWorld(player, SlotFamily::Weapon, 0, false));
        CHECK(app.GetPrimaryAttack(player)->id == "magic_wave");
        app.UpdateMapObjects(.1f);
        CHECK(player.weapon_slots[0] == "hammer_item" && player.weapon_slots[1] == "grappling_hook_item");
        CHECK(state.map_objects.size() == 1 && state.map_objects.front().prototype_id == "sword_item");
        CHECK(app.TryDropSlotToWorld(player, SlotFamily::Weapon, 0, false));
        app.UpdateMapObjects(.1f);
        app.UpdateMapObjects(.1f);
        CHECK(player.weapon_slots[0].empty() && state.map_objects.size() == 2);
        Player other;
        other.id = 2;
        other.pos = player.pos;
        CHECK(app.CanPlayerPickUpObject(other, state.map_objects.front()));
        player.pos = state.map.CellCenterWorld({1, 1});
        app.UpdateMapObjects(.1f);
        player.pos = state.map.CellCenterWorld(cell);
        app.UpdateMapObjects(.1f);
        CHECK(player.weapon_slots[0] == "sword_item" && state.map_objects.size() == 1);
    }

    static void CheckWeaponDrops() {
        GameApp app(false, true);
        app.InitializeHeadlessAssets();
        auto& state = app.state_;
        state.map.width = state.map.height = 10;
        state.map.tiles.assign(100, TileType::Grass);
        constexpr std::array weapons{"sword_item", "hammer_item", "staff_item", "tide_hook_item", ""};
        state.players.resize(weapons.size());
        for (int i = 0; i < int(weapons.size()); ++i) {
            auto& player = state.players[i];
            player.id = i;
            player.max_mana = 60.0f + i;
            player.mana = 2.0f;
            player.pos = state.map.CellCenterWorld({2 + i, 3});
            const std::string weapon = weapons[i];
            player.weapon_slots = {weapon, "grappling_hook_item"};
            player.item_slots[0] = "health_small";
            player.item_slot_counts[0] = 2;
            if (i == 1) app.BeginInventoryDrag(player, SlotFamily::Weapon, 0);
            const auto before = app.pending_object_spawns_.size();
            app.HandlePlayerDeath(player, -1, false);
            app.HandlePlayerDeath(player, -1, false);
            CHECK(player.weapon_slots[0].empty() && player.weapon_slots[1] == "grappling_hook_item");
            CHECK(player.item_slots[0] == "health_small" && player.item_slot_counts[0] == 2);
            CHECK(app.pending_object_spawns_.size() == before + (weapon.empty() ? 0 : 1));
            if (!weapon.empty()) {
                const auto& drop = app.pending_object_spawns_.back();
                CHECK(drop.prototype_id == weapon && drop.cell == app.WorldToCell(player.pos));
            }
        }
        app.UpdateRespawns(Constants::kRespawnDelaySeconds + 0.1f);
        for (const auto& player : state.players) {
            CHECK(player.alive && app.GetPrimaryAttack(player)->id == "magic_wave");
            CHECK(player.mana == player.max_mana * 0.5f);
        }
    }

    static void CheckKnockbackPrediction() {
        GameApp app(false, true);
        app.InitializeHeadlessAssets();
        auto& state = app.state_;
        state.map.width = state.map.height = 10;
        state.map.tiles.assign(100, TileType::Grass);
        state.local_player_id = 1;
        state.match.match_running = true;
        Player host;
        host.id = 1;
        host.pos = {96, 96};
        state.players.push_back(host);
        host.knockback_ticks = Constants::kKnockbackTicks;
        host.knockback_remaining = {32, 0};
        std::vector<PlayerSnapshot> history;
        for (int i = 0; i <= 30; ++i) {
            host.last_processed_move_seq = i;
            history.push_back(SnapshotTranslation::BuildPlayerSnapshot(host));
            app.AdvanceKnockback(host);
        }
        // Delayed and irregular snapshots, including a gap through the middle of the push.
        float drawn = 96;
        for (int i = 1; i <= 30; ++i) {
            ClientInputMessage input;
            input.seq = i;
            input.local_dt = float(Constants::kFixedDt);
            app.ApplyClientLocalInputPreview(input, input.local_dt);
            if (i == 3 || i == 5 || i == 9 || i == 10 || i == 14 || i == 19) {
                ServerSnapshotMessage snapshot;
                snapshot.match_running = true;
                snapshot.simulation_time_seconds = (i - 3) * input.local_dt;
                snapshot.players.push_back(history[i - 3]);
                app.ApplySnapshotToClientState(snapshot);
            }
            if (i >= 3) {
                CHECK(std::abs(state.players[0].pos.x - history[i].pos_x) < 0.001f);
                CHECK(state.players[0].knockback_ticks == history[i].knockback_ticks);
            }
            app.UpdateClientVisualSmoothing(input.local_dt);
            const float next = app.GetRenderPlayerPosition(1).x;
            CHECK(next >= drawn - 0.001f && next - drawn < 9.0f);
            drawn = next;
        }
        CHECK(std::abs(drawn - 128) < 0.001f);

        // A spectator can receive two updates together. The interpolation history
        // should preserve the two simulation ticks between their positions.
        state.local_player_id = 2;
        for (int tick : {0, 2}) {
            ServerSnapshotMessage snapshot;
            snapshot.match_running = true;
            snapshot.simulation_time_seconds = 1.0f + tick * float(Constants::kFixedDt);
            snapshot.players.push_back(history[tick]);
            app.ApplySnapshotToClientState(snapshot);
        }
        const auto& samples = app.remote_position_samples_.at(1);
        CHECK(samples.size() == 2);
        CHECK(samples[1].time_seconds - samples[0].time_seconds >= 2 * Constants::kFixedDt - 0.0001);
        app.UpdateClientVisualSmoothing(float(Constants::kFixedDt));
        CHECK(app.GetRenderPlayerPosition(1).x == samples.front().pos.x);
    }

    static void CheckMagicWave() {
        GameApp app(false, true);
        app.InitializeHeadlessAssets();
        auto& state = app.state_;
        state.map.width = state.map.height = 10;
        state.map.tiles.assign(100, TileType::Grass);
        state.players.resize(4);
        auto& caster = state.players[0];
        auto& enemy = state.players[1];
        auto& ally = state.players[2];
        auto& distant = state.players[3];
        for (int i = 0; i < 4; ++i) {
            state.players[i].id = i;
            state.players[i].team = i % 2;
            state.players[i].pos = {145, 96};
        }
        caster.pos = {96, 96};
        distant.pos.x = 152;
        caster.weapon_slots[1] = "grappling_hook_item";
        const auto* wave = app.GetPrimaryAttack(caster);
        CHECK(wave && wave->id == "magic_wave");
        CHECK(app.GetEquippedModularLayers(caster) == std::vector<std::string>{"ghook"});
        ClientInputMessage input;
        input.primary_pressed = true;
        input.aim_x = 200;
        input.aim_y = 96;
        const auto swing = [&]() {
            app.SimulatePlayerFromInput(caster, input, float(Constants::kFixedDt));
            CHECK(caster.action_state == PlayerActionState::Slashing);
            app.HandleMeleeHit(caster);
            CHECK(enemy.hp == Constants::kMaxHp);
            caster.melee_active_remaining = 0.06f;
        };
        swing();
        CHECK(caster.melee_cooldown_remaining == 2.625f);
        CHECK(app.TryEquipItem(caster, "sword_item")); // Pickup during windup must not change this hit.
        const auto* sword = app.GetPrimaryAttack(caster);
        CHECK(sword && sword->range < wave->range && sword->cooldown_seconds < wave->cooldown_seconds);
        app.HandleMeleeHit(caster);
        CHECK(enemy.hp == Constants::kMaxHp - 5 && enemy.pos.x == 145);
        CHECK(enemy.knockback_ticks == Constants::kKnockbackTicks);
        float previous_step = 7.0f;
        for (int tick = 0; tick < Constants::kKnockbackTicks; ++tick) {
            const float x = enemy.pos.x;
            app.AdvanceKnockback(enemy);
            const float step = enemy.pos.x - x;
            CHECK(step > 0 && step < previous_step);
            previous_step = step;
        }
        app.AdvanceKnockback(enemy);
        CHECK(std::abs(enemy.pos.x - 177) < 0.001f && enemy.knockback_ticks == 0);
        CHECK(ally.hp == Constants::kMaxHp && ally.pos.x == 145);
        CHECK(distant.hp == Constants::kMaxHp && distant.pos.x == 152);
        enemy.pos.x = 145;
        app.HandleMeleeHit(caster);
        CHECK(enemy.hp == Constants::kMaxHp - 5 && enemy.pos.x == 145);
        caster.melee_active_remaining = 0;
        app.SimulatePlayerFromInput(caster, input, float(Constants::kFixedDt));
        CHECK(caster.melee_active_remaining == 0);
        enemy.hp = Constants::kMaxHp;
        caster.melee_cooldown_remaining = 0;
        swing();
        app.HandleMeleeHit(caster);
        CHECK(enemy.hp == Constants::kMaxHp); // Outside sword reach.
        caster.weapon_slots[0] = "hammer_item";
        CHECK(app.GetPrimaryAttack(caster)->family_type == "hammer");
        caster.weapon_slots[0].clear();
        caster.melee_cooldown_remaining = caster.melee_active_remaining = 0;
        state.map.tiles[3 * state.map.width + 5] = TileType::Water;
        swing();
        app.HandleMeleeHit(caster);
        CHECK(enemy.hp == Constants::kMaxHp - 5);
        for (int tick = 0; tick < Constants::kKnockbackTicks; ++tick) app.AdvanceKnockback(enemy);
        CHECK(enemy.pos.x > 145 && enemy.pos.x <= 160 - Constants::kPlayerHitboxWidth / 2);
        enemy.knockback_ticks = 5;
        enemy.knockback_remaining = {4, 0};
        app.HandlePlayerDeath(enemy, -1, false);
        CHECK(enemy.knockback_ticks == 0 && enemy.knockback_remaining.x == 0);
    }

    static void CheckStaff() {
        GameApp app(false, true);
        app.InitializeHeadlessAssets();
        auto& state = app.state_;
        state.map.width = state.map.height = 10;
        state.map.tiles.assign(100, TileType::Grass);
        state.match.match_running = true;
        state.players.resize(2);
        auto& caster = state.players[0];
        auto& enemy = state.players[1];
        caster.id = 0;
        caster.team = 0;
        enemy.id = 1;
        enemy.team = 1;
        caster.pos = state.map.CellCenterWorld({3, 3});
        enemy.pos = state.map.CellCenterWorld({4, 3});
        const auto* wave = app.GetPrimaryAttack(caster);
        CHECK(app.ResolveSpawnCheatPrototypeId("staff") == "staff_item");
        app.SpawnObjectInstanceAtCell("staff_item", {3, 3});
        app.UpdateMapObjects(.1f);
        CHECK(state.map_objects.empty() && caster.weapon_slots[0] == "staff_item");
        const auto* staff_wave = app.GetPrimaryAttack(caster);
        CHECK(staff_wave && staff_wave->id == "staff_wave" && !app.TryEquipItem(caster, "sword_item"));
        CHECK(staff_wave->damage == wave->damage && staff_wave->knockback_pixels == wave->knockback_pixels);
        CHECK(app.GetEquippedModularLayers(caster) == std::vector<std::string>{"staff"});
        ClientInputMessage input;
        input.aim_x = enemy.pos.x;
        input.aim_y = enemy.pos.y;
        input.primary_pressed = true;
        app.SimulatePlayerFromInput(caster, input, float(Constants::kFixedDt));
        CHECK(caster.melee_cooldown_remaining == 1.5f);
        app.UpdateActiveModularAttackVisuals(0);
        CHECK(app.TryDropSlotToWorld(caster, SlotFamily::Weapon, 0, false));
        app.UpdateActiveModularAttackVisuals(.05f);
        const auto* swing = app.FindActiveModularAttackVisual(caster.id);
        CHECK(swing && swing->uses_wave_fx && swing->equipped_layers == std::vector<std::string>{"staff"});
        caster.melee_active_remaining = .06f;
        app.HandleMeleeHit(caster);
        CHECK(enemy.hp == Constants::kMaxHp - 5 && enemy.knockback_ticks == Constants::kKnockbackTicks);
        app.UpdateMapObjects(.1f);
        CHECK(state.map_objects.size() == 1 && state.map_objects[0].prototype_id == "staff_item");
    }

    static void CheckArcaneRune() {
        GameApp app(false, true);
        app.InitializeHeadlessAssets();
        auto& state = app.state_;
        state.map.width = state.map.height = 12;
        state.map.tiles.assign(144, TileType::Grass);
        auto& caster = state.players.emplace_back();
        caster.id = 0;
        caster.team = Constants::kTeamRed;
        caster.pos = state.map.CellCenterWorld({5, 5});
        constexpr auto arcane = RuneType::Arcane;
        CHECK(app.GetRuneRequiredCastleLevel(arcane) == app.GetRuneRequiredCastleLevel(RuneType::Earth));
        CHECK(!app.EquipRuneToCastleLoadout(caster, arcane, 1));
        CHECK(app.EquipRuneToCastleLoadout(caster, arcane, 2));
        CHECK(!app.EquipRuneToCastleLoadout(caster, arcane, 2));
        CHECK(app.EquipRuneToCastleLoadout(caster, RuneType::Earth, 2));
        CHECK(!app.EquipRuneToCastleLoadout(caster, RuneType::Water, 2));
        CHECK(caster.rune_slots[2] == RuneType::Catalyst);
        CHECK(GetRuneManaCost(arcane) == GetRuneManaCost(RuneType::Earth));
        CHECK(GetRuneCooldownSeconds(arcane) == GetRuneCooldownSeconds(RuneType::Earth));
        const auto old = app.spell_patterns_.GetSymbolInfo("a");
        const auto latest = app.spell_patterns_.GetSymbolInfo("A");
        CHECK(old && old->rune_type == arcane && old->placement_constraint == PlacementConstraint::Old);
        CHECK(latest && latest->rune_type == arcane && latest->placement_constraint == PlacementConstraint::Latest);

        const GridCoord cell{5, 4};
        const auto target = state.map.CellCenterWorld(cell);
        ClientInputMessage input;
        input.request_rune_type = static_cast<int>(arcane);
        input.aim_x = target.x;
        input.aim_y = target.y;
        caster.mana_regen_per_second = 0;
        caster.mana = 6;
        app.SimulatePlayerFromInput(caster, input, Constants::kFixedDt);
        CHECK(!caster.rune_placing_mode && !app.TryPlaceRune(caster, target));
        caster.mana = 30;
        input.primary_pressed = true;
        app.SimulatePlayerFromInput(caster, input, Constants::kFixedDt);
        CHECK(caster.selected_rune_slot == 0 && caster.selected_rune_type == arcane);
        CHECK(caster.mana == 23 && GetPlayerRuneCooldownRemaining(caster, arcane) == 6);
        CHECK(GetPlayerRuneCooldownRemaining(caster, RuneType::Earth) == Constants::kRuneMinCrossCooldownSeconds);
        CHECK(!app.TryPlaceRune(caster, state.map.CellCenterWorld({4, 5})));
        app.UpdateRunes(GetRuneActivationSeconds(arcane));
        app.HandleEventsHost();
        CHECK(state.runes.size() == 1 && state.runes.front().active && state.influence_zones.size() == 9);

        ServerSnapshotMessage snapshot;
        snapshot.players.push_back(SnapshotTranslation::BuildPlayerSnapshot(caster));
        snapshot.runes.push_back(SnapshotTranslation::BuildRuneSnapshot(state.runes.front()));
        const auto packet = binary::EncodeSnapshotPacket(snapshot);
        binary::DecodedPacketHeader header;
        CHECK(binary::DecodePacketHeader(packet.data(), packet.size(), header));
        const auto decoded = binary::DecodeSnapshotPayload(header.payload, header.payload_size);
        CHECK(decoded && decoded->runes.at(0).rune_type == static_cast<int>(arcane));
        Player replica;
        SnapshotTranslation::ApplyPlayerSnapshot(&replica, decoded->players.at(0), "Caster");
        CHECK(replica.rune_slots == caster.rune_slots && replica.selected_rune_type == arcane);
        CHECK(replica.rune_cooldown_remaining == caster.rune_cooldown_remaining);
        CHECK(replica.rune_cooldown_total == caster.rune_cooldown_total);

        auto& altar = app.altars_.emplace_back();
        altar.output_cell = {5, 3};
        altar.required_slot_count = 1;
        altar.slot_object_ids = {app.SpawnObjectInstanceAtCell("altar_rune_slot_generic", cell)};
        app.UpdateAltars(Constants::kFixedDt);
        CHECK(state.runes.empty() && state.map_objects.back().prototype_id == "catalyst_charge_pickup");

        // The host enforces the same level requirement on a client's loadout.
        ClientActionMessage action;
        action.has_inventory_layout_sync = true;
        action.rune_slots = snapshot.players.front().rune_slots;
        action.item_slots.resize(caster.item_slots.size());
        action.item_slot_counts.resize(caster.item_slot_counts.size());
        action.item_slot_cooldown_remaining.resize(caster.item_slot_cooldown_remaining.size());
        action.item_slot_cooldown_total.resize(caster.item_slot_cooldown_total.size());
        const auto request = binary::EncodeClientActionPacket(action);
        CHECK(binary::DecodePacketHeader(request.data(), request.size(), header));
        const auto layout = binary::DecodeClientActionPayload(header.payload, header.payload_size);
        CHECK(layout);
        auto& castle = state.castles.emplace_back();
        castle.team = caster.team;
        castle.cell = {5, 5};
        app.ApplyInventoryLayoutSync(caster, *layout);
        CHECK(!app.IsRuneAvailableToPlayer(caster, arcane));
        castle.level = 2;
        app.ApplyInventoryLayoutSync(caster, *layout);
        CHECK(caster.rune_slots == replica.rune_slots);
    }

    static void CheckArcanePuff() {
        GameApp app(false, true);
        app.InitializeHeadlessAssets();
        auto& state = app.state_;
        state.map.width = state.map.height = 24;
        state.map.tiles.assign(24 * 24, TileType::Grass);
        const GridCoord origin{10, 10};
        const auto center = state.map.CellCenterWorld(origin);
        app.PlayArcanePuff(origin);
        CHECK(state.particles.empty());  // Simulation-only runs skip cosmetic effects.
        app.headless_ = false;
        state.runes = {{1, 0, 0, origin, RuneType::Arcane, 1, true}};
        app.event_queue_.Push(RunePlacedEvent{0, 0, origin, RuneType::Arcane, 1});
        app.HandleEventsHost();
        CHECK(state.runes.size() == 1 && state.particles.empty());

        // A single placement completes two spells and consumes one Arcane crystal.
        // The visual-only fixture has no host. Count matches without starting a server.
        int casts = 0;
        app.spell_runtime_registry_.Register("fire_explosion", [&](const SpellRuntimeMatch&, const SpellRuntimeContext&) {
            ++casts;
            return true;
        });
        state.runes = {{2, 0, 0, {9, 10}, RuneType::Fire, 2, true},
                       {3, 0, 0, {11, 10}, RuneType::Fire, 3, true},
                       {4, 0, 0, origin, RuneType::Arcane, 4, true}};
        app.event_queue_.Push(RunePlacedEvent{0, 0, origin, RuneType::Arcane, 4});
        app.HandleEventsHost();
        CHECK(state.runes.empty() && casts == 2);
        CHECK(state.particles.size() == 1);
        const auto& puff = state.particles.front();
        CHECK(puff.animation_key == "arcane_puff" && puff.pos.x == center.x && puff.pos.y == center.y);
        CHECK(puff.age_seconds == 0 && puff.lifetime_seconds == 0.80f);
        app.UpdateParticles(.33f);
        CHECK(state.particles.size() == 1);
        app.UpdateParticles(.48f);
        CHECK(state.particles.empty());
        app.PlayArcanePuff(origin, .81f);
        CHECK(state.particles.empty());
        app.PlayArcanePuff(origin, .39f);
        CHECK(state.particles.size() == 1 && state.particles.front().age_seconds == .39f);
        app.UpdateParticles(.42f);
        CHECK(state.particles.empty());
        app.headless_ = true;
    }

    static void CheckFireExplosion() {
        GameApp app(false, true);
        app.InitializeHeadlessAssets();
        auto& state = app.state_;
        state.map.width = state.map.height = 24;
        state.map.tiles.assign(24 * 24, TileType::Grass);
        state.match.match_running = true;
        state.match.elapsed_seconds = 3;
        state.next_entity_id = 10;
        const GridCoord fire{11, 11};
        const auto start = state.map.CellCenterWorld(fire);
        const auto cast = [&](int dx, int dy, bool arcane_last) {
            const GridCoord arcane{fire.x - dx, fire.y - dy};
            state.runes = {{1, 0, 1, fire, RuneType::Fire, arcane_last ? 1 : 2, true},
                           {2, 0, 1, arcane, RuneType::Arcane, arcane_last ? 2 : 1, true}};
            app.event_queue_.Push(RunePlacedEvent{0, 1, arcane_last ? arcane : fire,
                                                   arcane_last ? RuneType::Arcane : RuneType::Fire, 2});
            app.HandleEventsHost();
        };
        auto& pending = app.pending_fire_explosions_;
        cast(2, 0, true);
        CHECK(pending.empty() && state.runes.size() == 2);
        for (int dx = -1; dx <= 1; ++dx) for (int dy = -1; dy <= 1; ++dy) {
            if (!dx && !dy) continue;
            cast(dx, dy, false);
            CHECK(pending.empty() && state.runes.size() == 2);
            cast(dx, dy, true);
            CHECK(state.runes.empty() && pending.size() == 1 && state.projectiles.empty());
            const auto& wave = pending.front().wave;
            CHECK(wave.teleport && wave.teleport->from_x == start.x && wave.teleport->from_y == start.y);
            const float distance = 5 * state.map.cell_size / std::hypot(dx, dy);
            CHECK(std::abs(wave.origin_world_x - start.x - dx * distance) < .001f);
            CHECK(std::abs(wave.origin_world_y - start.y - dy * distance) < .001f);
            CHECK(wave.owner_player_id == 0 && wave.owner_team == 1);
            pending.clear();
        }

        cast(1, 0, true);
        const auto wave = pending.front().wave;
        state.players.resize(4);
        for (int i = 0; i < 4; ++i) {
            auto& p = state.players[i];
            p.id = i;
            p.team = i < 2 ? 1 : 0;
            p.pos = {wave.origin_world_x, wave.origin_world_y - Constants::kPlayerHitboxOffsetY};
        }
        state.players[0].pos = start;
        state.players[3].pos.x = start.x + 32;
        const int vase = app.SpawnObjectInstanceAtCell("vase_1", {13, 11});
        state.map.tiles[11 * 24 + 14] = TileType::Water;
        for (int i = 0; i < 18; ++i) {
            state.match.elapsed_seconds = 3 + i * float(Constants::kFixedDt);
            app.UpdateFireWaveSegments(Constants::kFixedDt);
            CHECK(state.projectiles.empty() && state.fire_wave_segments.empty() && pending.size() == 1);
        }
        state.match.elapsed_seconds = wave.start_time_seconds;
        app.UpdateFireWaveSegments(Constants::kFixedDt);
        CHECK(pending.empty() && state.fire_wave_segments.size() == Constants::kFireWaveSegmentCount);
        for (int i = 1; i < 60; ++i) {
            state.match.elapsed_seconds = wave.start_time_seconds + i * float(Constants::kFixedDt);
            app.UpdateFireWaveSegments(Constants::kFixedDt);
        }
        CHECK(state.fire_wave_segments.empty() && app.fire_wave_damage_ledgers_.empty());
        CHECK(state.players[0].hp == Constants::kMaxHp && state.players[1].hp == Constants::kMaxHp);
        CHECK(state.players[2].hp == Constants::kMaxHp - Constants::kFireExplosionDamage);
        CHECK(state.players[3].hp == Constants::kMaxHp && app.FindMapObjectById(vase)->hp == 50);
        CHECK(!state.embers_tile_modifiers.empty());

        // A separate impact can have different damage, still once per target across all segments.
        auto other = wave;
        other.teleport.reset();
        other.source_spirit_id = state.next_entity_id++;
        other.start_time_seconds = state.match.elapsed_seconds;
        app.SpawnFireWaveSegments(other, 7);
        state.match.elapsed_seconds += .02f;
        app.UpdateFireWaveSegments(.02f);
        CHECK(state.players[2].hp == Constants::kMaxHp - Constants::kFireExplosionDamage - 7);
    }

    static void CheckHealingField() {
        GameApp app(false, true);
        app.InitializeHeadlessAssets();
        auto& state = app.state_;
        state.map.width = state.map.height = 12;
        state.map.tiles.assign(144, TileType::Grass);
        const auto place = [&](int dx, int dy, bool earth_last) {
            state.runes.clear();
            state.healing_fields.clear();
            const GridCoord earth{5, 5}, water{5 + dx, 5 + dy};
            state.runes.push_back({1, 0, 1, water, RuneType::Water, earth_last ? 1 : 2, true});
            state.runes.push_back({2, 0, 1, earth, RuneType::Earth, earth_last ? 2 : 1, true});
            app.CheckSpellPatterns({0, 1, earth_last ? earth : water, earth_last ? RuneType::Earth : RuneType::Water, 2});
        };
        place(2, 2, true);
        CHECK(state.healing_fields.empty());
        place(1, 0, true);
        CHECK(state.healing_fields.empty());
        for (int dx : {-1, 1}) for (int dy : {-1, 1}) {
            place(dx, dy, false);
            CHECK(state.healing_fields.empty());
            place(dx, dy, true);
            CHECK(state.healing_fields.size() == 1);
            CHECK(!state.runes[0].active && !state.runes[1].active);
            const auto& field = state.healing_fields.front();
            const auto c = field.cast.center;
            CHECK(c.x == 176 + dx * 16 && c.y == 176 + dy * 16);
            CHECK(field.Contains({c.x + dx * 38, c.y + dy * 38}, 32));
            CHECK(!field.Contains({c.x + dx * 39, c.y + dy * 39}, 32));
            CHECK(field.Contains({c.x + dx * 11, c.y - dy * 11}, 32));
            CHECK(!field.Contains({c.x + dx * 12, c.y - dy * 12}, 32));
        }
        auto& field = state.healing_fields.front();
        CHECK(field.pillars.empty());
        field.GeneratePillars(32);
        CHECK(!field.pillars.empty());
        for (const auto& pillar : field.pillars) CHECK(field.Contains(pillar.base, 32));
        // A late joiner derives the same accents directly from the cast and age.
        HealingField replica;
        replica.cast = field.cast;
        replica.GeneratePillars(32);
        for (int tick = 0; tick < HealingField::kDuration * Constants::kTicksPerSecond; ++tick) {
            const float age = tick * Constants::kFixedDt;
            int accents = 0;
            for (size_t i = 0; i < field.pillars.size(); ++i) {
                const bool colored = field.UsesTeamColor(i, age);
                CHECK(replica.UsesTeamColor(i, age) == colored);
                accents += colored;
                if (tick && colored != field.UsesTeamColor(i, (tick - 1) * Constants::kFixedDt)) {
                    const float phase = std::fmod(age + field.pillars[i].animation_offset, HealingField::kPillarCycle);
                    CHECK(phase <= Constants::kFixedDt + 1e-5f);
                }
            }
            CHECK(accents == 2 || accents == 3);
        }
        state.players.resize(4);
        for (int i = 0; i < 4; ++i) {
            auto& p = state.players[i];
            p.id = i;
            p.alive = i != 3;
            p.team = i == 2 ? 2 : 1;
            p.pos = field.cast.center;
            p.hp = 50;
        }
        auto& caster = state.players[0];
        auto& ally = state.players[1];
        ally.pos = {};
        app.UpdateHealingFields();
        CHECK(caster.status_effects.size() == 1 && ally.status_effects.empty());
        CHECK(state.players[2].status_effects.empty() && state.players[3].status_effects.empty());
        caster.pos = {};
        app.UpdateHealingFields();
        caster.pos = ally.pos = field.cast.center;
        state.match.elapsed_seconds = 5.9f;
        app.UpdateHealingFields();
        CHECK(caster.status_effects.size() == 1 && ally.status_effects.size() == 1);
        state.match.elapsed_seconds = 6;
        state.players[3].alive = true;
        app.UpdateHealingFields();
        CHECK(state.players[3].status_effects.empty());
        CHECK(state.healing_fields.size() == 1);
        for (const auto& pillar : field.pillars) {
            CHECK(pillar.end_age >= HealingField::kDuration && pillar.end_age <= HealingField::kVisualDuration);
            const float cycles = (pillar.end_age + pillar.animation_offset) / HealingField::kPillarCycle;
            CHECK(std::abs(cycles - std::round(cycles)) < 1e-5f);
        }
        state.match.elapsed_seconds = HealingField::kVisualDuration;
        app.UpdateHealingFields();
        CHECK(state.healing_fields.empty());
        for (int i = 0; i < 360; ++i) app.UpdatePlayerStatusEffects(ally, 1.0f / 60);
        CHECK(ally.hp == 70);
        place(1, 1, true);
        app.UpdateHealingFields();
        CHECK(caster.status_effects.size() == 2);
    }

    static void CheckBotTactics() {
        GameApp app(false, true);
        app.InitializeHeadlessAssets();
        app.bot_profiles_ = {ai::Profile{}};
        app.bot_profiles_[0].search = app.bot_profiles_[0].arcane = 1;
        app.bot_slots_ = {{Constants::kTeamRed, 0, ai::Skill::Hard}};
        auto& state = app.state_;
        auto& ai = app.bot_director_;
        constexpr float step = float(Constants::kFixedDt);
        const auto cell = [&](int x, int y = 12) { return state.map.CellCenterWorld({x, y}); };
        const auto reset = [&] {
            state = {};
            state.map.width = state.map.height = 32;
            state.map.tiles.assign(32 * 32, TileType::Grass);
            state.match.match_running = true;
            state.match.mode_type = MatchModeType::MostKillsTimed;
            state.match.zone_enabled = false;
            state.match.time_remaining = 300;
            state.match.elapsed_seconds = 5;
            state.match.arena_center_world = cell(16);
            state.players.resize(2);
            auto& bot = state.players[0];
            bot.id = ai::kBotIdBase;
            bot.team = Constants::kTeamRed;
            bot.pos = cell(6);
            bot.mana = bot.max_mana;
            bot.rune_slots = {RuneType::None, RuneType::None, RuneType::Catalyst, RuneType::None};
            auto& enemy = state.players[1];
            enemy.id = 0;
            enemy.team = Constants::kTeamBlue;
            enemy.pos = cell(12);
            ai.Reset(app, 64);
        };
        const auto advance = [&](int ticks) {
            for (int i = 0; i < ticks; ++i) app.SimulateHostGameplay(step);
        };
        const auto rune = [&](RuneType type, int x) {
            Rune& r = state.runes.emplace_back();
            r.id = state.next_entity_id++;
            r.cell = {x, 12};
            r.rune_type = type;
            r.active = true;
            r.owner_team = Constants::kTeamBlue;
            r.owner_player_id = 0;
        };

        // A stationary opponent behind cover can leave both duelists
        // standing at their preferred casting distance indefinitely.
        const auto duel_spacing = [&](float wait, int hp, bool moving, MatchModeType mode) {
            reset();
            auto& bot = state.players[0];
            auto& rival = state.players[1];
            state.match.mode_type = mode;
            bot.rune_slots[0] = RuneType::Fire;
            bot.hp = hp;
            ai.Reset(app, 64);
            ai.Tick(app, step);
            state.match.elapsed_seconds += wait;
            if (moving) rival.vel = {0, 60};
            ai.Tick(app, step);
            CHECK(ai.Bots()[0].goal.task == ai::Task::Hunt);
            return Vector2Distance(ai.Bots()[0].goal.point, rival.pos);
        };
        CHECK(duel_spacing(8, 100, false, MatchModeType::BestOfKills) > 60);
        CHECK(duel_spacing(14, 100, false, MatchModeType::BestOfKills) < 30);
        CHECK(duel_spacing(14, 90, false, MatchModeType::BestOfKills) > 60);
        CHECK(duel_spacing(26, 90, false, MatchModeType::BestOfKills) < 30);
        CHECK(duel_spacing(26, 100, true, MatchModeType::BestOfKills) > 60);
        CHECK(duel_spacing(26, 100, false, MatchModeType::MostKillsTimed) > 60);

        // Two banks connected only by a lane beyond the final circle.
        // A survivable detour is worthwhile in a kill race or when
        // trailing on the clock. Commit to the reachable landing.
        const auto banks = [&](MatchModeType mode, int hp, bool hammer, int bridge_row, bool loot = false,
                               int red_lead = 0) {
            reset();
            auto& match = state.match;
            const float size = float(state.map.cell_size);
            match.mode_type = mode;
            match.red_team_kills = 2 + red_lead;
            match.blue_team_kills = 2;
            match.zone_enabled = true;
            match.min_arena_radius_tiles = 6;
            match.arena_radius_world = 6 * size;
            match.arena_center_world = {16.5f * size, 24 * size};
            state.map.tiles.assign(32 * 32, TileType::Water);
            for (int i = bridge_row; i <= 25; ++i) state.map.tiles[i * 32 + 11] = TileType::Grass;
            for (int i = 11; i <= 16; ++i) state.map.tiles[bridge_row * 32 + i] = TileType::Grass;
            for (int i = bridge_row; i <= 19; ++i) state.map.tiles[i * 32 + 16] = TileType::Grass;
            auto& bot = state.players.front();
            bot.pos = {11.5f * size, 22 * size};
            bot.hp = hp;
            if (hammer) bot.weapon_slots[0] = "hammer_item";
            state.players[1].pos = {16.5f * size, 19.2f * size};
            if (loot) CHECK(app.SpawnObjectInstanceAtCell("sword_item", {16, 19}) >= 0);
            ai.Reset(app, 64);
            ai.Tick(app, step);
            return ai.Bots()[0].goal.task;
        };
        CHECK(banks(MatchModeType::MostKillsTimed, 100, false, 18) == ai::Task::Hunt);
        CHECK(banks(MatchModeType::MostKillsTimed, 100, false, 18, false, 1) == ai::Task::Hunt);
        CHECK(banks(MatchModeType::MostKillsTimed, 100, false, 18, false, -1) == ai::Task::Flank);
        CHECK(banks(MatchModeType::BestOfKills, 100, false, 17) == ai::Task::Hunt);
        CHECK(banks(MatchModeType::BestOfKills, 12, true, 18) == ai::Task::Hunt);
        // A weapon drop on the far bank can outrank the opponent.
        // It must not strand the bot on this side of the water.
        CHECK(banks(MatchModeType::MostKillsTimed, 100, false, 18, true) == ai::Task::Loot);
        CHECK(banks(MatchModeType::BestOfKills, 100, false, 18, true) == ai::Task::Flank);
        CHECK(banks(MatchModeType::BestOfKills, 100, true, 18) == ai::Task::Flank);
        const auto landing = ai.Bots()[0].goal.point;
        CHECK(!app.IsOutsideArena(landing));
        CHECK(landing.x > cell(15).x);
        state.players[0].pos = cell(11, 19);
        CHECK(app.IsOutsideArena(state.players[0].pos));
        state.match.elapsed_seconds += .4f;
        ai.Tick(app, step);
        CHECK(ai.Bots()[0].goal.task == ai::Task::Flank);
        CHECK(Vector2Distance(ai.Bots()[0].goal.point, landing) < 1);

        // Aiming at a trapped player is different from deliberately
        // aiming at a wall. Hitting the ice with Water sustains it.
        const auto wave_at = [&](bool pinned, bool vase = false) {
            reset();
            state.players[0].rune_slots[0] = RuneType::Water;
            state.players[1].pos.y -= Constants::kPlayerHitboxOffsetY;
            if (vase) {
                app.SpawnObjectInstanceAtCell("vase_4", {12, 12});
                ai.Reset(app, 64);
            }
            if (pinned) {
                auto& wall = state.ice_walls.emplace_back();
                wall.cell = {12, 12};
                wall.state = IceWallState::Active;
                wall.hp = Constants::kIceWallMaxHp;
            }
            ai.Tick(app, step);
            const auto& input = app.latest_remote_inputs_.at(ai::kBotIdBase);
            return input.primary_pressed && input.request_rune_type == int(RuneType::Water);
        };
        CHECK(wave_at(false));
        CHECK(!wave_at(true));
        CHECK(wave_at(false, true));
        CHECK(!wave_at(true, true));

        // A wizard can stand inside a walkable vase. Fire must be able
        // to open the cover even while the wizard remains the focus.
        reset();
        state.players[0].rune_slots[0] = RuneType::Fire;
        state.players[1].pos.y -= Constants::kPlayerHitboxOffsetY;
        const int cover = app.SpawnObjectInstanceAtCell("vase_4", {12, 12});
        const int cover_hp = app.FindMapObjectById(cover)->hp;
        ai.Reset(app, 64);
        advance(120);
        CHECK(ai.Bots()[0].focus == state.players[1].id);
        CHECK(app.FindMapObjectById(cover)->hp < cover_hp || state.players[1].hp < state.players[1].MaxHp());

        // Seven mana pays for a trap. Without a spare volley this
        // should be used only by a wizard with no ranged option.
        const auto trap = [&](RuneType partner, float spare = 0.f) {
            reset();
            auto& bot = state.players[0];
            bot.mana = Constants::kRuneManaCostEarth + spare;
            bot.rune_slots[0] = RuneType::Earth;
            bot.rune_slots[1] = partner;
            if (partner != RuneType::None) SetPlayerRuneCooldown(bot, partner, 5, 5);
            state.players[1].vel = {160, 0};
            state.players[1].hp = Constants::kProjectileDamage; // No extra reserve.
            ai.Tick(app, step);
            const auto& input = app.latest_remote_inputs_.at(ai::kBotIdBase);
            return input.primary_pressed && input.request_rune_type == int(RuneType::Earth);
        };
        CHECK(trap(RuneType::None));
        CHECK(!trap(RuneType::Water));
        CHECK(!trap(RuneType::Fire));
        CHECK(!trap(RuneType::Fire, 2 * Constants::kRuneManaCostFire));
        CHECK(trap(RuneType::Fire, 4 * Constants::kRuneManaCostFire));
        CHECK(ai.Bots()[0].aim.x == cell(14).x); // Lead is capped at two tiles.
        CHECK(trap(RuneType::Water, 4 * Constants::kRuneManaCostWater));

        // Moving an unseen enemy across the patch must not alter the
        // decision, aim or waypoint. The last visible velocity can be used.
        const auto search = [&](int hidden_x) {
            reset();
            auto& enemy = state.players[1];
            for (int x = 13; x <= 20; ++x)
                state.map.tall_grass.Mark(32, 32, x, 12, GrassSpecies::Broadleaf);
            enemy.vel = {90, 0};
            state.UpdatePlayerVisibility();
            ai.Tick(app, step);
            CHECK(ai.Bots()[0].focus == enemy.id);
            enemy.pos = cell(hidden_x);
            state.match.elapsed_seconds += .2f;
            state.UpdatePlayerVisibility();
            CHECK(enemy.NotVisibleTo(Constants::kTeamRed));
            ai.Tick(app, step);
            const auto& b = ai.Bots()[0];
            CHECK(b.goal.task == ai::Task::Search && state.map.InTallGrass(b.goal.point));
            const auto input = app.latest_remote_inputs_.at(ai::kBotIdBase);
            CHECK(!input.primary_pressed && !input.grappling_pressed);
            const std::array<float, 6> choice{b.goal.point.x, b.goal.point.y, input.aim_x, input.aim_y,
                                              input.move_x, input.move_y};
            state.match.elapsed_seconds += 6;
            ai.Tick(app, step);
            CHECK(b.focus < 0 && b.goal.task != ai::Task::Search);
            return choice;
        };
        const auto near_edge = search(13);
        CHECK(near_edge == search(20));

        // A camper who was never visible offers no location. Patrol
        // the same cover regardless of where they are actually hiding.
        const auto scout = [&](int hidden_x, int hp = 100, int lead = 0, bool in_cover = false) {
            reset();
            state.players[0].hp = hp;
            state.match.red_team_kills = std::max(0, lead);
            state.match.blue_team_kills = std::max(0, -lead);
            if (in_cover) state.map.tall_grass.Mark(32, 32, 6, 12, GrassSpecies::Broadleaf);
            for (int x = 11; x <= 20; ++x)
                state.map.tall_grass.Mark(32, 32, x, 12, GrassSpecies::Broadleaf);
            state.players[1].pos = cell(hidden_x);
            state.UpdatePlayerVisibility();
            ai.Reset(app, 64);
            ai.Tick(app, step);
            const auto& b = ai.Bots()[0];
            const auto expected = lead > 0 ? ai::Task::Cover : ai::Task::Patrol;
            CHECK(b.focus < 0 && b.goal.task == expected && state.map.InTallGrass(b.goal.point));
            CHECK(!app.latest_remote_inputs_.at(ai::kBotIdBase).primary_pressed);
            return b.goal.point.x;
        };
        CHECK(scout(11) == scout(20));
        // Wounded with no higher priority action available. Look for an
        // equalizer when behind, seek cover or stay hidden with a lead.
        CHECK(scout(11, 12, -1) == scout(20, 12, -1));
        CHECK(scout(20, 12, 1) == cell(11).x);
        CHECK(scout(20, 12, 1, true) == cell(6).x);
        // A lead in an untimed race still needs another kill.
        state.match.mode_type = MatchModeType::BestOfKills;
        ai.Reset(app, 64);
        ai.Tick(app, step);
        CHECK(ai.Bots()[0].goal.task == ai::Task::Patrol);
        CHECK(ai.Bots()[0].goal.point.x >= cell(11).x);

        // One missing opponent must not distract the team from a visible
        // minimap contact beyond direct spell range. All enemies dead
        // also does not imply a camper in the nearest patch.
        reset();
        state.map.tall_grass.Mark(32, 32, 11, 12, GrassSpecies::Broadleaf);
        state.players[1].pos = cell(11);
        auto& visible = state.players.emplace_back();
        visible.id = 1;
        visible.team = Constants::kTeamBlue;
        visible.pos = cell(25);
        state.UpdatePlayerVisibility();
        ai.Reset(app, 64);
        ai.Tick(app, step);
        CHECK(state.players[1].NotVisibleTo(Constants::kTeamRed));
        CHECK(ai.Bots()[0].focus == -1);
        CHECK(ai.Bots()[0].goal.point.x == cell(25).x);
        CHECK(!ai.Bots()[0].metrics.tactics.count("scout"));
        state.players[1].alive = visible.alive = false;
        ai.Reset(app, 64);
        ai.Tick(app, step);
        CHECK(!ai.Bots()[0].metrics.tactics.count("scout"));

        // A potion just inside the pickup search radius isn't worth the
        // trip. Dropping that option should still send us to the public
        // minimap contact, even if the empty enemy spawn is closer.
        reset();
        state.castles.push_back({2, Constants::kTeamBlue, {4, 20}});
        state.players[1].pos = cell(25);
        const int spare = app.SpawnObjectInstanceAtCell("health_small", {16, 12});
        CHECK(app.CanTargetPickup(state.players[0], *app.FindMapObjectById(spare)));
        ai.Reset(app, 64);
        ai.Tick(app, step);
        CHECK(ai.Bots()[0].goal.task == ai::Task::Patrol);
        CHECK(ai.Bots()[0].goal.target == state.players[1].id);

        // A mastery-only opener can't fire a projectile. Seeing a wizard
        // across the lane mustn't freeze a bot beside an unopened vase.
        reset();
        state.players[0].weapon_mastery = true;
        state.players[1].pos = cell(16);
        const int gear_vase = app.SpawnObjectInstanceAtCell("vase_1", {7, 12});
        ai.Reset(app, 64);
        advance(110);
        CHECK(ai.Bots()[0].focus == state.players[1].id);
        CHECK(app.FindMapObjectById(gear_vase)->hp < 50);

        // Hold across decisions, then release through the normal player
        // input path. Tide Hook has two different actions depending on gear.
        const auto special = [&](const char* weapon, const std::string& action) {
            reset();
            auto& caster = state.players[0];
            CHECK(app.TryEquipItem(caster, weapon));
            if (action == "reel") CHECK(app.TryEquipItem(caster, "grappling_hook_item"));
            caster.weapon_mastery = true;
            advance(50);
            CHECK(caster.mastery_charge_seconds > .6f);
            advance(125);
            CHECK(ai.Bots()[0].metrics.mastery.count(action));
            CHECK(ai.Bots()[0].metrics.mastery.count(action + "_hits"));
            CHECK(caster.mastery_cooldown_remaining > 0);
        };
        special("sword_item", "dash");
        special("hammer_item", "heavy");
        special("tide_hook_item", "wide");
        special("tide_hook_item", "reel");

        // Water orbs slow and drain mana, but cannot end the duel alone.
        // The caster should follow up and the low-mana defender should
        // close the gap for a free swing instead of waiting for regen.
        for (int caster : {0, 1}) {
            reset();
            auto& target = state.players[1 - caster];
            state.players[caster].weapon_slots[0] = "staff_item";
            target.hp = 28;
            target.mana = 1;
            app.AddFrozenStatus(target, 3.0f);
            rune(RuneType::Water, caster ? 11 : 7);
            ai.Tick(app, step);
            const auto& order = ai.Bots()[0].goal;
            CHECK(order.task == ai::Task::Hunt);
            CHECK(Vector2Distance(order.point, state.players[1].pos) < state.map.cell_size);
        }
        // Both offensive interactions may use someone else's rune.
        reset();
        state.players[0].weapon_slots[0] = "staff_item";
        rune(RuneType::Water, 7);
        advance(80);
        CHECK(ai.Bots()[0].metrics.staff.count("shock"));
        for (auto element : {RuneType::Water, RuneType::Earth}) {
            reset();
            auto& friend_unit = state.players[1];
            friend_unit.team = Constants::kTeamRed;
            friend_unit.hp = 40;
            friend_unit.mana = 1;
            state.players[0].weapon_slots[0] = "staff_item";
            rune(element, 7);
            // An enemy Earth rune here would slam the firing position.
            state.runes.back().owner_team = Constants::kTeamRed;
            state.runes.back().owner_player_id = state.players[0].id;
            advance(80);
            CHECK(ai.Bots()[0].metrics.staff.count(element == RuneType::Water ? "restore" : "heal"));
        }

        // Mana-starved combatants can regroup at an allied crystal.
        // Enemy crystals provide no such benefit.
        for (int team : {Constants::kTeamRed, Constants::kTeamBlue}) {
            reset();
            state.players[0].mana = 1;
            state.players[1].pos = cell(23);
            const int id = app.SpawnObjectInstanceAtCell(Constants::kManaCrystalId, {9, 12});
            auto* crystal = app.FindMapObjectById(id);
            CHECK(crystal);
            crystal->owner_team = team;
            crystal->state = MapObjectState::Active;
            ai.Tick(app, step);
            const auto& b = ai.Bots()[0];
            CHECK((b.goal.task == ai::Task::Replenish) == (team == Constants::kTeamRed));
            if (team == Constants::kTeamRed)
                CHECK(Vector2Distance(b.goal.point, cell(9)) < Constants::kManaCrystalRadiusTiles * state.map.cell_size);
            app.mana_crystal_indices_.clear();
        }
        reset();
        state.players[0].rune_slots[0] = RuneType::Arcane;
        rune(RuneType::Fire, 7);
        advance(70);
        CHECK(ai.Bots()[0].metrics.spells.count("fire_explosion"));
        CHECK(state.players[1].hp < state.players[1].MaxHp());

        // Spending the last four mana on one of four empty slots makes
        // a contested altar cheaper for the other team to finish.
        const auto pays_slot = [&](float mana, int rival_x, int slots) {
            reset();
            state.match.mode_type = MatchModeType::CastleCharge;
            auto& bot = state.players[0];
            bot.mana = mana;
            bot.rune_slots[0] = RuneType::Water;
            state.players[1].pos = cell(rival_x);
            state.castles.push_back({1, Constants::kTeamRed, {2, 1}});
            auto& altar = app.altars_.emplace_back();
            altar.output_cell = {7, 12};
            altar.output_object_id = app.SpawnObjectInstanceAtCell("altar_output_simple", altar.output_cell);
            altar.required_slot_count = slots;
            for (int i = 0; i < slots; ++i) {
                const GridCoord where{6 + (i % 2) * 2, 11 + (i / 2) * 2};
                altar.slot_object_ids.push_back(app.SpawnObjectInstanceAtCell("altar_rune_slot_generic", where));
            }
            ai.Reset(app, 64);
            ai.Tick(app, step);
            const auto& input = app.latest_remote_inputs_.at(ai::kBotIdBase);
            const auto aimed_cell = state.map.WorldToCell(ai.Bots()[0].aim);
            const bool cast = input.primary_pressed && input.request_rune_type == int(RuneType::Water) &&
                std::any_of(altar.slot_object_ids.begin(), altar.slot_object_ids.end(), [&](int id) {
                    const auto* slot = app.FindMapObjectById(id);
                    return slot && slot->cell == aimed_cell;
                });
            app.altars_.clear();
            return cast;
        };
        CHECK(pays_slot(50, 11, 4));
        CHECK(!pays_slot(4, 11, 4));
        CHECK(pays_slot(50, 11, 1));
        CHECK(!pays_slot(50, 7, 1)); // Rival stands on the drop.

        // A charge can still be spent after the home castle is cut off.
        // The two outer runes have to activate before the Catalyst.
        reset();
        state.players[0].rune_slots = {RuneType::Fire, RuneType::Earth, RuneType::Catalyst, RuneType::None};
        SetPlayerRuneChargeCount(state.players[0], RuneType::Catalyst, 1);
        advance(180);
        CHECK(ai.Bots()[0].metrics.spells.count("fire_flower"));
        CHECK(GetPlayerRuneChargeCount(state.players[0], RuneType::Catalyst) == 0);

        // Once the teleport appears, move away from the destination.
        // Friendly explosions give no reason to abandon the objective.
        for (const int team : {Constants::kTeamRed, Constants::kTeamBlue}) {
            reset();
            const auto time = state.match.elapsed_seconds + Constants::kFireExplosionTeleportSeconds;
            FireWaveStartMessage wave;
            wave.origin_world_x = cell(8).x;
            wave.origin_world_y = cell(8).y;
            wave.owner_team = team;
            wave.start_time_seconds = time;
            app.pending_fire_explosions_ = {{wave, time}};
            ai.Tick(app, step);
            const auto& b = ai.Bots()[0];
            CHECK(b.metrics.tactics.count("avoid_wave") == (team == Constants::kTeamBlue));
            if (team == Constants::kTeamBlue) CHECK(b.dodge.x < 0);
            app.pending_fire_explosions_.clear();
        }

        // A second Fire rune winding up next to a visible anchor gives
        // warning before the projectile appears. A lone rune does not.
        for (bool paired : {false, true}) {
            reset();
            if (paired) rune(RuneType::Fire, 8);
            rune(RuneType::Fire, 9);
            auto& cast = state.runes.back();
            cast.active = false;
            cast.activation_remaining_seconds = Constants::kRuneActivationFireSeconds;
            ai.Tick(app, step);
            const auto& b = ai.Bots()[0];
            CHECK(b.metrics.tactics.count("read_bolt") == paired);
            if (paired) CHECK(std::abs(b.dodge.y) > .9f);
        }

        // In the final circle a safe player can fight and move laterally.
        // Standing half a tile inside used to lock them in Escape forever.
        for (auto distance : {5.5f, 6.5f}) {
            reset();
            auto& match = state.match;
            match.zone_enabled = true;
            match.min_arena_radius_tiles = 6;
            match.arena_radius_world = 6 * state.map.cell_size;
            match.arena_center_world = cell(12);
            state.players[0].pos.x = match.arena_center_world.x - state.map.cell_size * distance;
            ai.Reset(app, 64);
            ai.Tick(app, step);
            CHECK((ai.Bots()[0].goal.task == ai::Task::Escape) == (distance > 6));
        }

        // A wizard with its feet on the last center must keep going. Aiming
        // at the exit itself leaves zero movement until the band expires.
        for (const int direction : {-1, 1}) {
            reset();
            auto& rider = state.players[0];
            rider.pos = Vector2Subtract(cell(16), {0, Constants::kPlayerHitboxOffsetY});
            rider.mana = 0;
            state.players[1].pos = cell(16 + direction * 11);
            auto& band = state.rolling_bands.emplace_back();
            band.id = state.next_entity_id++;
            band.team = rider.team;
            band.start = {16 - direction * (band.tiles - 1), 12};
            band.direction = direction > 0 ? SpellDirection::Right : SpellDirection::Left;
            ai.Reset(app, 64);
            ai.Tick(app, step);
            CHECK(ai.Bots()[0].goal.task == ai::Task::Hunt);
            CHECK(app.latest_remote_inputs_.at(ai::kBotIdBase).move_x * direction > .5f);
        }

        // Meet an oncoming bare-handed wizard with the free wave.
        // Stay out of reach while the wave is recharging.
        for (const bool ready : {false, true}) {
            reset();
            auto& caster = state.players[0];
            caster.pos = cell(10);
            caster.melee_cooldown_remaining = ready ? 0.f : 1.f;
            state.players[1].vel = {-Constants::kPlayerMaxSpeed, 0};
            ai.Reset(app, 64);
            ai.Tick(app, step);
            const auto& goal = ai.Bots()[0].goal;
            CHECK(goal.task == ai::Task::Hunt);
            CHECK((goal.point.x > caster.pos.x) == ready);
        }

        // A temporary wall on the south bank should prompt an escape
        // toward land, including when a path already ran through the wall.
        reset();
        for (int x = 0; x < 32; ++x) state.map.tiles[13 * 32 + x] = TileType::Water;
        for (int x = 4; x < 8; ++x) state.ice_walls.emplace_back().cell = {x, 12};
        ai.Reset(app, 64);
        ai.Tick(app, step);
        CHECK(app.latest_remote_inputs_.at(ai::kBotIdBase).move_y < 0);

        // At full speed, steering parallel to the emerging wall won't
        // shed enough momentum to keep the wizard's feet off the ice.
        auto& approaching = state.players[0];
        const Vector2 before_approach = approaching.pos;
        approaching.pos = Vector2Subtract(cell(6, 11), {0, 10});
        approaching.vel = {0, Constants::kPlayerMaxSpeed};
        ai.Reset(app, 64);
        ai.Tick(app, step);
        CHECK(app.latest_remote_inputs_.at(ai::kBotIdBase).move_y < -.5f);
        approaching.pos = before_approach;
        approaching.vel = {};

        // Hold position through a failed escape. Once pinned the last
        // twelve mana can fund an exit, even with no visible opponent.
        state.players[1].pos = cell(30);
        auto& pinned = state.players[0];
        pinned.rune_slots[0] = RuneType::Fire;
        pinned.mana = 2 * Constants::kRuneManaCostFire;
        for (auto& wall : state.ice_walls) wall.state = IceWallState::Active;
        ai.Reset(app, 64);
        for (int i = 0; i < 180; ++i) {
            state.match.elapsed_seconds += step;
            ai.Tick(app, step);
        }
        CHECK(ai.Bots()[0].metrics.tactics.count("break_ice"));
        CHECK(ai.Bots()[0].combo.spell == "fire_bolt");

        // A wall anywhere on the only crossing can stop a delivery,
        // even before the carrier is physically stuck.
        reset();
        state.match.mode_type = MatchModeType::CastleCharge;
        auto& wizard = state.players[0];
        wizard.rune_slots[0] = RuneType::Fire;
        state.players[1].pos = cell(31);
        auto& home = state.castles.emplace_back();
        home.id = 73;
        home.team = wizard.team;
        home.cell = {29, 12};
        SetPlayerRuneChargeCount(wizard, RuneType::Catalyst, 1);
        for (int y = 0; y < 32; ++y) {
            if (y != 12) state.map.tiles[y * 32 + 11] = TileType::Water;
        }
        auto& bridge = state.ice_walls.emplace_back();
        bridge.cell = {11, 12};
        bridge.state = IceWallState::Active;
        bridge.id = 41;
        ai.Reset(app, 64);
        ai.Tick(app, step);
        CHECK(ai.Bots()[0].goal.task == ai::Task::ClearIce && ai.Bots()[0].goal.target == bridge.id);
        CHECK(ai.Bots()[0].goal.point.x < cell(11).x);
        CHECK(ai.Bots()[0].metrics.tactics.count("route_ice"));
        bridge.state = IceWallState::Dying;
        state.match.elapsed_seconds += .4f;
        ai.Tick(app, step);
        CHECK(ai.Bots()[0].goal.task == ai::Task::Deliver);

        // A spare bolt can free a teammate pinned against a bank. Never
        // spend it on a wall just because a teammate is passing through.
        for (bool moving : {false, true}) {
            reset();
            auto& caster = state.players[0];
            caster.rune_slots[0] = RuneType::Fire;
            auto& ally = state.players[1];
            ally.team = caster.team;
            ally.pos = Vector2Subtract(cell(12), {0, Constants::kPlayerHitboxOffsetY});
            if (moving) ally.vel = {80, 0};
            auto& wall = state.ice_walls.emplace_back();
            wall.cell = {12, 12};
            wall.state = IceWallState::Active;
            wall.state_time = 2;
            ai.Reset(app, 64);
            ai.Tick(app, step);
            CHECK(ai.Bots()[0].metrics.tactics.count("ally_ice") == (moving ? 0u : 1u));
        }

        // The prioritised enemy is surrounded by triple-cost terrain.
        // Our remaining mana can buy a shot at a different visible rival.
        for (bool hidden : {false, true}) {
            reset();
            state.players[0].rune_slots[0] = RuneType::Fire;
            state.players[0].mana = 16;
            for (int y = 7; y <= 17; ++y)
                for (int x = 7; x <= 17; ++x)
                    state.influence_zones.push_back({1, Constants::kTeamBlue, {x, y}});
            auto& other = state.players.emplace_back();
            other.id = 1;
            other.team = Constants::kTeamBlue;
            other.pos = cell(6, 21);
            if (hidden) state.map.tall_grass.Mark(32, 32, 6, 21, GrassSpecies::Broadleaf);
            state.UpdatePlayerVisibility();
            ai.Reset(app, 64);
            ai.Tick(app, step);
            CHECK(ai.Bots()[0].goal.task == ai::Task::Hunt && ai.Bots()[0].focus == 0);
            CHECK(ai.Bots()[0].metrics.tactics.count("alternate") == (hidden ? 0u : 1u));
        }
    }

    static void CheckBotHealing() {
        GameApp app(false, true);
        app.InitializeHeadlessAssets();
        app.bot_profiles_ = ai::LoadProfiles("assets/bot_profiles.json");
        app.bot_slots_ = {{Constants::kTeamRed, ai::ProfileIndex(app.bot_profiles_, "guardian")}};
        auto& state = app.state_;
        constexpr float step = float(Constants::kFixedDt);
        const auto reset = [&] {
            state = {};
            state.map.width = state.map.height = 24;
            state.map.tiles.assign(24 * 24, TileType::Grass);
            state.match.match_running = true;
            state.match.zone_enabled = false;
            state.match.arena_center_world = state.map.CellCenterWorld({12, 12});
            state.players.resize(2);
            for (auto& player : state.players) {
                player.pos = state.match.arena_center_world;
                player.team = Constants::kTeamRed;
                player.hp = Constants::kMaxHp;
                player.mana = player.max_mana;
            }
            state.players[0].id = ai::kBotIdBase;
            state.players[0].rune_slots = {RuneType::Water, RuneType::Earth, RuneType::Catalyst, RuneType::None};
            state.players[1].id = 0;
            state.players[1].pos = state.map.CellCenterWorld({16, 12});
            app.bot_director_.Reset(app, 42);
        };
        const auto run = [&](int ticks) {
            for (int i = 0; i < ticks; ++i) app.SimulateHostGameplay(step);
        };
        reset();
        run(60);
        CHECK(state.runes.empty() && state.healing_fields.empty());
        state.players[1].hp = 45;
        run(100);
        CHECK(state.healing_fields.size() == 1);
        CHECK(state.healing_fields[0].recipients == std::vector<int>{0});
        CHECK(app.bot_director_.Bots()[0].metrics.spells.at("healing_field") == 1);

        reset();
        state.players[0].hp = 60;
        run(1);
        CHECK(state.runes.size() == 1 && state.runes[0].rune_type == RuneType::Water);
        run(95);
        CHECK(state.healing_fields.size() == 1 && state.players[0].hp > 60);
        CHECK(app.bot_director_.Bots()[0].metrics.field_buffs == 1);
        CHECK(app.bot_director_.Bots()[0].metrics.field_hp == state.players[0].hp - 60);
        CHECK(app.bot_director_.Bots()[0].metrics.allied_field_hp == 0);

        // A pre-existing Water anchor removes both the setup delay and Water cost.
        for (int dx : {-1, 1}) for (int dy : {-1, 1}) {
            reset();
            auto& bot = state.players[0];
            bot.hp = 60;
            bot.rune_slots[0] = RuneType::None;
            bot.mana = 12;
            state.runes.push_back({state.next_entity_id++, 0, bot.team, {12 + dx, 12 + dy},
                                   RuneType::Water, state.next_rune_placement_order++, true});
            run(1);
            CHECK(state.runes.size() == 2 && state.runes[1].rune_type == RuneType::Earth);
            run(20);
            CHECK(state.healing_fields.size() == 1 && state.healing_fields[0].Contains(bot.pos, state.map.cell_size));
        }
        reset();
        state.players[0].hp = 50;
        state.players[0].mana = GetRuneManaCost(RuneType::Water) + GetRuneManaCost(RuneType::Earth) - 1;
        run(1);
        CHECK(state.runes.empty());

        // With identical health and enough mana, the cost of replacing that mana
        // changes whether a modest heal is worthwhile.
        for (const float regen : {0.5f, 2.0f}) {
            reset();
            state.players[0].mana_regen_per_second = regen;
            state.players[0].hp = Constants::kMaxHp - 14;
            run(1);
            CHECK(state.runes.size() == (regen > 1 ? 1u : 0u));
        }

        // Re-evaluate the patient after Water. Don't spend Earth if healing is no longer needed.
        reset();
        state.players[1].hp = 40;
        run(1);
        CHECK(state.runes.size() == 1 && state.runes.front().rune_type == RuneType::Water);
        state.players[1].hp = Constants::kMaxHp;
        run(70);
        CHECK(state.healing_fields.empty() && state.runes.size() == 1);

        reset();
        state.players[0].hp = 80;
        app.AddRegenerationStatus(state.players[0], 6, 6);
        run(20);
        CHECK(state.runes.empty());

        reset();
        state.players[0].hp = 50;
        state.players[0].mana = 0;
        SpellRuntimeMatch cast;
        cast.spell_name = "healing_field";
        cast.caster_team = Constants::kTeamRed;
        cast.caster_player_id = 0;
        cast.matched_cells = {{15, 11}, {16, 12}};
        CHECK(app.CastHealingField(cast));
        run(1);
        CHECK(app.bot_director_.Bots()[0].goal.task == ai::Task::Heal);
        run(100);
        CHECK(app.bot_director_.Bots()[0].metrics.allied_field_buffs == 1);
        CHECK(app.bot_director_.Bots()[0].metrics.allied_field_hp == state.players[0].hp - 50);
        CHECK(state.players[0].hp > 50);
        CHECK(app.bot_director_.Bots()[0].goal.task != ai::Task::Heal);
        CHECK(state.runes.empty());

        reset();
        state.players[0].hp = 50;
        state.players[0].mana = 0;
        cast.caster_team = Constants::kTeamBlue;
        CHECK(app.CastHealingField(cast));
        cast.caster_team = Constants::kTeamRed;
        CHECK(app.CastHealingField(cast));
        state.match.elapsed_seconds = HealingField::kDuration - 0.1f;
        cast.caster_team = Constants::kTeamBlue;
        CHECK(app.CastHealingField(cast));
        run(1);
        CHECK(app.bot_director_.Bots()[0].goal.task != ai::Task::Heal);
    }

    static void CheckSprayLaneCoverage() {
        GameApp app(false, true);
        app.InitializeHeadlessAssets();
        auto& state = app.state_;
        state.map.width = state.map.height = 10;
        state.map.tiles.assign(100, TileType::Grass);
        MapObjectInstance earth;
        earth.cell = {4, 4};
        earth.owner_player_id = 1;
        earth.owner_team = 1;
        const Vector2 origin = state.map.CellCenterWorld(earth.cell);
        for (auto dir : {GridCoord{1, 0}, GridCoord{-1, 0}, GridCoord{0, 1}, GridCoord{0, -1}}) {
            for (float distance : {18.0f, 64.0f}) {
                for (float offset : {-16.0f, 16.0f, 32.0f}) {
                    state.projectiles.clear();
                    app.EmitEarthShot(earth, {dir.x * Constants::kProjectileSpeed, dir.y * Constants::kProjectileSpeed});
                    Player target;
                    target.id = 2;
                    target.team = 2;
                    target.pos = {origin.x + dir.x * distance - dir.y * offset,
                                  origin.y + dir.y * distance + dir.x * offset - Constants::kPlayerHitboxOffsetY};
                    state.players = {target};
                    for (int i = 0; i < 12; ++i) app.UpdateProjectiles(float(Constants::kFixedDt));
                    const int damage = offset == 32.0f ? 0 : Constants::kHotEarthShotDamage;
                    CHECK(state.players.front().hp == target.hp - damage);
                }
            }
        }
    }

    static void CheckSprayAnimations() {
        GameApp app(false, true);
        app.InitializeHeadlessAssets();
        auto& state = app.state_;
        state.map.width = state.map.height = 10;
        state.map.tiles.assign(100, TileType::Grass);
        SpellRuntimeMatch match;
        match.caster_player_id = 7;
        match.caster_team = Constants::kTeamRed;
        match.cast_origin = {4, 4};
        match.matched_cells = {{4, 4}, {5, 4}};
        CHECK(app.CastHotEarthSpray(match));
        CHECK(state.map_objects.size() == 1 && state.projectiles.size() == 1);
        CHECK(state.map_objects.front().owner_team == match.caster_team);
        const auto shot = state.projectiles.front();
        CHECK(shot.animation_key == "hotEarth_projectile" && shot.damage == 8);
        CHECK(shot.owner_player_id == match.caster_player_id && shot.owner_team == match.caster_team);
        CHECK(shot.vel.x == Constants::kProjectileSpeed && shot.vel.y == 0);
        CheckSpraySnapshot(state.map_objects.front(), shot);
        int frames = 0;
        float fps = 0;
        CHECK(app.sprite_metadata_.GetAnimationStats(shot.animation_key, "default", frames, fps) && frames == 1);
        CHECK(app.sprite_metadata_.GetAnimationStats("healing_field_pillar_team_color", "default", frames, fps));
        CHECK(frames / fps == HealingField::kPillarCycle);
        const auto animation = [&](size_t index) {
            const auto& object = state.map_objects.at(index);
            return app.ResolveMapObjectAnimation(object, *app.FindObjectPrototype(object.prototype_id),
                                                 app.sprite_metadata_, nullptr);
        };
        CHECK(animation(0) == "earth_emitter");
        app.UpdateHotEarthSprays(0.125f);
        CHECK(state.projectiles.size() == 1);
        app.UpdateHotEarthSprays(0.125f);
        CHECK(state.projectiles.size() == 2);
        CHECK(state.map_objects.front().state_time == 0.25f);
        CHECK(!app.IsTileRunePlaceable(match.cast_origin));
        CHECK(app.IsTileRunePlaceable({5, 4}));
        app.UpdateHotEarthSprays(9.75f);
        CHECK(state.projectiles.size() == 40 && state.hot_earth_sprays.empty());
        CHECK(app.IsTileRunePlaceable(match.cast_origin));
        CHECK(animation(0) == "earth_emitter_death");
        app.UpdateMapObjects(0.51f);
        CHECK(state.map_objects.empty());

        // Check the actual recipe, consumption and shared lifetime for a two-way cast.
        state.projectiles.clear();
        state.runes = {{1, 7, match.caster_team, {4, 3}, RuneType::Fire, 1, true},
                       {2, 7, match.caster_team, {5, 4}, RuneType::Fire, 2, true},
                       {3, 7, match.caster_team, {4, 4}, RuneType::Earth, 3, true}};
        app.event_queue_.Push(RunePlacedEvent{7, match.caster_team, {4, 4}, RuneType::Earth, 3});
        app.HandleEventsHost();
        CHECK(state.runes.empty() && state.map_objects.size() == 1 && state.hot_earth_sprays.size() == 1);
        CHECK(app.IsTileRunePlaceable({4, 3}) && app.IsTileRunePlaceable({5, 4}));
        CHECK(state.projectiles.size() == 2);
        CHECK(state.projectiles[0].vel.x + state.projectiles[1].vel.x == Constants::kProjectileSpeed);
        CHECK(state.projectiles[0].vel.y + state.projectiles[1].vel.y == -Constants::kProjectileSpeed);
        for (int i = 0; i < 10 * Constants::kTicksPerSecond; ++i) app.UpdateHotEarthSprays(Constants::kFixedDt);
        CHECK(state.projectiles.size() == 80 && state.hot_earth_sprays.empty());
        CHECK(state.map_objects.size() == 1 && animation(0) == "earth_emitter_death");
    }

    static void CheckSpraySnapshot(const MapObjectInstance& earth, const Projectile& shot) {
        GameApp client(false, true);
        client.InitializeHeadlessAssets();
        client.headless_ = false;  // Enable particle creation without opening a window.
        auto& state = client.state_;
        state.map.width = state.map.height = 10;
        state.map.tiles.assign(100, TileType::Grass);
        ServerSnapshotMessage snapshot;
        snapshot.match_running = true;
        snapshot.map_objects.push_back(SnapshotTranslation::BuildMapObjectSnapshot(earth));
        snapshot.projectiles.push_back(SnapshotTranslation::BuildProjectileSnapshot(shot));
        snapshot.projectiles.front().pos_x += 14;  // Two ticks after the shot was fired.
        const auto packet = binary::EncodeSnapshotPacket(snapshot);
        binary::DecodedPacketHeader header;
        CHECK(binary::DecodePacketHeader(packet.data(), packet.size(), header));
        const auto decoded = binary::DecodeSnapshotPayload(header.payload, header.payload_size);
        CHECK(decoded);
        client.ApplySnapshotToClientState(*decoded);
        CHECK(state.map_objects.at(0).owner_team == earth.owner_team);
        CHECK(state.projectiles.at(0).animation_key == shot.animation_key && state.projectiles.at(0).damage == 8);
        CHECK(state.particles.size() == 1 && state.particles[0].animation_key == "earth_projectile_born_overlay");
        CHECK(state.particles[0].pos.x == shot.pos.x && state.particles[0].pos.y == shot.pos.y);
        client.ApplySnapshotToClientState(*decoded);
        CHECK(state.particles.size() == 1);
        // Already traveling shots on joining must not create another muzzle flash.
        auto distant = snapshot.projectiles.front();
        ++distant.id;
        distant.pos_x += Constants::kProjectileSpeed * Constants::kSprayShotInterval;
        snapshot.projectiles.push_back(distant);
        client.ApplySnapshotToClientState(snapshot);
        CHECK(state.particles.size() == 1);
        snapshot.projectiles.pop_back();
        client.ApplySnapshotToClientState(snapshot);
        CHECK(state.particles.size() == 2 && state.particles.back().pos.x == distant.pos_x);
    }

    static void CheckMapVaseDrops() {
        GameApp app(false, true);
        app.InitializeHeadlessAssets();
        app.bot_profiles_ = ai::LoadProfiles("assets/bot_profiles.json");
        app.bot_slots_ = {{Constants::kTeamRed, 0}, {Constants::kTeamBlue, 1}};
        auto& map = app.state_.map;
        map.width = 20;
        map.height = 12;
        map.tiles.assign(map.width * map.height, TileType::Grass);
        map.spawn_points = {{2, 6}, {17, 6}};
        map.object_seeds = {{"vase_5", {8, 6}}, {"vase_6", {11, 6}}};
        map.loot_overrides["vase_5"] = {"vase_5", {{1, 1}}, {{1, {{"health_small", 2, 2}}}}};
        map.loot_overrides["vase_6"] = {"vase_6", {{0, 1}}, {}};
        CHECK(app.BeginHostSimulation(42));
        int broken = 0;
        for (const auto& object : app.state_.map_objects) {
            if (object.prototype_id != "vase_5" && object.prototype_id != "vase_6") continue;
            const size_t before = app.pending_object_spawns_.size();
            CHECK(app.ApplyObjectDamage(object.id, 1000, app.state_.players.front().id, "melee"));
            const size_t drops = app.pending_object_spawns_.size() - before;
            CHECK(drops == (object.prototype_id == "vase_5" ? 2 : 0));
            ++broken;
        }
        CHECK(broken == 2);
        for (const auto& item : app.pending_object_spawns_) CHECK(item.prototype_id == "health_small");
    }

    static void Run() {
        CheckFireBoltTrailSpeed();
        CheckCastleZonesAndRespawns();
        CheckWeaponDrops();
        CheckWeaponSwitching();
        CheckMagicWave();
        CheckStaff();
        CheckKnockbackPrediction();
        CheckMapVaseDrops();
        CheckArcaneRune();
        CheckFireExplosion();
        CheckArcanePuff();
        CheckHealingField();
        CheckBotTactics();
        CheckBotHealing();
        CheckSprayLaneCoverage();
        CheckSprayAnimations();
        GameApp app(false, true);
        app.InitializeHeadlessAssets();
        app.bot_profiles_ = ai::LoadProfiles("assets/bot_profiles.json");
        app.lobby_mode_type_ = MatchModeType::CastleCharge;
        MapData map;
        CHECK(app.map_loader_.Load("tests/fixtures/classic.png", &app.objects_database_, map));
        auto& state = app.state_;
        const auto reset = [&](int profile) {
            state = GameState{};
            state.map = map;
            app.bot_slots_ = {{Constants::kTeamRed, profile}};
            CHECK(app.BeginHostSimulation(42));
            app.SimulateHostGameplay(float(Constants::kFixedDt)); // Equip the profile's starting rune at home.
        };
        constexpr float step = float(Constants::kFixedDt);
        for (const char* drop : {"sword_item", "hammer_item", "staff_item", "tide_hook_item"}) {
            for (int i = 0; i < int(app.bot_profiles_.size()); ++i) {
                reset(i);
                auto& bot = state.players.front();
                bot.pos = map.CellCenterWorld({12, 15});
                const int id = app.SpawnObjectInstanceAtCell(drop, {15, 15});
                CHECK(id > 0 && !app.CanPlayerPickUpObject(bot, *app.FindMapObjectById(id)));
                for (int t = 0; t < 20; ++t) app.SimulateHostGameplay(step);
                CHECK(app.bot_director_.Bots().front().goal.target == id);
                CHECK(bot.weapon_slots[0].empty());
                for (int t = 0; t < 240 && bot.weapon_slots[0].empty(); ++t) app.SimulateHostGameplay(step);
                CHECK(bot.weapon_slots[0] == drop);
            }
        }

        reset(ai::ProfileIndex(app.bot_profiles_, "berserker"));
        state.players.resize(4);
        state.match.elapsed_seconds = 2.0f; // Reassign roles now that the human runner is present.
        auto& guard = state.players[0];
        guard.pos = map.CellCenterWorld({6, 15});
        guard.weapon_slots[0] = "sword_item";
        auto& runner = state.players[1];
        runner.id = 0;
        runner.team = guard.team;
        runner.pos = map.CellCenterWorld({58, 15});
        SetPlayerRuneChargeCount(runner, RuneType::Catalyst, 1);
        auto& bait = state.players[2];
        bait.id = 1;
        bait.team = Constants::kTeamBlue;
        bait.hp = 1;
        bait.pos = map.CellCenterWorld({5, 15});
        auto& thief = state.players[3];
        thief.id = 2;
        thief.team = bait.team;
        thief.pos = map.CellCenterWorld({7, 27});
        const auto decide = [&]() -> const ai::Brain& {
            state.match.elapsed_seconds += 0.3f;
            app.bot_director_.Tick(app, step);
            return app.bot_director_.Bots().front();
        };
        const auto& bot = decide();
        CHECK(bot.role == ai::Role::Guard && bot.goal.task == ai::Task::Raid);
        CHECK(app.WorldToCell(bot.goal.point) == app.WorldToCell(thief.pos));
        SetPlayerRuneChargeCount(thief, RuneType::Catalyst, 1);
        decide();
        CHECK(bot.focus == thief.id && bot.goal.task == ai::Task::Hunt && bot.goal.target == thief.id);
        SetPlayerRuneChargeCount(thief, RuneType::Catalyst, 0);
        thief.pos = bait.pos;
        CHECK(decide().goal.task != ai::Task::Hunt);
        state.match.mode_type = MatchModeType::MostKillsTimed;
        CHECK(decide().goal.task == ai::Task::Hunt);
    }
};

int main() {
    try {
        TestTree();
        BotScenarioTests::Run();
        TestMatchStart();
        TestMenuLogo();
        TestPostMatch();
        TestCastlePanels();
        TestRosterLoadout();
        TestCombatStats();
        TestMinimap();
        TestWaterSampleTime();
        TestShallowWaterTile();
        TestRuneParts();
        TestSpriteTeleport();
        TestFireWavePackets();
        TestArcaneShine();
        TestSpellTeamColors();
        TestHealthDamageBar();
        TestFireBoltTrail();
        TestMatchRules();
        TestChargePickup();
        TestPathfinding();
        TestRosterAndPackets();
        TestCountdownSnapshots();
        TestHostControl();
    } catch (const std::exception& e) {
        std::cerr << "Bot rule test failed (" << e.what() << ")\n";
        return 1;
    }
}
