#include "render/map_water.h"
#include "core/constants.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace water {
bool MapWater::Load(const std::string& directory) {
    return pipeline_.Reload(directory, directory + "/water.vert");
}

void MapWater::Unload() {
    cachedFrame_ = false;
    pipeline_.Release();
    UnloadRenderTexture(output_);
    output_ = {};
}

void MapWater::Prepare(const Camera2D& camera, int width, int height, float time, const WaterFloorGrid& grid) {
    if (!pipeline_.Ready() || camera.zoom <= 0 || width <= 0 || height <= 0) return;

    // Keep pixels fixed on the map. Cap the lobby preview at one texel per output pixel.
    time = settings.SampleTime(time);
    const float pitch = std::max(settings.pixelSize / studyPixelsPerWorldPixel, 1.0f / camera.zoom);
    const int blurBorder = std::max(4, int(std::ceil(4.0f / pitch)));
    const Vector2 topLeft = GetScreenToWorld2D({}, camera);
    const float worldWidth = width / camera.zoom;
    const float worldHeight = height / camera.zoom;
    // Keep an extra strip for camera travel between updates. If the view escapes
    // the cached area (e.g. teleport), redraw at the same sampled animation time.
    const int travel = settings.updateFps > 0
        ? int(std::ceil(Constants::kPlayerMaxSpeed / (pitch * settings.updateFps))) : 0;
    const int border = blurBorder + travel;
    const int w = int(std::ceil(worldWidth / pitch)) + 2 * border + 1;
    const int h = int(std::ceil(worldHeight / pitch)) + 2 * border + 1;
    if (cachedFrame_ && pitch == pitch_ && output_.texture.width == w && output_.texture.height == h &&
        pipeline_.MatchesFrame(time, settings) && cached_grid_.width == grid.width && cached_grid_.deep == grid.deep &&
        topLeft.x >= origin_.x + blurBorder * pitch && topLeft.y >= origin_.y + blurBorder * pitch &&
        topLeft.x + worldWidth <= origin_.x + (w - blurBorder) * pitch &&
        topLeft.y + worldHeight <= origin_.y + (h - blurBorder) * pitch) return;

    cached_grid_ = grid;
    pitch_ = pitch;
    const float x = std::floor(topLeft.x / pitch_) - border;
    const float y = std::floor(topLeft.y / pitch_) - border;
    origin_ = {x * pitch_, y * pitch_};

    try {
        if (output_.texture.width != w || output_.texture.height != h) {
            UnloadRenderTexture(output_);
            output_ = LoadRenderTexture(w, h);
            if (!IsRenderTextureValid(output_)) throw std::runtime_error("invalid water target");
            SetTextureFilter(output_.texture, TEXTURE_FILTER_POINT);
        }
        const int samples = settings.half ? 1 : 2;
        const float strength = settings.bloom ? settings.bloomStrength : 0.0f;
        Texture occlusion{};
        Vector3 maskUV{};
        if (settings.shadowCaustics && settings.gain > 0 &&
            std::any_of(shadows.begin(), shadows.end(), [](const auto& s) { return s.occlusion != 0; })) {
            const auto mask = pipeline_.ShadowTarget(w * samples, h * samples);
            occlusion = mask.texture;
            // Keep the mask registered to the cached world grid even at odd half-res sizes.
            const float scale = .5f * samples / pitch_;
            BeginTextureMode(mask);
            ClearBackground(BLANK);
            BeginMode2D({{}, origin_, 0, scale});
            contacts.DrawOcclusion(shadows, time);
            EndMode2D();
            EndTextureMode();
            maskUV = {.5f / occlusion.width, .5f / occlusion.height,
                      1.f - (.5f * h * samples) / occlusion.height};
        }
        const Shader surface = pipeline_.Begin(w * samples, h * samples, settings, time);
        SetShaderValue(surface, GetShaderLocation(surface, "uOcclusionUV"), &maskUV, SHADER_UNIFORM_VEC3);
        const float spacing = pitch_ * unitsPerWorldPixel;
        const Vector3 world_grid{x * spacing, y * spacing, spacing / samples};
        SetShaderValue(surface, GetShaderLocation(surface, "uWorldGrid"), &world_grid, SHADER_UNIFORM_VEC3);
        const int use_floor = floor.Active(cached_grid_);
        const int use_maps = use_floor && floor.HasMaterial();
        SetShaderValue(surface, GetShaderLocation(surface, "uWaterFloor"), &use_floor, SHADER_UNIFORM_INT);
        SetShaderValue(surface, GetShaderLocation(surface, "uFloorMaps"), &use_maps, SHADER_UNIFORM_INT);
        BeginShaderMode(surface);
        const auto bindOcclusion = [&] {
            if (occlusion.id) SetShaderValueTexture(surface, GetShaderLocation(surface, "uOcclusion"), occlusion);
        };
        if (!use_floor) bindOcclusion();
        const Texture2D tile = pipeline_.BaseTile();
        const auto drawQuad = [&](int x, int y, int width, int height) {
            if (tile.id) {
                DrawTexturePro(tile, {0, 0, float(tile.width), float(tile.height)},
                               {float(x), float(y), float(width), float(height)}, {}, 0, WHITE);
            } else {
                DrawRectangle(x, y, width, height, WHITE);
            }
        };
        if (use_floor) {
            floor.Draw(cached_grid_, {origin_.x, origin_.y, w * pitch_, h * pitch_}, origin_, samples / pitch_, surface, occlusion);
        } else if (settings.waves) {
            // Subdivide only for the study's wave preview. Project vertically to preserve shorelines.
            const int step = std::max(1, int(0.32f * samples / spacing));
            // Align vertices to the same grid when the camera moves.
            const auto first = [=](float origin) { return -((int(origin) * samples % step + step) % step); };
            for (int j = first(y); j < h * samples; j += step) {
                for (int i = first(x); i < w * samples; i += step) {
                    if (occlusion.id && rlCheckRenderBatchLimit(8)) bindOcclusion();
                    drawQuad(i, j, step, step);
                }
            }
        } else {
            drawQuad(0, 0, w * samples, h * samples);
        }
        EndShaderMode();
        pipeline_.End(strength, samples / settings.pixelSize);

        BeginTextureMode(output_);
        pipeline_.Composite(w, h, 1, strength, {x, -y - h});
        EndTextureMode();
        cachedFrame_ = true;
    } catch (const std::runtime_error& error) {
        TraceLog(LOG_WARNING, "Using atlas water: %s", error.what());
        Unload();
    }
}

void MapWater::Draw(Rectangle bounds) const {
    const Rectangle view{origin_.x, origin_.y, output_.texture.width * pitch_, output_.texture.height * pitch_};
    const Rectangle dst = GetCollisionRec(view, bounds);
    if (dst.width <= 0 || dst.height <= 0) return;
    const Rectangle src{(dst.x - view.x) / pitch_, (view.y + view.height - dst.y - dst.height) / pitch_,
                        dst.width / pitch_, -dst.height / pitch_};
    DrawTexturePro(output_.texture, src, dst, {}, 0, WHITE);
}
}  // namespace water
