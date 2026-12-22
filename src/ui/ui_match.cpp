#include "ui/ui_match.h"

#include <algorithm>
#include <cmath>
#include <tuple>

#include <raylib.h>

#include "assets/objects_database.h"
#include "assets/sprite_metadata.h"
#include "core/constants.h"
#include "gameplay/equipment_registry.h"
#include "gameplay/rune_rules.h"

const char* GetRuneSpriteAnimationKey(RuneType rune_type) {
    switch (rune_type) {
        case RuneType::Fire:
            return "fire_rune";
        case RuneType::Water:
            return "water_rune";
        case RuneType::Catalyst:
            return "catalist_rune";
        case RuneType::Earth:
            return "earth_rune_idle";
        case RuneType::FireStormDummy:
            return "fire_storm_bottom";
        case RuneType::None:
            return "";
    }
    return "";
}

RosterLoadout BuildRosterLoadout(const Player& player, const RosterAssets& assets) {
    RosterLoadout row;
    const auto add = [&](const std::string& animation, int charges, float remaining, float total) {
        if (row.count >= int(row.icons.size()) || !assets.sprites.HasAnimation(animation)) return;
        auto& icon = row.icons[row.count++];
        icon.source = assets.sprites.GetFrameByIndex(animation, "default", 0);
        icon.charges = charges;
        icon.cooldown = total > 0 ? std::clamp(remaining / total, 0.f, 1.f) : 0.f;
    };
    for (const auto rune : player.rune_slots) {
        if (rune == RuneType::None || rune == RuneType::Catalyst) continue;
        add(GetRuneSpriteAnimationKey(rune), 0, GetPlayerRuneCooldownRemaining(player, rune),
            GetPlayerRuneCooldownTotal(player, rune));
    }
    const auto catalyst = RuneType::Catalyst;
    const int charges = GetPlayerRuneChargeCount(player, catalyst);
    if (charges > 0) {
        add(GetRuneSpriteAnimationKey(catalyst), charges, GetPlayerRuneCooldownRemaining(player, catalyst),
            GetPlayerRuneCooldownTotal(player, catalyst));
    }
    for (size_t i = 0; i < player.item_slots.size(); ++i) {
        if (player.item_slot_counts[i] <= 0) continue;
        if (const auto* item = assets.objects.FindById(player.item_slots[i])) {
            add(item->idle_animation, player.item_slot_counts[i], player.item_slot_cooldown_remaining[i],
                player.item_slot_cooldown_total[i]);
        }
    }
    // The unarmed attack has a profile but no equipped item.
    if (const auto* weapon = assets.equipment.ResolveEquippedItem(player, EquipmentSlot::PrimaryWeapon)) {
        const auto* attack = assets.equipment.ResolvePrimaryAttack(player);
        add(weapon->hud_icon_animation, 0, player.melee_cooldown_remaining,
            attack ? attack->cooldown_seconds : Constants::kMeleeCooldownSeconds);
    }
    const auto* mobility = assets.equipment.ResolveMobility(player);
    const auto* hook = assets.equipment.ResolveEquippedItem(player, EquipmentSlot::Mobility);
    if (hook && mobility && mobility->kind == EquipmentActionKind::GrapplingHook) {
        add(hook->hud_icon_animation, 0, player.grappling_cooldown_remaining, player.grappling_cooldown_total);
    }
    return row;
}

