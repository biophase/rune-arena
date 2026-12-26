#include "core/game_app.h"

#include <algorithm>
#include <cmath>
#include <random>
#include <raymath.h>

#include "gameplay/weapon_mastery.h"

// Bake one white crescent and its receding, broken rim at native resolution.
// The four cels rotate with the locked aim, independently of the hook sprite.
void GameApp::LoadWideSwingFx() {
    const auto* hook = equipment_registry_.FindAttack("tide_hook_slash");
    const auto* shape = hook ? hit_shape_library_.FindById(hook->hit_shape_id) : nullptr;
    if (!shape) return;
    const float reach = (Vector2Length(shape->center) + shape->radius) * mastery::kWideScale;
    Image sheet = GenImageColor(4 * 128, 128, BLANK);
    for (int y = -63; y < 64; ++y) {
        for (int x = 0; x < 64; ++x) {
            const float angle = std::atan2(float(y), x + .5f);
            const float t = std::abs(angle) / 1.52f;
            if (t >= 1.f) continue;
            const float distance = std::hypot(float(x), float(y));
            const float rim = reach * (1.f - .39f * t * t);
            const float width = 24.f * std::pow(1.f - t, .6f);
            if (distance <= rim && distance > rim - width)
                ImageDrawPixel(&sheet, 64 + x, 64 + y, WHITE);
            // Split into tapered, increasingly short strokes along the arc.
            for (int frame = 1; frame <= 3; ++frame) {
                const float phase = angle * 9.f + .8f * std::sin(angle * 13.f) + .4f;
                const float fragment = std::cos(phase) - (frame * .39f - .34f);
                const float gap = rim + frame * (1.f - t) - distance;
                if (fragment > 0 && gap >= 0 && gap < .85f + 3.f * fragment)
                    ImageDrawPixel(&sheet, frame * 128 + 64 + x, 64 + y, WHITE);
            }
        }
    }
    wide_swing_fx_ = LoadTextureFromImage(sheet);
    UnloadImage(sheet);
}

void GameApp::DrawSwordHaste(Vector2 pos, int player_id, unsigned char opacity) const {
    for (int i = 0; i < 13; ++i) {
        const float phase = std::fmod(render_time_seconds_ * (1.3f + .17f * (i % 4)) +
                                      (player_id % 13 + 13) * .17f + i * .38197f, 1.f);
        const float alpha = std::min({1.f, phase * 7.f, (1.f - phase) * 3.f}) * opacity / 255.f;
        const int x = int(std::round(pos.x)) + (i * 17 % 31) - 15;
        const int y = int(std::round(pos.y + 14 + (i % 5) - 39 * phase));
        const int height = 3 + i % 4;
        DrawRectangle(x - 1, y - 1, 3, height + 2, Fade(ORANGE, alpha * .24f));
        DrawRectangle(x, y, 1, height, Fade(GOLD, alpha));
        DrawRectangle(x, y, 1, 2, Fade({255, 246, 173, 255}, alpha));
    }
}

void GameApp::DrawMaimTrails() {
    constexpr float life = 2.8f;
    const float now = render_time_seconds_;
    while (!maim_stains_.empty() && now - maim_stains_.front().time >= life) maim_stains_.pop_front();
    for (const auto& p : state_.players) {
        if (!p.alive || p.NotVisibleTo(state_.LocalTeam()) ||
            std::none_of(p.status_effects.begin(), p.status_effects.end(), [](const auto& status) {
                return status.type == StatusEffectType::Maimed && status.IsActive();
            })) {
            maim_last_positions_.erase(p.id);
            continue;
        }
        const Vector2 pos = GetRenderPlayerPosition(p.id);
        auto [it, first] = maim_last_positions_.try_emplace(p.id, pos);
        // Vary spacing per previous footprint, independently of the render rate.
        const float gap = 7.f + (int(it->second.x * 3 + it->second.y * 5) & 7);
        if (!first && Vector2DistanceSqr(it->second, pos) < gap * gap) continue;
        it->second = pos;
        const int variant = std::uniform_int_distribution<int>(0, 15)(visual_rng_);
        const int jitter = std::uniform_int_distribution<int>(-4, 4)(visual_rng_);
        maim_stains_.push_back({{pos.x + jitter, pos.y + 13 + (variant % 3 - 1)}, now, variant});
    }
    for (const auto& stain : maim_stains_) {
        const float age = (now - stain.time) / life;
        const float alpha = std::min(1.f, 2.f * (1.f - age));
        const int x = int(std::round(stain.pos.x)), y = int(std::round(stain.pos.y));
        const int dir = stain.variant & 1 ? 1 : -1;
        const int w = 3 + ((stain.variant >> 1) & 3);
        const Color edge = Fade({101, 45, 50, 255}, alpha * .83f);
        const Color fill = Fade(ColorLerp({149, 61, 61, 255}, {121, 65, 58, 255}, age), alpha);
        const Color drop = Fade({182, 83, 72, 255}, alpha * (1.f - age));
        if (stain.variant < 5) {
            DrawRectangle(x - 1, y - 1, 4, 3, edge);
            DrawRectangle(x, y - 1, 2, 2, fill);
            DrawRectangle(x + dir * 4, y - 2, 2, 1, drop);
            DrawPixel(x - dir * 3, y + 1, edge);
            continue;
        }
        DrawRectangle(x - w, y - 1, 2 * w, 3, edge);
        DrawRectangle(x - 2 + dir, y - 2, 5, 5, edge);
        DrawRectangle(x - w + 1, y - 1, 2 * w - 2, 2, fill);
        DrawRectangle(x - 1 + dir, y, 3, 2, fill);
        DrawRectangle(x + dir * (w + 1), y - 3, 2, 2, drop);
        DrawRectangle(x - dir * (w + 2), y + 2, 1, 1, edge);
        DrawRectangle(x - dir, y - 1, 2, 1, drop);
    }
}
