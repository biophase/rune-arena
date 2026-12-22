#include "window.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <stdexcept>

#include "assets/map_catalog.h"

namespace editor {
namespace {
int Width(const std::string& text) {
    return int(MeasureTextEx(GuiGetFont(), text.c_str(), 16, 0).x);
}

std::string Lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return std::tolower(c); });
    return s;
}

std::string DisplayName(const fs::path& path) {
    if (path.empty()) return "Untitled";
    return path.stem().string();
}

bool Enter() { return IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER); }
}  // namespace

Rectangle Box(int x, int y, int w, int h) { return {float(x), float(y), float(w), float(h)}; }

void Label(int x, int y, const std::string& text, Color color, int max_width) {
    auto line = text;
    if (max_width && Width(line) > max_width) {
        while (!line.empty() && Width(line) + 10 > max_width) line.pop_back();
        line += "...";
    }
    DrawTextEx(GuiGetFont(), line.c_str(), {float(x), float(y)}, 16, 0, color);
}

void Center(Rectangle box, const std::string& text, Color color) {
    Label(int(box.x + (box.width - Width(text)) / 2), int(box.y + (box.height - 16) / 2), text, color);
}

void Frame(Rectangle box, Color fill, Color outline) {
    DrawRectangleRec(box, fill);
    if (outline.a) DrawRectangleLinesEx(box, 1, outline);
}

bool Modifier() {
    return IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL) ||
           IsKeyDown(KEY_LEFT_SUPER) || IsKeyDown(KEY_RIGHT_SUPER);
}

bool Shift() { return IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT); }
bool Over(Rectangle box) { return CheckCollisionPointRec(GetMousePosition(), box); }

bool Window::Hit(Rectangle box, const std::string& tip) {
    if (!enabled_ || !Over(box)) return false;
    tooltip_ = tip;
    mouse_cursor_ = MOUSE_CURSOR_POINTING_HAND;
    if (!click_) return false;
    click_ = false;
    focus_ = nullptr;
    return true;
}

bool Window::Button(Rectangle box, int icon, const std::string& text, const std::string& tip, bool active, bool available) {
    const bool hot = enabled_ && available && Over(box);
    const Color color = !available ? Color{103, 119, 138, 255} : active ? accent : hot ? WHITE : ink;
    Frame(box, hot ? hover : active ? selected : available ? raised : panel, active ? accent : hot ? muted : border);
    const int icon_width = icon ? (text.empty() ? 16 : 22) : 0;
    const int x = int(box.x + (box.width - Width(text) - icon_width) / 2);
    const int y = int(box.y + (box.height - 16) / 2);
    if (icon) GuiDrawIcon(icon, x, y, 1, color);
    if (!text.empty()) Label(x + icon_width, y, text, color);
    return available && Hit(box, tip);
}

void Window::Field(Rectangle box, std::string& value, size_t limit, const std::string& placeholder, bool numeric) {
    if (Hit(box)) {
        focus_ = &value;
        replace_text_ = true;
    }
    const bool focused = enabled_ && focus_ == &value;
    if (enabled_ && Over(box)) mouse_cursor_ = MOUSE_CURSOR_IBEAM;
    if (focused) {
        if (Modifier() && IsKeyPressed(KEY_A)) replace_text_ = true;
        if (IsKeyPressed(KEY_BACKSPACE) || IsKeyPressedRepeat(KEY_BACKSPACE) || IsKeyPressed(KEY_DELETE)) {
            if (replace_text_) value.clear();
            else if (!value.empty()) value.pop_back();
            replace_text_ = false;
        }
        const auto append = [&](int c) {
            if (c < 32 || c > 126 || (numeric && (c < '0' || c > '9'))) return;
            if (replace_text_) value.clear();
            replace_text_ = false;
            if (value.size() < limit) value.push_back(char(c));
        };
        if (Modifier() && IsKeyPressed(KEY_V)) {
            if (const char* text = GetClipboardText()) while (*text) append(*text++);
        }
        for (int c = GetCharPressed(); c; c = GetCharPressed()) if (!Modifier()) append(c);
    }
    Frame(box, background, focused ? accent : border);
    std::string line = value;
    while (!line.empty() && Width(line) > box.width - 22) line.erase(line.begin());
    const int x = int(box.x) + 9, y = int(box.y + box.height / 2) - 8;
    if (focused && replace_text_) DrawRectangle(x - 1, y - 2, Width(line) + 2, 20, selected);
    Label(x, y, line.empty() ? placeholder : line, line.empty() ? muted : ink);
    if (focused && int(GetTime() * 2) % 2 == 0) DrawRectangle(x + Width(line) + 1, y, 1, 16, accent);
}

