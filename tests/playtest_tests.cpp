#include "config/config_manager.h"
#include "config/controls_manager.h"
#include "core/game_app.h"
#include "core/playtest_log.h"
#include "net/build_id.h"
#include "net/network_manager.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

#define CHECK(condition) do { if (!(condition)) throw std::runtime_error( \
    "line " + std::to_string(__LINE__) + " failed " #condition); } while (false)

namespace {
namespace fs = std::filesystem;
struct TestDirectory {
    fs::path path = fs::temp_directory_path() /
        ("ogan-local-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    TestDirectory() {
        CHECK(fs::create_directory(path));
#ifdef _WIN32
        CHECK(_wputenv_s(L"OGAN_CONFIG_DIR", path.c_str()) == 0);
#else
        CHECK(setenv("OGAN_CONFIG_DIR", path.c_str(), 1) == 0);
#endif
    }
    ~TestDirectory() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

void Settings(const fs::path& directory) {
    ConfigManager manager;
    ControlsManager keys;
    const auto config = fs::u8path(manager.GetConfigPath());
    const auto controls = fs::u8path(keys.GetControlsPath());
    CHECK(config.parent_path() == directory && controls.parent_path() == directory);
    UserSettings settings;
    CHECK(!manager.Load(settings));
    std::ofstream(config) << R"({"player_name":"stale","target_fps":"invalid"})";
    CHECK(!manager.Load(settings) && settings.player_name == "Player");
    std::ofstream(config) << "{";
    CHECK(!manager.Load(settings));
    settings.player_name = "Juniper";
    CHECK(manager.Save(settings));
    CHECK(manager.Save(settings));
    UserSettings saved;
    CHECK(manager.Load(saved) && saved.player_name == "Juniper");
    CHECK(!ConfigManager(false).Save(saved));
    ControlsBindings bindings;
    std::ofstream(controls) << R"({"move_left":11,"move_right":-5328})";
    CHECK(!keys.Load(bindings) && bindings.move_left == KEY_A);
    CHECK(keys.Save(bindings));
    bindings.move_left = KEY_D;
    CHECK(keys.Load(bindings) && bindings.move_left == KEY_A);
}

void Diagnostics(const fs::path& directory) {
    const auto config = ConfigManager{}.GetConfigPath();
    const auto logs = fs::u8path(PlaytestLog::Directory(config));
    CHECK(logs == directory / "logs");
    fs::create_directory(logs);
    std::ofstream(logs / "custom.log") << "keep";
    for (int i = 0; i < 16; ++i) {
        std::ofstream(logs / ("ogan-" + std::to_string(1000000000000000LL + i) + ".log")) << i;
    }
    {
        NetworkManager net;
        net.SetLocalPlayerName("SensitiveName");
        net.StartLocal();
        PlaytestLog report;
        report.Start(config);
        for (int i = 0; i < 50; ++i) report.Sample(i * 6, AppScreen::InMatch, PlayMode::Preview, false, net, 5, 120);
        const auto text = report.Report();
        CHECK(text.find(OganBuildId()) != std::string::npos);
        CHECK(text.find("players=5") != std::string::npos);
        CHECK(text.find("max_gap_ms=") != std::string::npos);
        CHECK(text.find("SensitiveName") == std::string::npos && text.find(directory.u8string()) == std::string::npos);
        CHECK(std::count(text.begin(), text.end(), '\n') == 25);
        report.Finish();
    }
    int files = 0;
    bool clean = false;
    for (const auto& entry : fs::directory_iterator(logs)) {
        ++files;
        std::ifstream input(entry.path());
        std::string line;
        while (std::getline(input, line)) clean |= line == "clean exit";
    }
    CHECK(fs::exists(logs / "custom.log") && files == 13 && clean);
}
#if defined(__linux__)
void MissingDisplay(const fs::path& directory) {
    // Failed window creation must stop before any texture or shader calls.
    CHECK(unsetenv("DISPLAY") == 0 && unsetenv("WAYLAND_DISPLAY") == 0);
    CHECK(setenv("XDG_RUNTIME_DIR", directory.c_str(), 1) == 0);
    {
        GameApp app(true);
        CHECK(!app.Initialize());
    }
    for (const auto& entry : fs::directory_iterator(directory / "logs")) {
        std::ifstream input(entry.path());
        std::string line;
        while (std::getline(input, line)) {
            if (line == "startup failed to open the game window") return;
        }
    }
    throw std::runtime_error("Missing startup failure diagnostic");
}
#endif
} // namespace

int main() {
    try {
        TestDirectory session;
        Settings(session.path);
        Diagnostics(session.path);
#if defined(__linux__)
        MissingDisplay(session.path);
#endif
        std::cout << "Settings, report privacy and retention passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << "\n";
        return 1;
    }
}
