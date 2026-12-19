#include "document.h"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <iostream>
#include <stdexcept>

#include "assets/map_catalog.h"
#include "assets/sprite_metadata.h"

namespace fs = std::filesystem;
using namespace editor;

namespace {
#define CHECK(condition) do { if (!(condition)) throw std::runtime_error(std::string("Check failed: ") + #condition); } while (false)

struct TestFolder {
    fs::path path = fs::temp_directory_path() /
        ("rune-map-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    TestFolder() { CHECK(fs::create_directory(path)); }
    ~TestFolder() { std::error_code ec; fs::remove_all(path, ec); }
};

template <class Action> void ExpectError(Action action) {
    try { action(); } catch (const std::exception&) { return; }
    throw std::runtime_error("Expected failure");
}

void CatalogAndImport(const ObjectsDatabase& db, const fs::path& root) {
    const auto paths = MapCatalog::List("assets/maps");
    CHECK(std::none_of(paths.begin(), paths.end(), [](const fs::path& p) { return p.stem() == "classic"; }));
    CHECK(std::find(paths.begin(), paths.end(), fs::path("assets/maps/twinlane")) != paths.end());
    for (const auto& path : {"assets/maps/twinlane", "assets/maps/islands.png", "assets/maps/default.png",
                             "assets/maps/default_old.png"}) {
        Document doc(db);
        doc.Open(path);
        CHECK(!doc.Dirty());
        const auto copy = root / fs::path(path).stem();
        doc.Save(copy);
        CHECK(MapCatalog::IsLayered(copy));
        CHECK(fs::exists(MapCatalog::Layer(copy, "loot.json")) == !doc.Data().loot.empty());
        MapData original, after;
        CHECK(MapLoader{}.Load(path, &db, original));
        CHECK(MapLoader{}.Load(copy.string(), &db, after));
        CHECK(original.width == after.width && original.height == after.height);
        CHECK(original.loot_overrides.size() == after.loot_overrides.size());
        CHECK(original.tiles == after.tiles && original.spawn_points == after.spawn_points);
        CHECK(original.object_seeds.size() == after.object_seeds.size());
        for (size_t i = 0; i < original.object_seeds.size(); ++i) {
            CHECK(original.object_seeds[i].cell == after.object_seeds[i].cell);
            CHECK(original.object_seeds[i].prototype_id == after.object_seeds[i].prototype_id);
        }
        CHECK(doc.Inspect().spawns == original.spawn_points);
    }
    for (const auto& bad : {"", ".editing-name", "classic", "Classic", "..", "aux", "test/f", "a\\b", "try."}) {
        CHECK(!Document::CheckName(bad).empty());
    }
}

void SpawnLayers(const ObjectsDatabase& db, const fs::path& root) {
    Document doc(db);
    const auto* marker = db.FindById("team_spawn_point");
    const auto* grass = db.FindById("grass");
    const auto* water = db.FindById("water");
    doc.New(8, 8);
    doc.Paint({1, 0}, marker, false);
    const auto path = root / "mixed";
    doc.Save(path);
    const auto terrain = MapCatalog::Layer(path, "terrain.png").string();
    auto image = LoadImage(terrain.c_str());
    CHECK(image.data);
    ImageDrawPixel(&image, 7, 7, WHITE);
    CHECK(ExportImage(image, terrain.c_str()));
    UnloadImage(image);

    // A terrain marker takes precedence over an earlier object marker.
    doc.Open(path);
    const std::vector<GridCoord> expected{{7, 7}, {1, 0}};
    CHECK(doc.Inspect().spawns == expected);
    CHECK(doc.LayerAt({7, 7}, false) == marker && doc.LayerAt({7, 7}, true) == grass);
    doc.Save(path);
    doc.Open(path);
    CHECK(doc.Inspect().spawns == expected);
    doc.Paint({7, 7}, marker, true);
    CHECK(doc.Inspect().spawns.size() == 1 && doc.LayerAt({7, 7}, false) == nullptr);
    doc.Undo();
    doc.Fill({7, 7}, water);
    CHECK(doc.LayerAt({7, 7}, false) == marker && doc.LayerAt({7, 7}, true) == water);
    CHECK(doc.Inspect().spawns.size() == 2);
}

void Painting(const ObjectsDatabase& db, const fs::path& root) {
    const auto water = db.FindById("water"), grass = db.FindById("grass"), stone = db.FindById("stone_tiles");
    Document d(db);
    d.New(8, 8);
    CHECK(d.Data().Corners(0, 0).grass_mask == 15);
    d.Paint({3, 3}, water, false);
    CHECK(d.Data().Corners(3, 3).grass_mask == 14);
    CHECK(d.Data().Corners(2, 3).grass_mask == 13);
    CHECK(d.Data().Corners(2, 2).grass_mask == 11);
    CHECK(d.Data().Corners(3, 2).grass_mask == 7);
    d.Paint({3, 3}, stone, false);
    CHECK(d.Data().Corners(2, 2).stone_mask == 4 && d.Data().Corners(2, 2).UseStoneBase());
    d.Paint({2, 2}, water, false);
    CHECK(!d.Data().Corners(2, 2).UseStoneBase());
    CHECK(d.Data().Corners(2, 2).TransitionMask() == 14);
    d.Paint({0, 0}, water, false);
    d.Paint({7, 7}, stone, false);
    CHECK(d.Data().Corners(-1, -1).grass_mask == 0 && d.Data().Corners(7, 7).stone_mask == 15);
    d.Commit();
    d.Undo();
    CHECK(!d.Dirty() && !d.CanUndo() && d.CanRedo());
    d.Redo();
    CHECK(d.Data().At({0, 0}).terrain == water);
    d.Undo();
    for (int y = 0; y < 8; ++y) d.Paint({4, y}, stone, false);
    d.Commit();
    CHECK(!d.CanRedo());
    d.Fill({0, 0}, water);
    d.Commit();
    CHECK(d.Data().At({3, 7}).terrain == water && d.Data().At({5, 0}).terrain == grass);
    d.Paint({0, 0}, db.FindById("lilly_pad"), false);
    d.Paint({1, 0}, db.FindById("team_spawn_point"), false);
    d.Commit();
    d.Save(root / "paint");
    d.Open(root / "paint");
    CHECK(d.Data().At({1, 0}).terrain == water);
    d.Paint({0, 0}, db.FindById("lilly_pad"), true);
    d.Commit();
    CHECK(!d.Data().At({0, 0}).object && d.Data().At({0, 0}).terrain == water);
    d.Resize(12, 14);
    CHECK(d.Data().At({11, 13}).terrain == grass && d.Data().At({0, 0}).terrain == water);
    d.Undo();
    d.Undo();
    CHECK(!d.Dirty() && d.Data().width == 8 && d.Data().At({0, 0}).object);
    ExpectError([&] { d.Save(root / "twinlane"); });
    CHECK(d.Path() == root / "paint");

    d.New(12, 12);
    const auto* output = db.FindById("altar_output_simple");
    const auto* slot = db.FindById("altar_rune_slot_generic");
    d.Paint({0, 0}, output, false);
    d.Paint({4, 0}, output, false);
    d.Paint({2, 1}, slot, false);  // Ties go to the earlier output in map order.
    d.Paint({0, 1}, slot, false);
    d.Paint({9, 11}, slot, false);
    CHECK(d.Inspect().altars == 2 && d.Inspect().working_altars == 1);
    CHECK(d.Inspect().warnings.size() == 3);
    d.Paint({4, 1}, slot, false);
    CHECK(d.Inspect().working_altars == 2 && d.Inspect().warnings.size() == 2);
    d.Commit();
    d.Save(root / "previous");
    d.Paint({1, 1}, stone, false);
    d.Save(d.Path());
    CHECK(!d.Dirty());
}

void Drops(const ObjectsDatabase& db, const fs::path& root) {
    SpriteMetadataLoader tall;
    CHECK(tall.LoadFromFile("assets/sprite_sheet_32x64.json", false));
    LootTableLibrary defaults;
    CHECK(defaults.LoadFromFile("assets/loot_tables.json"));
    Document doc(db);
    doc.New(32, 24);
    for (int i = 1; i <= 6; ++i) {
        const auto* vase = db.FindById("vase_" + std::to_string(i));
        CHECK(vase && vase->editor_group == "Vases" && vase->has_map_key);
        CHECK(vase->destructible_hp == 50 && vase->walkable && vase->stops_projectiles);
        CHECK(vase->sprite_sheet == SpriteSheetType::Tall32x64 && vase->death_animation == "vase_destroyed");
        CHECK(vase->on_destroy_drops.size() == ((i == 1 || i == 3) ? 2 : 4));
        CHECK(tall.HasAnimation(vase->idle_animation));
        const auto src = tall.GetFrame(vase->idle_animation, "default", 0);
        CHECK(src.x == ((i - 1) % 4) * 32 && src.y == (1 + (i - 1) / 4) * 64);
        CHECK(defaults.FindTableForSource(vase->id));
        doc.Paint({i, 1}, vase, false);
    }
    doc.Commit();
    Table custom;
    custom.draw_counts = {{0, 0}, {1, 1}};
    custom.outcomes = {{0, {{"sword_item", 1, 1}}}, {1, {{"mana_small", 2, 2}, {"health_small", 1, 1}}}};
    doc.SetLoot("vase_2", &custom);
    Table empty;
    empty.draw_counts = {{0, 1}};
    doc.SetLoot("vase_3", &empty);
    doc.Undo();
    CHECK(doc.Data().loot.size() == 1);
    doc.Redo();
    CHECK(doc.Data().loot.size() == 2);
    const auto path = root / "custom";
    doc.Save(path);
    doc.Open(path);
    CHECK(doc.Inspect().vases == 6);
    MapData map;
    CHECK(MapLoader{}.Load(path.string(), &db, map));
    CHECK(map.loot_overrides.size() == 2 && !map.loot_overrides.count("vase_1"));
    std::mt19937 rng(42);
    auto quota = defaults.BuildMatchQuotaPlan(4).guaranteed_counts;
    CHECK(quota.empty());
    const auto result = defaults.ResolveDrops("vase_2", {}, &quota, rng, map.loot_overrides);
    CHECK(result.size() == 2 && result.front().object_id == "mana_small" && result.front().count == 2);
    CHECK(result.back().object_id == "health_small");
    CHECK(defaults.ResolveDrops("vase_3", {}, &quota, rng, map.loot_overrides).empty());
    // Map overrides have no effect on a different variant.
    auto other_rng = rng;
    auto other_quota = quota;
    for (int i = 0; i < 50; ++i) {
        const auto plain = defaults.ResolveDrops("vase_4", {}, &quota, rng);
        const auto shared = defaults.ResolveDrops("vase_4", {}, &other_quota, other_rng, map.loot_overrides);
        CHECK(plain.size() == shared.size() && quota == other_quota);
        for (size_t j = 0; j < plain.size(); ++j) {
            CHECK(plain[j].object_id == shared[j].object_id && plain[j].count == shared[j].count);
        }
    }
    auto& variable = map.loot_overrides.at("vase_2");
    variable.outcomes = {{1, {{"sword_item", 1, 5}}}};
    for (int i = 0; i < 25; ++i) {
        quota["sword_item"] = 9;
        const auto drops = defaults.ResolveDrops("vase_2", {}, &quota, rng, map.loot_overrides);
        CHECK(drops.size() == 1 && quota["sword_item"] == 9 - drops[0].count);
    }
    CHECK(MapLoader{}.Load((root / "paint").string(), &db, map));
    CHECK(map.loot_overrides.empty());
    CHECK(MapLoader{}.Load(path.string(), &db, map));
    CHECK(MapLoader{}.Load("assets/maps/islands.png", &db, map));
    CHECK(map.loot_overrides.empty());
    // A hand-edited malformed table must fail without replacing an open map.
    const auto loot_file = MapCatalog::Layer(path, "loot.json");
    std::ofstream(loot_file) << R"({"schema_version":1,"overrides":{"vase_2":{
        "draw_counts":[{"count":1}],"outcomes":[{"items":[{"object_id":"sword_item","min":4,"max":2}]}]}}})";
    ExpectError([&] { doc.Open(path); });
    CHECK(doc.Data().loot.size() == 2 && !doc.Dirty());
    doc.SetLoot("vase_2", nullptr);
    doc.SetLoot("vase_3", nullptr);
    std::ofstream(path / "art.aseprite") << "sentinel";
    doc.Save(path);
    CHECK(!fs::exists(MapCatalog::Layer(path, "loot.json")) && fs::file_size(path / "art.aseprite") == 8);
    CHECK(!doc.Dirty());
    custom.outcomes[0].items.front().object_id = "unknown";
    ExpectError([&] { doc.SetLoot("vase_1", &custom); });
    CHECK(!doc.Dirty());
    // Simulate an error in the last replacement after both PNGs have been replaced.
    fs::create_directory(MapCatalog::Layer(path, "loot.json"));
    doc.Paint({1, 1}, db.FindById("vase_4"), false);
    ExpectError([&] { doc.Save(path); });
    CHECK(doc.Dirty());
    fs::remove(MapCatalog::Layer(path, "loot.json"));
    doc.Open(path);
    CHECK(doc.Data().At({1, 1}).object->id == "vase_1");
    CHECK(!fs::exists(root / ".editing-custom"));
}
}  // namespace

int main() {
    try {
        TestFolder temp;
        ObjectsDatabase db;
        CHECK(db.LoadFromFile("assets/objects.json"));
        CatalogAndImport(db, temp.path);
        SpawnLayers(db, temp.path);
        Painting(db, temp.path);
        Drops(db, temp.path);
        std::cout << "Editor, catalog, terrain, map I/O and loot tests passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
