#include "core/game_app.h"
#include "render/spell_glow.h"

#include <algorithm>
#include <cmath>
#include <random>

#include <raymath.h>
#include <rlgl.h>

namespace {
constexpr float kDiagonal = 0.70710678f;
// Half the diagonal between adjacent cell centers, plus one tile at each end.
constexpr float kHalfLength = 1.0f + kDiagonal;
constexpr float kHealDuration = Constants::kPotionSmallRegenDurationSeconds;
constexpr float kHealPerSecond = HealingField::kTotalHeal / kHealDuration;
constexpr int kPillarCount = 36;

// Give every pillar a different time slot, independent of placement order.
int PhaseSlot(int index) {
    return (index * 13) % kPillarCount;
}

Vector2 FieldAxis(const HealingFieldCast& cast) {
    return {kDiagonal, cast.descending ? kDiagonal : -kDiagonal};
}
}  // namespace

HealingField HealingField::Between(Vector2 a, Vector2 b) {
    HealingField field;
    field.cast.center = Vector2Lerp(a, b, 0.5f);
    field.cast.descending = (a.x < b.x) == (a.y < b.y);
    return field;
}

bool HealingField::CanHeal(int player_id, int team, float now) const {
    return cast.team == team && now >= cast.start_seconds && now - cast.start_seconds < kDuration &&
           std::find(recipients.begin(), recipients.end(), player_id) == recipients.end();
}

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
    auto& field = state_.healing_fields.emplace_back(HealingField::Between(CellToWorldCenter(a), CellToWorldCenter(b)));
    field.cast.id = state_.next_entity_id++;
    field.cast.team = match.caster_team;
    field.cast.start_seconds = state_.match.elapsed_seconds;
    field.caster_id = match.caster_player_id;
    const auto center = field.cast.center;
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
        for (auto& player : state_.players) {
            if (!player.alive || !field.CanHeal(player.id, player.team, state_.match.elapsed_seconds) ||
                !field.Contains(player.pos, state_.map.cell_size)) continue;
            field.recipients.push_back(player.id);
            if (auto* stats = bot_director_.Stats(player.id)) {
                ++stats->field_buffs;
                if (field.caster_id != player.id) ++stats->allied_field_buffs;
            }
            auto& effect = AddRegenerationStatus(player, kHealDuration, kHealPerSecond);
            effect.source_id = field.cast.id;
            effect.source_owner_player_id = field.caster_id;
        }
    }
}

void HealingField::GeneratePillars(float tile) {
    std::mt19937 rng(cast.id);
    const auto random = [&]() { return static_cast<float>(rng() >> 8) / 16777216.0f; };
    const Vector2 axis = FieldAxis(cast);
    const Vector2 normal{-axis.y, axis.x};
    pillars.clear();
    pillars.reserve(kPillarCount);
    // Best-candidate sampling approximates farthest-point placement once per visible cast.
    for (int i = 0; i < kPillarCount; ++i) {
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
        const float offset = kPillarCycle * (PhaseSlot(i) + random()) / kPillarCount;
        // Finish the cycle already in progress when healing stops, without starting another.
        const float end_age = std::ceil((kDuration + offset) / kPillarCycle) * kPillarCycle - offset;
        pillars.push_back({best, 0.8f + 0.6f * random(), 0.85f + 0.3f * random(),
                           2 * PI * random(), offset, end_age});
    }
}

bool HealingField::UsesTeamColor(std::size_t index, float age) const {
    // Higher offsets restart first. Coloring every 13th start leaves two or
    // three of the 36 pillars accented, with no mid-animation color switches.
    constexpr int interval = 13;
    const int loop = static_cast<int>((age + pillars[index].animation_offset) / kPillarCycle);
    const int start = loop * kPillarCount + (kPillarCount - 1 - PhaseSlot(static_cast<int>(index)));
    return (start + cast.id % interval) % interval == 0;
}

void HealingField::DrawGlow(float tile, float age) const {
    const auto pulse = spell_glow::Sample(age, kDuration);
    if (pulse.alpha <= 0) return;
    // Keep the inner glow aligned with the healing area and pulse the fringe in tiles.
    const float fringe = 0.44f + 0.72f * pulse.intensity;
    const float x[] = {-kHalfLength - fringe, -kHalfLength, 0, kHalfLength, kHalfLength + fringe};
    const float y[] = {-0.5f - fringe, -0.5f, 0, 0.5f, 0.5f + fringe};
    constexpr float falloff[] = {0, 0.6f, 1, 0.6f, 0};
    const auto color = [&](int i, int j) {
        return Color{100, 219, 124, static_cast<unsigned char>(pulse.alpha * falloff[i] * falloff[j])};
    };
    rlPushMatrix();
    rlTranslatef(cast.center.x, cast.center.y, 0);
    rlRotatef(cast.descending ? 45.0f : -45.0f, 0, 0, 1);
    rlScalef(tile, tile, 1);
    spell_glow::Begin();
    for (int j = 0; j < 4; ++j) {
        for (int i = 0; i < 4; ++i) {
            DrawRectangleGradientEx({x[i], y[j], x[i + 1] - x[i], y[j + 1] - y[j]},
                                    color(i, j), color(i, j + 1), color(i + 1, j + 1), color(i + 1, j));
        }
    }
    EndBlendMode();
    rlPopMatrix();
}

void GameApp::RenderHealingPillar(const HealingField& field, std::size_t index, float age) {
    static const std::string original = "healing_field_pillar";
    static const std::string accent = "healing_field_pillar_team_color";
    const auto& pillar = field.pillars[index];
    const bool colored = field.UsesTeamColor(index, age) && sprite_metadata_.HasAnimation(accent);
    const auto src = sprite_metadata_.GetFrame(colored ? accent : original, "default", age + pillar.animation_offset);
    const auto& texture = colored ? sprite_metadata_.GetTeamTexture(field.cast.team) : sprite_metadata_.GetTexture();
    const float growth = std::clamp(age / 0.24f, 0.0f, 1.0f);
    const float height = src.height * 0.5f * pillar.height_scale;
    if (height * growth < 0.5f) return;
    // Sample a fixed curve along the full stalk. Growth scales it around the base.
    const float spatial_frequency = 0.28f * pillar.frequency;
    const float half_width = src.width * 0.5f;
    const float u0 = src.x / texture.width;
    const float u1 = (src.x + src.width) / texture.width;
    rlSetTexture(texture.id);
    rlBegin(RL_QUADS);
    rlColor4ub(255, 255, 255, 255);
    constexpr int strips = 8;
    // Draw the lower half as one flat quad up to the pivot (i = 0), then bend the stalk.
    Vector2 prev{pillar.base.x, pillar.base.y + height * growth};
    float v = (src.y + src.height) / texture.height;
    for (int i = 0; i <= strips; ++i) {
        const float t = static_cast<float>(i) / strips;
        const float h = height * t;
        const float bend = 3.5f * t * std::sin(pillar.phase - h * spatial_frequency);
        const Vector2 next{pillar.base.x + bend * growth, pillar.base.y - h * growth};
        const float next_v = (src.y + src.height * 0.5f * (1 - t)) / texture.height;
        rlTexCoord2f(u0, next_v); rlVertex2f(next.x - half_width, next.y);
        rlTexCoord2f(u0, v);      rlVertex2f(prev.x - half_width, prev.y);
        rlTexCoord2f(u1, v);      rlVertex2f(prev.x + half_width, prev.y);
        rlTexCoord2f(u1, next_v); rlVertex2f(next.x + half_width, next.y);
        prev = next;
        v = next_v;
    }
    rlEnd();
    rlSetTexture(0);
}
