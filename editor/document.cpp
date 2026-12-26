#include "document.h"

#include <algorithm>
#include <cctype>
#include <stdexcept>

#include "assets/map_catalog.h"
#include "core/constants.h"

namespace editor {
namespace fs = std::filesystem;

bool OnTerrainLayer(Asset asset) {
    return asset->type == ObjectType::Terrain && !asset->terrain_is_spawn_point;
}

std::string Name(Asset asset) {
    if (!asset) return "Empty";
    if (!asset->editor_name.empty()) return asset->editor_name;
    std::string label = asset->id;
    std::replace(label.begin(), label.end(), '_', ' ');
    if (!label.empty()) label.front() = static_cast<char>(std::toupper(static_cast<unsigned char>(label.front())));
    return label;
}

TerrainCorners Board::Corners(int x, int y) const {
    return ResolveTerrainCorners(width, height, x, y, [&](int col, int row) {
        const auto& cell = At({col, row});
        return cell.object && cell.object->terrain_is_spawn_point ? TileType::SpawnPoint : cell.terrain->terrain_tile;
    });
}

WaterFloorGrid Board::WaterFloor() const {
    WaterFloorGrid grid;
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            if (At({x, y}).terrain->IsDeepWater()) grid.Mark(width, height, x, y);
        }
    }
    return grid;
}

TallGrassGrid Board::TallGrass() const {
    TallGrassGrid grid;
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
            grid.Mark(width, height, x, y, At({x, y}).terrain->tall_grass);
    return grid;
}

Document::Document(const ObjectsDatabase& objects) : objects_(objects), grass_(objects.FindById("grass")) {
    if (!grass_ || !grass_->has_map_key) throw std::runtime_error("Missing grass in objects.json");
}

std::string Document::CheckName(const std::string& name) {
    if (name.empty() || name.size() > 48) return "Enter a map name with 1 to 48 characters";
    if (name.front() == ' ' || name.back() == ' ') return "Remove leading or trailing spaces";
    std::string upper;
    for (unsigned char c : name) {
        if (!std::isalnum(c) && c != ' ' && c != '-' && c != '_') return "Use letters, digits, spaces, - or _";
        upper += static_cast<char>(std::toupper(c));
    }
    if (MapCatalog::IsRetired(name) || upper == "CON" || upper == "AUX" || upper == "PRN" || upper == "NUL" ||
        (upper.size() == 4 && std::isdigit(upper[3]) && (upper.substr(0, 3) == "COM" || upper.substr(0, 3) == "LPT"))) {
        return "Choose another name. This name is reserved";
    }
    return {};
}

static void CheckSize(int width, int height) {
    if (width < Document::kMinSize || height < Document::kMinSize ||
        width > Document::kMaxSize || height > Document::kMaxSize) {
        throw std::runtime_error("Width and height must be between 8 and 256 tiles");
    }
}

void Document::Reset(Board board, const fs::path& path) {
    board_ = std::move(board);
    path_ = path;
    undo_.clear();
    redo_.clear();
    before_.reset();
    ++generation_;
    summary_.reset();
    saved_ = board_.revision;
}

void Document::New(int width, int height) {
    CheckSize(width, height);
    Board board;
    board.width = width;
    board.height = height;
    board.cells.assign(width * height, {grass_, nullptr});
    Reset(std::move(board), {});
}

void Document::Resize(int width, int height) {
    CheckSize(width, height);
    if (width == board_.width && height == board_.height) return;
    std::vector<MapCell> cells(width * height, {grass_, nullptr});
    for (int y = 0; y < std::min(height, board_.height); ++y) {
        std::copy_n(board_.cells.begin() + y * board_.width, std::min(width, board_.width), cells.begin() + y * width);
    }
    BeginChange();
    board_.width = width;
    board_.height = height;
    board_.cells = std::move(cells);
    Commit();
}

