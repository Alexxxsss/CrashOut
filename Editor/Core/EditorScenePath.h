#pragma once

#include <filesystem>
#include <string>

inline std::filesystem::path EditorProjectRoot()
{
    return std::filesystem::path(CRASHOUT_SOURCE_DIR) / "Sandbox";
}

inline std::filesystem::path EditorScenePath()
{
    return EditorProjectRoot() / "Scenes" / "CrashScene.json";
}

inline std::string EditorPathText(const std::filesystem::path& path)
{
    const auto text = path.generic_u8string();
    return std::string(text.begin(), text.end());
}
