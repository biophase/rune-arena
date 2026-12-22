#include "map_preview.h"
#include "plant_preview.h"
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
enum class View { Map, Plane, Plants };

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

void panel(Settings& cfg, PlantSettings& fx, View& scene, bool& paused, bool reloadError, float time, bool projected) {
    const int left = GetScreenWidth() - panelWidth;
    const int x = left + 18;
    const int height = GetScreenHeight();
    DrawRectangle(left, 0, panelWidth, height, {15,25,36,255});
    DrawText("Water study", x, 18, 24, ink);
    const char* status = paused || !GetFPS() ? TextFormat("%.2f s", time) : TextFormat("%i FPS", GetFPS());
    DrawText(status, x+304-MeasureText(status,16), 22, 16, cyan);
    auto view = [&](int pos, const char* text, View mode) {
        Rectangle r{float(x + pos), 51, 96, 26};
        const bool hover = CheckCollisionPointRec(GetMousePosition(), r);
        if (hover && IsMouseButtonPressed(MOUSE_LEFT_BUTTON)) scene = mode;
        DrawRectangleRec(r, scene == mode ? cyan : track);
        if (hover) DrawRectangleLinesEx(r, 1, ink);
        DrawText(text, int(r.x) + 48 - MeasureText(text, 16)/2, 56, 16, scene == mode ? BLACK : ink);
    };
    view(0, "Twinlane", View::Map);
    view(104, "Water only", View::Plane);
    view(208, "Plants", View::Plants);
    const bool plants = scene == View::Plants;
    auto button = [&](int i, const char* text, bool& flag) {
        Rectangle r{float(x + i*78), 85, 70, 26};
        const bool hover = CheckCollisionPointRec(GetMousePosition(), r);
        if (hover && IsMouseButtonPressed(MOUSE_LEFT_BUTTON)) flag = !flag;
        DrawRectangleRec(r, flag ? cyan : track);
        if (hover) DrawRectangleLinesEx(r, 1, ink);
        DrawText(text, int(r.x) + 35 - MeasureText(text, 16)/2, 90, 16, flag ? BLACK : ink);
    };
    if (plants) {
        button(0, "Foam", fx.foam);
        button(1, "Shadow", fx.shadows);
        button(2, "Bloom", cfg.bloom);
    } else {
        button(0, "Waves", cfg.waves);
        button(1, "Bloom", cfg.bloom);
        button(2, "Half res", cfg.half);
    }
    button(3, paused ? "Play" : "Pause", paused);

    const int row = std::min(35, (height - 185)/(plants ? 17 : 29));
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
        const int fill = int(std::round(length*std::clamp((value-lo)/(hi-lo), 0.f, 1.f)));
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
    if (plants) {
        group("CONTACT FOAM");
        slider("Brightness", fx.brightness, 0, 1);
        slider("Reach", fx.spread, .35f, 1.5f);
        const float oldSpeed = fx.speed;
        slider("Motion", fx.speed, 0, 2);
        fx.timeOffset += (oldSpeed - fx.speed) * cfg.SampleTime(time);
        group("FLOOR SHADOW");
        slider("Opacity", fx.opacity, 0, 1);
        slider("Offset", fx.offset, 0, 10, cyan, Unit::Pixels);
        slider("Refraction", fx.refraction, 0, 2.5f);
        group("SHALLOW WATER");
        slider("Caustics", cfg.gain, 0, 1.5f);
        slider("Pixel size", cfg.pixelSize, 1, maxPixelSize, cyan, Unit::Pixels);
        slider("Water FPS", cfg.updateFps, 0, 60, cyan, Unit::Fps);
        group("COMPARE");
        DrawText("F  Foam        S  Shadows", x, y+5, 16, ink);
        y += row;
        DrawText(IsKeyDown(KEY_B) ? "Original sprites" : "Hold B to hide both effects", x, y+5, 16, cyan);
        y += row;
    } else {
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
    }
    if (scene == View::Map) {
        DrawText(projected ? "F8 Projected" : "F8 Original", x, y+5, 15, cyan);
        DrawText(cfg.shadowCaustics ? "F9 Dim in shade" : "F9 Full light", x+143, y+5, 15, cyan);
    } else if (plants) DrawText("Drag  Pan    Wheel  Zoom    Home  Reset", x, y+5, 15, cyan);
    DrawText(reloadError ? "Shader error - see terminal" : "R  Reload shaders      D  Defaults",
             x, y+26, 16, reloadError ? ORANGE : muted);
    DrawText("Tab  Hide panel         Space  Pause", x, y+47, 16, muted);
}

