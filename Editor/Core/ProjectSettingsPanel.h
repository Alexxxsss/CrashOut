#pragma once
#include "Core/ProjectSettings.h"
#include "Renderer/SkyboxRenderer.h"
#include <string>

class ProjectSettingsPanel
{
public:
    void Init(Renderer& renderer);
    void Open() { myOpen = true; }
    void Draw(HWND owner, Renderer& renderer, bool disabled);
    void DrawBackground(Renderer& renderer, Camera& camera, bool editorView);

private:
    CrashOut::ProjectSettings mySettings;
    CrashOut::ProjectSettings myDraft;
    SkyboxRenderer mySkybox;
    bool myOpen = false;
    std::string myStatus;
};
