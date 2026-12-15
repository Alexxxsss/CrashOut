cmake_minimum_required(VERSION 3.22)

project(CrashOutRoot LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Use the shared MSVC runtime.
# Debug: /MDd
# Release: /MD
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY
        "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL"
    )
endif()

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY
    ${CMAKE_SOURCE_DIR}/bin/$<CONFIG>
)

set(CMAKE_LIBRARY_OUTPUT_DIRECTORY
    ${CMAKE_SOURCE_DIR}/bin/$<CONFIG>
)

set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY
    ${CMAKE_SOURCE_DIR}/bin/$<CONFIG>
)

include(CTest)

# Shared ImGui target for the editor and game UI runtime.
set(IMGUI_DIR "${PROJECT_SOURCE_DIR}/Editor/External/ImGui")

add_library(ImGui STATIC
    ${IMGUI_DIR}/imgui.cpp
    ${IMGUI_DIR}/imgui_demo.cpp
    ${IMGUI_DIR}/imgui_draw.cpp
    ${IMGUI_DIR}/imgui_tables.cpp
    ${IMGUI_DIR}/imgui_widgets.cpp
)

target_include_directories(ImGui PUBLIC
    ${IMGUI_DIR}
    ${IMGUI_DIR}/backends
)

# ============================================================
# ImGui backends
# ============================================================
target_sources(ImGui PRIVATE
    ${IMGUI_DIR}/backends/imgui_impl_win32.cpp
    ${IMGUI_DIR}/backends/imgui_impl_dx11.cpp
)

target_link_libraries(ImGui PRIVATE
    d3d11
    d3dcompiler
    dwmapi
    gdi32
)


add_subdirectory(CrashOut)
add_subdirectory(GameScripts)
add_subdirectory(Sandbox)
add_subdirectory(Editor)

if(BUILD_TESTING)
    add_subdirectory(Tests)
endif()