int run(Settings cfg, PlantSettings fx, View scene, bool clean, const char* capture, double time, bool projected) {
    Preview preview;
    if (!preview.reload()) throw std::runtime_error("Shader load failed");
    std::unique_ptr<WaterMapPreview> map;
    std::unique_ptr<PlantPreview> plants;
    bool paused = false, reloadError = false;
    while (!WindowShouldClose()) {
        if (IsKeyPressed(KEY_TAB)) clean = !clean;
        if (IsKeyPressed(KEY_SPACE)) paused = !paused;
        if (IsKeyPressed(KEY_T)) cfg.textureMix = cfg.textureMix > 0 ? 0.0f : 1.0f;
        if (IsKeyPressed(KEY_M)) scene = scene == View::Map ? View::Plane : View::Map;
        if (IsKeyPressed(KEY_P)) scene = View::Plants;
        if (scene == View::Plants) {
            if (IsKeyPressed(KEY_F)) fx.foam = !fx.foam;
            if (IsKeyPressed(KEY_S)) fx.shadows = !fx.shadows;
            if (!plants) {
                plants = std::make_unique<PlantPreview>();
                if (!plants->Reload()) throw std::runtime_error("Plant preview load failed");
            }
        }
        if (scene == View::Map && !map) {
            map = std::make_unique<WaterMapPreview>();
            if (!map->Load()) throw std::runtime_error("Twinlane preview load failed");
            if (map->ProjectedShadows() != projected) map->ToggleShadows();
        }
        if (scene == View::Map && IsKeyPressed(KEY_F8)) map->ToggleShadows();
        if (scene == View::Map && IsKeyPressed(KEY_F9)) cfg.shadowCaustics = !cfg.shadowCaustics;
        if (IsKeyPressed(KEY_R)) {
            reloadError = !preview.reload();
            if (map && !map->Reload()) reloadError = true;
            if (plants && !plants->Reload()) reloadError = true;
        }
        if (IsKeyPressed(KEY_D)) { cfg = Settings{}; fx = PlantSettings{}; }
        if (!paused && !capture) time += std::min(GetFrameTime(), 0.1f);
        BeginDrawing();
        const int width = GetScreenWidth() - (clean ? 0 : panelWidth);
        if (scene == View::Map) map->Draw(width, cfg, float(time));
        else if (scene == View::Plants) plants->Draw(width, cfg, fx, float(time));
        else preview.draw(width, GetScreenHeight(), cfg, float(time));
        if (!clean) panel(cfg, fx, scene, paused, reloadError, float(time), map && map->ProjectedShadows());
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
    View scene = View::Map;
    PlantSettings fx;
    bool waves = false, bloom = true, half = false, solid = false;
    int pixelSize = 0, waterFps = -1;
    bool clean = false, projected = true, shadowCaustics = true;
    const char* capture = nullptr;
    double time = 0;
    for (int i = 1; i < argc; ++i) {
        if (!std::strcmp(argv[i], "--capture") && i+1 < argc) capture = argv[++i];
        else if (!std::strcmp(argv[i], "--plane")) scene = View::Plane;
        else if (!std::strcmp(argv[i], "--plants")) scene = View::Plants;
        else if (!std::strcmp(argv[i], "--no-foam")) fx.foam = false;
        else if (!std::strcmp(argv[i], "--no-shadows")) fx.shadows = false;
        else if (!std::strcmp(argv[i], "--waves")) waves = true;
        else if (!std::strcmp(argv[i], "--no-bloom")) bloom = false;
        else if (!std::strcmp(argv[i], "--solid")) solid = true;
        else if (!std::strcmp(argv[i], "--half")) half = true;
        else if (!std::strcmp(argv[i], "--clean")) clean = true;
        else if (!std::strcmp(argv[i], "--procedural-shadows")) projected = true;
        else if (!std::strcmp(argv[i], "--no-shadow-caustics")) shadowCaustics = false;
        else if (!std::strcmp(argv[i], "--original-shadows")) projected = false;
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
            std::puts("water_demo [--plane | --plants] [--original-shadows | --procedural-shadows] [--no-shadow-caustics] [--no-foam] [--no-shadows] [--solid] [--waves] [--no-bloom] [--half] [--clean] [--pixel-size N] [--water-fps N] [--time seconds] [--capture file.png]");
            return !std::strcmp(argv[i], "--help") ? 0 : 2;
        }
    }
    Settings cfg{};
    cfg.shadowCaustics = shadowCaustics;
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
        result = run(cfg, fx, scene, clean, capture, time, projected);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
    }
    CloseWindow();
    return result;
}
