#pragma once

#include "render/map_water.h"

struct PlantSettings {
    bool foam = true, shadows = true;
    float brightness = water::foamStrength, spread = 1.0f, speed = 1.0f, timeOffset = 0;
    float opacity = water::shadowOpacity, offset = water::shadowOffset, refraction = 1.0f;
};

class PlantPreview {
public:
    ~PlantPreview();
    bool Reload();
    void Draw(int width, const water::Settings& water, const PlantSettings& effects, float time);

private:
    water::MapWater water_;
    struct Sprite { Rectangle src, dst; bool sways; };
    std::vector<Sprite> sprites_;
    bool BuildPond(Texture2D& plants, Texture2D& mask, std::vector<Sprite>& sprites);
    Texture2D plants_{}, mask_{};
    Shader contact_{};
    RenderTexture overlay_{};
    Vector3 lastFoam_{-1,0,0}, lastShadow_{};
    Vector2 pan_{};
    float zoom_ = 1;
};
