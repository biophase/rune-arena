#pragma once

#include <cstdint>
#include <string>
#include <raylib.h>

struct LogoSettings {
    int idle_ms = 3400;
    int rune_ms = 200;
    int glitch_ms = 30; // Each of the two steps in each direction
    bool randomize_idle = false;
    int idle_min_ms = 4000;
    int idle_max_ms = 10000;
    int slice_height = 4;
    int max_offset = 6;
    float exponent = 5.f;
    float bloom = .65f;
};

// The six native-resolution poses are baked once. Timing uses the menu clock.
class MenuLogo {
  public:
    void Load(const std::string& white, const std::string& elemental, const std::string& glitch_shader,
              const std::string& bloom_shader, LogoSettings settings = {});
    void Unload();
    void Restart() { cycle_start_ms_ = -1; }
    void Draw(int center_x, int center_y, double seconds, float layout_scale);
    int PoseAt(int64_t now_ms);

  private:
    LogoSettings settings_;
    Texture2D white_{};
    RenderTexture2D poses_{};
    int64_t cycle_start_ms_ = -1;
    int idle_ms_ = 0;
};
