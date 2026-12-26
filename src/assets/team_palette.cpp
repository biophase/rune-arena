#include "assets/team_palette.h"

TeamPalette::TeamPalette(const std::string& path, int team_count, int source_team) {
    if (source_team < 0 || source_team >= team_count) return;
    Image map = LoadImage(path.c_str());
    if (!map.data || map.width < team_count) {
        TraceLog(LOG_WARNING, "Invalid team palette: %s", path.c_str());
        UnloadImage(map);
        return;
    }

    replacements_.resize(team_count);
    for (int y = 0; y < map.height; ++y) {
        const Color from = GetImageColor(map, source_team, y);
        if (!from.a) continue;
        for (int team = 0; team < team_count; ++team) {
            if (team == source_team) continue;
            const Color to = GetImageColor(map, team, y);
            if (to.a) replacements_[team][ColorToInt(from)] = to;
        }
    }
    UnloadImage(map);
}

Image TeamPalette::Remap(const Image& source, int team) const {
    if (!source.data || team < 0 || team >= TeamCount() || replacements_[team].empty()) return {};
    const auto& colors = replacements_[team];
    Image copy = ImageCopy(source);
    if (!copy.data) return {};
    ImageFormat(&copy, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
    auto* pixels = static_cast<Color*>(copy.data);
    for (int i = 0; i < copy.width * copy.height; ++i) {
        if (!pixels[i].a) continue;
        const auto it = colors.find(ColorToInt(pixels[i]));
        if (it != colors.end()) pixels[i] = it->second;
    }
    return copy;
}

void TeamTextureVariants::Load(const Image& source, const TeamPalette& palette) {
    Unload();
    textures_.resize(palette.TeamCount());
    for (int team = 0; team < palette.TeamCount(); ++team) {
        Image variant = palette.Remap(source, team);
        if (!variant.data) continue;
        textures_[team] = LoadTextureFromImage(variant);
        UnloadImage(variant);
        if (textures_[team].id) SetTextureFilter(textures_[team], TEXTURE_FILTER_POINT);
    }
}

void TeamTextureVariants::Unload() {
    for (Texture2D texture : textures_) {
        if (texture.id) UnloadTexture(texture);
    }
    textures_.clear();
}

const Texture2D& TeamTextureVariants::Get(int team, const Texture2D& original) const {
    if (team >= 0 && team < static_cast<int>(textures_.size()) && textures_[team].id) return textures_[team];
    return original;
}
