#pragma once
#include "ParticleSystemComponent.h"

namespace CrashOut
{
    struct ParticleEmitterFrame
    {
        ParticleVec3 position{};
        ParticleVec3 right{1, 0, 0}, up{0, 1, 0}, forward{0, 0, 1};
    };

    // Uses world-space particles and an emitter's orientation at spawn time.
    // No rendering, allocation per particle, or dependence on a camera.
    void AdvanceParticles(ParticleSystemComponent& emitter,
        const ParticleEmitterFrame& frame, float deltaTime, std::uint32_t seed);

    // Editor-only preview on an opted-in edit-scene component. Ignore Play
    // On Awake and replay completed finite effects. Disabling preview clears
    // transient simulation state, retaining the per-component editor checkbox.
    void AdvanceParticlePreview(ParticleSystemComponent& emitter,
        const ParticleEmitterFrame& frame, float deltaTime, std::uint32_t seed,
        bool previewEnabled = true);
}