void Window::Message(const std::string& text) {
    notice_ = text;
    notice_until_ = GetTime() + 4;
}

void Window::SetBrush(Asset asset) {
    brush_ = asset;
    if (tool_ == Tool::Pick || tool_ == Tool::Hand || tool_ == Tool::Erase) tool_ = Tool::Brush;
    if (!OnTerrainLayer(asset)) show_objects_ = true;
}

void Window::Open(const fs::path& path) {
    doc_->Open(path);
    notice_.clear();
    notice_until_ = 0;
    fit_ = true;
    show_objects_ = true;
    dialog_ = Dialog::None;
    if (fs::is_regular_file(path)) Message("PNG imported. Save as a layered map to keep the original.");
}

void Window::Save() {
    FinishStroke();
    if (doc_->Path().empty() || !fs::is_directory(doc_->Path())) {
        Request(Dialog::SaveAs);
        return;
    }
    doc_->Save(doc_->Path());
    Message("Saved " + doc_->Path().filename().string());
}

void Window::Request(Dialog next) {
    FinishStroke();
    error_.clear();
    focus_ = nullptr;
    if ((next == Dialog::Open || next == Dialog::New || next == Dialog::Quit) &&
        doc_->Dirty() && dialog_ != Dialog::Discard) {
        pending_ = next;
        dialog_ = Dialog::Discard;
        return;
    }
    if (next == Dialog::Quit) {
        quit_ = true;
        return;
    }
    if (next == Dialog::Open) {
        maps_ = MapCatalog::List(root_);
        list_scroll_ = 0;
    } else if (next == Dialog::SaveAs) {
        name_ = doc_->Path().empty() ? "" : DisplayName(doc_->Path()) + "_edit";
        focus_ = &name_;
    } else if (next == Dialog::New || next == Dialog::Resize) {
        width_ = next == Dialog::New ? "48" : std::to_string(doc_->Data().width);
        height_ = next == Dialog::New ? "32" : std::to_string(doc_->Data().height);
        focus_ = &width_;
    }
    replace_text_ = true;
    dialog_ = next;
}

void Window::Shortcuts() {
    if (focus_ && (!Modifier() || IsKeyPressed(KEY_A) || IsKeyPressed(KEY_V))) {
        if (IsKeyPressed(KEY_ESCAPE) || Enter()) focus_ = nullptr;
        return;
    }
    if (drawing_) {
        if (IsKeyPressed(KEY_ESCAPE)) {
            drawing_ = false;
            doc_->Commit();
        }
        return;
    }
    if (Modifier()) {
        if (IsKeyPressed(KEY_Z)) Shift() ? doc_->Redo() : doc_->Undo();
        if (IsKeyPressed(KEY_Y)) doc_->Redo();
        if (IsKeyPressed(KEY_S)) Shift() ? Request(Dialog::SaveAs) : Save();
        if (IsKeyPressed(KEY_N)) Request(Dialog::New);
        if (IsKeyPressed(KEY_O)) Request(Dialog::Open);
        if (IsKeyPressed(KEY_F)) {
            focus_ = &search_;
            replace_text_ = true;
        }
        return;
    }
    if (IsKeyPressed(KEY_B)) tool_ = Tool::Brush;
    if (IsKeyPressed(KEY_E)) tool_ = Tool::Erase;
    if (IsKeyPressed(KEY_F)) tool_ = Tool::Fill;
    if (IsKeyPressed(KEY_R)) tool_ = Tool::Rectangle;
    if (IsKeyPressed(KEY_I)) tool_ = Tool::Pick;
    if (IsKeyPressed(KEY_H)) tool_ = Tool::Hand;
    if (IsKeyPressed(KEY_G)) ActiveGrid() = !ActiveGrid();
    if (IsKeyPressed(KEY_ZERO)) Fit();
    if (IsKeyPressed(KEY_ONE)) Zoom(1.0f / camera_.zoom, camera_.offset);
    if (IsKeyPressed(KEY_LEFT_BRACKET)) radius_ = std::max(0, radius_ - 1);
    if (IsKeyPressed(KEY_RIGHT_BRACKET)) radius_ = std::min(5, radius_ + 1);
    if (IsKeyPressed(KEY_F8)) {
        static_shadows_.Toggle();
        water_.Invalidate();
        Message(static_shadows_.Enabled() ? "Projected scenery shadows" : "Original scenery shadows");
        refresh_at_ = 0;
    }
    if (IsKeyPressed(KEY_F9)) {
        water_.settings.shadowCaustics = !water_.settings.shadowCaustics;
        Message(water_.settings.shadowCaustics ? "Caustics dim in shade" : "Full caustics in shade");
        refresh_at_ = 0;
    }
    if (IsKeyPressed(KEY_F1)) Request(Dialog::Help);
    if (IsKeyPressed(KEY_ESCAPE)) tool_ = Tool::Brush;
}

