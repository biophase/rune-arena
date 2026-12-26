#include "net/discovery_service.h"

#include "core/constants.h"
#include "net/binary_protocol.h"
#include "net/build_id.h"
#include "net/valve_transport.h"

#include <algorithm>
#include <charconv>
#include <nlohmann/json.hpp>

std::optional<NetworkEndpoint> ParseLanAddress(const std::string& text) {
    // Limit manual connections to IPv4 literals to avoid a blocking DNS lookup in the UI.
    const char* p = text.data();
    const char* end = p + text.size();
    std::string address;
    for (int i = 0; i < 4; ++i) {
        if (i && (p == end || *p++ != '.')) return std::nullopt;
        unsigned value = 0;
        const auto digit = std::from_chars(p, end, value);
        if (digit.ec != std::errc{} || value > 255 || digit.ptr - p > 3) return std::nullopt;
        p = digit.ptr;
        if (i) address += '.';
        address += std::to_string(value);
    }
    unsigned port = Constants::kDefaultPort;
    if (p != end) {
        if (*p++ != ':') return std::nullopt;
        const auto number = std::from_chars(p, end, port);
        if (number.ec != std::errc{} || number.ptr != end || port == 0 || port > 65535) return std::nullopt;
    }
    return NetworkEndpoint::Lan(address, int(port));
}

std::string DiscoveredHost::Key() const {
    if (endpoint.route == NetworkRoute::Lan) return endpoint.address + ":" + std::to_string(endpoint.port);
    return std::to_string(endpoint.lobby_id);
}

const char* RoomAccessName(RoomAccess access) {
    switch (access) {
        case RoomAccess::Public: return "Public";
        case RoomAccess::Friends: return "Friends";
        case RoomAccess::Invite: return "Invite only";
    }
    return "";
}

const char* RoomModeName(MatchModeType mode) {
    switch (mode) {
        case MatchModeType::MostKillsTimed: return "Most kills";
        case MatchModeType::BestOfKills: return "Best of";
        case MatchModeType::CastleCharge: return "Castle charge";
    }
    return "";
}

std::string EncodeListing(const DiscoveredHost& host) {
    nlohmann::json data = {
        {"game", "ogan"}, {"protocol", binary::kProtocolVersion}, {"build", OganBuildId()},
        {"name", host.name}, {"map", host.map}, {"mode", int(host.mode)}, {"access", int(host.access)},
        {"players", host.humans}, {"bots", host.bots}, {"capacity", host.capacity}, {"playing", host.in_match},
        {"port", host.endpoint.port}, {"room", host.endpoint.lobby_id}, {"valve", host.valve_sockets}
    };
    return data.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

std::optional<DiscoveredHost> DecodeListing(const std::string& data, NetworkRoute route) {
    if (data.size() > 1024 || route == NetworkRoute::Steam) return std::nullopt;
    try {
        const auto json = nlohmann::json::parse(data);
        if (json.at("game") != "ogan") return std::nullopt;
        const int port = json.at("port");
        const int access = json.at("access"), mode = json.at("mode");
        if (port <= 0 || port > 65535 || access < 0 || access > 2 || mode < 0 || mode > 2) return std::nullopt;
        DiscoveredHost host;
        host.endpoint = route == NetworkRoute::Loopback ? NetworkEndpoint::Loopback(port, json.at("room"))
                                                         : NetworkEndpoint::Lan({}, port);
        host.name = json.at("name").get<std::string>();
        host.map = json.at("map").get<std::string>();
        const auto bad_text = [](const std::string& text) {
            return text.size() > 128 ||
                   std::any_of(text.begin(), text.end(), [](unsigned char ch) { return ch < 32; });
        };
        if (host.name.empty() || bad_text(host.name) || bad_text(host.map)) return std::nullopt;
        host.mode = static_cast<MatchModeType>(mode);
        host.access = static_cast<RoomAccess>(access);
        host.humans = json.at("players");
        host.bots = json.at("bots");
        host.capacity = json.at("capacity");
        if (host.humans < 1 || host.humans > Constants::kNetworkMaxPlayers ||
            host.capacity < host.humans || host.capacity > Constants::kNetworkMaxPlayers ||
            host.bots < 0 || host.bots > host.capacity - host.humans) return std::nullopt;
        host.in_match = json.at("playing");
        host.valve_sockets = json.at("valve");
        if (route == NetworkRoute::Lan && (host.valve_sockets || host.access != RoomAccess::Public))
            return std::nullopt;
        host.compatible = json.at("protocol") == binary::kProtocolVersion && json.at("build") == OganBuildId() &&
                          (!host.valve_sockets || ValveSocketsAvailable());
        return host;
    } catch (const nlohmann::json::exception&) {
        return std::nullopt;
    }
}
