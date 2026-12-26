#include "ui/ui_match.h"
#include "ui/game_theme.h"

#include <algorithm>
#include <cmath>
#include <tuple>

#include <raylib.h>
#include <rlgl.h>

#include "assets/objects_database.h"
#include "assets/sprite_metadata.h"
#include "core/constants.h"
#include "game/staff_orb.h"
#include "gameplay/equipment_registry.h"
#include "gameplay/rune_rules.h"
#include "gameplay/weapon_mastery.h"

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
        case RuneType::Arcane:
            return "arcane_rune";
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
        const int index = row.count;
        add(weapon->hud_icon_animation, 0, player.melee_cooldown_remaining,
            attack ? attack->cooldown_seconds : Constants::kMeleeCooldownSeconds);
        if (row.count > index && player.weapon_mastery) row.mastery_icon = index;
    }
    const auto* mobility = assets.equipment.ResolveMobility(player);
    const auto* hook = assets.equipment.ResolveEquippedItem(player, EquipmentSlot::Mobility);
    if (hook && mobility && mobility->kind == EquipmentActionKind::GrapplingHook) {
        add(hook->hud_icon_animation, 0, player.grappling_cooldown_remaining, player.grappling_cooldown_total);
    }
    // Mastery stays equipped even when the primary weapon is dropped.
    if (player.weapon_mastery)
        add("weapon_mastery", 0, player.mastery_cooldown_remaining, player.mastery_cooldown_total);
    if (player.stat_upgrades.health) row.icons[row.count++].stat = RosterStat::Health;
    if (player.stat_upgrades.mana) row.icons[row.count++].stat = RosterStat::Mana;
    return row;
}