namespace {
constexpr Color kBlue{120, 170, 255, 255}, kRed{255, 120, 120, 255};
constexpr Color kBorder{72, 82, 96, 255}, kMuted{180, 188, 205, 255};

constexpr int kTableTop = 78;
struct RosterLayout {
    int rows;
    int row_height;
};

RosterLayout TeamLayout(const GameState& state, int team) {
    const int rows = int(std::count_if(state.players.begin(), state.players.end(),
                                       [team](const Player& player) { return player.team == team; }));
    return {rows, std::clamp(190 / (1 + rows), 11, 19)};
}

void TableText(const char* text, int x, int y, int font, Color color, bool centered = false) {
    if (centered) x -= MeasureText(text, font) / 2;
    for (int dx : {-1, 1}) {
        for (int dy : {-1, 1}) DrawText(text, x + dx, y + dy, font, Color{9, 13, 20, 220});
    }
    DrawText(text, x, y, font, color);
}

void DrawLoadout(const RosterLoadout& row, Texture2D texture, int x, int y, int size) {
    for (int i = 0; i < row.count; ++i, x += size + 2) {
        const auto& icon = row.icons[i];
        const Rectangle dst{float(x), float(y), float(size), float(size)};
        DrawTexturePro(texture, icon.source, dst, {-1, -1}, 0, {0, 0, 0, 175});
        DrawTexturePro(texture, icon.source, dst, {}, 0, WHITE);
        if (icon.cooldown > 0) {
            const float radius = size * .5f;
            DrawCircleSector({x + radius, y + radius}, radius, -90, -90 + 360 * icon.cooldown, 20, {0, 0, 0, 140});
        }
        if (icon.charges > 0) {
            const char* text = TextFormat("%d", icon.charges);
            const int font = std::max(10, size * 2 / 3);
            TableText(text, x + size - MeasureText(text, font), y + size - font, font, WHITE);
        }
    }
}

void DrawRoster(const GameState& state, Rectangle panel, int team, const RosterAssets* friendly) {
    const int left = int(panel.x) + 10;
    const int column = std::min(36, int(panel.width) / (friendly ? 13 : 7));
    const int kills = int(panel.x + panel.width) - column * 5 / 2 - 5;
    const Color accent = TeamUiColor(team);
    const int row_height = TeamLayout(state, team).row_height;
    const int font = std::max(10, row_height - 3);
    TableText("Name", left, kTableTop, font, accent);
    TableText("K", kills, kTableTop, font, accent, true);
    TableText("D", kills + column, kTableTop, font, accent, true);
    TableText("A", kills + 2 * column, kTableTop, font, accent, true);
    int y = kTableTop + row_height;
    for (const Player& player : state.players) {
        if (player.team != team) continue;
        const Color color = player.alive ? RAYWHITE : kMuted;
        const char* name = player.name.empty() ? TextFormat("Player %d", player.id) : player.name.c_str();
        const auto row = friendly ? BuildRosterLoadout(player, *friendly) : RosterLoadout{};
        const int available = kills - column / 2 - left - 3;
        const int size = row.count ? std::clamp((available - 32) / row.count - 2, 1, row_height) : 0;
        const int name_width = std::max(1, available - (row.count ? (size + 2) * row.count + 6 : 0));
        const int measured = MeasureText(name, font);
        const bool clip = measured > name_width;
        if (clip) BeginScissorMode(left - 1, y - 1, name_width, row_height);
        TableText(name, left, y, font, player.id == state.local_player_id ? Color{255, 227, 139, 255} : color);
        if (clip) EndScissorMode();
        if (row.count) {
            DrawLoadout(row, friendly->sprites.GetTexture(), left + std::min(measured, name_width) + 6,
                        y + (row_height - size) / 2 - 1, size);
        }
        TableText(TextFormat("%d", player.kills), kills, y, font, color, true);
        TableText(TextFormat("%d", player.deaths), kills + column, y, font, color, true);
        TableText(TextFormat("%d", player.assists), kills + 2 * column, y, font, color, true);
        y += row_height;
    }
}

const CastleState* CastleForTeam(const GameState& state, int team) {
    for (const auto& castle : state.castles) {
        if (castle.team == team) return &castle;
    }
    return nullptr;
}
}  // namespace

const char* TeamDisplayName(int team) { return team == Constants::kTeamRed ? "Red" : "Blue"; }
Color TeamUiColor(int team) { return team == Constants::kTeamRed ? kRed : kBlue; }

