// Linux developer exercise. Each seat owns an independent GameApp and ENet
// socket. Only the test clock and physical input devices are replaced.
#include "core/game_app.h"

#include <arpa/inet.h>
#include <sys/socket.h>
#include <unistd.h>
#include <enet/enet.h>
#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <iostream>
#include <map>
#include <memory>
#include <random>
#include <stdexcept>
#include <thread>
#include <nlohmann/json.hpp>

namespace {
int64_t now_us = 30000000;
int key = -1;
bool pressing = false;
Vector2 mouse{};
constexpr int guests = 7;

void Require(bool condition, const std::string& context) {
    if (!condition) throw std::runtime_error(context);
}

struct Link {
    int rtt_ms;
    int jitter_ms;
    int loss_percent;
    bool interruption;
};
const std::map<std::string, Link> links{
    {"clean", {0, 0, 0, false}}, {"home", {60, 5, 0, false}}, {"wifi", {120, 20, 2, false}},
    {"rough", {200, 40, 5, false}}, {"outage", {100, 10, 0, true}}
};

// Optional shared host uplink with a 100 ms FIFO. Include IPv4/UDP framing
// in the service time. Host payload counters are always measured before it.
struct Uplink {
    int kbps = 0;
    int64_t ready = 0;
    int packets = 0;
    int dropped = 0;

    bool Schedule(int bytes, int64_t& departure) {
        if (!kbps) return true;
        ++packets;
        const int64_t finish = std::max(departure, ready) + ((bytes + 28) * 8000 + kbps - 1) / kbps;
        if (finish - departure > 100000) {
            ++dropped;
            return false;
        }
        departure = ready = finish;
        return true;
    }
};

// One independent queue per player. Never bind to, accept from or forward to
// anything outside the loopback interface.
class Relay {
    int fd_ = -1;
    sockaddr_in server_{}, guest_{};
    std::mt19937 rng_;
    std::multimap<int64_t, std::pair<sockaddr_in, std::string>> queue_;
    Link link_{};

  public:
    int port = 0;
    int64_t cut = 0;
    uint64_t host_bytes = 0, guest_bytes = 0;
    int packets = 0, dropped = 0;

    void Open(int host_port, Link link, unsigned seed) {
        link_ = link;
        rng_.seed(seed);
        fd_ = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        Require(fd_ >= 0, "UDP socket");
        sockaddr_in local{};
        local.sin_family = AF_INET;
        local.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        server_ = local;
        server_.sin_port = htons(host_port);
        Require(bind(fd_, reinterpret_cast<sockaddr*>(&local), sizeof(local)) == 0, "loopback bind");
        socklen_t len = sizeof(local);
        Require(getsockname(fd_, reinterpret_cast<sockaddr*>(&local), &len) == 0, "local port");
        port = ntohs(local.sin_port);
    }

    void Pump(Uplink& link) {
        for (;;) {
            sockaddr_in source{};
            socklen_t len = sizeof(source);
            char packet[65536];
            const auto n = recvfrom(fd_, packet, sizeof(packet), MSG_DONTWAIT,
                                    reinterpret_cast<sockaddr*>(&source), &len);
            if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) break;
            Require(n > 0 && source.sin_addr.s_addr == htonl(INADDR_LOOPBACK), "invalid relay input");
            const bool downstream = source.sin_port == server_.sin_port;
            if (!downstream && !guest_.sin_port) guest_ = source;
            Require(downstream || source.sin_port == guest_.sin_port, "unexpected UDP source");
            ++packets;
            (downstream ? host_bytes : guest_bytes) += n;
            int64_t departure = now_us;
            if (downstream && !link.Schedule(int(n), departure)) continue;
            if ((cut && link_.interruption && now_us >= cut && now_us < cut + 350000) ||
                int(rng_() % 100) < link_.loss_percent) {
                ++dropped;
                continue;
            }
            const int jitter = int(rng_() % (2 * link_.jitter_ms + 1)) - link_.jitter_ms;
            const auto due = departure + 1000 * (link_.rtt_ms / 2 + jitter);
            queue_.emplace(due, std::make_pair(downstream ? guest_ : server_, std::string(packet, size_t(n))));
        }
        while (!queue_.empty() && queue_.begin()->first <= now_us) {
            const auto& [dest, data] = queue_.begin()->second;
            Require(dest.sin_port && sendto(fd_, data.data(), data.size(), 0, reinterpret_cast<const sockaddr*>(&dest),
                                            sizeof(dest)) == ssize_t(data.size()), "UDP forward");
            queue_.erase(queue_.begin());
        }
    }

