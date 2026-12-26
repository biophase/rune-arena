#include "ui/menu_logo.h"

#include <algorithm>
#include <cmath>
#include <rlgl.h>

namespace {
constexpr int kPoses = 6;
constexpr int kBloomRadius = 15;

void Blur(RenderTexture2D target, Texture2D input, Shader shader, Texture2D sharp, float strength) {
    BeginTextureMode(target);
    ClearBackground(BLANK);
    BeginShaderMode(shader);
    const int vertical = sharp.id != 0;
    SetShaderValue(shader, GetShaderLocation(shader, "vertical"), &vertical, SHADER_UNIFORM_INT);
    SetShaderValue(shader, GetShaderLocation(shader, "strength"), &strength, SHADER_UNIFORM_FLOAT);
    if (vertical) SetShaderValueTexture(shader, GetShaderLocation(shader, "sharp"), sharp);
    DrawTextureRec(input, {0, 0, float(input.width), -float(input.height)}, {}, WHITE);
    EndShaderMode();
    EndTextureMode();
}
}  // namespace

void MenuLogo::Load(const std::string& white, const std::string& elemental, const std::string& glitch_shader,
                    const std::string& bloom_shader, LogoSettings settings) {
    Unload();
    settings_ = settings;
    white_ = LoadTexture(white.c_str());
    if (!white_.id) return;
    SetTextureFilter(white_, TEXTURE_FILTER_POINT);
    Texture2D runes = LoadTexture(elemental.c_str());
    if (!runes.id || runes.width != white_.width || runes.height != white_.height) {
        if (runes.id) UnloadTexture(runes);
        return;
    }
    SetTextureFilter(runes, TEXTURE_FILTER_POINT);
    Shader glitch = LoadShader(nullptr, glitch_shader.c_str());
    if (IsShaderValid(glitch) && glitch.id != rlGetShaderIdDefault()) {
        // Leave the full blur kernel beyond even the most displaced texel.
        const int offset = std::max(0, settings.max_offset);
        const int pad = offset + kBloomRadius;
        const int w = white_.width + 2 * pad, h = white_.height + 2 * pad;
        const Vector3 tear{float(std::max(1, settings.slice_height)), float(offset), std::max(.01f, settings.exponent)};
        poses_ = LoadRenderTexture(w, h * kPoses);
        if (!IsRenderTextureValid(poses_)) {
            UnloadRenderTexture(poses_);
            poses_ = {};
            UnloadShader(glitch);
            UnloadTexture(runes);
            return;
        }
        BeginBlendMode(BLEND_ALPHA_PREMULTIPLY);
        BeginTextureMode(poses_);
        ClearBackground(BLANK);
        SetShaderValue(glitch, GetShaderLocation(glitch, "tear"), &tear, SHADER_UNIFORM_VEC3);
        SetShaderValue(glitch, GetShaderLocation(glitch, "padding"), &pad, SHADER_UNIFORM_INT);
        for (int i = 0; i < kPoses; ++i) {
            BeginShaderMode(glitch);
            SetShaderValue(glitch, GetShaderLocation(glitch, "pose"), &i, SHADER_UNIFORM_INT);
            SetShaderValueTexture(glitch, GetShaderLocation(glitch, "elemental"), runes);
            DrawTexturePro(white_, {0, 0, float(white_.width), float(white_.height)},
                           {0, float(i * h), float(w), float(h)}, {}, 0, WHITE);
            EndShaderMode();
        }
        EndTextureMode();
        if (settings.bloom > 0) {
            Shader bloom = LoadShader(nullptr, bloom_shader.c_str());
            if (IsShaderValid(bloom) && bloom.id != rlGetShaderIdDefault()) {
                auto temp = LoadRenderTexture(w, h * kPoses);
                auto result = LoadRenderTexture(w, h * kPoses);
                if (IsRenderTextureValid(temp) && IsRenderTextureValid(result)) {
                    Blur(temp, poses_.texture, bloom, {}, settings.bloom);
                    Blur(result, temp.texture, bloom, poses_.texture, settings.bloom);
                    std::swap(poses_, result);
                }
                UnloadRenderTexture(temp);
                UnloadRenderTexture(result);
            }
            UnloadShader(bloom);
        }
        EndBlendMode();
        SetTextureFilter(poses_.texture, TEXTURE_FILTER_POINT);
    }
    UnloadShader(glitch);
    UnloadTexture(runes);
}

void MenuLogo::Unload() {
    if (poses_.id) UnloadRenderTexture(poses_);
    if (white_.id) UnloadTexture(white_);
    poses_ = {};
    white_ = {};
    Restart();
}

int MenuLogo::PoseAt(int64_t now) {
    const auto idle = [&] {
        const int low = std::max(0, settings_.idle_min_ms);
        return settings_.randomize_idle ? GetRandomValue(low, std::max(low, settings_.idle_max_ms))
                                        : std::max(0, settings_.idle_ms);
    };
    if (cycle_start_ms_ < 0) {
        cycle_start_ms_ = now;
        idle_ms_ = idle();
    }
    const int64_t frame = std::max(1, settings_.glitch_ms);
    const int64_t hold = std::max(0, settings_.rune_ms);
    const int64_t active = 4 * frame + hold;
    while (now - cycle_start_ms_ >= idle_ms_ + active) {
        cycle_start_ms_ += idle_ms_ + active;
        idle_ms_ = idle();
    }
    // White, two steps toward runes, runes, two steps back to white.
    int64_t elapsed = now - cycle_start_ms_ - idle_ms_;
    if (elapsed < 0) return 0;
    if (elapsed < 2 * frame) return 1 + int(elapsed / frame);
    elapsed -= 2 * frame + hold;
    if (elapsed < 0) return 3;
    return 4 + int(elapsed / frame);
}

void MenuLogo::Draw(int center_x, int center_y, double seconds, float layout_scale) {
    if (!white_.id) {
        const int font = std::max(10, int(std::lround(120 * layout_scale)));
        DrawText("OGAN", center_x - MeasureText("OGAN", font) / 2, center_y - font / 2, font, RAYWHITE);
        return;
    }
    const int pose = PoseAt(int64_t(seconds * 1000));
    // Four screen pixels per native texel at the reference resolution.
    const float scale = 4.f * layout_scale;
    const auto tex = poses_.id ? poses_.texture : white_;
    const int w = tex.width, h = poses_.id ? tex.height / kPoses : tex.height;
    const Rectangle src = poses_.id ? Rectangle{0, float((kPoses - 1 - pose) * h), float(w), -float(h)}
                                    : Rectangle{0, 0, float(w), float(h)};
    const float width = std::round(w * scale), height = std::round(h * scale);
    const Rectangle dst{std::round(center_x - width / 2), std::round(center_y - height / 2), width, height};
    if (poses_.id) BeginBlendMode(BLEND_ALPHA_PREMULTIPLY);
    DrawTexturePro(tex, src, dst, {}, 0, WHITE);
    if (poses_.id) EndBlendMode();
}
