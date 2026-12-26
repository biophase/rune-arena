#include "net/valve_transport.h"

#ifdef OGAN_WITH_GNS
#include <steam/steamnetworkingsockets.h>

#include <array>
#include <chrono>
#include <deque>
#include <unordered_map>
#include <unordered_set>

namespace {
class ValveTransport;
// GameNetworkingSockets pumps callbacks for all connections on the main thread,
// even when an integration test creates a host and many clients in one process.
struct Dispatch {
    int users = 0;
    std::unordered_map<HSteamListenSocket, ValveTransport*> listeners;
    std::unordered_map<HSteamNetConnection, ValveTransport*> connections;
};

Dispatch& Registry() {
    static Dispatch dispatch;
    return dispatch;
}

class ValveTransport final : public INetworkTransport {
  public:
    ~ValveTransport() override { Stop(); }

    bool StartHost(const NetworkEndpoint& endpoint) override {
        if (!Valid(endpoint) || !Start()) return false;
        SteamNetworkingIPAddr address;
        const auto options = Options();
        // Unlike ENet, Valve's IP listener rejects port zero. Try a short
        // range so multiple preview hosts can share a development machine.
        const int first = endpoint.port ? endpoint.port : 28000 + int(GetTimeMilliseconds() % 1000);
        const int tries = endpoint.port ? 1 : 16;
        for (int i = 0; i < tries && !listener_; ++i) {
            address.SetIPv4(0x7f000001, static_cast<uint16>(first + i));
            listener_ = api_->CreateListenSocketIP(address, int(options.size()), options.data());
        }
        if (!listener_ || !api_->GetListenSocketAddress(listener_, &address)) {
            error_ = "Could not open the preview room.";
            Stop();
            return false;
        }
        Registry().listeners.emplace(listener_, this);
        port_ = address.m_port;
        return true;
    }

    bool StartClient() override { return Start(); }

    bool ConnectToHost(const NetworkEndpoint& endpoint) override {
        if (!api_ || listener_ || !Valid(endpoint) || !endpoint.port) return false;
        SteamNetworkingIPAddr address;
        address.SetIPv4(0x7f000001, static_cast<uint16>(endpoint.port));
        const auto options = Options();
        const auto connection = api_->ConnectByIPAddress(address, int(options.size()), options.data());
        if (!connection) {
            error_ = "Could not connect to the preview room.";
            return false;
        }
        Track(connection);
        return true;
    }

    void Disconnect(NetworkPeerId peer) override { Close(static_cast<HSteamNetConnection>(peer), true); }

    void Stop() override {
        if (!api_) return;
        auto& registry = Registry();
        // Closing the listener first destroys child connections before
        // their peers can be told that the host left.
        while (!connections_.empty()) Close(*connections_.begin(), false);
        if (listener_) {
            registry.listeners.erase(listener_);
            api_->CloseListenSocket(listener_);
            listener_ = 0;
        }
        if (group_) api_->DestroyPollGroup(group_);
        group_ = 0;
        api_ = nullptr;
        port_ = 0;
        events_.clear();
        if (--registry.users == 0) GameNetworkingSockets_Kill();
    }

    bool PollEvent(NetworkEvent* event) override {
        if (!api_ || !event) return false;
        if (events_.empty()) api_->RunCallbacks();
        if (!events_.empty()) {
            *event = std::move(events_.front());
            events_.pop_front();
            return true;
        }
        SteamNetworkingMessage_t* message = nullptr;
        if (api_->ReceiveMessagesOnPollGroup(group_, &message, 1) != 1) return false;
        *event = {};
        event->type = NetworkEventType::Received;
        event->peer_id = message->m_conn;
        event->channel = (message->m_nFlags & k_nSteamNetworkingSend_Reliable) ? 0 : 1;
        const auto* data = static_cast<const uint8_t*>(message->m_pData);
        if (message->m_cbSize > 0) event->payload.assign(data, data + message->m_cbSize);
        message->Release();
        return true;
    }

    bool SendPacket(NetworkPeerId peer, const std::vector<uint8_t>& bytes,
                    NetworkPacketReliability reliability, uint8_t) override {
        const auto connection = static_cast<HSteamNetConnection>(peer);
        if (!api_ || !connections_.count(connection) || bytes.size() > k_cbMaxSteamNetworkingSocketsMessageSizeSend)
            return false;
        const int flags = reliability == NetworkPacketReliability::Reliable ?
                          k_nSteamNetworkingSend_ReliableNoNagle : k_nSteamNetworkingSend_UnreliableNoNagle;
        return api_->SendMessageToConnection(connection, bytes.data(), uint32(bytes.size()), flags, nullptr)
               == k_EResultOK;
    }

    bool BroadcastPacket(const std::vector<uint8_t>& bytes, NetworkPacketReliability reliability,
                         uint8_t channel) override {
        bool ok = true;
        for (auto handle : connections_) ok &= SendPacket(handle, bytes, reliability, channel);
        return ok;
    }

