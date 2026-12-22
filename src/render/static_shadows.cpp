#include "render/static_shadows.h"

#include <algorithm>
#include <cmath>

#include "core/constants.h"

namespace {
constexpr int cell = Constants::kRuneCellSize;
constexpr int slot = 128, columns = 4;
constexpr int margin = 4; // Space for wind, refraction and soft edges.

// Project each opaque row towards the same sun direction as the water plants.
// A short vertical span gives round bases some thickness even on tiny props.
Image Project(Image art, Vector2& offset, bool tree) {
    const Rectangle bounds = GetImageAlphaBorder(art, .5f);
    if (bounds.width <= 0) return {};
    const int radius = std::clamp(int(bounds.width / 6), 2, 12);
    const int foot = tree ? int(cell/2 - offset.y) : int(bounds.y + bounds.height) - radius;

    Image mask = GenImageColor(art.width + art.height, art.height + margin, BLANK);
    for (int y = int(bounds.y); y < bounds.y + bounds.height; ++y) {
        const int elevation = std::max(0, foot - y);
        const int shift = int(std::round(elevation * .51f));
        const int row = foot - int(std::round(elevation * .30f));
        // Treat each continuous run as a rounded cross-section. The tree
        // already has a broad canopy, so preserve the gaps between branches.
        const auto opaque = [&](int x) {
            const Color c = GetImageColor(art, x, y);
            // Ignore the guide marks hidden by the tree composite shader.
            return c.a >= 128 && !(tree && c.r > 249 && c.g < 6 && c.b < 6);
        };
        const int right = int(bounds.x + bounds.width);
        for (int x = int(bounds.x); x < right;) {
            if (!opaque(x)) { ++x; continue; }
            const int start = x;
            while (x < right && opaque(x)) ++x;
            const float half = (x - start) * .5f;
            for (int u = start; u < x; ++u) {
                const float t = (u - start + .5f) / half - 1.f;
                const int depth = tree ? 1 : int(std::round(std::min(half*.5f, 10.f) * std::sqrt(1.f-t*t)));
                ImageDrawRectangle(&mask, u + shift, row - depth, 1, 2 * depth + 1, BLACK);
            }
        }
    }
    const Rectangle trim = GetImageAlphaBorder(mask, .5f);
    Image result{};
    if (trim.width > 0 && trim.width <= slot - 2*margin && trim.height <= slot - 2*margin) {
        result = ImageFromImage(mask, trim);
        offset.x += trim.x;
        offset.y += trim.y;
    }
    UnloadImage(mask);
    return result;
}

Image TreeArt(const ModularCharacterAsset& tree) {
    Image art = GenImageColor(slot, slot, BLANK);
    for (auto layer : {"canopy_background", "trunk", "canopy_foreground"}) {
        const auto* texture = tree.GetLayerTexture(layer);
        if (!texture || !tree.HasTag(layer, "tree")) {
            UnloadImage(art);
            return {};
        }
        Image sheet = LoadImageFromTexture(*texture);
        if (!sheet.data) {
            UnloadImage(art);
            return {};
        }
        ImageDraw(&art, sheet, tree.GetFrame(layer, "tree", 0), {0,0,slot,slot}, WHITE);
        UnloadImage(sheet);
    }
    return art;
}
} // namespace

bool StaticShadows::Eligible(const ObjectPrototype& asset) {
    return asset.casts_shadow && !asset.flat_render && asset.water_contact == WaterContact::None &&
           (asset.type == ObjectType::Decoration || asset.type == ObjectType::Destructible);
}

void StaticShadows::Load(const ObjectsDatabase& objects, const SpriteMetadataLoader& base,
                           const SpriteMetadataLoader& tall, const SpriteMetadataLoader& large,
                           const ModularCharacterAsset& tree, Vector2 tree_anchor) {
    Unload();
    const auto& assets = objects.All();
    const int count = int(std::count_if(assets.begin(), assets.end(), Eligible));
    if (!count) return;
    Image atlas = GenImageColor(columns * slot, ((count + columns - 1)/columns)*slot, BLANK);
    std::unordered_map<unsigned int, Image> sheets;
    for (const auto& asset : assets) {
        if (!Eligible(asset)) continue;
        const bool is_tree = asset.id == "tree_1";
        Vector2 offset{};
        Image art{};
        if (is_tree) {
            art = TreeArt(tree);
            offset = {-tree_anchor.x, -tree_anchor.y};
        } else {
            const auto& sheet = asset.sprite_sheet == SpriteSheetType::Large128x128 ? large :
                                asset.sprite_sheet == SpriteSheetType::Tall32x64 ? tall : base;
            if (!sheet.IsLoaded() || !sheet.HasAnimation(asset.idle_animation)) continue;
            const auto texture = sheet.GetTexture();
            auto& image = sheets[texture.id];
            if (!image.data) image = LoadImageFromTexture(texture);
            if (!image.data) continue;
            art = ImageFromImage(image, sheet.GetFrame(asset.idle_animation, "default", 0));
            offset = {float(asset.sprite_offset_x), float(asset.sprite_offset_y + cell - art.height)};
            if (asset.sprite_anchor == MapObjectSpriteAnchor::CellCenter) {
                offset.x += (cell - art.width) * .5f;
                offset.y += (art.height - cell) * .5f;
            }
        }
        if (!art.data) continue;
        Image mask = Project(art, offset, is_tree);
        UnloadImage(art);
        if (!mask.data) {
            TraceLog(LOG_WARNING, "Skipping unsupported shadow silhouette: %s", asset.id.c_str());
            continue;
        }
        const int i = int(frames_.size());
        const Rectangle rect{float(i%columns*slot + margin), float(i/columns*slot + margin),
                             float(mask.width), float(mask.height)};
        ImageDraw(&atlas, mask, {0,0,rect.width,rect.height}, rect, WHITE);
        frames_[asset.id] = {rect, offset};
        UnloadImage(mask);
    }
    for (auto& pair : sheets) UnloadImage(pair.second);
    if (!frames_.empty()) atlas_ = LoadTextureFromImage(atlas);
    UnloadImage(atlas);
    enabled_ = atlas_.id != 0;
    if (!enabled_) Unload();
}

bool StaticShadows::Get(const ObjectPrototype& asset, GridCoord p, Rectangle& src, Rectangle& dst) const {
    if (!enabled_) return false;
    const auto it = frames_.find(asset.id);
    if (it == frames_.end()) return false;
    const auto& f = it->second;
    src = {f.src.x-margin, f.src.y-margin, f.src.width+2*margin, f.src.height+2*margin};
    dst = {p.x*cell + f.offset.x-margin, p.y*cell + f.offset.y-margin, src.width, src.height};
    return true;
}

void StaticShadows::Unload() {
    if (atlas_.id) UnloadTexture(atlas_);
    atlas_ = {};
    enabled_ = false;
    frames_.clear();
}
