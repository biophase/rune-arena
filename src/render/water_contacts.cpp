#include "render/water_contacts.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <rlgl.h>

namespace water {
namespace {
// Padded slots leave space for the projected shadow and the shader's blur.
constexpr int slot = 96, columns = 8, cell = 32, pad = (slot - cell)/2;
constexpr float waterShadowDrop = 16.f;
constexpr Color empty{255,0,0,255};

Rectangle region(int i, int margin) {
    return {float((i%columns)*slot + margin), float((i/columns)*slot + margin),
            float(slot - 2*margin), float(slot - 2*margin)};
}

unsigned char byte(float value) {
    return static_cast<unsigned char>(std::round(255 * std::clamp(value, 0.f, 1.f)));
}

void distanceBand(Image field, int x, int y, float strength, float vertical = 1.5f) {
    for (int dy = -5; dy <= 5; ++dy) {
        for (int dx = -8; dx <= 8; ++dx) {
            const int u = x + dx, v = y + dy;
            if (u < 0 || u >= field.width || v < 0 || v >= field.height) continue;
            auto& dst = static_cast<Color*>(field.data)[v * field.width + u];
            const auto distance = byte(std::sqrt(dx*dx + vertical*vertical*dy*dy) / 8.f);
            if (distance < dst.r) {
                dst.r = distance;
                dst.g = byte(strength);
            }
        }
    }
}

void stampShore(Image field, Image land, Image footprints, int index) {
    // The footprint follows the submerged base of the bank. Its far side
    // can sit behind the grass lip and its near side inside the painted shadow.
    const auto solid = [&](int x, int y) {
        return GetImageColor(footprints, (index%4)*cell + std::clamp(x,0,cell-1),
                             (index/4)*cell + std::clamp(y,0,cell-1)).a >= 128;
    };
    for (int y = 0; y < cell; ++y) {
        for (int x = 0; x < cell; ++x) {
            // Blue stores visible water for the shoreline and tree passes.
            auto& pixel = static_cast<Color*>(field.data)[(pad+y)*slot + pad+x];
            pixel.b = GetImageColor(land,x,y).a < 230 ? 255 : 0;
            if (!solid(x,y) || (solid(x-1,y) && solid(x+1,y) && solid(x,y-1) && solid(x,y+1))) continue;
            distanceBand(field, pad+x, pad+y, 1.f, 1.1f);
        }
    }
}

void draw(Texture texture, Rectangle src, Rectangle dst) {
    constexpr float inset = .01f;
    src.x += inset; src.y += inset;
    src.width -= 2*inset; src.height -= 2*inset;
    DrawTexturePro(texture, src, dst, {}, 0, WHITE);
}
} // namespace

// Red stores distance to the nearest contact, green its strength. Blue is the
// projected silhouette, before the sun offset and water distortion are applied.
void StampPlant(Image field, WaterContact kind, Image image, int left, int top) {
    auto* mask = static_cast<Color*>(field.data);
    const int width = field.width, height = field.height;
    const auto solid = [&](int x, int y) {
        return x >= 0 && y >= 0 && x < image.width && y < image.height && GetImageColor(image, x, y).a >= 128;
    };
    const bool upright = kind == WaterContact::Upright;
    const bool tiny = kind == WaterContact::Tiny;
    const bool submerged = kind == WaterContact::Submerged;
    const auto bounds = GetImageAlphaBorder(image, .5f);
    const int foot = int(bounds.y + bounds.height) - 1;
    const float strength = tiny ? 0.28f : 1.f;
    for (int y = 0; y < image.height; ++y) {
        for (int x = 0; x < image.width; ++x) {
            if (!solid(x,y)) continue;
            const int wx = left + x, wy = top + y;
            // Follow the tree canopy projection up and right. Pads
            // keep their silhouette, submerged fronds stay close to the bed.
            const float elevation = upright || kind == WaterContact::Bud ? std::max(0, foot - y) : 0;
            const int sx = wx + int(std::round(elevation * 0.51f));
            const int sy = wy + int(std::round(elevation * 0.70f));
            if (sx >= 0 && sx < width && sy >= 0 && sy < height) {
                auto& shadow = mask[sy * width + sx].b;
                shadow = std::max(shadow, byte((submerged ? 0.36f : tiny ? 0.52f : 1.f) * (1 - elevation * .009f)));
            }
            if (submerged || (upright && y < foot - 3) || (kind == WaterContact::Bud && y < foot - 5) ||
                (kind == WaterContact::Bloom && y < image.height / 3)) continue;
            // Only silhouette edges need to seed the narrow distance band.
            if (solid(x-1,y) && solid(x+1,y) && solid(x,y-1) && solid(x,y+1)) continue;
            distanceBand(field, wx, wy, strength);
        }
    }
}

bool Contacts::Load(const std::string& shaders, const ObjectsDatabase& objects,
                    const SpriteMetadataLoader& base, const SpriteMetadataLoader& tall) {
    Unload();
    if (!base.IsLoaded() || !tall.IsLoaded()) return false;
    shader_ = LoadShader((shaders + "/plant_contact.vert").c_str(), (shaders + "/plant_contact.frag").c_str());
    if (!IsShaderValid(shader_) || shader_.id == rlGetShaderIdDefault()) {
        Unload();
        return false;
    }
    loc_.pass = GetShaderLocation(shader_, "uPass");
    loc_.foam = GetShaderLocation(shader_, "uFoam");
    loc_.shadow = GetShaderLocation(shader_, "uShadow");
    loc_.frame = GetShaderLocation(shader_, "uShadowFrame");
    loc_.origin = GetShaderLocation(shader_, "uOrigin");
    loc_.wind = GetShaderLocation(shader_, "uWind");
    loc_.masks = GetShaderLocation(shader_, "uMasks[0]");
    loc_.contacts = GetShaderLocation(shader_, "uContacts");
    loc_.revealCount = GetShaderLocation(shader_, "uRevealCount");
    loc_.revealParams = GetShaderLocation(shader_, "uRevealParams");
    loc_.revealData = GetShaderLocation(shader_, "uRevealData[0]");
    SetShaderValue(shader_, GetShaderLocation(shader_, "uWaterShadowDrop"), &waterShadowDrop, SHADER_UNIFORM_FLOAT);
    int slots = 16;
    for (const auto& plant : objects.All()) {
        if (plant.water_contact == WaterContact::None) continue;
        const auto& sheet = plant.sprite_sheet == SpriteSheetType::Tall32x64 ? tall : base;
        int count = 0;
        auto& anim = animations_[plant.id];
        if (!sheet.GetAnimationStats(plant.idle_animation, "default", count, anim.fps)) {
            TraceLog(LOG_WARNING, "Missing plant animation %s", plant.idle_animation.c_str());
            Unload();
            return false;
        }
        anim.frames.resize(count);
        slots += count;
    }

    const auto path = std::filesystem::path(shaders).parent_path().parent_path() /
                      "32x32_shore_modular/exports/32x32_shore-footprint.png";
    Image footprints = LoadImage(path.string().c_str());
    if (footprints.width != 4*cell || footprints.height != 4*cell) {
        TraceLog(LOG_WARNING, "Missing shoreline footprints. Run assets/build_modular.sh shore");
        UnloadImage(footprints);
        Unload();
        return false;
    }
    Image small = LoadImageFromTexture(base.GetTexture());
    Image large = LoadImageFromTexture(tall.GetTexture());
    if (!small.data || !large.data) {
        UnloadImage(footprints);
        UnloadImage(small);
        UnloadImage(large);
        Unload();
        return false;
    }
    Image atlas = GenImageColor(columns*slot, ((slots+columns-1)/columns)*slot, empty);
    Image field = GenImageColor(slot, slot, empty);
    const auto store = [&](int index) {
        ImageDraw(&atlas, field, {0,0,slot,slot}, region(index,0), WHITE);
        ImageClearBackground(&field, empty);
    };
    for (int i = 1; i < 15; ++i) {
        Rectangle r;
        if (!base.GetDualGridFrame("tile_grass", i, 0, SpriteFrameLayer::Land, r)) continue;
        Image land = ImageFromImage(small, r);
        stampShore(field, land, footprints, i);
        store(i);
        UnloadImage(land);
    }
    UnloadImage(footprints);
    // Exclude the painted foam and shadow in the legacy art from the
    // silhouettes. Keep the original texture intact if the atlas fails.
    std::vector<std::pair<Rectangle, Image>> cleaned;
    int index = 16;
    for (const auto& plant : objects.All()) {
        if (plant.water_contact == WaterContact::None) continue;
        const bool high = plant.sprite_sheet == SpriteSheetType::Tall32x64;
        const auto& sheet = high ? tall : base;
        auto& frames = animations_.at(plant.id).frames;
        for (int i = 0; i < int(frames.size()); ++i) {
            const auto rect = sheet.GetFrameByIndex(plant.idle_animation, "default", i);
            Image art = ImageFromImage(high ? large : small, rect);
            const bool legacy = plant.id == "reeds" || plant.id == "lilly_pad";
            if (legacy) {
                for (int y = 0; y < art.height; ++y) {
                    for (int x = 0; x < art.width; ++x) {
                        const auto c = GetImageColor(art,x,y);
                        if (c.a < 128 || (c.r > 180 && c.b > 150)) {
                            ImageDrawPixel(&art, x, y, BLANK);
                        }
                    }
                }
            }
            StampPlant(field, plant.water_contact, art, pad, pad + cell - art.height);
            store(index);
            frames[i] = region(index++, 8);
            if (legacy) cleaned.emplace_back(rect, art);
            else UnloadImage(art);
        }
    }
    atlas_ = LoadTextureFromImage(atlas);
    if (atlas_.id) {
        SetTextureFilter(atlas_, TEXTURE_FILTER_BILINEAR);
    }
    for (auto [rect, art] : cleaned) {
        if (atlas_.id) UpdateTextureRec(base.GetTexture(), rect, art.data);
        UnloadImage(art);
    }
    UnloadImage(atlas);
    UnloadImage(field);
    UnloadImage(small);
    UnloadImage(large);
    return Ready();
}

void Contacts::Unload() {
    if (shader_.locs) UnloadShader(shader_);
    if (atlas_.id) UnloadTexture(atlas_);
    shader_ = {};
    atlas_ = {};
    animations_.clear();
}

void Contacts::Begin(float time, Pass pass) const {
    const int mode = int(pass);
    SetShaderValue(shader_, loc_.pass, &mode, SHADER_UNIFORM_INT);
    const Vector3 foam{time,foamStrength,1}, shadow{shadowOpacity,shadowOffset,1};
    SetShaderValue(shader_, loc_.foam, &foam, SHADER_UNIFORM_VEC3);
    SetShaderValue(shader_, loc_.shadow, &shadow, SHADER_UNIFORM_VEC3);
    rlSetBlendFactorsSeparate(RL_SRC_ALPHA, RL_ONE_MINUS_SRC_ALPHA, RL_ONE, RL_ONE_MINUS_SRC_ALPHA,
                              RL_FUNC_ADD, RL_FUNC_ADD);
    BeginBlendMode(BLEND_CUSTOM_SEPARATE);
    BeginShaderMode(shader_);
}

void Contacts::Shore(int mask, Rectangle dst) const {
    if (mask > 0 && mask < 15) draw(atlas_, region(mask,pad), dst);
}

void Contacts::Plant(const ObjectPrototype& plant, GridCoord pos, float time) const {
    auto it = animations_.find(plant.id);
    if (it == animations_.end()) return;
    const auto& anim = it->second;
    const auto& src = anim.frames[int(time * anim.fps) % anim.frames.size()];
    const float x = float(pos.x * cell + plant.sprite_offset_x);
    const float y = float(pos.y * cell + plant.sprite_offset_y);
    draw(atlas_, src, {x + (cell-src.width)/2, y + (cell-src.height)/2, src.width, src.height});
}

Contacts::Shadow Contacts::PrepareShadow(Texture texture, Rectangle src, Rectangle dst,
                                         const ObjectPrototype& asset,
                                         const std::function<TerrainCorners(int,int)>& corners) const {
    Shadow shadow{texture, src, dst};
    if (!Ready() || dst.width > 4*cell || dst.height > 4*cell) return shadow;
    // Include the lowered shadow in the terrain lookup, even for an unaligned sprite.
    dst.height += waterShadowDrop;
    const int x0 = int(std::floor(dst.x/cell - .5f)), y0 = int(std::floor(dst.y/cell - .5f));
    const int cols = int(std::ceil((dst.x + dst.width)/cell - .5f)) - x0;
    const int rows = int(std::ceil((dst.y + dst.height)/cell - .5f)) - y0;
    bool wet = false;
    for (int y = 0; y < rows; ++y) {
        for (int x = 0; x < cols; ++x) {
            const auto c = corners(x0+x,y0+y);
            shadow.masks[y*5+x] = c.has_water ? c.TransitionMask() : 15;
            wet |= c.has_water;
        }
    }
    if (wet) {
        shadow.origin = {(x0+.5f)*cell, (y0+.5f)*cell};
        shadow.wind = {asset.wind_strength_pixels, Constants::kTreeWindSpeed * asset.wind_speed_multiplier,
                       asset.wind_gradient_start};
        // Leave 25% of direct light under foliage and 10% under solid objects.
        shadow.occlusion = asset.id == "tree_1" ? 191 : 230;
    }
    return shadow;
}

void Contacts::DrawShadow(const Shadow& shadow, float time, Color tint,
                          const Vector4* reveals, int count) const {
    if (!shadow.occlusion) {
        DrawTexturePro(shadow.texture, shadow.src, shadow.dst, {}, 0, tint);
        return;
    }
    Begin(time, Pass::Shadow);
    SetShaderValue(shader_, loc_.revealCount, &count, SHADER_UNIFORM_INT);
    if (count) {
        static_assert(Constants::kOccluderRevealMaxCircles == 8);
        const Vector2 params{float(GetScreenHeight()), Constants::kOccluderRevealInsideAlpha};
        SetShaderValue(shader_, loc_.revealParams, &params, SHADER_UNIFORM_VEC2);
        SetShaderValueV(shader_, loc_.revealData, reveals, SHADER_UNIFORM_VEC4, count);
    }
    DrawSilhouette(shadow, tint);
    End();
}

void Contacts::DrawOcclusion(const std::vector<Shadow>& shadows, float time) const {
    // All silhouettes share the same water clock and have no player reveal.
    Begin(time, Pass::Occlusion);
    const int count = 0;
    SetShaderValue(shader_, loc_.revealCount, &count, SHADER_UNIFORM_INT);
    for (const auto& shadow : shadows) {
        if (!shadow.occlusion) continue;
        DrawSilhouette(shadow, {255,255,255,shadow.occlusion});
        rlDrawRenderBatchActive(); // Commit the per-object uniforms before changing them.
    }
    End();
}

void Contacts::DrawSilhouette(const Shadow& shadow, Color tint) const {
    SetShaderValue(shader_, loc_.frame, &shadow.src, SHADER_UNIFORM_VEC4);
    SetShaderValue(shader_, loc_.origin, &shadow.origin, SHADER_UNIFORM_VEC2);
    SetShaderValue(shader_, loc_.wind, &shadow.wind, SHADER_UNIFORM_VEC3);
    SetShaderValueV(shader_, loc_.masks, shadow.masks, SHADER_UNIFORM_INT, 30);
    SetShaderValueTexture(shader_, loc_.contacts, atlas_);
    auto src = shadow.src;
    auto dst = shadow.dst;
    src.height += waterShadowDrop;
    dst.height += waterShadowDrop;
    DrawTexturePro(shadow.texture, src, dst, {}, 0, tint);
}

// Keep each row on the pixel grid. Consecutive rows with the same bend
// share a quad, so a two-pixel sway needs at most three batched quads.
void DrawSwayingPlant(Texture texture, Rectangle src, Rectangle dst, Color tint, float time, float extra_bend) {
    const float phase = dst.x*.034f + dst.y*.019f;
    const float wind = .76f*std::sin(time*1.35f + phase) + .24f*std::sin(time*2.1f + phase*1.7f);
    const float bend = wind * (dst.height > cell ? 2.2f : 1.15f) + extra_bend;
    const int rows = int(std::round(dst.height));
    // The tall sheets leave ~20 pixels clear above the tips.
    const float stem = rows > cell ? 39.f : std::clamp(rows - 6.f, 1.f, 26.f);
    int start = 0, offset = int(std::round(bend));
    for (int y = 1; y <= rows; ++y) {
        const float h = std::clamp((rows - 5.f - y)/stem, 0.f, 1.f);
        const int next = int(std::round(bend*h*h));
        if (next == offset && y < rows) continue;
        DrawTexturePro(texture, {src.x, src.y+src.height*start/rows, src.width, src.height*(y-start)/rows},
                       {dst.x+offset, dst.y+start, dst.width, float(y-start)}, {}, 0, tint);
        start = y;
        offset = next;
    }
}

void Contacts::End() const {
    EndShaderMode();
    EndBlendMode();
}
} // namespace water