void Window::Header() {
    const int w = GetScreenWidth();
    Frame(Box(0, 0, w, top), panel);
    DrawLine(0, top - 1, w, top - 1, border);
    GuiDrawIcon(ICON_MAPS, 17, 14, 2, gold);
    Label(61, 11, "RUNE ARENA", gold);
    Label(61, 30, "Map editor", ink);
    DrawLine(166, 12, 166, 46, border);
    if (Button(Box(182, 13, 74, 34), ICON_FILE_ADD, "New", "New map   Ctrl+N")) Request(Dialog::New);
    if (Button(Box(264, 13, 80, 34), ICON_FOLDER_OPEN, "Open", "Open a map   Ctrl+O")) Request(Dialog::Open);
    if (Button(Box(352, 13, 80, 34), ICON_FILE_SAVE_CLASSIC, "Save", "Save   Ctrl+S", doc_->Dirty())) Save();
    if (Button(Box(440, 13, 92, 34), ICON_FILE_COPY, "Save as", "Save a new layered map   Ctrl+Shift+S")) {
        Request(Dialog::SaveAs);
    }
    const auto name = DisplayName(doc_->Path());
    Label(558, 12, name + (doc_->Dirty() ? " *" : ""), ink, w - 824);
    Label(558, 31, TextFormat("%d x %d tiles", doc_->Data().width, doc_->Data().height), muted);
    if (Button(Box(w - 234, 13, 76, 34), ICON_UNDO, "Undo", "Undo   Ctrl+Z", false, doc_->CanUndo())) doc_->Undo();
    if (Button(Box(w - 150, 13, 76, 34), ICON_REDO, "Redo", "Redo   Ctrl+Y", false, doc_->CanRedo())) doc_->Redo();
    if (Button(Box(w - 54, 13, 38, 34), ICON_HELP, "", "Controls and shortcuts   F1")) Request(Dialog::Help);
}

