#include "core/game_app.h"

#include <algorithm>
#include <cmath>

#include <raymath.h>

namespace {
constexpr float kPitch = 32.f / 3.f;  // Three slats per tile.
constexpr float kRollingSpeed = 4.5f * kPitch;
constexpr float kTrailInterval = .08f;
constexpr float kTrailLife = .27f;

float Smooth(float t) {
    t = std::clamp(t, 0.f, 1.f);
    return t * t * (3.f - 2.f * t);
}

float Phase(float time) { return time - std::floor(time); }
}  // namespace

void GameApp::RenderRollingBands() const {
    const auto& sheet = sprite_metadata_;
    if (!sheet.HasAnimation("rolling_band_stone")) return;
    const auto view = GetCameraWorldCullRect(36);
    const float now = GetVisualSimulationTimeSeconds();
    const float tile = state_.map.cell_size;
    for (const auto& band : state_.rolling_bands) {
        const float age = now - band.start_seconds;
        if (age < 0 || age >= RollingBand::kDuration + RollingBand::kRetract) continue;
        const Vector2 axis = band.Axis();
        const Vector2 origin = Vector2Subtract(CellToWorldCenter(band.start), Vector2Scale(axis, tile * .5f));
        const auto at = [&](float distance, float side = 0.f) {
            return Vector2{std::round(origin.x + axis.x * distance - axis.y * side),
                           std::round(origin.y + axis.y * distance + axis.x * side)};
        };
        const float length = band.tiles * tile;
        const auto end = at(length);
        if (!CheckCollisionRecs(view, {std::min(origin.x, end.x) - 16.f, std::min(origin.y, end.y) - 16.f,
                                       std::abs(end.x - origin.x) + 32, std::abs(end.y - origin.y) + 32})) continue;

        const auto& texture = sheet.GetTeamTexture(band.team);
        const float impact = age - band.ImpactAge();
        const float retract = Smooth((age - RollingBand::kDuration) / RollingBand::kRetract);
        const float back = std::round(length * retract);
        const float front = std::round(band.UnrolledTiles(age) * tile);
        const float rise = Smooth(age / RollingBand::kRise);
        const float fade = std::min(rise, Smooth((length - back) / 16.f));
        const bool reverse = axis.x + axis.y < 0;
        const float angle = axis.y == 0 ? 0.f : 90.f;
        const auto draw = [&](Rectangle src, Vector2 center, float width, Color tint, bool flip = false) {
            // Light the top and left bevels consistently when the belt reverses.
            if (flip) src.width = -src.width;
            if (axis.y != 0) src.height = -src.height;
            DrawTexturePro(texture, src, {center.x, center.y, width, 32}, {width * .5f, 16}, angle, tint);
        };

        // Under the stones a narrow fault opens only as far as the leading edge.
        const Rectangle bed = sheet.GetFrame("rolling_band_bed", "default", 0);
        for (float x = back; x < front; x += tile) {
            Rectangle strip = bed;
            strip.width = std::min(tile, front - x);
            draw(strip, at(x + strip.width * .5f), strip.width, Fade(WHITE, fade), reverse);
        }
        const float mouth = std::min(4.0f, .5f * (front - back));
        draw(sheet.GetFrame("rolling_band_vent", "default", age), at(back + mouth), 32, Fade(WHITE, fade), reverse);
        if (front - back > 7)
            draw(sheet.GetFrame("rolling_band_vent", "default", age + .18f), at(front - mouth), 32,
                 Fade(WHITE, fade), !reverse);

        // A single chain advances with its tip during deployment. New stones
        // rise through the near seam and turn down at the far one. At expiry
        // the trailing end catches up, feeding all remaining plates forward.
        const float travel = front + back + std::max(0.f, impact) * kRollingSpeed;
        const float lift = impact < 0 ? 13.f * std::sin(PI * front / length) : 0;
        const int first = int(std::floor((travel - front) / kPitch));
        const int last = int(std::floor((travel - back) / kPitch));
        for (int i = last; i >= first; --i) {
            const float x = travel - (i + .5f) * kPitch;
            const float edge = std::min(x - back, front - x);
            if (edge < 0) continue;
            const bool emerging = x - back < 9;
            const bool sinking = !emerging && front - x < 9 && impact > -.035f;
            const float height = lift * Smooth(1 - (front - x - .5f * kPitch) / 42.f);
            auto center = at(x);
            center.y -= std::round(height);
            const auto tag = emerging ? "rolling_band_rise" : sinking ? "rolling_band_fall" : "rolling_band_stone";
            const Rectangle plate = sheet.GetFrameByIndex(tag, "default", i % 6);
            const float alpha = fade * Smooth((edge + 1) / 5.f);
            draw(plate, center, 32, Fade(WHITE, alpha), reverse && (emerging || sinking));
        }

        // Stable per-cast phases keep the sparse sparks independent of frame rate.
        for (int i = 0; i < 2 * band.tiles + 6; ++i) {
            const float t = Phase(age * (.86f + .07f * (i % 5)) + i * .618f + (band.id % 37) * .17f);
            if (t >= .60f) continue;
            const bool lip = i < 6;
            const float x = lip ? (i % 2 ? back + 1 : front - 1) : (i - 5.5f) * tile * .5f;
            if (!lip && (x < back || x > front)) continue;
            const float side = lip ? (i / 2 - 1) * 10.f : (i % 2 ? 14.f : -14.f);
            auto point = at(x, side);
            point.y -= std::round(t * 19);
            point.x += std::round(3 * std::sin(6 * t + i));
            const auto mote = sheet.GetFrame("rolling_band_mote", "default", t * .92f);
            DrawTexturePro(texture, mote, {point.x, point.y, 32, 32}, {16, 16}, 0, Fade(WHITE, fade * .88f));
        }
        if (impact >= 0 && impact < .8f) {
            const auto point = at(length - 4);
            DrawTexturePro(texture, sheet.GetFrame("arcane_puff", "default", impact),
                           {point.x, point.y, 32, 32}, {16, 16}, 0, WHITE);
        }
    }
}

