#pragma once

#include <vector>

#include "render/water_pipeline.h"
#include "render/water_floor.h"
#include "render/water_contacts.h"

namespace water {
class MapWater {
public:
    Settings settings{};
    WaterFloor floor;
    Contacts contacts;
    std::vector<Contacts::Shadow> shadows;
    bool Load(const std::string& directory);
    void Unload();
    // Prepare outside the world framebuffer. A failed pass falls back to atlas tiles.
    void Prepare(const Camera2D& camera, int width, int height, float time, const WaterFloorGrid& grid);
    void Invalidate() { cachedFrame_ = false; }
    bool Ready() const { return output_.id != 0; }
    void Draw(Rectangle bounds) const;

private:
    bool cachedFrame_ = false;
    Pipeline pipeline_;
    WaterFloorGrid cached_grid_;
    RenderTexture output_{};
    Vector2 origin_{};
    float pitch_ = 1;
};
}  // namespace water
