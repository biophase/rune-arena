#pragma once

#include <array>
#include <vector>

#include "game/game_state.h"

namespace ai {

// A node denotes the player's origin. Water and object collision boxes use different offsets.
class Navigation {
  public:
    // PlanThrough locates a blockade. Never follow that path as movement.
    enum class Ice { Block, PlanThrough };
    void Build(const MapData& map);
    void Update(const GameState& state, const std::vector<Rectangle>& solid_objects);
    std::vector<Vector2> Path(Vector2 from, Vector2 target, int team, float caution,
                              Vector2 center = {}, float safe_radius = 0, Ice ice = Ice::Block) const;
    bool Clear(Vector2 from, Vector2 target, bool before_ice = false) const;
    bool Reachable(Vector2 from, Vector2 target, float tolerance) const;
    Vector2 Refuge(const GameState& state, const Player& p, float radius) const;
    float Danger(Vector2 point, int team) const;
    int Revision() const { return revision_; }

  private:
    Vector2 Center(int id) const;
    int Node(Vector2 point) const;
    int Closest(Vector2 point, int component = 0) const;
    enum Occupancy : unsigned char { Open, Solid, Wall };
    void Mark(std::vector<Occupancy>& grid, Rectangle box, Occupancy value = Solid) const;
    void LabelComponents();
    void Threat(Vector2 point, int team, float radius, float cost);

    int width_ = 0, height_ = 0;
    float step_ = 16.0f;
    int revision_ = 0;
    std::vector<Occupancy> terrain_, occupied_, before_ice_;
    std::vector<int> component_;
    std::array<std::vector<float>, Constants::kTeamCount> danger_;
};

}  // namespace ai
