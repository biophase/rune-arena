#pragma once

#include <algorithm>
#include <cmath>
#include <rlgl.h>

#include "assets/modular_character_asset.h"
#include "game/terrain.h"

namespace water {

// Each corner of a rendered quad samples the center of one depth block.
// The tag indexes masks, not time. Aseprite may repack the rectangles at export.
class WaterFloor {
public:
    bool Load(const std::string& path) {
        Unload();
        if (!asset_.LoadLayer("base", path)) return false;
        const auto* tag = asset_.FindTag("base", "water_floor");
        if (!tag || tag->frames.size() != 16 ||
            std::any_of(tag->frames.begin(), tag->frames.end(), [](Rectangle r) {
                return r.width != WaterFloorGrid::pixels || r.height != WaterFloorGrid::pixels;
            })) {
            TraceLog(LOG_WARNING, "Expected 16 water_floor frames of %dx%d in %s",
                     WaterFloorGrid::pixels, WaterFloorGrid::pixels, path.c_str());
            Unload();
            return false;
        }
        // All three samplers share the base UVs, including at clipped map edges.
        const auto prefix = path.substr(0, path.rfind("base.json"));
        const auto* base = asset_.GetLayerTexture("base");
        const auto aligned = [&](const std::string& layer) {
            if (!asset_.LoadLayer(layer, prefix + layer + ".json")) return false;
            const auto* texture = asset_.GetLayerTexture(layer);
            const auto* map = asset_.FindTag(layer, "water_floor");
            return texture && texture->width == base->width && texture->height == base->height && map &&
                std::equal(tag->frames.begin(), tag->frames.end(), map->frames.begin(), map->frames.end(),
                    [](Rectangle a, Rectangle b) {
                        return a.x == b.x && a.y == b.y && a.width == b.width && a.height == b.height;
                    });
        };
        has_material_ = aligned("normal") && aligned("depth");
        if (!has_material_) TraceLog(LOG_WARNING, "Missing or misaligned water maps for %s, using base only", path.c_str());
        return true;
    }

    void Unload() { asset_.Unload(); has_material_ = false; }
    bool HasMaterial() const { return has_material_; }
    bool Active(const WaterFloorGrid& grid) const { return !grid.deep.empty() && asset_.IsLoaded(); }

    void Preview(Rectangle dst) const {
        if (const auto* tag = asset_.FindTag("base", "water_floor")) {
            DrawTexturePro(*asset_.GetLayerTexture("base"), tag->frames[3], dst, {}, 0, WHITE);
        }
    }

    // Clip to the view and optionally map world coordinates into the water render target.
    void Draw(const WaterFloorGrid& grid, Rectangle view, Vector2 origin = {}, float scale = 1,
              Shader shader = {}, Texture occlusion = {}) const {
        constexpr float size = WaterFloorGrid::pixels;
        const auto& frames = asset_.FindTag("base", "water_floor")->frames;
        const auto texture = *asset_.GetLayerTexture("base");
        const bool bind_maps = shader.id && has_material_;
        const auto bind = [&] {
            if (occlusion.id) SetShaderValueTexture(shader, GetShaderLocation(shader, "uOcclusion"), occlusion);
            if (!bind_maps) return;
            SetShaderValueTexture(shader, GetShaderLocation(shader, "uNormal"), *asset_.GetLayerTexture("normal"));
            SetShaderValueTexture(shader, GetShaderLocation(shader, "uDepth"), *asset_.GetLayerTexture("depth"));
        };
        if (bind_maps || occlusion.id) bind();
        const int x0 = int(std::floor(view.x / size - .5f)), y0 = int(std::floor(view.y / size - .5f));
        for (int y = y0; (y + .5f) * size < view.y + view.height; ++y) {
            for (int x = x0; (x + .5f) * size < view.x + view.width; ++x) {
                const Rectangle quad{(x + .5f) * size, (y + .5f) * size, size, size};
                const auto clip = GetCollisionRec(quad, view);
                const auto frame = frames[grid.Mask(x, y)];
                // At fractional zoom a sample on the boundary can read the next atlas frame.
                // Inset the whole frame before clipping so camera movement doesn't change its UVs.
                constexpr float inset = Constants::kAtlasSampleInsetPixels;
                constexpr float ratio = (size - 2 * inset) / size;
                const Rectangle src{frame.x + inset + (clip.x - quad.x) * ratio,
                                    frame.y + inset + (clip.y - quad.y) * ratio,
                                    clip.width * ratio, clip.height * ratio};
                const Rectangle dst{(clip.x - origin.x) * scale, (clip.y - origin.y) * scale,
                                    clip.width * scale, clip.height * scale};
                // Raylib clears additional samplers on a batch flush at extreme zoom-out.
                if ((bind_maps || occlusion.id) && rlCheckRenderBatchLimit(8)) bind();
                DrawTexturePro(texture, src, dst, {}, 0, WHITE);
            }
        }
    }

private:
    ModularCharacterAsset asset_;
    bool has_material_ = false;
};
}  // namespace water
