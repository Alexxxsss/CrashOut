file(GLOB_RECURSE CRASHOUT_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/*.h"
)

# Exclude external libraries to prevent double compilation
list(FILTER CRASHOUT_SOURCES EXCLUDE REGEX "/External/box3d-main/")
list(FILTER CRASHOUT_SOURCES EXCLUDE REGEX "/External/DirectXTK/")
list(FILTER CRASHOUT_SOURCES EXCLUDE REGEX "/External/nlohmann/")

# Create engine library
add_library(CrashOut SHARED ${CRASHOUT_SOURCES})

set_target_properties(CrashOut PROPERTIES
    WINDOWS_EXPORT_ALL_SYMBOLS ON
)
target_compile_definitions(CrashOut PRIVATE
    CRASHOUT_BUILD_DLL
    _WIN32_WINNT=0x0A00
)

# Box3D
add_subdirectory(External/box3d-main)

# DirectXTK configuration
set(BUILD_TOOLS OFF CACHE BOOL "" FORCE)
set(BUILD_XAUDIO_WIN8 OFF CACHE BOOL "" FORCE)
set(BUILD_XAUDIO_WIN10 ON CACHE BOOL "" FORCE)
set(BUILD_XAUDIO_REDIST OFF CACHE BOOL "" FORCE)

# DirectXTK
add_subdirectory(External/DirectXTK)

# Include directories
target_include_directories(CrashOut PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/External/nlohmann
)

# Link libraries
target_link_libraries(CrashOut PUBLIC
    box3d::box3d
    DirectXTK
    d3d11
    d3dcompiler
    dxgi
    ole32
    cabinet
    mfplat
    mfreadwrite
    mfuuid
)
# FBX import. Override FETCHCONTENT_SOURCE_DIR_ASSIMP to use a local Assimp checkout.
include(FetchContent)
function(crashout_add_assimp)
    set(BUILD_SHARED_LIBS OFF)
    set(ASSIMP_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(ASSIMP_BUILD_ASSIMP_TOOLS OFF CACHE BOOL "" FORCE)
    set(ASSIMP_INSTALL OFF CACHE BOOL "" FORCE)
    set(ASSIMP_WARNINGS_AS_ERRORS OFF CACHE BOOL "" FORCE)
    set(ASSIMP_BUILD_ZLIB ON CACHE BOOL "" FORCE)
    set(ASSIMP_BUILD_ALL_IMPORTERS_BY_DEFAULT OFF CACHE BOOL "" FORCE)
    set(ASSIMP_BUILD_FBX_IMPORTER ON CACHE BOOL "" FORCE)
    set(ASSIMP_BUILD_ALL_EXPORTERS_BY_DEFAULT OFF CACHE BOOL "" FORCE)
    set(ASSIMP_NO_EXPORT ON CACHE BOOL "" FORCE)
    FetchContent_Declare(assimp
        GIT_REPOSITORY https://github.com/assimp/assimp.git
        GIT_TAG v5.4.3
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(assimp)
endfunction()
crashout_add_assimp()
target_link_libraries(CrashOut PRIVATE assimp::assimp)
