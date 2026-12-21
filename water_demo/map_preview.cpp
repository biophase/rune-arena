#include "map_preview.h"

#include <algorithm>
#include <cmath>
#include <filesystem>

#include <raymath.h>

#include "core/constants.h"

namespace {
constexpr GridCoord openingCell{30, 18};
}  // namespace

bool WaterMapPreview::Load() {
    const std::filesystem::path root(GetApplicationDirectory());
    const auto asset = [&](const char* path) {
        return std::filesystem::exists(path) ? std::string(path) : (root / path).string();
    };
    if (!game_.objects_database_.LoadFromFile(asset(Constants::kObjectsConfigPath)) ||
        !game_.map_loader_.Load(asset("assets/maps/twinlane"), &game_.objects_database_, game_.state_.map)) {
        return false;
    }
    game_.LoadMapGraphics();
    game_.LoadRenderShaders();
    game_.RebuildMapObjectsFromSeeds();
    game_.InitializeCastlesFromSpawnPoints();
    game_.RebuildStaticRenderCaches();
    game_.state_.match.zone_enabled = false;
    game_.camera_.zoom = Constants::kCameraZoom;
    center_ = game_.state_.map.CellCenterWorld(openingCell);
    return game_.sprite_metadata_.IsLoaded() && Reload();
}

WaterMapPreview::~WaterMapPreview() {
    game_.UnloadRenderShaders();
    game_.UnloadMapGraphics();
}

bool WaterMapPreview::Reload() {
    return game_.map_water_.Load(WATER_SHADERS);
}

void WaterMapPreview::Draw(int width, const water::Settings& settings, float time) {
    auto& camera = game_.camera_;
    const auto& map = game_.state_.map;
    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) dragging_ = GetMouseX() < width;
    if (!IsMouseButtonDown(MOUSE_BUTTON_LEFT)) dragging_ = false;
    if (dragging_) {
        center_ = Vector2Subtract(center_, Vector2Scale(GetMouseDelta(), 1.0f / camera.zoom));
    }
    Vector2 move{float(IsKeyDown(KEY_RIGHT)) - float(IsKeyDown(KEY_LEFT)),
                 float(IsKeyDown(KEY_DOWN)) - float(IsKeyDown(KEY_UP))};
    center_ = Vector2Add(center_, Vector2Scale(Vector2Normalize(move), 360 * std::min(GetFrameTime(), 0.1f)));
    if (GetMouseX() < width) {
        camera.zoom = std::clamp(camera.zoom * std::exp2(GetMouseWheelMove() * 0.25f), 0.375f, 4.f);
    }
    if (IsKeyPressed(KEY_HOME)) {
        center_ = map.CellCenterWorld(openingCell);
        camera.zoom = Constants::kCameraZoom;
    }
    center_.x = std::clamp(center_.x, 0.0f, float(map.width * map.cell_size));
    center_.y = std::clamp(center_.y, 0.0f, float(map.height * map.cell_size));
    // RenderWorld centers on the whole window. Keep the focus centered on the uncovered portion.
    camera.target = {std::round(center_.x) + (GetScreenWidth() - width) * 0.5f / camera.zoom, std::round(center_.y)};
    game_.render_time_seconds_ = time;
    game_.map_water_.settings = settings;
    ClearBackground({12, 14, 18, 255});
    game_.RenderWorld();
}
