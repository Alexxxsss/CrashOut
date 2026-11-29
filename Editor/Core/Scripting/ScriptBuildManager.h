#pragma once

#include <Windows.h>
#include <filesystem>
#include <optional>

class ScriptBuildManager
{
public:

    ScriptBuildManager() = default;
    ~ScriptBuildManager();

    ScriptBuildManager(const ScriptBuildManager&) = delete;

    ScriptBuildManager& operator=(
        const ScriptBuildManager&) = delete;

    void StartBuild();

    std::optional<bool> Update();

    bool IsBuilding() const
    {
        return myProcess != nullptr;
    }

    std::filesystem::path GetLogPath() const;

private:

    HANDLE myProcess = nullptr;
};