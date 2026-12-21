#pragma once

#include "render/water_pipeline.h"

namespace water {
class MapWater {
public:
    Settings settings{};
    bool Load(const std::string& directory);
    void Unload();
    // Prepare outside the world framebuffer. A failed pass falls back to atlas tiles.
    void Prepare(const Camera2D& camera, int width, int height, float time);
    bool Ready() const { return output_.id != 0; }
    void Draw(Rectangle bounds) const;

private:
    Pipeline pipeline_;
    RenderTexture output_{};
    Vector2 origin_{};
    float pitch_ = 1;
};
}  // namespace water
