#pragma once
#include <array>
#include <filesystem>
#include <string>
#include <vector>

namespace CrashOut
{
    enum class WindowMode { Windowed, Borderless, Fullscreen };

    struct SplashScreenItem
    {
        std::string assetPath; // Relative path under Assets/, .png or .mp4
        // PNG options
        float duration = 2.5f;
        float fadeIn = 0.6f;
        float fadeOut = 0.6f;
        // MP4 options
        float playbackSpeed = 1.0f;
        // Shared options
        bool skippable = true;
        std::array<float, 3> baseColor{ 0.0f, 0.0f, 0.0f };

        bool IsVideo() const;
    };

    struct ProjectSettings
    {
        std::string skyboxPath; // Legacy migration only; current environments live in Scene.
        bool previewSkybox = true;
        WindowMode windowMode = WindowMode::Windowed;
        int width = 1280;
        int height = 720;
        bool vsync = true;
        bool resizable = true;

        std::vector<SplashScreenItem> splashScreens;
        float splashGapSeconds = 0.35f;
        std::array<float, 3> splashGapColor{ 0.0f, 0.0f, 0.0f };

        void Validate() const;
        static ProjectSettings Load(const std::filesystem::path& file);
        void Save(const std::filesystem::path& file) const;
    };
}
