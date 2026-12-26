#include "window.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <stdexcept>

#include <nlohmann/json.hpp>
#include <raymath.h>

#include "assets/map_catalog.h"
#include "core/constants.h"

namespace editor {
namespace {
constexpr float tile = Constants::kRuneCellSize;
constexpr Color blue{103, 176, 255, 255}, red{255, 101, 109, 255};

Vector2 Middle(Rectangle r) {
    return {r.x + r.width / 2, r.y + r.height / 2};
}

Rectangle Contain(Rectangle area, float width, float height) {
    const float scale = std::min(area.width / width, area.height / height);
    const auto mid = Middle(area);
    return {std::round(mid.x - width * scale / 2), std::round(mid.y - height * scale / 2),
            std::round(width * scale), std::round(height * scale)};
}

Rectangle Inset(Rectangle src) {
    constexpr float inset = Constants::kAtlasSampleInsetPixels;
    return {src.x + inset, src.y + inset, src.width - 2 * inset, src.height - 2 * inset};
}

// Stroke interpolation, symmetry and previews all use the selected brush's grid.
struct BrushGrid {
    int step, width, height;
    BrushGrid(const Board& board, Asset brush)
        : step(brush->IsDeepWater() ? WaterFloorGrid::step : 1),
          width((board.width + step - 1) / step), height((board.height + step - 1) / step) {}
    GridCoord Block(GridCoord p) const { return {p.x / step, p.y / step}; }
    GridCoord Cell(GridCoord p) const { return {p.x * step, p.y * step}; }
};

template <typename Paint>
void Mirrored(const BrushGrid& grid, GridCoord p, bool horizontal, bool vertical, Paint paint) {
    const int x = grid.width - 1 - p.x, y = grid.height - 1 - p.y;
    paint(p);
    if (horizontal && p.x != x) paint(GridCoord{x, p.y});
    if (vertical && p.y != y) paint(GridCoord{p.x, y});
    if (horizontal && vertical && p.x != x && p.y != y) paint(GridCoord{x, y});
}

Rectangle Cells(GridCoord a, GridCoord b) {
    return {tile * std::min(a.x, b.x), tile * std::min(a.y, b.y),
            tile * (1 + std::abs(a.x - b.x)), tile * (1 + std::abs(a.y - b.y))};
}

}  // namespace

Window::~Window() {
    static_shadows_.Unload();
    water_.contacts.Unload();
    water_.Unload();
    if (scene_.id) UnloadRenderTexture(scene_);
    if (overview_.id) UnloadTexture(overview_);
}

void Window::Load(const fs::path& assets, const std::string& initial) {
    root_ = assets / "maps";
    const auto source = [&](const char* path) { return (assets / fs::path(path).lexically_relative("assets")).string(); };
    if (!objects_.LoadFromFile(source(Constants::kObjectsConfigPath)) ||
        !defaults_.LoadFromFile(source(Constants::kLootTablesPath)) ||
        !base_.LoadFromFile(source(Constants::kSpriteMetadataPath)) ||
        !tall_.LoadFromFile(source(Constants::kSpriteMetadataTallPath)) ||
        !large_.LoadFromFile(source(Constants::kSpriteMetadata128x128Path))) {
        throw std::runtime_error("Check the assets directory at " + assets.string());
    }
    tree_.LoadLayer("shadow", source(Constants::kModularTreeShadowMetadataPath));
    if (!tree_.LoadLayer("canopy_background", source(Constants::kModularTreeCanopyBackgroundMetadataPath)) ||
        !tree_.LoadLayer("trunk", source(Constants::kModularTreeTrunkMetadataPath)) ||
        !tree_.LoadLayer("canopy_foreground", source(Constants::kModularTreeCanopyForegroundMetadataPath))) {
        throw std::runtime_error("Missing modular tree layers");
    }
    if (!water_.floor.Load(source(Constants::kWaterFloorMetadataPath))) {
        throw std::runtime_error("Missing modular water floor. Run assets/build_modular.sh water");
    }
    water_.Load(source("assets/shaders/water"));
    water_.contacts.Load(source("assets/shaders/water"), objects_, base_, tall_);
    std::ifstream input(source(Constants::kModularTreeAssetMetadataPath));
    const auto anchor = nlohmann::json::parse(input).at("anchor");
    tree_anchor_ = {anchor.at("x").get<float>(), anchor.at("y").get<float>()};
    static_shadows_.Load(objects_, base_, tall_, large_, tree_, tree_anchor_);
    for (const auto& asset : objects_.All()) {
        if (asset.has_map_key) groups_[asset.editor_group].push_back(&asset);
        if (asset.type == ObjectType::Consumable) items_.push_back(&asset);
    }
    // Trim empty pixels only for thumbnails. A vase occupies the foot of a two-cell sprite.
    for (auto sheet : {&base_, &tall_, &large_}) {
        Image image = LoadImageFromTexture(sheet->GetTexture());
        for (const auto& asset : objects_.All()) {
            if (&Sheet(asset.sprite_sheet) != sheet ||
                (asset.type == ObjectType::Terrain && asset.tall_grass == GrassSpecies::None)) continue;
            const auto frame = sheet->GetFrame(asset.idle_animation, "default", 0);
            Image crop = ImageFromImage(image, frame);
            auto bounds = GetImageAlphaBorder(crop, 0.05f);
            UnloadImage(crop);
            if (bounds.width > 0 && bounds.height > 0) {
                bounds.x += frame.x;
                bounds.y += frame.y;
                thumbnails_[&asset] = bounds;
            }
        }
        UnloadImage(image);
    }
    doc_.emplace(objects_);
    brush_ = objects_.FindById("grass");
    maps_ = MapCatalog::List(root_);
    const auto desired = initial.empty() ? std::string("twinlane") : initial;
    auto it = std::find_if(maps_.begin(), maps_.end(), [&](const auto& path) {
        return path.filename() == desired || path.stem() == desired;
    });
    doc_->New(48, 32);
    if (it != maps_.end()) {
        try {
            Open(*it);
        } catch (const std::exception& e) {
            dialog_ = Dialog::Open;
            error_ = e.what();
        }
    } else if (!initial.empty()) {
        Message("Map not found. Open a map from the list");
    }
}

const SpriteMetadataLoader& Window::Sheet(SpriteSheetType type) const {
    if (type == SpriteSheetType::Tall32x64) return tall_;
    if (type == SpriteSheetType::Large128x128) return large_;
    return base_;
}

void Window::DrawTerrain(TerrainCorners corners, Rectangle dst, float time, bool draw_water) const {
    const bool stone = corners.UseStoneBase();
    const int mask = corners.TransitionMask();
    const auto draw = [&](const char* key, SpriteFrameLayer layer, Color tint = WHITE) {
        Rectangle src;
        if (base_.GetDualGridFrame(key, mask, time, layer, src)) {
            DrawTexturePro(base_.GetTexture(), Inset(src), dst, {}, 0, tint);
            return true;
        }
        return false;
    };
    if (stone) {
        draw("stone_tiles", SpriteFrameLayer::Background);
        draw("stone_tiles", SpriteFrameLayer::Foreground);
    } else {
        if (draw_water) draw("tile_grass", SpriteFrameLayer::Water);
        if (!draw("tile_grass", SpriteFrameLayer::Land)) draw("tile_grass", SpriteFrameLayer::Single);
        if (mask > 0 && mask < 15 && (draw_water || !water_.contacts.Ready()))
            draw("terrain_foam", SpriteFrameLayer::Single, {255, 255, 255, 100});
    }
}

void Window::DrawTree(Rectangle dst, float time, Color tint) const {
    for (auto layer : {"canopy_background", "trunk", "canopy_foreground"}) {
        const auto src = tree_.GetFrame(layer, "tree", time);
        DrawTexturePro(*tree_.GetLayerTexture(layer), Inset(src), dst, {}, 0, tint);
    }
}

void Window::Preview(Asset asset, Rectangle box) {
    if (!asset) return;
    if (asset->IsDeepWater()) {
        water_.floor.Preview(Contain(box, tile, tile));
    } else if (OnTerrainLayer(asset) && asset->tall_grass == GrassSpecies::None) {
        const auto terrain = asset->terrain_tile;
        DrawTerrain({terrain == TileType::Grass ? 15 : 0, terrain == TileType::StoneTiles ? 15 : 0,
                     terrain == TileType::Water}, Contain(box, tile, tile), 0);
    } else if (asset->id == "tree_1") {
        DrawTree(Contain(box, 128, 128), 0);
    } else {
        if (asset->terrain_is_spawn_point) asset = objects_.FindById("castle");
        const auto it = thumbnails_.find(asset);
        if (it == thumbnails_.end()) return;
        const auto src = it->second;
        DrawTexturePro(Sheet(asset->sprite_sheet).GetTexture(), Inset(src), Contain(box, src.width, src.height), {}, 0, WHITE);
    }
}

void Window::DrawObject(Asset asset, GridCoord p, Color tint, float time) const {
    const auto& sheet = Sheet(asset->sprite_sheet);
    const float w = sheet.GetCellWidth(), h = sheet.GetCellHeight();
    Rectangle dst{p.x * tile + asset->sprite_offset_x, (p.y + 1) * tile - h + asset->sprite_offset_y, w, h};
    if (asset->id == "tree_1") {
        dst.x = p.x * tile - tree_anchor_.x;
        dst.y = p.y * tile - tree_anchor_.y;
        DrawTree(dst, time, tint);
        return;
    }
    if (asset->sprite_anchor == MapObjectSpriteAnchor::CellCenter) {
        dst.x += (tile - w) / 2;
        dst.y += (h - tile) / 2;
    }
    const auto src = sheet.GetFrame(asset->idle_animation, "default", time);
    if (asset->water_contact == WaterContact::Upright)
        water::DrawSwayingPlant(sheet.GetTexture(), Inset(src), dst, tint, time);
    else
        DrawTexturePro(sheet.GetTexture(), Inset(src), dst, {}, 0, tint);
}

void Window::Fit() {
    const auto& board = doc_->Data();
    camera_.offset = Middle(canvas_);
    camera_.target = {board.width * tile / 2, board.height * tile / 2};
    camera_.zoom = std::min((canvas_.width - 36) / (tile * board.width), (canvas_.height - 36) / (tile * board.height));
    fit_ = true;
}

void Window::Zoom(float factor, Vector2 pivot) {
    const Vector2 world = GetScreenToWorld2D(pivot, camera_);
    camera_.zoom = std::clamp(camera_.zoom * factor, 0.04f, 4.f);
    camera_.target = Vector2Add(camera_.target, Vector2Subtract(world, GetScreenToWorld2D(pivot, camera_)));
    fit_ = false;
}

GridCoord Window::CellAt(Vector2 screen) const {
    const auto world = GetScreenToWorld2D(screen, camera_);
    return {int(std::floor(world.x / tile)), int(std::floor(world.y / tile))};
}

void Window::Stroke(GridCoord cell) {
    const BrushGrid grid(doc_->Data(), brush_);
    const int radius = tool_ == Tool::Rectangle ? 0 : radius_;
    for (int y = -radius; y <= radius; ++y) {
        for (int x = -radius; x <= radius; ++x) {
            Mirrored(grid, {cell.x + x, cell.y + y}, mirror_x_, mirror_y_,
                     [&](GridCoord p) { doc_->Paint(grid.Cell(p), brush_, erasing_); });
        }
    }
}

void Window::FinishStroke() {
    if (drawing_ && tool_ == Tool::Rectangle) {
        for (int y = std::min(start_.y, previous_.y); y <= std::max(start_.y, previous_.y); ++y) {
            for (int x = std::min(start_.x, previous_.x); x <= std::max(start_.x, previous_.x); ++x) Stroke({x, y});
        }
    }
    drawing_ = false;
    doc_->Commit();
}

void Window::HandleCanvas() {
    const Vector2 mouse = GetMousePosition();
    const bool over = Over(canvas_);
    if (!IsMouseButtonDown(MOUSE_BUTTON_MIDDLE) && !IsMouseButtonDown(MOUSE_BUTTON_LEFT)) panning_ = false;
    if (over && !drawing_) {
        if (IsMouseButtonPressed(MOUSE_BUTTON_MIDDLE) ||
            (click_ && (IsKeyDown(KEY_SPACE) || tool_ == Tool::Hand))) panning_ = true;
        const float wheel = GetMouseWheelMove();
        if (wheel) Zoom(std::pow(1.2f, wheel), mouse);
    }
    if (panning_) {
        camera_.target = Vector2Subtract(camera_.target, Vector2Scale(GetMouseDelta(), 1 / camera_.zoom));
        fit_ = false;
    }
    const auto& board = doc_->Data();
    const BrushGrid grid(board, brush_);
    cursor_ = CellAt(mouse);
    inside_ = over && board.Inside(cursor_);
    if (panning_ || (!drawing_ && over && (IsKeyDown(KEY_SPACE) || tool_ == Tool::Hand))) {
        mouse_cursor_ = MOUSE_CURSOR_RESIZE_ALL;
        return;
    }
    if (inside_) mouse_cursor_ = MOUSE_CURSOR_CROSSHAIR;
    const bool right_press = IsMouseButtonPressed(MOUSE_BUTTON_RIGHT);
    if (inside_ && !drawing_ && (click_ || right_press)) {
        focus_ = nullptr;
        if (click_ && (tool_ == Tool::Pick || IsKeyDown(KEY_LEFT_ALT))) {
            const auto object = doc_->LayerAt(cursor_, false);
            SetBrush(!Shift() && show_objects_ && object ? object : doc_->LayerAt(cursor_, true));
            tool_ = Tool::Brush;
            return;
        }
        if (!OnTerrainLayer(brush_)) show_objects_ = true;
        if (click_ && tool_ == Tool::Fill) {
            Mirrored(grid, grid.Block(cursor_), mirror_x_, mirror_y_, [&](GridCoord p) { doc_->Fill(grid.Cell(p), brush_); });
            doc_->Commit();
            return;
        }
        erasing_ = right_press || tool_ == Tool::Erase;
        drawing_ = true;
        start_ = previous_ = grid.Block(cursor_);
    }
    if (!drawing_) return;
    if (over) {
        const auto current = grid.Block({std::clamp(cursor_.x, 0, board.width - 1), std::clamp(cursor_.y, 0, board.height - 1)});
        if (tool_ != Tool::Rectangle) {
            // Interpolate across skipped cells, including when zoomed far out.
            const int dx = current.x - previous_.x, dy = current.y - previous_.y;
            const int steps = std::max({1, std::abs(dx), std::abs(dy)});
            for (int i = 1; i <= steps; ++i) {
                Stroke({previous_.x + int(std::round(float(i * dx) / steps)),
                        previous_.y + int(std::round(float(i * dy) / steps))});
            }
        }
        previous_ = current;
    }
    if (!IsMouseButtonDown(MOUSE_BUTTON_LEFT) && !IsMouseButtonDown(MOUSE_BUTTON_RIGHT)) FinishStroke();
}

void Window::PrepareSceneryShadows(float time) {
    water_.shadows.clear();
    if (!show_objects_) return;
    const auto& board = doc_->Data();
    const auto first = CellAt({canvas_.x, canvas_.y});
    const auto last = CellAt({canvas_.x + canvas_.width, canvas_.y + canvas_.height});
    const int x0 = std::max(-1, first.x - 3), x1 = std::min(board.width - 1, last.x + 3);
    const int y0 = std::max(-1, first.y - 3), y1 = std::min(board.height - 1, last.y + 4);
    const auto shadow = [&](Asset asset, GridCoord p) {
        Rectangle src{}, dst{};
        Texture2D texture{};
        if (static_shadows_.Get(*asset, p, src, dst)) {
            texture = static_shadows_.Texture();
        } else {
            if (asset->id != "tree_1" || !tree_.HasTag("shadow", "tree")) return;
            texture = *tree_.GetLayerTexture("shadow");
            src = tree_.GetFrame("shadow", "tree", time);
            dst = {p.x*tile-tree_anchor_.x, p.y*tile-tree_anchor_.y, src.width, src.height};
        }
        water_.shadows.push_back(water_.contacts.PrepareShadow(texture, src, dst, *asset, [&](int col,int row) {
            return board.Corners(std::clamp(col,-1,board.width-1), std::clamp(row,-1,board.height-1));
        }));
    };
    for (int y = std::max(0,y0); y <= y1; ++y) {
        for (int x = std::max(0,x0); x <= x1; ++x) {
            if (const auto asset = board.At({x,y}).object) shadow(asset, {x,y});
        }
    }
    const auto& spawns = doc_->Inspect().spawns;
    if (static_shadows_.Enabled()) {
        if (auto castle = objects_.FindById("castle"))
            for (size_t i = 0; i < std::min<size_t>(2, spawns.size()); ++i) shadow(castle, spawns[i]);
    }
}

void Window::RenderScene(float time) {
    const auto& board = doc_->Data();
    const Vector2 a = GetWorldToScreen2D({}, camera_);
    const Vector2 b = GetWorldToScreen2D({board.width * tile, board.height * tile}, camera_);
    const auto first = CellAt({canvas_.x, canvas_.y});
    const auto last = CellAt({canvas_.x + canvas_.width, canvas_.y + canvas_.height});
    const int x0 = std::max(-1, first.x - 3), x1 = std::min(board.width - 1, last.x + 3);
    const int y0 = std::max(-1, first.y - 3), y1 = std::min(board.height - 1, last.y + 4);
    DrawRectangleRec(canvas_, background);
    BeginScissorMode(int(canvas_.x), int(canvas_.y), int(canvas_.width), int(canvas_.height));
    for (int y = int(canvas_.y) + 10; y < canvas_.y + canvas_.height; y += 20) {
        for (int x = int(canvas_.x) + 10; x < canvas_.x + canvas_.width; x += 20) DrawPixel(x, y, border);
    }
    const Rectangle extent{a.x, a.y, b.x - a.x, b.y - a.y};
    DrawRectangleRec({a.x + 6, a.y + 9, extent.width, extent.height}, Fade(BLACK, .35f));
    EndScissorMode();
    const auto clip = GetCollisionRec(extent, canvas_);
    if (clip.width < 1 || clip.height < 1) return;
    BeginScissorMode(int(std::round(clip.x)), int(std::round(clip.y)), int(std::round(clip.width)), int(std::round(clip.height)));
    BeginMode2D(camera_);
    const bool floor = water_.floor.Active(depth_);
    if (water_.Ready()) water_.Draw({0, 0, board.width * tile, board.height * tile});
    else if (floor) water_.floor.Draw(depth_, Cells({x0, y0}, {x1, y1}));
    const bool contacts = (water_.Ready() || floor) && water_.contacts.Ready();
    const float sample = water_.settings.SampleTime(time);
    if (contacts && show_objects_) {
        water_.contacts.Begin(sample);
        for (int y = y0; y <= y1; ++y) {
            for (int x = x0; x <= x1; ++x) {
                if (x < 0 || y < 0) continue;
                const auto& cell = board.At({x,y});
                if (cell.object && cell.object->water_contact != WaterContact::None &&
                    cell.terrain->terrain_tile == TileType::Water)
                    water_.contacts.Plant(*cell.object, {x,y}, time);
            }
        }
        water_.contacts.End();
    }
    for (int y = y0; y <= y1; ++y) {
        for (int x = x0; x <= x1; ++x) {
            DrawTerrain(board.Corners(x, y), {(x + .5f) * tile, (y + .5f) * tile, tile, tile}, time,
                        !water_.Ready() && !floor);
        }
    }
    if (contacts) {
        water_.contacts.Begin(sample, water::Contacts::Pass::Shore);
        for (int y = y0; y <= y1; ++y) {
            for (int x = x0; x <= x1; ++x) {
                const auto corners = board.Corners(x, y);
                if (corners.has_water)
                    water_.contacts.Shore(corners.TransitionMask(), {(x+.5f)*tile,(y+.5f)*tile,tile,tile});
            }
        }
        water_.contacts.End();
    }
    if (show_objects_) {
        const Color tint{255,255,255,Constants::kGlobalShadowAlpha};
        for (const auto& shadow : water_.shadows) water_.contacts.DrawShadow(shadow, sample, tint);
    }
    if (!grass_.cells.empty()) {
        tall_grass_.Prepare(grass_, base_, {x0,y0}, {x1,y1}, time,
                            [&](GridCoord cell) { return board.At(cell).terrain->terrain_tile; });
        for (const auto& clump : tall_grass_.Clumps()) tall_grass_.Draw(clump);
    }
    if (show_objects_) {
        for (bool flat : {true, false}) {
            for (int y = std::max(0, y0); y <= y1; ++y) {
                for (int x = std::max(0, x0); x <= x1; ++x) {
                    const auto asset = board.At({x, y}).object;
                    if (asset && !asset->terrain_is_spawn_point && asset->flat_render == flat) {
                        DrawObject(asset, {x, y}, WHITE, time);
                    }
                }
            }
        }
    }
    const auto& spawns = doc_->Inspect().spawns;
    if (show_objects_) {
        for (size_t i = 0; i < spawns.size(); ++i) {
            const auto p = spawns[i];
            const Color tint = i == 0 ? blue : i == 1 ? red : gold;
            if (i < 2) DrawObject(objects_.FindById("castle"), p, WHITE, time);
            const float size = std::clamp(tile * camera_.zoom * .6f, 9.f, 18.f) / camera_.zoom;
            const float cx = (p.x + .5f) * tile, cy = (p.y + .5f) * tile;
            DrawRectangleRec({cx - size / 2, cy - size / 2, size, size}, background);
            DrawRectangleRec({cx - size / 3, cy - size / 3, size * 2 / 3, size * 2 / 3}, tint);
        }
    }
    EndMode2D();
    EndScissorMode();
}

void Window::DrawBoard() {
    // Animate the scene independently of the pointer and UI. Editing and navigation
    // invalidate the view immediately, including while a brush stroke is in progress.
    const int w = GetScreenWidth(), h = GetScreenHeight();
    if (scene_.texture.width != w || scene_.texture.height != h) {
        if (scene_.id) UnloadRenderTexture(scene_);
        scene_ = LoadRenderTexture(w, h);
        refresh_at_ = 0;
    }
    const double now = GetTime();
    if (terrain_version_ != doc_->Generation()) {
        depth_ = doc_->Data().WaterFloor();
        grass_ = doc_->Data().TallGrass();
        terrain_version_ = doc_->Generation();
    }
    const bool refresh = !scene_.id || now >= refresh_at_ || scene_version_ != doc_->Generation() ||
                         !Vector2Equals(camera_.target, rendered_camera_.target) || rendered_camera_.zoom != camera_.zoom ||
                         show_objects_ != rendered_objects_;
    if (refresh) {
        auto view = camera_;
        view.offset = Vector2Subtract(view.offset, {canvas_.x, canvas_.y});
        if (scene_version_ != doc_->Generation() || show_objects_ != rendered_objects_) water_.Invalidate();
        PrepareSceneryShadows(float(now));
        water_.Prepare(view, int(canvas_.width), int(canvas_.height), float(now), depth_);
    }
    if (scene_.id && refresh) {
        BeginTextureMode(scene_);
        ClearBackground(background);
        RenderScene(float(now));
        EndTextureMode();
        scene_version_ = doc_->Generation();
        rendered_camera_ = camera_;
        rendered_objects_ = show_objects_;
        refresh_at_ = now + 1.0 / 12;
    }
    if (scene_.id) DrawTextureRec(scene_.texture, {0, 0, float(w), -float(h)}, {}, WHITE);
    else RenderScene(float(now));
    const auto& board = doc_->Data();
    const auto a = GetWorldToScreen2D({}, camera_);
    const Rectangle extent{a.x, a.y, board.width * tile * camera_.zoom, board.height * tile * camera_.zoom};
    const auto clip = GetCollisionRec(extent, canvas_);
    if (clip.width < 1 || clip.height < 1) return;
    BeginScissorMode(int(std::round(clip.x)), int(std::round(clip.y)), int(std::round(clip.width)), int(std::round(clip.height)));
    BeginMode2D(camera_);
    const BrushGrid grid(board, brush_);
    if (ActiveGrid() && camera_.zoom * tile * grid.step >= 5) {
        for (int x = 0; x <= board.width; x += grid.step) {
            DrawLineV({x * tile, 0}, {x * tile, board.height * tile}, Fade(BLACK, .28f));
        }
        for (int y = 0; y <= board.height; y += grid.step) {
            DrawLineV({0, y * tile}, {board.width * tile, y * tile}, Fade(BLACK, .28f));
        }
    }
    if (show_objects_ && (brush_->id == "altar_output_simple" || brush_->id == "altar_rune_slot_generic")) {
        const float thickness = 1.5f / camera_.zoom;
        for (const auto& link : doc_->Inspect().altar_links) {
            const auto slot = Cells(link.slot, link.slot);
            if (link.output.x >= 0) {
                DrawLineEx(Middle(slot), Middle(Cells(link.output, link.output)), thickness, accent);
            } else {
                DrawRectangleLinesEx(slot, thickness, danger);
            }
        }
    }
    const float axis_x = grid.width * grid.step * tile / 2, axis_y = grid.height * grid.step * tile / 2;
    if (mirror_x_) DrawLineV({axis_x, 0}, {axis_x, board.height * tile}, gold);
    if (mirror_y_) DrawLineV({0, axis_y}, {board.width * tile, axis_y}, gold);
    if (enabled_ && !panning_ && !IsKeyDown(KEY_SPACE) && tool_ != Tool::Hand && (inside_ || drawing_)) {
        const bool rectangle = drawing_ && tool_ == Tool::Rectangle;
        const int radius = tool_ == Tool::Brush || tool_ == Tool::Erase ? radius_ : 0;
        const Color color = (drawing_ ? erasing_ : tool_ == Tool::Erase) ? danger : WHITE;
        const GridCoord tip = drawing_ ? previous_ : grid.Block(cursor_);
        Mirrored(grid, tip, mirror_x_, mirror_y_, [&](GridCoord p) {
            GridCoord origin = start_;
            if (p.x != tip.x) origin.x = grid.width - 1 - start_.x;
            if (p.y != tip.y) origin.y = grid.height - 1 - start_.y;
            auto dst = rectangle ? Cells(origin, p) : Cells({p.x - radius, p.y - radius}, {p.x + radius, p.y + radius});
            if (!drawing_ && tool_ == Tool::Brush && radius == 0 && brush_->id == "water" &&
                board.Inside(p) && board.At(p).terrain->IsDeepWater()) {
                constexpr int step = WaterFloorGrid::step;
                const int x = p.x / step * step, y = p.y / step * step;
                dst = Cells({x, y}, {x + step - 1, y + step - 1});
            }
            dst = GetCollisionRec({dst.x * grid.step, dst.y * grid.step, dst.width * grid.step, dst.height * grid.step},
                                  {0, 0, board.width * tile, board.height * tile});
            if (tool_ == Tool::Brush && !drawing_ && radius == 0 && !OnTerrainLayer(brush_) && show_objects_) {
                const auto asset = brush_->terrain_is_spawn_point ? objects_.FindById("castle") : brush_;
                DrawObject(asset, p, Fade(WHITE, .68f), float(now));
            }
            DrawRectangleRec(dst, Fade(color, .2f));
            DrawRectangleLinesEx(dst, 1.5f / camera_.zoom, color);
        });
    }
    EndMode2D();
    EndScissorMode();
}

void Window::DrawOverview(Rectangle rect) {
    const auto& board = doc_->Data();
    const auto area = Contain(rect, board.width, board.height);
    const float sx = area.width / board.width, sy = area.height / board.height;
    Frame(rect, background, border);
    if (!IsMouseButtonDown(MOUSE_BUTTON_LEFT)) map_drag_ = false;
    if (Hit(area, "Click or drag to move the viewport")) map_drag_ = true;
    if (map_drag_ && enabled_) {
        camera_.target = {std::clamp((GetMouseX() - area.x) / sx, 0.f, float(board.width)) * tile,
                          std::clamp((GetMouseY() - area.y) / sy, 0.f, float(board.height)) * tile};
        fit_ = false;
    }
    BeginScissorMode(int(area.x), int(area.y), int(area.width), int(area.height));
    if (overview_version_ != doc_->Generation() || !overview_.id) {
        std::vector<Color> colors;
        colors.reserve(board.cells.size());
        for (const auto& cell : board.cells) {
            colors.push_back(cell.terrain->IsDeepWater() ? Color{17, 66, 98, 255} :
                             cell.terrain->tall_grass != GrassSpecies::None ? Color{80, 95, 37, 255} :
                             cell.terrain->terrain_tile == TileType::Water ? Color{47, 105, 139, 255} :
                             cell.terrain->terrain_tile == TileType::StoneTiles ? Color{155, 150, 131, 255} :
                             Color{142, 154, 77, 255});
        }
        if (overview_.width != board.width || overview_.height != board.height) {
            if (overview_.id) UnloadTexture(overview_);
            overview_ = LoadTextureFromImage({colors.data(), board.width, board.height, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8});
        } else {
            UpdateTexture(overview_, colors.data());
        }
        overview_version_ = doc_->Generation();
    }
    DrawTexturePro(overview_, {0, 0, float(board.width), float(board.height)}, area, {}, 0, WHITE);
    const auto& spawns = doc_->Inspect().spawns;
    for (size_t i = 0; i < spawns.size(); ++i) {
        const auto p = spawns[i];
        const Rectangle mark{area.x + (p.x + .5f) * sx - 3, area.y + (p.y + .5f) * sy - 3, 7, 7};
        Frame(mark, i == 0 ? blue : i == 1 ? red : gold, background);
    }
    const auto first = GetScreenToWorld2D({canvas_.x, canvas_.y}, camera_);
    const Rectangle view{area.x + first.x * sx / tile, area.y + first.y * sy / tile,
                         canvas_.width * sx / (tile * camera_.zoom), canvas_.height * sy / (tile * camera_.zoom)};
    DrawRectangleLinesEx(GetCollisionRec(view, area), 1, WHITE);
    EndScissorMode();
}

}  // namespace editor
