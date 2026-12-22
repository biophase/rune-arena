#include <algorithm>
#include <deque>
#include <iostream>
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
    CHECK(row.icons[0].cooldown == 0 && row.icons[1].cooldown == .5f);
    CHECK(row.icons[3].charges == 2 && row.icons[4].charges == 3);
    CHECK(row.icons[4].cooldown == .25f && row.icons[5].cooldown == .5f && row.icons[6].cooldown == .5f);
    const auto hook = sprites.GetFrameByIndex("grappling_hook_item", "default", 0);
    CHECK(row.icons[6].source.x == hook.x && row.icons[6].source.y == hook.y);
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
    bool StartHost(int) override { host = true; return true; }
    bool StartClient() override { host = false; return true; }
    bool ConnectToHost(const std::string&, int) override { return false; }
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
        CHECK(app.map_loader_.Load("assets/maps/classic.png", &app.objects_database_, map));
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
        state.players.resize(3);
        for (int i = 0; i < 3; ++i) {
            auto& player = state.players[i];
            player.id = i;
            player.max_mana = 60.0f + i;
            player.mana = 2.0f;
            player.pos = state.map.CellCenterWorld({2 + i, 3});
            const std::string weapon = i == 0 ? "sword_item" : i == 1 ? "hammer_item" : "";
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
        CHECK(caster.melee_cooldown_remaining == 1.5f);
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
        MapObjectInstance earth, fire;
        earth.cell = {4, 4};
        earth.owner_player_id = 1;
        earth.owner_team = 1;
        const Vector2 origin = state.map.CellCenterWorld(earth.cell);
        for (auto dir : {GridCoord{1, 0}, GridCoord{-1, 0}, GridCoord{0, 1}, GridCoord{0, -1}}) {
            fire.cell = {4 + dir.x, 4 + dir.y};
            for (float distance : {18.0f, 64.0f}) {
                for (float offset : {-16.0f, 16.0f, 32.0f}) {
                    state.projectiles.clear();
                    app.EmitEarthShot(earth, fire);
                    Player target;
                    target.id = 2;
                    target.team = 2;
                    target.pos = {origin.x + dir.x * distance - dir.y * offset,
                                  origin.y + dir.y * distance + dir.x * offset - Constants::kPlayerHitboxOffsetY};
                    state.players = {target};
                    for (int i = 0; i < 12; ++i) app.UpdateProjectiles(float(Constants::kFixedDt));
                    const int damage = offset == 32.0f ? 0 : (distance < 32.0f ? 3 : 8);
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
        match.cast_origin = {4, 4};
        match.matched_cells = {{4, 4}, {5, 4}};
        CHECK(app.CastHotEarthSpray(match));
        const auto animation = [&](size_t index) {
            const auto& object = state.map_objects.at(index);
            return app.ResolveMapObjectAnimation(object, *app.FindObjectPrototype(object.prototype_id),
                                                 app.sprite_metadata_, nullptr);
        };
        CHECK(animation(0) == "earth_emitter" && animation(1) == "fire_emitter_born");
        app.UpdateMapObjects(0.5f);
        CHECK(animation(1) == "fire_emitter_idle");
        CHECK(!app.IsTileRunePlaceable(match.cast_origin));
        app.UpdateHotEarthSprays(10.0f);
        CHECK(state.projectiles.size() == 40 && state.hot_earth_sprays.empty());
        CHECK(app.IsTileRunePlaceable(match.cast_origin));
        CHECK(animation(0) == "earth_emitter_death" && animation(1) == "fire_emitter_death");
        app.UpdateMapObjects(0.51f);
        CHECK(state.map_objects.size() == 1 && animation(0) == "fire_emitter_death");
        app.UpdateMapObjects(0.1f);
        CHECK(state.map_objects.empty());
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
        CheckKnockbackPrediction();
        CheckMapVaseDrops();
        CheckHealingField();
        CheckBotHealing();
        CheckSprayLaneCoverage();
        CheckSprayAnimations();
        GameApp app(false, true);
        app.InitializeHeadlessAssets();
        app.bot_profiles_ = ai::LoadProfiles("assets/bot_profiles.json");
        app.lobby_mode_type_ = MatchModeType::CastleCharge;
        MapData map;
        CHECK(app.map_loader_.Load("assets/maps/classic.png", &app.objects_database_, map));
        auto& state = app.state_;
        const auto reset = [&](int profile) {
            state = GameState{};
            state.map = map;
            app.bot_slots_ = {{Constants::kTeamRed, profile}};
            CHECK(app.BeginHostSimulation(42));
            app.SimulateHostGameplay(float(Constants::kFixedDt)); // Equip the profile's starting rune at home.
        };
        constexpr float step = float(Constants::kFixedDt);
        for (const char* drop : {"sword_item", "hammer_item"}) {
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
        TestCastlePanels();
        TestRosterLoadout();
        TestCombatStats();
        TestMinimap();
        TestWaterSampleTime();
        TestShallowWaterTile();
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
