#include "core/game_app.h"

#include <algorithm>
#include <cmath>

#include <raymath.h>

#include "render/spell_glow.h"

namespace {
constexpr char kSheet[] = "staff_magic";
constexpr float kPopLife = .25f;

void DrawCel(const ModularCharacterAsset& sheet, const char* name, Vector2 center, float age, Color color) {
    const auto* texture = sheet.GetLayerTexture(kSheet);
    if (!texture) return;
    auto frame = sheet.GetFrame(kSheet, name, age);
    // The small sprites share a 64-pixel canvas with the crescent.
    frame.x += 24;
    frame.y += 24;
    frame.width = frame.height = 16;
    DrawTextureRec(*texture, frame, {std::round(center.x) - 8, std::round(center.y) - 8}, color);
}

void Light(Vector2 point, float radius, Color tint, float strength) {
    spell_glow::Begin();
    DrawCircleGradient(int(std::round(point.x)), int(std::round(point.y)), radius, Fade(tint, strength), Fade(tint, 0));
    EndBlendMode();
}

// Tiny bursts shed along the flight and one more distinct burst on impact.
// Integrating the initial horizontal/vertical velocity gives v(0) = v_orb,
// then drag stops the ring while the individual droplets fall. No per-mote
// simulation, network events or allocations are needed.
void DrawPop(const ModularCharacterAsset& sheet, const StaffOrb& orb, Color color,
             float birth, float elapsed, int seed, bool impact) {
    if (elapsed < 0 || elapsed >= kPopLife) return;
    const float t = elapsed / kPopLife;
    constexpr float drag = 38.f;
    const float drift = (1.f - std::exp(-drag * elapsed)) / drag;
    const Vector2 center = Vector2Add(orb.Position(birth), Vector2Scale(orb.direction, StaffOrb::kSpeed * drift));
    const float expansion = 1.f - std::exp(-16.f * elapsed);
    const int count = impact ? 17 : 8;
    const float start = float(seed % 64) * 2.4f;
    const Color light = ColorBrightness(color, .60f);
    if (elapsed < .06f) DrawCel(sheet, "staff_pop", center, elapsed, Fade(light, impact ? .84f : .30f));
    for (int i = 0; i < count; ++i) {
        const int variant = (i * 13 + seed) % 7;
        const float life = .65f + .055f * variant;
        if (t > life) continue;
        const float radians = start + (2.f * PI / count) * i;
        const float radius = StaffOrb::kRadius + expansion * (impact ? 3.f + variant : 1.f + .33f * variant);
        const float x = center.x + std::cos(radians) * radius;
        const float y = center.y + std::sin(radians) * radius + (10.f + variant) * t * t;
        const float alpha = (impact ? .95f : .68f) * std::min(1.f, (life - t) * 3.f);
        const int size = variant == 4 && t < .55f ? 2 : 1;
        DrawRectangle(int(std::round(x)), int(std::round(y)), size, size, Fade(i % 3 ? color : light, alpha));
    }
}
}  // namespace

Color GameApp::StaffColor(RuneType element) const {
    const char* border;
    switch (element) {
        case RuneType::Fire: border = "fire_rune_border"; break;
        case RuneType::Water: border = "water_rune_border"; break;
        case RuneType::Earth: border = "earth_rune_border"; break;
        case RuneType::Arcane: border = "arcane_rune_border"; break;
        default: return {210, 210, 210, 255};
    }
    const Color ink = sprite_metadata_.RuneBorderColor(border);
    // Preserve the sampled hue while letting the brightest rim reach full value.
    const int peak = std::max({1, int(ink.r), int(ink.g), int(ink.b)});
    const auto channel = [peak](int c) { return static_cast<unsigned char>(c * 255 / peak); };
    return {channel(ink.r), channel(ink.g), channel(ink.b), 255};
}

void GameApp::RenderStaffWave(int owner_id, Vector2 pivot, float rotation, float seconds) const {
    const auto* texture = modular_player_asset_.GetLayerTexture(kSheet);
    if (!texture) return;
    RuneType element = RuneType::None;
    for (const auto& orb : state_.staff_orbs) {
        if (orb.owner_player_id == owner_id && orb.age <= StaffOrb::kWaveSeconds) {
            element = orb.element;
            break;
        }
    }
    const auto frame = modular_player_asset_.GetFrame(kSheet, "staff_wave", seconds);
    const float size = frame.width * Constants::kPlayerVisualScale;
    DrawTexturePro(*texture, frame, {pivot.x, pivot.y, size, size}, {0, size * .5f}, rotation, StaffColor(element));
}