    ~Relay() { if (fd_ >= 0) close(fd_); }
};
}  // namespace

extern "C" bool __wrap_IsWindowFocused() { return true; }
extern "C" bool __wrap_IsKeyDown(int k) { return k == key; }
extern "C" bool __wrap_IsMouseButtonDown(int button) { return button == MOUSE_BUTTON_LEFT && pressing; }
extern "C" Vector2 __wrap_GetMousePosition() { return mouse; }
extern "C" double __wrap_GetTime() { return now_us / 1000000.; }
extern "C" enet_uint32 __wrap_enet_time_get() { return enet_uint32(now_us / 1000); }

struct NetworkLab {
    std::array<std::unique_ptr<GameApp>, guests + 1> seats;
    std::array<Relay, guests> relays;
    Uplink uplink;
    int first = 0;
    std::chrono::steady_clock::time_point epoch;
    bool realtime = false, combat = false, mastery = false;
    int charge_round = 0;
    std::array<int, guests + 1> released{};
    std::array<std::array<float, guests + 1>, guests + 1> strikes{};
    static constexpr int charge_start = 60, check_release = 270;
    bool departed = false;
    bool low_fps = false;
    int batched_ticks = 0;
    int64_t origin = 0;
    unsigned seed = 0;
    std::string profile;

    void Connect() {
        for (int i = 0; i <= guests; ++i) {
            auto& g = *(seats[i] = std::make_unique<GameApp>(true, true));
            g.InitializeHeadlessAssets();
            g.headless_ = false;
            g.camera_.zoom = 1.6f;
            g.settings_.player_name = "Seat " + std::to_string(i + 1);
            g.network_manager_.SetLocalPlayerName(g.settings_.player_name);
            g.main_menu_.mode = PlayMode::Preview;
            g.rng_.seed(seed + i);
            if (i == 0) {
                Require(g.network_manager_.StartHost(NetworkEndpoint::Loopback(0, 135790)), "host socket");
                g.app_screen_ = AppScreen::Lobby;
                g.lobby_zone_enabled_ = false;
                g.lobby_mode_type_ = MatchModeType::MostKillsTimed;
                g.bot_profiles_ = ai::LoadProfiles("assets/bot_profiles.json");
            } else {
                const auto type = profile == "mixed" ?
                    std::array{"home", "wifi", "home", "rough", "clean", "outage", "wifi"}[i - 1] : profile;
                auto& relay = relays[i - 1];
                relay.Open(seats[0]->network_manager_.BoundPort(), links.at(type), seed + i * 8191);
                Require(g.network_manager_.StartClient() &&
                        g.network_manager_.ConnectToHost(NetworkEndpoint::Loopback(relay.port, 135790)), "guest socket");
                g.app_screen_ = AppScreen::Connecting;
            }
        }
        epoch = std::chrono::steady_clock::now();
        origin = now_us;
        for (int i = 0; i < 600 && !Ready(); ++i) Step(-1);
        Require(Ready(), "room did not fill");
    }

    bool Ready() const {
        return std::all_of(seats.begin(), seats.end(), [](const auto& g) {
            return g->app_screen_ == AppScreen::Lobby && g->lobby_players_.size() == guests + 1;
        });
    }

    void Pump() {
        // Rotate which seat goes first so one fixed index cannot monopolize
        // the queue whenever several datagrams share a simulated timestamp.
        const int count = guests - int(departed);
        if (uplink.kbps) first = (first + 1) % count;
        for (int i = 0; i < count; ++i) relays[(first + i) % count].Pump(uplink);
    }

    // Each seat gets all four release conditions over four consecutive
    // rounds. The host supplies equipment but only the owner sends input.
    int HoldTicks(int seat) const {
        return std::array{88, 90, 93, -1}[(seat + charge_round) % 4];
    }

    void ChargeInput(GameApp& game, int seat, int tick) {
        if (tick < charge_start || released[seat]) return;
        const Player* player = game.FindPlayerById(game.state_.local_player_id);
        Require(player && player->weapon_mastery && player->weapon_slots[0] == "sword_item", "sword not replicated");
        const int hold = HoldTicks(seat);
        const int held = tick - charge_start;
        pressing = hold < 0 ? !player->MasteryCharged() : held < hold;
        if (!pressing) released[seat] = held;
        if (tick == charge_start) game.pending_primary_pressed_ = true;
    }

