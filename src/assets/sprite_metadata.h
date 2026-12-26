#pragma once

#include <string>
#include <unordered_map>
#include <vector>

#include <raylib.h>

#include "assets/team_palette.h"

enum class SpriteFrameLayer {
    Single,
    Background,
    Foreground,
    Water,
    Land,
};

struct SpriteFacingData {
    std::vector<Rectangle> frames;
    std::vector<Rectangle> frames_background;
    std::vector<Rectangle> frames_foreground;
    std::vector<Rectangle> frames_water;
    std::vector<Rectangle> frames_land;
    float fps = 1.0f;

    bool HasAnyFrames() const {
        return !frames.empty() || !frames_background.empty() || !frames_foreground.empty() || !frames_water.empty() ||
               !frames_land.empty();
    }
};

struct SpriteAnimationData {
    Color border_color = WHITE;
    std::unordered_map<std::string, SpriteFacingData> facings;
    std::unordered_map<int, SpriteFacingData> bitmask_variants;
    std::unordered_map<int, SpriteFacingData> dual_grid_variants;
};

class SpriteMetadataLoader {
  public:
    SpriteMetadataLoader() = default;
    ~SpriteMetadataLoader();

    bool LoadFromFile(const std::string& json_path, bool load_textures = true, const TeamPalette& palette = {});
    void Unload();

    bool IsLoaded() const;
    const Texture2D& GetTexture(bool use_mirrored = false) const;
    const Texture2D& GetTeamTexture(int team) const { return team_textures_.Get(team, texture_); }
    int GetCellWidth() const;
    int GetCellHeight() const;
    bool HasAnimation(const std::string& animation_name) const;
    Color RuneBorderColor(const std::string& animation_name) const;
    bool HasDualGridAnimation(const std::string& animation_name) const;
    bool HasBitmaskAnimation(const std::string& animation_name) const;
    Rectangle GetFrame(const std::string& animation_name, const std::string& facing, float time_seconds) const;
    Rectangle GetFrameByIndex(const std::string& animation_name, const std::string& facing, int frame_index) const;
    bool HasDualGridLayer(const std::string& animation_name, int mask, SpriteFrameLayer layer) const;
    bool GetDualGridFrame(const std::string& animation_name, int mask, float time_seconds, SpriteFrameLayer layer,
                          Rectangle& out_frame) const;
    bool HasBitmaskLayer(const std::string& animation_name, int bitmask, SpriteFrameLayer layer) const;
    bool GetBitmaskFrame(const std::string& animation_name, int bitmask, float time_seconds, SpriteFrameLayer layer,
                         Rectangle& out_frame) const;
    Rectangle GetMirroredFrameRect(const Rectangle& source_rect) const;
    bool GetAnimationStats(const std::string& animation_name, const std::string& facing, int& out_frame_count,
                           float& out_fps) const;

  private:
    const SpriteFacingData* ResolveFacing(const std::string& animation_name,
                                          const std::string& facing) const;
    const SpriteFacingData* ResolveDualGridVariant(const std::string& animation_name, int mask) const;
    const SpriteFacingData* ResolveBitmaskVariant(const std::string& animation_name, int bitmask) const;
    bool ResolveFrameFromData(const SpriteFacingData& frame_data, float time_seconds, SpriteFrameLayer layer,
                              Rectangle& out_frame) const;

    Texture2D texture_ = {};
    Texture2D mirrored_texture_ = {};
    TeamTextureVariants team_textures_;
    bool loaded_ = false;
    int cell_width_ = 32;
    int cell_height_ = 32;
    int num_columns_ = 0;
    std::unordered_map<std::string, SpriteAnimationData> animations_;
};
