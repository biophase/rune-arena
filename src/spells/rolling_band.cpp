#include "core/game_app.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include <raymath.h>

bool RollingBand::Valid() const {
    // Limit coordinates before adding the step offset from a network cast.
    const int max_coord = std::numeric_limits<int>::max() - kMaxTiles;
    return id >= 0 && start.x >= 0 && start.y >= 0 && start.x <= max_coord && start.y <= max_coord &&
           (team == Constants::kTeamRed || team == Constants::kTeamBlue) &&
           !(CardinalStep(direction) == GridCoord{}) && tiles >= 1 && tiles <= kMaxTiles &&
           std::isfinite(start_seconds) && start_seconds >= 0;
}

GridCoord RollingBand::Cell(int index) const {
    const auto step = CardinalStep(direction);
    return {start.x + index * step.x, start.y + index * step.y};
}

Vector2 RollingBand::Axis() const {
    const auto step = CardinalStep(direction);
    return {float(step.x), float(step.y)};
}

float RollingBand::UnrolledTiles(float age) const {
    return std::clamp((age - kRise) / kSecondsPerTile, 0.0f, float(tiles));
}

bool RollingBand::Contains(Vector2 feet, float tile, float now) const {
    const float age = now - start_seconds;
    if (age <= kRise || age >= kDuration) return false;
    const auto axis = Axis();
    const Vector2 offset{feet.x - (start.x + .5f) * tile, feet.y - (start.y + .5f) * tile};
    const float along = .5f * tile + Vector2DotProduct(offset, axis);
    const float across = axis.x * offset.y - axis.y * offset.x;
    return along >= 0 && along < tile * UnrolledTiles(age) && std::abs(across) < tile * .5f;
}

bool GameApp::CastRollingBand(const SpellRuntimeMatch& match) {
    if (!IsSimulationHost() || match.matched_cells.size() != 2) return false;
    RollingBand band{state_.next_entity_id, match.cast_origin, match.caster_team, match.direction,
                     RollingBand::kMaxTiles, state_.match.elapsed_seconds};
    if (!band.Valid() || !state_.map.IsInside(band.start)) return false;
    const auto& cells = match.matched_cells;
    if (!((cells[0] == band.start && cells[1] == band.Cell(1)) ||
          (cells[1] == band.start && cells[0] == band.Cell(1)))) return false;
    ClipRollingBand(band, true);
    if (band.tiles < 2) return false;
    ++state_.next_entity_id;
    state_.rolling_bands.push_back(band);
    event_queue_.Push(SpellCastEvent{match.caster_player_id, match.spell_name,
                                    CellToWorldCenter(band.start), band.direction});
    return true;
}

void GameApp::UpdateRollingBands() {
    auto& bands = state_.rolling_bands;
    // The map doesn't move and severed bands can't regrow. Only look through
    // the scenery again when a new solid object appears, e.g. a Mana Crystal.
    const bool check_scenery = rolling_band_obstacles_changed_;
    rolling_band_obstacles_changed_ = false;
    if (check_scenery || !state_.ice_walls.empty()) {
        for (auto& band : bands) {
            if (state_.match.elapsed_seconds - band.start_seconds < RollingBand::kDuration)
                ClipRollingBand(band, check_scenery);
        }
    }
    bands.erase(std::remove_if(bands.begin(), bands.end(), [&](const RollingBand& band) {
        return band.tiles == 0 ||
               state_.match.elapsed_seconds - band.start_seconds >= RollingBand::kDuration + RollingBand::kRetract;
    }), bands.end());
}

Vector2 GameApp::RollingBandBoost(const Player& player, Vector2 movement, float now) const {
    if (state_.rolling_bands.empty() || !player.alive || Vector2LengthSqr(movement) < .0001f) return {};
    const Vector2 feet{player.pos.x, player.pos.y + Constants::kPlayerHitboxOffsetY};
    Vector2 best{};
    float alignment = 0.0f;
    for (const auto& band : state_.rolling_bands) {
        if (band.team != player.team || !band.Contains(feet, state_.map.cell_size, now)) continue;
        const Vector2 axis = band.Axis();
        const float along = Vector2DotProduct(movement, axis);
        const float speed = Vector2DotProduct(player.vel, axis);
        if (along <= alignment || speed <= 0) continue;
        // At crossings pick one lane. A diagonal keeps its normal sideways
        // component, and carrying a Catalyst still reduces both components.
        alignment = along;
        best = Vector2Scale(axis, speed * (RollingBand::kSpeedMultiplier - 1.f));
    }
    return best;
}
