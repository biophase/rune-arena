#include "net/lan_discovery.h"

#include <algorithm>
#include <chrono>
#include <cerrno>
#include <cstdlib>
#include <cstdio>
#include <cstring>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#pragma comment(lib, "ws2_32.lib")
using SocketLenType = int;
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
using SocketLenType = socklen_t;
#endif

#include "core/constants.h"

namespace {

constexpr double kHostStaleTimeoutSeconds = 8.0;

void LogSocketError(const char* context) {
#ifdef _WIN32
    std::printf("[DISCOVERY] %s failed (WSA error=%d)\n", context, WSAGetLastError());
#else
    std::printf("[DISCOVERY] %s failed (%s)\n", context, std::strerror(errno));
#endif
}

double GetNowSeconds() {
    static const auto start = std::chrono::steady_clock::now();
    const auto now = std::chrono::steady_clock::now();
    return std::chrono::duration<double>(now - start).count();
}

void CloseSocketSafe(std::intptr_t& socket_fd) {
    if (socket_fd < 0) {
        return;
    }
#ifdef _WIN32
    closesocket(static_cast<SOCKET>(socket_fd));
#else
    close(socket_fd);
#endif
    socket_fd = -1;
}

void SetSocketNonBlocking(std::intptr_t socket_fd) {
#ifdef _WIN32
    u_long mode = 1;
    ioctlsocket(static_cast<SOCKET>(socket_fd), FIONBIO, &mode);
#else
    const int current_flags = fcntl(socket_fd, F_GETFL, 0);
    fcntl(socket_fd, F_SETFL, current_flags | O_NONBLOCK);
#endif
}

std::string DetectLocalIpv4Address() {
    char hostname[256] = {};
    if (gethostname(hostname, sizeof(hostname) - 1) != 0) {
        return "127.0.0.1";
    }

    addrinfo hints = {};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;

    addrinfo* result = nullptr;
    if (getaddrinfo(hostname, nullptr, &hints, &result) != 0 || !result) {
        return "127.0.0.1";
    }

    std::string fallback = "127.0.0.1";
    for (addrinfo* it = result; it != nullptr; it = it->ai_next) {
        if (!it->ai_addr || it->ai_family != AF_INET) {
            continue;
        }

        const auto* ipv4 = reinterpret_cast<const sockaddr_in*>(it->ai_addr);
        char buffer[INET_ADDRSTRLEN] = {0};
        inet_ntop(AF_INET, reinterpret_cast<const void*>(&ipv4->sin_addr), buffer, sizeof(buffer));
        if (buffer[0] == '\0') {
            continue;
        }

        const std::string ip(buffer);
        if (ip.rfind("127.", 0) != 0) {
            freeaddrinfo(result);
            return ip;
        }
        fallback = ip;
    }

    freeaddrinfo(result);
    return fallback;
}

}  // namespace

LanDiscovery::LanDiscovery() = default;

LanDiscovery::~LanDiscovery() { Stop(); }

bool LanDiscovery::EnsureSocketApiInitialized() {
    if (socket_api_initialized_) {
        return true;
    }

#ifdef _WIN32
    WSADATA data;
    if (WSAStartup(MAKEWORD(2, 2), &data) != 0) {
        return false;
    }
#endif

    socket_api_initialized_ = true;
    return true;
}

bool LanDiscovery::StartHostBroadcaster(const DiscoveredHost& host) {
    if (!EnsureSocketApiInitialized()) {
        std::printf("[DISCOVERY] Host broadcaster failed: socket API init failed\n");
        return false;
    }

    CloseSocketSafe(broadcaster_socket_);

    broadcaster_socket_ = static_cast<std::intptr_t>(socket(AF_INET, SOCK_DGRAM, 0));
    if (broadcaster_socket_ < 0) {
        LogSocketError("Host broadcaster socket()");
        return false;
    }

    int broadcast_enabled = 1;
    setsockopt(broadcaster_socket_, SOL_SOCKET, SO_BROADCAST, reinterpret_cast<const char*>(&broadcast_enabled),
               sizeof(broadcast_enabled));
    SetSocketNonBlocking(broadcaster_socket_);

    host_local_ip_ = DetectLocalIpv4Address();
    Publish(host);
    next_broadcast_time_seconds_ = 0.0;
    return true;
}

void LanDiscovery::Publish(const DiscoveredHost& host) {
    auto packet = EncodeListing(host);
    if (packet == advertisement_) return;
    advertisement_ = std::move(packet);
    next_broadcast_time_seconds_ = 0.0;
}

