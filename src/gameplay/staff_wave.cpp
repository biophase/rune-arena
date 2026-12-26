#include "core/game_app.h"

#include <algorithm>
#include <cmath>
#include <tuple>

#include <raymath.h>

#include "collision/collision_world.h"

namespace {
using Impact = StaffOrb::Impact;

Rectangle TileBounds(GridCoord cell, float tile) {
    return {cell.x * tile, cell.y * tile, tile, tile};
}

bool IsLand(TileType tile) {
    return tile != TileType::Unknown && tile != TileType::Water;
}

bool CanActivate(const Rune& rune) {
    return rune.active && StaffOrb::IsElement(rune.rune_type) && !rune.castle_charging &&
           rune.earth_trap_state == EarthRuneTrapState::IdleRune && !rune.fire_storm_temporary &&
           !rune.fire_storm_source_rune && !rune.fire_storm_pending_removal &&
           rune.fire_storm_visual_state == FireStormRuneVisualState::None;
}

int BurnTicks(float seconds) {
    const float elapsed = std::clamp(seconds, 0.f, Constants::kBurningStatusDurationSeconds);
    return int(elapsed * Constants::kBurningDamagePerSecond + .0001f);
}
}  // namespace

bool StaffOrb::IsElement(RuneType rune) {
    return rune == RuneType::Fire || rune == RuneType::Water || rune == RuneType::Earth || rune == RuneType::Arcane;
}

Vector2 StaffOrb::Position(float seconds) const {
    const float travel = impact_age < 0 ? seconds : std::min(seconds, impact_age);
    return Vector2Add(origin, Vector2Scale(direction, kSpeed * std::max(0.f, travel)));
}

bool StaffOrb::Valid() const {
    const float max_flight = MaxFlightSeconds(Constants::kRuneCellSize);
    const auto finite = [](Vector2 point) { return std::isfinite(point.x) && std::isfinite(point.y); };
    if (id < 0 || owner_player_id < 0 || (team != Constants::kTeamRed && team != Constants::kTeamBlue) ||
        !IsElement(element) || !finite(origin) || !finite(direction) ||
        std::abs(Vector2LengthSqr(direction) - 1.f) > .001f || !std::isfinite(age) || age < 0) return false;
    if (impact == Impact::Flying) return age <= max_flight && impact_age == -1 && target_id == -1;
    if (!(impact_age >= 0 && impact_age <= age && impact_age <= max_flight)) return false;
    if (impact == Impact::IgniteObject)
        return element == RuneType::Fire && target_id >= 0 && age - impact_age <= Constants::kBurningStatusDurationSeconds;
    if (age > std::max(kWaveSeconds, impact_age + kAfterglow)) return false;
    switch (impact) {
        case Impact::Pop: return target_id == -1;
        case Impact::RestoreMana:
        case Impact::Shock: return element == RuneType::Water && target_id >= 0 && target_id != owner_player_id;
        case Impact::Heal: return element == RuneType::Earth && target_id >= 0 && target_id != owner_player_id;
        case Impact::Blink: return element == RuneType::Arcane && target_id == -1 && finite(departure) && finite(landing);
        default: return false;
    }
}

const Rune* GameApp::SelectStaffRune(const HitShapeDefinition& shape, Vector2 pivot, float rotation) const {
    const Vector2 aim{std::cos(rotation), std::sin(rotation)};
    const Rune* first = nullptr;
    std::tuple<float, float, int> first_key;
    for (const Rune& rune : state_.runes) {
        // These are rune tiles, not the visually offset water collision boxes.
        if (!CanActivate(rune) || !HitShapeLibrary::OverlapsAabb(shape, pivot, rotation,
                                                                 TileBounds(rune.cell, state_.map.cell_size))) continue;
        const auto offset = Vector2Subtract(CellToWorldCenter(rune.cell), pivot);
        // Screen Y points down. Sweep counterclockwise from the right-hand
        // edge of the attack. Select the minimum without sorting or allocating.
        const float side = aim.x * offset.y - aim.y * offset.x;
        const float forward = Vector2DotProduct(aim, offset);
        const float distance_sq = Vector2LengthSqr(offset);
        // A tile centered exactly on the pivot has no direction. Give it
        // the aim angle so signed zero can't change the result when turning.
        float angle = distance_sq < .00001f ? PI * .5f : std::atan2(forward, side);
        if (angle < -.00001f) angle += 2.f * PI;
        const auto key = std::make_tuple(angle, distance_sq, rune.id);
        if (!first || key < first_key) {
            first = &rune;
            first_key = key;
        }
    }
    return first;
}