std::array<int, 2> CastleTeamOrder(const GameState& state) {
    const auto* blue = CastleForTeam(state, Constants::kTeamBlue);
    const auto* red = CastleForTeam(state, Constants::kTeamRed);
    // On vertical maps put the northern castle first.
    if (red && blue && std::tie(red->cell.x, red->cell.y) < std::tie(blue->cell.x, blue->cell.y)) {
        return {Constants::kTeamRed, Constants::kTeamBlue};
    }
    return {Constants::kTeamBlue, Constants::kTeamRed};
}

int RosterBottom(const GameState& state, int team) {
    const auto layout = TeamLayout(state, team);
    return kTableTop + (1 + layout.rows) * layout.row_height + 6;
}

void DrawRuneTooltip(RuneType type, Rectangle anchor, bool show_volatile, const std::string& hint) {
    const char* name;
    const char* description;
    switch (type) {
        case RuneType::Fire:
            name = "Fire Rune";
            description = "Place beside Fire to launch a Fire Bolt.";
            break;
        case RuneType::Water:
            name = "Water Rune";
            description = "Place beside Water to cast an Ice Wave.";
            break;
        case RuneType::Earth:
            name = "Earth Rune";
            description = "Traps nearby enemies in roots.";
            break;
        case RuneType::Catalyst:
            name = "Catalyst Rune";
            description = "Spend one charge near your castle to power it.";
            break;
        case RuneType::FireStormDummy:
            name = "Fire Storm Rune";
            description = "Turns passing Fire Bolts into stunning bolts.";
            break;
        default:
            return;
    }

    constexpr Color mana{Constants::kHudManaBarR, Constants::kHudManaBarG, Constants::kHudManaBarB, 255};
    const float cost = GetRuneManaCost(type);
    const char* price = show_volatile && cost > 0
                            ? TextFormat("%g mana  /  %g volatile", cost, cost * Constants::kRuneVolatileManaMultiplier)
                            : TextFormat("%g mana", cost);
    const int body = GetScreenWidth() < 1000 ? 13 : 16;
    const float title = body + 4.0f;
    const Font font = GetFontDefault();
    constexpr float spacing = 3.0f;
    const int name_width = static_cast<int>(std::ceil(MeasureTextEx(font, name, title, spacing).x)) + 1;
    const int pad = 10;
    const int width = 2 * pad + std::max({name_width + 22 + MeasureText(price, body),
                                          MeasureText(description, body), MeasureText(hint.c_str(), body)});
    const int height = 2 * pad + title + 6 + body + (hint.empty() ? 0 : body + 5);
    // Wide anchors are castle rows. Keep their equip buttons and labels clear.
    const bool left = anchor.width > anchor.height * 2 && anchor.x >= width + 20;
    const int x = std::clamp(int(left ? anchor.x - width - 16 : anchor.x + (anchor.width - width) / 2),
                             4, std::max(4, GetScreenWidth() - width - 4));
    int y = int(left ? anchor.y + (anchor.height - height) / 2 : anchor.y - height - 8);
    if (y < 4) y = int(anchor.y + anchor.height + 8);
    y = std::clamp(y, 4, std::max(4, GetScreenHeight() - height - 4));
    DrawRectangle(x, y, width, height, Color{19, 24, 31, 248});
    DrawRectangleLines(x, y, width, height, kBorder);
    // Embolden the built-in pixel font with a one-pixel overstrike.
    for (int dx : {0, 1}) {
        DrawTextEx(font, name, {float(x + pad + dx), float(y + pad)}, title, spacing, RAYWHITE);
    }
    DrawText(price, x + width - pad - MeasureText(price, body), y + pad + 2, body, mana);
    DrawText(description, x + pad, y + pad + title + 6, body, Color{218, 225, 236, 255});
    if (!hint.empty()) DrawText(hint.c_str(), x + pad, y + height - pad - body, body, kMuted);
}

