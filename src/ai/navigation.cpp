#include "ai/navigation.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <queue>

#include <raymath.h>

namespace ai {

Vector2 Navigation::Center(int id) const {
    return {(id % width_ + 1) * step_, (id / width_ + 1) * step_ + Constants::kTerrainCollisionOffsetY};
}

int Navigation::Node(Vector2 point) const {
    const int x = std::clamp(int(std::round(point.x / step_)) - 1, 0, width_ - 1);
    const int y = std::clamp(int(std::round((point.y - Constants::kTerrainCollisionOffsetY) / step_)) - 1, 0, height_ - 1);
    return y * width_ + x;
}

void Navigation::Mark(std::vector<Occupancy>& grid, Rectangle box, Occupancy value) const {
    const float hx = Constants::kPlayerHitboxWidth * 0.5f;
    const float hy = Constants::kPlayerHitboxHeight * 0.5f;
    const int a = Node({box.x - hx, box.y - hy});
    const int b = Node({box.x + box.width + hx, box.y + box.height + hy});
    for (int y = a / width_; y <= b / width_; ++y) {
        for (int x = a % width_; x <= b % width_; ++x) {
            const int id = y * width_ + x;
            // A destructible wall never overrides water or solid scenery.
            if (grid[id] != Open) continue;
            const auto p = Center(id);
            if (p.x + hx > box.x && p.x - hx < box.x + box.width &&
                p.y + hy > box.y && p.y - hy < box.y + box.height) grid[id] = value;
        }
    }
}

void Navigation::Build(const MapData& map) {
    step_ = map.cell_size * 0.5f;
    width_ = map.width * 2 - 1;
    height_ = map.height * 2;
    terrain_.assign(width_ * height_, Open);
    occupied_.clear();
    const float size = float(map.cell_size);
    for (int y = 0; y < map.height; ++y) {
        for (int x = 0; x < map.width; ++x) {
            if (map.GetTile({x,y}) != TileType::Water) continue;
            Mark(terrain_, {x * size + Constants::kTerrainCollisionOffsetX,
                           y * size + Constants::kTerrainCollisionOffsetY, size, size});
        }
    }
}

void Navigation::Update(const GameState& state, const std::vector<Rectangle>& solid_objects) {
    auto grid = terrain_;
    for (Rectangle box : solid_objects) {
        box.y -= Constants::kPlayerHitboxOffsetY;
        Mark(grid, box);
    }
    const float size = float(state.map.cell_size);
    // Keep an escape route through a forming wall for the brief interval
    // when it is visible but has no collision.
    before_ice_.clear();
    for (const auto& wall : state.ice_walls) {
        if (wall.alive && wall.state == IceWallState::Active) {
            Mark(grid, {wall.cell.x * size, wall.cell.y * size - Constants::kPlayerHitboxOffsetY, size, size}, Wall);
        }
    }
    for (const auto& wall : state.ice_walls) {
        if (!wall.alive || wall.state != IceWallState::Materializing) continue;
        if (before_ice_.empty()) before_ice_ = grid;
        Mark(grid, {wall.cell.x * size, wall.cell.y * size - Constants::kPlayerHitboxOffsetY, size, size}, Wall);
    }
    if (grid != occupied_) {
        occupied_.swap(grid);
        ++revision_;
        LabelComponents();
    }

    for (auto& costs : danger_) costs.assign(occupied_.size(), 0.0f);
    if (state.match.zone_enabled) {
        const auto center = state.match.arena_center_world;
        const float radius = state.match.arena_radius_world;
        for (int i = 0; i < int(occupied_.size()); ++i) {
            if (Vector2DistanceSqr(Center(i), center) > radius * radius) {
                for (auto& costs : danger_) costs[i] = 3.0f;
            }
        }
    }
    for (const auto& rune : state.runes) {
        if (rune.rune_type == RuneType::Earth) {
            Threat(state.map.CellCenterWorld(rune.cell), rune.owner_team, 2.4f * size, 6);
        }
    }
    for (const auto& zone : state.influence_zones) {
        Threat(state.map.CellCenterWorld(zone.cell), zone.team, 0.9f * size, 0.35f);
    }
    for (const auto& ember : state.embers_tile_modifiers) {
        if (ember.alive) Threat(state.map.CellCenterWorld(ember.cell), ember.owner_team, size * 1.5f, 4);
    }
    for (const auto& spirit : state.fire_spirits) {
        if (spirit.alive && spirit.state == FireSpiritState::Projectile &&
            spirit.impact_time_seconds - state.match.elapsed_seconds < 1.0f) {
            Threat(spirit.target_world, spirit.owner_team, Constants::kFireWaveRangeWorld, 7);
        }
    }
    for (const auto& shot : state.projectiles) {
        if (!shot.alive) continue;
        for (int i = 0; i < 6; ++i) {
            Threat(Vector2Add(shot.pos, Vector2Scale(shot.vel, i * 0.055f)), shot.owner_team, size, 2.0f);
        }
    }
}

void Navigation::Threat(Vector2 point, int owner_team, float radius, float cost) {
    auto& costs = danger_[owner_team == Constants::kTeamRed ? Constants::kTeamBlue : Constants::kTeamRed];
    const int a = Node({point.x - radius, point.y - radius});
    const int b = Node({point.x + radius, point.y + radius});
    for (int y = a / width_; y <= b / width_; ++y) {
        for (int x = a % width_; x <= b % width_; ++x) {
            const int id = y * width_ + x;
            const float f = Vector2DistanceSqr(point, Center(id)) / (radius * radius);
            if (f < 1) costs[id] += cost * (1 - f);
        }
    }
}

float Navigation::Danger(Vector2 point, int team) const { return danger_[team][Node(point)]; }

void Navigation::LabelComponents() {
    component_.assign(occupied_.size(), 0);
    std::vector<int> queue;
    int label = 0;
    for (int start = 0; start < int(occupied_.size()); ++start) {
        if (occupied_[start] || component_[start]) continue;
        component_[start] = ++label;
        queue.clear();
        queue.push_back(start);
        for (size_t i = 0; i < queue.size(); ++i) {
            const int here = queue[i];
            for (int next : {here - 1, here + 1, here - width_, here + width_}) {
                if (next < 0 || next >= int(occupied_.size()) || std::abs(next % width_ - here % width_) > 1 ||
                    occupied_[next] || component_[next]) continue;
                component_[next] = label;
                queue.push_back(next);
            }
        }
    }
}

int Navigation::Closest(Vector2 point, int component) const {
    const int nearest = Node(point);
    if (component_[nearest] && (!component || component_[nearest] == component)) return nearest;
    int best = -1;
    float distance = std::numeric_limits<float>::max();
    const int x = nearest % width_, y = nearest / width_;
    for (int r = 1; r <= std::max(width_, height_); ++r) {
        for (int j = std::max(0, y - r); j <= std::min(height_ - 1, y + r); ++j) {
            const int delta = std::abs(j - y) == r ? 1 : r * 2;
            for (int i = x - r; i <= x + r; i += delta) {
                if (i < 0 || i >= width_) continue;
                const int id = j * width_ + i;
                if (!component_[id] || (component && component_[id] != component)) continue;
                const float d = Vector2DistanceSqr(Center(id), point);
                if (d < distance) {
                    best = id;
                    distance = d;
                }
            }
        }
        if (best >= 0 && distance < r * r * step_ * step_) break;
    }
    return best;
}

bool Navigation::Reachable(Vector2 from, Vector2 target, float tolerance) const {
    const int start = Closest(from);
    if (start < 0) return false;
    const int nearest = Node(target);
    const float limit = tolerance * tolerance;
    if (Vector2DistanceSqr(Center(nearest), target) > limit) return false;
    if (component_[start] == component_[nearest]) return true;

    // Looking for a usable pickup, altar or retreat point only needs nodes
    // inside its interaction radius, even if a wall splits the entire map.
    const int a = Node({target.x - tolerance, target.y - tolerance});
    const int b = Node({target.x + tolerance, target.y + tolerance});
    for (int y = a / width_; y <= b / width_; ++y) {
        for (int x = a % width_; x <= b % width_; ++x) {
            const int id = y * width_ + x;
            if (component_[start] == component_[id] && Vector2DistanceSqr(Center(id), target) <= limit) return true;
        }
    }
    return false;
}

// On split islands the geometric center may be water, or reachable only via
// a long detour outside the circle. Walk the connected shore until there is
// a few tiles' breathing room. If the island is lost, minimize exposure.
Vector2 Navigation::Refuge(const GameState& state, const Player& p, float radius) const {
    const auto center = state.match.arena_center_world;
    const int start = Closest(p.pos);
    if (start < 0) return p.pos;
    // At minimum radius very little walkable ground may remain. Avoid
    // sending the whole team into the same one-tile peninsula for a
    // safety buffer that they no longer need once shrinking stops.
    const float shrinking = std::max(0.f, radius - state.match.min_arena_radius_tiles * state.map.cell_size);
    const float safe = std::max(0.f, radius - std::min(5 * step_, shrinking + 2.5f * step_));
    std::vector<int> queue{start};
    std::vector<int> steps(occupied_.size(), -1);
    steps[start] = 0;
    int best = start;
    float best_score = std::numeric_limits<float>::max();
    for (size_t i = 0; i < queue.size(); ++i) {
        const int here = queue[i];
        const float cost = steps[here] * step_;
        if (cost >= best_score) break;
        const auto point = Center(here);
        const float distance = Vector2Distance(point, center);
        const float exposure = std::max(0.f, distance - safe);
        float score = cost + 5 * exposure + step_ * danger_[p.team][here];
        if (radius > 0) {
            if (distance > radius - 3) score += 12 * step_;
            // In the final circle only a sliver of each shore may remain.
            // Spread along it instead of forcing an ally back into the zone.
            for (const auto& other : state.players) {
                if (!other.alive || other.id == p.id || other.NotVisibleTo(p.team)) continue;
                if (Vector2DistanceSqr(point, other.pos) < 23 * 23) score += step_ * 7;
            }
        }
        if (score < best_score) {
            best_score = score;
            best = here;
        }
        for (int next : {here - 1, here + 1, here - width_, here + width_}) {
            if (next < 0 || next >= int(steps.size()) || std::abs(next % width_ - here % width_) > 1 ||
                occupied_[next] || steps[next] >= 0) continue;
            steps[next] = steps[here] + 1;
            queue.push_back(next);
        }
    }
    return Center(best);
}

// Check every crossed grid edge, including the two adjacent squares at a diagonal corner.
bool Navigation::Clear(Vector2 from, Vector2 target, bool before_ice) const {
    const auto& grid = before_ice && !before_ice_.empty() ? before_ice_ : occupied_;
    const int a = Node(from), b = Node(target);
    int x = a % width_, y = a / width_;
    const int dx = b % width_ - x, dy = b / width_ - y;
    const int n = std::max(std::abs(dx), std::abs(dy));
    if (grid[a]) return false;
    for (int i = 1; i <= n; ++i) {
        const int nx = a % width_ + int(std::round(float(dx * i) / n));
        const int ny = a / width_ + int(std::round(float(dy * i) / n));
        if (grid[ny * width_ + nx] || grid[y * width_ + nx] || grid[ny * width_ + x]) return false;
        x = nx;
        y = ny;
    }
    return true;
}

std::vector<Vector2> Navigation::Path(Vector2 from, Vector2 target, int team, float caution,
                                      Vector2 center, float safe_radius, Ice ice) const {
    const int start = Closest(from);
    if (start < 0) return {};
    const int end = Closest(target, ice == Ice::PlanThrough ? 0 : component_[start]);
    if (end < 0) return {};
    const auto estimate = [&](int id) {
        const int dx = std::abs(id % width_ - end % width_), dy = std::abs(id / width_ - end / width_);
        return std::max(dx,dy) + 0.41421356f * std::min(dx,dy);
    };
    using Entry = std::pair<float, int>;
    std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> open;
    std::vector<float> cost(occupied_.size(), std::numeric_limits<float>::max());
    std::vector<int> parent(occupied_.size(), -1);
    // The last safe circle can split the island in two. Don't route
    // through the storm and then turn back on every escape decision.
    // Aim for the nearest reachable bank and keep casting across water.
    int reached = start;
    const float limit2 = safe_radius * safe_radius;
    open.emplace(estimate(start), start);
    cost[start] = 0;
    while (!open.empty()) {
        const auto [f, here] = open.top();
        open.pop();
        if (here == end) {
            reached = end;
            break;
        }
        if (f > cost[here] + estimate(here)) continue;
        if (safe_radius > 0 && estimate(here) < estimate(reached)) reached = here;
        for (int dy = -1; dy <= 1; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) {
                if ((!dx && !dy) || here % width_ + dx < 0 || here % width_ + dx >= width_) continue;
                const int next = here + dy * width_ + dx;
                if (next < 0 || next >= int(cost.size()) || occupied_[next] == Solid) continue;
                if (occupied_[next] == Wall && ice == Ice::Block) continue;
                if (dx && dy && (occupied_[here + dx] || occupied_[here + dy * width_])) continue;
                if (safe_radius > 0 && Vector2DistanceSqr(Center(next), center) > limit2) continue;
                // Prefer a long detour over destroying multiple wall segments.
                const float penalty = occupied_[next] == Wall ? 40.f : 0.f;
                const float candidate = cost[here] + (dx && dy ? 1.41421356f : 1.0f) +
                                        danger_[team][next] * caution + penalty;
                if (candidate >= cost[next]) continue;
                parent[next] = here;
                cost[next] = candidate;
                open.emplace(candidate + estimate(next), next);
            }
        }
    }
    if (ice == Ice::PlanThrough && reached != end) return {};
    std::vector<Vector2> path;
    for (int i = reached; i != -1; i = parent[i]) path.push_back(Center(i));
    std::reverse(path.begin(), path.end());
    return path;
}
}  // namespace ai
