#pragma once

#include <deque>
#include <filesystem>
#include <optional>

#include "assets/map_loader.h"
#include "game/terrain.h"

namespace editor {

using Table = LootTableLibrary::LootTable;
using Asset = const ObjectPrototype*;

struct Board {
    int width = 0, height = 0;
    std::vector<MapCell> cells;
    LootTableLibrary::Overrides loot;
    size_t revision = 0;

    bool Inside(GridCoord p) const { return p.x >= 0 && p.y >= 0 && p.x < width && p.y < height; }
    const MapCell& At(GridCoord p) const { return cells.at(p.y * width + p.x); }
    TerrainCorners Corners(int x, int y) const;
    WaterFloorGrid WaterFloor() const;
    TallGrassGrid TallGrass() const;
};

struct Summary {
    std::vector<GridCoord> spawns;
    struct AltarLink {
        GridCoord slot;
        GridCoord output;  // A negative column marks an unassigned slot.
    };
    std::vector<AltarLink> altar_links;
    int objects = 0, vases = 0, altars = 0, working_altars = 0;
    std::vector<std::string> warnings;
};

class Document {
  public:
    explicit Document(const ObjectsDatabase& objects);
    static constexpr int kMinSize = 8, kMaxSize = 256;
    static std::string CheckName(const std::string& name);
    const Board& Data() const { return board_; }
    const std::filesystem::path& Path() const { return path_; }
    const Summary& Inspect() const;
    size_t Generation() const { return generation_; }
    bool Dirty() const { return before_.has_value() || board_.revision != saved_; }

    void New(int width, int height);
    void Resize(int width, int height);
    void Open(const std::filesystem::path& path);
    void Save(const std::filesystem::path& directory);
    Asset LayerAt(GridCoord p, bool terrain) const;
    void Paint(GridCoord p, Asset brush, bool erase);
    void Fill(GridCoord p, Asset brush);
    void SetLoot(const std::string& id, const Table* custom);
    void Commit();
    bool CanUndo() const { return before_ || !undo_.empty(); }
    bool CanRedo() const { return !before_ && !redo_.empty(); }
    void Undo();
    void Redo();

  private:
    const ObjectsDatabase& objects_;
    Asset grass_;
    Board board_;
    std::optional<Board> before_;
    std::deque<Board> undo_, redo_;
    size_t next_ = 1, saved_ = 0, generation_ = 0;
    std::filesystem::path path_;
    mutable std::optional<Summary> summary_;

    void Reset(Board board, const std::filesystem::path& path);
    void BeginChange();
    void PaintCell(GridCoord p, Asset brush, bool erase);
    void Restore(std::deque<Board>& from, std::deque<Board>& to);
};

bool OnTerrainLayer(Asset asset);
std::string Name(Asset asset);

}  // namespace editor