float MatchHudScale(int screen_width) {
    // Reserve equal margins so the hotbar remains centered with the map on its left.
    const float map_margin = std::clamp(screen_width * 0.15f, 80.f, 160.f);
    return std::clamp((screen_width - 2 * map_margin) / Constants::kHudPanelWidth, 0.9f, Constants::kHudScale);
}

Rectangle MinimapBounds(const MapData& map, Rectangle hud) {
    if (map.width <= 0 || map.height <= 0 || hud.x <= 16) return {};
    const float scale = std::min({(hud.x - 16) / map.width, hud.height / map.height, 260.0f / map.width});
    const float w = std::round(map.width * scale), h = std::round(map.height * scale);
    return {std::round(hud.x - 10 - w), std::round(hud.y + (hud.height - h) / 2), w, h};
}

Vector2 MinimapPosition(const MapData& map, Rectangle bounds, Vector2 world) {
    return {bounds.x + bounds.width * std::clamp(world.x / (map.width * map.cell_size), 0.f, 1.f),
            bounds.y + bounds.height * std::clamp(world.y / (map.height * map.cell_size), 0.f, 1.f)};
}

void DrawMinimap(const GameState& state, Rectangle hud, const Texture2D* preview) {
    const auto& map = state.map;
    const Rectangle bounds = MinimapBounds(map, hud);
    if (bounds.width < 1 || bounds.height < 1 || map.cell_size <= 0) return;
    DrawRectangleRec({bounds.x - 3, bounds.y - 3, bounds.width + 6, bounds.height + 6}, Color{16, 20, 27, 235});
    if (preview) {
        // The lobby preview fits the full map in a square. Crop the letterboxing.
        const float scale = std::min(float(preview->width) / map.width, float(preview->height) / map.height);
        const float w = map.width * scale, h = map.height * scale;
        const Rectangle src{(preview->width - w) / 2, (preview->height - h) / 2, w, h};
        DrawTexturePro(*preview, src, bounds, {}, 0, Color{190, 196, 205, 255});
    } else {
        DrawRectangleRec(bounds, Color{93, 110, 63, 255});
        const float w = bounds.width / map.width, h = bounds.height / map.height;
        for (int y = 0; y < map.height; ++y) {
            for (int x = 0; x < map.width; ++x) {
                if (map.GetTile({x, y}) == TileType::Water)
                    DrawRectangleRec({bounds.x + x * w, bounds.y + y * h, w, h}, Color{37, 91, 128, 255});
            }
        }
    }
    DrawRectangleLinesEx(bounds, 1, kBorder);
    for (const auto& castle : state.castles) {
        const auto p = MinimapPosition(map, bounds, map.CellCenterWorld(castle.cell));
        DrawRectangle(int(p.x) - 5, int(p.y) - 5, 11, 11, BLACK);
        DrawRectangle(int(p.x) - 4, int(p.y) - 4, 9, 9, TeamUiColor(castle.team));
    }
    const float radius = std::clamp(std::min(bounds.width, bounds.height) / 25, 2.5f, 4.f);
    // Pin the local wizard first. Separate coincident markers at spawns and in melee.
    std::vector<Vector2> occupied;
    occupied.reserve(state.players.size());
    const auto place = [&](Vector2 point) {
        const float gap = radius * 2 + 1;
        const auto free = [&](Vector2 p) {
            for (Vector2 other : occupied) {
                const float dx = other.x - p.x, dy = other.y - p.y;
                if (dx * dx + dy * dy < gap * gap - 0.01f) return false;
            }
            return true;
        };
        if (free(point)) return point;
        // Try small offsets first so nearly separated players stay close to their true position.
        constexpr Vector2 directions[] = {{0,-1}, {0,1}, {1,0}, {-1,0}, {1,-1}, {-1,1}, {-1,-1}, {1,1}};
        for (float step = gap / 4; step <= gap * 2; step += gap / 4) {
            for (const auto& dir : directions) {
                const Vector2 p{point.x + dir.x * step, point.y + dir.y * step};
                if (CheckCollisionPointRec(p, bounds) && free(p)) return p;
            }
        }
        return point;
    };
    for (bool local : {true, false}) {
        for (const auto& player : state.players) {
            if ((player.id == state.local_player_id) != local) continue;
            const auto p = place(MinimapPosition(map, bounds, player.pos));
            occupied.push_back(p);
            if (local) DrawCircleV(p, radius + 3, WHITE);
            DrawCircleV(p, radius + 1.4f, BLACK);
            DrawCircleV(p, radius, player.team == Constants::kTeamRed ? Color{255, 66, 65, 255} : Color{61, 152, 255, 255});
            if (!player.alive) DrawCircleV(p, radius * 0.6f, BLACK);
        }
    }
}

