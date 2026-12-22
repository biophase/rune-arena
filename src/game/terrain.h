#pragma once

#include <algorithm>
#include <vector>

#include "core/constants.h"
#include "game/game_types.h"

// Depth is a visual layer. Both water types use the same 32px collision terrain.
struct WaterFloorGrid {
    static constexpr int pixels = Constants::kWaterFloorPixels;
    static_assert(pixels > 0 && pixels % Constants::kRuneCellSize == 0);
    static constexpr int step = pixels / Constants::kRuneCellSize;
    static constexpr int Blocks(int cells) { return (cells + step - 1) / step; }

    int width = 0, height = 0;
    std::vector<unsigned char> deep;

    void Mark(int cols, int rows, int x, int y) {
        if (deep.empty()) {
            width = Blocks(cols);
            height = Blocks(rows);
            deep.resize(width * height);
        }
        deep[(y / step) * width + x / step] = 1;
    }

    // The exported frames count clockwise from top left, with bits for shallow corners.
    int Mask(int x, int y) const {
        if (deep.empty()) return 15;
        const auto shallow = [&](int col, int row) {
            return !deep[std::clamp(row, 0, height - 1) * width + std::clamp(col, 0, width - 1)];
        };
        return shallow(x, y) | (shallow(x + 1, y) << 1) |
               (shallow(x + 1, y + 1) << 2) | (shallow(x, y + 1) << 3);
    }
};

// Terrain layers share a four-corner mask, with the last row/column repeated at map edges.
struct TerrainCorners {
    int grass_mask = 0;
    int stone_mask = 0;
    bool has_water = false;

    bool UseStoneBase() const { return stone_mask != 0 && !has_water; }
    // The sheet has grass-water and stone-grass transitions. A stone edge still
    // needs to count as land in shoreline masks or narrow bridges disappear.
    int TransitionMask() const { return UseStoneBase() ? stone_mask : (grass_mask | stone_mask); }
};

// The editor also samples the half tiles just outside the top and left edges.
template <typename TileAt>
TerrainCorners ResolveTerrainCorners(int width, int height, int x, int y, TileAt tile_at) {
    const int right = std::min(x + 1, width - 1);
    const int bottom = std::min(y + 1, height - 1);
    TerrainCorners corners;
    const auto sample = [&](int col, int row, int bit) {
        const TileType tile = tile_at(std::max(0, col), std::max(0, row));
        if (tile == TileType::Grass || tile == TileType::SpawnPoint) {
            corners.grass_mask |= bit;
        } else if (tile == TileType::StoneTiles) {
            corners.stone_mask |= bit;
        } else if (tile == TileType::Water) {
            corners.has_water = true;
        }
    };
    sample(x, y, 1);
    sample(right, y, 2);
    sample(right, bottom, 4);
    sample(x, bottom, 8);
    return corners;
}
