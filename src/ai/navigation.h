#pragma once

#include <array>
#include <vector>

#include "game/game_state.h"

namespace ai {

// A node denotes the player's origin. Water and object collision boxes use different offsets.
class Navigation {
  public:
    void Build(const MapData& map);
    void Update(const GameState& state, const std::vector<Rectangle>& solid_objects);
    std::vector<Vector2> Path(Vector2 from, Vector2 target, int team, float caution) const;
    bool Clear(Vector2 from, Vector2 target) const;
    bool Reachable(Vector2 from, Vector2 target, float tolerance) const;
    float Danger(Vector2 point, int team) const;
    int Revision() const { return revision_; }

  private:
    Vector2 Center(int id) const;
    int Node(Vector2 point) const;
    int Closest(Vector2 point, int component = 0) const;
    void Mark(std::vector<unsigned char>& grid, Rectangle box) const;
    void LabelComponents();
    void Threat(Vector2 point, int team, float radius, float cost);

    int width_ = 0, height_ = 0;
    float step_ = 16.0f;
    int revision_ = 0;
    std::vector<unsigned char> terrain_, occupied_;
    std::vector<int> component_;
    std::array<std::vector<float>, Constants::kTeamCount> danger_;
};

}  // namespace ai