void Window::Tools() {
    const int end = GetScreenWidth() - right;
    Frame(Box(left, top, end - left, toolbar), panel);
    int x = left + 10;
    const auto tool = [&](Tool type, int icon, const char* hint) {
        if (Button(Box(x, top + 8, 34, 32), icon, "", hint, tool_ == type)) tool_ = type;
        x += 38;
    };
    tool(Tool::Brush, ICON_BRUSH_CLASSIC, "Brush   B");
    tool(Tool::Erase, ICON_RUBBER, "Erase the current layer   E");
    tool(Tool::Fill, ICON_COLOR_BUCKET, "Fill a connected region   F");
    tool(Tool::Rectangle, ICON_BOX, "Filled rectangle   R");
    tool(Tool::Pick, ICON_COLOR_PICKER, "Pick an asset   I   /   Shift picks terrain");
    tool(Tool::Hand, ICON_HAND_POINTER, "Pan   H   /   Middle mouse or Space + drag");
    auto& grid = ActiveGrid();
    if (Button(Box(x + 8, top + 8, 34, 32), ICON_GRID, "", "Toggle grid   G", grid)) grid = !grid;
    if (Button(Box(x + 46, top + 8, 34, 32), show_objects_ ? ICON_EYE_ON : ICON_EYE_OFF,
               "", "Show or hide objects", show_objects_)) show_objects_ = !show_objects_;
    const Vector2 center{canvas_.x + canvas_.width / 2, canvas_.y + canvas_.height / 2};
    if (Button(Box(end - 202, top + 8, 32, 32), 0, "-", "Zoom out")) Zoom(1 / 1.2f, center);
    const auto percent = Box(end - 170, top + 8, 54, 32);
    Center(percent, TextFormat("%.0f%%", camera_.zoom * 100), enabled_ && Over(percent) ? accent : ink);
    if (Hit(percent, "Actual size   1")) Zoom(1.0f / camera_.zoom, center);
    if (Button(Box(end - 116, top + 8, 32, 32), 0, "+", "Zoom in")) Zoom(1.2f, center);
    if (Button(Box(end - 76, top + 8, 66, 32), ICON_ZOOM_ALL, "Fit", "Fit map   0", fit_)) Fit();
}

void Window::Palette() {
    const int h = GetScreenHeight() - top - bottom;
    Frame(Box(0, top, left, h), panel);
    DrawLine(left - 1, top, left - 1, top + h, border);
    GuiDrawIcon(ICON_LAYERS, 16, top + 15, 1, muted);
    Label(42, top + 15, "ASSETS");
    const auto previous = search_;
    Field(Box(14, top + 44, search_.empty() ? left - 28 : left - 62, 32), search_, 32, "Search assets   Ctrl+F");
    if (!search_.empty() && Button(Box(left - 44, top + 46, 28, 28), ICON_CROSS_SMALL)) search_.clear();
    if (previous != search_) palette_scroll_ = 0;
    std::vector<std::string> order = {"Terrain", "Gameplay", "Vases", "Water plants"};
    for (const auto& pair : groups_) {
        if (std::find(order.begin(), order.end(), pair.first) == order.end()) order.push_back(pair.first);
    }
    const auto view = Box(0, top + 86, left - 1, h - 86);
    if (enabled_ && Over(view)) palette_scroll_ = std::max(0.f, palette_scroll_ - GetMouseWheelMove() * 52);
    if (!IsMouseButtonDown(MOUSE_BUTTON_LEFT) || !enabled_) scrolling_ = false;
    const int offset = int(palette_scroll_);
    int y = int(view.y) - offset;
    int count = 0;
    BeginScissorMode(int(view.x), int(view.y), int(view.width), int(view.height));
    const bool was_enabled = enabled_;
    enabled_ = enabled_ && Over(view) && !scrolling_;
    for (const auto& group : order) {
        const auto it = groups_.find(group);
        if (it == groups_.end()) continue;
        std::vector<Asset> visible;
        for (auto asset : it->second) {
            if (search_.empty() || Lower(group + " " + Name(asset) + " " + asset->id).find(Lower(search_)) != std::string::npos) {
                visible.push_back(asset);
            }
        }
        if (visible.empty()) continue;
        count += int(visible.size());
        const bool closed = search_.empty() && collapsed_.count(group);
        const auto heading = Box(12, y, left - 24, 30);
        if (Hit(heading, "Expand or collapse " + group) && search_.empty()) {
            if (closed) collapsed_.erase(group);
            else collapsed_.insert(group);
        }
        GuiDrawIcon(closed ? ICON_ARROW_RIGHT : ICON_ARROW_DOWN, 14, y + 7, 1, muted);
        Label(36, y + 7, group, ink);
        Label(left - 32, y + 7, std::to_string(visible.size()), muted);
        y += 34;
        if (closed) continue;
        int i = 0;
        for (auto asset : visible) {
            const int x = 14 + (i % 3) * 84;
            const int row = y + (i / 3) * 77;
            ++i;
            if (row + 72 < view.y || row > view.y + view.height) continue;
            const auto card = Box(x, row, 78, 71);
            const bool active = asset == brush_, hot = enabled_ && Over(card);
            Frame(card, active ? selected : hot ? hover : raised, active ? accent : hot ? muted : border);
            Preview(asset, Box(x + 8, row + 6, 62, 40));
            const auto label = Name(asset);
            const int dx = std::max(4, (78 - Width(label)) / 2);
            Label(x + dx, row + 50, label, active ? accent : ink, 72);
            if (doc_->Data().loot.count(asset->id)) DrawRectangle(x + 66, row + 5, 6, 6, gold);
            if (Hit(card, label + "   /   " + asset->id)) SetBrush(asset);
        }
        y += ((i + 2) / 3) * 77 + 6;
    }
    enabled_ = was_enabled && dialog_ == Dialog::None;
    if (!count) Label(18, y + 10, "No matching assets", muted);
    const float content = y + offset - view.y;
    const float limit = std::max(0.f, content - view.height);
    palette_scroll_ = std::min(palette_scroll_, limit);
    if (limit > 0) {
        const float thumb = std::max(24.f, view.height * view.height / content);
        const float scale = (view.height - thumb) / limit;
        const float pos = view.y + palette_scroll_ * scale;
        const Rectangle track{left - 12, view.y, 11, view.height};
        if (Hit(track, "Drag to scroll the palette")) {
            scrolling_ = true;
            const float dy = GetMouseY() - pos;
            scroll_grab_ = dy >= 0 && dy <= thumb ? dy : thumb / 2;
        }
        if (scrolling_) {
            palette_scroll_ = std::clamp((GetMouseY() - view.y - scroll_grab_) / scale, 0.f, limit);
            mouse_cursor_ = MOUSE_CURSOR_RESIZE_NS;
        }
        const bool hot = scrolling_ || (enabled_ && Over(track));
        DrawRectangleRec({left - 8, view.y + palette_scroll_ * scale, 5, thumb}, hot ? accent : muted);
    }
    EndScissorMode();
    Label(left - 42, top + 15, std::to_string(count), muted);
}

