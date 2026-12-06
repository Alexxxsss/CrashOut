# FBX and skeletal animation in CrashOut

## Install and build

Merge this patch ZIP into your original project's root (the directory containing
`CMakeLists.txt`). Overwrite matching files, leave everything else in place.
Reconfigure CMake and rebuild the engine, Editor, Sandbox and GameScripts together
(the engine DLL interface has changed).

CMake fetches Assimp v5.4.3 on first configure. Git and network access to GitHub
are required. Assimp is built statically with the FBX importer enabled; no
Autodesk FBX SDK is required. For an offline build, provide a local Assimp v5.4.3
source checkout via `-DFETCHCONTENT_SOURCE_DIR_ASSIMP=C:/path/to/assimp`.
Use the project's existing Windows/MSVC/Direct3D 11 build environment.

## Import a Mixamo character

1. Download a character from Mixamo as **FBX Binary, With Skin**. Put it under
   `Sandbox/Assets/Models/`. The FBX may contain an embedded animation.
2. Download animations for the **same character/rig**, as FBX Binary, Without
   Skin. Use In Place for walk/run if your game moves the entity via physics or
   scripts. Put the motion FBXs in `Sandbox/Assets/Animations/`.
3. Drag the character FBX into the scene viewport, or select one in a Mesh
   component. The Mesh inspector lists embedded clips and their zero-based indexes.
4. Assign textures with your existing Material component and material assets.
   FBX uses the same material/vertex format as OBJ. Imported scene nodes are
   flattened into a single renderable model; FBX material assignments, embedded
   textures and separate submesh materials are not imported.
5. Add an **Animator** component. An empty animation graph loops the model's
   first embedded clip (or displays the bind pose if there is none).
6. Assign a `.animgraph` file via the picker or drag-and-drop. Hit Play.

Geometry and animation are converted to the engine's left-handed coordinates.
FBX file scale is retained: adjust the entity's uniform scale if a character
comes in centimetres (often 0.01 for metre-scale scenes). Use consistent export
settings for the character and its motion files.

## Animation graph

In the Assets panel, right-click > Create > Animation Graph. **Double-click
the .animgraph asset** (or right-click > Open Animation Graph) to open a new
dockable Animation Graph panel. Dock it anywhere using the existing editor
dockspace. The graph uses the standard ImGui theme. In a wide window,
parameters and the transition overview sit on the left, the graph in the middle,
and selected state/transition details on the right. Narrow docks use Overview
and Details tabs on the left to preserve canvas space.

- Click **+ State** or **+ 1D Tree** or **+ 2D Tree**, or right-click empty canvas space.
- Drag a node by its body to reposition it. Middle-mouse drag pans, the wheel
  zooms around the cursor, and **Frame All** fits the graph to the viewport.
- Drag a node's right-hand output port to another node to create a transition.
  Alternatively, right-click a node > Make Transition, then click the target.
  Any State is the wildcard source for transitions from every other state.
- Click a node to rename it, set it as the Entry state, choose loop/speed,
  assign an external FBX motion (drop an FBX from Assets or enter a path), or
  select an embedded clip index. Set its motion type to 1D Blend Tree for
  thresholds on one axis or 2D Blend Tree for motion positions on two axes. Press Enter to commit
  state and parameter names.
- Click a transition line or its item in the Transitions list to edit the
  duration, exit time, endpoints, conditions, and priority order in Details.
  The left transition list summarizes these connections, timing and condition counts.
- Use the left-hand Parameters sidebar to add floats or booleans, edit their defaults, and rename
  or remove them. Boolean values are stored as 0/1, compatible with SetBool.
  Renames update transition/blend references; removing an in-use parameter is
  blocked until its references are changed.
- Click **Save Graph** (Ctrl+S when the graph is focused) to write the graph.
  Node locations and parameter display types are saved as editor-only metadata.
  You can save the graph before importing its FBXs, then use **Validate FBX
  clips** to check external animation files after saving.
