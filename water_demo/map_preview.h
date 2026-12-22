#pragma once

#include "core/game_app.h"

class WaterMapPreview {
public:
    bool Load();
    ~WaterMapPreview();
    bool Reload();
    void ToggleShadows() { game_.static_shadows_.Toggle(); game_.map_water_.Invalidate(); }
    bool ProjectedShadows() const { return game_.static_shadows_.Enabled(); }
    void Draw(int width, const water::Settings& settings, float time);

private:
    // Only the map and graphics resources are initialized. The demo owns the window.
    GameApp game_{false, true};
    Vector2 center_{};
    bool dragging_ = false;
};
