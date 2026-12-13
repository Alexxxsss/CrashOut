# Terrain component

Terrain is a normal ECS component, not a collection of generated scene entities. It works in the Editor scene view and the game render path, including play-mode clones, prefabs, save/load, duplication, and scene undo.

## Quick start

1. Create an empty entity in the hierarchy. Select **Add Component**, type "Terrain" in the search field, and select it. The picker also searches registered game scripts.
2. Select the entity in the scene view and press **F** to frame the terrain. Use the existing right-mouse camera navigation and mouse wheel to move closer.
3. In the Terrain tab of the Terrain Inspector enable **Paint in Scene view**. Select Raise, Lower, Smooth or Flatten, set radius and strength, and hold the left mouse button over the terrain. Release to commit the stroke (Ctrl+Z undoes it); Esc cancels an active stroke. Disable Paint mode to use the usual transform gizmos.
4. Open the **Texture** tab, enable painting, assign up to four ground textures, choose the layer to paint, and use the Texture tool. No texture is required to begin: the unassigned layers have distinct fallback colors. Each layer has independent **Tile size X / Y**, measured in terrain-local units (Y follows terrain Z). Smaller values repeat more frequently, and fractional tile sizes stay continuous at chunk boundaries. Reset returns to 4 × 4 units. Existing saves preserve the former repeats-per-chunk appearance until a layer is changed. Standard .material assets also support independent UV tile sizes (1 × 1 retains the original UVs).
5. In **Foliage**, use **+ Add** in Texture foliage, Tree mesh, or Mesh foliage. Select an asset and configure its settings before clicking Create. Texture foliage supports camera-facing billboards, crossed/single planes, alpha cutoff, tint and blending with the actual painted ground color. Mesh foliage supports slope alignment; trees stay upright. Mesh entries can set tint, optional diffuse and shadow casting. All entries have spacing, size range, width/height and ground offset. Select an entry, enable Paint in Scene view and scatter it. Right-click an entry for Edit or Remove. Apply updates existing placements (including size range); spacing affects future placements. Remove deletes every instance of that entry, even in unloaded chunks. Erase vegetation removes painted instances without deleting entries. Mesh pivots should be at ground level. Billboards face the camera instead of using random yaw.
6. In the **Settings** tab, toggle **Auto chunk streaming** to automatically load/unload terrain around the active editor/game camera. Turn it off to keep every chunk resident. **Load radius** controls the horizontal range in chunks. Toggle **Distance LOD** separately; the LOD distance is in terrain-local units. Set a larger Far Plane on runtime cameras for large landscapes.

## Wind and shadows

In **Terrain → Settings → Wind**, enable wind and set its terrain-local direction (0° = +X, 90° = +Z), strength, speed and gust amount. In each foliage entry's Create/Edit window set **Wind influence**: 0 is rigid, 1 uses full terrain wind, and 2 doubles it. Newly authored grass defaults to 1, mesh foliage to 0.6, trees to 0.15; upgraded entries use 0.5. Wind is a spatially coherent travelling wave and leans plants progressively with height, keeping ground-level pivots stationary. The same transform is used in the shadow pass. Wind settings are saved per terrain and per entry; time is transient and animates in both the editor and game. This is whole-plant sway, not individual branch or leaf simulation.

Directional shadows now fit the active camera's view instead of a fixed world-origin box. The default shadow distance is 256 world units, with automatic extension for high terrain overviews. Select the **Directional Light** and adjust **shadowDistance** (0 uses the default) if more distant objects need shadows. Longer distances trade shadow detail for coverage. A single 4096² shadow map is still finite; very distant objects or unloaded terrain are not guaranteed shadows. Texture foliage samples its alpha map with a separate clamped sampler, eliminating wraparound at card edges; terrain textures continue to tile. For persistent artifacts, inspect the source texture's alpha channel and mipmaps.

## Brushes and asset importing

Click an asset selector or drag a compatible asset from the project's Asset Browser. Choosing a file external to the project imports a copy into `Sandbox/Assets/Terrain/Brushes`, `Textures`, or `Models`, without overwriting existing files. Ground and vegetation texture slots accept PNG/JPG/BMP/TIFF/DDS; brush masks use WIC-readable PNG/JPG/BMP/TIFF (up to 4096 pixels per side). Brush masks multiply luminance and alpha by the soft round falloff; white applies the most influence, black applies none. Clear the mask for a procedural round brush. Three example masks are provided in the project: Soft, Ridge, Rocky.

