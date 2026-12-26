#include "net/preview_discovery.h"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <utility>

namespace fs = std::filesystem;
using namespace std::chrono_literals;

PreviewDiscovery::PreviewDiscovery(fs::path directory) : directory_(std::move(directory)) {}

bool PreviewDiscovery::StartHostBroadcaster(const DiscoveredHost& host) {
    Stop();
    std::error_code ec;
    fs::create_directories(directory_, ec);
    if (ec || host.endpoint.route != NetworkRoute::Loopback || host.Key().size() != 6) return false;
    path_ = directory_ / (host.Key() + ".room");
    if (Read(path_)) {
        path_.clear();
        return false;
    }
    listing_ = EncodeListing(host);
    return Save();
}

bool PreviewDiscovery::Save() {
    next_update_ = std::chrono::steady_clock::now() + 1s;
    auto temporary = path_;
    temporary.replace_extension(".tmp");
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        if (!out || !(out << listing_).flush()) return false;
    }
    std::error_code ec;
    fs::rename(temporary, path_, ec);
    return !ec;
}

void PreviewDiscovery::Publish(const DiscoveredHost& host) {
    if (path_.empty()) return;
    auto text = EncodeListing(host);
    if (text == listing_) return;
    listing_ = std::move(text);
    Save();
}

bool PreviewDiscovery::StartClientListener() {
    Stop();
    std::error_code ec;
    fs::create_directories(directory_, ec);
    if (ec) return false;
    browsing_ = true;
    Refresh();
    return true;
}

void PreviewDiscovery::Stop() {
    browsing_ = false;
    if (!path_.empty()) {
        std::error_code ec;
        fs::remove(path_, ec);
        path_.clear();
    }
    listing_.clear();
    rooms_.clear();
}

void PreviewDiscovery::Update() {
    if (std::chrono::steady_clock::now() < next_update_) return;
    if (browsing_) Refresh();
    else if (!path_.empty()) Save();
}

std::optional<DiscoveredHost> PreviewDiscovery::Read(const fs::path& path) const {
    std::error_code ec;
    if (!fs::is_regular_file(path, ec) || fs::file_size(path, ec) > 1024) return std::nullopt;
    const auto modified = fs::last_write_time(path, ec);
    if (ec || modified < fs::file_time_type::clock::now() - 6s) return std::nullopt;
    std::ifstream input(path, std::ios::binary);
    std::string data;
    if (!std::getline(input, data)) return std::nullopt;
    auto room = DecodeListing(data, NetworkRoute::Loopback);
    if (!room || room->Key() != path.stem().string()) return std::nullopt;
    return room;
}

void PreviewDiscovery::Refresh() {
    if (!browsing_) return;
    next_update_ = std::chrono::steady_clock::now() + 750ms;
    rooms_.clear();
    std::error_code ec;
    for (fs::directory_iterator it(directory_, ec), end; !ec && it != end; it.increment(ec)) {
        if (it->path().extension() != ".room") continue;
        auto room = Read(it->path());
        if (room && room->access != RoomAccess::Invite) rooms_.push_back(std::move(*room));
    }
    std::sort(rooms_.begin(), rooms_.end(), [](const auto& a, const auto& b) { return a.Key() < b.Key(); });
}

std::optional<DiscoveredHost> PreviewDiscovery::ResolveInvite(const std::string& code) const {
    if (code.size() != 6 || code.find_first_not_of("0123456789") != std::string::npos) return std::nullopt;
    return Read(directory_ / (code + ".room"));
}
