#include "net/binary_protocol.h"
#include "net/enet_transport.h"
#include "net/network_manager.h"
#include "net/valve_transport.h"
#include "net/preview_discovery.h"
#include "assets/map_loader.h"

#include <algorithm>
#include <chrono>
#include <deque>
#include <filesystem>
#include <set>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <thread>

#define CHECK(condition) do { if (!(condition)) throw std::runtime_error( \
    "line " + std::to_string(__LINE__) + " failed " #condition); } while (false)

namespace {
using Reliability = NetworkPacketReliability;

class Wire final : public INetworkTransport {
  public:
    std::deque<NetworkEvent> events;
    std::deque<std::pair<std::vector<uint8_t>, Reliability>> sent;
    bool running = false, host = false;
    uint32_t now = 123;
    std::string error;
    bool StartHost(const NetworkEndpoint&) override { return running = host = true; }
    bool StartClient() override { host = false; return running = true; }
    bool ConnectToHost(const NetworkEndpoint&) override { return true; }
    void Disconnect(NetworkPeerId) override {}
    void Stop() override { running = false; }
    bool PollEvent(NetworkEvent* event) override {
        if (events.empty() || !running) return false;
        *event = std::move(events.front());
        events.pop_front();
        return true;
    }
    bool SendPacket(NetworkPeerId, const std::vector<uint8_t>& bytes, Reliability kind, uint8_t) override {
        sent.emplace_back(bytes, kind);
        return true;
    }
    bool BroadcastPacket(const std::vector<uint8_t>&, Reliability, uint8_t) override { return false; }
    bool IsHost() const override { return host; }
    bool IsRunning() const override { return running; }
    uint32_t GetTimeMilliseconds() const override { return now; }
    const std::string& GetLastError() const override { return error; }
    void Receive(std::vector<uint8_t> bytes) {
        NetworkEvent event;
        event.type = NetworkEventType::Received;
        event.peer_id = 1;
        event.payload = std::move(bytes);
        events.push_back(std::move(event));
    }
};

ServerSnapshotMessage State(int id, bool finished = false) {
    ServerSnapshotMessage state;
    state.snapshot_id = state.server_tick = id;
    state.match_running = !finished;
    state.match_finished = finished;
    state.simulation_time_seconds = id * .025f;
    state.red_team_kills = id;
    for (int i = 0; i < 8; ++i) {
        PlayerSnapshot player;
        player.id = i;
        player.team = i % 2;
        player.alive = true;
        player.pos_x = 122.3f + i;
        player.pos_y = 456.f + id * 1.6f;
        player.last_processed_move_seq = id;
        player.rune_slots = {0, 1, 2, 3};
        player.item_slots = {"potion", "", "", ""};
        player.last_swing = {state.simulation_time_seconds - .01f, -1, 0,
                             MasteryAction::SwordDash, "sword_item"};
        state.players.push_back(std::move(player));
    }
    for (int i = 0; i < 500; ++i) {
        auto& object = state.map_objects.emplace_back();
        object.id = i;
        object.prototype_id = "tree";
        object.cell_x = i % 50;
        object.cell_y = i / 50;
    }
    return state;
}

void Protocol() {
    auto state = State(50);
    state.players[0].opponent_opacity = 0;
    for (int team : {0, 1}) {
        auto bytes = binary::EncodeSnapshotPacket(state, team);
        binary::DecodedPacketHeader header;
        CHECK(binary::DecodePacketHeader(bytes.data(), bytes.size(), header) && header.version_ok);
        CHECK(!binary::DecodePacketHeader(bytes.data(), bytes.size() - 1, header));
        auto decoded = binary::DecodeSnapshotPayload(header.payload, header.payload_size);
        CHECK(decoded && decoded->players.size() == 8 && decoded->map_objects.size() == 500);
        CHECK(decoded->map_objects.back().cell_x == 49);
        CHECK((decoded->players[0].pos_x == state.players[0].pos_x) == (team == 0));
        CHECK((decoded->players[0].last_swing.weapon == "sword_item") == (team == 0));
        CHECK(decoded->players[1].last_swing.mastery == MasteryAction::SwordDash);
        CHECK(!binary::DecodeSnapshotPayload(header.payload, header.payload_size / 2));
        const uint8_t too_large[] = {255,255,255,255,1};
        CHECK(!binary::DecodeSnapshotPayload(too_large, sizeof(too_large)));
    }

    auto wire = std::make_unique<Wire>();
    auto* loop = wire.get();
    NetworkManager client(std::move(wire));
    CHECK(client.StartClient() && client.ConnectToHost("127.0.0.1", 1));
    loop->events.push_back({NetworkEventType::Connected, 1});
    loop->Receive(binary::EncodeJoinAckPacket(1));
    loop->Receive(binary::EncodeLobbyStatePacket({}));
    loop->Receive(binary::EncodeMatchStartPacket({true, 32, "map"}));
    auto snapshot = [&](int id, int match, int base = 0, bool finished = false) {
        auto s = State(id, finished);
        s.match_id = match;
        s.is_delta = base != 0;
        s.base_snapshot_id = base;
        loop->Receive(binary::EncodeSnapshotPacket(s));
        client.Poll();
        return client.ConsumeLatestSnapshot();
    };
    CHECK(snapshot(1, 32));
    CHECK(snapshot(4, 32, 1));
    CHECK(!snapshot(3, 32) && !snapshot(4, 32, 1) && !snapshot(50, 31));
    CHECK(!snapshot(6, 32, 2));
    CHECK(client.GetTelemetry().dropped_delta_missing_base_total == 1);
    CHECK(snapshot(7, 32, 4));
    CHECK(snapshot(8, 32, 0, true)->match_finished);
    CHECK(!snapshot(9, 32) && !snapshot(6, 32));
    loop->Receive(binary::EncodeMatchStartPacket({true, 33, "map"}));
    CHECK(snapshot(1, 33));
    CHECK(!snapshot(25, 32, 0, true));
    CHECK(client.GetTelemetry().stale_snapshots_total == 6);
    loop->now += Constants::kNetworkSilenceTimeoutMs - 1;
    client.Poll();
    CHECK(client.IsConnected() && client.SnapshotAgeMs() == Constants::kNetworkSilenceTimeoutMs - 1);
    CHECK(snapshot(2, 33) && !client.SnapshotAgeMs());
    loop->now += Constants::kNetworkSilenceTimeoutMs;
    client.Poll();
    CHECK(!client.IsConnected() && client.GetLastDebugMessage() == "The host stopped sending match data.");

    CHECK(client.StartClient() && client.ConnectToHost("127.0.0.1", 1));
    loop->now += Constants::kNetworkJoinTimeoutMs;
    client.Poll();
    CHECK(client.GetClientConnectionState() == ClientConnectionState::Disconnected);
    CHECK(!loop->running);
    CHECK(client.StartClient() && client.ConnectToHost("127.0.0.1", 1));
    loop->events.push_back({NetworkEventType::Connected, 1});
    auto old = binary::EncodeJoinAckPacket(1);
    --old[4];
    loop->Receive(old);
    client.Poll();
    CHECK(!client.HasReceivedJoinAck() && !client.IsConnected());
    CHECK(client.GetLastDebugMessage().find("versions") != std::string::npos);
}

void Directory() {
    namespace fs = std::filesystem;
    CHECK(ParseLanAddress("127.0.0.1")->port == Constants::kDefaultPort);
    CHECK(ParseLanAddress("192.168.01.42:1234")->address == "192.168.1.42");
    CHECK(ParseLanAddress("10.0.0.1:1234")->port == 1234);
    for (auto bad : {"", ".1.1.1", "localhost", "1.2.3", "1000.20.1.1", "1.1.1.256", "0.0.0.0:0",
                     "1.2.3.4:-1", "1.1.1.1:65536", "127.0.0.1:any"}) CHECK(!ParseLanAddress(bad));
    const auto path = fs::temp_directory_path() /
        ("ogan-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    PreviewDiscovery host(path), guest(path);
    DiscoveredHost room;
    room.endpoint = NetworkEndpoint::Loopback(28789, 458321);
    room.name = "Fern";
    room.map = "Twinlane";
    room.mode = MatchModeType::CastleCharge;
    room.access = RoomAccess::Invite;
    CHECK(guest.StartClientListener() && host.StartHostBroadcaster(room));
    guest.Refresh();
    CHECK(guest.GetHosts().empty());
    CHECK(!guest.ResolveInvite("../123") && !guest.ResolveInvite("111111"));
    auto invite = guest.ResolveInvite("458321");
    CHECK(invite && invite->CanJoin() && invite->endpoint.address == "127.0.0.1" &&
          invite->endpoint.port == 28789 && invite->name == "Fern");
    room.access = RoomAccess::Friends;
    host.Publish(room);
    guest.Refresh();
    CHECK(guest.GetHosts().size() == 1 && guest.GetHosts()[0].CanJoin());
    room.bots = 7;
    host.Publish(room);
    guest.Refresh();
    CHECK(!guest.GetHosts()[0].CanJoin());
    room.bots = 0;
    room.in_match = true;
    host.Publish(room);
    guest.Refresh();
    CHECK(!guest.GetHosts()[0].CanJoin());
    auto data = nlohmann::json::parse(EncodeListing(room));
    data["build"] = "different";
    auto old = DecodeListing(data.dump(), NetworkRoute::Loopback);
    CHECK(old && !old->compatible);
    CHECK(!DecodeListing("broken", NetworkRoute::Lan));
    CHECK(!DecodeListing(EncodeListing(room), NetworkRoute::Lan));
    data["bots"] = 20;
    CHECK(!DecodeListing(data.dump(), NetworkRoute::Loopback));
    fs::last_write_time(path / "458321.room", fs::file_time_type::clock::now() - std::chrono::seconds(30));
    guest.Refresh();
    CHECK(guest.GetHosts().empty() && !guest.ResolveInvite("458321"));
    host.Stop();
    guest.Stop();
    CHECK(fs::is_empty(path));
    fs::remove(path);

    auto oversized = binary::EncodeMapTransferBeginPacket({1, "map", "map.png", 1, 0x7fffffffu, 0});
    binary::DecodedPacketHeader header;
    CHECK(binary::DecodePacketHeader(oversized.data(), oversized.size(), header));
    CHECK(!binary::DecodeMapTransferBeginPayload(header.payload, header.payload_size));
    CHECK(!MapLoader::IsBoundedPng({1, 2, 3}));
}

void Ordering() {
    auto wire = std::make_unique<Wire>();
    auto* loop = wire.get();
    NetworkManager host(std::move(wire));
    CHECK(host.StartHost(0));
    loop->events.push_back({NetworkEventType::Connected, 1});
    host.Poll();
    CHECK(!host.HasPeers());
    loop->Receive(binary::EncodeJoinPacket("Guest"));
    host.Poll();
    CHECK(host.HasPeers());
    host.BroadcastMatchStart({true, 7, "map"});
    loop->sent.clear();
    host.BroadcastSnapshot(State(1));
    host.BroadcastSnapshot(State(2));
    CHECK(loop->sent.size() == 1 && loop->sent.front().second == Reliability::Reliable);
    for (int seq : {3, 3, 1, 5}) {
        ClientMoveMessage move;
        move.match_id = 7;
        move.player_id = 1;
        move.seq = seq;
        move.last_received_snapshot_id = seq == 5 ? 5000 : 1;
        loop->Receive(binary::EncodeClientMovePacket(move));
    }
    for (int seq : {2, 2, 1, 4}) {
        ClientActionMessage action;
        action.match_id = 7;
        action.player_id = 1;
        action.seq = seq;
        loop->Receive(binary::EncodeClientActionPacket(action));
    }
    ChatSubmitMessage chat;
    chat.sender_player_id = 0;
    chat.text = "hello";
    loop->Receive(binary::EncodeChatSubmitPacket(chat));
    host.Poll();
    const auto moves = host.ConsumeHostMoveInputs();
    const auto actions = host.ConsumeHostActionInputs();
    CHECK(moves.size() == 2 && moves.front().seq == 3 && moves.back().seq == 5);
    CHECK(actions.size() == 2 && actions.front().seq == 2 && actions.back().seq == 4);
    CHECK(host.ConsumeHostChatSubmits().at(0).sender_player_id == 1);
    host.BroadcastSnapshot(State(3));
    CHECK(loop->sent.size() == 2 && loop->sent.back().second == Reliability::Unreliable);
    CHECK(loop->sent.back().first.size() < 1200);
    for (int i = 4; i <= 144; ++i) host.BroadcastSnapshot(State(i));
    CHECK(host.GetTelemetry().keyframe_snapshots_sent_total == 2);
    host.BroadcastSnapshot(State(145, true));
    CHECK(loop->sent.back().second == Reliability::Reliable);
    const auto packets = loop->sent.size();
    host.BroadcastSnapshot(State(146));
    CHECK(loop->sent.size() == packets);
    host.EnterLobby();
    host.BroadcastMatchStart({true, 8, "map"});
    ClientMoveMessage move;
    move.match_id = 7;
    move.player_id = 1;
    move.seq = 100;
    loop->Receive(binary::EncodeClientMovePacket(move));
    move.match_id = 8;
    move.seq = 1;
    loop->Receive(binary::EncodeClientMovePacket(move));
    host.Poll();
    CHECK(host.ConsumeHostMoveInputs().size() == 1);
    loop->Receive(binary::EncodeSessionPacket({binary::SessionCode::MapReady, 8}));
    host.Poll();
    loop->now += Constants::kNetworkSilenceTimeoutMs;
    host.Poll();
    CHECK(!host.HasPeers() && host.ConsumeDisconnectedRemotePlayers().size() == 1);
}

void FinalRecovery() {
    auto wire = std::make_unique<Wire>();
    auto* loop = wire.get();
    NetworkManager host(std::move(wire));
    CHECK(host.StartHost(0));
    loop->events.push_back({NetworkEventType::Connected, 1});
    loop->Receive(binary::EncodeJoinPacket("Guest"));
    host.Poll();
    host.BroadcastMatchStart({true, 23, "map"});
    host.BroadcastSnapshot(State(1));
    loop->Receive(binary::EncodeSessionPacket({binary::SessionCode::BaselineReceived, 23, 1}));
    host.Poll();
    auto result = State(2, true);
    result.players[0].opponent_opacity = 0;
    loop->sent.clear();
    host.BroadcastSnapshot(result);
    auto decode = [&] {
        const auto& bytes = loop->sent.back().first;
        binary::DecodedPacketHeader header;
        CHECK(binary::DecodePacketHeader(bytes.data(), bytes.size(), header));
        auto state = binary::DecodeSnapshotPayload(header.payload, header.payload_size);
        CHECK(state && state->match_finished && state->snapshot_id == 2 && state->red_team_kills == 2);
        return *state;
    };
    CHECK(loop->sent.size() == 1 && loop->sent.back().second == Reliability::Reliable);
    CHECK(decode().base_snapshot_id == 1 && host.AwaitingResults());
    loop->now += 60;
    host.Poll();
    CHECK(loop->sent.size() == 2 && loop->sent.back().second == Reliability::Unreliable);
    CHECK(loop->sent.front().first == loop->sent.back().first);

    // Losing the base after acknowledging it must still give us exactly one
    // full, reliable result, with opponents in tall grass still obscured.
    for (int i = 0; i < 2; ++i)
        loop->Receive(binary::EncodeSessionPacket({binary::SessionCode::NeedBaseline, 23, 1}));
    host.Poll();
    CHECK(loop->sent.size() == 3 && loop->sent.back().second == Reliability::Reliable);
    auto recovered = decode();
    CHECK(!recovered.is_delta && recovered.players.size() == result.players.size());
    CHECK(recovered.players[0].last_swing.start_seconds < 0 && recovered.players[1].last_swing.start_seconds > 0);
    loop->Receive(binary::EncodeSessionPacket({binary::SessionCode::ResultReceived, 23, 1}));
    host.Poll();
    CHECK(host.AwaitingResults());
    loop->Receive(binary::EncodeSessionPacket({binary::SessionCode::ResultReceived, 23, 2}));
    loop->now += 800;
    host.Poll();
    CHECK(!host.AwaitingResults() && loop->sent.size() == 3);
}

void CheckpointDeltas() {
    auto from_client = std::make_unique<Wire>(), from_host = std::make_unique<Wire>();
    Wire *up = from_client.get(), *down = from_host.get();
    NetworkManager host(std::move(from_client)), guest(std::move(from_host));
    CHECK(host.StartHost(0) && guest.StartClient() && guest.ConnectToHost("127.0.0.1", 1));
    up->events.push_back({NetworkEventType::Connected, 1});
    up->Receive(binary::EncodeJoinPacket("Guest"));
    host.Poll();
    host.BroadcastMatchStart({true, 23, "map"});
    down->events.push_back({NetworkEventType::Connected, 1});
    down->Receive(binary::EncodeJoinAckPacket(1));
    down->Receive(binary::EncodeLobbyStatePacket({}));
    down->Receive(binary::EncodeMatchStartPacket({true, 23, "map"}));
    auto state = State(1);
    state.kill_timeline = {{0.f, 0, 0}, {.01f, 1, 0}};
    state.players[0].opponent_opacity = 0;
    state.players[1].weapon_slots = {"sword_item", "grappling_hook"};
    auto& shot = state.projectiles.emplace_back();
    shot.id = 7;
    shot.vel_x = 123.f;
    shot.vel_y = -234.f;
    shot.animation_key = "projectile_fire_bolt";
    host.BroadcastSnapshot(state);
    down->Receive(up->sent.back().first);
    guest.Poll();
    CHECK(guest.ConsumeLatestSnapshot()->projectiles.size() == 1);
    up->Receive(down->sent.back().first);
    host.Poll();

    // Do not ACK any of these updates. All must reconstruct independently
    // from the original shot even after a missing intermediate packet.
    for (int i = 2; i <= 5; ++i) {
        ++state.server_tick;
        ++state.snapshot_id;
        state.simulation_time_seconds += float(Constants::kFixedDt);
        shot.pos_x += shot.vel_x * float(Constants::kFixedDt);
        shot.pos_y += shot.vel_y * float(Constants::kFixedDt);
        auto& mover = state.players[1];
        mover.pos_x += 1.3f;
        mover.vel_x = 78.f;
        mover.mana += .5f;
        mover.aim_dir_y = -.7f;
        mover.melee_cooldown_remaining = .25f;
        mover.last_processed_move_seq = i;
        state.players[0].pos_x += 1.5f;
        state.players[0].vel_x = -42.f;
        if (i == 4) {
            shot.pos_x += .01f; // Host corrected the path.
            mover.weapon_slots[0] = "staff_item";
            state.kill_timeline.push_back({state.simulation_time_seconds, 2, 0});
            state.players[0].opponent_opacity = 255;
        }
        if (i == 5) state.projectiles.clear();
        host.BroadcastSnapshot(state);
        if (i == 2) continue;
        const auto& bytes = up->sent.back().first;
        binary::DecodedPacketHeader header;
        CHECK(binary::DecodePacketHeader(bytes.data(), bytes.size(), header));
        auto delta = binary::DecodeSnapshotPayload(header.payload, header.payload_size);
        CHECK(delta && delta->base_snapshot_id == 1 && delta->projectiles.size() == (i == 4 ? 1 : 0));
        CHECK(delta->players.size() == 2 && delta->players[1].frame_only == (i == 3));
        const auto json = ServerSnapshotFromJson(ToJson(*delta));
        CHECK(json && json->players.size() == 2 && json->players[1].frame_only == (i == 3));
        CHECK(delta->kill_timeline.size() == (i == 3 ? 0 : 3));
        down->Receive(bytes);
        guest.Poll();
        auto result = guest.ConsumeLatestSnapshot();
        CHECK(result && result->projectiles.size() == state.projectiles.size());
        CHECK(result->kill_timeline.size() == state.kill_timeline.size());
        const auto& player = result->players[1];
        CHECK(!player.frame_only && player.pos_x == mover.pos_x && player.vel_x == mover.vel_x);
        CHECK(player.aim_dir_y == mover.aim_dir_y && player.mana == mover.mana && player.last_processed_move_seq == i);
        CHECK(player.melee_cooldown_remaining == .25f && player.weapon_slots == mover.weapon_slots);
        CHECK(player.rune_slots == mover.rune_slots && player.item_slots == mover.item_slots);
        CHECK(result->players[0].vel_x == (i == 3 ? 0.f : -42.f));
        if (i > 3) CHECK(result->players[0].pos_x == state.players[0].pos_x);
        if (i < 5) CHECK(result->projectiles[0].pos_x == shot.pos_x && result->projectiles[0].pos_y == shot.pos_y);
    }
}

void RoundTrip(bool valve) {
    auto make = [valve]() -> std::unique_ptr<INetworkTransport> {
        if (valve) return MakeValveTransport();
        return std::make_unique<ENetTransport>();
    };
    CHECK(!make()->StartHost(NetworkEndpoint::Steam(1, 2)));
    NetworkManager host(make());
    CHECK(host.StartHost(NetworkEndpoint::Loopback(0)));
    CHECK(host.BoundPort() > 0);
    std::vector<std::unique_ptr<NetworkManager>> guests;
    auto join = [&] {
        auto& guest = *guests.emplace_back(std::make_unique<NetworkManager>(make()));
        guest.SetLocalPlayerName("Guest" + std::to_string(guests.size()));
        CHECK(guest.StartClient() && guest.ConnectToHost(NetworkEndpoint::Loopback(host.BoundPort())));
    };
    for (int i = 0; i < 7; ++i) join();
    auto until = [&](auto condition, int line) {
        const auto start = std::chrono::steady_clock::now();
        for (;;) {
            host.Poll();
            for (auto& g : guests) g->Poll();
            if (condition()) return;
            if (std::chrono::steady_clock::now() - start > std::chrono::seconds(5))
                throw std::runtime_error("loopback timeout at line " + std::to_string(line));
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    };
    auto every = [&](auto condition) { return std::all_of(guests.begin(), guests.end(), condition); };
    until([&] { return host.GetRemotePlayers().size() == 7 &&
                      every([](auto& c) { return c->HasReceivedJoinAck(); }); }, __LINE__);
    join();
    until([&] { return guests.back()->GetClientConnectionState() == ClientConnectionState::Disconnected; }, __LINE__);
    CHECK(!guests.back()->HasReceivedJoinAck());
    CHECK(guests.back()->GetLastDebugMessage().find("full") != std::string::npos);
    guests.pop_back();

    LobbyStateMessage lobby;
    lobby.auto_fill = true;
    lobby.preview_generation = 1;
    lobby.preview_png_bytes.assign(32000, 42);
    lobby.players.push_back({0, "Host", 0});
    for (const auto& guest : host.GetRemotePlayers())
        lobby.players.push_back({guest.player_id, guest.name, guest.player_id % 2});
    size_t snapshot_deliveries = 0;
    constexpr int frames = 20;
    for (int round : {1, 2}) {
        host.BroadcastLobbyState(lobby);
        const auto packets = host.GetTelemetry().packets_sent_total;
        host.BroadcastLobbyState(lobby);
        CHECK(host.GetTelemetry().packets_sent_total == packets);
        host.BroadcastMatchStart({true, round, "map"});
        host.BroadcastMapTransferBegin({round, "map", "map.png", 24000, 1, 0});
        host.BroadcastMapTransferChunk({round, 0, std::vector<uint8_t>(24000, 64)});
        host.BroadcastMapTransferComplete({round, 0});
        host.BroadcastSnapshot(State(1));
        until([&] { return every([](auto& c) { return c->HasPendingMatch(); }); }, __LINE__);
        std::vector<int> seen(7);
        until([&] {
            for (size_t i = 0; i < guests.size(); ++i) {
                if (auto state = guests[i]->ConsumeLatestSnapshot()) {
                    CHECK(state->match_id == round && state->players.size() == 8);
                    seen[i] = state->snapshot_id;
                }
            }
            return *std::min_element(seen.begin(), seen.end()) == 1;
        }, __LINE__);
        for (auto& c : guests) {
            const auto update = c->ConsumeLobbyState();
            CHECK(update && update->players.size() == 8 && update->auto_fill);
            CHECK(update->preview_png_bytes.size() == (round == 1 ? 32000u : 0u));
            const auto start = c->ConsumeMatchStart();
            CHECK(start && start->transfer_id == round);
            CHECK(c->ConsumeMapTransferBegin()->transfer_id == round);
            CHECK(c->ConsumeMapTransferChunks().at(0).bytes.size() == 24000);
            CHECK(c->ConsumeMapTransferComplete()->transfer_id == round);
            c->NotifyMapReady();
            ClientActionMessage action;
            action.player_id = c->GetAssignedLocalPlayerId();
            action.seq = 1;
            action.primary_pressed = action.primary_held = true;
            c->SendClientAction(action);
        }
        // Reliable actions must arrive exactly once. Moves and world deltas
        // are disposable: exercise a 40 Hz stream and check convergence.
        std::set<int> moves, actions;
        int sent = 0;
        auto next = std::chrono::steady_clock::now();
        bool reported = false;
        until([&] {
            for (const auto& move : host.ConsumeHostMoveInputs()) {
                CHECK(move.held_since_seq == 1);
                moves.insert(move.player_id);
            }
            for (const auto& action : host.ConsumeHostActionInputs()) {
                CHECK(actions.insert(action.player_id).second);
            }
            for (size_t i = 0; i < guests.size(); ++i) {
                if (auto state = guests[i]->ConsumeLatestSnapshot()) {
                    CHECK(state->match_id == round && state->snapshot_id > seen[i] && !state->match_finished);
                    CHECK(state->players[1].pos_y == 456.f + state->snapshot_id * 1.6f && state->map_objects.size() == 500);
                    seen[i] = state->snapshot_id;
                    ++snapshot_deliveries;
                }
            }
            if (sent < frames && std::chrono::steady_clock::now() >= next) {
                next = std::chrono::steady_clock::now() + std::chrono::milliseconds(25);
                ++sent;
                for (auto& c : guests) {
                    ClientMoveMessage move;
                    move.player_id = c->GetAssignedLocalPlayerId();
                    move.seq = sent + 1;
                    c->SendClientMove(move);
                }
                host.BroadcastSnapshot(State(sent + 1));
            }
            if (!reported && std::chrono::steady_clock::now() >= next + std::chrono::seconds(2)) {
                std::cerr << "Received " << moves.size() << " moves, " << actions.size()
                          << " actions, ready=" << host.AllMapsReady() << ", latest per client";
                for (auto id : seen) std::cerr << " " << id;
                std::cerr << "\n";
                reported = true;
            }
            return sent == frames && std::chrono::steady_clock::now() >= next &&
                   host.AllMapsReady() && moves.size() == 7 && actions.size() == 7 &&
                   *std::min_element(seen.begin(), seen.end()) >= frames - 1;
        }, __LINE__);
        constexpr int result = frames + 2;
        host.BroadcastSnapshot(State(result, true));
        CHECK(host.AwaitingResults());
        until([&] {
            for (size_t i = 0; i < guests.size(); ++i) {
                if (auto state = guests[i]->ConsumeLatestSnapshot()) {
                    CHECK(state->match_id == round && state->snapshot_id > seen[i]);
                    if (state->match_finished) CHECK(state->red_team_kills == result);
                    else ++snapshot_deliveries;
                    seen[i] = state->snapshot_id;
                }
            }
            return *std::min_element(seen.begin(), seen.end()) == result && !host.AwaitingResults();
        }, __LINE__);
        host.EnterLobby();
    }
    CHECK(host.GetTelemetry().send_failures_total == 0);
    CHECK(host.GetTelemetry().delta_snapshots_sent_total >= 14 * (frames - 1));
    for (const auto& g : guests) CHECK(g->GetTelemetry().dropped_delta_missing_base_total == 0);
    std::cout << "Applied " << snapshot_deliveries << " / " << frames * 14 << " real-time updates\n";
    guests.pop_back();
    until([&] { return host.GetRemotePlayers().size() == 6; }, __LINE__);
    CHECK(host.ConsumeDisconnectedRemotePlayers().size() == 1);
    host.Stop();
    until([&] { return every([](auto& c) { return !c->IsConnected(); }); }, __LINE__);
    for (const auto& guest : guests) CHECK(guest->GetLastDebugMessage() == "The host closed the room.");
    std::cout << (valve ? "Valve" : "ENet") << " 8 seats, 2 rounds and disconnects passed\n";
}
} // namespace

int main(int argc, char** argv) {
    try {
        const bool valve = argc == 2 && std::string_view(argv[1]) == "--valve";
        if (!valve) {
            Protocol();
            Directory();
            Ordering();
            FinalRecovery();
            CheckpointDeltas();
        }
        CHECK(!valve || ValveSocketsAvailable());
        RoundTrip(valve);
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << "\n";
        return 1;
    }
}
