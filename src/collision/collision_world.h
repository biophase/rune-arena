#pragma once

#include <optional>
#include <raylib.h>
#include <vector>

#include "game/game_state.h"

class CollisionWorld {
  public:
    static Rectangle TerrainCellBounds(const GridCoord& cell, int cell_size);
    // Fraction along start + delta, including a contact at either endpoint.
    static std::optional<float> SegmentAabb(Vector2 start, Vector2 delta, Rectangle bounds);
    static std::optional<float> SweptCircleEntry(Vector2 start, Vector2 end, float radius, Rectangle bounds);
    static bool SweptCircleVsAabb(Vector2 start, Vector2 end, float radius, Rectangle bounds) {
        return SweptCircleEntry(start, end, radius, bounds).has_value();
    }

    static bool CircleVsCircle(const Vector2& a_center, float a_radius, const Vector2& b_center,
                               float b_radius, Vector2& out_normal, float& out_penetration);

    static bool AabbVsAabb(const Rectangle& a, const Rectangle& b, Vector2& out_normal, float& out_penetration);

    static bool CircleVsAabb(const Vector2& center, float radius, const Rectangle& box,
                             Vector2& out_normal, float& out_penetration);

    static bool FindClosestBoundaryExitForTileComponent(const Rectangle& player_box, int cell_size,
                                                        const std::vector<GridCoord>& occupied_cells,
                                                        Vector2& out_position);

    static void ResolvePlayerVsWorldLocal(const MapData& map, Player& player, bool collide_with_water = true);
    static void ResolvePlayerVsWorld(const MapData& map, Player& player, bool collide_with_water = true);
};
