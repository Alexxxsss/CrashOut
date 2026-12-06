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