void Window::Inspector() {
    const int start = GetScreenWidth() - right;
    const int x = start + 16, w = right - 32;
    const int h = GetScreenHeight() - top - bottom;
    Frame(Box(start, top, right, h), panel);
    DrawLine(start, top, start, top + h, border);
    Label(x, top + 15, "OVERVIEW", muted);
    if (Button(Box(x + w - 70, top + 8, 70, 30), 0, "Resize", "Change map dimensions")) Request(Dialog::Resize);
    const int overview_height = std::clamp(h - 490, 90, 158);
    DrawOverview(Box(x, top + 48, w, overview_height));
    int y = top + 48 + overview_height + 18;
    Label(x, y, "SELECTED", muted);
    Frame(Box(x, y + 26, 60, 60), background, border);
    Preview(brush_, Box(x + 6, y + 32, 48, 48));
    Label(x + 72, y + 36, Name(brush_), ink, w - 72);
    Label(x + 72, y + 58, OnTerrainLayer(brush_) ? "Terrain" : "Objects", accent);
    y += 96;
    if (brush_->type == ObjectType::Destructible) {
        if (Button(Box(x, y, w, 32), ICON_MANUAL_CONTROL, "Edit drops", "Edit drops for this variant", true)) EditDrops();
        Label(x, y + 39, doc_->Data().loot.count(brush_->id) ? "Custom on this map" : "Using shared defaults", gold);
    } else if (brush_->IsDeepWater()) {
        constexpr int pixels = WaterFloorGrid::pixels, step = WaterFloorGrid::step;
        Label(x, y, TextFormat("%d x %d px (%d x %d tiles)", pixels, pixels, step, step), ink);
        Label(x, y + 20, "Right-click for shallow", muted);
    } else if (brush_->id == "water") {
        Label(x, y, "Paint shallow water", ink);
        Label(x, y + 20, "Restores deep blocks", muted);
    } else if (brush_->water_contact != WaterContact::None) {
        Label(x, y, "Place on water", ink);
        Label(x, y + 20, brush_->water_contact == WaterContact::Submerged ?
              "Submerged shadow" : "Foam and shadow", muted);
    } else if (brush_->terrain_is_spawn_point) {
        Label(x, y, "First spawn is blue.", muted);
        Label(x, y + 18, "Second spawn is red.", muted);
        Label(x, y + 36, "Rows first, left to right.", muted);
    } else {
        Label(x, y, brush_->walkable ? "Walkable" : "Blocks movement", ink);
        Label(x, y + 20, brush_->stops_projectiles ? "Blocks projectiles" : "Projectiles pass", muted);
    }
    y += 67;
    DrawLine(x, y, x + w, y, border);
    Label(x, y + 16, "Brush size", muted);
    if (Button(Box(x + w - 108, y + 10, 28, 28), 0, "-", "Smaller brush   [", false, radius_ > 0)) --radius_;
    Center(Box(x + w - 80, y + 10, 52, 28), std::to_string(radius_ * 2 + 1));
    if (Button(Box(x + w - 28, y + 10, 28, 28), 0, "+", "Bigger brush   ]", false, radius_ < 5)) ++radius_;
    if (Button(Box(x, y + 49, 94, 30), ICON_SYMMETRY_HORIZONTAL, "Mirror X", "Mirror left and right", mirror_x_)) {
        mirror_x_ = !mirror_x_;
    }
    if (Button(Box(x + 102, y + 49, 94, 30), ICON_SYMMETRY_VERTICAL, "Mirror Y", "Mirror top and bottom", mirror_y_)) {
        mirror_y_ = !mirror_y_;
    }
    y += 95;
    DrawLine(x, y, x + w, y, border);
    const auto& summary = doc_->Inspect();
    Label(x, y + 14, "MAP CHECKS", muted);
    const auto row = [&](int dy, const std::string& label, int value, bool ok) {
        Label(x, y + dy, label);
        const auto number = std::to_string(value);
        Label(x + w - Width(number), y + dy, number, ok ? accent : gold);
    };
    const bool compact = GetScreenHeight() - bottom - y < 190;
    const int first = compact ? 34 : 40, step = compact ? 18 : 21;
    row(first, "Team spawns", int(summary.spawns.size()), summary.spawns.size() == 2);
    row(first + step, "Active altars", summary.working_altars, summary.working_altars > 0);
    row(first + step * 2, "Vases", summary.vases, true);
    row(first + step * 3, "Objects", summary.objects, true);
    int dy = first + step * 4 + 5;
    for (const auto& warning : summary.warnings) {
        Label(x, y + dy, warning, gold, w);
        dy += 18;
    }
}