void GameApp::RenderStaffOrb(const StaffOrb& orb) const {
    if (orb.impact == StaffOrb::Impact::IgniteObject) {
        if (const auto* target = FindMapObjectById(orb.target_id)) RenderStaffBurn(CellToWorldCenter(target->cell), target->id);
    }
    const float since_snapshot = GetVisualSimulationTimeSeconds() - state_.match.elapsed_seconds;
    const float lag = IsSimulationHost() ? 0.f :
        std::clamp(Constants::kNetworkSnapshotIntervalSeconds - since_snapshot, 0.f, Constants::kNetworkSnapshotIntervalSeconds);
    const float age = std::max(0.f, orb.age - lag);
    if (orb.impact_age >= 0 && age - orb.impact_age >= kPopLife) return;
    const auto tint = StaffColor(orb.element);
    constexpr float step = .06f;
    const float flight = orb.impact_age < 0 ? age : std::min(age, orb.impact_age);
    for (int i = int(flight / step); i >= 1 && age - i * step < kPopLife; --i) {
        DrawPop(modular_player_asset_, orb, tint, i * step, age - i * step, (orb.id % 64) + i, false);
    }
    if (orb.impact_age >= 0 && age >= orb.impact_age) {
        DrawPop(modular_player_asset_, orb, tint, orb.impact_age, age - orb.impact_age, orb.id, true);
        return;
    }
    const auto center = orb.Position(age);
    Light(center, 16, tint, .28f);
    DrawCel(modular_player_asset_, "staff_orb", center, age, tint);
    DrawCel(modular_player_asset_, "staff_glass", center, age, WHITE);
}

void GameApp::RenderStaffBurn(Vector2 position, int id, float opacity) const {
    const float time = render_time_seconds_ + .3f * (id % 17);
    Light({position.x, position.y + 4}, 19, {255, 82, 12, 255}, opacity * (.26f + .06f * std::sin(time * 16)));
    for (int i = 0; i < 3; ++i) {
        const float phase = time + i * .17f;
        const Vector2 base{position.x + (i - 1) * 6.f, position.y + (i == 1 ? 9.f : 5.f)};
        DrawCel(modular_player_asset_, "staff_flame", base, phase, Fade(WHITE, opacity * .88f));
        const float t = std::fmod(phase * 2.3f, 1.f);
        const Vector2 ember{base.x + 2.5f * std::sin(phase * 10.f), base.y - 3 - t * 16.f};
        DrawPixelV(ember, Fade({255, 194, 50, 255}, opacity * (1.f - t)));
    }
}

void GameApp::RenderStaffShine(int player_id, Vector2 position, const Texture2D& texture,
                              Rectangle source, Rectangle destination, Vector2 origin, float rotation) const {
    using Impact = StaffOrb::Impact;
    const StaffOrb* latest = nullptr;
    float elapsed = .35f;
    for (const auto& orb : state_.staff_orbs) {
        if (orb.target_id != player_id || (orb.impact != Impact::Heal && orb.impact != Impact::RestoreMana)) continue;
        if (orb.age - orb.impact_age < elapsed) {
            latest = &orb;
            elapsed = orb.age - orb.impact_age;
        }
    }
    if (!latest) return;
    const Color color = latest->impact == Impact::Heal ? Color{88, 255, 121, 255} : Color{51, 184, 255, 255};
    const float t = elapsed / .35f;
    if (staff_shine_frame_loc_ >= 0) {
        const Vector4 frame{(source.x + source.width * .5f) / texture.width,
                            (source.y + source.height * .5f) / texture.height,
                            float(texture.width), float(texture.height)};
        SetShaderValue(staff_shine_shader_, staff_shine_frame_loc_, &frame, SHADER_UNIFORM_VEC4);
        BeginShaderMode(staff_shine_shader_);
        DrawTexturePro(texture, source, destination, origin, rotation, Fade(color, t));
        EndShaderMode();
    }
    const Vector2 glint{position.x + 9, position.y + 10 - 28 * t};
    DrawCel(modular_player_asset_, "staff_spark", glint, elapsed, ColorBrightness(color, .57f));
}
