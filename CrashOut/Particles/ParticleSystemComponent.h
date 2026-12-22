#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

class Texture;

namespace CrashOut
{
    // Plain data keeps simulation independent of Direct3D and easy to test.
    struct ParticleVec3
    {
        float x = 0, y = 0, z = 0;
        bool operator==(const ParticleVec3&) const = default;
    };

    struct ParticleColor
    {
        float r = 1, g = 1, b = 1, a = 1;
        bool operator==(const ParticleColor&) const = default;
    };

    enum class ParticleEmissionMode { Continuous, Burst, Pulsed };
    enum class ParticleSpawnShape { Point, Square, Sphere };
    enum class ParticleSizeCurve { Linear, EaseIn, EaseOut, SmoothStep, GrowAndShrink, PopInShrinkOut };

    struct ParticleSettings
    {
        static constexpr int MaxCapacity = 65536;
        bool enabled = true;
        bool playOnAwake = true;
        ParticleEmissionMode emissionMode = ParticleEmissionMode::Continuous;

        // Continuous emission settings (including the optional legacy start burst).
        bool loop = true;
        float duration = 1.0f; // Emission duration for non-looping emitters.
        int maxParticles = 1024;
        float emissionRate = 40.0f; // Particles per second.
        int burstCount = 0; // Extra particles when a continuous emitter starts.

        // Spawn shape (emitter-local space).
        ParticleSpawnShape spawnShape = ParticleSpawnShape::Point;
        ParticleVec3 spawnBoxExtents{1.0f, 0.0f, 1.0f}; // Half-extents for Square / Box (Y=0 = flat square).
        float spawnRadius = 1.0f; // Radius for Sphere.
        bool spawnOnSurface = false; // Spawn on the outer shell/edges instead of volume.

        // Burst emits one batch; Pulsed emits batches at a fixed interval.
        int burstSize = 32; // Particles per batch in Burst/Pulsed modes.
        float burstDelay = 0.0f; // Seconds before the first batch.
        float pulseInterval = 0.5f; // Seconds between batches.
        bool pulseLoop = true;
        int pulseCount = 4; // Total batches when pulseLoop is false.

        float lifetime = 1.5f;
        ParticleVec3 startVelocity{0, 2, 0}; // Emitter-local, units/sec.
        float velocitySpread = 1.0f; // Random +/- offset on each local axis.
        ParticleVec3 acceleration{0, -0.5f, 0}; // World-space, units/sec^2.
        float startSize = 0.18f; // Full billboard width in world units.
        float endSize = 0.45f;
        float sizeMultiplier = 1.0f; // Global scale multiplier.
        float sizeScaleX = 1.0f;     // Horizontal (width) multiplier.
        float sizeScaleY = 1.0f;     // Vertical (height) multiplier.
        ParticleSizeCurve sizeCurve = ParticleSizeCurve::Linear;
        bool randomSize = false;
        float randomSizeMin = 0.7f; // Per-particle random scale multiplier min.
        float randomSizeMax = 1.3f; // Per-particle random scale multiplier max.
        ParticleColor startColor{1, 0.75f, 0.3f, 1};
        ParticleColor endColor{1, 0.2f, 0.05f, 0};
        bool randomRotation = true;
        float startRotation = 0.0f;        // Degrees (used when randomRotation is false).
        float randomRotationMin = 0.0f;    // Degrees (used when randomRotation is true).
        float randomRotationMax = 360.0f;  // Degrees (used when randomRotation is true).
        float rotationSpeed = 0.0f;        // Degrees/sec spin speed.
        float rotationSpeedRandom = 0.0f;  // Degrees/sec random +/- spin variance.
        bool additive = false;
        std::string texturePath; // Assets-relative; empty = soft procedural disc.

        bool operator==(const ParticleSettings&) const = default;

