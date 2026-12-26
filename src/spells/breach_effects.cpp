#include "core/game_app.h"

#include <algorithm>
#include <cmath>

#include <raymath.h>

float GameApp::BreachVisualAge(const BreachCast& cast) const {
    if (IsSimulationHost()) return cast.age;
    // At full speed one snapshot interval is nearly a tile. Interpolate up
    // to the last swept position rather than overshooting a new impact.
    const float since_snapshot = GetVisualSimulationTimeSeconds() - state_.match.elapsed_seconds;
    const float lag = std::clamp(Constants::kNetworkSnapshotIntervalSeconds - since_snapshot,
                                 0.0f, Constants::kNetworkSnapshotIntervalSeconds);
    return std::max(0.0f, cast.age - lag);
}

void GameApp::UpdateBreachAudio(float dt) {
    LoopSources cruise, grind;
    float jet_pitch = 1;
    if (app_screen_ != AppScreen::InMatch) {
        for (auto* clip : {&sfx_breach_formation_, &sfx_breach_launch_}) {
            if (clip->loaded && IsSoundPlaying(clip->sound)) StopSound(clip->sound);
        }
        breach_cues_.clear();
    } else {
        for (auto it = breach_cues_.begin(); it != breach_cues_.end();) {
            const auto& drills = state_.breach_drills;
            if (std::none_of(drills.begin(), drills.end(), [&](const auto& d) { return d.cast.id == it->first; }))
                it = breach_cues_.erase(it);
            else
                ++it;
        }
        for (const auto& drill : state_.breach_drills) {
            const auto& cast = drill.cast;
            const float age = BreachVisualAge(cast);
            const bool launched = age >= BreachCast::kFormation;
            const auto cue = launched ? BreachCue::Launch : BreachCue::Formation;
            const Vector2 origin = CellToWorldCenter(cast.earth);
            auto& previous = breach_cues_[cast.id];
            if (cue > previous) {
                previous = cue;
                const auto& clip = launched ? sfx_breach_launch_ : sfx_breach_formation_;
                if (age - (launched ? BreachCast::kFormation : 0.0f) <= 0.12f)
                    PlaySfxIfVisible(clip.sound, clip.loaded, origin);
            }
            if (!launched || (cast.end_age >= 0 && age >= cast.end_age)) continue;
            const Vector2 tip = cast.Tip(origin, age, state_.map.cell_size);
            const bool drilling = cast.contact_age >= 0 && age >= cast.contact_age;
            const auto screen = GetWorldToScreen2D(tip, camera_);
            if (drilling) {
                grind.Add(screen);
            } else {
                const float previous_gain = cruise.target;
                cruise.Add(screen);
                if (cruise.target > previous_gain) {
                    const float speed = BreachCast::Speed(age - BreachCast::kFormation);
                    jet_pitch = .86f + .46f * speed / BreachCast::kTopSpeed;
                }
            }
        }
    }
    if (cruise.target > 0 && breach_cruise_.loaded) SetMusicPitch(breach_cruise_.stream, jet_pitch);
    UpdateSpatialLoop(breach_cruise_, cruise, Constants::kBreachCruiseVolume, dt, 0.035f);
    UpdateSpatialLoop(breach_grind_, grind, Constants::kBreachDrillVolume, dt, 0.050f);
}

