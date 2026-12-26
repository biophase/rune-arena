#include "net/enet_transport.h"

#include <chrono>

#include <enet/enet.h>

namespace {

enet_uint32 PacketFlags(NetworkPacketReliability reliability) {
    // ENet silently promotes an oversized unflagged datagram to the reliable
    // queue. Losing one fragment must never stall newer world updates.
    return reliability == NetworkPacketReliability::Reliable ? ENET_PACKET_FLAG_RELIABLE
                                                             : ENET_PACKET_FLAG_UNRELIABLE_FRAGMENT;
}

std::string AddressToString(const ENetAddress& address) {
    char ip[64] = {};
    enet_address_get_host_ip(&address, ip, sizeof(ip));
    return std::string(ip);
}

uint32_t FallbackTimeMilliseconds() {
    static const auto start = std::chrono::steady_clock::now();
    const auto now = std::chrono::steady_clock::now();
    return static_cast<uint32_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(now - start).count());
}

}  // namespace

ENetTransport::ENetTransport() = default;

ENetTransport::~ENetTransport() { Stop(); }

bool ENetTransport::StartHost(const NetworkEndpoint& endpoint) {
    Stop();
    if (endpoint.route == NetworkRoute::Steam || endpoint.port < 0 || endpoint.port > 65535) {
        last_error_ = "Invalid LAN host endpoint.";
        return false;
    }
    if (!EnsureEnetInitialized()) {
        last_error_ = "enet initialization failed";
        return false;
    }

    ENetAddress address;
    address.host = ENET_HOST_ANY;
    if (endpoint.route == NetworkRoute::Loopback) enet_address_set_host_ip(&address, "127.0.0.1");
    address.port = static_cast<enet_uint16>(endpoint.port);

    host_ = enet_host_create(&address, 16, 2, 0, 0);
    if (host_ == nullptr) {
        last_error_ = "failed to bind/listen on UDP port (in use or blocked)";
        return false;
    }

    is_host_ = true;
    last_error_.clear();
    return true;
}

bool ENetTransport::StartClient() {
    Stop();
    if (!EnsureEnetInitialized()) {
        last_error_ = "enet initialization failed";
        return false;
    }

    host_ = enet_host_create(nullptr, 1, 2, 0, 0);
    if (host_ == nullptr) {
        last_error_ = "failed to create ENet client host";
        return false;
    }

    is_host_ = false;
    last_error_.clear();
    return true;
}

bool ENetTransport::ConnectToHost(const NetworkEndpoint& endpoint) {
    if (endpoint.route == NetworkRoute::Steam || endpoint.port < 1 || endpoint.port > 65535) {
        last_error_ = "Invalid LAN endpoint.";
        return false;
    }
    if (host_ == nullptr || is_host_) {
        last_error_ = "client transport is not running";
        return false;
    }

    ENetAddress address;
    address.port = static_cast<enet_uint16>(endpoint.port);
    const char* ip = endpoint.route == NetworkRoute::Loopback ? "127.0.0.1" : endpoint.address.c_str();
    if (enet_address_set_host_ip(&address, ip) != 0) {
        last_error_ = "failed to resolve host address";
        return false;
    }

    ENetPeer* peer = enet_host_connect(host_, &address, 2, 0);
    if (peer == nullptr) {
        last_error_ = "connect start failed";
        return false;
    }

    RegisterPeer(peer);
    last_error_.clear();
    return true;
}

void ENetTransport::Disconnect(NetworkPeerId peer_id) {
    ENetPeer* peer = FindPeer(peer_id);
    if (peer == nullptr) {
        return;
    }

    enet_peer_disconnect_later(peer, 0);
    if (host_ != nullptr) {
        enet_host_flush(host_);
    }
}

void ENetTransport::Stop() {
    if (host_ != nullptr) {
        for (const auto& entry : peers_by_id_) {
            if (entry.second->state == ENET_PEER_STATE_CONNECTED) enet_peer_disconnect_now(entry.second, 1);
        }
        enet_host_destroy(host_);
        host_ = nullptr;
    }

    peers_by_id_.clear();
    peer_ids_.clear();
    next_peer_id_ = 1;
    is_host_ = false;

    if (enet_initialized_) {
        enet_deinitialize();
        enet_initialized_ = false;
    }
}