void Document::Open(const fs::path& path) {
    Board board;
    MapData map;
    if (!MapLoader{}.Load(path.string(), &objects_, map, &board.cells)) {
        throw std::runtime_error("Cannot load this map. Check its layers and loot file");
    }
    CheckSize(map.width, map.height);
    for (const auto& cell : board.cells) {
        if (!cell.terrain) throw std::runtime_error("Unknown map color. Check objects.json before editing");
    }
    board.width = map.width;
    board.height = map.height;
    board.loot = std::move(map.loot_overrides);
    Reset(std::move(board), path);
}

void Document::BeginChange() {
    // All changes between mouse-down and mouse-up share a single history entry.
    if (!before_) before_ = board_;
    ++generation_;
    summary_.reset();
}

void Document::Commit() {
    if (!before_) return;
    undo_.push_back(std::move(*before_));
    before_.reset();
    redo_.clear();
    board_.revision = next_++;
    size_t bytes = 0;
    for (const auto& board : undo_) bytes += board.cells.size() * sizeof(MapCell);
    while (undo_.size() > 1 && (undo_.size() > 128 || bytes > 32 * 1024 * 1024)) {
        bytes -= undo_.front().cells.size() * sizeof(MapCell);
        undo_.pop_front();
    }
}

void Document::Restore(std::deque<Board>& from, std::deque<Board>& to) {
    Commit();
    if (from.empty()) return;
    to.push_back(std::move(board_));
    board_ = std::move(from.back());
    from.pop_back();
    ++generation_;
    summary_.reset();
}

void Document::Undo() { Restore(undo_, redo_); }
void Document::Redo() { Restore(redo_, undo_); }

Asset Document::LayerAt(GridCoord p, bool terrain) const {
    const auto& cell = board_.At(p);
    // Keep older white terrain pixels on their original layer until edited.
    // Moving them on load could reverse team order on mixed-layer maps.
    if (cell.terrain->terrain_is_spawn_point) {
        if (terrain) return grass_;
        if (!cell.object) return cell.terrain;
    }
    return terrain ? cell.terrain : cell.object;
}

void Document::Paint(GridCoord p, Asset brush, bool erase) {
    if (!board_.Inside(p) || !brush || !brush->has_map_key) return;
    // A single remaining deep cell keeps the entire depth block visually deep.
    const bool shallow = !erase && brush->id == "water" && LayerAt(p, true)->IsDeepWater();
    if (!brush->IsDeepWater() && !shallow) {
        PaintCell(p, brush, erase);
        return;
    }
    const auto target = erase ? objects_.FindById("water") : brush;
    if (!target) return;
    constexpr int step = WaterFloorGrid::step;
    const int left = p.x / step * step, top = p.y / step * step;
    for (int y = top; y < std::min(board_.height, top + step); ++y) {
        for (int x = left; x < std::min(board_.width, left + step); ++x) {
            if ((erase || shallow) && !LayerAt({x, y}, true)->IsDeepWater()) continue;
            PaintCell({x, y}, target, false);
        }
    }
}

void Document::PaintCell(GridCoord p, Asset brush, bool erase) {
    const bool terrain = OnTerrainLayer(brush);
    const auto value = erase ? (terrain ? grass_ : nullptr) : brush;
    if (LayerAt(p, terrain) == value) return;
    auto& cell = board_.cells[p.y * board_.width + p.x];
    BeginChange();
    if (cell.terrain->terrain_is_spawn_point && (!cell.object || brush->terrain_is_spawn_point)) {
        cell.object = cell.terrain;
        cell.terrain = grass_;
    }
    (terrain ? cell.terrain : cell.object) = value;
}

