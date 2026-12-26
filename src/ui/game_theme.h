#pragma once

#include <algorithm>
#include <raylib.h>
#include <raygui.h>

namespace GameUi {
inline constexpr Color ink{9, 12, 21, 255}, panel{13, 16, 29, 246}, trim{138, 167, 202, 255};
inline constexpr Color paper{231, 242, 255, 255}, gold{244, 191, 83, 255}, slate{36, 44, 62, 255};
inline constexpr Color edge{125, 145, 171, 255}, hover{62, 76, 100, 255};

// Raylib's default bitmap is 10 pixels tall. Fractional scales give strokes uneven widths.
inline int PixelSize(int requested) {
    return std::max(1, (requested + 5) / 10) * 10;
}

inline int FitText(const char* label, int width, int requested = 20) {
    int size = PixelSize(requested);
    while (size > 10 && MeasureText(label, size) > width) size -= 10;
    return size;
}

inline void ApplyTheme() {
    GuiSetStyle(DEFAULT, BACKGROUND_COLOR, ColorToInt(panel));
    GuiSetStyle(DEFAULT, TEXT_COLOR_NORMAL, ColorToInt(paper));
    GuiSetStyle(DEFAULT, BASE_COLOR_NORMAL, ColorToInt(slate));
    GuiSetStyle(DEFAULT, BORDER_COLOR_NORMAL, ColorToInt(edge));
    GuiSetStyle(DEFAULT, BASE_COLOR_FOCUSED, ColorToInt(hover));
    GuiSetStyle(DEFAULT, BORDER_COLOR_FOCUSED, ColorToInt(paper));
    GuiSetStyle(DEFAULT, TEXT_COLOR_FOCUSED, ColorToInt(paper));
    GuiSetStyle(DEFAULT, BASE_COLOR_PRESSED, ColorToInt(slate));
    GuiSetStyle(DEFAULT, BORDER_COLOR_PRESSED, ColorToInt(gold));
    GuiSetStyle(DEFAULT, TEXT_COLOR_PRESSED, ColorToInt(gold));
}

// The same stepped corners and horizontal trim as the result banners.
inline void Panel(Rectangle r, int unit = 3) {
    const int x = int(r.x), y = int(r.y), w = int(r.width), h = int(r.height);
    const int inset = 2 * unit;
    DrawRectangle(x, y + inset, w, h - 2 * inset, panel);
    for (int sign : {-1, 1}) {
        const int top = sign < 0 ? y : y + h - inset;
        DrawRectangle(x + inset, top, w - 2 * inset, inset, panel);
        DrawRectangle(x + inset, top + (sign < 0 ? 0 : unit), w - 2 * inset, unit, trim);
    }
}

inline void DrawButton(Rectangle r, const char* label, bool primary, int font, bool enabled = true, float scale = 1.f) {
    const bool hot = enabled && CheckCollisionPointRec(GetMousePosition(), r);
    const bool down = hot && IsMouseButtonDown(MOUSE_BUTTON_LEFT);
    const Color fill = primary ? (hot ? Color{255, 224, 139, 255} : gold) : (hot ? hover : slate);
    const Color border = primary ? Color{255, 236, 166, 255} : (hot ? RAYWHITE : edge);
    const Color shade = enabled && primary ? Color{152, 86, 35, 255} : Color{17, 22, 33, 255};
    const int x = int(r.x), y = int(r.y), w = int(r.width), h = int(r.height);
    const int border_px = std::max(1, int(2 * scale + .5f));
    const int bevel = scale == 1.f && h < 36 ? 2 : std::max(1, int(4 * scale + .5f));
    DrawRectangle(x - border_px, y - border_px, w + 2 * border_px, h + 2 * border_px, ink);
    DrawRectangleRec(r, enabled ? fill : Color{28, 33, 46, 255});
    DrawRectangleLinesEx(r, float(border_px), enabled ? border : Color{61, 72, 94, 255});
    DrawRectangle(x, down ? y : y + h - bevel, w, bevel, shade);
    font = std::min(FitText(label, w - 8, font), std::max(10, (h - 2) / 10 * 10));
    DrawText(label, x + (w - MeasureText(label, font)) / 2, y + (h - font) / 2 + (down ? 1 : -1), font,
             !enabled ? edge : primary ? Color{53, 32, 24, 255} : RAYWHITE);
}

inline bool Button(Rectangle r, const char* label, bool primary = false, int font = 0, float scale = 1.f) {
    // Let raygui own release, locking and exclusive controls such as dropdowns.
    const bool clicked = GuiButton(r, nullptr);
    DrawButton(r, label, primary, font ? font : GuiGetStyle(DEFAULT, TEXT_SIZE),
               GuiGetState() != STATE_DISABLED && !GuiIsLocked(), scale);
    return clicked;
}
}  // namespace GameUi