namespace {
constexpr Color kBlue{120, 170, 255, 255}, kRed{255, 120, 120, 255};
constexpr Color kBorder = GameUi::edge, kMuted{180, 188, 205, 255};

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

void DrawLoadout(const RosterLoadout& row, const RosterAssets& assets, const GameState& state, const Player& player,
                 int x, int y, int size) {
    const auto& texture = assets.sprites.GetTexture();
    for (int i = 0; i < row.count; ++i, x += size + 2) {
        const auto& icon = row.icons[i];
        const Rectangle dst{float(x), float(y), float(size), float(size)};
        if (icon.stat != RosterStat::None) {
            DrawStatUpgradeIcon(x + size / 2, y + size / 2, icon.stat == RosterStat::Health, 1);
            continue;
        }
        if (i == row.mastery_icon) DrawWeaponMasteryFrame(assets, state, player, dst);
        DrawTexturePro(texture, icon.source, dst, {-1, -1}, 0, {0, 0, 0, 175});
        DrawTexturePro(texture, icon.source, dst, {}, 0, WHITE);
        if (icon.cooldown > 0) {
            const float half = size * .5f;
            const float radius = i == row.mastery_icon ? half * .75f : half;
            DrawCircleSector({x + half, y + half}, radius, -90, -90 + 360 * icon.cooldown, 20, {0, 0, 0, 140});
        }
        if (icon.charges > 0) {
            const char* text = TextFormat("%d", icon.charges);
            const int font = 10;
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
    const int font = row_height >= 18 ? 20 : 10;
    TableText("Name", left, kTableTop, font, accent);
    TableText("K", kills, kTableTop, font, accent, true);
    TableText("D", kills + column, kTableTop, font, accent, true);
    TableText("A", kills + 2 * column, kTableTop, font, accent, true);
    int y = kTableTop + row_height;
    for (const Player& player : state.players) {
        if (player.team != team) continue;
        const Color color = player.alive ? RAYWHITE : kMuted;
        const char* name = player.name.empty() ? TextFormat("Player %d", player.id) : player.name.c_str();
        if (player.LeftMatch()) name = TextFormat("(left) %s", name);
        const auto row = friendly && !player.LeftMatch() ? BuildRosterLoadout(player, *friendly) : RosterLoadout{};
        const int available = kills - column / 2 - left - 3;
        const int size = row.count ? std::clamp((available - 32) / row.count - 2, 1, row_height) : 0;
        const int name_width = std::max(1, available - (row.count ? (size + 2) * row.count + 6 : 0));
        const int measured = MeasureText(name, font);
        const bool clip = measured > name_width;
        if (clip) BeginScissorMode(left - 1, y - 1, name_width, row_height);
        TableText(name, left, y, font, player.id == state.local_player_id ? Color{255, 227, 139, 255} : color);
        if (clip) EndScissorMode();
        if (row.count) {
            DrawLoadout(row, *friendly, state, player, left + std::min(measured, name_width) + 6,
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

// A square fan starting at twelve o'clock. Slice at the corners so each link
// fills clockwise in its original texture coordinates, including the corners.
static void DrawChainProgress(Texture2D texture, Rectangle src, Rectangle dst, float progress) {
    constexpr Vector2 corners[] = {{.5f, 0}, {1, 0}, {1, 1}, {0, 1}, {0, 0}, {.5f, 0}};
    constexpr float stops[] = {0, .125f, .375f, .625f, .875f, 1};
    const float dx = std::sin(progress * 2 * PI);
    const float dy = -std::cos(progress * 2 * PI);
    const float scale = .5f / std::max(std::abs(dx), std::abs(dy));
    const Vector2 tip{.5f + dx * scale, .5f + dy * scale};
    const auto vertex = [&](Vector2 uv) {
        rlTexCoord2f((src.x + uv.x * src.width) / texture.width, (src.y + uv.y * src.height) / texture.height);
        rlVertex2f(dst.x + uv.x * dst.width, dst.y + uv.y * dst.height);
    };
    rlSetTexture(texture.id);
    rlBegin(RL_TRIANGLES);
    rlColor4ub(255, 255, 255, 255);
    for (int i = 1; i < 6 && stops[i - 1] < progress; ++i) {
        vertex({.5f, .5f});
        vertex(stops[i] <= progress ? corners[i] : tip);
        vertex(corners[i - 1]);
    }
    rlEnd();
    rlSetTexture(0);
}

void DrawWeaponMasteryFrame(const RosterAssets& assets, const GameState& state, const Player& player, Rectangle dst) {
    const auto& sprites = assets.sprites;
    if (!player.weapon_mastery || !sprites.HasAnimation("weapon_mastery_frame")) return;
    const bool charging = player.mastery_charge_seconds > 0 && !player.MasteryCharged();
    const auto& texture = sprites.GetTexture();
    const auto frame = sprites.GetFrameByIndex(charging ? "weapon_mastery_charging" : "weapon_mastery_frame",
                                                "default", 0);
    if (player.mastery_cooldown_remaining > 0 && player.mastery_cooldown_total > 0) {
        DrawTexturePro(texture, frame, dst, {}, 0, {131, 118, 102, 120});
        const float progress = 1.f - player.mastery_cooldown_remaining / player.mastery_cooldown_total;
        DrawChainProgress(texture, frame, dst, std::clamp(progress, 0.f, 1.f));
        return;
    }
    DrawTexturePro(texture, frame, dst, {}, 0, WHITE);
    if (player.mastery_charge_seconds > 0 || !state.match.match_running ||
        ReadyWeaponMastery(player, assets.equipment, state) == MasteryAction::None) return;
    const float elapsed = std::fmod(state.match.elapsed_seconds, 1.65f);
    int count = 0;
    float fps = 0;
    if (sprites.GetAnimationStats("weapon_mastery_shine", "default", count, fps) && elapsed * fps < count) {
        const auto glint = sprites.GetFrame("weapon_mastery_shine", "default", elapsed);
        DrawTexturePro(texture, glint, dst, {}, 0, WHITE);
    }
}

void DrawMasteryChargeBar(Rectangle hud, float scale, const Player& player, bool has_statuses, float time) {
    if (!player.alive || player.mastery_charge_seconds <= 0) return;
    const int width = int(std::round(148 * scale));
    const int height = int(std::round(5 * scale));
    const int x = int(hud.x + (hud.width - width) / 2);
    const int y = int(hud.y - (has_statuses ? 38 : 13) * scale);
    const float ratio = std::clamp(player.mastery_charge_seconds / Constants::kMasteryChargeSeconds, 0.f, 1.f);
    const int fill = int(std::round(width * ratio));
    const bool ready = player.MasteryCharged();
    const Color light{255, 246, 173, 255};
    const Color edge = ready ? light : Color{188, 145, 71, 255};
    DrawRectangle(x - 3, y - 3, width + 6, height + 6, {24, 21, 28, 240});
    DrawRectangleLines(x - 2, y - 2, width + 4, height + 4, edge);
    DrawRectangle(x, y, width, height, {68, 61, 58, 255});
    DrawRectangle(x, y, fill, height, ready ? GOLD : Color{226, 154, 38, 255});
    DrawRectangle(x, y, fill, std::max(1, height / 3), light);
    if (ready) {
        DrawRectangle(x, y, width, height, Fade(light, .36f + .3f * std::sin(time * 9)));
    } else {
        DrawRectangle(x + fill - 1, y - 1, 2, height + 2, WHITE);
    }
}

void DrawChargedWeaponGlow(const Texture2D& texture, Rectangle source, Rectangle dst, float time) {
    // Expand the actual icon silhouette behind the chain. The outer ring
    // reaches ten screen pixels at the default HUD scale.
    const float pulse = .5f + .5f * std::sin(time * 9.f);
    const Vector2 center{dst.x + dst.width * .5f, dst.y + dst.height * .5f};
    BeginBlendMode(BLEND_ADDITIVE);
    DrawCircleGradient(int(center.x), int(center.y), dst.width * .68f,
                       Fade(ORANGE, .48f + .18f * pulse), Fade(GOLD, 0));
    for (int ring = 1; ring <= 3; ++ring) {
        const float radius = dst.width * ring / 18.f;
        const auto gold = Fade({255, 187, 48, 255}, (.33f + .12f * pulse) / ring);
        for (int i = 0; i < 8; ++i) {
            const float angle = (i + .5f * ring) * PI / 4;
            auto offset = dst;
            offset.x += std::round(radius * std::cos(angle));
            offset.y += std::round(radius * std::sin(angle));
            DrawTexturePro(texture, source, offset, {}, 0, gold);
        }
    }
    EndBlendMode();
}

static void DrawLoadoutTooltip(Rectangle anchor, const char* name, const char* description, const std::string& hint,
                               const char* price, Color accent) {
    const int available = GetScreenWidth() - 28;
    const int body = std::min(GameUi::FitText(description, available), GameUi::FitText(hint.c_str(), available));
    const float title = 20.0f;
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
    GameUi::Panel({float(x), float(y), float(width), float(height)});
    // Embolden the built-in pixel font with a one-pixel overstrike.
    for (int dx : {0, 1}) {
        DrawTextEx(font, name, {float(x + pad + dx), float(y + pad)}, title, spacing, RAYWHITE);
    }
    DrawText(price, x + width - pad - MeasureText(price, body), y + pad + 2, body, accent);
    DrawText(description, x + pad, y + pad + title + 6, body, Color{218, 225, 236, 255});
    if (!hint.empty()) DrawText(hint.c_str(), x + pad, y + height - pad - body, body, kMuted);
}

void DrawStatUpgradeIcon(int center_x, int center_y, bool health, int scale) {
    // Two 11-pixel gems. Keep the upgrades distinct from consumable potions.
    static constexpr const char* heart[] = {
        "           ",
        "  111 111  ",
        " 144414441 ",
        "14554333431",
        "14543333321",
        "14333333221",
        " 133333221 ",
        "  1333221  ",
        "   13221   ",
        "    121    ",
        "     1     ",
    };
    static constexpr const char* mana_spark[] = {
        "     1     ",
        "    141    ",
        "    141    ",
        "   15431   ",
        " 114543311 ",
        "14444333331",
        " 113333211 ",
        "   13321   ",
        "    131    ",
        "    131    ",
        "     1     ",
    };
    static constexpr Color red[] = {{96, 36, 57, 255}, {168, 44, 58, 255}, {232, 65, 72, 255},
                                    {255, 139, 128, 255}, {255, 236, 196, 255}};
    static constexpr Color blue[] = {{27, 55, 102, 255}, {35, 91, 178, 255}, {51, 154, 231, 255},
                                     {110, 214, 254, 255}, {209, 250, 255, 255}};
    for (int y = 0; y < 11; ++y) {
        const char* row = health ? heart[y] : mana_spark[y];
        for (int x = 0; x < 11; ++x) {
            if (row[x] == ' ') continue;
            DrawRectangle(center_x - 11 * scale / 2 + scale * x, center_y - 11 * scale / 2 + scale * y,
                          scale, scale, (health ? red : blue)[row[x] - '1']);
        }
    }
}

void DrawMasteryStatusTooltip(Rectangle anchor, const StatusEffectInstance& status) {
    const std::string timer = TextFormat("%.1f s", status.remaining_seconds);
    if (status.type == StatusEffectType::Maimed) {
        DrawLoadoutTooltip(anchor, "Maimed", "Move 25% slower and lose 1 HP per tile traveled.",
                           "Stand still to stop the bleeding.", timer.c_str(), RED);
    } else if (status.type == StatusEffectType::SwordHaste) {
        DrawLoadoutTooltip(anchor, "Sword Haste", "+25% movement speed and +50% attack speed.",
                           "", timer.c_str(), GOLD);
    }
}

void DrawStatUpgradeTooltip(Rectangle anchor, bool health) {
    const char* description = health ? TextFormat("Increase maximum HP by %d.", Constants::kCastleHealthBonus)
                                     : TextFormat("Increase maximum mana by %d.", Constants::kCastleManaBonus);
    DrawLoadoutTooltip(anchor, health ? "Health" : "Mana", description, "Keeps the same percentage filled.",
                       "1 skill point", GOLD);
}

void DrawChainTooltip(Rectangle anchor) {
    DrawLoadoutTooltip(anchor, "Grappling Chain", "Pull yourself to an anchor.",
                       "With Tide Hook, grapple wizards or use mastery to reel them in.", "", GOLD);
}

void DrawStaffTooltip(Rectangle anchor, const SpriteMetadataLoader& sprites) {
    struct Interaction { RuneType rune; const char* name; std::string effect; };
    const Interaction rows[] = {
        {RuneType::Fire, "Fire", TextFormat("%d damage + %g burn damage/s for %g s.", StaffOrb::kFireDamage,
                                           Constants::kBurningDamagePerSecond, Constants::kBurningStatusDurationSeconds)},
        {RuneType::Water, "Water", TextFormat("Ally gains %d mana. Foe loses %d and slows.",
                                              StaffOrb::kManaRestore, StaffOrb::kManaDrain)},
        {RuneType::Earth, "Earth", TextFormat("Heal an ally for %d HP.", StaffOrb::kHeal)},
        {RuneType::Arcane, "Arcane", TextFormat("Blink up to %g tiles onto land.", StaffOrb::kArcaneRangeTiles)},
    };
    const int font = GetScreenWidth() < 800 ? 10 : 20;
    const int row_h = font + 10;
    const int name_w = MeasureText("Arcane", font) + 14;
    const auto price = [](RuneType rune) { return TextFormat("%g mana", StaffOrb::ManaCost(rune)); };
    const int pad = 12;
    const char* hint = "Swing through a rune to fire along your aim.";
    int width = MeasureText(hint, font) + 2 * pad;
    for (const auto& row : rows)
        width = std::max(width, 3 * pad + row_h + name_w + MeasureText(row.effect.c_str(), font) +
                                MeasureText(price(row.rune), font));
    const int height = 2 * pad + 6 * row_h + 4;
    const int x = std::clamp(int(anchor.x + anchor.width) - width, 4, std::max(4, GetScreenWidth() - width - 4));
    const int y = std::max(4, int(anchor.y) - height - 8);
    GameUi::Panel({float(x), float(y), float(width), float(height)});
    DrawText("Staff", x + pad, y + pad, font, RAYWHITE);
    DrawText(hint, x + pad, y + pad + row_h, font, kMuted);
    int top = y + pad + 2 * row_h;
    DrawLine(x + pad, top - 1, x + width - pad, top - 1, kBorder);
    for (const auto& row : rows) {
        const auto src = sprites.GetFrameByIndex(GetRuneSpriteAnimationKey(row.rune), "default", 0);
        const float size = float(row_h - 4);
        DrawTexturePro(sprites.GetTexture(), src, {float(x + pad), float(top + 6), size, size}, {}, 0, WHITE);
        const int baseline = top + 9;
        DrawText(row.name, x + pad + row_h, baseline, font, RAYWHITE);
        DrawText(row.effect.c_str(), x + pad + row_h + name_w, baseline, font, {218, 225, 236, 255});
        const char* cost = price(row.rune);
        DrawText(cost, x + width - pad - MeasureText(cost, font), baseline, font, {126, 202, 255, 255});
        top += row_h;
    }
}

void DrawMasteryTooltip(Rectangle anchor, const std::string& binding, const Player* weapon_owner,
                        const EquipmentRegistry& equipment) {
    const std::string action = TextFormat("Hold %s for %g s, then release.", binding.c_str(), Constants::kMasteryChargeSeconds);
    if (!weapon_owner) {
        DrawLoadoutTooltip(anchor, "Weapon Mastery", "Unlock a special for Sword, Hammer or Tide Hook.",
                           action, "1 skill point", GOLD);
        return;
    }
    const auto* attack = equipment.ResolvePrimaryAttack(*weapon_owner);
    if (!attack) return;
    const std::string cooldown = TextFormat("%g s", attack->mastery_cooldown_seconds);
    const std::string hint = weapon_owner->weapon_mastery ? action : "Unlock Weapon Mastery at your castle.";
    if (attack->mastery == MasteryAction::SwordDash) {
        DrawLoadoutTooltip(anchor, "Sword Dash",
                           TextFormat("Dash %g tiles. Gain +25%% move and +50%% attack speed for 3 s.", Constants::kSwordDashTiles),
                           hint, cooldown.c_str(), GOLD);
    } else if (attack->mastery == MasteryAction::HeavyStrike) {
        DrawLoadoutTooltip(anchor, "Heavy Strike",
                           TextFormat("Stun enemies in the impact area for %g s.", Constants::kHeavyStrikeStunSeconds),
                           hint, cooldown.c_str(), GOLD);
    } else if (attack->mastery == MasteryAction::ReelIn) {
        const auto* mobility = equipment.ResolveMobility(*weapon_owner);
        if (!mobility || mobility->kind != EquipmentActionKind::GrapplingHook) {
            DrawLoadoutTooltip(anchor, "Wide Swing", "Sweep 1.5x farther and maim enemies for 8 s.",
                               hint + " Chain changes this to Reel In.", cooldown.c_str(), GOLD);
        } else {
            DrawLoadoutTooltip(anchor, "Reel In", "Pull an ally or enemy to you. Maim enemies for 8 s.", hint, cooldown.c_str(), GOLD);
        }
    }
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
        case RuneType::Arcane:
            name = "Arcane Rune";
            description = "Beside Fire, blast 5 tiles away. Beside Earth, cast Rolling Band.";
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
    DrawLoadoutTooltip(anchor, name, description, hint, price, mana);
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
    DrawRectangleRec({bounds.x - 3, bounds.y - 3, bounds.width + 6, bounds.height + 6}, GameUi::panel);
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
                else if (map.tall_grass.At(x, y) != GrassSpecies::None)
                    DrawRectangleRec({bounds.x + x * w, bounds.y + y * h, w, h}, Color{66, 83, 35, 255});
            }
        }
    }
    DrawRectangleLinesEx(bounds, 2, kBorder);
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
    const int viewer_team = state.LocalTeam();
    for (bool local : {true, false}) {
        for (const auto& player : state.players) {
            if ((player.id == state.local_player_id) != local || player.NotVisibleTo(viewer_team)) continue;
            const auto p = place(MinimapPosition(map, bounds, player.pos));
            occupied.push_back(p);
            if (local) DrawCircleV(p, radius + 3, WHITE);
            const float alpha = player.OpacityTo(viewer_team) / 255.f;
            DrawCircleV(p, radius + 1.4f, Fade(BLACK, alpha));
            const Color tint = player.team == Constants::kTeamRed ? Color{255, 66, 65, 255} : Color{61, 152, 255, 255};
            DrawCircleV(p, radius, Fade(tint, alpha));
            if (!player.alive) DrawCircleV(p, radius * 0.6f, Fade(BLACK, alpha));
        }
    }
}

namespace {
struct BannerColors {
    Color trim, text, shadow;
};
constexpr BannerColors kVictory{{239, 177, 64, 255}, {255, 246, 190, 255}, {149, 79, 35, 255}};
constexpr BannerColors kDefeat{{220, 91, 77, 255}, {255, 217, 192, 255}, {125, 44, 49, 255}};
constexpr BannerColors kDraw{{138, 167, 202, 255}, {231, 242, 255, 255}, {61, 81, 115, 255}};

void DrawMatchBanner(const char* title, int cx, int cy, int unit, float opacity, BannerColors colors) {
    const int font = 10 * unit;
    const int half = MeasureText(title, font) / 2;
    const int side = half + 11 * unit;
    const Color shadow = Fade({13, 16, 29, 255}, opacity * .92f);
    const Color trim = Fade(colors.trim, opacity);
    const Color ink = Fade(colors.text, opacity);
    // Stepped corners and two small inlays match the pixel HUD.
    DrawRectangle(cx - side, cy - 6 * unit, 2 * side, 12 * unit, shadow);
    for (int sign : {-1, 1}) {
        const int edge = cy + sign * 6 * unit;
        DrawRectangle(cx - side + 2 * unit, sign < 0 ? edge - 2 * unit : edge,
                      2 * side - 4 * unit, 2 * unit, shadow);
        DrawRectangle(cx - side + 2 * unit, sign < 0 ? edge - 2 * unit : edge + unit,
                      2 * side - 4 * unit, unit, trim);
        const int gem = cx + sign * (side - 5 * unit);
        DrawRectangle(gem - unit, cy - 3 * unit, 2 * unit, 6 * unit, trim);
        DrawRectangle(gem - 2 * unit, cy - unit, 4 * unit, 2 * unit, trim);
        DrawRectangle(gem - unit, cy - unit, 2 * unit, 2 * unit, ink);
    }
    DrawText(title, cx - half, cy - font / 2 + unit, font, Fade(colors.shadow, opacity));
    DrawText(title, cx - half, cy - font / 2, font, ink);
}

void DrawMatchStart(const MatchState& match) {
    // The shared match clock stays at zero throughout the loadout countdown.
    constexpr float duration = 1.65f;
    if (!match.match_running || match.elapsed_seconds >= duration) return;
    const float t = match.elapsed_seconds;
    const float enter = std::clamp(t / .16f, 0.f, 1.f);
    const float fade = std::clamp((duration - t) / .4f, 0.f, 1.f);
    const float opacity = (.6f + .4f * enter) * fade;
    const int unit = std::clamp(std::min(GetScreenWidth() / 190, GetScreenHeight() / 110), 2, 8);
    const int cx = GetScreenWidth() / 2;
    const int cy = std::max(120 + 8 * unit, int(GetScreenHeight() * .29f)) -
                   int(std::round(unit * (2 * (1 - enter) * (1 - enter) + 3 * (1 - fade))));
    DrawMatchBanner("MATCH START", cx, cy, unit, opacity, kVictory);
}
}  // namespace

void DrawMatchHud(const GameState& state, const RosterAssets& assets) {
    const auto [left_team, right_team] = CastleTeamOrder(state);
    const int screen_w = GetScreenWidth();
    const float panel_width = std::min(320.0f, screen_w * 0.5f - 115.0f);
    const Rectangle left_panel = {12.0f, 10.0f, panel_width, 62.0f};
    const Rectangle right_panel = {screen_w - panel_width - 12.0f, 10.0f, panel_width, 62.0f};
    const bool castle_mode = state.match.mode_type == MatchModeType::CastleCharge;
    const Rectangle center_panel = {static_cast<float>(screen_w / 2 - 96), 10.0f, 192.0f, left_panel.height};

    auto draw_castle_panel = [&](const Rectangle& rect, const CastleState* castle, bool right_align) {
        GameUi::Panel(rect, 2);
        if (castle == nullptr) {
            return;
        }
        const float bar_x = rect.x + 12.0f;
        const float bar_w = rect.width - 140.0f;
        const float bar_y = rect.y + 12.0f;
        const float ratio =
            castle->energy_needed_for_next_level > 0.0f
                ? std::clamp(castle->energy_into_current_level / castle->energy_needed_for_next_level, 0.0f, 1.0f)
                : 0.0f;
        DrawRectangleRec({bar_x, bar_y, bar_w, 12.0f}, GameUi::slate);
        DrawRectangleRec({bar_x, bar_y, bar_w * ratio, 12.0f},
                         castle->team == Constants::kTeamRed ? Color{208, 96, 96, 255} : Color{104, 160, 242, 255});
        DrawRectangleLinesEx({bar_x, bar_y, bar_w, 12.0f}, 1.0f, Color{16, 18, 24, 255});
        const std::string energy_text =
            TextFormat("%d / %d", static_cast<int>(std::round(castle->energy_into_current_level)),
                       static_cast<int>(std::round(castle->energy_needed_for_next_level)));
        const int energy_size = GameUi::FitText(energy_text.c_str(), 108);
        const int energy_x = right_align
                                 ? static_cast<int>(rect.x + rect.width - 12.0f - MeasureText(energy_text.c_str(), energy_size))
                                 : static_cast<int>(bar_x + bar_w + 8.0f);
        DrawText(energy_text.c_str(), energy_x, int(rect.y) + 18 - energy_size / 2, energy_size, RAYWHITE);
        const std::string level_text = TextFormat("%s Castle  Lv %d", TeamDisplayName(castle->team), castle->level);
        const int level_x = right_align
                                ? static_cast<int>(rect.x + rect.width - 12.0f - MeasureText(level_text.c_str(), 20))
                                : static_cast<int>(rect.x + 12.0f);
        DrawText(level_text.c_str(), level_x, static_cast<int>(rect.y + 32.0f), 20, TeamUiColor(castle->team));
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

    GameUi::Panel(center_panel, 2);
    const int total_seconds = std::max(0, static_cast<int>(std::ceil(state.match.time_remaining)));
    const bool best_of = state.match.mode_type == MatchModeType::BestOfKills;
    const char* clock = best_of
        ? TextFormat("First to %d", state.match.best_of_target_kills)
        : TextFormat("Time: %d:%02d", total_seconds / 60, total_seconds % 60);
    DrawText(clock, (screen_w - MeasureText(clock, 20)) / 2, int(center_panel.y + 2), 20, GameUi::gold);
    const char* mode = castle_mode ? "Castle Charge" : best_of ? "Best Of" : "Most Kills";
    DrawText(mode, (screen_w - MeasureText(mode, 20)) / 2, static_cast<int>(center_panel.y + 21.0f), 20, kMuted);
    const auto kills = [&](int team) {
        return team == Constants::kTeamRed ? state.match.red_team_kills : state.match.blue_team_kills;
    };
    const char* objective = castle_mode ? "Reach Lv 5 first" :
        TextFormat("%s %d  %s %d", TeamDisplayName(left_team), kills(left_team), TeamDisplayName(right_team), kills(right_team));
    const int objective_size = GameUi::FitText(objective, int(center_panel.width) - 8);
    DrawText(objective, (screen_w - MeasureText(objective, objective_size)) / 2,
             int(center_panel.y) + 51 - objective_size / 2, objective_size, RAYWHITE);
    DrawMatchStart(state.match);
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
    GameUi::Panel(rect, 2);
    DrawText(blue ? "Blue Team" : "Red Team", left, top + 10, 20, accent);
    const bool castle_mode = state.match.mode_type == MatchModeType::CastleCharge;
    const char* heading = castle_mode ? "Energy" : "Kills";
    DrawText(heading, right - MeasureText(heading, 20), top + 13, 20, kMuted);

    const int count = int(std::count_if(state.players.begin(), state.players.end(),
                                        [team](const Player& p) { return p.team == team; }));
    const int row_height = std::min(28, (bottom - top - 80) / std::max(1, rows));
    const int font = row_height >= 18 ? 20 : 10;
    const int visible = std::max(1, (bottom - top - 80) / std::max(18, row_height));
    static int offset[Constants::kTeamCount] = {};
    auto& first = offset[team];
    if (CheckCollisionPointRec(GetMousePosition(), rect)) first -= int(GetMouseWheelMove());
    first = std::clamp(first, 0, std::max(0, count - visible));
    if (count > visible) {
        DrawText(TextFormat("%d-%d / %d", first + 1, first + visible, count), left + 130, top + 15, 10, kMuted);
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
    DrawText(total, left, bottom - 27, GameUi::FitText(total, right - left), accent);
}

void DrawProgress(const GameState& state, Rectangle rect) {
    const auto& match = state.match;
    const bool castle = match.mode_type == MatchModeType::CastleCharge;
    GameUi::Panel(rect, 2);
    DrawText(castle ? "Castle energy" : "Team kills", int(rect.x) + 14, int(rect.y) + 10, 20, RAYWHITE);
    const auto [left_team, right_team] = CastleTeamOrder(state);
    DrawText(TeamDisplayName(left_team), int(rect.x + rect.width) - 136, int(rect.y) + 12, 20, TeamUiColor(left_team));
    DrawText(TeamDisplayName(right_team), int(rect.x + rect.width) - 64, int(rect.y) + 12, 20, TeamUiColor(right_team));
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
        DrawText(label, int(plot.x) - 8 - MeasureText(label, 10), int(y) - 5, 10, kMuted);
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
        DrawText(label, int(plot.x + plot.width * i / 4) - MeasureText(label, 10) / 2, int(plot.y + plot.height) + 6, 10, kMuted);
    }
}

void DrawMatchStatistics(const GameState& state, int winning_team) {
    const int w = GetScreenWidth(), h = GetScreenHeight();
    DrawRectangle(0, 0, w, h, GameUi::ink);
    const float width = std::min(1040, w - 32);
    const Rectangle panel{(w - width) / 2, 20, width, float(h - 130)};
    GameUi::Panel(panel, 2);

    const auto* winner = winning_team == Constants::kTeamRed ? "Red Team Wins" :
                         winning_team == Constants::kTeamBlue ? "Blue Team Wins" : "Draw";
    const bool castle = state.match.mode_type == MatchModeType::CastleCharge;
    const bool goal = castle && std::any_of(state.castles.begin(), state.castles.end(),
                        [](const auto& c) { return c.level >= Constants::kCastleVictoryLevel; });
    const auto* title = castle ? (goal ? "Castle Charge   /   Level 5" : "Castle Charge   /   Time up") : "Match Summary";
    const int title_size = width < 900 ? 20 : 30;
    DrawText(title, int(panel.x) + 20, int(panel.y) + 18, title_size, RAYWHITE);
    DrawText(winner, int(panel.x + width) - 20 - MeasureText(winner, 20), int(panel.y) + 20, 20, Color{255, 228, 120, 255});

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
}

}  // namespace

PostMatchLayout GetPostMatchLayout(int width, int height, bool statistics) {
    const int unit = std::clamp(std::min(width / 144, height / 86), 3, 12);
    const int title_y = height / 2 - 3 * unit;
    const int button_w = std::min((width - 60) / 3, std::clamp(unit * 24, 148, 256));
    const int button_h = statistics ? 44 : std::clamp(unit * 6, 40, 64);
    const int y = statistics ? height - 90 : title_y + 12 * unit;
    const int gap = std::max(6, unit);
    const int middle = (width - button_w) / 2;
    return {unit, title_y,
            {float(middle - gap - button_w), float(y), float(button_w), float(button_h)},
            {float(middle + gap + button_w), float(y), float(button_w), float(button_h)},
            {float(middle), float(y), float(button_w), float(button_h)}};
}

const char* MatchResultTitle(int winning_team, int local_team) {
    if (winning_team < 0) return "DRAW";
    if (local_team < 0) return winning_team == Constants::kTeamRed ? "RED WINS" : "BLUE WINS";
    return winning_team == local_team ? "VICTORY" : "DEFEAT";
}

void DrawPostMatch(const GameState& state, int winning_team, bool statistics, float elapsed) {
    const int w = GetScreenWidth(), h = GetScreenHeight();
    const auto layout = GetPostMatchLayout(w, h, statistics);
    if (statistics) {
        DrawMatchStatistics(state, winning_team);
    } else {
        const int team = state.LocalTeam();
        const auto colors = winning_team < 0 || team < 0 ? kDraw : winning_team == team ? kVictory : kDefeat;
        const float enter = std::clamp(elapsed / .18f, 0.f, 1.f);
        const int rise = int(std::round(2 * layout.unit * (1.f - enter) * (1.f - enter)));
        DrawRectangle(0, 0, w, h, Fade({9, 13, 26, 255}, .44f + .2f * enter));
        DrawMatchBanner(MatchResultTitle(winning_team, team), w / 2, layout.title_y - rise,
                        layout.unit, .6f + .4f * enter, colors);
    }
    const int font = statistics || layout.unit < 10 ? 20 : 30;
    GameUi::DrawButton(layout.toggle_statistics, statistics ? "Back" : "Statistics", true, font);
    GameUi::DrawButton(layout.lobby, "Lobby", false, font);
    GameUi::DrawButton(layout.main_menu, "Main menu", false, font);
}
