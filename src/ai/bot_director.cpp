#include "ai/bot_director.h"

#include <algorithm>
#include <cmath>
#include <raymath.h>

#include "core/game_app.h"
#include "gameplay/rune_rules.h"

namespace ai {

const char* RoleName(Role role) {
    switch (role) {
        case Role::Runner: return "runner";
        case Role::Guard: return "guard";
        case Role::Hunter: return "hunter";
        case Role::Support: return "support";
    }
    return "none";
}

const char* TaskName(Task task) {
    switch (task) {
        case Task::Idle: return "idle";
        case Task::Deliver: return "deliver";
        case Task::Collect: return "collect";
        case Task::Attune: return "attune";
        case Task::Escort: return "escort";
        case Task::Defend: return "defend";
        case Task::Hunt: return "hunt";
        case Task::Loot: return "loot";
        case Task::Upgrade: return "upgrade";
        case Task::Escape: return "escape";
        case Task::Recover: return "recover";
        case Task::Heal: return "heal";
        case Task::Patrol: return "patrol";
        case Task::Raid: return "raid";
        case Task::Setup: return "setup";
    }
    return "none";
}

const char* BotDirector::PlannedSpell(const Brain& b, float now) const {
    if (b.area.recipe >= 0 && b.area.expires > now) return area_recipes_.at(b.area.recipe).name.c_str();
    return b.combo.expires > now ? b.combo.spell.c_str() : "";
}

Metrics* BotDirector::Stats(int id) {
    if (id < kBotIdBase || id >= kBotIdBase + int(bots_.size())) return nullptr;
    return &bots_[id - kBotIdBase].metrics;
}

void BotDirector::RecordPlacement(const Rune& rune, float mana_cost) {
    auto* stats = Stats(rune.owner_player_id);
    if (!stats) return;
    ++stats->rune_casts;
    stats->mana_spent += mana_cost;
    if (IsAltarCell(rune.cell)) ++stats->altar_runes;
    if (bots_[rune.owner_player_id - kBotIdBase].placing_control) ++stats->control_runes;
}

void BotDirector::Observe(const Event& event) {
    if (bots_.empty()) return;
    if (const auto* hit = std::get_if<PlayerHitEvent>(&event)) {
        if (auto* victim = Stats(hit->target_player_id)) victim->taken += hit->damage;
        if (auto* attacker = Stats(hit->attacker_player_id)) {
            attacker->damage += hit->damage;
            attacker->damage_by_source[hit->source] += hit->damage;
            if (hit->source == "melee") ++attacker->melee_hits;
        }
    } else if (const auto* death = std::get_if<PlayerDiedEvent>(&event)) {
        if (auto* victim = Stats(death->victim_player_id)) ++victim->deaths;
    } else if (const auto* cast = std::get_if<SpellCastEvent>(&event)) {
        if (auto* caster = Stats(cast->caster_player_id)) ++caster->spells[cast->spell_name];
    }
}

void BotDirector::Reset(const GameApp& game, uint32_t seed) {
    *this = BotDirector{};
    if (game.bot_slots_.empty()) return;
    nav_.Build(game.state_.map);
    for (const auto& altar : game.altars_) {
        for (int id : altar.slot_object_ids) {
            if (const auto* slot = game.FindMapObjectById(id)) altar_cells_.push_back(slot->cell);
        }
    }
    for (const auto& slot : game.bot_slots_) {
        auto& brain = bots_.emplace_back();
        brain.id = kBotIdBase + int(bots_.size()) - 1;
        brain.skill = slot.skill;
        brain.traits = game.bot_profiles_.at(slot.profile);
        brain.random.seed(seed + 0x9e3779b9u * uint32_t(bots_.size()));
    }
    for (const auto& pattern : game.spell_patterns_.GetPatterns()) {
        for (const auto& direction : pattern.directional_patterns) {
            for (const auto& grid : direction.variants) {
                if (!pattern.order_relevant) {
                    if (pattern.spell_name != "fire_flower" && pattern.spell_name != "fire_storm") continue;
                    AreaRecipe recipe;
                    recipe.name = pattern.spell_name;
                    std::optional<GridCoord> center;
                    for (int y = 0; y < int(grid.size()); ++y) {
                        for (int x = 0; x < int(grid[y].size()); ++x) {
                            const auto info = game.spell_patterns_.GetSymbolInfo(grid[y][x]);
                            if (!info) continue;
                            if (info->rune_type == RuneType::Catalyst) center = GridCoord{x, y};
                            else recipe.steps.emplace_back(info->rune_type, GridCoord{x, y});
                        }
                    }
                    if (!center || recipe.steps.empty()) continue;
                    for (auto& step : recipe.steps) {
                        step.second.x -= center->x;
                        step.second.y -= center->y;
                    }
                    // Commit the scarce charge only when every other cell is ready.
                    recipe.steps.emplace_back(RuneType::Catalyst, GridCoord{});
                    area_recipes_.push_back(std::move(recipe));
                    continue;
                }
                // Diagonals have two occupied cells inside a 2x2 grid.
                GridCoord first{}, last{};
                RuneType old = RuneType::None, latest = RuneType::None;
                int count = 0;
                for (int y = 0; y < int(grid.size()); ++y) {
                    for (int x = 0; x < int(grid[y].size()); ++x) {
                        const auto info = game.spell_patterns_.GetSymbolInfo(grid[y][x]);
                        if (!info) continue;
                        ++count;
                        if (info->placement_constraint == PlacementConstraint::Latest) {
                            latest = info->rune_type;
                            last = {x, y};
                        } else if (info->placement_constraint == PlacementConstraint::Old) {
                            old = info->rune_type;
                            first = {x, y};
                        }
                    }
                }
                if (count == 2 && old != RuneType::None && latest != RuneType::None)
                    recipes_.push_back({pattern.spell_name, old, latest, {first.x - last.x, first.y - last.y}});
            }
        }
    }
}

void BotDirector::RefreshWorld(const GameApp& game) {
    std::vector<Rectangle> solids;
    projectile_blocks_.clear();
    pickup_ids_.clear();
    breakable_ids_.clear();
    for (const auto& object : game.state_.map_objects) {
        if (!object.alive || object.state == MapObjectState::Dying) continue;
        if (object.type == ObjectType::Consumable) pickup_ids_.push_back(object.id);
        if (object.type == ObjectType::Destructible && object.hp > 0) breakable_ids_.push_back(object.id);
        if (!object.collision_enabled || (object.walkable && !object.stops_projectiles)) continue;
        const auto bounds = game.GetMapObjectCollisionAabb(object, game.FindObjectPrototype(object.prototype_id));
        if (!object.walkable) solids.push_back(bounds);
        if (object.stops_projectiles) projectile_blocks_.push_back(bounds);
    }
    const float size = float(game.state_.map.cell_size);
    for (const auto& wall : game.state_.ice_walls) {
        if (wall.alive && wall.state != IceWallState::Dying) {
            projectile_blocks_.push_back({wall.cell.x * size, wall.cell.y * size, size, size});
        }
    }
    nav_.Update(game.state_, solids);
}

void BotDirector::Equip(GameApp& game, Brain& brain, Player& player) const {
    const auto* castle = game.GetAlliedCastleForPlayer(player);
    if (!castle || !game.IsPlayerWithinCastleRange(player, *castle)) return;
    const bool water = brain.traits.water >= 0.5f;
    const RuneType priority[] = {water ? RuneType::Water : RuneType::Fire, RuneType::Earth,
                                 water ? RuneType::Fire : RuneType::Water};
    for (auto rune : priority) {
        if (!game.IsRuneAvailableToPlayer(player, rune)) {
            game.EquipRuneToCastleLoadout(player, rune, castle->level);
        }
    }
}

const Player* BotDirector::Perceive(const GameApp& game, Brain& brain, const Player& player) const {
    const Player* enemy = nullptr;
    float best = -1e6f;
    const float now = game.state_.match.elapsed_seconds;
    const bool castle = game.state_.match.mode_type == MatchModeType::CastleCharge;
    const float sight = (brain.skill == Skill::Easy ? 11 : 14) * game.state_.map.cell_size;
    for (const auto& other : game.state_.players) {
        if (!other.alive || other.team == player.team) continue;
        const float distance = Vector2Distance(player.pos, other.pos);
        if (distance > sight) continue;
        float score = -distance + (Constants::kMaxHp - other.hp) * 1.1f;
        // A visible carrier can score from well outside their castle. Switch off a decoy early.
        if (GetPlayerRuneChargeCount(other, RuneType::Catalyst)) score += castle ? sight + 150 : 135;
        if (other.id == brain.focus) score += 36;
        if (score > best) {
            enemy = &other;
            best = score;
        }
    }
    if (enemy) {
        brain.focus = enemy->id;
        brain.last_seen = enemy->pos;
        brain.seen_until = now + 2.5f;
    } else if (now >= brain.seen_until) {
        brain.focus = -1;
    }
    return enemy;
}

void BotDirector::Tick(GameApp& game, float dt) {
    if (bots_.empty()) return;
    const float now = game.state_.match.elapsed_seconds;
    ++tick_;
    if (now >= next_world_) {
        RefreshWorld(game);
        next_world_ = now + 0.24f;
    }
    if (now >= next_roles_) {
        AssignRoles(game);
        next_roles_ = now + 1.0f;
    }
    for (auto& b : bots_) {
        Player* player = game.FindPlayerById(b.id);
        if (!player) continue;
        Player& p = *player;
        auto& input = game.latest_remote_inputs_[b.id];
        input = {};
        input.player_id = b.id;
        input.seq = input.tick = tick_;
        input.local_dt = dt;
        if (!p.alive) {
            b.was_alive = false;
            continue;
        }
        if (!b.was_alive) {
            b.was_alive = true;
            b.path.clear();
            b.combo = {};
            b.area = {};
            b.goal = {};
            b.focus = b.extra_charge_altar = -1;
            b.seek_cast_until = 0;
            b.next_decision = b.next_path = b.next_cast = b.next_control = now;
            b.escape_until = b.dodge_until = b.avoid_until = b.steer_until = now;
            b.last_position = b.progress_origin = p.pos;
            b.progress_at = now;
            b.aim = Vector2Add(p.pos, p.aim_dir);
        }
        b.metrics.distance += Vector2Distance(p.pos, b.last_position);
        b.last_position = p.pos;
        const bool disabled = game.IsPlayerBeingPulled(p.id) ||
            std::any_of(p.status_effects.begin(), p.status_effects.end(), [](const auto& effect) {
                return effect.type == StatusEffectType::Stunned && effect.remaining_seconds > 0;
            });
        if (disabled) {
            b.metrics.immobilized_seconds += dt;
            b.progress_at = now;
            b.progress_origin = p.pos;
            b.next_path = now;
            continue;
        }
        if (now >= b.next_decision) {
            const float interval = b.skill == Skill::Hard ? 0.083f : b.skill == Skill::Normal ? 0.14f : 0.26f;
            b.next_decision = now + interval * std::uniform_real_distribution<float>(0.9f, 1.1f)(b.random);
            Equip(game, b, p);
            const auto* enemy = Perceive(game, b, p);
            b.placing_control = false;
            Decide(game, b, p, enemy, input);
            // Cancel stale placement just as Escape would before attempting a melee swing.
            if (input.request_rune_type == int(RuneType::None)) p.rune_placing_mode = false;
        }
        // Roots can immobilize the body while leaving the player able to cast.
        if (game.GetPlayerMovementSpeedMultiplier(p) < 0.2f) {
            b.metrics.immobilized_seconds += dt;
            b.progress_origin = p.pos;
            b.progress_at = now;
            b.next_path = now;
            b.dodge_until = b.escape_until = now;
        } else {
            if (now >= b.next_dodge) {
                Evade(game, b, p);
                b.next_dodge = now + (b.skill == Skill::Hard ? 0.05f : b.skill == Skill::Normal ? 0.10f : 0.20f);
            }
            Move(game, b, p, input);
        }
        input.aim_x = b.aim.x;
        input.aim_y = b.aim.y;
        if (game.headless_) {
            ++b.metrics.task_ticks[TaskName(b.goal.task)];
            ++b.metrics.role_ticks[RoleName(b.role)];
        }
    }
}

}  // namespace ai
