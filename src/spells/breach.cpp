#include "core/game_app.h"

#include <algorithm>
#include <cmath>

#include <raymath.h>

#include "collision/collision_world.h"

namespace {
using Target = BreachCast::Target;
constexpr float kInitialSpeed = 0.1f * Constants::kProjectileSpeed;

// A straight drill cuts a strip as wide as its bit. Expand across that strip
// only, so the tip stops exactly on the front face of the nearest obstacle.
struct Contact {
    Target type = Target::None;
    int id = -1;
    float fraction = 1.0f;

    void Check(Vector2 start, Vector2 delta, Rectangle bounds, Target candidate, int candidate_id) {
        if (delta.x != 0) {
            bounds.y -= BreachCast::kRadius;
            bounds.height += 2 * BreachCast::kRadius;
        } else {
            bounds.x -= BreachCast::kRadius;
            bounds.width += 2 * BreachCast::kRadius;
        }
        const auto entry = CollisionWorld::SegmentAabb(start, delta, bounds);
        if (entry && (type == Target::None || *entry < fraction)) *this = {candidate, candidate_id, *entry};
    }
};

bool CanDrill(const MapObjectInstance& object, int team) {
    return object.alive && object.collision_enabled && object.stops_projectiles &&
           object.state == MapObjectState::Active && object.hp > 0 &&
           (object.type == ObjectType::Unit || object.type == ObjectType::Destructible) &&
           (!BreachDrill::IsStructure(object.prototype_id) || object.owner_team != team);
}
}  // namespace

bool BreachDrill::IsStructure(const std::string& prototype_id) {
    return prototype_id == Constants::kManaCrystalId || prototype_id == "fire_flower";
}

Vector2 BreachCast::Axis() const {
    const auto step = CardinalStep(direction);
    return {float(step.x), float(step.y)};
}

bool BreachCast::Valid() const {
    constexpr float max_range = kRangeTiles * Constants::kRuneCellSize;
    constexpr float max_age = kFormation + kAcceleration + max_range / kTopSpeed + kDrilling + kBreakup +
                              2 * float(Constants::kFixedDt);
    return id >= 0 && earth.x >= 0 && earth.y >= 0 &&
           direction >= SpellDirection::Left && direction <= SpellDirection::Bottom &&
           age >= 0 && age <= max_age &&
           (contact_age == -1 || (contact_age >= kFormation && contact_age <= age)) &&
           (end_age == -1 || (end_age >= kFormation && end_age >= contact_age && end_age <= age)) &&
           stop_distance >= 0 && stop_distance <= max_range &&
           (contact_age < 0 ? target == Target::None && target_id == -1 && damage == 0
                            : target >= Target::Player && target <= Target::Wall && target_id >= 0 &&
                                  damage >= 0 && damage <= 2 * BreachDrill::kDamage);
}

float BreachCast::Speed(float flight_seconds) {
    const float u = std::clamp(flight_seconds / kAcceleration, 0.0f, 1.0f);
    return kInitialSpeed + (kTopSpeed - kInitialSpeed) * u * u;
}

// Integrate the quadratic speed ramp analytically so host sweeps and client
// rendering agree throughout acceleration and at terminal speed.
float BreachCast::Travel(float flight_seconds) {
    const float t = std::clamp(flight_seconds, 0.0f, kAcceleration);
    const float u = t / kAcceleration;
    return t * (kInitialSpeed + (kTopSpeed - kInitialSpeed) * u * u / 3.0f) +
           kTopSpeed * std::max(0.0f, flight_seconds - kAcceleration);
}

float BreachCast::FlightTimeTo(float tip_distance) {
    const float distance = tip_distance - kNose;
    if (distance <= 0) return 0;
    const float ramp = Travel(kAcceleration);
    if (distance >= ramp) return kAcceleration + (distance - ramp) / kTopSpeed;
    // Invert the short cubic acceleration curve to within one millisecond.
    float lo = 0, hi = kAcceleration;
    for (int i = 0; i < 8; ++i) {
        const float mid = (lo + hi) * .5f;
        if (Travel(mid) < distance) lo = mid;
        else hi = mid;
    }
    return hi;
}

Vector2 BreachCast::Tip(Vector2 origin, float visual_age, float tile) const {
    const float limit = contact_age >= 0 || end_age >= 0 ? stop_distance : kRangeTiles * tile;
    const float distance = std::min(limit, kNose + Travel(visual_age - kFormation));
    return Vector2Add(origin, Vector2Scale(Axis(), distance));
}

bool GameApp::CastBreach(const SpellRuntimeMatch& match) {
    if (!IsSimulationHost() || match.matched_cells.size() != 2) return false;
    const auto& cells = match.matched_cells;
    const GridCoord fire = match.cast_origin;
    if (!(cells[0] == fire) && !(cells[1] == fire)) return false;
    const GridCoord earth = cells[0] == fire ? cells[1] : cells[0];
    BreachCast cast{state_.next_entity_id, earth, match.direction};
    if (!state_.map.IsInside(fire) || !state_.map.IsInside(earth) || !cast.Valid() ||
        earth.x - fire.x != cast.Axis().x || earth.y - fire.y != cast.Axis().y) return false;
    ++state_.next_entity_id;
    state_.breach_drills.push_back({cast, match.caster_player_id, match.caster_team});
    event_queue_.Push(SpellCastEvent{match.caster_player_id, match.spell_name,
                                    CellToWorldCenter(earth), match.direction});
    return true;
}

