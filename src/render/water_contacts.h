#pragma once

#include <functional>
#include <unordered_map>
#include <vector>
#include "assets/objects_database.h"
#include "game/terrain.h"
#include "assets/sprite_metadata.h"

namespace water {
constexpr float foamStrength = .29f, shadowOpacity = .26f, shadowOffset = 4.f;
void DrawSwayingPlant(Texture texture, Rectangle src, Rectangle dst, Color tint, float time,
                      float extra_bend = 0.f);

// The study and both map renderers build the same RGB distance/shadow field.
void StampPlant(Image field, WaterContact kind, Image art, int left, int top);

class Contacts {
public:
    bool Load(const std::string& shaders, const ObjectsDatabase& objects,
              const SpriteMetadataLoader& base, const SpriteMetadataLoader& tall);
    void Unload();
    bool Ready() const { return shader_.id && atlas_.id; }
    enum class Pass { Plants, Shore, Shadow, Occlusion };
    void Begin(float time, Pass pass = Pass::Plants) const;
    // Resolve shoreline geometry once for both the visible shadow and sunlight mask.
    struct Shadow {
        Texture texture;
        Rectangle src, dst;
        Vector2 origin{};
        Vector3 wind{};
        int masks[30]{};
        unsigned char occlusion = 0; // Zero for a dry silhouette.
    };
    Shadow PrepareShadow(Texture texture, Rectangle src, Rectangle dst, const ObjectPrototype& asset,
                         const std::function<TerrainCorners(int,int)>& corners) const;
    void DrawShadow(const Shadow& shadow, float time, Color tint,
                    const Vector4* reveals = nullptr, int count = 0) const;
    void DrawOcclusion(const std::vector<Shadow>& shadows, float time) const;
    void Shore(int mask, Rectangle dst) const;
    void Plant(const ObjectPrototype& plant, GridCoord cell, float time) const;
    void End() const;

private:
    struct Animation {
        std::vector<Rectangle> frames;
        float fps = 1;
    };
    void DrawSilhouette(const Shadow& shadow, Color tint) const;
    struct {
        int pass, foam, shadow, frame, origin, wind, masks, contacts;
        int revealCount, revealParams, revealData;
    } loc_{};
    Shader shader_{};
    Texture2D atlas_{};
    std::unordered_map<std::string, Animation> animations_;
};
} // namespace water