void Window::Status() {
    const int y = GetScreenHeight() - bottom;
    Frame(Box(0, y, GetScreenWidth(), bottom), panel);
    DrawLine(0, y, GetScreenWidth(), y, border);
    if (inside_ && doc_->Data().Inside(cursor_)) {
        const auto& cell = doc_->Data().At(cursor_);
        Label(16, y + 8, TextFormat("%d, %d", cursor_.x, cursor_.y), accent);
        Label(96, y + 8, Name(cell.object ? cell.object : cell.terrain), ink, 160);
    } else Label(16, y + 8, doc_->Dirty() ? "Unsaved changes" : "Map editor", doc_->Dirty() ? gold : muted);
    const bool notice = GetTime() < notice_until_;
    const std::string help = brush_->IsDeepWater()
        ? "Left paint deep    Right restore shallow    Wheel zoom    Space + drag pan    F1 help"
        : "Left paint    Right erase    Wheel zoom    Space + drag pan    F1 help";
    Label(left + 10, y + 8, notice ? notice_ : tooltip_.empty() ? help : tooltip_, notice ? gold : muted,
          GetScreenWidth() - left - 28);
}

bool Window::FrameUpdate(bool request_exit) {
    tooltip_.clear();
    click_ = IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
    if (click_) focus_ = nullptr;
    mouse_cursor_ = MOUSE_CURSOR_DEFAULT;
    canvas_ = Box(left, top + toolbar, GetScreenWidth() - left - right, GetScreenHeight() - top - bottom - toolbar);
    if (fit_) Fit();
    else camera_.offset = {canvas_.x + canvas_.width / 2, canvas_.y + canvas_.height / 2};

    BeginDrawing();
    ClearBackground(background);
    try {
        if (request_exit) {
            if (dialog_ == Dialog::Loot) error_ = "Apply or cancel these drop changes before closing the editor.";
            else if (dialog_ != Dialog::Discard) Request(Dialog::Quit);
        }
        if (dialog_ == Dialog::None) Shortcuts();
        enabled_ = dialog_ == Dialog::None;
        if (enabled_ && !scrolling_) HandleCanvas();
        else inside_ = false;
        DrawBoard();
        enabled_ = enabled_ && !drawing_ && !panning_;
        Header();
        Tools();
        Palette();
        Inspector();
        Status();
        if (dialog_ != Dialog::None) {
            enabled_ = true;
            Modal();
        }
    } catch (const std::exception& e) {
        if (dialog_ != Dialog::None) error_ = e.what();
        else Message(e.what());
    }
    if (mouse_cursor_ != last_cursor_) {
        SetMouseCursor(mouse_cursor_);
        last_cursor_ = mouse_cursor_;
    }
    EndDrawing();
    return !quit_;
}

