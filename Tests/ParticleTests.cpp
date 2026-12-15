#include "TestSupport.h"
#include "Particles/ParticleSimulation.h"
#include "Particles/ParticleTexturePath.h"
#include "Ecs/Registry.h"
#include <cmath>
#include <iostream>
#include <limits>

using namespace CrashOut;

namespace
{
    bool Near(float a, float b) { return std::abs(a-b) < .0001f; }

    void Tick(ParticleSystemComponent& p, float dt, int count = 1)
    {
        for (int i = 0; i < count; ++i) AdvanceParticles(p, {}, dt, 123);
    }
}

int main()
{
    try
    {
        ParticleSystemComponent p;
        CHECK(p.IsValid());
        p.emissionRate = 20;
        p.lifetime = 5;
        p.startVelocity = {0, 0, 0};
        p.acceleration = {0, 0, 0};
        p.velocitySpread = 0;
        Tick(p, .125f, 4);
        CHECK(p.IsPlaying() && p.GetAliveCount() == 10);
        Tick(p, .125f, 4);
        CHECK(p.GetAliveCount() == 20);

        // Equal elapsed times produce the same births and ages.
        ParticleSystemComponent partitioned = p;
        CHECK(!partitioned.IsPlaying() && partitioned.GetAliveCount() == 0);
        Tick(partitioned, .25f, 4);
        CHECK(partitioned.GetAliveCount() == p.GetAliveCount());
        for (std::size_t i = 0; i < p.GetAliveCount(); ++i)
            CHECK(Near(p.runtime.particles[i].age, partitioned.runtime.particles[i].age));

        // One shot, including first-frame burst, stops at duration then drains.
        ParticleSystemComponent oneShot;
        oneShot.loop = false;
        oneShot.duration = .25f;
        oneShot.lifetime = .5f;
        oneShot.emissionRate = 16;
        oneShot.burstCount = 3;
        Tick(oneShot, 0);
        CHECK(oneShot.IsPlaying() && oneShot.GetAliveCount() == 3);
        Tick(oneShot, .25f);
        CHECK(!oneShot.IsPlaying() && oneShot.GetAliveCount() == 7);
        Tick(oneShot, .25f, 2);
        CHECK(oneShot.GetAliveCount() == 0);

        // Burst mode emits exactly one batch after its optional delay.
        // Continuous rate and legacy startup burst values are ignored.
        ParticleSystemComponent burst;
        burst.emissionMode = ParticleEmissionMode::Burst;
        burst.burstSize = 7;
        burst.burstDelay = .125f;
        burst.emissionRate = 100000;
        burst.burstCount = 99;
        burst.lifetime = .5f;
        Tick(burst, .0625f);
        CHECK(burst.IsPlaying() && burst.GetAliveCount() == 0);
        Tick(burst, .125f);
        CHECK(!burst.IsPlaying() && burst.GetAliveCount() == 7);
        CHECK(Near(burst.runtime.particles.front().age, .0625f));
        Tick(burst, .25f, 2);
        CHECK(!burst.IsPlaying() && burst.GetAliveCount() == 0);
        burst.Play();
        Tick(burst, .0625f);
        burst.Stop();
        Tick(burst, .25f);
        CHECK(burst.GetAliveCount() == 0); // Stops a delayed burst.
        burst.Emit(2);
        Tick(burst, 0);
        CHECK(burst.GetAliveCount() == 2 && !burst.IsPlaying());

        // Exactly three scheduled pulse batches, at .0625, .1875 and .3125.
        // Equal elapsed times yield identical event counts and particle ages.
        ParticleSystemComponent pulses;
        pulses.emissionMode = ParticleEmissionMode::Pulsed;
        pulses.burstSize = 5;
        pulses.burstDelay = .0625f;
        pulses.pulseInterval = .125f;
        pulses.pulseLoop = false;
        pulses.pulseCount = 3;
        pulses.lifetime = 5;
        ParticleSystemComponent pulsesSplit = pulses;
        Tick(pulses, .25f, 2);
        Tick(pulsesSplit, .125f, 4);
        CHECK(!pulses.IsPlaying() && pulses.GetAliveCount() == 15);
        CHECK(pulses.runtime.emittedBursts == 3 && pulsesSplit.GetAliveCount() == 15);
        for (std::size_t i = 0; i < pulses.GetAliveCount(); ++i)
            CHECK(Near(pulses.runtime.particles[i].age, pulsesSplit.runtime.particles[i].age));

        // Unlimited pulses respect the live-particle cap and consume missed
        // events rather than queuing an unbounded burst backlog.
        ParticleSystemComponent loopingPulses;
        loopingPulses.emissionMode = ParticleEmissionMode::Pulsed;
        loopingPulses.pulseLoop = true;
        loopingPulses.pulseInterval = .01f;
        loopingPulses.maxParticles = 3;
        loopingPulses.burstSize = 100;
        loopingPulses.lifetime = .5f;
        Tick(loopingPulses, .25f, 4);
        CHECK(loopingPulses.IsPlaying() && loopingPulses.GetAliveCount() <= 3);
        const auto emittedEvents = loopingPulses.runtime.emittedBursts;
        Tick(loopingPulses, 0);
        CHECK(loopingPulses.runtime.emittedBursts == emittedEvents);
        loopingPulses.Stop(true);
        Tick(loopingPulses, .25f);
        CHECK(!loopingPulses.IsPlaying() && loopingPulses.GetAliveCount() == 0);

        // Switching a live emitter restarts the schedule for the new mode.
        ParticleSystemComponent changedMode;
        changedMode.emissionRate = 40;
        Tick(changedMode, .25f);
        CHECK(changedMode.GetAliveCount() == 10);
        changedMode.emissionMode = ParticleEmissionMode::Burst;
        changedMode.burstSize = 3;
        Tick(changedMode, 0);
        CHECK(changedMode.GetAliveCount() == 3 && !changedMode.IsPlaying());

        // Explicit control, capacity and no backlog on a saturated emitter.
        ParticleSystemComponent controlled;
        controlled.playOnAwake = false;
        controlled.maxParticles = 8;
        controlled.emissionRate = 100;
        controlled.lifetime = .5f;
        Tick(controlled, .25f);
        CHECK(!controlled.IsPlaying() && controlled.GetAliveCount() == 0);
        controlled.Emit(100000);
        Tick(controlled, 0);
        CHECK(controlled.GetAliveCount() == 8);
        controlled.Stop(true);
        CHECK(controlled.GetAliveCount() == 0);
        controlled.Play();
        Tick(controlled, .25f);
        CHECK(controlled.GetAliveCount() == 8);
        controlled.Stop();
        Tick(controlled, .25f, 3);
        CHECK(controlled.GetAliveCount() == 0 && !controlled.IsPlaying());
        controlled.Emit(2);
        Tick(controlled, 0);
        CHECK(controlled.GetAliveCount() == 2);
        controlled.enabled = false;
        Tick(controlled, .25f, 4);
        CHECK(controlled.GetAliveCount() == 2);
        controlled.enabled = true;
        Tick(controlled, .25f, 2);
        CHECK(controlled.GetAliveCount() == 0);

        // Local velocity converts to world orientation; changing the emitter
        // transform does not drag old particles along.
        ParticleSystemComponent motion;
        motion.playOnAwake = false;
        motion.startVelocity = {2, 0, 0};
        motion.velocitySpread = 0;
        motion.acceleration = {0, -4, 0};
        ParticleEmitterFrame frame;
        frame.position = {10, 0, 0};
        frame.right = {0, 0, 1};
        frame.forward = {-1, 0, 0};
        motion.Emit(1);
        AdvanceParticles(motion, frame, 0, 5);
        CHECK(motion.GetAliveCount() == 1);
        frame.position = {100, 100, 100};
        AdvanceParticles(motion, frame, .25f, 5);
        const auto& m = motion.runtime.particles.front();
        CHECK(Near(m.position.x, 10) && Near(m.position.z, .5f));
        CHECK(Near(m.position.y, -.125f) && Near(m.velocity.y, -1));

        // Edit previews are opt-in per component and never change authored settings.
        ParticleSystemComponent preview;
        preview.playOnAwake = false;
        preview.emissionMode = ParticleEmissionMode::Burst;
        preview.burstSize = 4;
        preview.lifetime = .25f;
        const ParticleSettings previewSettings = preview;
        CHECK(!preview.IsPreviewEnabled());
        AdvanceParticlePreview(preview, {}, .25f, 123);
        CHECK(preview.GetAliveCount() == 0 && !preview.runtime.initialized);
        preview.SetPreviewEnabled(true);
        AdvanceParticlePreview(preview, {}, 0, 123);
        CHECK(!preview.IsPlaying() && preview.GetAliveCount() == 4);
        AdvanceParticlePreview(preview, {}, .25f, 123);
        CHECK(preview.GetAliveCount() == 0);
        AdvanceParticlePreview(preview, {}, 0, 123);
        CHECK(preview.GetAliveCount() == 4);
        CHECK(static_cast<const ParticleSettings&>(preview) == previewSettings);

        // A runtime copy cannot inherit preview particles, the checkbox,
        // initialized playback or a forced Play On Awake state.
        ParticleSystemComponent runtimeCopy = preview;
        CHECK(!runtimeCopy.IsPreviewEnabled());
        Tick(runtimeCopy, .25f);
        CHECK(!runtimeCopy.IsPlaying() && runtimeCopy.GetAliveCount() == 0);

        // Suspension when entering Play clears preview data but retains the
        // checkbox so the effect starts fresh on return to Edit mode.
        AdvanceParticlePreview(preview, {}, 0, 123, false);
        CHECK(preview.IsPreviewEnabled() && !preview.IsPlaying() &&
            preview.GetAliveCount() == 0 && !preview.runtime.initialized);
        AdvanceParticlePreview(preview, {}, 0, 123);
        CHECK(preview.GetAliveCount() == 4);

        preview.SetPreviewEnabled(false);
        CHECK(!preview.IsPreviewEnabled() && preview.GetAliveCount() == 0);
        AdvanceParticlePreview(preview, {}, .25f, 123);
        CHECK(preview.GetAliveCount() == 0);
        preview.SetPreviewEnabled(true);

        // Old continuous burst-only configurations still preview/replay.
        preview.emissionMode = ParticleEmissionMode::Continuous;
        preview.loop = true;
        preview.emissionRate = 0;
        preview.burstCount = 4;
        preview.Play();
        AdvanceParticlePreview(preview, {}, 0, 123);
        AdvanceParticlePreview(preview, {}, .25f, 123);
        CHECK(preview.GetAliveCount() == 0);
        AdvanceParticlePreview(preview, {}, 0, 123);
        CHECK(preview.GetAliveCount() == 4);
        preview.enabled = false;
        AdvanceParticlePreview(preview, {}, 0, 123);
        CHECK(preview.IsPreviewEnabled() && !preview.runtime.initialized && preview.GetAliveCount() == 0);
        preview.enabled = true;
        AdvanceParticlePreview(preview, {}, 0, 123);
        CHECK(preview.GetAliveCount() == 4);

        // Finite pulses are replayed in the editor after their last particle drains.
        preview.emissionMode = ParticleEmissionMode::Pulsed;
        preview.pulseLoop = false;
        preview.pulseCount = 1;
        preview.Play();
        AdvanceParticlePreview(preview, {}, 0, 123);
        CHECK(preview.GetAliveCount() == 4 && !preview.IsPlaying());
        AdvanceParticlePreview(preview, {}, .25f, 123);
        CHECK(preview.GetAliveCount() == 0);
        AdvanceParticlePreview(preview, {}, 0, 123);
        CHECK(preview.GetAliveCount() == 4);

        // Copies reset all transient state; authored values still compare equal.
        ParticleSystemComponent copy;
        copy.Emit(99);
        copy = motion;
        CHECK(static_cast<const ParticleSettings&>(copy) == static_cast<const ParticleSettings&>(motion));
        CHECK(copy.GetAliveCount() == 0 && copy.runtime.pendingBurst == 0 && !copy.runtime.initialized);
        // The regular ECS copy path also resets transient state.
        Registry registry;
        const Entity entity = registry.CreateEntity();
        auto& component = registry.AddComponent<ParticleSystemComponent>(entity, motion);
        CHECK(component.GetAliveCount() == 0 && !component.runtime.initialized);
        component.Emit(1);
        Tick(component, 0);
        CHECK(component.GetAliveCount() == 1);
        registry.DestroyEntity(entity);
        CHECK(!registry.HasComponent<ParticleSystemComponent>(entity));

        CHECK(ParticleTexturePath("Assets/Textures/Smoke.png") ==
            std::filesystem::path("Assets/Textures/Smoke.png"));
        bool rejected = false;
        try { (void)ParticleTexturePath("Assets/../NotAllowed.png"); }
        catch (const std::runtime_error&) { rejected = true; }
        CHECK(rejected);

        copy.lifetime = std::numeric_limits<float>::quiet_NaN();
        CHECK(!copy.IsValid());
        copy.Play();
        Tick(copy, .25f);
        CHECK(copy.GetAliveCount() == 0);
        return 0;
    }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
