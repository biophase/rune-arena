#include "render/water_pipeline.h"

#include "assets/modular_character_asset.h"

#include <rlgl.h>
#include <filesystem>
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <tuple>

namespace water {
namespace {
void uniform(Shader s, const char* name, float value) {
    SetShaderValue(s, GetShaderLocation(s, name), &value, SHADER_UNIFORM_FLOAT);
}
void uniform(Shader s, const char* name, Vector3 value) {
    SetShaderValue(s, GetShaderLocation(s, name), &value, SHADER_UNIFORM_VEC3);
}

// A single height field needs only color, no depth attachment.
RenderTexture hdrTarget(int w, int h) {
    RenderTexture rt{};
    rt.id = rlLoadFramebuffer();
    constexpr int format = PIXELFORMAT_UNCOMPRESSED_R16G16B16A16;
    rt.texture = {rlLoadTexture(nullptr, w, h, format, 1), w, h, 1, format};
    rlFramebufferAttach(rt.id, rt.texture.id, RL_ATTACHMENT_COLOR_CHANNEL0, RL_ATTACHMENT_TEXTURE2D, 0);
    if (!rt.id || !rt.texture.id || !rlFramebufferComplete(rt.id)) {
        UnloadRenderTexture(rt);
        throw std::runtime_error("Cannot create RGBA16F render target");
    }
    SetTextureFilter(rt.texture, TEXTURE_FILTER_BILINEAR);
    SetTextureWrap(rt.texture, TEXTURE_WRAP_CLAMP);
    return rt;
}

void blit(Texture src, int w, int h) {
    DrawTexturePro(src, {0, 0, float(src.width), -float(src.height)}, {0, 0, float(w), float(h)}, {}, 0, WHITE);
}

void filter(Shader shader, Texture src, RenderTexture dst, Vector2 step) {
    BeginTextureMode(dst);
    BeginShaderMode(shader);
    SetShaderValue(shader, GetShaderLocation(shader, "uStep"), &step, SHADER_UNIFORM_VEC2);
    blit(src, dst.texture.width, dst.texture.height);
    EndShaderMode();
    EndTextureMode();
}

}  // namespace

float Settings::SampleTime(float seconds) const {
    // Sample the continuous animation clock so dropped frames never slow the drift.
    return updateFps > 0 ? std::floor(seconds * updateFps) / updateFps : seconds;
}

bool Pipeline::MatchesFrame(float sampleTime, const Settings& cfg) const {
    // Even when paused, edits must invalidate the cached image.
    const auto key = [](const Settings& s) {
        return std::tie(s.updateFps, s.pixelSize, s.scale, s.randomness, s.sharpness, s.gain, s.logMix,
                        s.minClamp, s.bloomStrength, s.detail, s.drift.x, s.drift.y, s.drift.z,
                        s.base.x, s.base.y, s.base.z, s.caustic.x, s.caustic.y, s.caustic.z,
                        s.textureMix, s.noiseStrength, s.noiseSpacing, s.noiseRotation, s.noiseSpeed, s.noiseTimeOffset,
                        s.driftOffset.x, s.driftOffset.y, s.driftOffset.z, s.waves, s.bloom, s.half, s.shadowCaustics);
    };
    return lastTime_ == sampleTime && key(lastSettings_) == key(cfg);
}

bool Pipeline::Reload(const std::string& directory, const std::string& vertexPath) {
    const auto surface = directory + "/water.frag";
    const auto blur = directory + "/bloom.frag";
    const auto combine = directory + "/composite.frag";
    for (auto path : {&vertexPath, &surface, &blur, &combine}) {
        if (!FileExists(path->c_str())) {
            TraceLog(LOG_WARNING, "Missing water shader %s", path->c_str());
            return false;
        }
    }
    const Shader nextSurface = LoadShader(vertexPath.c_str(), surface.c_str());
    const Shader nextBloom = LoadShader(nullptr, blur.c_str());
    const Shader nextComposite = LoadShader(nullptr, combine.c_str());
    for (auto shader : {nextSurface, nextBloom, nextComposite}) {
        if (!IsShaderValid(shader) || shader.id == rlGetShaderIdDefault()) {
            for (auto s : {nextSurface, nextBloom, nextComposite}) if (s.locs) UnloadShader(s);
            return false;
        }
    }
    Release();
    // A standalone tile can repeat without bleeding into neighboring atlas frames.
    const auto assets = std::filesystem::path(directory).parent_path().parent_path();
    Image tile = LoadAsepriteTile((assets / "sprite_sheet_aseprite.json").string(), "shallow_water");
    if (tile.data) {
        baseTile_ = LoadTextureFromImage(tile);
        UnloadImage(tile);
    }
    if (baseTile_.id) {
        SetTextureFilter(baseTile_, TEXTURE_FILTER_POINT);
        SetTextureWrap(baseTile_, TEXTURE_WRAP_REPEAT);
    } else {
        TraceLog(LOG_WARNING, "Missing shallow_water tile, using solid water base");
    }
    surface_ = nextSurface;
    bloom_ = nextBloom;
    composite_ = nextComposite;
    return true;
}

void Pipeline::Release() {
    for (auto s : {surface_, bloom_, composite_}) if (s.locs) UnloadShader(s);
    if (baseTile_.id) UnloadTexture(baseTile_);
    UnloadRenderTexture(scene);
    UnloadRenderTexture(glow);
    UnloadRenderTexture(temp);
    *this = {};
}

void Pipeline::Resize(int w, int h) {
    if (scene.texture.width == w && scene.texture.height == h) return;
    UnloadRenderTexture(scene);
    scene = {};
    scene = hdrTarget(w,h);
    UnloadRenderTexture(glow);
    glow = {};
    glow = hdrTarget((w+1)/2, (h+1)/2);
    UnloadRenderTexture(temp);
    temp = {};
    temp = hdrTarget((w+1)/2, (h+1)/2);
}

Shader Pipeline::Begin(int w, int h, const Settings& cfg, float time) {
    Resize(w, h);
    lastTime_ = time;
    lastSettings_ = cfg;
    BeginTextureMode(scene);
    const auto water = surface_;
    uniform(water, "uTime", time);
    uniform(water, "uWaves", cfg.waves ? 1.0f : 0.0f);
    uniform(water, "uScale", cfg.scale);
    uniform(water, "uRandomness", cfg.randomness);
    uniform(water, "uSharpness", cfg.sharpness);
    uniform(water, "uDetail", cfg.detail);
    uniform(water, "uGain", cfg.gain);
    uniform(water, "uLogMix", cfg.logMix);
    uniform(water, "uMinClamp", cfg.minClamp);
    uniform(water, "uDrift", cfg.drift);
    uniform(water, "uDriftOffset", cfg.driftOffset);
    uniform(water, "uBaseColor", cfg.base);
    uniform(water, "uTextureMix", baseTile_.id ? cfg.textureMix : 0.0f);
    uniform(water, "uWorldPixelsPerUnit", 1.0f / unitsPerWorldPixel);
    uniform(water, "uCausticColor", cfg.caustic);
    // Anchor the noise field to the original preset, independent of live caustic edits.
    const float angle = cfg.noiseRotation * DEG2RAD;
    const float scale = defaultScale / std::max(0.01f, cfg.noiseSpacing);
    const float t = time * cfg.noiseSpeed + cfg.noiseTimeOffset;
    uniform(water, "uNoiseTransform", Vector3{scale * std::cos(angle), scale * std::sin(angle), cfg.noiseStrength});
    uniform(water, "uNoiseDrift", Vector3{defaultDrift.x * t, defaultDrift.y * t, defaultDrift.z * t});
    return water;
}

void Pipeline::End(float strength, float blurScale) {
    EndTextureMode();
    if (strength > 0) {
        filter(bloom_, scene.texture, glow, {});
        filter(bloom_, glow.texture, temp, {blurScale / glow.texture.width, 0});
        filter(bloom_, temp.texture, glow, {0, blurScale / glow.texture.height});
    }
}

void Pipeline::Composite(int width, int height, float pixelSize, float strength, Vector2 noiseOrigin) const {
    BeginShaderMode(composite_);
    SetShaderValue(composite_, GetShaderLocation(composite_, "uNoiseOrigin"), &noiseOrigin, SHADER_UNIFORM_VEC2);
    uniform(composite_, "uBloomStrength", strength);
    uniform(composite_, "uPixelGrid", Vector3{float(width), float(height), pixelSize});
    if (strength > 0) {
        SetShaderValueTexture(composite_, GetShaderLocation(composite_, "uBloom"), glow.texture);
    }
    blit(scene.texture, width, height);
    EndShaderMode();
}

}  // namespace water
