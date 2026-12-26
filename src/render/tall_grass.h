#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <vector>

#include "game/terrain.h"

class SpriteMetadataLoader;

class TallGrassRenderer {
  public:
    // The base of each clump shares the depth axis of the wizard's feet.
    // Sway only moves the blades, so the order stays stable in the wind.
    struct Clump {
        Vector2 root;
        uint32_t bits;
        int species, frame;
    };

    void Prepare(const TallGrassGrid& grid, const SpriteMetadataLoader& sheet, GridCoord first, GridCoord last,
                 float time, const std::function<TileType(GridCoord)>& tile_at);
    void Layout(const TallGrassGrid& grid, GridCoord first, GridCoord last,
                const std::function<TileType(GridCoord)>& tile_at);
    void AddRustle(Vector2 position, int player_id);
    const std::vector<Clump>& Clumps() const { return clumps_; }
    void Draw(const Clump& clump) const;

  private:
    struct Rustle { Vector2 center; float radius, phase; };
    std::vector<Rustle> rustles_;
    std::vector<Clump> clumps_;
    std::array<std::array<Rectangle, 6>, 2> frames_{};
    Texture2D texture_{};
    float time_ = 0;
};