    void VerifyCharges(int tick) {
        // The extra swing data is intentionally sent for just 600 ms. Check
        // every observer as updates arrive, including seats other than the owner.
        for (int i = 0; i <= guests; ++i) {
            const int id = seats[i]->state_.local_player_id;
            const auto expected = HoldTicks(i) == 88 ? MasteryAction::None : MasteryAction::SwordDash;
            for (int j = 0; j <= guests; ++j) {
                const auto* player = seats[j]->FindPlayerById(id);
                Require(player, "missing sword player");
                const auto& swing = player->last_swing;
                auto& start = strikes[i][j];
                if (swing.start_seconds >= 0.f && (!start || swing.start_seconds != start)) {
                    Require(!start && released[i] > 0 && swing.weapon == "sword_item" && swing.mastery == expected,
                            "wrong or repeated sword strike from " + std::to_string(i) + " after " +
                            std::to_string(released[i]) + " ticks on seat " + std::to_string(j));
                    start = swing.start_seconds;
                }
                if (tick == check_release) {
                    Require(start > 0 && start == strikes[i][0], "missing swing from seat " + std::to_string(i) +
                            " on seat " + std::to_string(j));
                }
            }
        }
        if (tick == check_release) charge_round = 0;
    }

    void Step(int tick) {
        // At 20 FPS the render loop polls once, then runs three fixed
        // simulation ticks with their snapshots and inputs back to back.
        if (batched_ticks == 0) {
            batched_ticks = low_fps ? 3 : 1;
            for (int part = 0; part < 2 * batched_ticks; ++part) {
                now_us += 8333 + part % 2;
                if (realtime) std::this_thread::sleep_until(epoch + std::chrono::microseconds(now_us - origin));
                Pump();
                if (low_fps && part < 5) continue;
                for (auto& g : seats) g->network_manager_.Poll();
            }
        }
        --batched_ticks;
        for (int i = 0; i <= guests; ++i) {
            if (departed && i == guests) break;
            auto& g = *seats[i];
            key = -1;
            pressing = false;
            if (tick >= 0 && g.app_screen_ == AppScreen::InMatch && g.state_.match.match_running) {
                const int phase = tick + i * 19;
                mouse = {float(320 + (i % 2 ? 80 : -80)), float(180 + (phase % 60 - 30))};
                if (charge_round && tick <= check_release) {
                    ChargeInput(g, i, tick);
                } else {
                    key = std::array{KEY_D, KEY_W, KEY_A, KEY_S}[(phase / 40) % 4];
                    pressing = phase % 196 == 49;
                    if (pressing) g.pending_primary_pressed_ = true;
                }
            }
            g.render_time_seconds_ += float(Constants::kFixedDt);
            g.Update(float(Constants::kFixedDt));
            Require(g.app_screen_ != AppScreen::MainMenu,
                    "seat " + std::to_string(i) + " left the game. " + g.main_menu_status_message_);
        }
        Pump();
    }

    uint64_t HostBytes() const {
        uint64_t bytes = 0;
        for (auto& relay : relays) bytes += relay.host_bytes;
        return bytes;
    }

    // Script a dense central fight separately from the input streams. This
    // exercises the real spell runtimes, collisions, FX and replication, but
    // deliberately bypasses rune cost and placement for a reproducible load.
    int Cast(int tick) {
        if (!combat || tick % 20 != 0) return 0;
        auto& host = *seats.front();
        auto& players = host.state_.players;
        const int n = (tick / 20) % 8;
        const auto& p = players[n];
        const int side = n % 2 ? -1 : 1;
        const auto dir = side > 0 ? SpellDirection::Right : SpellDirection::Left;
        const GridCoord origin{42 - 7 * side, 21 + n / 2 * 2};
        const GridCoord next{origin.x + side, origin.y};
        const auto spell = std::array{"fire_bolt", "ice_wave", "breach", "healing_field",
                                      "hot_earth_spray", "ice_wave", "fire_bolt", "rolling_band"};
        const auto name = std::string(spell[(n + tick / 160) % spell.size()]);
        std::vector<GridCoord> cells = {origin, next};
        if (name == "healing_field") ++cells.back().y;
        if (name == "rolling_band") std::swap(cells.front(), cells.back());
        return host.CastRuntimeSpell({name, p.id, p.team, dir, origin, cells}) ? 1 : 0;
    }