void Document::Fill(GridCoord p, Asset brush) {
    if (!board_.Inside(p) || !brush || !brush->has_map_key) return;
    const bool terrain = OnTerrainLayer(brush);
    const auto read = [&](GridCoord q) { return LayerAt(q, terrain); };
    const auto old = read(p);
    if (old == brush) return;
    const int step = brush->IsDeepWater() ? WaterFloorGrid::step : 1;
    p = {p.x / step * step, p.y / step * step};
    // A coarse fill must not cross a narrow strip of land or flatten mixed shore blocks.
    const auto matches = [&](GridCoord q) {
        for (int y = q.y; y < std::min(q.y + step, board_.height); ++y) {
            for (int x = q.x; x < std::min(q.x + step, board_.width); ++x) {
                if (read({x, y}) != old) return false;
            }
        }
        return true;
    };
    std::vector<GridCoord> stack{p};
    while (!stack.empty()) {
        const auto q = stack.back();
        stack.pop_back();
        if (!board_.Inside(q) || !matches(q)) continue;
        // Visit individual cells during a fine fill so restoring a block doesn't
        // erase the neighbors we still need to visit to reach the next block.
        if (step == 1) PaintCell(q, brush, false);
        else Paint(q, brush, false);
        stack.insert(stack.end(), {{q.x - step, q.y}, {q.x + step, q.y}, {q.x, q.y - step}, {q.x, q.y + step}});
    }
}

void Document::SetLoot(const std::string& id, const Table* custom) {
    auto asset = objects_.FindById(id);
    if (!asset || !asset->has_map_key || asset->type != ObjectType::Destructible) {
        throw std::runtime_error("Choose a destructible asset");
    }
    if (custom) {
        auto error = LootTableLibrary::ValidateOverride(*custom, objects_);
        if (!error.empty()) throw std::runtime_error(error);
        BeginChange();
        board_.loot[id] = *custom;
        board_.loot[id].id = id;
    } else if (board_.loot.count(id)) {
        BeginChange();
        board_.loot.erase(id);
    }
    Commit();
}

const Summary& Document::Inspect() const {
    if (summary_) return *summary_;
    auto& result = summary_.emplace();
    std::vector<GridCoord> slots;
    for (int y = 0; y < board_.height; ++y) {
        for (int x = 0; x < board_.width; ++x) {
            const auto& cell = board_.At({x, y});
            if (cell.terrain->terrain_is_spawn_point) result.spawns.push_back({x, y});
            const auto obj = cell.object;
            if (!obj) continue;
            if (obj->terrain_is_spawn_point) continue;
            ++result.objects;
            if (obj->type == ObjectType::Destructible) ++result.vases;
            if (obj->id == "altar_output_simple") ++result.altars;
            if (obj->id == "altar_rune_slot_generic") slots.push_back({x, y});
        }
    }
    // MapLoader assigns terrain spawns first, then object spawns, in row-major order.
    for (int i = 0; i < static_cast<int>(board_.cells.size()); ++i) {
        auto obj = board_.cells[i].object;
        if (obj && obj->terrain_is_spawn_point) result.spawns.push_back({i % board_.width, i / board_.width});
    }
    if (result.spawns.size() != 2) result.warnings.push_back("Place two team spawns");
    std::vector<bool> active(slots.empty() ? 0 : board_.cells.size());
    int orphaned = 0;
    constexpr int radius = Constants::kAltarScanHalfExtentTiles;
    // Scan only the game's assignment area. Row-major order breaks distance
    // ties just like the IDs assigned when spawning map objects.
    for (auto slot : slots) {
        GridCoord nearest{-1, -1};
        int distance = 0;
        for (int y = std::max(0, slot.y - radius); y <= std::min(board_.height - 1, slot.y + radius); ++y) {
            for (int x = std::max(0, slot.x - radius); x <= std::min(board_.width - 1, slot.x + radius); ++x) {
                const auto obj = board_.At({x, y}).object;
                if (!obj || obj->id != "altar_output_simple") continue;
                const int dx = slot.x - x, dy = slot.y - y;
                if (nearest.x < 0 || dx * dx + dy * dy < distance) {
                    nearest = {x, y};
                    distance = dx * dx + dy * dy;
                }
            }
        }
        result.altar_links.push_back({slot, nearest});
        if (nearest.x >= 0) active[nearest.y * board_.width + nearest.x] = true;
        else ++orphaned;
    }
    result.working_altars = static_cast<int>(std::count(active.begin(), active.end(), true));
    if (!result.working_altars) result.warnings.push_back("Castle Charge needs an altar");
    else if (result.working_altars < result.altars) result.warnings.push_back("Altar missing slots");
    if (orphaned) result.warnings.push_back("Slot outside altar range");
    return result;
}

}  // namespace editor