## Architecture

- `TerrainData.h/.cpp`: platform-independent persistent height samples, four-weight splat data, deterministic brush operations, plant species and placements, chunk residency policy, LOD topology. A shared lattice stores boundary samples once, so neighbouring chunks agree. Sparse edits are kept even when their chunk isn't resident or is temporarily outside the configured terrain bounds.
- `TerrainComponent.h`: regular component deriving from TerrainData with a nonserialized render cache. Copying/instantiating terrain deliberately discards GPU state.
- `TerrainSystem.h/.cpp`: generates Model geometry with the procedural-mesh API, uses the ResourceManager for assets, and owns resident chunk GPU meshes and weight textures. It prepares the active chunk draw list for both the main render pass and the sun shadow pass. Unloading releases chunk-owned buffers and textures, not authored data. Shared assets follow existing ResourceManager cache lifetime. Streaming queues nearest chunks first (up to four new chunks per frame); there is half a chunk of unload hysteresis. LOD uses steps 1/2/4/8 with full-resolution shared boundaries and transition triangulation instead of skirts. The farthest detail band culls grass while retaining trees.
- `Shaders/Terrain.hlsl` and `TerrainFoliage.hlsl`: variants of the engine pixel shader, sharing its lighting and shadow reception, blended diffuse texture layers and alpha-cutout foliage cards.
- `SceneSerializer.cpp`: sparse data and asset paths are saved with the scene, prefab and clipboard. The generated buffers are not serialized.
- `Editor/Core/TerrainEditor.*` and `SceneViewControls`: import, inspector tools, raycast picking, brush preview, interpolated strokes, and per-stroke autosave/undo.

## Runtime API

```cpp
auto& terrain = scene.GetRegistry().AddComponent<TerrainComponent>(entity);
terrain.autoStreaming = true;
terrain.loadRadius = 2;
terrain.lodEnabled = true;
terrain.lodDistance = 48.0f;

CrashOut::TerrainBrush brush;
brush.tool = CrashOut::TerrainTool::Raise;
brush.radius = 6.0f;
brush.strength = 3.0f;
terrain.Paint(12.0f, 18.0f, brush, 1.0f / 60.0f, 42);
float localHeight = terrain.Height(12.0f, 18.0f);
```

All coordinates, height, spacing and radius are terrain-local. The entity's transform is applied for rendering and viewport picking. Set `autoStreaming=false` at any time to disable streaming. Texture tiling updates live; for direct C++ edits to layout, layer references, or raw samples, call `terrain.Touch()` to rebuild the render cache; brush methods mark affected chunks automatically. For foliage, call AddSpecies, select its returned index in brush.species and set the matching tool enum. EditSpecies updates an entry and preserves its instances; RemoveSpecies removes the entry and remaps remaining placement indices. Application and Editor pass their ResourceManager to the existing RenderSystem; custom rendering callers should pass theirs as the final argument as well.

## Current scope

This is bounded, editable heightfield terrain (1–16 chunks per axis, each with 32×32 cells), with four blended diffuse layers and multiple painted vegetation species. Streaming is camera-driven resident GPU chunk streaming, not an infinite procedural world or disk-streamed world partition. The CPU authoring data remains in the scene. The terrain is visual: no Box3D terrain collider is generated yet. Trees and mesh vegetation use individual draws (not GPU-instanced); cards are alpha tested and receive shadows, but do not cast opaque rectangular shadows. Mesh/tree diffuse textures are optional. Assets and GPU resources are loaded on the render thread with a bounded new-chunk budget.

## Validation

`Tests/TerrainTests.cpp` tests residency and hysteresis, LOD detail and shared topology edges, sculpt modes, height interpolation, normalized blend weights, imported-mask sampling, vegetation types/species/erase and preservation of authored data. The test target can also be compiled standalone without DirectX:

```sh
g++ -std=c++20 -I CrashOut Tests/TerrainTests.cpp CrashOut/Terrain/TerrainData.cpp -o terrain-tests
./terrain-tests
```

`Tests/SceneTests.cpp` includes terrain scene/clone persistence checks for Windows. Run the existing Windows CMake project and CTest to validate the editor and rendering path on a DirectX-capable machine. The CPU-only tests include the terrain JSON round trip and were run in a Linux environment; the DirectX editor, HLSL shaders and Windows scene test require a Windows build and were not executed here.