bool LanDiscovery::StartClientListener() {
    if (!EnsureSocketApiInitialized()) {
        std::printf("[DISCOVERY] Client listener failed: socket API init failed\n");
        return false;
    }

    CloseSocketSafe(listener_socket_);

    listener_socket_ = static_cast<std::intptr_t>(socket(AF_INET, SOCK_DGRAM, 0));
    if (listener_socket_ < 0) {
        LogSocketError("Client listener socket()");
        return false;
    }

    int reuse = 1;
    setsockopt(listener_socket_, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&reuse), sizeof(reuse));

    sockaddr_in bind_addr = {};
    bind_addr.sin_family = AF_INET;
    bind_addr.sin_port = htons(static_cast<uint16_t>(Constants::kDiscoveryPort));
    bind_addr.sin_addr.s_addr = INADDR_ANY;

    if (bind(listener_socket_, reinterpret_cast<sockaddr*>(&bind_addr), sizeof(bind_addr)) != 0) {
        LogSocketError("Client listener bind()");
        std::printf("[DISCOVERY] Bind target UDP port was %d\n", Constants::kDiscoveryPort);
        CloseSocketSafe(listener_socket_);
        return false;
    }

    SetSocketNonBlocking(listener_socket_);
    std::printf("[DISCOVERY] Client listener started on UDP %d\n", Constants::kDiscoveryPort);
    return true;
}

void LanDiscovery::Stop() {
    CloseSocketSafe(broadcaster_socket_);
    CloseSocketSafe(listener_socket_);
    discovered_hosts_.clear();

#ifdef _WIN32
    if (socket_api_initialized_) {
        WSACleanup();
    }
#endif

    socket_api_initialized_ = false;
    host_local_ip_ = "127.0.0.1";
}

void LanDiscovery::Update() {
    const double now = GetNowSeconds();

    if (broadcaster_socket_ >= 0 && now >= next_broadcast_time_seconds_) {
        sockaddr_in target = {};
        target.sin_family = AF_INET;
        target.sin_port = htons(static_cast<uint16_t>(Constants::kDiscoveryPort));
        target.sin_addr.s_addr = INADDR_BROADCAST;

        sendto(broadcaster_socket_, advertisement_.data(), static_cast<int>(advertisement_.size()), 0,
               reinterpret_cast<sockaddr*>(&target), sizeof(target));

        next_broadcast_time_seconds_ = now + 1.0;
    }

    if (listener_socket_ >= 0) {
        char buffer[1025];
        sockaddr_in source = {};
        SocketLenType source_len = sizeof(source);

        for (int count = 0; count < 64; ++count) {
            const int read_bytes = recvfrom(listener_socket_, buffer, sizeof(buffer) - 1, 0,
                                            reinterpret_cast<sockaddr*>(&source), &source_len);
            if (read_bytes <= 0) {
                break;
            }

            auto host = DecodeListing(std::string(buffer, read_bytes), NetworkRoute::Lan);
            if (!host) continue;
            host->endpoint.address = EndpointToIpString(source);
            host->last_seen_seconds = now;
            const auto key = host->Key();
            if (discovered_hosts_.size() < 128 || discovered_hosts_.count(key))
                discovered_hosts_[key] = std::move(*host);
        }

        for (auto it = discovered_hosts_.begin(); it != discovered_hosts_.end();) {
            if (now - it->second.last_seen_seconds > kHostStaleTimeoutSeconds) {
                it = discovered_hosts_.erase(it);
            } else {
                ++it;
            }
        }
    }
}

std::vector<DiscoveredHost> LanDiscovery::GetHosts() const {
    std::vector<DiscoveredHost> result;
    result.reserve(discovered_hosts_.size());
    for (const auto& [_, host] : discovered_hosts_) {
        result.push_back(host);
    }

    std::sort(result.begin(), result.end(), [](const DiscoveredHost& a, const DiscoveredHost& b) {
        return a.Key() < b.Key();
    });
    return result;
}

std::string LanDiscovery::GetHostLocalIp() const { return host_local_ip_; }

std::string LanDiscovery::EndpointToIpString(const struct sockaddr_in& endpoint) {
    char buffer[INET_ADDRSTRLEN] = {0};
    inet_ntop(AF_INET, reinterpret_cast<const void*>(&endpoint.sin_addr), buffer, sizeof(buffer));
    return buffer;
}
