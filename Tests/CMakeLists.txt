add_executable(CrashOutEcsTests EcsTests.cpp)
target_include_directories(CrashOutEcsTests PRIVATE "${PROJECT_SOURCE_DIR}/CrashOut")

add_executable(CrashOutPhysicsTests PhysicsTests.cpp)
target_link_libraries(CrashOutPhysicsTests PRIVATE CrashOut)

add_test(NAME ECS.CreateDestroy   COMMAND CrashOutEcsTests entities)
add_test(NAME ECS.Components      COMMAND CrashOutEcsTests components)
add_test(NAME ECS.RemoveCallbacks COMMAND CrashOutEcsTests callbacks)
add_test(NAME Physics.DestroyEntity   COMMAND CrashOutPhysicsTests destroy-entity)
add_test(NAME Physics.RemoveComponents COMMAND CrashOutPhysicsTests remove-components)
add_test(NAME Physics.StressCreateDestroy COMMAND CrashOutPhysicsTests stress)
add_test(NAME Physics.StandaloneChild COMMAND CrashOutPhysicsTests standalone-child)
add_test(NAME Physics.CompoundChild COMMAND CrashOutPhysicsTests compound-child)

set_tests_properties(
    ECS.CreateDestroy ECS.Components ECS.RemoveCallbacks
    Physics.DestroyEntity Physics.RemoveComponents Physics.StressCreateDestroy
    Physics.StandaloneChild Physics.CompoundChild
    PROPERTIES TIMEOUT 30
)

add_executable(CrashOutSceneTests SceneTests.cpp)
target_link_libraries(CrashOutSceneTests PRIVATE CrashOut)
add_test(NAME Scene.RoundTripAndPlay COMMAND CrashOutSceneTests)
set_tests_properties(Scene.RoundTripAndPlay PROPERTIES TIMEOUT 30)

add_executable(CrashOutProfilerTests ProfilerTests.cpp)
target_link_libraries(CrashOutProfilerTests PRIVATE CrashOut)
add_test(NAME Profiler.FrameScopes COMMAND CrashOutProfilerTests)
set_tests_properties(Profiler.FrameScopes PROPERTIES TIMEOUT 30)

add_executable(CrashOutAnimationTests AnimationTests.cpp)
target_link_libraries(CrashOutAnimationTests PRIVATE CrashOut)
add_test(NAME Animation.SamplingBlendAndStateMachine COMMAND CrashOutAnimationTests)
set_tests_properties(Animation.SamplingBlendAndStateMachine PROPERTIES TIMEOUT 30)

# The graph editor document and ImGui panel do not require a D3D device.
add_executable(CrashOutAnimationGraphEditorTests
    AnimationGraphEditorTests.cpp
    "${PROJECT_SOURCE_DIR}/Editor/Core/AnimationGraph/AnimationGraphDocument.cpp"
    "${PROJECT_SOURCE_DIR}/Editor/Core/AnimationGraph/AnimationGraphPanel.cpp"
)
target_include_directories(CrashOutAnimationGraphEditorTests PRIVATE
    "${PROJECT_SOURCE_DIR}/CrashOut"
    "${PROJECT_SOURCE_DIR}/Editor/Core"
)
target_compile_definitions(CrashOutAnimationGraphEditorTests PRIVATE
    CRASHOUT_SOURCE_DIR="${PROJECT_SOURCE_DIR}"
)
target_link_libraries(CrashOutAnimationGraphEditorTests PRIVATE ImGui)
add_test(NAME Editor.AnimationGraph COMMAND CrashOutAnimationGraphEditorTests)
set_tests_properties(Editor.AnimationGraph PROPERTIES TIMEOUT 30)

# CPU-only terrain authoring/streaming logic can run without a D3D device.
add_executable(CrashOutTerrainTests TerrainTests.cpp
    "${PROJECT_SOURCE_DIR}/CrashOut/Terrain/TerrainData.cpp")
