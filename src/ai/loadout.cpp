#include "ai/bot_director.h"

#include <array>
#include <cmath>

#include "core/game_app.h"

namespace ai {
namespace {

constexpr std::array<std::pair<char, RuneType>, 4> elements{{
    {'F', RuneType::Fire}, {'W', RuneType::Water}, {'E', RuneType::Earth}, {'A', RuneType::Arcane}
}};

bool Has(const std::string& skills, char key) { return skills.find(key) != std::string::npos; }

}  // namespace

std::string CastleSkills(const Player& p) {
    std::string skills;
    for (auto [key, type] : elements) {
        if (std::find(p.rune_slots.begin(), p.rune_slots.end(), type) != p.rune_slots.end()) skills += key;
    }
    if (p.stat_upgrades.health) skills += 'H';
    if (p.stat_upgrades.mana) skills += 'M';
    if (p.weapon_mastery) skills += 'K';
    return skills;
}

std::string BotDirector::Skills(const GameApp& game, const Brain& b, const Player& p, int capacity) const {
    const auto& t = b.traits;
    const bool castle = game.state_.match.mode_type == MatchModeType::CastleCharge;
    const bool solo = std::none_of(game.state_.players.begin(), game.state_.players.end(),
        [&](const Player& other) { return other.team == p.team && other.id != p.id; });
    // When no one can share the cost of the altar, save two mana per slot.
    const bool water = (castle && solo) || t.water >= .5f;
    std::string result = water ? "W" : "F";
    if (capacity == 1) return result;
    const auto* weapon = game.GetPrimaryAttack(p);
    const bool special = weapon && weapon->mastery_cooldown_seconds > 0;
    const bool staff = p.weapon_slots[0] == "staff_item";
    // Compare packages, including the combinations unlocked by a third point.
    // Avoid oscillating with transient health, mana or role changes at spawn.
    const std::array<std::pair<char, float>, 6> choices{{
        // Earth opens up the wall/field or spray/breach pair. Value it
        // especially for planners who use both zone control and setup casts.
        {'E', .43f + .22f * t.control + .13f * t.combo + .28f * t.control * t.combo +
            (water ? .08f : .0f)},
        {'A', t.arcane * .77f + (water ? -.1f : .22f) + (staff ? .08f : 0)},
        {water ? 'F' : 'W', .34f + .23f * (water ? t.aggression : t.objective) +
            (castle && !water ? .1f : 0) + (solo && (t.water < .5f || (!castle && water)) ? .34f : 0)},
        // Surviving one extra bolt is especially important without a
        // teammate to share pressure and finish a duel.
        {'H', .76f * t.health + (castle ? .02f : solo ? .32f : .17f) + (special ? .08f : 0)},
        {'M', .75f * t.mana + (castle ? .11f : .03f)},
        {'K', special ? .48f + .74f * t.mastery : -2.f}
    }};
    float best = -1e6f;
    for (size_t i = 0; i < choices.size(); ++i) {
        for (size_t j = capacity == 2 ? i : i + 1; j < choices.size(); ++j) {
            const char a = choices[i].first, c = choices[j].first;
            float score = choices[i].second;
            if (i != j) {
                score += choices[j].second;
                if (a == 'E' && c == 'A' && castle) score += .22f * t.arcane; // Rolling Band
                if (a == 'A' && c == 'F') score += .24f * t.combo; // Fire Explosion
                if (a == 'E' && (c == 'F' || c == 'W')) score += .15f * t.combo;
            }
            if (score > best) {
                result.resize(1);
                result += a;
                if (j != i) result += c;
                best = score;
            }
            if (capacity == 2) break;
        }
    }
    return result;
}

void BotDirector::Equip(GameApp& game, Brain& b, Player& p) const {
    const auto* castle = game.GetAlliedCastleForPlayer(p);
    if (!castle || !game.IsPlayerWithinCastleRange(p, *castle)) return;
    const int capacity = game.GetCastleLoadoutCapacity(castle->level);
    // Apply the intervention here, after the bot has chosen to return. Using
    // it in Skills() would change upgrade priorities before the trial begins.
    const auto desired = game.headless_ && int(b.trial_loadout.size()) == capacity ?
        b.trial_loadout : Skills(game, b, p, capacity);
    const auto current = CastleSkills(p);
    if (std::is_permutation(current.begin(), current.end(), desired.begin(), desired.end())) return;

    const int hp = p.hp;
    const float mana = p.mana;
    // Refund only replaced skills. Rebuilding the whole layout repeatedly
    // would reset a held charge and round HP when changing unrelated skills.
    for (auto [key, type] : elements) {
        if (Has(current, key) && !Has(desired, key)) game.UnequipRuneFromCastleLoadout(p, type);
    }
    if (p.weapon_mastery && !Has(desired, 'K')) game.SetCastleWeaponMastery(p, false);
    game.SetCastleStatUpgrades(p, {Has(desired, 'H'), Has(desired, 'M')});
    if (Has(desired, 'K')) game.SetCastleWeaponMastery(p, true);
    for (auto [key, type] : elements) {
        if (Has(desired, key) && !Has(current, key)) game.EquipRuneToCastleLoadout(p, type, castle->level);
    }
    b.combo = {};
    b.area = {};
    if (game.headless_) {
        const auto* other = game.FindCastleByTeam(1 - p.team);
        const auto& m = game.state_.match;
        const int lead = m.red_team_kills - m.blue_team_kills;
        b.metrics.purchases.push_back({tick_, CastleSkills(p), p.weapon_slots[0],
            castle->total_energy - (other ? other->total_energy : 0), p.team == Constants::kTeamRed ? lead : -lead,
            hp, p.kills, b.metrics.deaths, b.metrics.damage, b.metrics.taken, b.metrics.deposits, mana,
            b.metrics.mastery, b.metrics.staff, b.metrics.spells});
    }
}
}  // namespace ai
