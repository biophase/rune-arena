#pragma once

#include <unordered_map>

#include "assets/modular_character_asset.h"
#include "assets/objects_database.h"
#include "assets/sprite_metadata.h"

// A single projection of the resting
// silhouette is shared by every map instance, including charging castles.
class StaticShadows {
public:
    static bool Eligible(const ObjectPrototype& asset);
    bool Enabled() const { return enabled_; }
    void Toggle() { if (atlas_.id) enabled_ = !enabled_; }
    void Load(const ObjectsDatabase& objects, const SpriteMetadataLoader& base,
                const SpriteMetadataLoader& tall, const SpriteMetadataLoader& large,
                const ModularCharacterAsset& tree, Vector2 tree_anchor);
    void Unload();
    bool Get(const ObjectPrototype& asset, GridCoord cell, Rectangle& src, Rectangle& dst) const;
    Texture2D Texture() const { return atlas_; }

private:
    struct Frame {
        Rectangle src;
        Vector2 offset;
    };
    bool enabled_ = false;
    Texture2D atlas_{};
    std::unordered_map<std::string, Frame> frames_;
};
