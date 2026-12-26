#pragma once

#include <string>
#include <unordered_map>
#include <vector>

#include <raylib.h>

// Each palette row holds one exact RGBA swatch per team. The source team's
// texture is already available, so only other teams need replacements.
class TeamPalette {
  public:
    TeamPalette() = default;
    TeamPalette(const std::string& path, int team_count, int source_team);
    int TeamCount() const { return static_cast<int>(replacements_.size()); }
    // Caller owns the returned copy. An empty image means use the original.
    Image Remap(const Image& source, int team) const;

  private:
    std::vector<std::unordered_map<unsigned int, Color>> replacements_;
};

class TeamTextureVariants {
  public:
    void Load(const Image& source, const TeamPalette& palette);
    void Unload();
    const Texture2D& Get(int team, const Texture2D& original) const;

  private:
    std::vector<Texture2D> textures_;
};
