#pragma once
#include <filesystem>
#include <stdexcept>
#include <string>

namespace CrashOut
{
    inline std::filesystem::path ParticleTexturePath(const std::string& value)
    {
        if (value.empty()) return {};
        auto path = std::filesystem::path(std::u8string(value.begin(), value.end()));
        if (path.empty() || path.has_root_path() || *path.begin() != L"Assets" ||
            !path.has_parent_path() || !path.has_filename())
            throw std::runtime_error("Particle texture must be inside Assets");
        for (const auto& part : path)
            if (part == L"..") throw std::runtime_error("Invalid particle texture path");
        return path.lexically_normal();
    }
}
