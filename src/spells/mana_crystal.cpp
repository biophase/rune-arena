#include "core/game_app.h"

#include <algorithm>
#include <cmath>

#include <raymath.h>

namespace {
// mana_crystal_born has 50 ms cels. The flash is frame 6 and the
// first clearly visible facets appear on frame 9 (one-based).
constexpr float kConvergenceSeconds = 0.25f;
constexpr float kCrystallizeSeconds = 0.40f;
// Separate the first crack from the burst so clients missing the first
// destruction frames can still hear the glass break as the shards fly.
constexpr float kShatterSeconds = 0.15f;

bool IsCrystalAura(const StatusEffectInstance& effect) {
    return effect.type == StatusEffectType::ManaCrystal;
}

float CrystalPhase(int id) {
    return (id % 127) * 0.618034f;
}
}  // namespace

bool GameApp::CastManaCrystal(const SpellRuntimeMatch& match) {
    const int id = SpawnObjectInstanceAtCell(Constants::kManaCrystalId, match.cast_origin);
    auto* crystal = FindMapObjectById(id);
    if (!crystal) return false;

    crystal->owner_player_id = match.caster_player_id;
    crystal->owner_team = match.caster_team;
    crystal->state = MapObjectState::Spawning;
    crystal->collision_enabled = false;
    event_queue_.Push(SpellCastEvent{match.caster_player_id, match.spell_name,
                                    CellToWorldCenter(match.cast_origin), match.direction});
    return true;
}

GameApp::CrystalCue GameApp::AdvanceCrystalCue(const MapObjectInstance& crystal, CrystalCue& last) {
    // Sample the same replicated clock as the sprite. A client can skip
    // a few frames or see a small correction back across an audio cue.
    CrystalCue cue = CrystalCue::Start;
    float onset = 0.0f;
    if (crystal.state == MapObjectState::Active) {
        last = std::max(last, CrystalCue::Form);
        return CrystalCue::None;
    }
    if (crystal.state == MapObjectState::Dying) {
        if (crystal.state_time >= kShatterSeconds) {
            cue = CrystalCue::Shatter;
            onset = kShatterSeconds;
        } else {
            cue = CrystalCue::Crack;
        }
    } else if (crystal.state_time >= kCrystallizeSeconds) {
        cue = CrystalCue::Form;
        onset = kCrystallizeSeconds;
    } else if (crystal.state_time >= kConvergenceSeconds) {
        cue = CrystalCue::Merge;
        onset = kConvergenceSeconds;
    }
    if (cue <= last) return CrystalCue::None;
    last = cue;
    // Late joins should hear the current phase without a backlog of old sounds.
    return crystal.state_time - onset <= 0.125f ? cue : CrystalCue::None;
}

void GameApp::UpdateManaCrystalAudio(float dt) {
    UpdateObjectAudioLoop(mana_crystal_loop_, mana_crystal_indices_, Constants::kManaCrystalLoopVolume, dt);
    if (app_screen_ != AppScreen::InMatch) {
        for (const auto* clip : {&sfx_mana_crystal_start_, &sfx_mana_crystal_merge_, &sfx_mana_crystal_form_,
                                 &sfx_mana_crystal_crack_, &sfx_mana_crystal_shatter_}) {
            if (clip->loaded && IsSoundPlaying(clip->sound)) StopSound(clip->sound);
        }
        mana_crystal_cues_.clear();
        return;
    }
    for (size_t index : mana_crystal_indices_) {
        const auto& crystal = state_.map_objects[index];
        if (!crystal.alive) continue;
        const auto cue = AdvanceCrystalCue(crystal, mana_crystal_cues_[crystal.id]);
        const auto play = [&](const LoadedSfx& clip) {
            PlaySfxIfVisible(clip.sound, clip.loaded, CellToWorldCenter(crystal.cell));
        };
        switch (cue) {
            case CrystalCue::Start: play(sfx_mana_crystal_start_); break;
            case CrystalCue::Merge: play(sfx_mana_crystal_merge_); break;
            case CrystalCue::Form: play(sfx_mana_crystal_form_); break;
            case CrystalCue::Crack: play(sfx_mana_crystal_crack_); break;
            case CrystalCue::Shatter: play(sfx_mana_crystal_shatter_); break;
            case CrystalCue::None: break;
        }
    }
    if (mana_crystal_cues_.size() > mana_crystal_indices_.size()) {
        for (auto it = mana_crystal_cues_.begin(); it != mana_crystal_cues_.end();) {
            if (FindMapObjectById(it->first)) ++it;
            else it = mana_crystal_cues_.erase(it);
        }
    }
}

void GameApp::UpdateManaCrystalAuras() {
    const float radius = Constants::kManaCrystalRadiusTiles * state_.map.cell_size;
    for (Player& player : state_.players) {
        auto& effects = player.status_effects;
        auto aura = std::find_if(effects.begin(), effects.end(), IsCrystalAura);
        const MapObjectInstance* source = nullptr;
        if (player.alive) {
            for (size_t index : mana_crystal_indices_) {
                const auto& crystal = state_.map_objects[index];
                if (!crystal.alive || crystal.state != MapObjectState::Active || crystal.hp <= 0 ||
                    crystal.owner_team != player.team) continue;
                if (Vector2DistanceSqr(player.pos, CellToWorldCenter(crystal.cell)) <= radius * radius) {
                    source = &crystal;
                    break;
                }
            }
        }

        if (!source) {
            if (aura != effects.end()) effects.erase(aura);
            continue;
        }
        // A single untimed buff survives handoffs between overlapping fields.
        if (aura == effects.end()) {
            effects.emplace_back();
            aura = effects.end() - 1;
            aura->type = StatusEffectType::ManaCrystal;
            aura->is_buff = true;
            aura->source_active = true;
            aura->composite_effect_id = "mana_regen_effect";
        }
        aura->source_id = source->id;
        aura->source_owner_player_id = source->owner_player_id;
    }
}