- Save your changes before entering Play. Opening a different graph or reloading
  a dirty graph asks whether to save or discard. Closing the panel hides the
  current draft until you reopen it in the same editor session.

Assign the graph in the Animator inspector. Restart Play or use Reload graph
on the component to pick up changes. The runtime graph v1 schema now accepts an optional blend2d motion type;
older .animgraph assets remain compatible. Rebuild the engine, Editor, Sandbox
and GameScripts together after applying the 2D patch.

The included `Sandbox/Assets/Animations/MixamoLocomotion.animgraph` is a
template. It needs your own Idle.fbx, Walk.fbx, Run.fbx and Jump.fbx motion-only
downloads at the paths shown in the file. No Mixamo content is bundled.
You can also start with this embedded-clip-only graph:

```json
{
  "version": 1,
  "initial": "Idle",
  "parameters": {},
  "states": [
    { "name": "Idle", "clip": 0, "loop": true }
  ],
  "transitions": []
}
```

A state can play a single clip, a 1D blend tree or a 2D blend tree. If `file` is absent, `clip`
indexes the character FBX's embedded clips. Otherwise, `file` is a
project-relative FBX path beginning with Assets/ and `clip` selects the
animation in that file. `speed` (default 1) controls state playback rate;
the Animator's playback speed multiplies it. `loop` defaults to true.

1D blend tree example:

```json
{
  "name": "Locomotion",
  "loop": true,
  "blend": {
    "parameter": "Speed",
    "children": [
      { "threshold": 0, "file": "Assets/Animations/Idle.fbx" },
      { "threshold": 1, "file": "Assets/Animations/Walk.fbx" },
      { "threshold": 3, "file": "Assets/Animations/Run.fbx" }
    ]
  }
}
```

Thresholds must be strictly increasing. Values outside the range use the nearest
child. The two adjacent clips blend in local bone space using translation/scale
lerp and quaternion slerp. Their normalized phases are synchronized, with
duration blended between the clips.

### 2D blend trees

Click **+ 2D Tree** to create a state with five sample positions (center,
left, right, back and forward). In the right-hand Details panel choose two
distinct float parameters and assign the FBX motion and X/Y coordinates for
each sample. Add or remove motions as needed. The left sidebar contains
parameter defaults; the 2D preview in Details lets you click or drag a point
to see motion weights without changing the defaults or the runtime.

For example, define MoveX and MoveY as float parameters with default 0, then:

```json
{
  "name": "Directional Locomotion",
  "loop": true,
  "blend2d": {
    "parameter_x": "MoveX",
    "parameter_y": "MoveY",
    "children": [
      { "x": 0, "y": 0, "file": "Assets/Animations/Idle.fbx" },
      { "x": -1, "y": 0, "file": "Assets/Animations/StrafeLeft.fbx" },
      { "x": 1, "y": 0, "file": "Assets/Animations/StrafeRight.fbx" },
      { "x": 0, "y": -1, "file": "Assets/Animations/WalkBack.fbx" },
      { "x": 0, "y": 1, "file": "Assets/Animations/WalkForward.fbx" }
    ]
  }
}
```

The runtime uses freeform Cartesian gradient-band blending, with normalized
nonnegative weights and exact playback at a sample coordinate. Each sample
must have a unique finite X/Y position. Motions share a normalized animation
phase; the weighted clip durations determine the playback cycle. For best
results use synchronized in-place clips from the same rig. The preview shows
weights only, not a rendered character.

Update both parameters from gameplay using
`animator->SetFloat("MoveX", moveX);` and
`animator->SetFloat("MoveY", moveY);` (where moveX and moveY are the actual
movement inputs). When converting a 2D tree to 1D, check that X thresholds
are unique and increasing; editing or removing duplicate X thresholds may
be needed before saving.

### Transitions

Transition example:

