#pragma once

#include <random>
#include <raymath.h>

#include "gameplay/rune_rules.h"

// A charge can spawn under several players on the same tick. Resolve it by
// distance between hitbox centers, giving each exact tie an equal chance.
class ChargePickup {
  public:
    static bool CanCarry(const Player& player, RuneType type) {
        return GetPlayerRuneChargeCount(player, type) < GetMaxRuneCharges(type);
    }

    void Consider(int player_id, Rectangle hitbox, Rectangle pickup, std::mt19937& rng) {
        const float distance = Vector2DistanceSqr(Center(hitbox), Center(pickup));
        if (recipient_ < 0 || distance < closest_) {
            closest_ = distance;
            recipient_ = player_id;
            ties_ = 1;
        } else if (distance == closest_) {
            ++ties_;
            if (std::uniform_int_distribution<int>(1, ties_)(rng) == 1) recipient_ = player_id;
        }
    }

    int Recipient() const { return recipient_; }

  private:
    static Vector2 Center(Rectangle box) { return {box.x + box.width * 0.5f, box.y + box.height * 0.5f}; }

    float closest_ = 0;
    int recipient_ = -1;
    int ties_ = 0;
};
