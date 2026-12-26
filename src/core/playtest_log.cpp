#include "core/playtest_log.h"

#include "core/crash_marker.h"
#include "core/game_app.h"
#include "net/binary_protocol.h"
#include "net/build_id.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <sstream>
#include <vector>

namespace {
namespace fs = std::filesystem;
constexpr size_t kPreviousLogs = 11;
constexpr size_t kRecentEntries = 24;
#ifdef _WIN32
constexpr char platform[] = "windows";
#elif defined(__APPLE__)
constexpr char platform[] = "macos";
#else
constexpr char platform[] = "linux";
#endif

const char* ScreenName(AppScreen screen) {
    switch (screen) {
        case AppScreen::MainMenu: return "menu";
        case AppScreen::Connecting: return "joining";
        case AppScreen::Lobby: return "lobby";
        case AppScreen::LoadingMatchMap: return "map";
        case AppScreen::InMatch: return "match";
        case AppScreen::PostMatch: return "results";
    }
    return "unknown";
}

void TrimLogs(const fs::path& directory) {
    std::error_code ec;
    std::vector<fs::path> old;
    for (fs::directory_iterator it(directory, ec), end; !ec && it != end; it.increment(ec)) {
        const auto& path = it->path();
        if (path.extension() != ".log") continue;
        const auto stem = path.stem().u8string();
        if (stem.size() == 21 && stem.compare(0, 5, "ogan-") == 0 &&
            stem.find_first_not_of("0123456789", 5) == std::string::npos && it->is_regular_file(ec))
            old.push_back(path);
    }
    if (old.size() <= kPreviousLogs) return;
    std::sort(old.begin(), old.end());
    for (size_t i = 0; i + kPreviousLogs < old.size(); ++i) fs::remove(old[i], ec);
}
}  // namespace

std::string PlaytestLog::Directory(const std::string& config_path) {
    return (fs::u8path(config_path).parent_path() / "logs").u8string();
}

void PlaytestLog::Start(const std::string& config_path) {
    header_ = std::string("OGAN ") + OganBuildId() + "  protocol " + std::to_string(binary::kProtocolVersion) +
              "  " + platform;
    const auto directory = fs::u8path(Directory(config_path));
    std::error_code ec;
    fs::create_directories(directory, ec);
    if (!ec) {
        TrimLogs(directory);
        const auto id = std::chrono::duration_cast<std::chrono::microseconds>(
                            std::chrono::system_clock::now().time_since_epoch()).count();
        const auto path = fs::path(directory) / ("ogan-" + std::to_string(id) + ".log");
#ifdef _WIN32
        file_ = _wfopen(path.c_str(), L"wb");
#else
        file_ = std::fopen(path.c_str(), "wb");
#endif
    }
    if (file_) {
        std::setvbuf(file_, nullptr, _IONBF, 0);
        std::fprintf(file_, "%s\n", header_.c_str());
        InstallCrashMarker(file_);
    }
    Record("starting");
}

void PlaytestLog::Record(const std::string& line) {
    recent_.push_back(line);
    if (recent_.size() > kRecentEntries) recent_.pop_front();
    if (file_) std::fprintf(file_, "%s\n", line.c_str());
}

void PlaytestLog::RecordIssue(Issue issue) {
    // Limit error details to known categories. Platform and networking errors
    // can include usernames, addresses and paths in their free-form text.
    switch (issue) {
        case Issue::BotProfiles: Record("startup failed to load custom bot profiles"); break;
        case Issue::Display: Record("startup failed to open the game window"); break;
        case Issue::Audio: Record("audio device unavailable"); break;
        case Issue::Map: Record("default map unavailable, using fallback"); break;
        case Issue::ConnectionClosed: Record("connection to host closed"); break;
        case Issue::MapTransfer: Record("map transfer failed"); break;
    }
}

void PlaytestLog::Sample(double time, AppScreen screen, PlayMode mode, bool valve, const NetworkManager& net,
                         int players, int fps, bool force) {
    const bool active = screen != AppScreen::MainMenu;
    if (!force && previous_screen_ == int(screen) && previous_players_ == players &&
        (!active || time < next_sample_)) return;
    next_sample_ = time + 5.0;
    previous_screen_ = int(screen);
    previous_players_ = players;
    std::ostringstream line;
    line << int(1000 * time) << "ms " << ScreenName(screen) << " fps=" << fps;
    if (active) {
        line << " mode=" << (mode == PlayMode::Local ? "offline" : mode == PlayMode::Lan ? "LAN" : "preview")
             << " players=" << players;
        if (mode != PlayMode::Local) {
            line << (valve ? " gns" : " enet") << (net.IsHost() ? " host" : " guest");
            if (!net.IsHost()) {
                line << " state=" << int(net.GetClientConnectionState()) << " rtt_ms=" << net.PingMilliseconds();
            }
            const auto& t = net.GetTelemetry();
            line << " up_Bps=" << int(t.bytes_per_sec_up) << " down_Bps=" << int(t.bytes_per_sec_down)
                 << " snapshots_tx=" << t.snapshots_sent_total << " snapshots_rx=" << t.snapshots_received_total
                 << " age_ms=" << net.SnapshotAgeMs() << " gap_ms=" << t.last_snapshot_gap_ms << " max_gap_ms=" << t.longest_snapshot_gap_ms
                 << " stale=" << t.stale_snapshots_total << " skipped=" << t.dropped_snapshots_total
                 << " missing_base=" << t.dropped_delta_missing_base_total
                 << " corrections=" << t.reconciliation_corrections_total
                 << " ignored_inputs=" << t.ignored_inputs_total << " send_errors=" << t.send_failures_total;
        }
    }
    Record(line.str());
}

std::string PlaytestLog::Report() const {
    std::string report = header_ + "\n";
    for (const auto& line : recent_) report.append(line).append("\n");
    return report;
}

void PlaytestLog::Finish() {
    Record("clean exit");
}

PlaytestLog::~PlaytestLog() {
    if (file_) {
        RemoveCrashMarker();
        std::fclose(file_);
    }
}
