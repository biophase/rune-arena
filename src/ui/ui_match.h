#pragma once

#include <array>
#include <string>

#include "game/game_state.h"

class SpriteMetadataLoader;
class ObjectsDatabase;
class EquipmentRegistry;

struct RosterAssets {
    const SpriteMetadataLoader& sprites;
    const ObjectsDatabase& objects;
    const EquipmentRegistry& equipment;
};

enum class RosterStat { None, Health, Mana };

struct RosterIcon {
    RosterStat stat = RosterStat::None;
    Rectangle source{};
    int charges = 0;
    float cooldown = 0;
};

struct RosterLoadout {
    // Reserve room for a catalyst held outside the rune slots and the three castle upgrades.
    std::array<RosterIcon, Constants::kHudTotalSlotCount + 1 + 3> icons{};
    int count = 0;
    int mastery_icon = -1;
};

const char* GetRuneSpriteAnimationKey(RuneType rune_type);
RosterLoadout BuildRosterLoadout(const Player& player, const RosterAssets& assets);
const char* TeamDisplayName(int team);
Color TeamUiColor(int team);
std::array<int, 2> CastleTeamOrder(const GameState& state);
int RosterBottom(const GameState& state, int team);
float MatchHudScale(int screen_width);
Rectangle MinimapBounds(const MapData& map, Rectangle hud);
Vector2 MinimapPosition(const MapData& map, Rectangle bounds, Vector2 world);
void DrawMinimap(const GameState& state, Rectangle hud, const Texture2D* preview);
void DrawRuneTooltip(RuneType type, Rectangle anchor, bool show_volatile, const std::string& hint);
void DrawChainTooltip(Rectangle anchor);
void DrawStaffTooltip(Rectangle anchor, const SpriteMetadataLoader& sprites);
void DrawMasteryStatusTooltip(Rectangle anchor, const StatusEffectInstance& status);
void DrawStatUpgradeTooltip(Rectangle anchor, bool health);
void DrawStatUpgradeIcon(int center_x, int center_y, bool health, int scale = 2);
void DrawMasteryTooltip(Rectangle anchor, const std::string& binding, const Player* weapon_owner,
                        const EquipmentRegistry& equipment);
void DrawWeaponMasteryFrame(const RosterAssets& assets, const GameState& state, const Player& player, Rectangle dst);
void DrawMasteryChargeBar(Rectangle hud, float scale, const Player& player, bool has_statuses, float time);
void DrawChargedWeaponGlow(const Texture2D& texture, Rectangle source, Rectangle dst, float time);
void DrawMatchHud(const GameState& state, const RosterAssets& assets);

struct PostMatchLayout {
    int unit;
    int title_y;
    Rectangle toggle_statistics;
    Rectangle main_menu;
    Rectangle lobby;
};

PostMatchLayout GetPostMatchLayout(int width, int height, bool statistics);
const char* MatchResultTitle(int winning_team, int local_team);
void DrawPostMatch(const GameState& state, int winning_team, bool statistics, float elapsed);