void DrawMatchHud(const GameState& state, const RosterAssets& assets) {
    const auto [left_team, right_team] = CastleTeamOrder(state);
    const int screen_w = GetScreenWidth();
    const float panel_width = std::min(320.0f, screen_w * 0.5f - 115.0f);
    const Rectangle left_panel = {12.0f, 10.0f, panel_width, 62.0f};
    const Rectangle right_panel = {screen_w - panel_width - 12.0f, 10.0f, panel_width, 62.0f};
    const bool castle_mode = state.match.mode_type == MatchModeType::CastleCharge;
    const Rectangle center_panel = {static_cast<float>(screen_w / 2 - 96), 10.0f, 192.0f, left_panel.height};

    auto draw_castle_panel = [&](const Rectangle& rect, const CastleState* castle, bool right_align) {
        DrawRectangleRec(rect, Color{0, 0, 0, 148});
        DrawRectangleLinesEx(rect, 1.0f, Color{72, 82, 96, 255});
        if (castle == nullptr) {
            return;
        }
        const float bar_x = rect.x + 12.0f;
        const float bar_w = rect.width - 128.0f;
        const float bar_y = rect.y + 12.0f;
        const float ratio =
            castle->energy_needed_for_next_level > 0.0f
                ? std::clamp(castle->energy_into_current_level / castle->energy_needed_for_next_level, 0.0f, 1.0f)
                : 0.0f;
        DrawRectangleRec({bar_x, bar_y, bar_w, 12.0f}, Color{52, 58, 68, 255});
        DrawRectangleRec({bar_x, bar_y, bar_w * ratio, 12.0f},
                         castle->team == Constants::kTeamRed ? Color{208, 96, 96, 255} : Color{104, 160, 242, 255});
        DrawRectangleLinesEx({bar_x, bar_y, bar_w, 12.0f}, 1.0f, Color{16, 18, 24, 255});
        const std::string energy_text =
            TextFormat("%d / %d", static_cast<int>(std::round(castle->energy_into_current_level)),
                       static_cast<int>(std::round(castle->energy_needed_for_next_level)));
        const int energy_x = right_align
                                 ? static_cast<int>(rect.x + rect.width - 12.0f - MeasureText(energy_text.c_str(), 16))
                                 : static_cast<int>(bar_x + bar_w + 8.0f);
        DrawText(energy_text.c_str(), energy_x, static_cast<int>(rect.y + 8.0f), 16, RAYWHITE);
        const std::string level_text = TextFormat("%s Castle  Lv %d", TeamDisplayName(castle->team), castle->level);
        const int level_x = right_align
                                ? static_cast<int>(rect.x + rect.width - 12.0f - MeasureText(level_text.c_str(), 18))
                                : static_cast<int>(rect.x + 12.0f);
        DrawText(level_text.c_str(), level_x, static_cast<int>(rect.y + 32.0f), 18, TeamUiColor(castle->team));
    };

    draw_castle_panel(left_panel, CastleForTeam(state, left_team), false);
    draw_castle_panel(right_panel, CastleForTeam(state, right_team), true);

    const auto local = std::find_if(state.players.begin(), state.players.end(),
                                    [&](const Player& p) { return p.id == state.local_player_id; });
    const auto roster = [&](Rectangle panel, int team) {
        const bool friendly = local != state.players.end() && local->id >= 0 && local->team == team &&
                              assets.sprites.IsLoaded();
        if (friendly) {
            // Extend only the friendly table inward, keeping the castle and clock fixed.
            panel.width = std::min(416.f, screen_w * .5f - 85.f);
            if (team == right_team) panel.x = screen_w - panel.width - 12;
        }
        DrawRoster(state, panel, team, friendly ? &assets : nullptr);
    };
    roster(left_panel, left_team);
    roster(right_panel, right_team);

    DrawRectangleRec(center_panel, Color{0, 0, 0, 148});
    DrawRectangleLinesEx(center_panel, 1.0f, Color{72, 82, 96, 255});
    const int total_seconds = std::max(0, static_cast<int>(std::ceil(state.match.time_remaining)));
    const bool best_of = state.match.mode_type == MatchModeType::BestOfKills;
    const char* clock = best_of
        ? TextFormat("First to %d", state.match.best_of_target_kills)
        : TextFormat("Time: %d:%02d", total_seconds / 60, total_seconds % 60);
    DrawText(clock, (screen_w - MeasureText(clock, 18)) / 2, static_cast<int>(center_panel.y + 5.0f), 18, RAYWHITE);
    const char* mode = castle_mode ? "Castle Charge" : best_of ? "Best Of" : "Most Kills";
    DrawText(mode, (screen_w - MeasureText(mode, 16)) / 2, static_cast<int>(center_panel.y + 24.0f), 16, kMuted);
    const auto kills = [&](int team) {
        return team == Constants::kTeamRed ? state.match.red_team_kills : state.match.blue_team_kills;
    };
    const char* objective = castle_mode ? "First to castle Lv 5" :
        TextFormat("%s %d  %s %d", TeamDisplayName(left_team), kills(left_team), TeamDisplayName(right_team), kills(right_team));
    DrawText(objective, (screen_w - MeasureText(objective, 14)) / 2, static_cast<int>(center_panel.y + 43.0f), 14,
             RAYWHITE);
    if (castle_mode) {
        for (const auto& player : state.players) {
            if (player.id != state.local_player_id || !player.awaiting_respawn) continue;
            const int seconds = std::max(1, static_cast<int>(std::ceil(player.respawn_remaining)));
            TableText(TextFormat("Respawn in %ds", seconds), screen_w / 2, kTableTop, 20, RAYWHITE, true);
            break;
        }
    }
}