```json
{
  "from": "Locomotion",
  "to": "Jump",
  "duration": 0.15,
  "conditions": [
    { "parameter": "Jump", "op": ">", "value": 0.5 }
  ]
}
```

Transitions are tested in file order, first eligible wins. `from` may be "*"
for any state. Each transition requires all conditions; omit conditions to make
it unconditional. Operators: >, <, >=, <=, ==, !=. `exit_time` is optional
normalized time (1 means one full cycle, 0.9 means 90%); omit it for immediate
eligibility. Duration is the crossfade in playback seconds; zero switches
immediately. During a crossfade both states continue animating. A new transition
is considered after the current crossfade finishes. Non-looping states hold
their end pose until a transition fires.

## Drive the animation from a game script

Inside a subclass of CrashOut::Script:

```cpp
void OnUpdate(float dt) override
{
    if (auto* animator = GetComponent<AnimatorComponent>())
    {
        // Replace these with your actual gameplay movement speed and input.
        animator->SetFloat("Speed", movementSpeed);
        animator->SetBool("Jump", jumpPressed);

        // animator->CurrentState() returns the active/target state.
    }
}
```

Declare `movementSpeed` (float) and `jumpPressed` (bool) in your gameplay
script, then update them from input/physics. Jump should be a short pulse,
not left true indefinitely. Graph parameter names are case-sensitive.
The game script's OnStart may set overrides before the initial pose updates.
Every entity has its own playback clock, blend weights and transition state
even if it shares the same model resource. Scene and prefab save/clone persist
the controller path, enabled flag and playback speed, not runtime clocks.

## Implementation and limits

- Assimp loads FBX geometry, hierarchy, inverse bind transforms, skin weights
  and animation channels. No vertex weight cap; weights are normalized.
- Mixamo namespace prefixes (e.g. mixamorig:) are removed when matching
  animation tracks. Missing channels preserve the corresponding bind transform.
  This is same-rig animation reuse, **not** arbitrary humanoid retargeting.
  A graph referencing absent clips or entirely unmatched tracks reports an
  error and uses the bind pose.
- CPU skinning uploads position/normal/UV vertices per draw in both color and
  shadow passes. Existing shaders and OBJ models remain compatible.
  This is a first implementation, not optimized GPU skinning.
- Picking and collision remain bind-pose/static. Root motion is not extracted;
  use in-place clips and move the entity with game code.
- Visual graph editing uses state nodes and transition lines; blend trees use
  a motion list with 1D thresholds or 2D coordinates and a blend weight preview.
  No IK, animation events or additive layers yet.
- Playback runs in Play mode and standalone runtime, not in the edit viewport.

## Testing

An animation test target is added to the existing CTest suite:
```
cmake --build <build-folder> --config Debug --target CrashOutAnimationTests
ctest --test-dir <build-folder> -C Debug -R Animation --output-on-failure
```
It covers sampling, hierarchy composition, pose blending, transitions, independent
players, graph loading/validation, 2D pose blends, normalized phase and scene cloning. A live Windows build and
Mixamo playback must still be verified: the patch was produced in a Linux
environment without CMake, the Windows SDK, Assimp or a D3D11 runtime, and no
Mixamo FBX was supplied. The tests were added but could not be executed here.


## Visual graph editor tests

After applying the visual editor patch over the FBX/animation patch, rebuild
Editor (CMake discovers the new source files). The Graph Editor test target
checks the v1 JSON round trip, node positions, parameter/state rename and
deletion, transition creation, motion thresholds, real ImGui frames, mouse
node dragging, port-to-node linking, Ctrl+S persistence, sidebar layout, 2D
graph round trips, validation and blend-space weights.

```
cmake --build <build-folder> --config Debug --target CrashOutAnimationGraphEditorTests
ctest --test-dir <build-folder> -C Debug -R Editor.AnimationGraph --output-on-failure
```

The graph editor tests passed using the bundled ImGui sources in a Linux
headless build. The Windows Editor integration and live FBX rendering still
need to be verified in the project's native build environment.
