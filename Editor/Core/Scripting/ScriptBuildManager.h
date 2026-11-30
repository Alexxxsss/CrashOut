#pragma once

#include <Windows.h>
#include <filesystem>
#include <optional>

class ScriptBuildManager
{
public:

    enum class Target { Scripts, Game };

    explicit ScriptBuildManager(Target target = Target::Scripts)
        : myTarget(target) {}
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

    Target myTarget;
    HANDLE myProcess = nullptr;
};