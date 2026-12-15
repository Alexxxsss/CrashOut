# Particle System

In the editor, select an entity and choose **Add Component > Particle System**.
No mesh, material, light, or texture is required. The default emitter produces
soft, fading orange billboards. Use an optional texture with an alpha channel
for a custom particle shape.

## Emission modes

Use the **Emission Mode** dropdown at the top of the component. Common
settings (capacity, lifetime, motion, appearance, texture and blend) remain
available for all modes.

| Mode | Mode-specific settings |
| --- | --- |
| Continuous | Rate per second, Loop, Duration when not looping, optional Start Burst |
| Burst | Particles per Burst, Start Delay |
| Pulsed | Particles per Burst, Start Delay, Burst Interval, Repeat Forever, Number of Bursts when finite |

- Continuous emits particles steadily; optional Start Burst adds a batch when
  playback begins. A non-looping continuous emitter stops emission after Duration.
- Burst emits one batch after Start Delay (zero means the next update),
  then stops emitting and lets the particles finish their lifetimes.
- Pulsed emits a batch after Start Delay, then another batch every Burst
  Interval. Uncheck Repeat Forever to specify a finite number of batches.

Burst and Pulsed share the batch size and start delay, while their rate/loop
settings are separate from Continuous. Hidden settings are retained when
switching modes. Existing scenes without an emission mode load as Continuous,
preserving their original emission rate, startup burst and duration behavior.

## Editor preview

**Live Preview** is a checkbox on each Particle System component. It is
unchecked by default, including when a scene or prefab is loaded. Check it
on the emitters you want to see in Edit mode. Unchecking clears that emitter's
preview immediately; other checked emitters continue playing. **Restart
Preview** restarts only the selected effect without making the scene dirty.

Appearance, acceleration, rate and capacity update live; lifetime, initial
velocity/spread and changes to emission scheduling restart the selected
preview on edit completion. Finite effects automatically replay after their
particles have drained. Preview ignores Play On Awake so even script-driven
effects can be tuned. Entering Play clears preview particles while retaining
the edit-scene checkboxes; gameplay starts from independent runtime state.
Preview checkboxes and particles are not saved to scene files or copied into
prefab instances.

## Script control

```cpp
if (auto* particles = GetComponent<ParticleSystemComponent>())
{
    particles->Emit(32);  // Queue a burst for the next runtime tick.
}
```

- `Play()` restarts the selected emission mode and clears current particles.
  Continuous uses `burstCount` as its optional startup burst;
  Burst/Pulsed use `burstSize` and `burstDelay`.
- `Stop()` stops emission; existing particles expire normally.
- `Stop(true)` also clears live particles immediately.
- `Emit(count)` queues a manual burst independently of the selected mode.
- `IsPlaying()` indicates emission is active or waiting for a scheduled burst
  (not whether particles are still alive). `GetAliveCount()` returns the number
  of live particles.
- Set `playOnAwake = false` for script-driven effects. Select a mode with
  `emissionMode = CrashOut::ParticleEmissionMode::Burst` (or `Continuous` /
  `Pulsed`), configure it, then call `Play()`.
- For a finite pulse sequence, set `pulseLoop = false`, `pulseCount` to the
  number of batches, and `pulseInterval` to the time between them.
- Disabling a gameplay component hides and pauses it; reenabling resumes it.
  In Edit mode, disabled components clear their preview particles.

Motion is in world space after spawn: the entity's world position and rotation
(including parents) determine spawn origin and initial velocity. The emitter's
scale does not scale particle sizes or speed. Acceleration is world-space.
Colors (including alpha) and size interpolate linearly over lifetime. Gameplay
simulation runs once per runtime tick; editor preview simulation runs once per
visible Scene viewport frame. Save, clone, prefab, and editor undo/redo retain
settings, not live particles or queued commands.

## Architecture / scaling

- `ParticleSystemComponent.h`: authored settings, playback API, and transient
  state separated from scene serialization.
- `ParticleSimulation.*`: CPU-only simulation using dense vectors,
  swap-removal and a per-emitter PRNG. Active particle count is bounded by
  Max Particles (up to 65,536 per emitter). Excess emissions are discarded.
- `ParticleSystem.*`: ECS / hierarchy adapter, called by SceneRuntime for
  gameplay and by the editor for independent edit-scene previews.
- `Renderer/ParticleRenderer.*` and `Shaders/Particles.hlsl`: frustum-culled
  GPU-instanced billboards, reusable streaming buffer (8,192 instances per
  upload), alpha depth-sorting across particles, and texture batching.
  Additive particles are drawn after alpha particles and batched by texture.
  Depth-tests against scene geometry without writing particle depth.

This first version uses a single point emitter with configurable local velocity
spread. It does not simulate collisions, cast shadows, or implement GPU
simulation. Ordinary transparent meshes are rendered before the particle pass;
they are not interleaved into the particle depth sort. The module is separated
so new emitter shapes, lifetime curves, simulation backends, or sorting
strategies can be added without changing scene/runtime integration.

## Tests

`Particles.Simulation` (portable C++20), `Renderer.ParticleShaders` (Windows
D3DCompiler) and the existing `Scene.RoundTripAndPlay` cover simulation,
shader compilation and serialization/prefab behavior respectively.
Simulation tests also cover delayed bursts, finite and looping pulses,
capacity limits, mode switching, preview opt-in/replay, and isolation from
gameplay state.
