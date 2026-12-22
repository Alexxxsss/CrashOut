#pragma once

#include "Scripting/ScriptBuildManager.h"
#include <array>
#include <filesystem>
#include <string>
#include <vector>

namespace CrashOut { class Scene; }
class EditorDocument;

class GameBuildPanel
{
public:
    void Draw(HWND owner, const CrashOut::Scene& scene, EditorDocument& document, bool unavailable);
    void Update();
    void Open() { myOpen = true; myRefreshOnOpen = true; }
    bool IsBuilding() const { return myBuilder.IsBuilding(); }

private:
    void RefreshScenes(const std::filesystem::path& scenePath);
    void ExportFiles();

    ScriptBuildManager myBuilder{ScriptBuildManager::Target::Game};
    std::vector<std::filesystem::path> myScenes;
    std::filesystem::path myStartScene;
    std::filesystem::path myOutputFolder;
    std::array<char, 256> myGameName{"MyGame"};
    std::filesystem::path myIconPath;
    std::string myStatus;
    bool myOpen = false;
    bool myRefreshOnOpen = false;
    bool myPackAssets = true;
    bool myShowConsole = true;
};
