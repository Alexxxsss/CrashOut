#pragma once

#include <filesystem>

inline std::filesystem::path EditorScenePath()
{
    return std::filesystem::path(CRASHOUT_SOURCE_DIR)
        / "Sandbox"
        / "Scenes"
        / "CrashScene.json";
}