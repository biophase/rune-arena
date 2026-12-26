#include "document.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <stdexcept>

#include <nlohmann/json.hpp>

#include "assets/map_catalog.h"
#include "assets/sprite_metadata.h"
#include "core/constants.h"
#include "render/static_shadows.h"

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
    for (const auto& path : {"assets/maps/twinlane", "assets/maps/twinlane_grass", "assets/maps/islands.png", "tests/fixtures/default.png",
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
        CHECK(original.tall_grass.cells == after.tall_grass.cells);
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

void TallGrass(const ObjectsDatabase& db, const fs::path& root) {
    const auto* broad = db.FindById("tall_grass_broadleaf");
    const auto* fine = db.FindById("tall_grass_fineblade");
    SpriteMetadataLoader sheet;
    CHECK(sheet.LoadFromFile("assets/sprite_sheet.json", false));
    for (const auto* brush : {broad, fine}) {
        CHECK(brush && brush->editor_group == "Tall grass" && brush->terrain_tile == TileType::Grass);
        CHECK(brush->type == ObjectType::Terrain && brush->tall_grass != GrassSpecies::None);
        int frames = 0;
        float fps = 0;
        CHECK(sheet.GetAnimationStats(brush->idle_animation, "default", frames, fps) && frames == 6);
    }

    Document doc(db);
    doc.New(8, 8);
    doc.Paint({3, 3}, broad, false);
    doc.Paint({4, 3}, fine, false);
    doc.Commit();
    CHECK(doc.Data().Corners(3, 3).grass_mask == 15);
    CHECK(doc.Data().TallGrass().At(3, 3) == GrassSpecies::Broadleaf);
    CHECK(doc.Data().TallGrass().At(4, 3) == GrassSpecies::Fineblade);
    doc.Paint({3, 3}, db.FindById("grass"), false);
    doc.Commit();
    CHECK(doc.Data().TallGrass().At(3, 3) == GrassSpecies::None);
    doc.Undo();
    CHECK(doc.Data().TallGrass().At(3, 3) == GrassSpecies::Broadleaf);
    doc.Redo();
    CHECK(doc.Data().TallGrass().At(3, 3) == GrassSpecies::None);
    doc.Fill({0, 0}, broad);
    const auto path = root / "meadow";
    doc.Save(path);
    MapData map;
    CHECK(MapLoader{}.Load(path.string(), &db, map));
    CHECK(map.tall_grass.cells == doc.Data().TallGrass().cells);
    CHECK(map.tall_grass.At(0, 0) == GrassSpecies::Broadleaf);
    CHECK(map.tall_grass.At(4, 3) == GrassSpecies::Fineblade);
    CHECK(map.GetTile({3, 3}) == TileType::Grass && map.object_seeds.empty());
    CHECK(MapLoader{}.Load("assets/maps/twinlane", &db, map) && map.tall_grass.cells.empty());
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

void SpellAndEquipmentExports() {
    // These tags play straight through. Keep the game and Aseprite in sync
    // without imposing that convention on the terrain and facing sequences.
    SpriteMetadataLoader sprites;
    CHECK(sprites.LoadFromFile(Constants::kSpriteMetadataPath, false));
    const auto sheet = nlohmann::json::parse(std::ifstream("assets/sprite_sheet_aseprite.json"));
    const auto& tags = sheet.at("meta").at("frameTags");
    const auto check = [&](const std::string& name) {
        const auto tag = std::find_if(tags.begin(), tags.end(), [&](const auto& t) { return t.at("name") == name; });
        if (tag == tags.end()) throw std::runtime_error("Missing Aseprite tag " + name);
        const int first = tag->at("from");
        int count;
        float fps;
        if (!sprites.GetAnimationStats(name, "default", count, fps) || tag->at("to") != first + count - 1 ||
            tag->at("direction") != "forward") {
            throw std::runtime_error("Animation range differs from Aseprite for " + name);
        }
        for (int i = 0; i < count; ++i) {
            const auto key = "sprite_sheet " + std::to_string(first + i) + ".aseprite";
            const auto& frame = sheet.at("frames").at(key);
            const auto& rect = frame.at("frame");
            const auto src = sprites.GetFrameByIndex(name, "default", i);
            if (rect.at("x") != src.x || rect.at("y") != src.y || rect.at("w") != src.width ||
                rect.at("h") != src.height || (count > 1 && std::abs(frame.at("duration").get<float>() * fps - 1000) > .01f)) {
                throw std::runtime_error("Sprite position or duration differs for " + name + " at " + key);
            }
        }
    };
    for (const std::string rune : {"fire", "water", "earth", "arcane", "catalyst"}) {
        for (const auto* part : {"object", "border", "sparkles"}) check(rune + "_rune_" + part);
    }
    for (const auto* tag : {"staff_item", "staff_item_drop", "earth_emitter", "earth_emitter_death",
                            "arcane_spark", "arcane_shard", "arcane_puff", "tide_hook_item", "tide_hook_item_drop",
                            "tide_hook_flight", "weapon_mastery", "weapon_mastery_frame", "weapon_mastery_charging",
                            "weapon_mastery_shine", "heavy_strike_soil", "heavy_strike_grass", "heavy_strike_stone"}) {
        check(tag);
    }
}

void WaterFloorExports() {
    const fs::path base = Constants::kWaterFloorMetadataPath;
    for (const std::string layer : {"base", "normal", "depth"}) {
        const auto stem = base.stem().string();
        const auto path = base.parent_path() / (stem.substr(0, stem.rfind('-') + 1) + layer + ".json");
        const auto sheet = nlohmann::json::parse(std::ifstream(path));
        const auto& meta = sheet.at("meta");
        const auto& tag = meta.at("frameTags").at(0);
        CHECK(tag.at("name") == "water_floor" && tag.at("from") == 0 && tag.at("to") == 15);
        const auto png = path.parent_path() / meta.at("image").get<std::string>();
        Image image = LoadImage(png.string().c_str());
        constexpr int size = WaterFloorGrid::pixels;
        CHECK(image.width == 4 * size && image.height == 4 * size);
        UnloadImage(image);
        // A packed export can silently merge the two flat normal tiles.
        for (int i = 0; i < 16; ++i) {
            const auto& r = sheet.at("frames").at(i).at("frame");
            CHECK(r.at("x") == i % 4 * size && r.at("y") == i / 4 * size);
            CHECK(r.at("w") == size && r.at("h") == size);
        }
    }
}

void DeepWater(const ObjectsDatabase& db, const fs::path& root) {
    const auto deep = db.FindById("deep_water"), water = db.FindById("water"), grass = db.FindById("grass");
    CHECK(deep && OnTerrainLayer(deep) && deep->terrain_tile == TileType::Water);
    CHECK(WaterFloorGrid::pixels == 128 && WaterFloorGrid::step == 4);
    Document doc(db);
    const GridCoord corners[] = {{0, 0}, {4, 0}, {4, 4}, {0, 4}};
    for (int mask = 0; mask < 16; ++mask) {
        doc.New(8, 8);
        doc.Fill({0, 0}, water);
        for (int i = 0; i < 4; ++i) {
            if (!(mask & (1 << i))) doc.Paint(corners[i], deep, false);
        }
        CHECK(doc.Data().WaterFloor().Mask(0, 0) == mask);
        CHECK(doc.Data().Corners(3, 3).TransitionMask() == 0);
    }

    doc.New(11, 9);
    doc.Paint({6, 4}, db.FindById("lilly_pad"), false);
    doc.Commit();
    doc.Paint({7, 7}, deep, false);
    doc.Paint({10, 8}, deep, false);
    doc.Commit();
    for (int y = 0; y < 9; ++y) {
        for (int x = 0; x < 11; ++x) {
            const bool painted = (x >= 4 && x < 8 && y >= 4 && y < 8) || (x >= 8 && y >= 8);
            CHECK(doc.LayerAt({x, y}, true) == (painted ? deep : grass));
        }
    }
    doc.Undo();
    CHECK(doc.Data().WaterFloor().deep.empty());
    doc.Redo();
    const auto path = root / "depth";
    doc.Save(path);
    doc.Open(path);
    CHECK(doc.Data().WaterFloor().Mask(2, 2) == 0);
    CHECK(doc.Data().WaterFloor().Mask(1, 1) == 10);
    CHECK(doc.LayerAt({6, 4}, false) == db.FindById("lilly_pad"));
    MapData map;
    CHECK(MapLoader{}.Load(path.string(), &db, map));
    CHECK(map.water_floor.deep == doc.Data().WaterFloor().deep);
    CHECK(map.GetTile({6, 4}) == TileType::Water);
    CHECK(MapLoader{}.Load((root / "paint").string(), &db, map));
    CHECK(map.water_floor.deep.empty());
    doc.Paint({5, 6}, grass, false);
    doc.Commit();
    doc.Paint({6, 4}, water, false);
    doc.Commit();
    CHECK(doc.LayerAt({6, 4}, false) == db.FindById("lilly_pad"));
    CHECK(doc.LayerAt({5, 6}, true) == grass && doc.LayerAt({7, 7}, true) == water);
    CHECK(doc.LayerAt({10, 8}, true) == deep && doc.Data().WaterFloor().Mask(1, 1) == 11);
    doc.Undo();
    CHECK(doc.LayerAt({7, 7}, true) == deep);
    doc.Redo();
    doc.Paint({10, 8}, water, false);
    CHECK(doc.Data().WaterFloor().deep.empty());
    doc.Undo();
    doc.Undo();
    CHECK(doc.LayerAt({4, 4}, true) == deep);
    doc.Paint({4, 4}, deep, true);
    CHECK(doc.LayerAt({5, 6}, true) == grass && doc.LayerAt({7, 7}, true) == water);
    doc.Resize(8, 9);
    CHECK(doc.Data().WaterFloor().deep.empty());
    doc.New(32, 8);
    doc.Paint({18, 0}, water, false);
    doc.Paint({18, 4}, water, false);
    doc.Fill({6, 3}, deep);
    CHECK(doc.LayerAt({15, 7}, true) == deep && doc.LayerAt({16, 0}, true) == grass);
    CHECK(doc.LayerAt({18, 0}, true) == water && doc.LayerAt({31, 0}, true) == grass);
    // Opening just the lower 4x4 block lets the fill go around the upper one.
    doc.Paint({18, 4}, grass, false);
    doc.Fill({16, 4}, deep);
    CHECK(doc.LayerAt({18, 0}, true) == water && doc.LayerAt({31, 0}, true) == deep);
    doc.Fill({0, 0}, water);
    CHECK(doc.Data().WaterFloor().deep.empty() && doc.LayerAt({16, 0}, true) == grass);

    // A solid 8x8 region saved with the previous brush becomes four editable blocks.
    doc.New(16, 8);
    doc.Save(root / "old_depth");
    const auto terrain = MapCatalog::Layer(doc.Path(), "terrain.png").string();
    auto image = LoadImage(terrain.c_str());
    CHECK(image.data);
    ImageDrawRectangle(&image, 0, 0, 8, 8, {deep->map_r, deep->map_g, deep->map_b, 255});
    CHECK(ExportImage(image, terrain.c_str()));
    UnloadImage(image);
    doc.Open(root / "old_depth");
    CHECK(doc.Data().WaterFloor().Mask(0, 0) == 0);
    CHECK(doc.Data().WaterFloor().Mask(1, 0) == 6);
    doc.Paint({4, 4}, deep, true);
    CHECK(doc.Data().WaterFloor().Mask(0, 0) == 4);
}

void SceneryShadows(const ObjectsDatabase& db) {
    for (auto id : {"tree_1", "column_1", "column_2", "column_3", "column_4",
                    "vase_1", "vase_2", "vase_3", "vase_4", "vase_5", "vase_6", "castle"}) {
        const auto* asset = db.FindById(id);
        CHECK(asset && StaticShadows::Eligible(*asset));
    }
    for (const auto& asset : db.All()) {
        if (asset.type == ObjectType::Unit || asset.type == ObjectType::Consumable ||
            asset.type == ObjectType::Terrain || asset.flat_render || !asset.casts_shadow ||
            asset.water_contact != WaterContact::None) {
            CHECK(!StaticShadows::Eligible(asset));
        }
    }
}

void ShoreFootprints() {
    Image image = LoadImage("assets/32x32_shore_modular/exports/32x32_shore-footprint.png");
    CHECK(image.data && image.width == 128 && image.height == 128);
    // Catch trimmed or reordered exports, including a missing transparent first frame.
    for (int mask = 0; mask < 16; ++mask) {
        const auto bank = [&](int x, int y) {
            return GetImageColor(image, (mask%4)*32+x, (mask/4)*32+y).a >= 128;
        };
        CHECK((bank(0,0) | (bank(31,0)<<1) | (bank(31,31)<<2) | (bank(0,31)<<3)) == mask);
    }
    UnloadImage(image);
}

void WaterPlants(const ObjectsDatabase& db, const fs::path& root) {
    SpriteMetadataLoader base, tall;
    CHECK(base.LoadFromFile("assets/sprite_sheet.json", false));
    CHECK(tall.LoadFromFile("assets/sprite_sheet_32x64.json", false));
    Document doc(db);
    doc.New(8, 8);
    doc.Fill({0, 0}, db.FindById("water"));
    doc.Paint({0, 0}, db.FindById("deep_water"), false);
    doc.Commit();
    std::vector<Asset> plants;
    for (const auto& plant : db.All()) {
        if (plant.water_contact == WaterContact::None) continue;
        CHECK(plant.editor_group == "Water plants" && plant.type == ObjectType::Decoration);
        CHECK(plant.has_map_key && db.FindByMapKey(plant.map_r, plant.map_g, plant.map_b) == &plant);
        CHECK(plant.terrain_tile == TileType::Water && plant.walkable && !plant.stops_projectiles);
        const auto& sheet = plant.sprite_sheet == SpriteSheetType::Tall32x64 ? tall : base;
        int frames = 0;
        float fps = 0;
        CHECK(sheet.GetAnimationStats(plant.idle_animation, "default", frames, fps));
        if (plant.id != "lilly_pad") {
            CHECK(frames == 1);
            const auto start = sheet.GetFrame(plant.idle_animation, "default", 0);
            const auto later = sheet.GetFrame(plant.idle_animation, "default", 1.8f);
            CHECK(start.x == later.x && start.y == later.y);
        }
        const int i = int(plants.size());
        doc.Paint({i%8,i/8}, &plant, false);
        plants.push_back(&plant);
    }
    CHECK(plants.size() == 26);
    doc.Commit();
    doc.Undo();
    CHECK(!doc.LayerAt({0,0}, false));
    doc.Redo();
    const auto path = root / "water_plants";
    doc.Save(path);
    doc.Open(path);
    MapData map;
    CHECK(MapLoader{}.Load(path.string(), &db, map));
    CHECK(map.object_seeds.size() == plants.size());
    for (int i = 0; i < int(plants.size()); ++i) {
        const GridCoord p{i%8,i/8};
        CHECK(doc.LayerAt(p, false) == plants[i] && map.object_seeds[i].prototype_id == plants[i]->id);
        CHECK(map.GetTile(p) == TileType::Water && doc.LayerAt(p, true)->IsDeepWater() == (p.x < 4));
    }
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
        CHECK(vase->on_destroy_drops.size() == (i == 1 ? 4 : i == 3 ? 2 : 6));
        CHECK(std::any_of(vase->on_destroy_drops.begin(), vase->on_destroy_drops.end(),
                          [](const auto& drop) { return drop.object_id == "tide_hook_item" && drop.chance > 0; }) == (i != 3));
        CHECK(std::any_of(vase->on_destroy_drops.begin(), vase->on_destroy_drops.end(),
                          [](const auto& drop) { return drop.object_id == "staff_item" && drop.chance > 0; }) == (i != 3));
        CHECK(tall.HasAnimation(vase->idle_animation));
        const auto src = tall.GetFrame(vase->idle_animation, "default", 0);
        CHECK(src.x == ((i - 1) % 4) * 32 && src.y == (1 + (i - 1) / 4) * 64);
        const auto* table = defaults.FindTableForSource(vase->id);
        CHECK(table);
        CHECK(std::any_of(table->outcomes.begin(), table->outcomes.end(), [](const auto& roll) {
            return roll.weight > 0 && roll.items.size() == 1 && roll.items.front().object_id == "tide_hook_item";
        }));
        CHECK(std::any_of(table->outcomes.begin(), table->outcomes.end(), [](const auto& roll) {
            return roll.weight > 0 && roll.items.size() == 1 && roll.items.front().object_id == "staff_item";
        }));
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
        TallGrass(db, temp.path);
        SpawnLayers(db, temp.path);
        Painting(db, temp.path);
        SpellAndEquipmentExports();
        WaterFloorExports();
        DeepWater(db, temp.path);
        ShoreFootprints();
        SceneryShadows(db);
        WaterPlants(db, temp.path);
        Drops(db, temp.path);
        std::cout << "Editor, catalog, terrain, map I/O and loot tests passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
