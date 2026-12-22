#pragma once

#include <raylib.h>
#include <string>

namespace water {
constexpr Vector3 defaultDrift{0.22f, -0.21f, 0.06f};
constexpr float studyPixelsPerWorldPixel = 5.0f;
constexpr float unitsPerWorldPixel = 10.0f * studyPixelsPerWorldPixel / 780.0f;
constexpr float defaultScale = 1.40f;

struct Settings {
    float updateFps = 60;  // Zero follows the display.
    float SampleTime(float seconds) const;
    float pixelSize = 6;
    float scale = defaultScale, randomness = 0.91f, sharpness = 4.91f, gain = 0.41f, logMix = 0.094f;
    float minClamp = 0.147f, bloomStrength = 0.81f, detail = 0.826f;
    Vector3 drift = defaultDrift;
    Vector3 base{0.015f, 0.486f, 0.442f}, caustic{0.115f, 0.471f, 0.406f};
    float textureMix = 1.0f;
    float noiseStrength = 0.052f, noiseSpacing = 1.80f, noiseRotation = 0.0f, noiseSpeed = 1.0f;
    float noiseTimeOffset = 0.0f;
    Vector3 driftOffset{};
    bool waves = false, bloom = true, half = false, shadowCaustics = true;
};

// Shared by the 3D study and the 2D terrain pass. Release before closing the GL context.
class Pipeline {
public:
    bool Reload(const std::string& directory, const std::string& vertexPath);
    void Release();
    bool Ready() const { return surface_.id != 0; }
    Texture2D BaseTile() const { return baseTile_; }
    bool MatchesFrame(float sampleTime, const Settings& cfg) const;
    // Before the surface pass the half-size bloom scratch target is free for shadow coverage.
    RenderTexture ShadowTarget(int w, int h) { Resize(w, h); return temp; }
    Shader Begin(int w, int h, const Settings& cfg, float time);
    void End(float strength, float blurScale = 1.0f);
    void Composite(int width, int height, float pixelSize, float strength, Vector2 noiseOrigin = {}) const;

private:
    float lastTime_ = -1;
    Settings lastSettings_{};
    Texture2D baseTile_{};
    Shader surface_{}, bloom_{}, composite_{};
    RenderTexture scene{}, glow{}, temp{};
    void Resize(int w, int h);
};
}  // namespace water
