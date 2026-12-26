#include "ui/menu_background.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <stdexcept>

#include <nlohmann/json.hpp>

void MenuBackground::Load(const std::string& image_path) {
    Unload();
    if (!FileExists(image_path.c_str())) return;
    still_ = LoadTexture(image_path.c_str());
    if (!still_.id) return;
    SetTextureFilter(still_, TEXTURE_FILTER_BILINEAR);

    // Keep the original painting usable when the optional animation isn't installed.
    const auto dir = std::filesystem::path(image_path).parent_path() / "menu_animation";
    std::ifstream input(dir / "frames.json");
    if (!input) return;
    try {
        const auto doc = nlohmann::json::parse(input);
        const auto [width, height] = doc.at("canvas").get<std::array<int, 2>>();
        const double frame_ms = doc.at("frameMs").get<double>();
        if (width != still_.width || height != still_.height || frame_ms < 1 ||
            !doc.at("frames").is_array() || doc.at("frames").empty()) {
            throw std::runtime_error("invalid canvas or frame timing");
        }
        frames_per_second_ = 1000.0 / frame_ms;
        atlas_ = LoadTexture((dir / "atlas.png").string().c_str());
        if (!atlas_.id) throw std::runtime_error("missing atlas");
        SetTextureFilter(atlas_, TEXTURE_FILTER_BILINEAR);

        std::vector<Rectangle> rects;
        for (const auto& region : doc.at("rects")) {
            const auto [x, y, w, h] = region.get<std::array<int, 4>>();
            if (x < 0 || y < 0 || w <= 0 || h <= 0 || x > atlas_.width - w || y > atlas_.height - h) {
                throw std::runtime_error("invalid atlas bounds");
            }
            rects.push_back({float(x), float(y), float(w), float(h)});
        }
        for (const auto& frame : doc.at("frames")) {
            if (!frame.is_array() || frame.empty()) throw std::runtime_error("empty animation frame");
            auto& layers = frames_.emplace_back();
            layers.reserve(frame.size());
            for (const auto& entry : frame) {
                const auto [index, x, y, alpha] = entry.get<std::array<int, 4>>();
                if (alpha < 0 || alpha > 255) throw std::runtime_error("invalid layer opacity");
                layers.push_back({rects.at(index), {float(x), float(y)}, static_cast<unsigned char>(alpha)});
            }
        }
    } catch (const std::exception& e) {
        TraceLog(LOG_WARNING, "Menu animation unavailable: %s", e.what());
        if (atlas_.id) UnloadTexture(atlas_);
        atlas_ = {};
        frames_.clear();
    }
}

void MenuBackground::Draw(double seconds) const {
    if (!still_.id) return;
    const Rectangle canvas{0, 0, float(still_.width), float(still_.height)};
    const Rectangle screen{0, 0, float(GetScreenWidth()), float(GetScreenHeight())};
    DrawTexturePro(still_, canvas, screen, {}, 0, WHITE);
    if (frames_.empty()) return;

    // Hold each painted cel for its full exposure, independent of the UI frame rate.
    const auto tick = static_cast<std::uint64_t>(seconds * frames_per_second_);
    const float sx = screen.width / canvas.width, sy = screen.height / canvas.height;
    BeginBlendMode(BLEND_ALPHA_PREMULTIPLY);
    for (const auto& layer : frames_[tick % frames_.size()]) {
        const Rectangle dst{layer.position.x * sx, layer.position.y * sy, layer.source.width * sx, layer.source.height * sy};
        const auto a = layer.opacity;
        DrawTexturePro(atlas_, layer.source, dst, {}, 0, {a, a, a, a});
    }
    EndBlendMode();
}

void MenuBackground::Unload() {
    if (still_.id) UnloadTexture(still_);
    if (atlas_.id) UnloadTexture(atlas_);
    still_ = {};
    atlas_ = {};
    frames_.clear();
}
