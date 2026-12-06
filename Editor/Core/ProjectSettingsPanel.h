#pragma once
#include "Core/ProjectSettings.h"
#include "Renderer/SkyboxRenderer.h"
#include <string>
#include "Scene/Scene.h"
class EditorDocument;

class ProjectSettingsPanel
{
public:
    void Init(Renderer& renderer);
    void Open() { myOpen = true; myFocusProject = true; }
    void Draw(HWND owner, Renderer& renderer, bool disabled);
    void OpenScene() { mySceneOpen = true; myFocusScene = true; }
    void DrawScene(HWND owner, Renderer& renderer, CrashOut::Scene& scene, EditorDocument& document, bool disabled);
    void DrawBackground(Renderer& renderer, Camera& camera, bool editorView, const CrashOut::Scene& scene);

private:
    CrashOut::ProjectSettings mySettings;
    CrashOut::ProjectSettings myDraft;
    SkyboxRenderer mySkybox;
    bool myOpen = false;
    bool mySceneOpen=false;
    bool myFocusProject = false;
    bool myFocusScene = false;
    std::string myLoadedSkybox, mySceneStatus;
    std::string myStatus;
};
