#pragma once

#include <map>
#include <set>
#include <string>

#include <raylib.h>
#include <raygui.h>

#include "assets/modular_character_asset.h"
#include "assets/sprite_metadata.h"
#include "document.h"
#include "render/map_water.h"
#include "render/static_shadows.h"
#include "render/tall_grass.h"

namespace editor {
namespace fs = std::filesystem;

constexpr Color background{17, 22, 32, 255}, panel{28, 36, 49, 255}, raised{40, 51, 67, 255},
    border{56, 70, 88, 255}, hover{61, 77, 97, 255}, accent{91, 222, 194, 255}, selected{29, 70, 73, 255},
    ink{234, 240, 244, 255}, muted{160, 177, 196, 255}, gold{248, 195, 106, 255}, danger{255, 139, 125, 255};
constexpr int left = 276, right = 228, top = 60, bottom = 32, toolbar = 48;

Rectangle Box(int x, int y, int w, int h);
void Label(int x, int y, const std::string& text, Color color = ink, int max_width = 0);
void Center(Rectangle box, const std::string& text, Color color = ink);
void Frame(Rectangle box, Color fill, Color outline = BLANK);
bool Modifier();
bool Shift();
bool Over(Rectangle box);

enum class Dialog { None, New, Open, Resize, SaveAs, Discard, Loot, Help, Quit };
enum class Tool { Brush, Erase, Fill, Rectangle, Pick, Hand };

class Window {
  public:
    ~Window();
    void Load(const fs::path& assets, const std::string& initial);
    bool FrameUpdate(bool request_exit);

  private:
    // The catalog owns the prototypes referenced by the document and palette.
    ObjectsDatabase objects_;
    std::optional<Document> doc_;
    LootTableLibrary defaults_;
    std::vector<Asset> items_;
    std::map<std::string, std::vector<Asset>> groups_;
    std::set<std::string> collapsed_;
    fs::path root_;
    SpriteMetadataLoader base_, tall_, large_;
    ModularCharacterAsset tree_;
    StaticShadows static_shadows_;
    water::MapWater water_;
    WaterFloorGrid depth_;
    TallGrassGrid grass_;
    TallGrassRenderer tall_grass_;
    size_t terrain_version_ = 0;
    Vector2 tree_anchor_{};
    std::map<Asset, Rectangle> thumbnails_;

    Asset brush_ = nullptr;
    Tool tool_ = Tool::Brush;
    int radius_ = 0;
    bool mirror_x_ = false, mirror_y_ = false, grid_ = false, show_objects_ = true;
    bool depth_grid_ = true;
    bool& ActiveGrid() { return brush_->IsDeepWater() ? depth_grid_ : grid_; }
    Rectangle canvas_{};
    Camera2D camera_{};
    RenderTexture2D scene_{};
    Texture2D overview_{};
    size_t scene_version_ = 0, overview_version_ = 0;
    Camera2D rendered_camera_{};
    double refresh_at_ = 0;
    bool rendered_objects_ = true;
    int mouse_cursor_ = MOUSE_CURSOR_DEFAULT, last_cursor_ = MOUSE_CURSOR_DEFAULT;
    bool fit_ = true, panning_ = false, drawing_ = false, erasing_ = false;
    GridCoord start_{}, previous_{}, cursor_{};
    bool inside_ = false, map_drag_ = false;
    float palette_scroll_ = 0, scroll_grab_ = 0;
    bool scrolling_ = false;
    std::string search_;

    Dialog dialog_ = Dialog::None, pending_ = Dialog::None;
    std::vector<fs::path> maps_;
    int list_scroll_ = 0;
    std::string name_, width_, height_, error_, tooltip_, notice_;
    double notice_until_ = 0;
    bool enabled_ = true, quit_ = false, click_ = false;
    std::string* focus_ = nullptr;
    bool replace_text_ = false;

    Table draft_;
    int outcome_ = 0, outcome_scroll_ = 0, item_scroll_ = 0, draw_scroll_ = 0;

    void Message(const std::string& text);
    bool Hit(Rectangle box, const std::string& tip = {});
    bool Button(Rectangle box, int icon, const std::string& text = {}, const std::string& tip = {},
                bool active = false, bool available = true);
    void Field(Rectangle box, std::string& value, size_t limit, const std::string& placeholder = {}, bool numeric = false);
    void Request(Dialog next);
    void Open(const fs::path& path);
    void Save();
    void Shortcuts();
    void Header();
    void Tools();
    void Palette();
    void Inspector();
    void Status();
    void Modal();
    void EditDrops();
    void LootDialog(int x, int y);
    void SetBrush(Asset asset);

    void Fit();
    void Zoom(float factor, Vector2 pivot);
    GridCoord CellAt(Vector2 screen) const;
    void HandleCanvas();
    void Stroke(GridCoord cell);
    void FinishStroke();
    void DrawBoard();
    void PrepareSceneryShadows(float time);
    void RenderScene(float time);
    void DrawOverview(Rectangle rect);
    void DrawTerrain(TerrainCorners corners, Rectangle dst, float time, bool draw_water = true) const;
    const SpriteMetadataLoader& Sheet(SpriteSheetType type) const;
    void DrawTree(Rectangle dst, float time, Color tint = WHITE) const;
    void Preview(Asset asset, Rectangle box);
    void DrawObject(Asset asset, GridCoord p, Color tint, float time) const;
};
}  // namespace editor
