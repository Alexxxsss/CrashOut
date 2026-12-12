# Post processing

## Editor usage

1. Select the entity with your primary **Camera** component and turn on **Post FX**.
2. Enabling Post FX automatically creates a camera profile if there is no
   existing local or scene-wide profile. You can also add **Post Processing**
   manually to a camera or a separate entity.
3. Enable **Game Camera** in the editor toolbar, then click **Edit Active Post FX**
   to select the exact profile used by the preview. In Play, the Inspector
   offers temporary live Post FX controls (discarded when stopped).
4. Each collapsed effect header has its own enable checkbox. Expand its arrow
   to edit the sliders; disabling an effect preserves those settings. A zero
   strength still skips the effect.
5. For glowing objects, select a .material asset, choose **Emission Color**, raise
   **Emission Intensity** (for example 4–8), and use **Save & Apply**.
   Enable Bloom and tune its threshold.

Post FX is off by default, including in existing scenes. The camera master switch
bypasses every post pass. If enabled without a profile, the camera uses the
default settings (filmic exposure/grade, mild bloom and FXAA). Adding a profile
allows you to edit them; unchecking its Enabled flag also bypasses everything.
A camera-local Post Processing component takes priority. If absent, the
scene-wide fallback is the lowest entity ID with a Post Processing component
and no Camera component. A disabled local/fallback profile stays disabled
rather than silently falling back to another profile. If neither source
exists, defaults apply. The Inspector labels active/inactive profiles and the
Game Camera toolbar displays the selected source. The free editing camera
remains unaffected.
New profiles start with color grading, bloom and FXAA enabled; other effects
are disabled with usable slider defaults. Older saved profiles infer enable
state from their previously saved strength. Manual color grading/exposure can
be disabled independently of auto exposure. Filmic tone mapping only runs when Color Grading & Exposure is enabled.
FXAA and sharpening alone read the original LDR scene directly; they neither
require HDR nor change the overall color grade. Auto exposure and bloom can
still change brightness independently. Disabling every effect bypasses the
post-processing pipeline entirely.
Profiles survive save/load, duplication, prefabs, undo, and Play cloning.
The standalone runtime and exported games use the selected primary camera too.

## Effects and controls

- **Color/exposure:** EV compensation (one EV doubles brightness), contrast,
  saturation and warm/cool tint; filmic highlight roll-off.
- **Auto exposure:** GPU log-average luminance targeting middle gray with temporal
  adaptation. Manual EV acts as compensation.
- **Bloom:** per-sample exposed HDR soft threshold before downsampling, followed by a separable quarter-resolution blur. Small emissive highlights are less likely to disappear during downsampling.
- **Ambient occlusion:** eight samples of scene depth, with a surface normal reconstructed from nearby depth samples (choosing the closest-depth neighbor on each axis). Radius is in world units.
- **Volumetric light:** quarter-resolution directional-light ray integration
  with eight shadow-map samples along the view ray. No directional light means
  no effect; the distance is in world units. Existing directional shadow coverage
  determines where occlusion is available. Depth-aware reconstruction at full resolution reduces foreground/background volume bleeding; pixels without a compatible low-resolution sample integrate their own ray.
- **Depth of field:** depth-based blur; focus distance and range are world units.
- **Motion blur:** camera-only reprojection using the previous camera transform
  and current depth (not independent moving-object motion blur). Depth-weighted taps reduce trails across silhouettes; large camera cuts suspend motion blur for one frame.
- **Vignette:** radial edge darkening.
- **Sharpening:** bounded local contrast enhancement.
- **FXAA:** luminance edge-directed filtering; works independently of color grading.

Material emission is HDR color multiplied by intensity and the optional emissive
map. Version-1 materials without the new intensity key use intensity 1 (the old
behavior). Emission is not a light source for nearby objects.

## Performance / architecture

The forward renderer is preserved. With post FX disabled, the game renders
straight to its original target, and the editor uses the old LDR scene target.
No new passes run. The same fast path is used when every effect is disabled.
With post FX enabled, scene geometry and lighting are still submitted only
once. Composite effects use RGBA16F and shader-readable D24 depth; FXAA and
sharpening alone use the original RGBA8 scene and a single final filter pass.