void GameApp::RenderManaCrystalAura(const MapObjectInstance& object) {
    static const std::string mote = "mana_crystal_mote";
    int frames = 0;
    float fps = 0;
    if (!sprite_metadata_.GetAnimationStats(mote, "default", frames, fps)) return;
    const Vector2 center = CellToWorldCenter(object.cell);
    const float radius = Constants::kManaCrystalRadiusTiles * state_.map.cell_size;
    const float t = render_time_seconds_ + CrystalPhase(object.id);
    // Keep the outside ring at the actual buff boundary. The more widely
    // scattered motes inside it rise and fade in place. No particle simulation.
    constexpr int rim = 28;
    constexpr int interior = 10;
    for (int i = 0; i < rim + interior; ++i) {
        const bool edge = i < rim;
        const float phase = std::fmod(t * (edge ? 0.62f : 0.8f) + i * 0.381966f, 1.0f);
        const float angle = edge ? 2 * PI * i / rim + 0.035f * t : i * 2.4f + 0.09f * t;
        const float distance = radius * (edge ? 1.0f : 0.30f + 0.055f * (i - rim));
        const float x = std::round(center.x + distance * std::cos(angle));
        const float y = std::round(center.y + distance * std::sin(angle) - (edge ? 0.f : 11.f * phase));
        const auto frame = sprite_metadata_.GetFrameByIndex(mote, "default", static_cast<int>(phase * frames));
        DrawTextureRec(sprite_metadata_.GetTexture(), {frame.x + 12, frame.y + 12, 8, 8}, {x - 4, y - 4}, WHITE);
    }
}

void GameApp::RenderManaCrystalEffects(const MapObjectInstance& object, Rectangle dst, int max_hp,
                                      const OccluderReveals& reveals) {
    const Vector2 center = CellToWorldCenter(object.cell);
    if (object.state == MapObjectState::Spawning && object.state_time < kConvergenceSeconds) {
        // The layout is always vertical. Clients reconstruct both paths from
        // the replicated Catalyst cell and birth clock, even after a late join.
        const Rectangle frame = sprite_metadata_.GetFrame("water_rune_object", "default", object.state_time);
        // Bias the rush toward contact. Scale the shutter velocity by
        // the derivative of the same quadratic clock.
        const float t = object.state_time / kConvergenceSeconds;
        for (int dy : {-1, 1}) {
            const auto start = CellToWorldCenter({object.cell.x, object.cell.y + dy});
            const auto sample = SampleSpriteTeleport(start, center, object.state_time * t, kConvergenceSeconds);
            teleport_renderer_.DrawLayer(sprite_metadata_.GetTexture(), frame,
                                         {sample.center.x, sample.center.y, frame.width, frame.height},
                                         {frame.width * 0.5f, frame.height * 0.5f}, 0,
                                         Vector2Scale(sample.velocity, 2.0f * t), t * t * t);
        }
    }
    if (object.state != MapObjectState::Active) return;

    // Independent short discharges with long gaps and staggered clocks.
    // Every pool arc has its own point of contact and surface ripple.
    static const std::string pool[] = {"mana_crystal_pool_arc_1", "mana_crystal_pool_arc_2",
                                       "mana_crystal_pool_arc_3", "mana_crystal_pool_arc_4"};
    static const std::string charge[] = {"mana_crystal_charge_arc_1", "mana_crystal_charge_arc_2",
                                         "mana_crystal_charge_arc_3", "mana_crystal_charge_arc_4"};
    const auto discharge = [&](const std::string (&clips)[4], float time, float interval) {
        const float age = std::fmod(time, interval);
        const auto& clip = clips[static_cast<int>(time / interval) % 4];
        int frames = 0;
        float fps = 0;
        if (!sprite_metadata_tall_.GetAnimationStats(clip, "default", frames, fps) || age * fps >= frames) return;
        const auto frame = sprite_metadata_tall_.GetFrame(clip, "default", age);
        const auto texture = sprite_metadata_tall_.GetTexture();
        if (!DrawMaskedOccluder(dst, texture, frame, reveals)) {
            DrawTexturePro(texture, frame, dst, {0, 0}, 0.f, WHITE);
        }
    };
    const float t = render_time_seconds_ + CrystalPhase(object.id);
    discharge(pool, t, 1.83f);
    discharge(charge, t + 0.37f, 1.21f);

    if (object.hp > 0 && object.hp < max_hp) {
        DrawRectangleRec({dst.x, dst.y - 5, dst.width, 4}, Color{26, 29, 34, 235});
        const float width = std::ceil((dst.width - 2) * object.hp / max_hp);
        const Color color = object.owner_team == Constants::kTeamRed ? Color{242, 119, 105, 255}
                                                                    : Color{99, 185, 241, 255};
        DrawRectangleRec({dst.x + 1, dst.y - 4, width, 2}, color);
    }
}