        bool IsValid() const
        {
            auto range = [](float x, float lo, float hi) {
                return std::isfinite(x) && x >= lo && x <= hi;
            };
            auto vec = [&](ParticleVec3 x) {
                return range(x.x, -10000, 10000) && range(x.y, -10000, 10000) &&
                    range(x.z, -10000, 10000);
            };
            auto color = [&](ParticleColor c) {
                return range(c.r, 0, 1) && range(c.g, 0, 1) &&
                    range(c.b, 0, 1) && range(c.a, 0, 1);
            };
            return (emissionMode == ParticleEmissionMode::Continuous ||
                    emissionMode == ParticleEmissionMode::Burst ||
                    emissionMode == ParticleEmissionMode::Pulsed) &&
                (spawnShape == ParticleSpawnShape::Point ||
                 spawnShape == ParticleSpawnShape::Square ||
                 spawnShape == ParticleSpawnShape::Sphere) &&
                range(spawnBoxExtents.x, 0, 10000) &&
                range(spawnBoxExtents.y, 0, 10000) &&
                range(spawnBoxExtents.z, 0, 10000) &&
                range(spawnRadius, 0, 10000) &&
                maxParticles >= 1 && maxParticles <= MaxCapacity &&
                burstCount >= 0 && burstCount <= MaxCapacity &&
                burstSize >= 1 && burstSize <= MaxCapacity &&
                pulseCount >= 1 && pulseCount <= MaxCapacity &&
                range(burstDelay, 0, 3600) && range(pulseInterval, 0.01f, 3600) &&
                range(duration, 0.01f, 3600) && range(emissionRate, 0, 100000) &&
                range(lifetime, 0.01f, 3600) && vec(startVelocity) &&
                range(velocitySpread, 0, 10000) && vec(acceleration) &&
                range(startSize, 0, 10000) && range(endSize, 0, 10000) &&
                range(sizeMultiplier, 0, 100) &&
                range(sizeScaleX, 0, 100) && range(sizeScaleY, 0, 100) &&
                (sizeCurve == ParticleSizeCurve::Linear ||
                 sizeCurve == ParticleSizeCurve::EaseIn ||
                 sizeCurve == ParticleSizeCurve::EaseOut ||
                 sizeCurve == ParticleSizeCurve::SmoothStep ||
                 sizeCurve == ParticleSizeCurve::GrowAndShrink ||
                 sizeCurve == ParticleSizeCurve::PopInShrinkOut) &&
                range(randomSizeMin, 0, 100) && range(randomSizeMax, 0, 100) &&
                range(startRotation, -3600, 3600) &&
                range(randomRotationMin, -3600, 3600) &&
                range(randomRotationMax, -3600, 3600) &&
                range(rotationSpeed, -3600, 3600) &&
                range(rotationSpeedRandom, 0, 3600) &&
                color(startColor) && color(endColor);
        }
    };

    struct Particle
    {
        ParticleVec3 position, velocity;
        float age = 0, lifetime = 1, rotation = 0, angularVelocity = 0, sizeScale = 1.0f;
    };

    struct ParticleRuntime
    {
        std::vector<Particle> particles;
        double emissionRemainder = 0;
        double elapsed = 0;
        double nextBurstTime = 0;
        std::uint64_t emittedBursts = 0;
        int pendingBurst = 0;
        bool initialized = false, playing = false;
        ParticleEmissionMode activeMode = ParticleEmissionMode::Continuous;
        bool editorPreview = false; // Opt-in per edit-scene component; never serialized/copied.
        std::uint32_t randomState = 0;

        // Resolved lazily by the renderer. Failed loads use the default disc.
        std::string loadedTexturePath;
        std::shared_ptr<Texture> texture;

        // Authored settings are copied; transient particles/assets never are.
        ParticleRuntime() = default;
        ParticleRuntime(const ParticleRuntime&) {}
        ParticleRuntime& operator=(const ParticleRuntime& other)
        {
            if (this != &other) *this = ParticleRuntime{};
            return *this;
        }
        ParticleRuntime(ParticleRuntime&&) noexcept = default;
        ParticleRuntime& operator=(ParticleRuntime&&) noexcept = default;
    };
}

struct ParticleSystemComponent : CrashOut::ParticleSettings
{
    CrashOut::ParticleRuntime runtime;

    // Restart from an empty emitter, including its configured burst.
    void Play()
    {
        runtime.initialized = runtime.playing = true;
        runtime.particles.clear();
        runtime.elapsed = runtime.emissionRemainder = 0;
        runtime.nextBurstTime = std::clamp(burstDelay, 0.0f, 3600.0f);
        runtime.emittedBursts = 0;
        runtime.activeMode = emissionMode;
        runtime.pendingBurst = emissionMode == CrashOut::ParticleEmissionMode::Continuous
            ? std::clamp(burstCount, 0, MaxCapacity) : 0;
    }

    // Stop creating particles; existing ones finish naturally unless cleared.
    void Stop(bool clear = false)
    {
        runtime.initialized = true;
        runtime.playing = false;
        runtime.emissionRemainder = 0;
        runtime.pendingBurst = 0;
        if (clear) runtime.particles.clear();
    }

    // Add a one-shot burst on the next simulation update, even when stopped.
    void Emit(int count)
    {
        const int room = MaxCapacity - runtime.pendingBurst;
        runtime.pendingBurst += std::clamp(count, 0, room);
    }

    // Edit-mode preference only: switching it never changes authored settings.
    bool IsPreviewEnabled() const { return runtime.editorPreview; }
    void ResetPreviewSimulation()
    {
        const bool checked = runtime.editorPreview;
        runtime = CrashOut::ParticleRuntime{};
        runtime.editorPreview = checked;
    }
    void SetPreviewEnabled(bool enabled)
    {
        if (runtime.editorPreview == enabled) return;
        ResetPreviewSimulation();
        runtime.editorPreview = enabled;
    }

    bool IsPlaying() const { return runtime.playing; }
    std::size_t GetAliveCount() const { return runtime.particles.size(); }
};
