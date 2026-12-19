#pragma once

#include <algorithm>

#include "game/game_types.h"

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
