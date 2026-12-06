#include "ProjectSettings.h"
#include <External/nlohmann/json.hpp>
#include <windows.h>
#include <fstream>
#include <stdexcept>
#include <system_error>

namespace CrashOut
{
    using Json = nlohmann::json;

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
    }

    ProjectSettings ProjectSettings::Load(const std::filesystem::path& file)
    {
        ProjectSettings settings;
        if (!std::filesystem::exists(file)) return settings;
        std::ifstream input(file);
        if (!input) throw std::runtime_error("Cannot open ProjectSettings.json.");
        auto j = Json::parse(input);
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