target_include_directories(CrashOutTerrainTests PRIVATE "${PROJECT_SOURCE_DIR}/CrashOut")
add_test(NAME Terrain.PaintAndStreaming COMMAND CrashOutTerrainTests)
set_tests_properties(Terrain.PaintAndStreaming PROPERTIES TIMEOUT 30)

# Compile every post-processing shader entry point (no GPU/window required).
add_executable(CrashOutPostProcessShaderTests PostProcessShaderTests.cpp)
target_compile_definitions(CrashOutPostProcessShaderTests PRIVATE CRASHOUT_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
target_link_libraries(CrashOutPostProcessShaderTests PRIVATE d3dcompiler dxguid)
add_test(NAME Renderer.PostProcessShaders COMMAND CrashOutPostProcessShaderTests)
set_tests_properties(Renderer.PostProcessShaders PROPERTIES TIMEOUT 60)

# Execute production compute skinning against the CPU math on D3D11 WARP.
add_executable(CrashOutGpuSkinningTests
    GpuSkinningTests.cpp
    "${PROJECT_SOURCE_DIR}/CrashOut/Renderer/GpuSkinning.cpp")
target_include_directories(CrashOutGpuSkinningTests PRIVATE "${PROJECT_SOURCE_DIR}/CrashOut")
target_compile_definitions(CrashOutGpuSkinningTests PRIVATE CRASHOUT_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
target_link_libraries(CrashOutGpuSkinningTests PRIVATE d3d11 d3dcompiler)
add_test(NAME Renderer.GpuSkinning COMMAND CrashOutGpuSkinningTests)
set_tests_properties(Renderer.GpuSkinning PROPERTIES TIMEOUT 60)

# Asset grid and navigation run against a headless ImGui context. Preview
# generation stays disabled in this test (no D3D device is supplied).
add_executable(CrashOutAssetBrowserTests
    AssetBrowserTests.cpp
    "${PROJECT_SOURCE_DIR}/Editor/Core/AssetBrowser.cpp"
    "${PROJECT_SOURCE_DIR}/Editor/Core/AssetThumbnails.cpp"
    "${PROJECT_SOURCE_DIR}/Editor/Core/Scripting/ScriptSource.cpp")
target_include_directories(CrashOutAssetBrowserTests PRIVATE "${PROJECT_SOURCE_DIR}/Editor/Core")
target_compile_definitions(CrashOutAssetBrowserTests PRIVATE CRASHOUT_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
target_link_libraries(CrashOutAssetBrowserTests PRIVATE CrashOut ImGui shell32 ole32 windowscodecs uuid)
add_test(NAME Editor.AssetBrowser COMMAND CrashOutAssetBrowserTests)
set_tests_properties(Editor.AssetBrowser PROPERTIES TIMEOUT 30)

# CPU FBX import, material sections and embedded texture extraction.
add_executable(CrashOutFbxMaterialTests FbxMaterialTests.cpp)
target_compile_definitions(CrashOutFbxMaterialTests PRIVATE CRASHOUT_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
target_link_libraries(CrashOutFbxMaterialTests PRIVATE CrashOut)
add_test(NAME FBX.MaterialsAndExtraction COMMAND CrashOutFbxMaterialTests)
set_tests_properties(FBX.MaterialsAndExtraction PROPERTIES TIMEOUT 90)

# Native shape geometry tests do not require a Direct3D device.
add_executable(CrashOutColliderGeometryTests ColliderGeometryTests.cpp)
target_link_libraries(CrashOutColliderGeometryTests PRIVATE CrashOut)
add_test(NAME Physics.ColliderGeometry COMMAND CrashOutColliderGeometryTests)
set_tests_properties(Physics.ColliderGeometry PROPERTIES TIMEOUT 30)

add_executable(CrashOutColliderTests ColliderTests.cpp)
target_link_libraries(CrashOutColliderTests PRIVATE CrashOut)
add_test(NAME Physics.AdditionalColliders COMMAND CrashOutColliderTests)
set_tests_properties(Physics.AdditionalColliders PROPERTIES TIMEOUT 30)

# Verify all shared terrain pixel variants and the card-only clamp sampler contract.
add_executable(CrashOutTerrainShaderTests TerrainShaderTests.cpp)
target_compile_definitions(CrashOutTerrainShaderTests PRIVATE CRASHOUT_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
target_link_libraries(CrashOutTerrainShaderTests PRIVATE d3dcompiler dxguid)
add_test(NAME Renderer.TerrainShaders COMMAND CrashOutTerrainShaderTests)
set_tests_properties(Renderer.TerrainShaders PROPERTIES TIMEOUT 30)

# CPU-only foliage range and camera-frustum checks.
add_executable(CrashOutFoliageVisibilityTests FoliageVisibilityTests.cpp)
target_include_directories(CrashOutFoliageVisibilityTests PRIVATE "${PROJECT_SOURCE_DIR}/CrashOut")
add_test(NAME Renderer.FoliageVisibility COMMAND CrashOutFoliageVisibilityTests)
set_tests_properties(Renderer.FoliageVisibility PROPERTIES TIMEOUT 30)

# CPU-only particle simulation and D3D11 shader compilation.
add_executable(CrashOutParticleTests ParticleTests.cpp
    "${PROJECT_SOURCE_DIR}/CrashOut/Particles/ParticleSimulation.cpp")
target_include_directories(CrashOutParticleTests PRIVATE "${PROJECT_SOURCE_DIR}/CrashOut")
add_test(NAME Particles.Simulation COMMAND CrashOutParticleTests)
set_tests_properties(Particles.Simulation PROPERTIES TIMEOUT 30)

add_executable(CrashOutParticleShaderTests ParticleShaderTests.cpp)
target_compile_definitions(CrashOutParticleShaderTests PRIVATE CRASHOUT_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
target_link_libraries(CrashOutParticleShaderTests PRIVATE d3dcompiler)
add_test(NAME Renderer.ParticleShaders COMMAND CrashOutParticleShaderTests)
set_tests_properties(Renderer.ParticleShaders PROPERTIES TIMEOUT 30)

# UI asset data is independent of the renderer.
add_executable(CrashOutUIAssetTests UIAssetTests.cpp
    "${PROJECT_SOURCE_DIR}/CrashOut/UI/UIAsset.cpp")
target_include_directories(CrashOutUIAssetTests PRIVATE "${PROJECT_SOURCE_DIR}/CrashOut" "${PROJECT_SOURCE_DIR}/Editor/Core")
add_test(NAME UI.AssetRoundTrip COMMAND CrashOutUIAssetTests)
set_tests_properties(UI.AssetRoundTrip PROPERTIES TIMEOUT 30)

# Headless editor layout and runtime controls (no GPU required).
add_executable(CrashOutUIEditorTests UIEditorTests.cpp
    "${PROJECT_SOURCE_DIR}/Editor/Core/UI/UIEditorPanel.cpp")
target_include_directories(CrashOutUIEditorTests PRIVATE "${PROJECT_SOURCE_DIR}/Editor/Core")
target_compile_definitions(CrashOutUIEditorTests PRIVATE CRASHOUT_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
target_link_libraries(CrashOutUIEditorTests PRIVATE CrashOut ImGui)
add_test(NAME UI.EditorAndControls COMMAND CrashOutUIEditorTests)
set_tests_properties(UI.EditorAndControls PROPERTIES TIMEOUT 30)

add_executable(CrashOutUICustomObjectTests UICustomObjectTests.cpp)
target_link_libraries(CrashOutUICustomObjectTests PRIVATE CrashOut)
add_test(NAME UI.CustomObjects COMMAND CrashOutUICustomObjectTests)
set_tests_properties(UI.CustomObjects PROPERTIES TIMEOUT 30)
