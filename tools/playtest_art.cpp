// Render OGAN's title and Steam layouts with the same pixel grid as the game.
// Run from the checkout. The Steam art never enters the game depot.
#include "ui/menu_logo.h"

#include <raylib.h>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <vector>

// Raylib compiles stb_image_write even when its JPEG loader is disabled.
extern "C" int stbi_write_jpg(const char*, int, int, int, const void*, int);

namespace {
namespace fs = std::filesystem;
constexpr Color ink{3, 10, 36, 255};

Texture2D TextureFrom(const char* name, bool smooth = false) {
    auto t = LoadTexture(name);
    if (!IsTextureValid(t)) throw std::runtime_error(name);
    if (smooth) SetTextureFilter(t, TEXTURE_FILTER_BILINEAR);
    return t;
}

template <class Draw>
void Render(const fs::path& out, int w, int h, Draw draw) {
    auto target = LoadRenderTexture(w, h);
    if (!IsRenderTextureValid(target)) throw std::runtime_error("Render target unavailable");
    BeginTextureMode(target);
    ClearBackground(BLANK);
    draw();
    EndTextureMode();
    auto image = LoadImageFromTexture(target.texture);
    UnloadRenderTexture(target);
    if (!IsImageValid(image)) throw std::runtime_error("Readback failed");
    ImageFlipVertical(&image); // OpenGL framebuffer origin
    const auto path = out.string();
    const bool saved = out.extension() == ".jpg" ? stbi_write_jpg(path.c_str(), w, h, 4, image.data, 100)
                                                  : ExportImage(image, path.c_str());
    UnloadImage(image);
    if (!saved) throw std::runtime_error(path);
}

void Background(Texture2D tex, int w, int h, float shift = 0.f) {
    const float zoom = std::max(float(w) / tex.width, float(h) / tex.height);
    const float tw = zoom * tex.width, th = zoom * tex.height;
    DrawTexturePro(tex, {0, 0, float(tex.width), float(tex.height)}, {(w - tw)/2 + shift, (h - th)/2, tw, th}, {}, 0, WHITE);
}

void Icon(Texture2D title, int size) {
    const float s = size / 256.f;
    DrawRectangleGradientV(0, 0, size, size, {21, 60, 109, 255}, ink);
    DrawCircleGradient(size / 2, size / 2, size * .5f, {10, 190, 246, 115}, BLANK);
    // The O and arcane spark are the first five columns of the original logo.
    DrawTexturePro(title, {0, 0, 50, 72}, {53*s, 20*s, 150*s, 216*s}, {}, 0, WHITE);
}

// Windows accepts a PNG inside an icon directory. Keep an exact small icon
// for the taskbar alongside the full-size one for Explorer.
void WindowsIcon(const fs::path& path, Texture2D title) {
    std::ofstream out(path, std::ios::binary);
    auto write = [&](unsigned value, int bytes) {
        while (bytes--) {
            out.put(char(value & 255));
            value >>= 8;
        }
    };
    const int sizes[] = {16, 32, 48, 64, 128, 256};
    write(0, 2);
    write(1, 2);
    write(std::size(sizes), 2);
    std::vector<unsigned char> data;
    for (int size : sizes) {
        auto fb = LoadRenderTexture(size, size);
        BeginTextureMode(fb);
        Icon(title, size);
        EndTextureMode();
        Image image = LoadImageFromTexture(fb.texture);
        UnloadRenderTexture(fb);
        ImageFlipVertical(&image);
        int length = 0;
        auto* png = ExportImageToMemory(image, ".png", &length);
        UnloadImage(image);
        if (!png || length < 1) throw std::runtime_error("PNG encoding failed");
        write(size, 1);
        write(size, 1);
        write(0, 2);
        write(1, 2);
        write(32, 2);
        write(length, 4);
        write(6 + std::size(sizes) * 16 + data.size(), 4);
        data.insert(data.end(), png, png + length);
        MemFree(png);
    }
    out.write(reinterpret_cast<const char*>(data.data()), data.size());
    if (!out.flush()) throw std::runtime_error(path.string());
}

void Export(const fs::path& folder) {
    fs::create_directories(folder);
    auto white = TextureFrom("assets/OGAN-White.png");
    auto panorama = TextureFrom("docs/steam-art/panorama.png", true);
    auto portrait = TextureFrom("docs/steam-art/portrait.png", true);
    MenuLogo logo;
    logo.Load("assets/OGAN-White.png", "assets/OGAN-Elemental.png",
              "assets/shaders/menu_logo.fs", "assets/shaders/menu_logo_bloom.fs");

    Render(folder / "library_capsule.png", 600, 900, [&] {
        Background(portrait, 600, 900);
        logo.Draw(300, 158, 0, .5f);
    });
    Render(folder / "library_header.png", 920, 430, [&] {
        Background(panorama, 920, 430, -38);
        DrawRectangleGradientV(0, 0, 920, 265, Fade(ink, .86f), Fade(ink, 0));
        logo.Draw(260, 87, 0, .44f);
    });
    Render(folder / "library_hero.png", 3840, 1240, [&] { Background(panorama, 3840, 1240); });
    Render(folder / "library_logo.png", 1280, 400, [&] {
        DrawTexturePro(white, {0, 0, 230, 72}, {0, 0, 1280, 400}, {}, 0, WHITE);
    });
    Render(folder / "app_icon.jpg", 184, 184, [&] { Icon(white, 184); });
    Render(folder / "shortcut.png", 512, 512, [&] { Icon(white, 512); });
    WindowsIcon(folder / "ogan.ico", white);
    UnloadTexture(white);
    UnloadTexture(panorama);
    UnloadTexture(portrait);
    logo.Unload();
}
}  // namespace

int main(int argc, char** argv) {
    SetTraceLogLevel(LOG_WARNING);
    SetConfigFlags(FLAG_WINDOW_HIDDEN);
    InitWindow(640, 360, "OGAN artwork export");
    try {
        if (!IsWindowReady()) throw std::runtime_error("A display or virtual display is required");
        Export(argc > 1 ? argv[1] : "build/steam-art");
    } catch (const std::exception& e) {
        std::cerr << "Export failed. " << e.what() << '\n';
        CloseWindow();
        return 1;
    }
    CloseWindow();
}
