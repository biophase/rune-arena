#pragma once

#include <array>
#include <string>

#include "game/game_state.h"

const char* TeamDisplayName(int team);
Color TeamUiColor(int team);
std::array<int, 2> CastleTeamOrder(const GameState& state);
int RosterBottom(const GameState& state, int team);
float MatchHudScale(int screen_width);
Rectangle MinimapBounds(const MapData& map, Rectangle hud);
Vector2 MinimapPosition(const MapData& map, Rectangle bounds, Vector2 world);
void DrawMinimap(const GameState& state, Rectangle hud, const Texture2D* preview);
void DrawRuneTooltip(RuneType type, Rectangle anchor, bool show_volatile, const std::string& hint);
void DrawMatchHud(const GameState& state);
void DrawPostMatch(const GameState& state, int winning_team);
