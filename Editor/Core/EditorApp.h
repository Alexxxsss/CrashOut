#pragma once
#include "CrashOut/Core/Engine.h"
#include "CrashOut/Scene/Scene.h"
#include "CrashOut/Renderer/DebugDraw/GizmoSystem.h"
#include "EditorWindow.h"
#include "Resources/ResourceManager.h"
#include "Renderer/SceneRenderTarget.h"
#include "Renderer/PostProcessSystem.h"
#include "InspectorPanel/Inspector.h"
#include "HierarchyPanel/Hierarchy.h"
#include "Scene/SceneRuntime.h"
#include "Scripting/ScriptRegistry.h"
#include "Scripting/ScriptModule.h"
#include "Scripting/ScriptBuildManager.h"
#include "Build/GameBuildPanel.h"
#include "EditorDocument.h"
#include "AssetBrowser.h"
#include "AnimationGraph/AnimationGraphPanel.h"
#include "UI/UIEditorPanel.h"
#include "SceneViewControls.h"
#include "ProjectSettingsPanel.h"
#include "ProfilerPanel.h"
#include "ConsolePanel.h"
#include <string>
#include <optional>
class EditorApp
{
public:
	EditorApp() = default;
	~EditorApp() = default;
	void OnResize(UINT width, UINT height);
	void Resized();
	int Init();
	int Update(std::chrono::steady_clock::time_point frameStart);
	void Shutdown();


	EditorWindow& GetEditorWindow()
	{
		return editorWindow;
	}

private:
	const UINT myScreenWidth = 1280;
	const UINT myScreenHeight = 720;
	EditorWindow editorWindow;
	Renderer renderer;
	ResourceManager resources{ renderer };
	Camera editorCamera;
	Camera gameCamera;
	EditorDocument document;
	Inspector inspector{ resources, document };
	Hierarchy hierarchy{ document, resources };
    SceneViewControls sceneView;
	AssetBrowser assetBrowser;
    AnimationGraphPanel animationGraph;
    UIEditorPanel uiEditor;
	RenderSystem renderSystem;
	LightingSystem lightingSystem;
	ShadowSystem shadowSystem;
	SceneRenderTarget sceneTarget;
    PostProcessSystem postProcess;
	RasterState myRasterState;
	std::shared_ptr<Texture> defaultTexture;
	std::shared_ptr<Material> defaultMaterial;
	std::shared_ptr<Shader> shader;
	std::unique_ptr<CrashOut::Scene> scene;
    std::unique_ptr<CrashOut::Scene> previousScene;
    std::filesystem::path previousScenePath;
    std::optional<EditorDocument> previousDocument;
    Entity previousSelection = 0;
    bool previousGameCamera = false;
    bool buildAndReloadOnStart = true;
    bool startInFullscreen = false;
    bool playAfterScriptBuild = false;
    Camera previousEditorCamera;

    bool CanEditAssets() const;
    bool BuildAndReloadScripts();
    void StartPlay();
    void RequestPlay();
    void DrawPlayOptions();
    void StepSceneEdit(bool redo);
    void PerformSceneClipboard(Hierarchy::ClipboardAction action);
    void HandleAssetRequest(const AssetBrowser::Request& request);
    void ReturnToScene();
	ID3D11Device* device;
	ID3D11DeviceContext* context;
	IDXGISwapChain* swapChain;
	ImGuiIO* io;
	GizmoSystem myGizmoSystem;


	Entity selectedEntity = 0;
	bool useGameCamera = false;
	bool useGizmos = false;
	ProfilerPanel profilerPanel;
	ConsolePanel myConsolePanel;
	CommonUtilities::InputHandler* inputHandler;

	CrashOut::ScriptModule scriptModule;
	CrashOut::SceneRuntime runtime;

	ScriptBuildManager scriptBuildManager;
	GameBuildPanel gameBuildPanel;
    ProjectSettingsPanel projectSettingsPanel;

	std::string scriptBuildStatus = "Ready";
};