bool ENetTransport::PollEvent(NetworkEvent* out_event) {
    if (host_ == nullptr || out_event == nullptr) {
        return false;
    }

    ENetEvent event;
    if (enet_host_service(host_, &event, 0) <= 0) {
        return false;
    }

    switch (event.type) {
        case ENET_EVENT_TYPE_CONNECT: {
            out_event->type = NetworkEventType::Connected;
            out_event->peer_id = RegisterPeer(event.peer);
            out_event->channel = 0;
            out_event->port = event.peer->address.port;
            out_event->address = AddressToString(event.peer->address);
            out_event->payload.clear();
            return true;
        }
        case ENET_EVENT_TYPE_RECEIVE: {
            out_event->type = NetworkEventType::Received;
            out_event->peer_id = RegisterPeer(event.peer);
            out_event->channel = event.channelID;
            out_event->port = event.peer->address.port;
            out_event->address = AddressToString(event.peer->address);
            out_event->payload.assign(event.packet->data, event.packet->data + event.packet->dataLength);
            enet_packet_destroy(event.packet);
            return true;
        }
        case ENET_EVENT_TYPE_DISCONNECT: {
            out_event->type = NetworkEventType::Disconnected;
            out_event->closed_by_peer = event.data == 1;
            out_event->peer_id = RegisterPeer(event.peer);
            out_event->channel = 0;
            out_event->port = event.peer->address.port;
            out_event->address = AddressToString(event.peer->address);
            out_event->payload.clear();
            UnregisterPeer(event.peer);
            return true;
        }
        case ENET_EVENT_TYPE_NONE:
            break;
    }

    return false;
}

bool ENetTransport::SendPacket(NetworkPeerId peer_id, const std::vector<uint8_t>& packet_data,
                               NetworkPacketReliability reliability, uint8_t channel) {
    ENetPeer* peer = FindPeer(peer_id);
    if (peer == nullptr) {
        return false;
    }

    // ENet counts every map-fragment ACK as an independent RTT sample.
    // A single busy tick can drop the throttle to zero for seconds, even
    // on localhost. Preserve a playable input/snapshot cadence within the
    // negotiated bandwidth limit. Reliable traffic keeps ENet's pacing.
    if (reliability == NetworkPacketReliability::Unreliable) {
        const bool fast_link = peer->roundTripTime <= 25 && peer->roundTripTimeVariance <= 10;
        const auto floor = fast_link ? peer->packetThrottleLimit : peer->packetThrottleLimit / 4;
        if (peer->packetThrottle < floor) peer->packetThrottle = floor;
    }

    ENetPacket* packet = enet_packet_create(packet_data.data(), packet_data.size(), PacketFlags(reliability));
    if (packet == nullptr) {
        return false;
    }

    if (enet_peer_send(peer, channel, packet) != 0) {
        enet_packet_destroy(packet);
        last_error_ = "Could not queue network packet.";
        return false;
    }
    if (host_ != nullptr) {
        enet_host_flush(host_);
    }
    return true;
}

bool ENetTransport::BroadcastPacket(const std::vector<uint8_t>& packet_data, NetworkPacketReliability reliability,
                                    uint8_t channel) {
    if (host_ == nullptr) {
        return false;
    }

    ENetPacket* packet = enet_packet_create(packet_data.data(), packet_data.size(), PacketFlags(reliability));
    if (packet == nullptr) {
        return false;
    }

    enet_host_broadcast(host_, channel, packet);
    enet_host_flush(host_);
    return true;
}

int ENetTransport::BoundPort() const { return host_ ? host_->address.port : 0; }

int ENetTransport::PingMilliseconds(NetworkPeerId peer_id) const {
    auto* peer = FindPeer(peer_id);
    return peer && peer->lastRoundTripTime ? static_cast<int>(peer->roundTripTime) : -1;
}

bool ENetTransport::IsHost() const { return is_host_; }

bool ENetTransport::IsRunning() const { return host_ != nullptr; }

uint32_t ENetTransport::GetTimeMilliseconds() const {
    return enet_initialized_ ? enet_time_get() : FallbackTimeMilliseconds();
}

const std::string& ENetTransport::GetLastError() const { return last_error_; }

bool ENetTransport::EnsureEnetInitialized() {
    if (enet_initialized_) {
        return true;
    }

    if (enet_initialize() != 0) {
        return false;
    }

    enet_initialized_ = true;
    return true;
}

NetworkPeerId ENetTransport::RegisterPeer(ENetPeer* peer) {
    if (peer == nullptr) {
        return InvalidPeerId();
    }

    const auto existing = peer_ids_.find(peer);
    if (existing != peer_ids_.end()) {
        return existing->second;
    }

    enet_peer_timeout(peer, ENET_PEER_TIMEOUT_LIMIT, 5000, 10000);
    const NetworkPeerId peer_id = next_peer_id_++;
    peer_ids_[peer] = peer_id;
    peers_by_id_[peer_id] = peer;
    return peer_id;
}

void ENetTransport::UnregisterPeer(ENetPeer* peer) {
    const auto it = peer_ids_.find(peer);
    if (it == peer_ids_.end()) {
        return;
    }

    peers_by_id_.erase(it->second);
    peer_ids_.erase(it);
}

ENetPeer* ENetTransport::FindPeer(NetworkPeerId peer_id) const {
    const auto it = peers_by_id_.find(peer_id);
    return it != peers_by_id_.end() ? it->second : nullptr;
}

NetworkPeerId ENetTransport::InvalidPeerId() { return 0; }
