#include "map_preview.h"
#include "render/water_pipeline.h"
#include <raylib.h>
#include <raymath.h>
#include <rlgl.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <stdexcept>

namespace {
constexpr int panelWidth = 340;
constexpr int maxPixelSize = 16;
using water::Settings;

struct Preview {
    water::Pipeline pipeline;
    RenderTexture cached{};
    Mesh flat = GenMeshPlane(40, 14, 1, 1);
    Mesh waves = GenMeshPlane(40, 14, 240, 112);
    Material material = LoadMaterialDefault();

    ~Preview() {
        UnloadRenderTexture(cached);
        UnloadMesh(flat);
        UnloadMesh(waves);
        UnloadMaterial(material);
        pipeline.Release();
    }

    bool reload() { return pipeline.Reload(WATER_SHADERS, WATER_SHADERS "/water.vert"); }

    void draw(int width, int height, const Settings& cfg, float time) {
        time = cfg.SampleTime(time);
        const bool resized = cached.texture.width != width || cached.texture.height != height;
        if (resized) {
            UnloadRenderTexture(cached);
            cached = LoadRenderTexture(width, height);
            if (!IsRenderTextureValid(cached)) throw std::runtime_error("Water preview target failed");
        }
        if (resized || !pipeline.MatchesFrame(time, cfg)) render(width, height, cfg, time);
        DrawTextureRec(cached.texture, {0, 0, float(width), -float(height)}, {}, WHITE);
    }