| Pass | Resolution / cost | When |
| --- | --- | --- |
| Auto exposure | 16×16 meter and 1×1 GPU adaptation ping-pong | Auto Exposure enabled |
| Bloom extraction and horizontal/vertical blur | Three passes at 1/4 width and height | Bloom enabled and > 0 |
| Directional volume | 1/4 width and height | Volumetric Light enabled and > 0 |
| Composite | One fullscreen draw, fuses grading, AO, DOF, camera blur and vignette | Any effect other than FXAA/sharpening |
| Final | One fullscreen LDR draw, combines FXAA and sharpening | FXAA or active sharpening |

The main mesh pass tests static, standard-shader mesh bounds against the camera
frustum before submitting draws. Animated and custom-shader meshes bypass this
test to avoid incorrectly clipping displaced vertices. Off-camera shadow
casters still render. The main mesh pass also reuses consecutive shader and
material bindings; transparent sorting is unchanged. The profiler distinguishes
culled mesh items from items skipped because a model/transform is missing.

Render textures are reused until resized. Optional surfaces are allocated only
when first used and then cached. There are no per-frame GPU-to-CPU readbacks.
Unused effects avoid their expensive samples; a fullscreen triangle needs no
mesh or vertex buffer. History resets after size/camera/scene changes or a long
frame gap. Motion history additionally resets on projection changes, camera
translations exceeding 10 world units per frame, or rotations over roughly
45 degrees (tunable in PostProcessSystem.cpp); exposure adaptation continues
through these pose cuts. AO and DOF use analytical perspective depth
linearization and view-space positions, avoiding repeated inverse-VP matrix
work. The post constants are uploaded once plus two blur-direction updates
when bloom is enabled. The post pass restores the incoming shaders and
input-assembler state, while leaving its final color and scene depth targets
bound for overlays. The profiler exposes CPU Post FX submission time separately under
Scene rendering; it is **not** per-pass GPU time. Compare overall GPU frame time
with the camera toggle and individual effects on your hardware.

Start with FXAA, color grade and modest bloom; enable AO, DOF and motion blur only
as needed at the target resolution. Performance and image quality must be
verified on the target GPU.

## Known limitations

Screen-space reflections are intentionally not implemented: reliable material-aware
reflections would require more surface data (normals/roughness), ray marching
and additional render work. This would be a larger change to the forward pipeline.
There is no velocity buffer, so moving objects are not individually motion blurred.
Transparent surfaces use the opaque depth behind them; AO, DOF, blur, and volume
can consequently show artifacts around transparency and depth discontinuities.
Low-resolution volume may still show artifacts where depth coverage is sparse; depth-aware reconstruction reduces this but adds work, especially at thin geometry. Volumetrics cover the
existing directional light only (not per-point-light or spotlight scattering).
This is a low-cost implementation rather than a cinematic-quality renderer.

## Windows validation

Rebuild the existing CMake targets with the Windows SDK / MSVC, including the
engine, editor, game scripts and game runtime. The shader folder is copied by
the existing build/package rules. With BUILD_TESTING enabled, run:

    ctest -C Debug -R "Renderer.PostProcessShaders|Renderer.StaticMeshVisibility|Scene.RoundTripAndPlay" --output-on-failure

The shader test compiles all eight HLSL entry points with the D3D11 compiler and
checks the 272-byte constant buffer contract and key offsets. The visibility test checks near/far/side rejection, partially visible bounds, transformed meshes, and a translated/rotated camera. The scene test covers legacy
defaults, camera/profile gating, serialization, clone, prefab duplication and
emission intensity. In the editor, toggle Post FX, resize the Scene viewport,
switch cameras and Play/Stop, verify bloom on emissive objects, and enable effects
one at a time. Test the exported game as well and check D3D11 debug output for
SRV/RTV conflicts. This patch was authored in a Linux environment; Windows build,
shader compilation, visual validation and GPU timings have not been run here.

### If sliders appear to do nothing

Check the Game Camera toolbar's active profile name and click **Edit Active
Post FX**. A profile attached to a non-primary camera (or a scene-wide
profile overridden by the camera's local profile) does not affect the current
view. Turn on the camera's Post FX switch, the profile's Enabled switch and
the effect's checkbox. For a clear test, disable Auto Exposure, enable Color
Grading & Exposure, and change Exposure (EV) between -3 and +3 or Saturation
between 0 and 1. These should visibly affect the whole image. Bloom requires
bright HDR pixels; motion blur requires camera motion; volumetrics require
a directional light. If the toolbar displays a renderer error, inspect the
shader/DirectX error shown there and restart the editor after fixing it.
