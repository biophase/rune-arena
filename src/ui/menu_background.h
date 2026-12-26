#pragma once

#include <string>
#include <vector>

#include <raylib.h>

class MenuBackground {
  public:
    void Load(const std::string& image_path);
    void Draw(double seconds) const;
    void Unload();

  private:
    struct Layer {
        Rectangle source;
        Vector2 position;
        unsigned char opacity;
    };
    Texture2D still_{};
    Texture2D atlas_{};
    double frames_per_second_ = 0;
    std::vector<std::vector<Layer>> frames_;
};
