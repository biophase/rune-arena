#include "document.h"

#include <stdexcept>

#include "assets/map_catalog.h"

namespace editor {
namespace fs = std::filesystem;
namespace {
void WriteLayer(const fs::path& path, const Board& board, bool object_layer) {
    std::vector<Color> pixels;
    pixels.reserve(board.cells.size());
    for (const auto& cell : board.cells) {
        const auto asset = object_layer ? cell.object : cell.terrain;
        pixels.push_back(asset ? Color{asset->map_r, asset->map_g, asset->map_b, 255} : BLANK);
    }
    const Image image{pixels.data(), board.width, board.height, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
    if (!ExportImage(image, path.string().c_str())) throw std::runtime_error("Unable to export " + path.filename().string());
}

// Replace only the runtime layers. Leave Aseprite sources and other exports alone.
void ReplaceLayers(const fs::path& stage, const fs::path& target) {
    std::vector<fs::path> backups, installed;
    const auto backup = stage.parent_path() / ".previous";
    fs::create_directory(backup);
    try {
        for (auto suffix : {"terrain.png", "objects.png", "loot.json"}) {
            const auto dst = MapCatalog::Layer(target, suffix);
            const auto src = MapCatalog::Layer(stage, suffix);
            if (fs::exists(dst)) {
                if (!fs::is_regular_file(dst)) throw std::runtime_error("Expected a file at " + dst.string());
                fs::rename(dst, backup / dst.filename());
                backups.push_back(dst);
            }
            if (fs::exists(src)) {
                fs::rename(src, dst);
                installed.push_back(dst);
            }
        }
    } catch (...) {
        for (const auto& path : installed) fs::remove(path);
        for (const auto& path : backups) fs::rename(backup / path.filename(), path);
        throw;
    }
}

}  // namespace

void Document::Save(const fs::path& directory) {
    Commit();
    const auto name = directory.filename().string();
    auto error = CheckName(name);
    if (!error.empty()) throw std::runtime_error(error);
    const auto root = directory.parent_path();
    const bool replacing = !path_.empty() && directory == path_ && MapCatalog::IsLayered(path_);
    if (!replacing && (fs::exists(directory) || fs::exists(root / (name + ".png")) || fs::exists(root / (name + ".PNG")))) {
        throw std::runtime_error("A map with this name exists. Choose a different name");
    }
    if (!root.empty()) fs::create_directories(root);
    const auto work = root / (".editing-" + name);
    if (!fs::create_directory(work)) throw std::runtime_error("Check " + work.string() + " for an interrupted save");
    const auto stage = work / name;
    std::error_code ec;
    try {
        fs::create_directories(stage / "exports");
        WriteLayer(MapCatalog::Layer(stage, "terrain.png"), board_, false);
        WriteLayer(MapCatalog::Layer(stage, "objects.png"), board_, true);
        if (!board_.loot.empty() &&
            !LootTableLibrary::SaveOverrides(MapCatalog::Layer(stage, "loot.json").string(), board_.loot)) {
            throw std::runtime_error("Could not write loot settings");
        }
        // Verify against the same loader the game uses before touching the original files.
        MapData check;
        std::vector<MapCell> cells;
        if (!MapLoader{}.Load(stage.string(), &objects_, check, &cells) || cells != board_.cells ||
            check.loot_overrides.size() != board_.loot.size()) {
            throw std::runtime_error("Map did not pass reload verification");
        }
        if (replacing) ReplaceLayers(stage, directory);
        else fs::rename(stage, directory);
    } catch (...) {
        // Never discard a recovery copy if a filesystem error also prevented rollback.
        if (!fs::exists(work / ".previous") || fs::is_empty(work / ".previous")) fs::remove_all(work, ec);
        throw;
    }
    fs::remove_all(work, ec);
    path_ = directory;
    saved_ = board_.revision;
}

}  // namespace editor
