#include "plant_preview.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <vector>

#include <raymath.h>
#include <rlgl.h>

namespace {
constexpr int width = 320, height = 192;
struct Plant {
    const char* name;
    int x, y;  // Center of pad or foot of stem in world pixels.
};
constexpr Plant pond[] = {
    {"ribbon_grass", 52, 48}, {"ribbon_grass", 76, 57},
    {"hornwort", 177, 52}, {"curly_pondweed", 288, 147},
    {"eelgrass", 152, 166},
    {"frogbit", 217, 32}, {"water_lettuce", 242, 41},
    {"water_chestnut", 264, 31}, {"gold_duckweed", 232, 56},
    {"floating_pollen", 215, 54}, {"lime_duckweed", 253, 55},
    {"lily_pair", 97, 81}, {"lily_pad", 129, 64},
    {"rose_lotus", 169, 74}, {"white_lotus", 134, 93},
    {"lotus_bud", 104, 115}, {"lily_pad", 168, 104},
    {"red_azolla", 143, 119}, {"gold_duckweed", 155, 125},
    {"lime_duckweed", 172, 119}, {"floating_pollen", 122, 128},
    {"plume_reeds", 39, 114}, {"cattails", 61, 130},
    {"golden_sedge", 36, 140}, {"marsh_marigold", 78, 159},
    {"flowering_rush", 264, 106}, {"loosestrife", 284, 115},
    {"arrowhead", 241, 122}, {"water_iris", 218, 136},
    {"floating_pollen", 201, 145}, {"gold_duckweed", 211, 151},
    {"lime_duckweed", 226, 147}
};

} // namespace

bool PlantPreview::BuildPond(Texture2D& plants, Texture2D& mask, std::vector<Sprite>& sprites) {
    const auto root = std::filesystem::path(WATER_SHADERS).parent_path().parent_path();
    ObjectsDatabase objects;
    if (!objects.LoadFromFile((root / "objects.json").string())) return false;
    Image layer = GenImageColor(32*8, 64*((std::size(pond)+7)/8), BLANK);
    Image field = GenImageColor(width, height, {255,0,0,255});
    bool ok = true;
    for (const auto& plant : pond) {
        const auto* proto = objects.FindById(plant.name);
        if (!proto) { ok = false; break; }
        const auto kind = proto->water_contact;
        const char* size = kind == WaterContact::Tiny ? "16x16" :
                           proto->sprite_sheet == SpriteSheetType::Tall32x64 ? "32x64" : "32x32";
        const auto file = root / "water_plants_modular/exports" / (std::string("water_plants_") + size + "-plants.json");
        Image src = LoadAsepriteTile(file.string(), proto->idle_animation);
        if (!src.data) { ok = false; break; }
        const bool anchored = kind == WaterContact::Upright || kind == WaterContact::Bud || kind == WaterContact::Submerged;
        const int x = plant.x - src.width/2, y = plant.y - (anchored ? src.height-2 : src.height/2);
        const Rectangle box{0,0,float(src.width),float(src.height)};
        const int i = int(sprites.size());
        const Rectangle slot{float(i%8*32),float(i/8*64),box.width,box.height};
        ImageDraw(&layer, src, box, slot, WHITE);
        sprites.push_back({slot, {float(x),float(y),box.width,box.height}, kind == WaterContact::Upright});
        water::StampPlant(field, kind, src, x, y);
        UnloadImage(src);
    }
    if (ok) {
        plants = LoadTextureFromImage(layer);
        mask = LoadTextureFromImage(field);
        SetTextureFilter(plants, TEXTURE_FILTER_POINT);
        SetTextureFilter(mask, TEXTURE_FILTER_BILINEAR);
        SetTextureWrap(mask, TEXTURE_WRAP_CLAMP);
    }
    UnloadImage(layer);
    UnloadImage(field);
    return ok && plants.id && mask.id;
}

PlantPreview::~PlantPreview() {
    water_.Unload();
    UnloadTexture(plants_);
    UnloadTexture(mask_);
    UnloadRenderTexture(overlay_);
    if (contact_.id) UnloadShader(contact_);
}

