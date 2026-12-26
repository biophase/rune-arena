#pragma once

#include <cstdio>
#include <deque>
#include <string>

class NetworkManager;
enum class AppScreen;
enum class PlayMode;

// The report is built from allow-listed fields. Never capture the engine's
// general console stream, which can include paths, chat and player names.
class PlaytestLog {
  public:
    PlaytestLog() = default;
    PlaytestLog(const PlaytestLog&) = delete;
    PlaytestLog& operator=(const PlaytestLog&) = delete;
    ~PlaytestLog();
    enum class Issue { BotProfiles, Display, Audio, Map, ConnectionClosed, MapTransfer };
    void Start(const std::string& config_path);
    void RecordIssue(Issue issue);
    void Sample(double time, AppScreen screen, PlayMode mode, bool valve, const NetworkManager& net,
                int players, int fps, bool force = false);
    std::string Report() const;
    void Finish();
    static std::string Directory(const std::string& config_path);

  private:
    void Record(const std::string& line);
    FILE* file_ = nullptr;
    std::string header_;
    std::deque<std::string> recent_;
    double next_sample_ = 0;
    int previous_screen_ = -1;
    int previous_players_ = -1;
};
