#pragma once

#include <optional>
#include <string>
#include <vector>

#include "game/game_types.h"
#include "net/network_endpoint.h"

enum class PlayMode { Local, Preview, Lan };
enum class RoomAccess { Public, Friends, Invite };

struct DiscoveredHost {
    NetworkEndpoint endpoint;
    std::string name;
    std::string map;
    MatchModeType mode = MatchModeType::MostKillsTimed;
    RoomAccess access = RoomAccess::Public;
    int humans = 1;
    int bots = 0;
    int capacity = 8;
    bool in_match = false;
    bool valve_sockets = false;
    bool compatible = true;
    double last_seen_seconds = 0.0;

    bool CanJoin() const { return compatible && !in_match && humans + bots < capacity; }
    std::string Key() const;
};

std::optional<NetworkEndpoint> ParseLanAddress(const std::string& text);
std::string EncodeListing(const DiscoveredHost& host);
std::optional<DiscoveredHost> DecodeListing(const std::string& data, NetworkRoute route);
const char* RoomAccessName(RoomAccess access);
const char* RoomModeName(MatchModeType mode);

class IDiscoveryService {
  public:
    virtual ~IDiscoveryService() = default;
    virtual bool StartHostBroadcaster(const DiscoveredHost& host) = 0;
    virtual bool StartClientListener() = 0;
    virtual void Publish(const DiscoveredHost& host) = 0;
    virtual void Stop() = 0;
    virtual void Update() = 0;
    virtual void Refresh() { Update(); }
    virtual std::vector<DiscoveredHost> GetHosts() const = 0;
    virtual std::optional<DiscoveredHost> ResolveInvite(const std::string&) const { return std::nullopt; }
    virtual std::string GetHostLocalIp() const { return {}; }
};