    // Force a real last-tick kill so an older (tied) score cannot pass.
    void FinalKill(int round) {
        auto& host = *seats.front();
        auto& players = host.state_.players;
        for (auto& victim : players) {
            if (!victim.alive || victim.team != round % 2) continue;
            for (const auto& killer : players) {
                if (killer.team == victim.team) continue;
                Require(host.ApplyDamageToPlayer(victim, killer.id, victim.hp, "sword", true), "deciding kill");
                return;
            }
        }
        throw std::runtime_error("no final target");
    }

    void BeginRound(int round, int duration) {
        auto& host = *seats.front();
        host.lobby_selected_map_key_ = round % 2 ? "twinlane_grass" : "twinlane";
        host.lobby_selected_map_label_ = host.lobby_selected_map_key_;
        host.resolved_host_selected_map_path_ = "assets/maps/" + host.lobby_selected_map_key_;
        host.lobby_round_time_seconds_ = duration;
        host.StartMatchAsHost();
        Require(host.app_screen_ == AppScreen::InMatch, "map launch. " + host.lobby_preview_status_text_);
        for (int i = 0; i < 1800 && !host.state_.match.match_running; ++i) Step(-1);
        Require(host.state_.match.match_running, "countdown blocked");
        for (auto& game : seats) {
            Require(game->state_.players.size() == seats.size(), "incomplete roster");
            Require(game->state_.map.tiles == host.state_.map.tiles, "map content mismatch");
            Require(game->lobby_selected_map_key_ == host.lobby_selected_map_key_, "old map label");
        }
    }

    void DisconnectDuringPlay() {
        BeginRound(1, 45);
        for (int tick = 0; tick < 30; ++tick) Step(tick);
        auto& host = *seats.front();
        int id = seats.back()->state_.local_player_id;
        const Player* leaver = host.FindPlayerById(id);
        Require(leaver && leaver->alive, "guest did not spawn");
        const int deaths = leaver->deaths;
        // Simulate process loss. Drop its UDP traffic including any polite
        // close, then check stale movement and eventual transport timeout.
        departed = true;
        seats.back()->network_manager_.Stop();
        for (int tick = 0; tick < 1100; ++tick) {
            Step(tick);
            if (tick == 50) {
                const auto& input = host.latest_remote_inputs_.at(id);
                Require(input.move_x == 0.f && input.move_y == 0.f, "walking on stale input");
            }
        }
        Require(!host.latest_remote_inputs_.count(id), "stale input after disconnect");
        Require(host.network_manager_.GetRemotePlayers().size() == guests - 1, "disconnected seat occupied");
        for (int i = 0; i < guests; ++i) {
            const auto* player = seats[i]->FindPlayerById(id);
            Require(player && player->LeftMatch() && player->deaths == deaths, "ghost player or free kill");
        }
        std::cout << "{\"disconnect\":\"passed\"}" << std::endl;
    }