void GameApp::TryActivateStaffWave(Player& caster, const HitShapeDefinition& shape, Vector2 pivot, float rotation) {
    if (caster.mana < StaffOrb::kManaCost || state_.map.cell_size <= 0) return;
    const auto* first = SelectStaffRune(shape, pivot, rotation);
    if (!first) return;
    // Choose the rune before checking its cost so a cheaper rune can't jump the queue.
    const float cost = StaffOrb::ManaCost(first->rune_type);
    if (caster.mana < cost) return;
    caster.staff_wave_pending = false;
    caster.mana -= cost;
    if (auto* stats = bot_director_.Stats(caster.id)) {
        stats->mana_spent += cost;
        ++stats->staff[first->rune_type == RuneType::Fire ? "fire" : first->rune_type == RuneType::Water ? "water" :
                       first->rune_type == RuneType::Earth ? "earth" : "arcane"];
    }
    auto& orb = state_.staff_orbs.emplace_back();
    orb.id = state_.next_entity_id++;
    orb.owner_player_id = caster.id;
    orb.owner_deaths = caster.deaths;
    orb.team = caster.team;
    orb.element = first->rune_type;
    orb.origin = pivot;
    orb.direction = {std::cos(rotation), std::sin(rotation)};
}

bool GameApp::StaffLandingClear(Vector2 position, int caster_id) const {
    const auto& map = state_.map;
    const float tile = float(map.cell_size);
    const auto cell = WorldToCell(position);
    if (!IsLand(map.GetTile(cell))) return false;
    // Terrain collides at the character origin, solids at the feet. A blink
    // must fit both boxes without running pickup or collision side effects.
    const Rectangle feet = GetPlayerCollisionRect(position);
    auto body = feet;
    body.y -= Constants::kPlayerHitboxOffsetY;
    if (body.x < 0 || body.y < 0 || body.x + body.width > map.width * tile ||
        body.y + body.height > map.height * tile) return false;
    for (int y = cell.y - 1; y <= cell.y + 1; ++y) {
        for (int x = cell.x - 1; x <= cell.x + 1; ++x) {
            if (map.GetTile({x, y}) == TileType::Water &&
                CheckCollisionRecs(body, CollisionWorld::TerrainCellBounds({x, y}, map.cell_size))) return false;
        }
    }
    for (const auto& wall : state_.ice_walls) {
        if (wall.alive && wall.state == IceWallState::Active && CheckCollisionRecs(feet, TileBounds(wall.cell, tile)))
            return false;
    }
    for (const auto& object : state_.map_objects) {
        if (object.alive && object.collision_enabled && !object.walkable &&
            CheckCollisionRecs(feet, GetMapObjectCollisionAabb(object, FindObjectPrototype(object.prototype_id)))) return false;
    }
    for (const auto& player : state_.players) {
        if (player.alive && player.id != caster_id && CheckCollisionRecs(feet, GetPlayerCollisionRect(player))) return false;
    }
    return true;
}

void GameApp::TryStaffBlink(StaffOrb& orb) {
    auto* caster = FindPlayerById(orb.owner_player_id);
    const auto point = orb.Position(orb.impact_age);
    if (!caster || !caster->alive || caster->deaths != orb.owner_deaths ||
        !IsLand(state_.map.GetTile(WorldToCell(point)))) return;
    // Never search beyond the hit or rescue a water impact. Back up only
    // enough to fit a wizard against a wall or another wizard.
    const float limit = std::min(state_.map.cell_size * .5f, orb.impact_age * StaffOrb::kSpeed);
    for (float back = 0; back <= limit; back += 1.f) {
        const auto destination = Vector2Subtract(point, Vector2Scale(orb.direction, back));
        if (!StaffLandingClear(destination, caster->id)) continue;
        orb.impact = Impact::Blink;
        orb.departure = caster->pos;
        orb.landing = destination;
        caster->pos = destination;
        caster->vel = {};
        caster->knockback_remaining = {};
        caster->knockback_ticks = 0;
        caster->riding_band = false;
        for (auto& hook : state_.grappling_hooks) {
            if (hook.owner_player_id == caster->id ||
                (hook.latch_target_type == GrapplingHookLatchTargetType::Player && hook.latch_target_id == caster->id))
                hook.alive = false;
        }
        return;
    }
}

