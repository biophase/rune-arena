#include "core/game_app.h"
#include "simulation/headless.h"

#include <iostream>
#include <string_view>

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        if (std::string_view(argv[i]) == "--headless") return HeadlessRunner::Run(argc, argv);
    }
    bool force_windowed = false;
    std::string bot_profiles;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--windowed") {
            force_windowed = true;
        } else if (arg == "--profiles" && i + 1 < argc) {
            bot_profiles = argv[++i];
        } else if (arg == "--help") {
            std::cout << "rune_arena [--windowed] [--profiles FILE]\n"
                         "rune_arena --headless --help   Show simulation options\n";
            return 0;
        } else {
            std::cerr << "Unknown or incomplete option " << arg << "\n";
            return 1;
        }
    }

    GameApp app(force_windowed);
    if (!app.Initialize(bot_profiles)) return 1;
    app.Run();
    app.Shutdown();
    return 0;
}