bool PlantPreview::Reload() {
    if (!water_.Load(WATER_SHADERS)) return false;
    Shader shader = LoadShader(WATER_SHADERS "/plant_contact.vert", WATER_SHADERS "/plant_contact.frag");
    Texture2D plants{}, mask{};
    std::vector<Sprite> sprites;
    if (!IsShaderValid(shader) || shader.id == rlGetShaderIdDefault() || !BuildPond(plants, mask, sprites)) {
        if (shader.locs) UnloadShader(shader);
        UnloadTexture(plants);
        UnloadTexture(mask);
        return false;
    }
    if (contact_.id) UnloadShader(contact_);
    UnloadTexture(plants_);
    UnloadTexture(mask_);
    contact_ = shader;
    sprites_.swap(sprites);
    plants_ = plants;
    mask_ = mask;
    if (!overlay_.id) overlay_ = LoadRenderTexture(width, height);
    if (!IsRenderTextureValid(overlay_)) return false;
    SetTextureFilter(overlay_.texture, TEXTURE_FILTER_POINT);
    lastFoam_.x = -1;
    return true;
}

void PlantPreview::Draw(int screenWidth, const water::Settings& cfg, const PlantSettings& fx, float time) {
    const int screenHeight = GetScreenHeight();
    if (IsKeyPressed(KEY_HOME)) { zoom_ = 1; pan_ = {}; }
    if (GetMouseX() < screenWidth) {
        zoom_ = std::clamp(zoom_ * std::exp2(GetMouseWheelMove() * 0.25f), 1.f, 5.f);
    }
    const float zoom = zoom_ * std::min(float(screenWidth)/width, float(screenHeight)/height);
    if (GetMouseX() < screenWidth && IsMouseButtonDown(MOUSE_BUTTON_LEFT))
        pan_ = Vector2Subtract(pan_, Vector2Scale(GetMouseDelta(), 1/zoom));
    const auto limit = [zoom](int size, int screen) { return std::max(0.f, (size-screen/zoom)*.5f); };
    const float dx = limit(width, screenWidth), dy = limit(height, screenHeight);
    pan_ = Vector2Clamp(pan_, {-dx,-dy}, {dx,dy});
    Camera2D camera{{screenWidth*.5f,screenHeight*.5f}, {width*.5f+pan_.x,height*.5f+pan_.y}, 0, zoom};
    water_.settings = cfg;
    water_.Prepare(camera, screenWidth, screenHeight, time, {});
    // Evaluate at sprite resolution, independent of display size and zoom.
    const bool showEffects = !IsKeyDown(KEY_B) && (fx.foam || fx.shadows);
    const Vector3 foam{cfg.SampleTime(time) * fx.speed + fx.timeOffset, fx.foam ? fx.brightness : 0.f, fx.spread};
    const Vector3 shadow{fx.shadows ? fx.opacity : 0.f, fx.offset, fx.refraction};
    if (showEffects && (!Vector3Equals(foam, lastFoam_) || !Vector3Equals(shadow, lastShadow_))) {
        BeginTextureMode(overlay_);
        SetShaderValue(contact_, GetShaderLocation(contact_, "uFoam"), &foam, SHADER_UNIFORM_VEC3);
        SetShaderValue(contact_, GetShaderLocation(contact_, "uShadow"), &shadow, SHADER_UNIFORM_VEC3);
        BeginShaderMode(contact_);
        rlDisableColorBlend(); // Preserve straight alpha for compositing over the water.
        DrawTexture(mask_, 0, 0, WHITE);
        EndShaderMode();
        rlEnableColorBlend();
        EndTextureMode();
        lastFoam_ = foam;
        lastShadow_ = shadow;
    }
    ClearBackground({15,25,36,255});
    BeginMode2D(camera);
    const auto topLeft = GetScreenToWorld2D({}, camera);
    water_.Draw({topLeft.x, topLeft.y, screenWidth/zoom, screenHeight/zoom});
    if (showEffects) DrawTextureRec(overlay_.texture, {0,0,width,-height}, {}, WHITE);
    for (const auto& sprite : sprites_) {
        if (sprite.sways && !IsKeyDown(KEY_B))
            water::DrawSwayingPlant(plants_, sprite.src, sprite.dst, WHITE, time);
        else
            DrawTexturePro(plants_, sprite.src, sprite.dst, {}, 0, WHITE);
    }
    EndMode2D();
}
