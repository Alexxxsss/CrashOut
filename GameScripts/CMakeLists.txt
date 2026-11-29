
file(GLOB SCRIPT_HEADERS CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/Scripts/*.h"
)

file(GLOB_RECURSE SCRIPT_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/Scripts/*.cpp"
)

set(REGISTRATION_INCLUDES
    "#include \"RegisterScripts.h\"\n"
)

set(REGISTRATION_BODY "")

foreach(SCRIPT_HEADER IN LISTS SCRIPT_HEADERS)

    get_filename_component(
        SCRIPT_FILE "${SCRIPT_HEADER}" NAME
    )

    get_filename_component(
        SCRIPT_NAME "${SCRIPT_HEADER}" NAME_WE
    )

    string(APPEND REGISTRATION_INCLUDES
        "#include \"Scripts/${SCRIPT_FILE}\"\n"
    )

    string(APPEND REGISTRATION_BODY
        "    Register_${SCRIPT_NAME}(registry);\n"
    )

endforeach()

file(GENERATE
    OUTPUT
        "${CMAKE_CURRENT_BINARY_DIR}/RegisterScripts.cpp"

    CONTENT
"${REGISTRATION_INCLUDES}
void RegisterGameScripts(
    CrashOut::ScriptRegistry& registry)
{
${REGISTRATION_BODY}
}
"
)

add_library(GameScripts SHARED
    ${SCRIPT_HEADERS}
    ${SCRIPT_SOURCES}
    "${CMAKE_CURRENT_BINARY_DIR}/RegisterScripts.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/ModuleEntry.cpp"
)

target_link_libraries(GameScripts PRIVATE
    CrashOut
)

target_include_directories(GameScripts PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
)

# Avoid PDB conflicts during script hot reloading.
if(MSVC)
    target_link_options(GameScripts PRIVATE
        /INCREMENTAL:NO
        /DEBUG:NONE
    )
endif()
