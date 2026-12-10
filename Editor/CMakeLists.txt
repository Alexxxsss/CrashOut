# ============================================================
# Editor source files
# ============================================================
file(GLOB_RECURSE EDITOR_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/*.h"
)


# Exclude ImGui from the Editor source collection
list(FILTER EDITOR_SOURCES EXCLUDE REGEX "/External/")
# ============================================================
# ImGui
# ============================================================
set(IMGUI_DIR "${CMAKE_CURRENT_SOURCE_DIR}/External/ImGui")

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
# Example: Win32 + DirectX 11
# Uncomment if CrashOut uses these APIs.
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

# ============================================================
# Boost.PFR
# ============================================================
set(BOOST_PFR_DIR "${CMAKE_CURRENT_SOURCE_DIR}/External/Boost.PFR")

add_library(BoostPFR INTERFACE)

target_include_directories(BoostPFR SYSTEM INTERFACE
    "${BOOST_PFR_DIR}/include"
)

target_compile_features(BoostPFR INTERFACE cxx_std_20)

add_library(Boost::pfr ALIAS BoostPFR)



# ============================================================
# Editor executable
# ============================================================
add_executable(Editor
    ${EDITOR_SOURCES}
)


# Locate the Visual Studio compiler environment.
get_filename_component(
    MSVC_COMPILER_DIR
    "${CMAKE_CXX_COMPILER}"
    DIRECTORY
)

get_filename_component(
    MSVC_VC_DIR
    "${MSVC_COMPILER_DIR}/../../../../../.."
    ABSOLUTE
)

set(VCVARS_PATH
    "${MSVC_VC_DIR}/Auxiliary/Build/vcvars64.bat"
)

if(NOT EXISTS "${VCVARS_PATH}")
    message(FATAL_ERROR
        "Cannot locate vcvars64.bat: ${VCVARS_PATH}"
    )
endif()

# Convert paths to Windows format.
string(REPLACE "/" "\\" VCVARS_NATIVE
    "${VCVARS_PATH}"
)

string(REPLACE "/" "\\" CMAKE_NATIVE
    "${CMAKE_COMMAND}"
)

string(REPLACE "/" "\\" BUILD_DIR_NATIVE
    "${CMAKE_BINARY_DIR}"
)

# Generate both compilation commands.
foreach(BUILD_TARGET IN ITEMS GameScripts GameRuntime)
file(GENERATE
    OUTPUT "${CMAKE_BINARY_DIR}/Build${BUILD_TARGET}-$<CONFIG>.cmd"
    CONTENT
"@echo off
call \"${VCVARS_NATIVE}\"
if errorlevel 1 exit /b 1

\"${CMAKE_NATIVE}\" --build \"${BUILD_DIR_NATIVE}\" --target ${BUILD_TARGET} --config \"$<CONFIG>\"

exit /b %errorlevel%
"
    NEWLINE_STYLE WIN32
)
endforeach()

# List the executable and all CMake-known runtime DLLs for packaging.
file(GENERATE
    OUTPUT "${CMAKE_BINARY_DIR}/GameExportFiles-$<CONFIG>.txt"
    CONTENT "$<TARGET_FILE:GameRuntime>\n$<TARGET_FILE:GameScripts>\n$<JOIN:$<TARGET_RUNTIME_DLLS:GameRuntime>,\n>\n$<JOIN:$<TARGET_RUNTIME_DLLS:GameScripts>,\n>\n"
)



target_compile_definitions(Editor PRIVATE
    CRASHOUT_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"
    CRASHOUT_BUILD_DIR=L\"${CMAKE_BINARY_DIR}\"
    CRASHOUT_CMAKE_COMMAND=L\"${CMAKE_COMMAND}\"
    CRASHOUT_BUILD_CONFIG=L\"$<CONFIG>\"
    CRASHOUT_SCRIPT_DLL=L\"$<TARGET_FILE:GameScripts>\"
)

target_link_libraries(Editor PRIVATE
    CrashOut
    ImGui
    Boost::pfr
    comdlg32
    windowscodecs
    psapi
    ole32
    shell32
    uuid
)

add_dependencies(Editor GameScripts)

target_include_directories(Editor PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/Core
    ${CMAKE_CURRENT_SOURCE_DIR}/../../CrashOut
    ${PROJECT_SOURCE_DIR}
)


# ======================
# OTHER STUFF
# ======================




# ============================================================
# Visual Studio debugger settings
# ============================================================
set_target_properties(Editor PROPERTIES
    VS_DEBUGGER_COMMAND "${CMAKE_SOURCE_DIR}/bin/$<CONFIG>/Editor.exe"
    VS_DEBUGGER_WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}/bin/$<CONFIG>"
)



# ============================================================
# Copy shaders and assets
# ============================================================

add_custom_command(TARGET Editor POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${PROJECT_SOURCE_DIR}/CrashOut/Shaders"
        "$<TARGET_FILE_DIR:Editor>/Shaders"

    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${PROJECT_SOURCE_DIR}/Sandbox/Assets"
        "$<TARGET_FILE_DIR:Editor>/Assets"

    VERBATIM
)