    nlohmann::json Round(int round, int duration) {
        BeginRound(round, duration);
        auto& host = *seats.front();
        if (mastery) {
            charge_round = round;
            released.fill(0);
            strikes = {};
            for (auto& player : host.state_.players) {
                player.weapon_slots = {"sword_item", ""};
                player.weapon_mastery = true;
            }
        }
        const uint64_t bytes = HostBytes();
        const int sent = uplink.packets, drops = uplink.dropped;
        for (auto& relay : relays) relay.cut = now_us + 4850000;
        std::array<int, guests> last{}, worst{};
        std::array<int, guests> received{}, updates{}, peaks{};
        int peak_projectiles = 0, casts = 0;
        bool killed = false;
        std::array<int, guests + 1> attacks{};
        int finish_tick = -1;
        int tick = 0;
        for (; tick < 60 * (duration + 10); ++tick) {
            casts += Cast(tick);
            if (!killed && host.state_.match.time_remaining <= Constants::kFixedDt) {
                FinalKill(round);
                killed = true;
            }
            Step(tick);
            if (charge_round && tick >= charge_start) VerifyCharges(tick);
            peak_projectiles = std::max(peak_projectiles, int(host.state_.projectiles.size()));
            for (int i = 0; i <= guests; ++i) {
                auto& game = *seats[i];
                auto* player = host.FindPlayerById(game.state_.local_player_id);
                Require(player != nullptr, "missing player");
                if (player->last_swing.start_seconds > 0) {
                    attacks[i] = std::max(attacks[i], int(std::round(player->last_swing.start_seconds * 1000)));
                }
                if (!i || !game.state_.match.match_running) continue;
                peaks[i - 1] = std::max(peaks[i - 1], int(game.state_.projectiles.size()));
                const int id = game.network_manager_.LastAppliedSnapshotId();
                if (id != received[i - 1]) {
                    Require(id > received[i - 1], "snapshot regressed");
                    ++updates[i - 1];
                    worst[i - 1] = std::max(worst[i - 1], tick - last[i - 1]);
                    last[i - 1] = tick;
                    received[i - 1] = id;
                }
            }
            if (host.app_screen_ == AppScreen::PostMatch && finish_tick < 0) finish_tick = tick;
            if (std::all_of(seats.begin(), seats.end(), [](const auto& g) {
                    return g->app_screen_ == AppScreen::PostMatch; })) break;
        }
        Require(finish_tick >= 0 && killed && host.winning_team_ >= 0, "missing final kill or winner");
        if (combat) Require(casts > duration && *std::min_element(peaks.begin(), peaks.end()) > 0, "missing spells");
        Require(*std::min_element(attacks.begin(), attacks.end()) > 0, "missed a seat's attacks");
        for (auto& g : seats) {
            Require(g->app_screen_ == AppScreen::PostMatch && g->winning_team_ == host.winning_team_ &&
                    g->state_.match.red_team_kills == host.state_.match.red_team_kills &&
                    g->state_.match.blue_team_kills == host.state_.match.blue_team_kills, "result disagreement");
            const auto& data = g->network_manager_.GetTelemetry();
            Require(!data.send_failures_total && !data.dropped_delta_missing_base_total, "failed delivery or lost baseline");
        }
        nlohmann::json result = {{"round", round}, {"profile", profile}, {"seed", seed}, {"seconds", duration},
            {"low_fps", low_fps}, {"combat", combat}, {"casts", casts}, {"peak_projectiles", peak_projectiles},
            {"winner", host.winning_team_}, {"min_updates_hz", double(*std::min_element(updates.begin(), updates.end())) / duration},
            {"host_mbps", (HostBytes() - bytes) * 8e-6 / duration}, {"last_result_ms", (tick - finish_tick) * 1000 / 60},
            {"max_gap_ms", *std::max_element(worst.begin(), worst.end()) * 1000 / 60}};
        if (mastery) result["sword_hold_ticks"] = released;
        if (uplink.kbps) {
            result["uplink_kbps"] = uplink.kbps;
            result["uplink_drop_percent"] = 100. * (uplink.dropped - drops) / std::max(1, uplink.packets - sent);
        }
        // Leave the last guest on the statistics screen through the rematch.
        for (int i = 0; i < guests; ++i) seats[i]->ReturnToLobby();
        for (int i = 0; i < 60; ++i) Step(-1);
        return result;
    }
};

int main(int argc, char** argv) {
    SetTraceLogLevel(LOG_WARNING);
    SetConfigFlags(FLAG_WINDOW_HIDDEN);
    InitWindow(640, 360, "OGAN network exercise");
    try {
        Require(IsWindowReady(), "a display is required (try xvfb-run)");
        NetworkLab lab;
        bool disconnect = false;
        lab.profile = argc > 1 ? argv[1] : "mixed";
        lab.seed = argc > 2 ? std::stoul(argv[2]) : 193;
        const int seconds = std::clamp(argc > 3 ? std::stoi(argv[3]) : 16, 8, 600);
        const int rounds = std::clamp(argc > 4 ? std::stoi(argv[4]) : 2, 1, 100);
        for (int i = 5; i < argc; ++i) {
            const std::string arg = argv[i];
            if (arg == "--realtime") lab.realtime = true;
            else if (arg == "--combat") lab.combat = true;
            else if (arg == "--mastery") lab.mastery = true;
            else if (arg == "--disconnect") disconnect = true;
            else if (arg == "--low-fps") lab.low_fps = true;
            else if (arg == "--uplink-kbps" && i + 1 < argc) {
                lab.uplink.kbps = std::stoi(argv[++i]);
                Require(lab.uplink.kbps >= 256 && lab.uplink.kbps <= 100000, "uplink range is 256 to 100000 kbps");
            } else throw std::runtime_error("unrecognized or incomplete option " + arg);
        }
        lab.Connect();
        for (int round = 1; round <= rounds; ++round) {
            std::cout << lab.Round(round, seconds).dump() << std::endl;
        }
        if (disconnect) lab.DisconnectDuringPlay();
    } catch (const std::exception& e) {
        std::cerr << "Network lab failed. " << e.what() << '\n';
        CloseWindow();
        return 1;
    }
    CloseWindow();
}