    void render(int width, int height, const Settings& cfg, float time) {
        const int divisor = cfg.half ? 2 : 1;
        const int w = std::max(1, width/divisor), h = std::max(1, height/divisor);
        const auto water = pipeline.Begin(w, h, cfg, time);
        const float span = std::min(10.0f, 39.0f * h / w);
        Camera3D camera{{0, 12, cfg.waves ? 8.0f : 0.0f}, {}, {0,0,-1}, span, CAMERA_ORTHOGRAPHIC};
        BeginMode3D(camera);
        Material surface = material;
        surface.shader = water;
        // The pipeline owns the tile. Restore the shared material before cleanup.
        auto& diffuse = surface.maps[MATERIAL_MAP_DIFFUSE].texture;
        const Texture2D previous = diffuse;
        if (pipeline.BaseTile().id) diffuse = pipeline.BaseTile();
        DrawMesh(cfg.waves ? waves : flat, surface, MatrixIdentity());
        diffuse = previous;
        EndMode3D();
        const float strength = cfg.bloom ? cfg.bloomStrength : 0;
        pipeline.End(strength);
        BeginTextureMode(cached);
        pipeline.Composite(width, height, cfg.pixelSize, strength);
        EndTextureMode();
    }
};

constexpr Color ink{222,236,242,255}, muted{148,172,189,255}, cyan{78,224,208,255};
constexpr Color track{44,63,78,255};

void panel(Settings& cfg, bool& mapView, bool& paused, bool reloadError, float time) {
    const int left = GetScreenWidth() - panelWidth;
    const int x = left + 18;
    const int height = GetScreenHeight();
    DrawRectangle(left, 0, panelWidth, height, {15,25,36,255});
    DrawText("Water study", x, 18, 24, ink);
    const char* status = paused || !GetFPS() ? TextFormat("%.2f s", time) : TextFormat("%i FPS", GetFPS());
    DrawText(status, x+304-MeasureText(status,16), 22, 16, cyan);
    auto view = [&](int pos, const char* text, bool map) {
        Rectangle r{float(x + pos), 51, 148, 26};
        const bool hover = CheckCollisionPointRec(GetMousePosition(), r);
        if (hover && IsMouseButtonPressed(MOUSE_LEFT_BUTTON)) mapView = map;
        DrawRectangleRec(r, mapView == map ? cyan : track);
        if (hover) DrawRectangleLinesEx(r, 1, ink);
        DrawText(text, int(r.x) + 74 - MeasureText(text, 16)/2, 56, 16, mapView == map ? BLACK : ink);
    };
    view(0, "Twinlane", true);
    view(156, "Water only", false);
    auto button = [&](int i, const char* text, bool& flag) {
        Rectangle r{float(x + i*78), 85, 70, 26};
        const bool hover = CheckCollisionPointRec(GetMousePosition(), r);
        if (hover && IsMouseButtonPressed(MOUSE_LEFT_BUTTON)) flag = !flag;
        DrawRectangleRec(r, flag ? cyan : track);
        if (hover) DrawRectangleLinesEx(r, 1, ink);
        DrawText(text, int(r.x) + 35 - MeasureText(text, 16)/2, 90, 16, flag ? BLACK : ink);
    };
    button(0, "Waves", cfg.waves);
    button(1, "Bloom", cfg.bloom);
    button(2, "Half res", cfg.half);
    button(3, paused ? "Play" : "Pause", paused);

    const int row = std::min(35, (height - 185)/29);
    int y = 116;
    auto group = [&](const char* title) {
        DrawText(title, x, y+5, 15, cyan);
        DrawLine(x + MeasureText(title,15) + 12, y+12, x+303, y+12, track);
        y += row;
    };
    static float* active = nullptr;
    if (!IsMouseButtonDown(MOUSE_LEFT_BUTTON)) active = nullptr;
    enum class Unit { Scalar, Pixels, Fps };
    auto slider = [&](const char* label, float& value, float lo, float hi, Color color = cyan,
                      Unit unit = Unit::Scalar) {
        const int start = x+106, length = 138, mid = y+row/2;
        Rectangle r{float(start-5), float(y), float(length+10), float(row)};
        const bool hover = CheckCollisionPointRec(GetMousePosition(), r);
        if (hover && IsMouseButtonPressed(MOUSE_LEFT_BUTTON)) active = &value;
        if (active == &value) value = lo + (hi-lo)*std::clamp(float(GetMouseX()-start)/length, 0.f, 1.f);
        if (hover) {
            const float step = IsKeyDown(KEY_LEFT_SHIFT) ? 0.001f : 0.005f;
            value = std::clamp(value + GetMouseWheelMove()*(unit == Unit::Scalar ? (hi-lo)*step : 1.f), lo, hi);
        }
        if (unit != Unit::Scalar) value = std::round(value);
        const int fill = int(std::round(length*(value-lo)/(hi-lo)));
        DrawText(label, x, mid-8, 16, ink);
        DrawRectangle(start, mid-2, length, 4, track);
        DrawRectangle(start, mid-2, fill, 4, color);
        DrawCircle(start+fill, mid, hover || active == &value ? 6 : 4, ink);
        const char* number;
        if (unit == Unit::Fps) number = value == 0 ? "Live" : TextFormat("%.0f", value);
        else if (unit == Unit::Pixels) number = TextFormat("%.0f px", value);
        else number = TextFormat(hi <= 1 && lo == 0 ? "%.3f" : "%.2f", value);
        DrawText(number, x+304-MeasureText(number,16), mid-8, 16, muted);
        y += row;
    };
    group("FIELD");
    slider("Scale", cfg.scale, 0.1f, 4);
    slider("Jitter", cfg.randomness, 0, 1);
    slider("Sharpness", cfg.sharpness, 1, 50);
    slider("Detail", cfg.detail, 0, 1);
    slider("Gain", cfg.gain, 0, 8);
    slider("Log mix", cfg.logMix, 0, 1);
    slider("Min clamp", cfg.minClamp, 0, 0.35f);
    slider("Bloom", cfg.bloomStrength, 0, 2);
    slider("Pixel size", cfg.pixelSize, 1, maxPixelSize, cyan, Unit::Pixels);
    slider("Water FPS", cfg.updateFps, 0, 60, cyan, Unit::Fps);
    time = cfg.SampleTime(time);
    group("DRIFT");
    const Vector3 oldDrift = cfg.drift;
    slider("X", cfg.drift.x, -1, 1);
    slider("Y", cfg.drift.y, -1, 1);
    slider("Z", cfg.drift.z, -1, 1);
    // Change velocity without shifting the pattern by the entire elapsed time.
    cfg.driftOffset = Vector3Add(cfg.driftOffset, Vector3Scale(Vector3Subtract(oldDrift, cfg.drift), time));
    auto rgb = [&](const char* name, Vector3& c) {
        group(name);
        slider("Red", c.x, 0, 1, {255,135,137,255});
        slider("Green", c.y, 0, 1, {114,225,164,255});
        slider("Blue", c.z, 0, 1, {109,178,255,255});
    };
    rgb("BASE", cfg.base);
    slider("Texture mix", cfg.textureMix, 0, 1);
    rgb("CAUSTICS", cfg.caustic);
    group("BACKGROUND NOISE");
    slider("Strength", cfg.noiseStrength, 0, 0.9f);
    slider("Spacing", cfg.noiseSpacing, 0.1f, 4);
    slider("Rotation", cfg.noiseRotation, -180, 180);
    const float oldSpeed = cfg.noiseSpeed;
    slider("Speed", cfg.noiseSpeed, -2, 2);
    cfg.noiseTimeOffset += (oldSpeed - cfg.noiseSpeed) * time;
    if (mapView) DrawText("Drag  Pan    Wheel  Zoom    Home  Reset", x, y+5, 15, cyan);
    DrawText(reloadError ? "Shader error - see terminal" : "R  Reload shaders      D  Defaults",
             x, y+26, 16, reloadError ? ORANGE : muted);
    DrawText("Tab  Hide panel         Space  Pause", x, y+47, 16, muted);
}

int run(Settings cfg, bool mapView, bool clean, const char* capture, double time) {
    Preview preview;
    if (!preview.reload()) throw std::runtime_error("Shader load failed");
    std::unique_ptr<WaterMapPreview> map;
    bool paused = false, reloadError = false;
    while (!WindowShouldClose()) {
        if (IsKeyPressed(KEY_TAB)) clean = !clean;
        if (IsKeyPressed(KEY_SPACE)) paused = !paused;
        if (IsKeyPressed(KEY_T)) cfg.textureMix = cfg.textureMix > 0 ? 0.0f : 1.0f;
        if (IsKeyPressed(KEY_M)) mapView = !mapView;
        if (mapView && !map) {
            map = std::make_unique<WaterMapPreview>();
            if (!map->Load()) throw std::runtime_error("Twinlane preview load failed");
        }
        if (IsKeyPressed(KEY_R)) {
            reloadError = !preview.reload();
            if (map && !map->Reload()) reloadError = true;
        }
        if (IsKeyPressed(KEY_D)) cfg = Settings{};
        if (!paused && !capture) time += std::min(GetFrameTime(), 0.1f);
        BeginDrawing();
        const int width = GetScreenWidth() - (clean ? 0 : panelWidth);
        if (mapView) map->Draw(width, cfg, float(time));
        else preview.draw(width, GetScreenHeight(), cfg, float(time));
        if (!clean) panel(cfg, mapView, paused, reloadError, float(time));
        if (capture) {
            rlDrawRenderBatchActive();
            Image img = LoadImageFromScreen();
            bool ok = ExportImage(img, capture);
            UnloadImage(img);
            EndDrawing();
            return ok ? 0 : 1;
        }
        EndDrawing();
    }
    return 0;
}
} // namespace