void GameApp::AdvanceBreach(BreachDrill& drill, float previous_age) {
    auto& cast = drill.cast;
    const float tile = state_.map.cell_size;
    const Vector2 origin = CellToWorldCenter(cast.earth);
    const Vector2 axis = cast.Axis();
    const float from = previous_age < BreachCast::kFormation ? 0.0f :
                       BreachCast::kNose + BreachCast::Travel(previous_age - BreachCast::kFormation);
    const float edge = axis.x > 0 ? state_.map.width * tile - origin.x : axis.x < 0 ? origin.x :
                       axis.y > 0 ? state_.map.height * tile - origin.y : origin.y;
    const float limit = std::min(edge, BreachCast::kRangeTiles * tile);
    const float to = std::min(limit, BreachCast::kNose + BreachCast::Travel(cast.age - BreachCast::kFormation));
    const Vector2 start = Vector2Add(origin, Vector2Scale(axis, from));
    const Vector2 delta = Vector2Scale(axis, to - from);

    // Non-damageable scenery and friendly structures still take the hit.
    // Test solids first so an exact tie never hits somebody through a wall.
    Contact hit;
    for (const auto& wall : state_.ice_walls) {
        if (!wall.alive || wall.state != IceWallState::Active) continue;
        hit.Check(start, delta, {wall.cell.x * tile, wall.cell.y * tile, tile, tile}, Target::Wall, wall.id);
    }
    for (const auto& object : state_.map_objects) {
        if (!object.alive || !object.collision_enabled || !object.stops_projectiles) continue;
        hit.Check(start, delta, GetMapObjectCollisionAabb(object, FindObjectPrototype(object.prototype_id)),
                  Target::Object, object.id);
    }
    for (const auto& player : state_.players) {
        if (!player.alive || player.team == drill.owner_team || player.id == drill.owner_player_id) continue;
        hit.Check(start, delta, GetPlayerCollisionRect(player), Target::Player, player.id);
    }

    if (hit.type != Target::None) {
        cast.stop_distance = std::min(limit, from + (to - from) * hit.fraction);
        cast.contact_age = cast.age;
        cast.target = hit.type;
        cast.target_id = hit.id;
    } else if (to >= limit) {
        cast.stop_distance = limit;
        cast.end_age = cast.age;
    }
}

bool GameApp::DrillTarget(BreachDrill& drill) {
    auto& cast = drill.cast;
    const Vector2 tip = cast.Tip(CellToWorldCenter(cast.earth), cast.age, state_.map.cell_size);
    // Round the cumulative budget once. A structure gets exactly twice each
    // normal pulse. No per-frame rounding and no payout after a broken latch.
    const float elapsed = cast.age - cast.contact_age;
    const int pulses = std::min(BreachDrill::kPulses, 1 + int((elapsed + 0.0001f) *
                                            (BreachDrill::kPulses - 1) / BreachCast::kDrilling));
    const int due = BreachDrill::kDamage * pulses / BreachDrill::kPulses;
    const int amount = due - drill.dealt;
    // The looping grind and its chip spray replace generic repeated hit FX.
    const DamageApplicationOptions impact{false, false};
    if (cast.target == Target::Player) {
        Player* player = FindPlayerById(cast.target_id);
        if (!player || !player->alive || player->team == drill.owner_team ||
            !CheckCollisionCircleRec(tip, BreachCast::kRadius, GetPlayerCollisionRect(*player))) return false;
        if (amount > 0) {
            cast.damage += std::min(amount, player->hp);
            ApplyDamageToPlayer(*player, drill.owner_player_id, amount, "breach", true, tip, impact);
        }
        if (!player->alive) return false;
    } else if (cast.target == Target::Wall) {
        auto& walls = state_.ice_walls;
        const auto wall = std::find_if(walls.begin(), walls.end(),
                                       [&](const auto& w) { return w.id == cast.target_id; });
        if (wall == walls.end() || !wall->alive || wall->state != IceWallState::Active ||
            wall->owner_team == drill.owner_team) return false;
        if (amount > 0) {
            cast.damage += std::min(2 * amount, int(std::ceil(wall->hp)));
            DamageIceWall(*wall, 2 * amount);
        }
        if (wall->hp <= 0) return false;
    } else {
        const auto* object = FindMapObjectById(cast.target_id);
        if (!object || !CanDrill(*object, drill.owner_team) ||
            !CheckCollisionCircleRec(tip, BreachCast::kRadius,
                                     GetMapObjectCollisionAabb(*object, FindObjectPrototype(object->prototype_id))))
            return false;
        if (amount > 0) {
            const int damage = amount * (BreachDrill::IsStructure(object->prototype_id) ? 2 : 1);
            const int hp = object->hp;
            if (!ApplyObjectDamage(cast.target_id, damage, drill.owner_player_id, "breach", tip, impact)) return false;
            cast.damage += std::min(hp, damage);
            if (damage >= hp) return false;
        }
    }
    drill.dealt = due;
    return pulses < BreachDrill::kPulses;
}

void GameApp::UpdateBreaches(float dt) {
    auto& drills = state_.breach_drills;
    if (drills.empty()) return;
    for (auto& drill : drills) {
        auto& cast = drill.cast;
        const float previous_age = cast.age;
        cast.age += dt;
        // The 48th fixed tick can land a few ulps short of the launch cel.
        if (previous_age < BreachCast::kFormation && std::abs(cast.age - BreachCast::kFormation) < 1e-6f)
            cast.age = BreachCast::kFormation;
        if (cast.end_age >= 0 || cast.age < BreachCast::kFormation) continue;
        if (cast.contact_age < 0) AdvanceBreach(drill, previous_age);
        if (cast.contact_age >= 0 && !DrillTarget(drill)) cast.end_age = cast.age;
    }
    drills.erase(std::remove_if(drills.begin(), drills.end(), [](const BreachDrill& drill) {
        return drill.cast.end_age >= 0 && drill.cast.age - drill.cast.end_age >= BreachCast::kBreakup;
    }), drills.end());
}
