#include "window.h"

#include <algorithm>
#include <cstring>  // style_dark.h uses memcpy.
#include <iostream>
#include <stdexcept>

#define RAYGUI_MALLOC MemAlloc
#include <dark/style_dark.h>
#undef RAYGUI_MALLOC

int main(int argc, char** argv) {
    namespace fs = std::filesystem;
    fs::path assets;
    std::string initial;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--assets" && i + 1 < argc) assets = argv[++i];
        else if (arg == "--map" && i + 1 < argc) initial = argv[++i];
        else {
            std::cout << "Usage: editor [--assets ASSETS_DIRECTORY] [--map NAME]\n";
            return arg == "--help" ? 0 : 1;
        }
    }

    SetConfigFlags(FLAG_WINDOW_RESIZABLE);
    InitWindow(1360, 820, "Rune Arena  /  Map editor");
    if (!IsWindowReady()) return 1;
    SetWindowMinSize(1060, 680);
    const int monitor = GetCurrentMonitor();
    const int width = std::clamp(GetMonitorWidth(monitor) - 48, 1060, 1360);
    const int height = std::clamp(GetMonitorHeight(monitor) - 80, 680, 820);
    if (width < 1360 || height < 820) {
        SetWindowSize(width, height);
        const auto origin = GetMonitorPosition(monitor);
        SetWindowPosition(int(origin.x) + (GetMonitorWidth(monitor) - width) / 2,
                          int(origin.y) + (GetMonitorHeight(monitor) - height) / 2);
    }
    SetExitKey(KEY_NULL);
    SetTargetFPS(60);
    GuiLoadStyleDark();
    int status = 0;
    try {
        if (assets.empty()) {
            assets = fs::exists("assets/objects.json") ? fs::path("assets") : fs::path(GetApplicationDirectory()) / "assets";
        }
        editor::Window window;
        window.Load(fs::absolute(assets).lexically_normal(), initial);
        while (window.FrameUpdate(WindowShouldClose())) {}
    } catch (const std::exception& e) {
        std::cerr << "Editor: " << e.what() << '\n';
        status = 1;
    }
    UnloadFont(GuiGetFont());
    CloseWindow();
    return status;
}