    int BoundPort() const override { return port_; }
    int PingMilliseconds(NetworkPeerId peer) const override {
        SteamNetConnectionRealTimeStatus_t status{};
        if (!api_ || !peer || api_->GetConnectionRealTimeStatus(HSteamNetConnection(peer), &status, 0, nullptr)
                             != k_EResultOK) return -1;
        return status.m_nPing;
    }
    bool IsHost() const override { return listener_ != 0; }
    bool IsRunning() const override { return api_ != nullptr; }
    const std::string& GetLastError() const override { return error_; }
    uint32_t GetTimeMilliseconds() const override {
        using namespace std::chrono;
        return static_cast<uint32_t>(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
    }

  private:
    bool Valid(const NetworkEndpoint& endpoint) {
        if (endpoint.route == NetworkRoute::Loopback && endpoint.port >= 0 && endpoint.port <= 65535) return true;
        error_ = "Standalone Valve sockets support local previews only.";
        return false;
    }

    bool Start() {
        Stop();
        error_.clear();
        auto& registry = Registry();
        SteamNetworkingErrMsg reason{};
        if (registry.users == 0 && !GameNetworkingSockets_Init(nullptr, reason)) {
            error_ = reason;
            return false;
        }
        ++registry.users;
        api_ = SteamNetworkingSockets();
        group_ = api_->CreatePollGroup();
        if (group_) return true;
        error_ = "Could not start Valve sockets.";
        Stop();
        return false;
    }

    static std::array<SteamNetworkingConfigValue_t, 5> Options() {
        std::array<SteamNetworkingConfigValue_t, 5> options{};
        options[0].SetPtr(k_ESteamNetworkingConfig_Callback_ConnectionStatusChanged,
                          reinterpret_cast<void*>(&OnStatus));
        options[1].SetInt32(k_ESteamNetworkingConfig_TimeoutInitial, 10000);
        options[2].SetInt32(k_ESteamNetworkingConfig_TimeoutConnected, 10000);
        options[3].SetInt32(k_ESteamNetworkingConfig_SendBufferSize, 10 * 1024 * 1024);
        options[4].SetInt32(k_ESteamNetworkingConfig_IPLocalHost_AllowWithoutAuth, 2);
        return options;
    }

    void Track(HSteamNetConnection connection) {
        Registry().connections[connection] = this;
        connections_.insert(connection);
    }

    void Close(HSteamNetConnection connection, bool linger) {
        if (!connections_.erase(connection)) return;
        Registry().connections.erase(connection);
        api_->CloseConnection(connection, 0, nullptr, linger);
    }

    static void OnStatus(SteamNetConnectionStatusChangedCallback_t* event) {
        auto& registry = Registry();
        const auto connection = event->m_hConn;
        const auto state = event->m_info.m_eState;
        if (state == k_ESteamNetworkingConnectionState_Connecting && event->m_info.m_hListenSocket) {
            const auto listener = registry.listeners.find(event->m_info.m_hListenSocket);
            if (listener == registry.listeners.end()) return;
            auto& host = *listener->second;
            if (host.connections_.size() >= 16 || host.api_->AcceptConnection(connection) != k_EResultOK) {
                host.api_->CloseConnection(connection, 0, nullptr, false);
                return;
            }
            host.Track(connection);
            return;
        }
        const auto owner = registry.connections.find(connection);
        if (owner == registry.connections.end()) return;
        auto& self = *owner->second;
        if (state == k_ESteamNetworkingConnectionState_Connected &&
            self.api_->SetConnectionPollGroup(connection, self.group_)) {
            self.events_.push_back({NetworkEventType::Connected, connection});
        } else if (state == k_ESteamNetworkingConnectionState_ClosedByPeer ||
                   state == k_ESteamNetworkingConnectionState_ProblemDetectedLocally ||
                   state == k_ESteamNetworkingConnectionState_Connected) {
            self.events_.push_back({NetworkEventType::Disconnected, connection});
            self.events_.back().closed_by_peer = state == k_ESteamNetworkingConnectionState_ClosedByPeer;
            self.Close(connection, false);
        }
    }

    ISteamNetworkingSockets* api_ = nullptr;
    HSteamListenSocket listener_ = 0;
    HSteamNetPollGroup group_ = 0;
    std::unordered_set<HSteamNetConnection> connections_;
    std::deque<NetworkEvent> events_;
    int port_ = 0;
    std::string error_;
};
} // namespace

bool ValveSocketsAvailable() { return true; }
std::unique_ptr<INetworkTransport> MakeValveTransport() { return std::make_unique<ValveTransport>(); }

#else
bool ValveSocketsAvailable() { return false; }
std::unique_ptr<INetworkTransport> MakeValveTransport() { return nullptr; }
#endif
