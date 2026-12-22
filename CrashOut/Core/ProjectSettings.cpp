#include "ProjectSettings.h"
#include "Core/AssetPack.h"
#include <External/nlohmann/json.hpp>
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cwctype>
#include <fstream>
#include <stdexcept>
#include <system_error>

namespace CrashOut
{
    using Json = nlohmann::json;

    bool SplashScreenItem::IsVideo() const
    {
        auto ext = std::filesystem::u8path(assetPath).extension().wstring();
        std::transform(ext.begin(), ext.end(), ext.begin(), [](wchar_t c)
        {
            return static_cast<wchar_t>(std::towlower(c));
        });
        return ext == L".mp4";
    }

    void ProjectSettings::Validate() const
    {
        if (width < 320 || width > 7680 || height < 200 || height > 4320)
            throw std::runtime_error("Invalid game window resolution (320-7680 x 200-4320).");
        if (windowMode != WindowMode::Windowed && windowMode != WindowMode::Borderless &&
            windowMode != WindowMode::Fullscreen)
            throw std::runtime_error("Invalid window mode.");
        if (!skyboxPath.empty())
        {
            auto path = std::filesystem::u8path(skyboxPath);
            if (path.has_root_path() || path.begin() == path.end() || *path.begin() != L"Assets")
                throw std::runtime_error("Skybox must be inside Assets.");
            for (const auto& part : path)
                if (part == L"..") throw std::runtime_error("Invalid skybox path.");
        }
        auto validColor = [](const std::array<float, 3>& c)
        {
            return std::isfinite(c[0]) && c[0] >= 0.0f && c[0] <= 1.0f &&
                   std::isfinite(c[1]) && c[1] >= 0.0f && c[1] <= 1.0f &&
                   std::isfinite(c[2]) && c[2] >= 0.0f && c[2] <= 1.0f;
        };
        if (!std::isfinite(splashGapSeconds) || splashGapSeconds < 0.0f || splashGapSeconds > 10.0f)
            throw std::runtime_error("Splash screen gap must be between 0 and 10 seconds.");
        if (!validColor(splashGapColor))
            throw std::runtime_error("Invalid splash gap color.");
        for (const auto& item : splashScreens)
        {
            if (item.assetPath.empty())
                throw std::runtime_error("Splash screen asset path cannot be empty.");
            auto path = std::filesystem::u8path(item.assetPath);
            if (path.has_root_path() || path.begin() == path.end() || *path.begin() != L"Assets")
                throw std::runtime_error("Splash screens must be inside Assets.");
            for (const auto& part : path)
                if (part == L"..") throw std::runtime_error("Invalid splash screen path.");
            auto ext = path.extension().wstring();
            std::transform(ext.begin(), ext.end(), ext.begin(), [](wchar_t c)
            {
                return static_cast<wchar_t>(std::towlower(c));
            });
            if (ext != L".png" && ext != L".mp4")
                throw std::runtime_error("Splash screens must be .png or .mp4 files.");
            if (!std::isfinite(item.duration) || item.duration < 0.1f || item.duration > 60.0f)
                throw std::runtime_error("Splash screen duration must be between 0.1 and 60 seconds.");
            if (!std::isfinite(item.fadeIn) || item.fadeIn < 0.0f || item.fadeIn > 15.0f ||
                !std::isfinite(item.fadeOut) || item.fadeOut < 0.0f || item.fadeOut > 15.0f)
                throw std::runtime_error("Splash fade times must be between 0 and 15 seconds.");
            if (!std::isfinite(item.playbackSpeed) || item.playbackSpeed < 0.25f || item.playbackSpeed > 4.0f)
                throw std::runtime_error("Splash video speed must be between 0.25x and 4.0x.");
            if (!validColor(item.baseColor))
                throw std::runtime_error("Invalid splash base color.");
        }
    }

