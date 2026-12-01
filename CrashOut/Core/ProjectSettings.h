#pragma once
#include <filesystem>
#include <string>

namespace CrashOut
{
    enum class WindowMode { Windowed, Borderless, Fullscreen };

    struct ProjectSettings
    {
        std::string skyboxPath; // UTF-8 path relative to the project root.
        bool previewSkybox = true;
        WindowMode windowMode = WindowMode::Windowed;
        int width = 1280;
        int height = 720;
        bool vsync = true;
        bool resizable = true;

        void Validate() const;
        static ProjectSettings Load(const std::filesystem::path& file);
        void Save(const std::filesystem::path& file) const;
    };
}
