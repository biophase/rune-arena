#include "core/game_app.h"
#include "net/build_id.h"
#include "simulation/headless.h"

#include <iostream>
#include <string_view>

#ifdef OGAN_WITH_STEAMWORKS
#include <steam/steam_api.h>

namespace {
struct SteamSession {
    const bool ready = SteamAPI_Init();
    ~SteamSession() { if (ready) SteamAPI_Shutdown(); }
};
} // namespace
#endif

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        if (std::string_view(argv[i]) == "--headless") return HeadlessRunner::Run(argc, argv);
    }
    bool force_windowed = false;
    bool check_steam = false;
    std::string bot_profiles;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--version") {
            std::cout << "OGAN " << OganBuildId() << '\n';
            return 0;
        } else if (arg == "--log-dir") {
            std::cout << PlaytestLog::Directory(ConfigManager{}.GetConfigPath()) << '\n';
            return 0;
        } else if (arg == "--steam-check") {
            check_steam = true;
        } else if (arg == "--windowed") {
            force_windowed = true;
        } else if (arg == "--profiles" && i + 1 < argc) {
            bot_profiles = argv[++i];
        } else if (arg == "--help") {
            std::cout << "rune_arena [--windowed] [--profiles FILE] [--version] [--log-dir] [--steam-check]\n"
                         "rune_arena --headless --help   Show simulation options\n";
            return 0;
        } else {
            std::cerr << "Unknown or incomplete option " << arg << "\n";
            return 1;
        }
    }

    void (*callbacks)() = nullptr;
#ifdef OGAN_WITH_STEAMWORKS
    SteamSession steam;
    if (steam.ready) callbacks = [] { SteamAPI_RunCallbacks(); };
    if (check_steam) {
        if (!steam.ready) {
            std::cerr << "Steam could not initialize. Check the client, AppID and account access.\n";
            return 1;
        }
        callbacks();
        const auto app_id = SteamUtils()->GetAppID();
        const bool online = SteamUser()->BLoggedOn();
        std::cout << "Steam AppID " << app_id << (online ? " online\n" : " offline\n");
        return app_id && online ? 0 : 1;
    }
#else
    if (check_steam) {
        std::cerr << "This build does not include Steamworks.\n";
        return 2;
    }
#endif
    GameApp app(force_windowed);
    if (!app.Initialize(bot_profiles)) return 1;
    app.Run(callbacks);
    app.Shutdown();
    return 0;
}
