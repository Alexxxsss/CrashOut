#include "ParticleSimulation.h"

namespace CrashOut
{
    namespace
    {
        ParticleVec3 Add(ParticleVec3 a, ParticleVec3 b)
        {
            return {a.x+b.x, a.y+b.y, a.z+b.z};
        }

        ParticleVec3 Scale(ParticleVec3 v, float s)
        {
            return {v.x*s, v.y*s, v.z*s};
        }

        // Xorshift32: independent, cheap random stream for each emitter.
        float Random01(std::uint32_t& state)
        {
            state ^= state << 13;
            state ^= state >> 17;
            state ^= state << 5;
            return static_cast<float>(state >> 8) * (1.0f / 16777216.0f);
        }

        void Integrate(Particle& p, ParticleVec3 acceleration, float dt)
        {
            p.position = Add(p.position, Add(Scale(p.velocity, dt),
                Scale(acceleration, 0.5f*dt*dt)));
            p.velocity = Add(p.velocity, Scale(acceleration, dt));
            p.rotation += p.angularVelocity * dt;
            p.age += dt;
        }
    }

    void AdvanceParticles(ParticleSystemComponent& emitter,
        const ParticleEmitterFrame& frame, float deltaTime, std::uint32_t seed)
    {
        // Disabled emitters pause; invalid script values cannot generate
        // unbounded allocations or NaNs.
        if (!emitter.enabled || !emitter.IsValid() || !std::isfinite(deltaTime))
            return;

        auto& state = emitter.runtime;
        const float dt = std::clamp(deltaTime, 0.0f, 0.25f);
        const auto capacity = static_cast<std::size_t>(emitter.maxParticles);
        if (!state.initialized)
        {
            const int queued = state.pendingBurst;
            state.pendingBurst = 0;
            if (emitter.playOnAwake) emitter.Play();
            else state.initialized = true;
            emitter.Emit(queued);
        }
        // A script can change mode while emission is active. Restart the
        // schedule rather than using another mode's elapsed time or backlog.
        if (state.playing && state.activeMode != emitter.emissionMode)
            emitter.Play();
        if (!state.randomState)
        {
            state.randomState = seed * 747796405u + 2891336453u;
            if (!state.randomState) state.randomState = 1;
        }

        // Dense storage, swap-removal and no per-particle allocation.
        auto& particles = state.particles;
        if (particles.size() > capacity) particles.resize(capacity);
        for (std::size_t i = 0; i < particles.size();)
        {
            auto& p = particles[i];
            if (p.age + dt >= p.lifetime)
            {
                p = particles.back();
                particles.pop_back();
            }
            else
            {
                Integrate(p, emitter.acceleration, dt);
                ++i;
            }
        }

        auto spawn = [&](float age) {
            if (particles.size() >= capacity || age >= emitter.lifetime) return;
            auto randomOffset = [&] {
                return (2*Random01(state.randomState)-1)*emitter.velocitySpread;
            };
            const auto v = Add(emitter.startVelocity,
                {randomOffset(), randomOffset(), randomOffset()});
            ParticleVec3 localOffset{0, 0, 0};
            switch (emitter.spawnShape)
            {
            case ParticleSpawnShape::Square:
            {
                const float hx = emitter.spawnBoxExtents.x;
                const float hy = emitter.spawnBoxExtents.y;
                const float hz = emitter.spawnBoxExtents.z;
                localOffset.x = (2.0f * Random01(state.randomState) - 1.0f) * hx;
                localOffset.y = (2.0f * Random01(state.randomState) - 1.0f) * hy;
                localOffset.z = (2.0f * Random01(state.randomState) - 1.0f) * hz;
                if (emitter.spawnOnSurface)
                {
                    // Pick an edge/face on whichever axes have non-zero extent.
                    if (hy > 0.0f)
                    {
                        const int axis = static_cast<int>(Random01(state.randomState) * 3.0f) % 3;
                        const float sign = Random01(state.randomState) < 0.5f ? -1.0f : 1.0f;
                        if (axis == 0) localOffset.x = sign * hx;
                        else if (axis == 1) localOffset.y = sign * hy;
                        else localOffset.z = sign * hz;
                    }
                    else
                    {
                        const int axis = Random01(state.randomState) < 0.5f ? 0 : 1;
                        const float sign = Random01(state.randomState) < 0.5f ? -1.0f : 1.0f;
                        if (axis == 0) localOffset.x = sign * hx;
                        else localOffset.z = sign * hz;
                    }
                }
                break;
            }
            case ParticleSpawnShape::Sphere:
            {
                constexpr float kTwoPi = 6.28318530718f;
                const float z = 2.0f * Random01(state.randomState) - 1.0f;
                const float phi = Random01(state.randomState) * kTwoPi;
                const float xy = std::sqrt((std::max)(0.0f, 1.0f - z * z));
                const float r = emitter.spawnOnSurface
                    ? emitter.spawnRadius
                    : emitter.spawnRadius * std::cbrt(Random01(state.randomState));
                localOffset = {
                    std::cos(phi) * xy * r,
                    z * r,
                    std::sin(phi) * xy * r
                };
                break;
            }
            case ParticleSpawnShape::Point:
            default:
            {
                break;
            }
            }
            Particle p;
            p.position = Add(frame.position,
                Add(Add(Scale(frame.right, localOffset.x), Scale(frame.up, localOffset.y)),
                    Scale(frame.forward, localOffset.z)));
            p.velocity = Add(Add(Scale(frame.right,v.x), Scale(frame.up,v.y)),
                Scale(frame.forward,v.z));
            p.lifetime = emitter.lifetime;
            constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;
            if (emitter.randomRotation)
            {
                const float lo = (std::min)(emitter.randomRotationMin, emitter.randomRotationMax);
                const float hi = (std::max)(emitter.randomRotationMin, emitter.randomRotationMax);
                p.rotation = (lo + (hi - lo) * Random01(state.randomState)) * kDegToRad;
            }
            else
            {
                p.rotation = emitter.startRotation * kDegToRad;
            }
            const float spinRand = (2.0f * Random01(state.randomState) - 1.0f) * emitter.rotationSpeedRandom;
            p.angularVelocity = (emitter.rotationSpeed + spinRand) * kDegToRad;
            if (emitter.randomSize)
            {
                const float lo = (std::min)(emitter.randomSizeMin, emitter.randomSizeMax);
                const float hi = (std::max)(emitter.randomSizeMin, emitter.randomSizeMax);
                p.sizeScale = lo + (hi - lo) * Random01(state.randomState);
            }
            else
            {
                p.sizeScale = 1.0f;
            }
            Integrate(p, emitter.acceleration, age);
            particles.push_back(p);
        };

        // Commands are consumed exactly once, with excess dropped at capacity.
        const int burst = state.pendingBurst;
        state.pendingBurst = 0;
        for (int i = 0; i < burst && particles.size() < capacity; ++i)
            spawn(0);

        if (!state.playing) return;

        if (emitter.emissionMode != ParticleEmissionMode::Continuous)
        {
            // Fixed-time burst scheduler. A Burst is exactly one event; Pulsed
            // can emit indefinitely or stop after its configured event count.
            // Validated minimum interval (.01s) and clamped dt bound the work
            // to at most 26 scheduled events per tick, even at very high counts.
            const bool pulsed = emitter.emissionMode == ParticleEmissionMode::Pulsed;
            const bool unlimited = pulsed && emitter.pulseLoop;
            const auto limit = pulsed ? static_cast<std::uint64_t>(emitter.pulseCount) : 1u;
            const double end = state.elapsed + dt;

            // Changing an interval in a running effect must not generate a
            // catch-up storm from events scheduled before the current tick.
            state.nextBurstTime = (std::max)(state.nextBurstTime, state.elapsed);
            while ((unlimited || state.emittedBursts < limit) && state.nextBurstTime <= end)
            {
                const float age = static_cast<float>(end-state.nextBurstTime);
                if (age < emitter.lifetime)
                {
                    const int count = (std::min)(emitter.burstSize,
                        static_cast<int>(capacity-particles.size()));
                    for (int i = 0; i < count; ++i) spawn(age);
                }
                ++state.emittedBursts;
                // Even if capacity was exhausted, consume the event: never
                // accumulate missed bursts for a later frame.
                if (!pulsed) break;
                state.nextBurstTime += emitter.pulseInterval;
            }
            state.elapsed = end;
            if (!unlimited && state.emittedBursts >= limit) state.playing = false;
            return;
        }

        const double activeTime = emitter.loop ? dt :
            std::clamp(static_cast<double>(emitter.duration)-state.elapsed, 0.0, static_cast<double>(dt));
        const double oldRemainder = state.emissionRemainder;
        const double demand = oldRemainder + activeTime*emitter.emissionRate;
        const int count = static_cast<int>(demand);
        state.emissionRemainder = demand-count;
        if (emitter.emissionRate > 0)
        {
            // Distribute births across the frame. Drop overflow rather than
            // accumulating a backlog when an emitter reaches its particle cap.
            const int available = static_cast<int>(capacity-particles.size());
            for (int i = (std::max)(0, count-available); i < count; ++i)
            {
                const double birth = (i+1-oldRemainder)/emitter.emissionRate;
                spawn(static_cast<float>((std::max)(0.0, dt-birth)));
            }
        }

        // Looping emitters are continuous; non-looping emitters drain after duration.
        if (!emitter.loop)
        {
            state.elapsed += activeTime;
            if (state.elapsed >= emitter.duration)
            {
                state.playing = false;
                state.emissionRemainder = 0;
            }
        }
    }

    void AdvanceParticlePreview(ParticleSystemComponent& emitter,
        const ParticleEmitterFrame& frame, float deltaTime, std::uint32_t seed,
        bool previewEnabled)
    {
        // This is the edit scene, never the runtime clone. Preview state is
        // transient and has no effect on saved Play On Awake or Loop settings.
        if (!previewEnabled || !emitter.IsPreviewEnabled() || !emitter.enabled || !emitter.IsValid())
        {
            emitter.ResetPreviewSimulation();
            return;
        }
        if (!std::isfinite(deltaTime)) return;

        const auto& state = emitter.runtime;
        const bool drained = state.particles.empty() && state.pendingBurst == 0;
        const bool burstOnlyLoop = emitter.emissionMode == ParticleEmissionMode::Continuous &&
            emitter.loop && emitter.emissionRate == 0 && emitter.burstCount > 0;
        if (!state.initialized ||
            (drained && (!state.playing || burstOnlyLoop)))
            emitter.Play();

        AdvanceParticles(emitter, frame, deltaTime, seed);
    }

}
