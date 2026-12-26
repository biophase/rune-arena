#pragma once

#include <cstdint>
#include <string>
#include <utility>

// A lobby ID identifies the room. A peer identity identifies its current owner.
// Only LAN endpoints ever parse an address from a text field.
enum class NetworkRoute { Lan, Loopback, Steam };

struct NetworkEndpoint {
    NetworkRoute route = NetworkRoute::Lan;
    std::string address;
    int port = 0;
    uint64_t lobby_id = 0;
    uint64_t peer_identity = 0;

    static NetworkEndpoint Lan(std::string address, int port) {
        return {NetworkRoute::Lan, std::move(address), port};
    }
    static NetworkEndpoint Loopback(int port, uint64_t lobby_id = 0) {
        return {NetworkRoute::Loopback, "127.0.0.1", port, lobby_id};
    }
    static NetworkEndpoint Steam(uint64_t lobby, uint64_t owner, int virtual_port = 0) {
        return {NetworkRoute::Steam, {}, virtual_port, lobby, owner};
    }
};
