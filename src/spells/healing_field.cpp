#include "core/game_app.h"

#include <algorithm>
#include <cmath>
#include <random>

#include <raymath.h>
#include <rlgl.h>

namespace {
constexpr float kDiagonal = 0.70710678f;
// Half the diagonal between adjacent cell centers, plus one tile at each end.
constexpr float kHalfLength = 1.0f + kDiagonal;

Vector2 FieldAxis(const HealingFieldCast& cast) {
    return {kDiagonal, cast.descending ? kDiagonal : -kDiagonal};
}
}  // namespace

bool HealingField::Contains(Vector2 position, float tile) const {
    const Vector2 offset = Vector2Subtract(position, cast.center);
    const Vector2 axis = FieldAxis(cast);
    return std::abs(Vector2DotProduct(offset, axis)) <= kHalfLength * tile &&
           std::abs(Vector2DotProduct(offset, {-axis.y, axis.x})) <= 0.5f * tile;
}

bool GameApp::CastHealingField(const SpellRuntimeMatch& match) {
    if (match.matched_cells.size() != 2) return false;
    const auto a = match.matched_cells[0], b = match.matched_cells[1];
    if (std::abs(a.x - b.x) != 1 || std::abs(a.y - b.y) != 1) return false;
    const Vector2 center = Vector2Lerp(CellToWorldCenter(a), CellToWorldCenter(b), 0.5f);
    const HealingFieldCast cast{state_.next_entity_id++, match.caster_team, center,
                                (a.x < b.x) == (a.y < b.y), state_.match.elapsed_seconds};
    state_.healing_fields.push_back({cast, {}, {}});
    PlaySfxIfVisible(sfx_healing_field_start_.sound, sfx_healing_field_start_.loaded, center);
    event_queue_.Push(SpellCastEvent{match.caster_player_id, match.spell_name, center, match.direction});
    return true;
}

void GameApp::UpdateHealingFields() {
    auto& fields = state_.healing_fields;
    fields.erase(std::remove_if(fields.begin(), fields.end(), [&](const HealingField& field) {
        return state_.match.elapsed_seconds - field.cast.start_seconds >= HealingField::kVisualDuration;
    }), fields.end());
    for (auto& field : fields) {
        if (state_.match.elapsed_seconds - field.cast.start_seconds >= HealingField::kDuration) continue;
        for (auto& player : state_.players) {
            if (!player.alive || player.team != field.cast.team || !field.Contains(player.pos, state_.map.cell_size))
                continue;
            auto& ids = field.recipients;
            if (std::find(ids.begin(), ids.end(), player.id) != ids.end()) continue;
            ids.push_back(player.id);
            AddRegenerationStatus(player, Constants::kPotionSmallRegenDurationSeconds,
                                  Constants::kPotionSmallRegenPerSecond / 3.0f);
        }
    }
}

void HealingField::GeneratePillars(float tile) {
    constexpr int count = 36;
    std::mt19937 rng(cast.id);
    const auto random = [&]() { return static_cast<float>(rng() >> 8) / 16777216.0f; };
    const Vector2 axis = FieldAxis(cast);
    const Vector2 normal{-axis.y, axis.x};
    pillars.clear();
    pillars.reserve(count);
    // Best-candidate sampling approximates farthest-point placement once per visible cast.
    for (int i = 0; i < count; ++i) {
        Vector2 best{};
        float best_distance = -1;
        for (int j = 0; j < 12; ++j) {
            const float along = (2 * random() - 1) * kHalfLength * tile;
            const float across = (random() - 0.5f) * tile;
            const auto point = Vector2Add(cast.center, Vector2Add(Vector2Scale(axis, along), Vector2Scale(normal, across)));
            float nearest = 16 * tile * tile;
            for (const auto& other : pillars) {
                nearest = std::min(nearest, Vector2DistanceSqr(point, other.base));
            }
            if (nearest > best_distance) {
                best_distance = nearest;
                best = point;
            }
        }
        // Stagger the 13-frame cycle evenly so the stalks never all recede together.
        const float offset = kPillarCycle * ((i * 13) % count + random()) / count;
        // Finish the cycle already in progress when healing stops, without starting another.
        const float end_age = std::ceil((kDuration + offset) / kPillarCycle) * kPillarCycle - offset;
        pillars.push_back({best, 0.8f + 0.6f * random(), 0.85f + 0.3f * random(),
                           2 * PI * random(), offset, end_age});
    }
}