    ProjectSettings ProjectSettings::Load(const std::filesystem::path& file)
    {
        ProjectSettings settings;
        Json j;
        if (auto packed = AssetPack::ReadText(file))
        {
            j = Json::parse(*packed);
        }
        else
        {
            if (!std::filesystem::exists(file)) return settings;
            std::ifstream input(file);
            if (!input) throw std::runtime_error("Cannot open ProjectSettings.json.");
            j = Json::parse(input);
        }
        if (!j.is_object() || j.value("version", 1) != 1)
            throw std::runtime_error("Unsupported project settings format.");
        settings.skyboxPath = j.value("skybox", settings.skyboxPath);
        settings.previewSkybox = j.value("preview_skybox", settings.previewSkybox);
        const auto mode = j.value("window_mode", std::string("windowed"));
        if (mode == "windowed") settings.windowMode = WindowMode::Windowed;
        else if (mode == "borderless") settings.windowMode = WindowMode::Borderless;
        else if (mode == "fullscreen") settings.windowMode = WindowMode::Fullscreen;
        else throw std::runtime_error("Invalid window mode.");
        settings.width = j.value("width", settings.width);
        settings.height = j.value("height", settings.height);
        settings.vsync = j.value("vsync", settings.vsync);
        settings.resizable = j.value("resizable", settings.resizable);
        settings.splashGapSeconds = j.value("splash_gap_seconds", settings.splashGapSeconds);
        if (j.contains("splash_gap_color") && j.at("splash_gap_color").is_array() && j.at("splash_gap_color").size() == 3)
            j.at("splash_gap_color").get_to(settings.splashGapColor);
        if (j.contains("splash_screens") && j.at("splash_screens").is_array())
        {
            for (const auto& entry : j.at("splash_screens"))
            {
                if (!entry.is_object()) continue;
                SplashScreenItem item;
                item.assetPath = entry.value("asset", std::string{});
                item.duration = entry.value("duration", item.duration);
                item.fadeIn = entry.value("fade_in", item.fadeIn);
                item.fadeOut = entry.value("fade_out", item.fadeOut);
                item.playbackSpeed = entry.value("speed", item.playbackSpeed);
                item.skippable = entry.value("skippable", item.skippable);
                if (entry.contains("base_color") && entry.at("base_color").is_array() && entry.at("base_color").size() == 3)
                    entry.at("base_color").get_to(item.baseColor);
                settings.splashScreens.push_back(std::move(item));
            }
        }
        settings.Validate();
        return settings;
    }

    void ProjectSettings::Save(const std::filesystem::path& file) const
    {
        Validate();
        const char* mode = windowMode == WindowMode::Windowed ? "windowed" :
            windowMode == WindowMode::Borderless ? "borderless" : "fullscreen";
        Json j = {{"version", 1},
            {"window_mode", mode}, {"width", width}, {"height", height},
            {"vsync", vsync}, {"resizable", resizable}};
        if (!skyboxPath.empty() || !previewSkybox) { j["skybox"]=skyboxPath; j["preview_skybox"]=previewSkybox; }
        if (!splashScreens.empty() || splashGapSeconds != 0.35f || splashGapColor != std::array<float, 3>{ 0.0f, 0.0f, 0.0f })
        {
            j["splash_gap_seconds"] = splashGapSeconds;
            j["splash_gap_color"] = splashGapColor;
            Json list = Json::array();
            for (const auto& item : splashScreens)
            {
                list.push_back({
                    {"asset", item.assetPath},
                    {"duration", item.duration},
                    {"fade_in", item.fadeIn},
                    {"fade_out", item.fadeOut},
                    {"speed", item.playbackSpeed},
                    {"skippable", item.skippable},
                    {"base_color", item.baseColor}
                });
            }
            j["splash_screens"] = std::move(list);
        }
        auto temp = file;
        temp += L".tmp";
        std::ofstream output(temp, std::ios::binary | std::ios::trunc);
        if (!output) throw std::runtime_error("Cannot write project settings.");
        output << j.dump(2) << '\n';
        output.close();
        if (!output) throw std::runtime_error("Cannot write project settings.");
        if (!MoveFileExW(temp.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            throw std::system_error(GetLastError(), std::system_category(), "Cannot save project settings");
    }
}