void GameApp::RenderBreach(const BreachCast& cast) const {
    const auto& sprites = sprite_metadata_96x96_;
    const Texture2D texture = sprites.GetTexture();
    if (!texture.id || !sprites.HasAnimation("breach_drill")) return;
    const float age = BreachVisualAge(cast);
    const float flight = age - BreachCast::kFormation;
    const float tile = state_.map.cell_size;
    const Vector2 origin = CellToWorldCenter(cast.earth);
    const Vector2 axis = cast.Axis();
    const float angle = std::atan2(axis.y, axis.x) * RAD2DEG;
    // Keep the lit edge of the stone on the upper or left side of the bit.
    const auto lit = [&](Rectangle source) {
        if (axis.x < 0 || axis.y > 0) source.height = -source.height;
        return source;
    };
    const auto draw = [&](const char* tag, Vector2 center, float time) {
        const Rectangle src = lit(sprites.GetFrame(tag, "default", time));
        DrawTexturePro(texture, src, {center.x, center.y, 96, 96}, {48, 48}, angle, WHITE);
    };
    if (flight < 0) {
        // The glyphs stay upright as the stream and stone turn into the shot.
        const auto rune = [&](const char* tag, Vector2 center, float fade_at) {
            const float alpha = std::clamp((fade_at - age) / 0.085f, 0.0f, 1.0f);
            if (alpha <= 0) return;
            const auto source = sprite_metadata_.GetFrame(tag, "default", age);
            DrawTexturePro(sprite_metadata_.GetTexture(), source, {center.x, center.y, tile, tile},
                           {tile * 0.5f, tile * 0.5f}, 0, Fade(WHITE, alpha));
        };
        rune("fire_rune_object", Vector2Subtract(origin, Vector2Scale(axis, tile)), 0.27f);
        rune("earth_rune_object", origin, 0.22f);
        draw("breach_formation", origin, age);
        return;
    }

    // The ignition ring stays at the launch site, even on an immediate hit.
    if (flight < 0.32f) draw("breach_launch", origin, flight);
    const Vector2 tip = cast.Tip(origin, age, tile);
    const bool drilling = cast.contact_age >= 0 && age >= cast.contact_age;
    const float contact = drilling ? age - cast.contact_age : 0;
    const float depth = std::clamp(contact / BreachCast::kDrilling, 0.0f, 1.0f);
    // Bury the pointed end a pixel at a time. The remaining thread keeps
    // its original pitch and the chip spray stays at the impact point.
    const float buried = std::round(5 * std::min(contact * 6.0f, 1.0f) + 10 * depth);
    const float length = 2 * BreachCast::kNose - buried;
    const auto behind = [&](float distance) { return Vector2Subtract(tip, Vector2Scale(axis, distance)); };
    if (cast.end_age >= 0 && age >= cast.end_age) {
        const float elapsed = age - cast.end_age;
        if (elapsed < BreachCast::kBreakup) draw("breach_break", behind(length * 0.5f), elapsed);
        return;
    }

    const float speed = BreachCast::Speed(flight) / BreachCast::kTopSpeed;
    const float exhaust = drilling ? 12 + 3 * std::cos(contact * 42) : 13 + 42 * speed;
    const Vector2 nozzle = behind(length - 2);
    auto flame = sprites.GetFrame("breach_tail", "default", flight * 1.25f);
    flame.y += 24;
    flame.height = 48;
    DrawTexturePro(texture, lit(flame), {nozzle.x, nozzle.y, exhaust, 22}, {exhaust, 11}, angle, WHITE);

    auto bit = sprites.GetFrame("breach_drill", "default", flight * 1.6f + contact * 0.6f);
    bit.x += 48 - BreachCast::kNose - 2;
    bit.width = length + 2;
    DrawTexturePro(texture, lit(bit), {tip.x, tip.y, bit.width, bit.height}, {bit.width, 48}, angle, WHITE);
    if (drilling) draw("breach_spray", tip, contact);
}

void GameApp::RenderBreachDamage(const BreachCast& cast) const {
    if (cast.damage <= 0) return;
    float opacity = 1.f;
    if (cast.target == BreachCast::Target::Player) {
        const auto* target = FindPlayerById(cast.target_id);
        if (target) opacity = target->OpacityTo(state_.LocalTeam()) / 255.f;
        if (opacity == 0.f) return;
    }
    const float age = BreachVisualAge(cast);
    if (age < cast.contact_age) return;
    const float fade = cast.end_age < 0 ? 0 : std::clamp((age - cast.end_age) / BreachCast::kBreakup, 0.f, 1.f);
    const Vector2 tip = cast.Tip(CellToWorldCenter(cast.earth), age, state_.map.cell_size);
    // Keep the number next to the chips and clear of the target's health bar.
    const Vector2 offset = cast.Axis().x == 0 ? Vector2{22, -6} : Vector2{0, 15};
    const char* text = TextFormat("-%d", cast.damage);
    constexpr int size = Constants::kDamagePopupFontSize;
    const int x = int(std::round(tip.x + offset.x - MeasureText(text, size) * .5f));
    const int y = int(std::round(tip.y + offset.y - 7 * fade));
    DrawText(text, x, y + 1, size, Fade(Color{65, 26, 23, 255}, opacity * (1 - fade)));
    DrawText(text, x, y, size, Fade(Color{255, 104, 69, 255}, opacity * (1 - fade)));
}