void Window::Modal() {
    Frame(Box(0, 0, GetScreenWidth(), GetScreenHeight()), Fade(BLACK, .62f));
    const bool loot = dialog_ == Dialog::Loot;
    const int w = loot ? 996 : 544;
    const int h = loot ? 616 : dialog_ == Dialog::Open ? 474 : dialog_ == Dialog::Help ? 490 : 250;
    const int x = (GetScreenWidth() - w) / 2, y = (GetScreenHeight() - h) / 2;
    Frame(Box(x, y, w, h), panel, border);
    DrawLine(x + 1, y + 50, x + w - 1, y + 50, border);
    if (IsKeyPressed(KEY_ESCAPE) || Button(Box(x + w - 42, y + 10, 30, 30), ICON_CROSS_SMALL)) {
        Request(Dialog::None);
        return;
    }
    const auto cancel = [&]() {
        if (Button(Box(x + w - 234, y + h - 54, 94, 34), 0, "Cancel")) Request(Dialog::None);
    };
    const auto accept = [&](const char* title) {
        return Button(Box(x + w - 130, y + h - 54, 110, 34), 0, title, "", true) || Enter();
    };
    const int l = x + 20;
    switch (dialog_) {
        case Dialog::Open: {
            Label(l, y + 17, "OPEN MAP", accent);
            Label(l, y + 65, root_.string(), muted, w - 40);
            if (maps_.empty()) Label(l, y + 105, "No maps here. Use New to start a map.");
            const int limit = std::max(0, int(maps_.size()) - 7);
            list_scroll_ -= int(GetMouseWheelMove());
            if (Button(Box(x + w - 54, y + 96, 34, 30), ICON_ARROW_UP, "", "", false, list_scroll_ > 0)) --list_scroll_;
            if (Button(Box(x + w - 54, y + 366, 34, 30), ICON_ARROW_DOWN, "", "", false, list_scroll_ < limit)) ++list_scroll_;
            list_scroll_ = std::clamp(list_scroll_, 0, limit);
            for (int i = 0; i < 7 && list_scroll_ + i < int(maps_.size()); ++i) {
                const auto& path = maps_[list_scroll_ + i];
                const bool layered = fs::is_directory(path);
                const auto rect = Box(l, y + 96 + 43 * i, w - 82, 38);
                Frame(rect, Over(rect) ? hover : raised, path == doc_->Path() ? accent : border);
                GuiDrawIcon(layered ? ICON_LAYERS : ICON_FILETYPE_IMAGE, l + 11, int(rect.y + 11), 1, muted);
                Label(l + 40, int(rect.y + 11), DisplayName(path), ink, 305);
                Label(x + w - 158, int(rect.y + 11), layered ? "Layered" : "Import PNG", layered ? accent : gold);
                if (Hit(rect)) {
                    Open(path);
                    return;
                }
            }
            Label(l, y + h - 46, "PNG maps are imported as layered copies.", muted);
            break;
        }
        case Dialog::New:
        case Dialog::Resize: {
            const bool fresh = dialog_ == Dialog::New;
            Label(l, y + 17, fresh ? "NEW MAP" : "RESIZE MAP", accent);
            Label(l, y + 68, "Width in tiles", muted);
            Label(l + 260, y + 68, "Height in tiles", muted);
            if (IsKeyPressed(KEY_TAB)) {
                focus_ = focus_ == &width_ ? &height_ : &width_;
                replace_text_ = true;
            }
            Field(Box(l, y + 92, 238, 34), width_, 3, "", true);
            Field(Box(l + 260, y + 92, 242, 34), height_, 3, "", true);
            Label(l, y + 137, fresh ? "8 to 256 tiles per side. The starting terrain is grass." :
                                        "Keeps the top left. Shrinking crops the right and bottom.", muted);
            if (accept(fresh ? "Create" : "Resize")) {
                const int width = width_.empty() ? 0 : std::stoi(width_), height = height_.empty() ? 0 : std::stoi(height_);
                if (fresh) {
                    doc_->New(width, height);
                    show_objects_ = true;
                    notice_until_ = 0;
                } else doc_->Resize(width, height);
                fit_ = true;
                Request(Dialog::None);
            }
            cancel();
            break;
        }
        case Dialog::SaveAs: {
            Label(l, y + 17, "SAVE AS A LAYERED MAP", accent);
            Label(l, y + 66, "Map name", muted);
            Field(Box(l, y + 90, w - 40, 36), name_, 48, "Enter a unique map name");
            Label(l, y + 139, "Saved under " + root_.string(), muted, w - 40);
            if (accept("Save map")) {
                const auto message = Document::CheckName(name_);
                if (!message.empty()) throw std::runtime_error(message);
                doc_->Save(root_ / name_);
                Request(Dialog::None);
                Message("Saved " + name_ + " to the map pool");
            }
            cancel();
            break;
        }
        case Dialog::Discard:
            Label(l, y + 17, "UNSAVED CHANGES", gold);
            Label(l, y + 76, "This map has unsaved terrain, object or loot edits.");
            Label(l, y + 104, "Cancel to return and save, or discard your changes.", muted);
            if (Button(Box(x + w - 130, y + h - 54, 110, 34), ICON_BIN, "Discard")) {
                Request(pending_);
                return;
            }
            cancel();
            break;
        case Dialog::Help: {
            Label(l, y + 17, "MAP EDITOR   /   SHORTCUTS", accent);
            int row = y + 70;
            for (const auto& pair : std::vector<std::pair<std::string, std::string>>{
                     {"Left drag / Right drag", "Paint / erase on the selected layer"},
                     {"Space + drag / Middle", "Pan the canvas"},
                     {"Scroll / 0 / 1", "Zoom at pointer / fit map / actual size"},
                     {"B / E / F / R", "Brush / erase / flood fill / rectangle"},
                     {"I / Alt + click", "Pick asset. Shift picks terrain underneath"},
                     {"H / G", "Hand tool / toggle grid"},
                     {"F8", "Compare projected scenery shadows"},
                     {"F9", "Dim caustics in shade"},
                     {"[ / ]", "Decrease / increase brush size"},
                     {"Ctrl + Z / Y", "Undo / redo"},
                     {"Ctrl + F", "Search assets"},
                     {"Ctrl + N / O", "New / open map"},
                     {"Ctrl + S / Ctrl + Shift + S", "Save / save as"},
                     {"Vase drops", "Select a vase variant, then Edit drops"}}) {
                Label(l, row, pair.first, gold);
                Label(l + 172, row, pair.second);
                row += 27;
            }
            Label(l, y + h - 47, "On macOS, Command also works.", muted);
            if (accept("Done")) Request(Dialog::None);
            break;
        }
        case Dialog::Loot:
            LootDialog(x, y);
            break;
        default: break;
    }
    if (!error_.empty()) {
        const int error_y = y + h - (dialog_ == Dialog::Open ? 70 : 82);
        Label(l, error_y, error_, danger, w - 40);
    }
}

}  // namespace editor
