#include "render/sprite_teleport.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <raymath.h>

#include "assets/sprite_metadata.h"

namespace {
float Lifetime(const SpriteMetadataLoader& sprites, const char* key) {
    int frames;
    float fps;
    return sprites.GetAnimationStats(key, "default", frames, fps) && fps > 0 ? frames / fps : 0.0f;
}

void DrawParticles(const SpriteMetadataLoader& sprites, const SpriteTeleport& effect, float elapsed,
                   float spark_life, float shard_life) {
    // Reconstruct the same little bursts on any frame, including a late join
    // partway through the effect. Never consume gameplay randomness.
    uint32_t seed = static_cast<uint32_t>(effect.seed);
    auto random = [&]() {
        seed = seed * 1664525u + 1013904223u;
        return static_cast<float>(seed >> 8) / 16777216.0f;
    };
    const Vector2 path = Vector2Subtract(effect.end, effect.start);
    const Vector2 normal = Vector2Normalize({-path.y, path.x});
    const int count = std::clamp(int(Vector2Length(path) / 9.0f), 5, 28);
    for (int i = 0; i < count; ++i) {
        const float phase = (i + random()) / count;
        const float side = (i % 2 ? 1 : -1) * (2.0f + 6.0f * random());
        const float rise = 4.0f + random() * 9.0f;
        const bool spark = random() < .55f;
        const float age = elapsed - phase * effect.duration;
        const float lifetime = spark ? spark_life : shard_life;
        if (age < 0 || age >= lifetime) continue;

        const float t = age / lifetime;
        const float drift = t * (2.0f - t);
        const auto birth = SampleSpriteTeleport(effect.start, effect.end, phase, 1.0f);
        auto pos = Vector2Add(birth.center, Vector2Scale(normal, side * (0.5f + 1.7f * drift)));
        pos.y -= rise * drift;
        const Rectangle src = sprites.GetFrame(spark ? "arcane_spark" : "arcane_shard", "default", age);
        DrawTextureRec(sprites.GetTexture(), src,
                       {std::round(pos.x - src.width * .5f), std::round(pos.y - src.height * .5f)}, WHITE);
    }
}
}  // namespace

SpriteTeleportSample SampleSpriteTeleport(Vector2 start, Vector2 end, float elapsed, float duration) {
    if (duration <= 0.0f || elapsed >= duration) return {end, {}};
    if (elapsed <= 0.0f) return {start, {}};
    const float t = elapsed / duration;
    // Smoothstep and its analytic derivative in world pixels per second.
    return {Vector2Lerp(start, end, t * t * (3.0f - 2.0f * t)),
            Vector2Scale(Vector2Subtract(end, start), 6.0f * t * (1.0f - t) / duration)};
}

void SpriteTeleportRenderer::Load(const std::string& path) {
    Unload();
    if (!FileExists(path.c_str())) return;
    blur_ = LoadShader(nullptr, path.c_str());
    if (!blur_.id) return;
    frame_loc_ = GetShaderLocation(blur_, "uFrame");
    span_loc_ = GetShaderLocation(blur_, "uSpan");
    arcane_loc_ = GetShaderLocation(blur_, "uArcane");
    flash_loc_ = GetShaderLocation(blur_, "uFlash");
    if (frame_loc_ < 0 || span_loc_ < 0 || arcane_loc_ < 0 || flash_loc_ < 0) Unload();
}

void SpriteTeleportRenderer::Unload() {
    Clear();
    if (blur_.id) UnloadShader(blur_);
    blur_ = {};
}

void SpriteTeleportRenderer::Render(const SpriteMetadataLoader& sprites, double now) {
    if (active_.empty() || !sprites.IsLoaded()) return;
    const float spark_life = Lifetime(sprites, "arcane_spark");
    const float shard_life = Lifetime(sprites, "arcane_shard");
    active_.erase(std::remove_if(active_.begin(), active_.end(), [&](const SpriteTeleport& effect) {
        return now >= effect.arrival_seconds + std::max(spark_life, shard_life);
    }), active_.end());
    for (const auto& effect : active_) {
        const float elapsed = effect.duration + static_cast<float>(now - effect.arrival_seconds);
        if (elapsed < 0.0f) continue;
        DrawParticles(sprites, effect, elapsed, spark_life, shard_life);
        if (elapsed >= effect.duration) continue;
        const Rectangle frame = sprites.GetFrame(effect.animation, "default", elapsed);
        const auto sample = SampleSpriteTeleport(effect.start, effect.end, elapsed, effect.duration);
        DrawLayer(sprites.GetTexture(), frame, {sample.center.x, sample.center.y, frame.width, frame.height},
                  {frame.width * .5f, frame.height * .5f}, 0, sample.velocity, 0, true);
    }
}

void SpriteTeleportRenderer::DrawLayer(Texture2D atlas, Rectangle frame, Rectangle dst, Vector2 pivot, float rotation,
                                       Vector2 velocity, float flash, bool arcane) const {
    if (frame.width <= 0 || frame.height <= 0 || dst.width <= 0 || dst.height <= 0) return;
    // Shutter duration is independent of render FPS. Cap the span at one
    // source pixel per tap, even for unusually long or short teleports.
    const Vector2 scale{dst.width / frame.width, dst.height / frame.height};
    const Vector2 local_speed = Vector2Divide(Vector2Rotate(velocity, -rotation * DEG2RAD), scale);
    const Vector2 span = Vector2ClampValue(Vector2Scale(local_speed, .03f), 0.0f, 24.0f);
    Rectangle src = frame;
    if (blur_.id) {
        const float dx = std::ceil(std::abs(span.x) * .5f);
        const float dy = std::ceil(std::abs(span.y) * .5f);
        src = {frame.x - dx, frame.y - dy, frame.width + 2 * dx, frame.height + 2 * dy};
        dst.width += 2 * dx * scale.x;
        dst.height += 2 * dy * scale.y;
        pivot.x += dx * scale.x;
        pivot.y += dy * scale.y;
        // Keep the opaque terrain under a translucent streak opaque when the
        // world render texture is composited onto the screen a second time.
        BeginBlendMode(BLEND_ALPHA_PREMULTIPLY);
        BeginShaderMode(blur_);
        SetShaderValue(blur_, frame_loc_, &frame, SHADER_UNIFORM_VEC4);
        SetShaderValue(blur_, span_loc_, &span, SHADER_UNIFORM_VEC2);
        const int tint = arcane;
        SetShaderValue(blur_, arcane_loc_, &tint, SHADER_UNIFORM_INT);
        SetShaderValue(blur_, flash_loc_, &flash, SHADER_UNIFORM_FLOAT);
    }
    DrawTexturePro(atlas, src, dst, pivot, rotation, WHITE);
    if (blur_.id) {
        EndShaderMode();
        EndBlendMode();
    }
}