void GameApp::AdvanceStaffOrb(StaffOrb& orb, float previous_age) {
    const auto& map = state_.map;
    const float tile = float(map.cell_size);
    const float range_time = orb.MaxFlightSeconds(tile);
    const float until = std::min(range_time, orb.age);
    const Vector2 start = orb.Position(previous_age);
    const Vector2 end = orb.Position(until);
    const Vector2 delta = Vector2Subtract(end, start);

    enum class Hit { None, Boundary, Wall, Object, Player };
    Hit hit = Hit::None;
    int id = -1;
    float fraction = 1.f;
    const auto clip = [&](float p, float d, float extent) {
        if (d == 0) return;
        const float bound = d > 0 ? extent - StaffOrb::kRadius : StaffOrb::kRadius;
        const float t = (bound - p) / d;
        if (t <= fraction) {
            fraction = std::max(0.f, t);
            hit = Hit::Boundary;
        }
    };
    clip(start.x, delta.x, map.width * tile);
    clip(start.y, delta.y, map.height * tile);

    const auto consider = [&](Rectangle bounds, Hit kind, int candidate) {
        const auto entry = CollisionWorld::SweptCircleEntry(start, end, StaffOrb::kRadius, bounds);
        if (!entry || (hit != Hit::None && *entry >= fraction)) return;
        fraction = *entry;
        hit = kind;
        id = candidate;
    };
    for (const auto& wall : state_.ice_walls) {
        if (wall.alive && wall.state == IceWallState::Active)
            consider(TileBounds(wall.cell, tile), Hit::Wall, wall.id);
    }
    for (const auto& object : state_.map_objects) {
        if (!object.alive || !object.collision_enabled || !object.stops_projectiles) continue;
        consider(GetMapObjectCollisionAabb(object, FindObjectPrototype(object.prototype_id)), Hit::Object, object.id);
    }
    for (const auto& player : state_.players) {
        if (!player.alive || player.id == orb.owner_player_id) continue;
        if (orb.element == RuneType::Fire && player.team == orb.team) continue;
        if (orb.element == RuneType::Earth && player.team != orb.team) continue;
        consider(GetPlayerCollisionRect(player), Hit::Player, player.id);
    }
    if (hit == Hit::None && orb.age < range_time) return;

    orb.impact_age = std::min(until, previous_age + fraction * (until - previous_age));
    orb.impact = Impact::Pop;
    const Vector2 point = orb.Position(orb.impact_age);
    if (orb.element == RuneType::Arcane) {
        TryStaffBlink(orb);
    } else if (hit == Hit::Player) {
        auto& target = *FindPlayerById(id);
        if (orb.element == RuneType::Fire) {
            ApplyDamageToPlayer(target, orb.owner_player_id, StaffOrb::kFireDamage, "staff_fire", true, point);
            if (target.alive) RefreshOrAddBurningStatus(target, orb.id, StaffOrb::kBurnSource, orb.owner_player_id);
        } else {
            orb.target_id = id;
            if (orb.element == RuneType::Earth) {
                orb.impact = Impact::Heal;
                ApplyImmediateHeal(target, StaffOrb::kHeal);
            } else if (target.team == orb.team) {
                orb.impact = Impact::RestoreMana;
                ApplyImmediateManaRestore(target, StaffOrb::kManaRestore);
            } else {
                orb.impact = Impact::Shock;
                target.mana = std::max(0.f, target.mana - StaffOrb::kManaDrain);
                AddFrozenStatus(target, Constants::kFrozenStatusDurationSeconds);
            }
        }
    } else if (orb.element == RuneType::Fire && hit == Hit::Wall) {
        for (auto& wall : state_.ice_walls) {
            if (wall.id == id && wall.owner_team != orb.team) DamageIceWall(wall, StaffOrb::kFireDamage);
        }
    } else if (orb.element == RuneType::Fire && hit == Hit::Object) {
        const auto* object = FindMapObjectById(id);
        if (object && (!BreachDrill::IsStructure(object->prototype_id) || object->owner_team != orb.team)) {
            const bool ignite = object->type == ObjectType::Unit && object->hp > StaffOrb::kFireDamage;
            if (ApplyObjectDamage(id, StaffOrb::kFireDamage, orb.owner_player_id, "staff_fire", point) && ignite) {
                // Stationary units have no player status list. Keep only the newest burn.
                for (auto& old : state_.staff_orbs) {
                    if (old.impact == Impact::IgniteObject && old.target_id == id) {
                        old.impact = Impact::Pop;
                        old.target_id = -1;
                    }
                }
                orb.impact = Impact::IgniteObject;
                orb.target_id = id;
            }
        }
    }
    PlayStaffImpact(orb);
}