void HealingField::DrawGlow(float tile, float age) const {
    const float fade = std::clamp(std::min(age, kDuration - age) / 0.3f, 0.0f, 1.0f);
    if (fade <= 0) return;
    // Three gentle pulses over the active field, synchronized to the cast.
    const float intensity = fade * (1.0f + 0.15f * std::sin(2 * PI * 3 * age / kDuration));
    // Interpolate the pillar green across the footprint and a soft fringe outside it.
    constexpr float x[] = {-kHalfLength - 0.8f, -kHalfLength, 0, kHalfLength, kHalfLength + 0.8f};
    constexpr float y[] = {-1.3f, -0.5f, 0, 0.5f, 1.3f};
    constexpr float falloff[] = {0, 0.6f, 1, 0.6f, 0};
    const auto color = [&](int i, int j) {
        return Color{100, 219, 124, static_cast<unsigned char>(36 * intensity * falloff[i] * falloff[j])};
    };
    rlPushMatrix();
    rlTranslatef(cast.center.x, cast.center.y, 0);
    rlRotatef(cast.descending ? 45.0f : -45.0f, 0, 0, 1);
    rlScalef(tile, tile, 1);
    // Add light without changing the world render target's alpha.
    rlSetBlendFactorsSeparate(RL_SRC_ALPHA, RL_ONE, RL_ZERO, RL_ONE, RL_FUNC_ADD, RL_FUNC_ADD);
    BeginBlendMode(BLEND_CUSTOM_SEPARATE);
    for (int j = 0; j < 4; ++j) {
        for (int i = 0; i < 4; ++i) {
            DrawRectangleGradientEx({x[i], y[j], x[i + 1] - x[i], y[j + 1] - y[j]},
                                    color(i, j), color(i, j + 1), color(i + 1, j + 1), color(i + 1, j));
        }
    }
    EndBlendMode();
    rlPopMatrix();
}

void GameApp::RenderHealingPillar(const HealingPillar& pillar, float age) {
    static const std::string animation = "healing_field_pillar";
    const auto src = sprite_metadata_.GetFrame(animation, "default", age + pillar.animation_offset);
    const auto& texture = sprite_metadata_.GetTexture();
    const float growth = std::clamp(age / 0.24f, 0.0f, 1.0f);
    const float height = src.height * 0.5f * pillar.height_scale;
    if (height * growth < 0.5f) return;
    // Sample a fixed curve along the full stalk. Growth scales it around the base.
    const float spatial_frequency = 0.28f * pillar.frequency;
    const float u0 = (src.x + src.width * 0.5f - 4) / texture.width;
    const float u1 = (src.x + src.width * 0.5f + 4) / texture.width;
    rlSetTexture(texture.id);
    rlBegin(RL_QUADS);
    rlColor4ub(255, 255, 255, 255);
    constexpr int strips = 8;
    Vector2 prev = pillar.base;
    float v = (src.y + src.height * 0.5f) / texture.height;
    for (int i = 1; i <= strips; ++i) {
        const float t = static_cast<float>(i) / strips;
        const float h = height * t;
        const float bend = 3.5f * t * std::sin(pillar.phase - h * spatial_frequency);
        const Vector2 next{pillar.base.x + bend * growth, pillar.base.y - h * growth};
        const float next_v = (src.y + src.height * 0.5f * (1 - t)) / texture.height;
        rlTexCoord2f(u0, next_v); rlVertex2f(next.x - 4, next.y);
        rlTexCoord2f(u0, v);      rlVertex2f(prev.x - 4, prev.y);
        rlTexCoord2f(u1, v);      rlVertex2f(prev.x + 4, prev.y);
        rlTexCoord2f(u1, next_v); rlVertex2f(next.x + 4, next.y);
        prev = next;
        v = next_v;
    }
    rlEnd();
    rlSetTexture(0);
}
