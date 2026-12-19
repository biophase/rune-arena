#pragma once

#include "modes/base_mode.h"

class CastleChargeMode final : public BaseMode {
  public:
    std::string GetUiName() const override { return "Castle Charge"; }
    static void RecordProgress(GameState& state);
    void Update(GameState& state, EventQueue& events, float dt) override;
    bool IsFinished(const GameState& state) const override { return state.match.match_finished; }
    int GetWinningTeam(const GameState& state) const override;
};
