#include "render/tall_grass.h"

#include <algorithm>
#include <cmath>

#include "assets/sprite_metadata.h"
#include "render/water_contacts.h"

namespace {
// Stable for a given world pixel, independent of the camera, game RNG and
// neighboring tile edits. Adjacent species share a continuous canopy.
uint32_t Mix(uint32_t v) {
    v ^= v >> 16;
    v *= 0x7feb352du;
    v ^= v >> 15;
    v *= 0x846ca68bu;
    return v ^ (v >> 16);
}
}  // namespace

void TallGrassRenderer::Prepare(const TallGrassGrid& grid, const SpriteMetadataLoader& sheet,
                                GridCoord first, GridCoord last, float time,
                                const std::function<TileType(GridCoord)>& tile_at) {
    rustles_.clear();
    if (grid.cells.empty() || !sheet.IsLoaded()) {
        clumps_.clear();
        return;
    }
    texture_ = sheet.GetTexture();
    time_ = time;
    constexpr const char* tags[] = {"tall_grass_broadleaf", "tall_grass_fineblade"};
    for (int species = 0; species < 2; ++species) {
        for (int i = 0; i < 6; ++i) {
            // Both sets are bottom anchored. Skip the empty top of each cel.
            auto src = sheet.GetFrameByIndex(tags[species], "default", i);
            const float height = i < 3 ? 24.f : 12.f;
            src.y += src.height - height;
            src.height = height;
            frames_[species][i] = src;
        }
    }

    Layout(grid, first, last, tile_at);
}

void TallGrassRenderer::Layout(const TallGrassGrid& grid, GridCoord first, GridCoord last,
                               const std::function<TileType(GridCoord)>& tile_at) {
    clumps_.clear();
    constexpr int tile = Constants::kRuneCellSize;
    for (int y = std::max(0, first.y); y <= std::min(last.y, grid.height - 1); ++y) {
        for (int x = std::max(0, first.x); x <= std::min(last.x, grid.width - 1); ++x) {
            const auto kind = grid.At(x, y);
            if (kind == GrassSpecies::None) continue;
            const bool fine = kind == GrassSpecies::Fineblade;
            const int count = fine ? 4 : 3;
            const bool left = grid.At(x - 1, y) == GrassSpecies::None;
            const bool right = grid.At(x + 1, y) == GrassSpecies::None;
            const bool first_row = grid.At(x, y - 1) == GrassSpecies::None;
            const bool last_row = grid.At(x, y + 1) == GrassSpecies::None;
            const bool shore = last_row && y + 1 < grid.height && tile_at({x, y + 1}) == TileType::Water;

            for (int row = 0; row < (last_row ? 5 : 4); ++row) {
                const bool fringe = row == 4 || (row == 0 && first_row);
                const int root_y = y * tile + (row == 4 ? tile + 2 : 5 + row * 8);
                const uint32_t seed = Mix(uint32_t(x * tile) + 65537u * uint32_t(root_y));
                for (int i = 0; i < count; ++i) {
                    const uint32_t bits = Mix(seed + i);
                    const bool at_side = (i == 0 && left) || (i == count - 1 && right);
                    const bool short_grass = fringe || (at_side && (bits & 1));
                    if (fringe && ((bits & 7) == 0 || (at_side && (bits & 16)))) continue;
                    const int frame = int((bits >> 5) % 3) + (short_grass ? 3 : 0);
                    const int spread = at_side && short_grass ? (i == 0 ? -4 : 4) : 0;
                    const float px = x * tile + (2 * i + 1) * tile / (2 * count) + int((bits >> 8) % 7) - 3 + spread;
                    float py = root_y + int((bits >> 12) % 5) - 2;
                    // Keep the same tufts when editing a bank, but set the
                    // small front row back so its roots stay on the lip.
                    if (shore && row == 4) py -= 4.f;
                    clumps_.push_back({{px, py}, bits, fine ? 1 : 0, frame});
                }
            }
        }
    }
    std::stable_sort(clumps_.begin(), clumps_.end(), [](const Clump& a, const Clump& b) {
        return a.root.y < b.root.y;
    });
}

void TallGrassRenderer::AddRustle(Vector2 position, int player_id) {
    const Vector2 anchor = GrassRustleAnchor(position);
    const float phase = time_ * 1.8f + float(Mix(player_id) % 628) * .01f;
    // Two wandering, overlapping patches. Neither is centered on the player,
    // even while stationary. All motion is applied to existing grass only.
    for (float a : {phase, phase + 3.4f}) {
        const float radius = 72.f + 14.f * std::sin(a * 1.41f);
        rustles_.push_back({{anchor.x + 34.f * std::sin(a), anchor.y + 25.f * std::cos(a * 1.17f)},
                            radius, a});
    }
}

void TallGrassRenderer::Draw(const Clump& clump) const {
    auto src = frames_[clump.species][clump.frame];
    if (clump.bits & 128) src.width = -src.width;
    const auto [x, y] = clump.root;
    float bend = 0.f;
    for (const auto& r : rustles_) {
        const float dx = x - r.center.x, dy = y - r.center.y;
        const float d2 = (dx * dx + dy * dy) / (r.radius * r.radius);
        if (d2 >= 1.f) continue;
        const float wave = time_ * 12.f + r.phase + dx * .082f + dy * .056f + (clump.bits >> 28) * .095f;
        bend += 3.f * (1.f - d2) * (1.f - d2) * std::sin(wave);
    }
    const auto shade = static_cast<unsigned char>(232 + ((clump.bits >> 17) % 24));
    water::DrawSwayingPlant(texture_, src, {x - 16.f, y - src.height, 32, src.height},
                            {shade, shade, shade, 255}, time_, clump.frame >= 3 ? .45f * bend : bend);
}
