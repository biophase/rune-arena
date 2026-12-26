#pragma once

#include <algorithm>
#include <array>
#include <map>
#include <random>

#include "ai/navigation.h"
#include "ai/profiles.h"
#include "events/event_types.h"
#include "spells/spell_pattern_loader.h"

class GameApp;

namespace ai {

enum class Role { Runner, Guard, Hunter, Support };
enum class Task { Idle, Deliver, Collect, Attune, Escort, Defend, Hunt, Loot, Upgrade, Escape, Recover, Heal, Patrol, Raid, Setup,
                  Search, Cover, Replenish, ClearIce, Flank };
const char* RoleName(Role role);
const char* TaskName(Task task);
std::string CastleSkills(const Player& player);

struct Purchase {
    int tick;
    std::string skills, weapon;
    double energy_lead;
    int kill_lead;
    // Totals on arrival, before equipping. A trial at a later level
    // must not take credit for actions performed with an earlier build.
    int hp, kills, deaths, damage, taken, deposits;
    float mana;
    std::map<std::string, int> mastery, staff, spells;
};

struct Metrics {
    int deaths = 0, damage = 0, taken = 0, melee_hits = 0, swings = 0;
    int charges = 0, deposits = 0, pickups = 0, potions = 0;
    int field_buffs = 0, allied_field_buffs = 0, field_hp = 0, allied_field_hp = 0;
    int control_runes = 0, altar_runes = 0, grapples = 0;
    int dodges = 0, rune_casts = 0, role_changes = 0, replans = 0;
    float distance = 0.0f, stuck_seconds = 0.0f, immobilized_seconds = 0.0f, mana_spent = 0.0f;
    std::map<std::string, int> spells, damage_by_source, role_ticks, task_ticks;
    std::map<std::string, int> mastery, staff, tactics;
    std::vector<Purchase> purchases;
};

struct Order {
    Task task = Task::Idle;
    Vector2 point{};
    int target = -1;
    float utility = 0;
};

struct AltarRead {
    int empty = 0, allies = 0, rivals = 0;
    float cost = 0, shortfall = 0, pickup_lead = 0, scoring_time = 0;
    bool CanFinish() const { return shortfall <= 0 && (rivals == 0 || pickup_lead > 6); }
};

struct Combo {
    RuneType next = RuneType::None;
    GridCoord cell{}, anchor{};
    std::string spell;
    float expires = 0.0f;
};

// Score mana in terms of the time needed to replace it. The reserve trait
// controls how reluctant this bot is to spend mana on marginal casts.
inline float ManaPenalty(const Player& player, const Profile& traits, float cost) {
    return cost * (0.65f + 0.4f * traits.reserve) / std::max(0.5f, player.ManaRegenPerSecond());
}

struct SpellChoice {
    float score = 0;
    RuneType first = RuneType::None;
    GridCoord cell{};
    Combo followup;
};

struct AreaRecipe {
    std::string name;
    std::vector<std::pair<RuneType, GridCoord>> steps;  // Offsets from the Catalyst
};

struct AreaPlan {
    int recipe = -1;
    GridCoord center{};
    float expires = 0;
};

struct GrassPatrol {
    Vector2 point{};
    float until = 0;
    std::array<Vector2, 4> checked{};
    int visited = 0;
};

struct Brain {
    int SightTiles() const { return skill == Skill::Easy ? 11 : 14; }

    int id = -1;
    Profile traits;
    Skill skill = Skill::Normal;
    Role role = Role::Runner;
    Order goal;
    Combo combo;
    AreaPlan area;
    std::mt19937 random;
    std::vector<Vector2> path;
    size_t waypoint = 0;
    int revision = -1;
    Vector2 destination{}, aim{}, dodge{}, last_position{}, last_seen{}, progress_origin{};
    Vector2 seen_velocity{}, search_point{};
    float search_until = 0, search_started = 0, next_search = 0, charge_started = 0, next_charge = 0;
    float next_anchor = 0, wait_anchor_until = 0, next_band = 0;
    bool seen_carrier = false;
    int seen_hp = 0;
    GrassPatrol patrol;
    float focus_progress = 0;
    std::string trial_loadout;
    int focus = -1;
    float seen_until = 0, next_decision = 0, next_path = 0, next_cast = 0, next_dodge = 0, dodge_until = 0;
    float next_control = 0, steer_until = 0;
    int steer_target = -1;
    Vector2 steer_point{};
    float progress_at = 0, escape_until = 0, avoid_until = 0;
    int avoid_object = -1;
    int extra_charge_altar = -1;
    float extra_charge_until = 0;
    float seek_cast_until = 0;
    bool placing_control = false;
    Task avoid_task = Task::Idle;
    bool was_alive = false;
    Metrics metrics;
};

// Ordered two-rune recipes are compiled from the same grids the host uses to recognize a cast.
struct Recipe {
    std::string name;
    RuneType first, last;
    GridCoord offset;  // Last cell to first cell
};

// For adjacent Water/Earth cells, the host centers the wall on
// the second cell of the sorted pair, regardless of placement order.
inline Rectangle IceWallFootprint(GridCoord first, GridCoord last, float tile) {
    const bool horizontal = first.y == last.y;
    const int length = Constants::kIceWallLengthCells;
    const int x = std::max(first.x, last.x) - (horizontal ? length / 2 : 0);
    const int y = std::max(first.y, last.y) - (horizontal ? 0 : length / 2);
    return {x * tile, y * tile, (horizontal ? length : 1) * tile, (horizontal ? 1 : length) * tile};
}

class BotDirector {
  public:
    void Reset(const GameApp& game, uint32_t seed);
    void Tick(GameApp& game, float dt);
    void Observe(const Event& event);
    void RecordPlacement(const Rune& rune, float mana_cost);
    Metrics* Stats(int id);
    const std::vector<Brain>& Bots() const { return bots_; }
    const char* PlannedSpell(const Brain& b, float now) const;