void GameApp::UpdateStaffOrbs(float dt) {
    auto& orbs = state_.staff_orbs;
    if (orbs.empty()) return;
    for (auto& orb : orbs) {
        const float previous_age = orb.age;
        orb.age += dt;
        if (orb.impact == Impact::Flying) {
            AdvanceStaffOrb(orb, previous_age);
            if (auto* stats = bot_director_.Stats(orb.owner_player_id)) {
                if (orb.impact == Impact::Blink) ++stats->staff["blink"];
                if (orb.impact == Impact::Heal) ++stats->staff["heal"];
                if (orb.impact == Impact::RestoreMana) ++stats->staff["restore"];
                if (orb.impact == Impact::Shock) ++stats->staff["shock"];
            }
        }
        if (orb.impact == Impact::IgniteObject) {
            const int damage = BurnTicks(orb.age - orb.impact_age) - BurnTicks(previous_age - orb.impact_age);
            if (damage > 0) {
                ApplyObjectDamage(orb.target_id, damage, orb.owner_player_id, "burning", orb.Position(orb.age),
                                  DamageApplicationOptions{false, false});
            }
            const auto* target = FindMapObjectById(orb.target_id);
            if (!target || !target->alive || target->hp <= 0 ||
                orb.age - orb.impact_age >= Constants::kBurningStatusDurationSeconds) {
                orb.impact = Impact::Pop;
                orb.target_id = -1;
            }
        }
    }
    orbs.erase(std::remove_if(orbs.begin(), orbs.end(), [](const StaffOrb& orb) {
        return orb.impact != Impact::Flying && orb.impact != Impact::IgniteObject &&
               orb.age >= StaffOrb::kWaveSeconds && orb.age - orb.impact_age >= StaffOrb::kAfterglow;
    }), orbs.end());
}

void GameApp::PlayStaffImpact(const StaffOrb& orb) {
    if (headless_) return;
    const float elapsed = orb.age - orb.impact_age;
    if (orb.impact == Impact::Shock && elapsed <= .3f) {
        SpawnVolatileCastCasterFx(orb.target_id);
    } else if (orb.impact == Impact::Blink) {
        band_trails_.erase(orb.owner_player_id);
        PlayArcanePuffAt(orb.departure, elapsed, false);
        PlayArcanePuffAt(orb.landing, elapsed, true);
        for (const Vector2 center : {orb.departure, orb.landing}) {
            for (int i = 0; i < 8; ++i) {
                const float angle = i * PI * .25f + orb.id * .23f;
                const Vector2 radial{std::cos(angle), std::sin(angle)};
                Particle spark;
                spark.animation_key = i % 3 ? "arcane_spark" : "arcane_shard";
                spark.lifetime_seconds = .4f;
                spark.age_seconds = elapsed;
                spark.vel = Vector2Scale(radial, 20.f + (i % 3) * 9.f);
                spark.vel.y -= 24.f;
                spark.pos = Vector2Add(Vector2Add(center, Vector2Scale(radial, 7.f)), Vector2Scale(spark.vel, elapsed));
                spark.render_on_top = true;
                spark.alpha = 255;
                state_.particles.push_back(spark);
            }
        }
    }
}
