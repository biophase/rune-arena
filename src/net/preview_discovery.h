#pragma once

#include <chrono>
#include <filesystem>
#include "net/discovery_service.h"

// One local directory per OS user. Only metadata lives here. Actual games
// connect through loopback sockets, never a shared in-process simulation.
class PreviewDiscovery final : public IDiscoveryService {
  public:
    explicit PreviewDiscovery(std::filesystem::path directory);
    ~PreviewDiscovery() override { Stop(); }

    bool StartHostBroadcaster(const DiscoveredHost& host) override;
    bool StartClientListener() override;
    void Publish(const DiscoveredHost& host) override;
    void Stop() override;
    void Update() override;
    void Refresh() override;
    std::vector<DiscoveredHost> GetHosts() const override { return rooms_; }
    std::optional<DiscoveredHost> ResolveInvite(const std::string& code) const override;

  private:
    bool Save();
    std::optional<DiscoveredHost> Read(const std::filesystem::path& path) const;
    std::filesystem::path directory_;
    std::filesystem::path path_;
    std::string listing_;
    bool browsing_ = false;
    std::vector<DiscoveredHost> rooms_;
    std::chrono::steady_clock::time_point next_update_ = {};
};