// Sample the rendered pose, including multiplayer interpolation. A turn leaves
// its previous silhouettes along the actual path instead of pivoting the trail.
void GameApp::UpdateRollingBandTrails() {
    if (state_.rolling_bands.empty() && band_trails_.empty()) return;
    for (auto it = band_trails_.begin(); it != band_trails_.end();) {
        auto& samples = it->second;
        while (!samples.empty() && render_time_seconds_ - samples.front().time >= kTrailLife) samples.pop_front();
        if (samples.empty()) it = band_trails_.erase(it);
        else ++it;
    }
    const int viewer_team = state_.LocalTeam();
    for (const auto& player : state_.players) {
        if (!player.alive || player.NotVisibleTo(viewer_team) ||
            player.mastery_strike == MasteryAction::SwordDash || IsPlayerBeingPulled(player.id)) {
            band_trails_.erase(player.id);
            continue;
        }
        if (!player.riding_band) continue;
        auto& samples = band_trails_[player.id];
        const Vector2 position = GetRenderPlayerPosition(player.id);
        if (!samples.empty()) {
            const float distance = Vector2Distance(position, samples.back().position);
            if (distance < 9.f || render_time_seconds_ - samples.back().time < kTrailInterval) continue;
            if (distance > 44.f) samples.clear();
        }
        const auto tag = ResolvePlayerModularTag(player);
        if (!modular_player_asset_.HasTag("main", tag)) continue;
        const auto frame = modular_player_asset_.GetFrame("main", tag, ResolvePlayerModularTime(player));
        samples.push_back({render_time_seconds_, position, frame, GetPlayerAttackVisualRotationDegrees(player)});
    }
}

void GameApp::RenderRollingBandTrail(const Player& player, Vector2 position) const {
    const auto it = band_trails_.find(player.id);
    if (it == band_trails_.end()) return;
    const auto* texture = modular_player_asset_.GetLayerTexture("main", player.team);
    if (!texture) return;
    if (band_trail_shader_.id) BeginShaderMode(band_trail_shader_);
    const float opacity = player.OpacityTo(state_.LocalTeam()) / 255.f;
    for (const auto& sample : it->second) {
        const float distance = Vector2Distance(sample.position, position);
        if (distance < 2.f || distance > 96.f) continue;
        const float t = std::clamp((render_time_seconds_ - sample.time) / kTrailLife, 0.f, 1.f);
        Color color = ColorLerp({108, 57, 178, 226}, {189, 162, 240, 226}, t);
        color.a = static_cast<unsigned char>(226 * (1.f - Smooth(t)) * opacity);
        const auto rect = GetPlayerSpriteRect(sample.position);
        DrawTexturePro(*texture, sample.frame, {sample.position.x, sample.position.y, rect.width, rect.height},
                       {sample.position.x - rect.x, sample.position.y - rect.y}, sample.rotation, color);
    }
    if (band_trail_shader_.id) EndShaderMode();
}

void GameApp::UpdateRollingBandAudio(float dt) {
    LoopSources sources;
    if (app_screen_ != AppScreen::InMatch) {
        for (auto* sfx : {&sfx_band_unroll_, &sfx_band_impact_, &sfx_band_retract_}) {
            if (sfx->loaded && IsSoundPlaying(sfx->sound)) StopSound(sfx->sound);
        }
        band_cues_.clear();
    } else {
        const auto& bands = state_.rolling_bands;
        for (auto it = band_cues_.begin(); it != band_cues_.end();) {
            if (std::none_of(bands.begin(), bands.end(), [&](const auto& b) { return b.id == it->first; }))
                it = band_cues_.erase(it);
            else ++it;
        }
        const float now = GetVisualSimulationTimeSeconds();
        for (const auto& band : bands) {
            const float age = now - band.start_seconds;
            if (age < 0) continue;
            const auto start = CellToWorldCenter(band.start);
            const auto end = CellToWorldCenter(band.Cell(band.tiles - 1));
            const auto center = Vector2Lerp(start, end, .5f);
            const bool retract = age >= RollingBand::kDuration;
            const bool impact = age >= band.ImpactAge();
            const auto cue = retract ? BandCue::Retract : impact ? BandCue::Impact : BandCue::Unroll;
            auto& previous = band_cues_[band.id];
            if (cue > previous) {
                previous = cue;
                const float since = age - (retract ? RollingBand::kDuration : impact ? band.ImpactAge() : 0.f);
                if (since < .13f) {
                    const auto& clip = retract ? sfx_band_retract_ : impact ? sfx_band_impact_ : sfx_band_unroll_;
                    PlaySfxIfVisible(clip.sound, clip.loaded, retract ? center : impact ? end : start);
                }
            }
            if (impact && !retract) sources.Add(GetWorldToScreen2D(center, camera_));
        }
    }
    UpdateSpatialLoop(rolling_band_loop_, sources, Constants::kBandLoopVolume, dt, .12f);
}