namespace {
void DrawTeamSummary(const GameState& state, Rectangle rect, int team, int rows) {
    const bool blue = team == Constants::kTeamBlue;
    const Color accent = blue ? kBlue : kRed;
    const int left = int(rect.x) + 14, right = int(rect.x + rect.width) - 14;
    const int top = int(rect.y), bottom = top + int(rect.height);
    DrawRectangleRec(rect, Color{26, 31, 38, 220});
    DrawRectangleLinesEx(rect, 1, kBorder);
    DrawText(blue ? "Blue Team" : "Red Team", left, top + 10, 22, accent);
    const bool castle_mode = state.match.mode_type == MatchModeType::CastleCharge;
    const char* heading = castle_mode ? "Energy" : "Kills";
    DrawText(heading, right - MeasureText(heading, 16), top + 13, 16, kMuted);

    const int count = int(std::count_if(state.players.begin(), state.players.end(),
                                        [team](const Player& p) { return p.team == team; }));
    const int row_height = std::min(28, (bottom - top - 80) / std::max(1, rows));
    const int font = std::clamp(row_height - 4, 14, 20);
    const int visible = std::max(1, (bottom - top - 80) / std::max(18, row_height));
    static int offset[Constants::kTeamCount] = {};
    auto& first = offset[team];
    if (CheckCollisionPointRec(GetMousePosition(), rect)) first -= int(GetMouseWheelMove());
    first = std::clamp(first, 0, std::max(0, count - visible));
    if (count > visible) {
        DrawText(TextFormat("%d-%d / %d", first + 1, first + visible, count), left + 130, top + 13, 16, kMuted);
    }
    int row = -first;
    for (const auto& player : state.players) {
        if (player.team != team) continue;
        if (row >= visible) break;
        if (row >= 0) {
            const int y = top + 42 + row * std::max(18, row_height);
            const auto* name = player.name.empty() ? TextFormat("Player %d", player.id) : player.name.c_str();
            const auto* score = castle_mode ? TextFormat("%.2f", player.castle_energy) : TextFormat("%d", player.kills);
            const int score_x = right - MeasureText(score, font);
            BeginScissorMode(left, y, score_x - left - 12, font + 4);
            DrawText(name, left, y, font, RAYWHITE);
            EndScissorMode();
            DrawText(score, score_x, y, font, RAYWHITE);
        }
        ++row;
    }
    DrawLine(left, bottom - 36, right, bottom - 36, kBorder);
    const int kills = blue ? state.match.blue_team_kills : state.match.red_team_kills;
    const char* total = TextFormat("Total kills   %d", kills);
    if (castle_mode) {
        for (const auto& castle : state.castles) {
            if (castle.team == team) total = TextFormat("Lv %d    %.2f energy    %d kill%s",
                                                       castle.level, castle.total_energy, kills, kills == 1 ? "" : "s");
        }
    }
    DrawText(total, left, bottom - 27, MeasureText(total, 18) > right - left ? 14 : 18, accent);
}

void DrawProgress(const GameState& state, Rectangle rect) {
    const auto& match = state.match;
    const bool castle = match.mode_type == MatchModeType::CastleCharge;
    DrawRectangleRec(rect, Color{26, 31, 38, 220});
    DrawRectangleLinesEx(rect, 1, kBorder);
    DrawText(castle ? "Castle energy" : "Team kills", int(rect.x) + 14, int(rect.y) + 10, 20, RAYWHITE);
    const auto [left_team, right_team] = CastleTeamOrder(state);
    DrawText(TeamDisplayName(left_team), int(rect.x + rect.width) - 136, int(rect.y) + 12, 16, TeamUiColor(left_team));
    DrawText(TeamDisplayName(right_team), int(rect.x + rect.width) - 64, int(rect.y) + 12, 16, TeamUiColor(right_team));
    const Rectangle plot{rect.x + 62, rect.y + 44, rect.width - 92, rect.height - 70};
    float high = float(std::max(1, std::max(match.red_team_kills, match.blue_team_kills)));
    if (castle) {
        high = 1;
        for (const auto& c : state.castles) high = std::max(high, float(c.total_energy));
    }
    const int capacity = std::max(1, int(plot.height / 26));
    const float interval = high / capacity;
    const float scale = std::pow(10.0f, std::max(0.0f, std::floor(std::log10(interval))));
    float step = scale;
    for (float multiple : {1.0f, 2.0f, 2.5f, 5.0f, 10.0f}) {
        step = std::ceil(scale * multiple);
        if (step >= interval) break;
    }
    const int ticks = int(std::ceil(high / step));
    high = ticks * step;
    for (int i = 0; i <= ticks; ++i) {
        const float y = plot.y + plot.height * (1 - float(i) / ticks);
        DrawLineEx({plot.x, y}, {plot.x + plot.width, y}, 1, kBorder);
        const auto* label = TextFormat("%.0f", i * step);
        DrawText(label, int(plot.x) - 8 - MeasureText(label, 14), int(y) - 7, 14, kMuted);
    }
    const float duration = std::max(1.0f, match.elapsed_seconds);
    const auto segment = [&](float t0, float t1, float a, float b, Color color) {
        DrawLineEx({plot.x + plot.width * t0 / duration, plot.y + plot.height * (1 - a / high)},
                   {plot.x + plot.width * t1 / duration, plot.y + plot.height * (1 - b / high)}, 2.5f, color);
    };
    if (castle) {
        for (size_t i = 1; i < match.charge_timeline.size(); ++i) {
            const auto& a = match.charge_timeline[i - 1];
            const auto& b = match.charge_timeline[i];
            segment(a.elapsed_seconds, b.elapsed_seconds, a.red_energy, b.red_energy, kRed);
            segment(a.elapsed_seconds, b.elapsed_seconds, a.blue_energy, b.blue_energy, kBlue);
        }
    } else {
        for (size_t i = 1; i < match.kill_timeline.size(); ++i) {
            const auto& a = match.kill_timeline[i - 1];
            const auto& b = match.kill_timeline[i];
            segment(a.elapsed_seconds, b.elapsed_seconds, a.red_team_kills, b.red_team_kills, kRed);
            segment(a.elapsed_seconds, b.elapsed_seconds, a.blue_team_kills, b.blue_team_kills, kBlue);
        }
    }
    for (int i = 0; i <= 4; ++i) {
        const int seconds = int(std::round(duration * i / 4));
        const auto* label = TextFormat("%d:%02d", seconds / 60, seconds % 60);
        DrawText(label, int(plot.x + plot.width * i / 4) - MeasureText(label, 14) / 2, int(plot.y + plot.height) + 6, 14, kMuted);
    }
}
}  // namespace