  private:
    bool IsAltarCell(GridCoord cell) const;
    bool WouldTrigger(const GameState& state, GridCoord cell, RuneType rune, bool altar_only = false) const;
    void RefreshWorld(const GameApp& game);
    void AssignRoles(const GameApp& game);
    void Decide(const GameApp& game, Brain& brain, const Player& player, const Player* enemy, ClientInputMessage& input);
    Order DeliveryOrder(const GameApp& game, const Brain& brain, const Player& player, const CastleState& home) const;
    Order SeekHealing(const GameApp& game, const Brain& brain, const Player& player, const Player* enemy) const;
    Order ChooseGoal(const GameApp& game, Brain& brain, const Player& player, const Player* enemy);
    AltarRead ReadAltar(const GameApp& game, const Player& player, int output_id) const;
    SpellChoice PlanHealing(const GameApp& game, const Brain& brain, const Player& player,
                            const ClientInputMessage& input, float reserve) const;
    void ConsiderBreach(const GameApp& game, const Brain& brain, const Player& player, float reserve,
                        SpellChoice& best) const;
    void ConsiderExplosion(const GameApp& game, const Brain& brain, const Player& player, const Player& enemy,
                           float reserve, SpellChoice& best) const;
    bool LayBand(const GameApp& game, Brain& brain, const Player& player, ClientInputMessage& input);
    const IceWallPiece* BlockingIce(const GameApp& game, const Brain& brain, const Player& player,
                                    const Player* enemy) const;
    void PlanCombat(const GameApp& game, Brain& brain, const Player& player, const Player* enemy,
                    ClientInputMessage& input, const IceWallPiece* trapped = nullptr);
    bool UseWeapon(const GameApp& game, Brain& brain, const Player& player, const Player* enemy, ClientInputMessage& input);
    bool UseStaff(const GameApp& game, Brain& brain, const Player& player, const Player* enemy, ClientInputMessage& input);
    static bool HasRangedRune(const GameApp& game, const Player& player);
    bool ClearShot(Vector2 from, Vector2 to, float padding = 4, bool target_is_obstacle = false) const;
    bool AreaCast(const GameApp& game, Brain& brain, const Player& player, const Player* enemy,
                  ClientInputMessage& input);
    bool ControlCast(const GameApp& game, Brain& brain, const Player& player, const Player* enemy,
                     ClientInputMessage& input);
    bool ObjectiveCast(const GameApp& game, Brain& brain, const Player& player, ClientInputMessage& input);
    bool CanPlace(const GameApp& game, const Player& player, RuneType rune, GridCoord cell, bool ready = true) const;
    void TryShortFlank(const GameApp& game, Brain& brain, const Player& player) const;
    void Move(const GameApp& game, Brain& brain, const Player& player, ClientInputMessage& input);
    void Evade(const GameApp& game, Brain& brain, const Player& player);
    bool EscapeFireWave(const GameApp& game, Brain& brain, const Player& player, Vector2 center, float horizon) const;
    bool EscapeIce(const GameApp& game, Brain& brain, const Player& player) const;
    void Equip(GameApp& game, Brain& brain, Player& player) const;
    std::string Skills(const GameApp& game, const Brain& brain, const Player& player, int capacity) const;
    const Player* Perceive(const GameApp& game, Brain& brain, const Player& player) const;
    Order SearchGrass(const GameApp& game, Brain& brain, const Player& player) const;
    Order PatrolGrass(const GameApp& game, Brain& brain, const Player& player) const;
    Order SeekCover(const GameApp& game, Brain& brain, const Player& player, const Player& enemy) const;

    std::vector<Brain> bots_;
    std::vector<Recipe> recipes_;
    std::vector<AreaRecipe> area_recipes_;
    std::vector<GridCoord> altar_cells_, grass_cells_;
    Navigation nav_;
    std::vector<Rectangle> projectile_blocks_;
    std::vector<int> pickup_ids_, breakable_ids_, structure_ids_;
    float next_world_ = 0, next_roles_ = 0;
    int tick_ = 0;
};

}  // namespace ai
