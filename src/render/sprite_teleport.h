#pragma once

#include <string>
#include <vector>

#include <raylib.h>

class SpriteMetadataLoader;

struct SpriteTeleport {
    std::string animation;
    Vector2 start, end;
    double arrival_seconds;
    float duration;
    int seed;
};

// A visual sample only. Neither simulation ticks nor network snapshots need
// intermediate positions, collision bodies or a history of previous samples.
struct SpriteTeleportSample {
    Vector2 center;
    Vector2 velocity;
};

SpriteTeleportSample SampleSpriteTeleport(Vector2 start, Vector2 end, float elapsed, float duration);

class SpriteTeleportRenderer {
  public:
    void Load(const std::string& path);
    void Unload();
    void Clear() { active_.clear(); }
    void Play(const SpriteTeleport& effect) { active_.push_back(effect); }
    void Render(const SpriteMetadataLoader& sprites, double now);
    // Same shutter as a rune teleport. A moving character keeps its palette
    // and team colors, and can have a rotated attack animation.
    void DrawLayer(Texture2D atlas, Rectangle frame, Rectangle dst, Vector2 pivot, float rotation,
                   Vector2 velocity, float flash = 0, bool arcane = false) const;

  private:
    std::vector<SpriteTeleport> active_;
    Shader blur_{};
    int frame_loc_ = -1;
    int span_loc_ = -1;
    int arcane_loc_ = -1;
    int flash_loc_ = -1;
};