void DrawPostMatch(const GameState& state, int winning_team) {
    const int w = GetScreenWidth(), h = GetScreenHeight();
    DrawRectangle(0, 0, w, h, Color{13, 15, 19, 255});
    const float width = std::min(1040, w - 32);
    const Rectangle panel{(w - width) / 2, 20, width, float(h - 130)};
    DrawRectangleRec(panel, Color{20, 24, 30, 245});
    DrawRectangleLinesEx(panel, 1, kBorder);

    const auto* winner = winning_team == Constants::kTeamRed ? "Red Team Wins" :
                         winning_team == Constants::kTeamBlue ? "Blue Team Wins" : "Draw";
    const bool castle = state.match.mode_type == MatchModeType::CastleCharge;
    const bool goal = castle && std::any_of(state.castles.begin(), state.castles.end(),
                        [](const auto& c) { return c.level >= Constants::kCastleVictoryLevel; });
    const auto* title = castle ? (goal ? "Castle Charge   /   Level 5" : "Castle Charge   /   Time up") : "Match Summary";
    DrawText(title, int(panel.x) + 20, int(panel.y) + 18, 26, RAYWHITE);
    DrawText(winner, int(panel.x + width) - 20 - MeasureText(winner, 24), int(panel.y) + 20, 24, Color{255, 228, 120, 255});

    const int blue_count = int(std::count_if(state.players.begin(), state.players.end(),
                               [](const Player& p) { return p.team == Constants::kTeamBlue; }));
    const int rows = std::max(blue_count, int(state.players.size()) - blue_count);
    const float team_h = std::min(float(std::max(176, 82 + 26 * rows)), panel.height - 204);
    const auto [left_team, right_team] = CastleTeamOrder(state);
    const Rectangle left{panel.x + 20, panel.y + 62, width / 2 - 28, team_h};
    const Rectangle right{panel.x + width / 2 + 8, left.y, left.width, team_h};
    DrawTeamSummary(state, left, left_team, rows);
    DrawTeamSummary(state, right, right_team, rows);
    DrawProgress(state, {left.x, left.y + team_h + 14, width - 40, panel.height - team_h - 96});

    const Rectangle leave_button = {float(w / 2 - 80), float(h - 92), 160, 42};
    DrawRectangleRec(leave_button, Color{64, 72, 86, 255});
    DrawRectangleLinesEx(leave_button, 1.0f, Color{120, 130, 148, 255});
    DrawText("Leave", int(leave_button.x + (leave_button.width - MeasureText("Leave", 24)) * 0.5f),
             int(leave_button.y + 9), 24, RAYWHITE);
}