int main(int argc, char** argv) {
    bool mapView = true;
    bool waves = false, bloom = true, half = false, solid = false;
    int pixelSize = 0, waterFps = -1;
    bool clean = false;
    const char* capture = nullptr;
    double time = 0;
    for (int i = 1; i < argc; ++i) {
        if (!std::strcmp(argv[i], "--capture") && i+1 < argc) capture = argv[++i];
        else if (!std::strcmp(argv[i], "--plane")) mapView = false;
        else if (!std::strcmp(argv[i], "--waves")) waves = true;
        else if (!std::strcmp(argv[i], "--no-bloom")) bloom = false;
        else if (!std::strcmp(argv[i], "--solid")) solid = true;
        else if (!std::strcmp(argv[i], "--half")) half = true;
        else if (!std::strcmp(argv[i], "--clean")) clean = true;
        else if (!std::strcmp(argv[i], "--water-fps") && i+1 < argc) {
            char* end;
            const long fps = std::strtol(argv[++i], &end, 10);
            if (*end || end == argv[i] || fps < 0 || fps > 60) {
                std::fprintf(stderr, "Water FPS must be an integer from 0 to 60\n");
                return 2;
            }
            waterFps = int(fps);
        }
        else if (!std::strcmp(argv[i], "--pixel-size") && i+1 < argc) {
            char* end;
            const long size = std::strtol(argv[++i], &end, 10);
            if (*end || size < 1 || size > maxPixelSize) {
                std::fprintf(stderr, "Pixel size must be an integer from 1 to %d\n", maxPixelSize);
                return 2;
            }
            pixelSize = int(size);
        }
        else if (!std::strcmp(argv[i], "--time") && i+1 < argc) {
            char* end;
            time = std::strtod(argv[++i], &end);
            if (*end || end == argv[i] || !std::isfinite(time) || time < 0 || time > 86400) return 2;
        } else {
            std::puts("water_demo [--plane] [--solid] [--waves] [--no-bloom] [--half] [--clean] [--pixel-size N] [--water-fps N] [--time seconds] [--capture file.png]");
            return !std::strcmp(argv[i], "--help") ? 0 : 2;
        }
    }
    Settings cfg{};
    cfg.waves = waves;
    if (solid) cfg.textureMix = 0;
    cfg.bloom = bloom;
    cfg.half = half;
    if (pixelSize) cfg.pixelSize = float(pixelSize);
    if (waterFps >= 0) cfg.updateFps = float(waterFps);
    SetTraceLogLevel(LOG_WARNING);
    SetConfigFlags(capture ? FLAG_WINDOW_HIDDEN : FLAG_WINDOW_RESIZABLE);
    InitWindow(1300, 780, "Rune Arena / Water study");
    if (!IsWindowReady()) return 1;
    SetWindowMinSize(800, 680);
    SetTargetFPS(60);
    int result = 1;
    try {
        result = run(cfg, mapView, clean, capture, time);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
    }
    CloseWindow();
    return result;
}
