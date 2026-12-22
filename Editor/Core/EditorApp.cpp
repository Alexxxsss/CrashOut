#include "CrashOut/UI/UIImGui.h"
#include <iostream>
#include <string>
#include "EditorWindow.h"
#include "CrashOut/Renderer/Renderer.h"
#include "CrashOut/Core/Engine.h"
#include <imgui.h>
#include <imgui_impl_win32.h>
#include <imgui_impl_dx11.h>
#include "InspectorPanel/Inspector.h"
#include "AssetDragDrop.h"
#include "HierarchyPanel/Hierarchy.h"
#include "Scene/Scene.h"
#include "Scene/SceneSerializer.h"
#include "Ecs/TransformSystem.h"
#include "Particles/ParticleSystem.h"
#include "Resources/ResourceManager.h"
#include "Core/AssetPath.h"
#include "Renderer/SceneRenderTarget.h"
#include "Renderer/Texture.h"
#include "EditorApp.h"
#include "EditorTheme.h"
#include "EditorScenePath.h"
#include "CrashOut/Core/Debug.h"
#include <fstream>
#include <cstdio>
#include "Scripting/ScriptBuildManager.h"
#include "Scripting/ScriptGenerator.h"
#include "Scripting/ScriptSource.h"
#include <cwctype>
#include <algorithm>

namespace
{
    // Keep controls on the same row when there is room, but let a narrow
    // docked toolbar wrap instead of clipping the later controls.
    void ToolbarInline(float nextWidth)
    {
        ImGui::SameLine(0.0f, 4.0f);
        if (ImGui::GetContentRegionAvail().x < nextWidth)
        {
            ImGui::NewLine();
        }
    }
}

int EditorApp::Init()
{
	CrashOut::Debug::InstallStreamRedirectors();
	CrashOut::Debug::Log("CrashOut Editor initialized.", "Editor");

	editorWindow.StartUpWindow(1280, 720, L"CrashOut");
	HWND hwnd = editorWindow.GetHwnd();

	renderer.Initialize(hwnd, 1280, 720);
	myGizmoSystem.Init(&renderer);

	try
	{
		scriptModule.Load(
			CrashOut::AssetPath(L"GameScripts.dll")
		);
	}
	catch (const std::exception& e)
	{
		std::cerr
			<< "[Scripts] "
			<< e.what()
			<< '\n';
	}


	device = renderer.GetDevice();
    assetBrowser.SetPreviewDevice(device);
	context = renderer.GetContext();
	swapChain = renderer.GetSwapChain();


	
	myRasterState.Init(&renderer);
	
	


	lightingSystem.Init(renderer);
	shadowSystem.Init(renderer);

	

	editorCamera.Init(1280, 720);
    editorCamera.UpdateClipPlanes(.1f, 50000.f);

	shader = resources.LoadShader(
		CrashOut::AssetPath(L"Shaders/Vertex.hlsl"),
		CrashOut::AssetPath(L"Shaders/Pixel.hlsl")
	);

    resources.SetAssetRoot(EditorProjectRoot());
    projectSettingsPanel.Init(renderer);
	defaultTexture = resources.LoadTexture(
		resources.ResolveAssetPath(
			L"Assets/Textures/PrototypeTexture.png"
		).wstring()
	);

	defaultMaterial = resources.CreateMaterial(
		"DefaultMaterial", defaultTexture
	);

	scene = CrashOut::SceneSerializer::Load(
		document.path,
		resources
	);
    document.ResetHistory(*scene);






	
	IMGUI_CHECKVERSION();
	ImGui::CreateContext();
	io = &ImGui::GetIO();
	io->ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
	io->ConfigFlags |= ImGuiConfigFlags_DockingEnable;
	//io->ConfigFlags |= ImGuiConfigFlags_ViewportsEnable;

	EditorTheme::LoadFonts();
	EditorTheme::ApplyCrashOutTheme();
	ImGui_ImplWin32_Init(hwnd);
	ImGui_ImplDX11_Init(device, context);


	inputHandler = editorWindow.GetInputHandler();
    editorWindow.SetCloseCallback([this]()
    {
        if (!scene) return true;
        sceneView.Finish(*scene, document);
        document.RecordEdit(*scene);
        if (!document.IsDirty()) return true;
        // Closing must not silently save or discard a modified scene.
        return MessageBoxW(editorWindow.GetHwnd(),
            L"The current scene or prefab has unsaved changes.\n\n"
            L"Close without saving? Choose No to return and press Ctrl+S.",
            L"Unsaved changes", MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) == IDYES;
    });


	return 0;
}

bool EditorApp::CanEditAssets() const
{
    return !runtime.IsPlaying() && !scriptBuildManager.IsBuilding() &&
        !gameBuildPanel.IsBuilding();
}

// The existing asynchronous GameScripts target build reloads its DLL only
// after a successful compilation (see Update). Keep all entry points in sync.
bool EditorApp::BuildAndReloadScripts()
{
    if (!CanEditAssets()) return false;
    try
    {
        scriptBuildManager.StartBuild();
        scriptBuildStatus = "Compiling GameScripts...";
        return scriptBuildManager.IsBuilding();
    }
    catch (const std::exception& e) { scriptBuildStatus = e.what(); }
    return false;
}

void EditorApp::StartPlay()
{
    // Do not start a runtime clone while any build or prefab editing is active.
    if (!CanEditAssets() || document.IsPrefab()) return;
    try
    {
        sceneView.Finish(*scene, document);
        if (myConsolePanel.ClearOnPlay())
        {
            CrashOut::Debug::Clear();
        }
        // Discard edit-scene particles, but retain per-emitter preview checkboxes
        // so preview resumes on return to Edit mode.
        CrashOut::UpdateParticlePreviews(scene->GetRegistry(), 0, false);
        runtime.Start(*scene, resources, scriptModule.GetRegistry(), inputHandler);
    }
    catch (const std::exception& e)
    {
        scriptBuildStatus = std::string("Play failed: ") + e.what();
        std::cerr << scriptBuildStatus << '\n';
    }
}

void EditorApp::RequestPlay()
{
    if (!CanEditAssets() || document.IsPrefab()) return;
    if (buildAndReloadOnStart)
    {
        // Finish pending viewport edits before we lock the edit scene.
        sceneView.Finish(*scene, document);
        playAfterScriptBuild=BuildAndReloadScripts();
        if (playAfterScriptBuild) scriptBuildStatus="Building scripts before Play...";
    }
    else StartPlay();
}

void EditorApp::DrawPlayOptions()
{
    EditorTheme::IconToggleButton(
        "##AutoBuildToggle",
        EditorTheme::IconKind::Build,
        "Auto-Build",
        buildAndReloadOnStart,
        "Build GameScripts and reload the DLL before entering Play.");
    ToolbarInline(96.0f);
    EditorTheme::IconToggleButton(
        "##FullscreenToggle",
        EditorTheme::IconKind::Fullscreen,
        "Maximize",
        startInFullscreen,
        "Maximize the game preview inside the editor while playing. Uncheck to restore the normal layout.");
}

void EditorApp::StepSceneEdit(bool redo)
{
    if (!CanEditAssets()) return;
    sceneView.Finish(*scene, document);
    inspector.FinishPendingEdit(*scene);
    document.RecordSettings(*scene);
    if (redo?document.Redo(*scene):document.Undo(*scene))
    {
        if (!scene->GetRegistry().HasEntity(selectedEntity))
            selectedEntity = document.IsPrefab() ? document.prefabRoot : 0;
        assetBrowser.ClearSelection();
        inspector.LoadInspectorComponents(*scene, selectedEntity);
    }
}

void EditorApp::PerformSceneClipboard(Hierarchy::ClipboardAction action)
{
    if (!CanEditAssets() || !hierarchy.CanClipboardAction(action, *scene, selectedEntity)) return;
    sceneView.Finish(*scene, document);
    if (hierarchy.PerformClipboardAction(action, *scene, selectedEntity, inspector) &&
        action != Hierarchy::ClipboardAction::Copy)
        assetBrowser.ClearSelection();
}

void EditorApp::HandleAssetRequest(const AssetBrowser::Request& request)
{
    if (request.action==AssetBrowser::Action::OpenUI)
    {
        selectedEntity=0; uiEditor.Open(request.path); return;
    }
    if (request.action==AssetBrowser::Action::OpenAnimationGraph)
    {
        selectedEntity=0;
        animationGraph.Open(request.path);
        return;
    }
    if (request.action==AssetBrowser::Action::Inspect)
    {
        selectedEntity=0;
        return;
    }
    if (!CanEditAssets()) return;
    assetBrowser.ClearSelection();
    sceneView.Finish(*scene, document);
    try
    {
        if (request.action==AssetBrowser::Action::CreateEntity)
        {
            selectedEntity=scene->CreateEntity("New Entity");
            if (document.IsPrefab()) scene->SetParent(selectedEntity,document.prefabRoot,false);
            document.RecordStructure(*scene);
            return;
        }
        if (request.action==AssetBrowser::Action::CreateScene || request.action==AssetBrowser::Action::CreatePrefab)
        {
            if (std::filesystem::exists(request.path)) throw std::runtime_error("Document already exists.");
            std::filesystem::create_directories(request.path.parent_path());
            CrashOut::Scene newScene(EditorPathText(request.path.stem()));
            if (request.action==AssetBrowser::Action::CreatePrefab)
            {
                auto root=newScene.CreateEntity(newScene.GetName());
                CrashOut::SceneSerializer::SavePrefab(newScene,root,request.path);
            }
            else CrashOut::SceneSerializer::Save(newScene,request.path);
            HandleAssetRequest({AssetBrowser::Action::Open,request.path});
            return;
        }
        if (request.action == AssetBrowser::Action::Instantiate)
        {
            if (document.IsPrefab()) return;
            selectedEntity = CrashOut::SceneSerializer::InstantiatePrefab(
                *scene, request.path, resources);
            document.RecordStructure(*scene);
            return;
        }
        if (request.path == document.path) return;
        auto nextPath = request.path;
        auto extension = nextPath.extension().wstring();
        for (auto& c : extension) c = static_cast<wchar_t>(std::towlower(c));
        const bool prefab = extension == L".prefab";
        Entity root = 0;
        // Decode before replacing anything, so a failed load keeps the current document open.
        auto next = prefab
            ? CrashOut::SceneSerializer::LoadPrefab(nextPath, resources, root)
            : CrashOut::SceneSerializer::Load(nextPath, resources);
        if (!document.Save(*scene)) return;

        if (prefab && !document.IsPrefab())
        {
            previousScenePath = document.path;
            previousSelection = selectedEntity;
            previousGameCamera = useGameCamera;
            previousEditorCamera = editorCamera;
            previousScene = std::move(scene);
            previousDocument.emplace(std::move(document));
            document = EditorDocument{};
        }
        else if (!prefab)
        {
            previousScene.reset();
            previousScenePath.clear();
            previousDocument.reset();
        }
        scene = std::move(next);
        document.path = std::move(nextPath);
        document.prefabRoot = root;
        document.ResetHistory(*scene);
        selectedEntity = root;
        useGameCamera = false;
        editorCamera = Camera{};
        editorCamera.Init(myScreenWidth, myScreenHeight);
        if (prefab)
        {
            const auto* transform = scene->GetRegistry().GetComponent<TransformComponent>(root);
            editorCamera.Move(transform->position.x, transform->position.y, transform->position.z);
        }
        document.status = "Opened: " + EditorPathText(document.path.filename());
    }
    catch (const std::exception& e)
    {
        document.status = std::string("Asset error: ") + e.what();
    }
}

void EditorApp::ReturnToScene()
{
    if (!CanEditAssets() || !document.IsPrefab() || !previousScene) return;
    sceneView.Finish(*scene, document);
    if (!document.Save(*scene)) return;
    scene = std::move(previousScene);
    if (previousDocument)
    {
        document = std::move(*previousDocument);
        previousDocument.reset();
    }
    else
    {
        document.path = previousScenePath;
        document.prefabRoot = 0;
        document.ResetHistory(*scene);
    }
    previousScenePath.clear();
    selectedEntity = previousSelection;
    useGameCamera = previousGameCamera;
    editorCamera = previousEditorCamera;
    document.status = "Returned to: " + EditorPathText(document.path.filename());
}

int EditorApp::Update(std::chrono::steady_clock::time_point frameStart)
{
    using CrashOut::Profiler::Stage;
    using CrashOut::Profiler::Scope;
    profilerPanel.BeginFrame(renderer, frameStart);
	

	if (editorWindow.WasResized())
	{
		renderer.Resize(
			editorWindow.GetWidth(),
			editorWindow.GetHeight()
		);
	}

	renderer.BeginFrame(0.1f, 0.2f, 0.4f, 1.0f);
	myRasterState.Use();


	ImGui_ImplDX11_NewFrame();
	ImGui_ImplWin32_NewFrame();
	ImGui::NewFrame();

	// While a background save owns the scene/document read lock, keep pumping
	// frames at 60 FPS with only the animated loading popup (zero data races).
	if (EditorTheme::IsSceneLocked())
	{
		if (ImGuiViewport* vp = ImGui::GetMainViewport())
		{
			ImGui::GetBackgroundDrawList(vp)->AddRectFilled(
				vp->Pos, ImVec2(vp->Pos.x + vp->Size.x, vp->Pos.y + vp->Size.y),
				IM_COL32(22, 22, 22, 255));
		}
		EditorTheme::DrawBusyOverlay();
		ImGui::Render();
		auto* rtv = renderer.GetRenderTargetView();
		context->OMSetRenderTargets(1, &rtv, nullptr);
		ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
		renderer.EndFrame();
		profilerPanel.EndFrame();
		EditorTheme::StepBusyTaskAfterPresent();
		return 0;
	}



	gameBuildPanel.Update();

    // A Play request is fulfilled only after both compilation and DLL
    // reload succeed. Manual builds use the same path but never start Play.
    if (auto result = scriptBuildManager.Update(); result.has_value())
    {
        const bool startAfterReload=playAfterScriptBuild;
        playAfterScriptBuild=false;
        if (*result)
        {
            bool reloaded=false;
            try
            {
                scriptModule.Reload(CRASHOUT_SCRIPT_DLL);
                scriptBuildStatus="Scripts compiled and reloaded successfully!";
                reloaded=true;
            }
            catch (const std::exception& e)
            {
                scriptBuildStatus=std::string("Reload failed: ")+e.what();
                if (startAfterReload) scriptBuildStatus+=" (Play cancelled.)";
                CrashOut::Debug::LogError(scriptBuildStatus, "Scripts");
                myConsolePanel.OpenAndFocus();
            }
            if (reloaded)
            {
                CrashOut::Debug::Log("Scripts compiled and reloaded successfully.", "Build");
            }
            if (reloaded && startAfterReload) StartPlay();
        }
        else
        {
            scriptBuildStatus=startAfterReload?
                "Compilation failed. Play cancelled. See Console.":
                "Compilation failed. See Console.";
            CrashOut::Debug::LogError(scriptBuildStatus, "Build");
            std::ifstream logFile(scriptBuildManager.GetLogPath());
            std::string line;
            size_t reported = 0;
            while (std::getline(logFile, line) && reported < 80)
            {
                while (!line.empty() && (line.back() == '\r' || line.back() == '\n'))
                {
                    line.pop_back();
                }
                if (line.empty())
                {
                    continue;
                }
                const bool isError = line.find("error ") != std::string::npos ||
                    line.find("fatal error") != std::string::npos ||
                    line.find("FAILED:") != std::string::npos ||
                    line.find("LNK") != std::string::npos;
                const bool isWarn = line.find("warning ") != std::string::npos;
                if (isError)
                {
                    CrashOut::Debug::LogError(line, "Build");
                    ++reported;
                }
                else if (isWarn)
                {
                    CrashOut::Debug::LogWarning(line, "Build");
                    ++reported;
                }
            }
            myConsolePanel.OpenAndFocus();
        }
    }

    // New scripts and Ctrl+R use the same build-and-reload pipeline.
    if (CanEditAssets() && inspector.ConsumeBuildRequest())
        BuildAndReloadScripts();

    if (!ImGui::GetIO().WantTextInput && ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_R))
    {
        if (CanEditAssets()) BuildAndReloadScripts();
        else if (runtime.IsPlaying()) scriptBuildStatus = "Stop Play before building and reloading scripts.";
    }

    bool menuUndo=false, menuRedo=false;
    // Main menu bar reserves the top of the viewport; the dockspace begins underneath.
    if (ImGui::BeginMainMenuBar())
    {
        const bool canEdit = CanEditAssets();
        if (ImGui::BeginMenu("File"))
        {
            ImGui::TextDisabled("Ctrl+S to save");
            if (document.IsPrefab() && ImGui::MenuItem("Save & Back to Scene", nullptr, false, canEdit))
                ReturnToScene();
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Edit"))
        {
            using ClipboardAction = Hierarchy::ClipboardAction;
            menuUndo=ImGui::MenuItem("Undo Scene Edit", "Ctrl+Z", false, canEdit && document.CanUndo());
            menuRedo=ImGui::MenuItem("Redo Scene Edit", "Ctrl+Y", false, canEdit && document.CanRedo());
            ImGui::Separator();
            if (ImGui::MenuItem("Copy", "Ctrl+C", false, canEdit && hierarchy.CanClipboardAction(ClipboardAction::Copy, *scene, selectedEntity)))
                PerformSceneClipboard(ClipboardAction::Copy);
            if (ImGui::MenuItem("Paste", "Ctrl+V", false, canEdit && hierarchy.CanClipboardAction(ClipboardAction::Paste, *scene, selectedEntity)))
                PerformSceneClipboard(ClipboardAction::Paste);
            if (ImGui::MenuItem("Duplicate", "Ctrl+D", false, canEdit && hierarchy.CanClipboardAction(ClipboardAction::Duplicate, *scene, selectedEntity)))
                PerformSceneClipboard(ClipboardAction::Duplicate);
            ImGui::Separator();
            if (ImGui::MenuItem("Project Settings...", nullptr, false, canEdit))
                projectSettingsPanel.Open();
            if (ImGui::MenuItem("Scene Settings...", nullptr, false, canEdit))
                projectSettingsPanel.OpenScene();
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Build"))
        {
            const bool canOpenBuild = gameBuildPanel.IsBuilding() ||
                (!document.IsPrefab() && !runtime.IsPlaying() && !scriptBuildManager.IsBuilding());
            if (ImGui::MenuItem("Build Project...", nullptr, false, canOpenBuild))
                gameBuildPanel.Open();
            ImGui::Separator();
            if (ImGui::MenuItem("Build & Reload Scripts", "Ctrl+R", false, canEdit))
                BuildAndReloadScripts();
            if (ImGui::MenuItem("Reload Scripts", nullptr, false, canEdit))
            {
                try
                {
                    scriptModule.Reload(CRASHOUT_SCRIPT_DLL);
                    scriptBuildStatus = "Scripts reloaded successfully!";
                }
                catch (const std::exception& e)
                {
                    scriptBuildStatus = std::string("Reload failed: ") + e.what();
                    std::cerr << scriptBuildStatus << '\n';
                }
            }
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Window"))
        {
            if (ImGui::MenuItem("Console", nullptr, myConsolePanel.IsOpen()))
            {
                myConsolePanel.Toggle();
            }
            if (ImGui::MenuItem("Profiler"))
            {
                profilerPanel.Toggle();
            }
            ImGui::EndMenu();
        }
        ImGui::EndMainMenuBar();
    }
	ImGui::DockSpaceOverViewport(0, ImGui::GetMainViewport(), ImGuiDockNodeFlags_PassthruCentralNode);

	// Toolbar (Unity / Unreal-inspired horizontal icon bar).
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f, 6.0f));
    const bool toolbarVisible = ImGui::Begin("Toolbar", nullptr,
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
    if (toolbarVisible)
    {
        const auto toolbarStart = ImGui::GetCursorScreenPos();
        const float toolbarWidth = ImGui::GetContentRegionAvail().x;
        const float rowHeight = 26.0f;

        // 1. Transform tool group (Move / Rotate / Scale).
        ImGui::BeginDisabled(!CanEditAssets() || useGameCamera);
        sceneView.DrawToolbar();
        ImGui::EndDisabled();

        EditorTheme::VerticalDivider(rowHeight);

        // 2. Play / Stop / Cancel transport group.
        if (playAfterScriptBuild)
        {
            if (EditorTheme::IconButton("##ToolbarCancelPlay", EditorTheme::IconKind::Cancel, "Cancel",
                    true, EditorTheme::Colors::WARNING_AMBER, IM_COL32(24, 24, 28, 255), rowHeight,
                    "Cancel entering Play; the script build will still finish and reload."))
            {
                playAfterScriptBuild = false;
                scriptBuildStatus = "Play cancelled. Finishing script build...";
            }
        }
        else if (!runtime.IsPlaying())
        {
            ImGui::BeginDisabled(document.IsPrefab() || !CanEditAssets());
            if (EditorTheme::IconButton("##ToolbarPlay", EditorTheme::IconKind::Play, "Play",
                    false, EditorTheme::Colors::PLAY_GREEN, IM_COL32(94, 214, 134, 255), rowHeight,
                    document.IsPrefab() ? "Exit Prefab Mode to enter Play." : "Enter Play Mode"))
            {
                RequestPlay();
            }
            ImGui::EndDisabled();
        }
        else
        {
            if (EditorTheme::IconButton("##ToolbarStop", EditorTheme::IconKind::Stop, "Stop",
                    true, EditorTheme::Colors::STOP_RED, IM_COL32(255, 255, 255, 255), rowHeight,
                    "Stop Play Mode and return to editing"))
            {
                runtime.Stop();
            }
        }

        ImGui::SameLine(0.0f, 4.0f);
        DrawPlayOptions();

        EditorTheme::VerticalDivider(rowHeight);

        // 3. View & diagnostics toggles.
        EditorTheme::IconToggleButton("##ToolbarGameCam", EditorTheme::IconKind::Camera, "Game Cam",
            useGameCamera, "Preview through the primary Game Camera instead of the Scene Editor camera.", rowHeight);
        ImGui::SameLine(0.0f, 4.0f);
        EditorTheme::IconToggleButton("##ToolbarGizmos", EditorTheme::IconKind::Gizmos, "Gizmos",
            useGizmos, "Toggle collider and debug gizmos in the Scene view.", rowHeight);
        ImGui::SameLine(0.0f, 4.0f);
        bool profilerOpen = false;
        if (EditorTheme::IconButton("##ToolbarStat", EditorTheme::IconKind::Stats, "Stat",
                profilerOpen, EditorTheme::Colors::ACCENT_SOFT, 0, rowHeight,
                "Toggle the Frame Profiler / Statistics window."))
        {
            profilerPanel.Toggle();
        }
        ImGui::SameLine(0.0f, 4.0f);
        {
            size_t cInfo = 0, cWarn = 0, cErr = 0;
            CrashOut::Debug::GetCounts(cInfo, cWarn, cErr);
            char consoleLabel[40] = "Console";
            ImVec4 consoleBg = EditorTheme::Colors::ACCENT_SOFT;
            ImU32 consoleIconCol = 0;
            if (cErr > 0)
            {
                std::snprintf(consoleLabel, sizeof(consoleLabel), "Console (%zu)", cErr);
                consoleBg = EditorTheme::Colors::STOP_RED;
                consoleIconCol = IM_COL32(255, 110, 110, 255);
            }
            else if (cWarn > 0)
            {
                std::snprintf(consoleLabel, sizeof(consoleLabel), "Console (%zu)", cWarn);
                consoleBg = ImVec4(0.45f, 0.31f, 0.10f, 0.90f);
                consoleIconCol = IM_COL32(236, 174, 62, 255);
            }
            if (EditorTheme::IconButton("##ToolbarConsole", EditorTheme::IconKind::Console, consoleLabel,
                    myConsolePanel.IsOpen(), consoleBg, consoleIconCol, rowHeight,
                    "Toggle the Console / Debug Log window."))
            {
                myConsolePanel.Toggle();
            }
        }

        // 4. Scene / Prefab badge + Saved indicator pinned to the right edge when space allows.
        const std::string docName = EditorPathText(document.path.filename());
        const char* modeLabel = document.IsPrefab() ? "Prefab" : "Scene";
        const std::string badgeText = std::string(modeLabel) + ": " + docName;
        const bool unsaved = document.IsDirty() || sceneView.HasPendingChanges();
        const float saveWidth = unsaved ? 68.0f : 56.0f;
        const float badgeWidth = 24.0f + ImGui::CalcTextSize(badgeText.c_str()).x + 12.0f;
        const float prefabBackWidth = document.IsPrefab() ? (ImGui::CalcTextSize("Save & Back").x + 28.0f) : 0.0f;
        const float rightClusterWidth = badgeWidth + saveWidth + prefabBackWidth + 14.0f;

        const bool sameRowRight = ImGui::GetContentRegionAvail().x >= rightClusterWidth + 16.0f;
        if (sameRowRight)
        {
            ImGui::SameLine();
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - rightClusterWidth);
        }
        else
        {
            ImGui::Spacing();
        }

        // Scene/Prefab pill badge.
        {
            const ImVec2 pillPos = ImGui::GetCursorScreenPos();
            const ImVec2 pillMax(pillPos.x + badgeWidth, pillPos.y + rowHeight);
            ImDrawList* draw = ImGui::GetWindowDrawList();
            const ImU32 pillBg = IM_COL32(38, 38, 38, 255);
            const ImU32 pillBorder = IM_COL32(68, 68, 68, 190);
            draw->AddRectFilled(pillPos, pillMax, pillBg, 3.0f);
            draw->AddRect(pillPos, pillMax, pillBorder, 3.0f);
            const ImU32 iconCol = EditorTheme::Colors::ICON;
            EditorTheme::DrawIcon(draw,
                ImVec2(pillPos.x + 6.0f, pillPos.y + (rowHeight - 14.0f) * 0.5f),
                ImVec2(pillPos.x + 20.0f, pillPos.y + (rowHeight + 14.0f) * 0.5f),
                document.IsPrefab() ? EditorTheme::IconKind::Prefab : EditorTheme::IconKind::Scene,
                iconCol);
            const ImVec2 ts = ImGui::CalcTextSize(badgeText.c_str());
            draw->AddText(ImVec2(pillPos.x + 26.0f, pillPos.y + (rowHeight - ts.y) * 0.5f),
                ImGui::GetColorU32(EditorTheme::Colors::TEXT_PRIMARY), badgeText.c_str());
            ImGui::Dummy(ImVec2(badgeWidth, rowHeight));
        }

        if (document.IsPrefab())
        {
            ImGui::SameLine(0.0f, 4.0f);
            ImGui::BeginDisabled(!CanEditAssets());
            if (EditorTheme::IconButton("##PrefabBack", EditorTheme::IconKind::Scene, "Save & Back",
                    true, EditorTheme::Colors::ACCENT, 0, rowHeight,
                    "Save this prefab and return to the scene."))
            {
                ReturnToScene();
            }
            ImGui::EndDisabled();
        }

        // Save status pill (dot + label).
        ImGui::SameLine(0.0f, 6.0f);
        {
            const ImVec2 dotPos = ImGui::GetCursorScreenPos();
            const ImVec2 dotMax(dotPos.x + saveWidth, dotPos.y + rowHeight);
            ImDrawList* draw = ImGui::GetWindowDrawList();
            const ImU32 statusCol = unsaved ? IM_COL32(236, 98, 66, 255) : IM_COL32(72, 196, 112, 255);
            const ImU32 statusBg = unsaved ? IM_COL32(68, 34, 28, 220) : IM_COL32(30, 56, 38, 220);
            const char* statusText = unsaved ? "Unsaved" : "Saved";
            draw->AddRectFilled(dotPos, dotMax, statusBg, 3.0f);
            draw->AddRect(dotPos, dotMax, (statusCol & 0x00FFFFFF) | 0x88000000, 3.0f);
            draw->AddCircleFilled(ImVec2(dotPos.x + 11.0f, dotPos.y + rowHeight * 0.5f), 4.0f, statusCol, 16);
            const ImVec2 ts = ImGui::CalcTextSize(statusText);
            draw->AddText(ImVec2(dotPos.x + 19.0f, dotPos.y + (rowHeight - ts.y) * 0.5f),
                IM_COL32(224, 224, 224, 255), statusText);
            ImGui::Dummy(ImVec2(saveWidth, rowHeight));
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip))
            {
                ImGui::SetTooltip("%s", unsaved ? "Unsaved changes - Ctrl+S to save" : "All changes saved");
            }
        }

        // 5. Compact status strip (only shows extra height when building or reporting messages).
        const bool isBuilding = scriptBuildManager.IsBuilding() || gameBuildPanel.IsBuilding();
        const bool hasNonReadyScriptStatus = !scriptBuildStatus.empty() && scriptBuildStatus != "Ready";
        const bool hasDocStatus = !document.status.empty();
        const bool hasPostFxError = (useGameCamera || runtime.IsPlaying()) && !postProcess.GetError().empty();
        const bool showGameCamBar = useGameCamera && !runtime.IsPlaying();

        if (isBuilding || hasNonReadyScriptStatus || hasDocStatus || hasPostFxError || showGameCamBar)
        {
            ImGui::Dummy(ImVec2(0.0f, 2.0f));
            const ImVec2 lineStart = ImGui::GetCursorScreenPos();
            ImGui::GetWindowDrawList()->AddLine(lineStart, ImVec2(toolbarStart.x + toolbarWidth, lineStart.y),
                ImGui::GetColorU32(EditorTheme::Colors::BORDER_SUBTLE));
            ImGui::Dummy(ImVec2(0.0f, 3.0f));
        }

        if (isBuilding)
        {
            const char* buildMsg = gameBuildPanel.IsBuilding()
                ? "Building standalone game..."
                : (playAfterScriptBuild ? "Compiling scripts before Play..." : "Compiling GameScripts...");
            ImGui::TextColored(EditorTheme::Colors::WARNING_AMBER, "%s", buildMsg);
            ImGui::SameLine(0.0f, 10.0f);
            const float progress = std::fmod(static_cast<float>(ImGui::GetTime()) * 0.85f, 1.0f);
            ImGui::PushStyleColor(ImGuiCol_PlotHistogram, EditorTheme::Colors::WARNING_AMBER);
            ImGui::ProgressBar(progress, ImVec2((std::min)(180.0f, ImGui::GetContentRegionAvail().x), 8.0f), "");
            ImGui::PopStyleColor();
        }
        else if (hasNonReadyScriptStatus)
        {
            const bool isError = scriptBuildStatus.find("fail") != std::string::npos ||
                scriptBuildStatus.find("Fail") != std::string::npos ||
                scriptBuildStatus.find("error") != std::string::npos;
            ImGui::TextColored(isError ? EditorTheme::Colors::STOP_RED : EditorTheme::Colors::TEXT_MUTED,
                "%s", scriptBuildStatus.c_str());
        }

        if (hasDocStatus)
        {
            ImGui::TextColored(EditorTheme::Colors::TEXT_MUTED, "%s", document.status.c_str());
        }

        // Compact Post FX helper strip when previewing through Game Camera in Edit Mode.
        if (showGameCamBar)
        {
            const Entity camera = scene->GetPrimaryCamera();
            auto* lens = scene->GetRegistry().GetComponent<CameraComponent>(camera);
            if (!lens)
            {
                ImGui::TextDisabled("Game Camera: no primary Camera selected.");
            }
            else
            {
                Entity source = scene->GetPostProcessSource(camera);
                if (!lens->postFx)
                {
                    ImGui::TextDisabled("Post FX: off");
                }
                else if (!source)
                {
                    ImGui::TextDisabled("Post FX: using defaults");
                }
                else
                {
                    const auto* name = scene->GetRegistry().GetComponent<NameComponent>(source);
                    ImGui::TextDisabled("Post FX: %s (#%u)",
                        name ? name->name.c_str() : "Entity", static_cast<unsigned>(source));
                }
                ImGui::SameLine(0.0f, 8.0f);
                ImGui::BeginDisabled(!CanEditAssets());
                if (EditorTheme::IconButton("##EditActivePostFx", EditorTheme::IconKind::PostFX,
                        "Edit Active Post FX", false, EditorTheme::Colors::ACCENT, 0, 22.0f,
                        "Select the Post Processing profile read by the primary Game Camera."))
                {
                    if (lens->postFx && !source)
                    {
                        scene->GetRegistry().AddComponent<PostProcessComponent>(camera);
                        source = camera;
                        document.RecordEntityEdit(*scene, camera);
                    }
                    selectedEntity = lens->postFx && source ? source : camera;
                    assetBrowser.ClearSelection();
                }
                ImGui::EndDisabled();
            }
        }
        if (hasPostFxError)
        {
            ImGui::TextColored(EditorTheme::Colors::STOP_RED,
                "Post FX renderer error (restart editor after fixing): %s",
                postProcess.GetError().c_str());
        }
    }
	ImGui::End();

    gameBuildPanel.Draw(editorWindow.GetHwnd(), *scene, document,
        document.IsPrefab() || runtime.IsPlaying() || scriptBuildManager.IsBuilding());

    if (auto request = assetBrowser.Draw(document.path, CanEditAssets(), document.IsPrefab(), previousScenePath))
        HandleAssetRequest(*request);

    animationGraph.Draw(CanEditAssets(), [this](const std::filesystem::path& path) {
        resources.LoadAnimationGraph(EditorPathText(path.lexically_relative(EditorProjectRoot())));
    });
    uiEditor.Draw(CanEditAssets(),resources,[this](const std::filesystem::path& path) {
        const auto relative=EditorPathText(path.lexically_relative(EditorProjectRoot()));
        auto refresh=[&](CrashOut::Scene* target) {
            if(!target) return;
            auto& registry=target->GetRegistry();
            for(auto id:registry.GetEntities())
                if(auto* ui=registry.GetComponent<UICanvasComponent>(id);ui && ui->assetPath==relative)
                    CrashOut::ReloadUICanvas(*ui,resources);
        };
        refresh(scene.get()); refresh(previousScene.get());
    },&scriptModule.GetRegistry().GetUIObjects(),[](const std::string& name){
        auto path=ScriptGenerator::CreateUIObject(name);
        try { ScriptSource::Open(path); }
        catch(const std::exception& e){ std::cerr<<"[UI] Created "<<path.string()<<"; could not open editor: "<<e.what()<<'\n'; }
    });



	if (runtime.IsPlaying())
	{
		try
		{
			runtime.Tick(ImGui::GetIO().DeltaTime);
		}
		catch (const std::exception& e)
		{
			std::cerr << e.what() << '\n';
			runtime.Stop();
		}
	}







    auto& activeScene = runtime.IsPlaying() ? runtime.GetScene() : *scene;

	if (!runtime.IsPlaying())
	{
		hierarchy.Update(
			*scene,
			selectedEntity,
			inspector,
            CanEditAssets()
		);

        if (selectedEntity != 0) assetBrowser.ClearSelection();
        if (!assetBrowser.SelectedAsset().empty())
        {
            inspector.FinishPendingEdit(*scene);
            inspector.DrawAsset(assetBrowser.SelectedAsset(), !CanEditAssets());
        }
        else inspector.Update(*scene,selectedEntity,scriptModule.GetRegistry(),CanEditAssets());
	}
	else
	{
		ImGui::Begin("Hierarchy");
		ImGui::TextUnformatted("Game is running");

		for (Entity entity : activeScene.GetEntities())
		{
			auto* name =
				activeScene.GetRegistry()
				.GetComponent<NameComponent>(entity);

			if (name)
				ImGui::TextUnformatted(name->name.c_str());
		}

		ImGui::End();

		ImGui::Begin("Inspector");
        ImGui::TextUnformatted("Stop Play to edit saved components.");
        // Post FX is deliberately editable in the runtime clone, without
        // persisting any of these changes into the editor scene.
        const Entity runtimeCamera = activeScene.GetPrimaryCamera();
        if (auto* lens = activeScene.GetRegistry().GetComponent<CameraComponent>(runtimeCamera))
        {
            ImGui::SeparatorText("Game Camera Post FX (Live)");
            ImGui::TextWrapped("Temporary preview changes; discarded when you stop Play.");
            ImGui::PushID("RuntimePostFx");
            ImGui::PushID(static_cast<int>(runtimeCamera));
            ImGui::Checkbox("Post FX", &lens->postFx);
            Entity source = activeScene.GetPostProcessSource(runtimeCamera);
            if (lens->postFx && !source)
            {
                ImGui::TextDisabled("Using default settings.");
                if (ImGui::Button("Create temporary Post Processing profile"))
                {
                    activeScene.GetRegistry().AddComponent<PostProcessComponent>(runtimeCamera);
                    source = runtimeCamera;
                }
            }
            if (auto* profile = activeScene.GetRegistry().GetComponent<PostProcessComponent>(source))
            {
                const auto* name = activeScene.GetRegistry().GetComponent<NameComponent>(source);
                ImGui::Text("Profile: %s (#%u)", name ? name->name.c_str() : "Entity",
                    static_cast<unsigned>(source));
                ImGui::PushID(static_cast<int>(source));
                ImGui::BeginDisabled(!lens->postFx);
                DrawPostProcessSettings(*profile);
                ImGui::EndDisabled();
                ImGui::PopID();
            }
            ImGui::PopID();
            ImGui::PopID();
        }
        // Inspect live animation playback without editing its runtime state.
        if (const auto* animator = activeScene.GetRegistry().GetComponent<AnimatorComponent>(selectedEntity))
        {
            ImGui::SeparatorText("Animator (Runtime)");
            if (!animator->enabled)
                ImGui::TextDisabled("Disabled");
            else if (!animator->playbackError.empty())
                ImGui::TextWrapped("Playback error: %s", animator->playbackError.c_str());
            else if (animator->player.GetPose().empty())
                ImGui::TextWrapped("Waiting for a skeletal mesh.");
            else
            {
                const auto& state = animator->player.CurrentState();
                ImGui::Text("State: %s", state.empty() ? "Embedded clip" : state.c_str());
                ImGui::Text("Normalized time: %.3f", animator->player.NormalizedTime());
            }
        }
		ImGui::End();
	}





	///
	/// Starting
	///
	projectSettingsPanel.Draw(editorWindow.GetHwnd(), renderer, !CanEditAssets());
    projectSettingsPanel.DrawScene(editorWindow.GetHwnd(), renderer,*scene,document,!CanEditAssets());
    const bool fullscreenGame=runtime.IsPlaying() && startInFullscreen;
    bool stopFromFullscreen=false;
    const ImGuiWindowFlags sceneFlags=ImGuiWindowFlags_NoScrollbar|ImGuiWindowFlags_NoScrollWithMouse;
    bool sceneVisible=false;
    if (fullscreenGame)
    {
        // Still submit the original Scene window so its docking, size and
        // saved position survive the temporary maximized preview.
        if (ImGui::Begin("Scene",nullptr,sceneFlags))
            ImGui::TextDisabled("Game is running in fullscreen.");
        sceneView.DrawObjectMenus(*scene,document,selectedEntity,false);
        ImGui::End();

        // One opaque, temporary window covers the editor work area (not the
        // main menu bar). Its compact toolbar and the game image share the
        // same window, so the preview can never cover the Stop/options row.
        const auto* viewport=ImGui::GetMainViewport();
        ImGui::SetNextWindowViewport(viewport->ID);
        ImGui::SetNextWindowPos(viewport->WorkPos,ImGuiCond_Always);
        ImGui::SetNextWindowSize(viewport->WorkSize,ImGuiCond_Always);
        ImGui::SetNextWindowBgAlpha(1.f);
        if (!ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopupId|ImGuiPopupFlags_AnyPopupLevel))
            ImGui::SetNextWindowFocus();
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding,0.f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize,0.f);
        sceneVisible=ImGui::Begin("Game Fullscreen###CrashOutFullscreenGame",nullptr,
            sceneFlags|ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoDocking|
            ImGuiWindowFlags_NoMove|ImGuiWindowFlags_NoSavedSettings);
        ImGui::PopStyleVar(2);
        if (sceneVisible)
        {
            // Defer Stop until after this frame's runtime reference is no
            // longer used by the game image/renderer.
            stopFromFullscreen = EditorTheme::IconButton("##FullscreenStop", EditorTheme::IconKind::Stop,
                "Stop", true, EditorTheme::Colors::STOP_RED, IM_COL32(255, 255, 255, 255), 26.0f,
                "Stop Play Mode");
            ImGui::SameLine(0.0f, 6.0f);
            DrawPlayOptions();
            EditorTheme::VerticalDivider(26.0f);
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(EditorTheme::Colors::PLAY_GREEN, "PLAY MODE");
            ImGui::Separator();
        }
    }
    else
        sceneVisible=ImGui::Begin("Scene",nullptr,sceneFlags);

    const bool sceneEditable=CanEditAssets() && !useGameCamera && !fullscreenGame;
    const bool sceneFocused=sceneVisible && ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);

	ImVec2 size = ImGui::GetContentRegionAvail();

	if (sceneVisible && size.x >= 1 && size.y >= 1)
	{
		UINT width = static_cast<UINT>(size.x);
		UINT height = static_cast<UINT>(size.y);

		sceneTarget.Resize(renderer, width, height);

		myRasterState.Use();

		editorCamera.UpdateAspectRatio(width, height);

		Camera* activeCamera = &editorCamera;

		if ((runtime.IsPlaying() || useGameCamera) && activeScene.BuildPrimaryCamera(gameCamera, width, height))
		{
			activeCamera = &gameCamera;
		}

        RenderFogParams fogParams{};
        fogParams.sceneEnabled = activeScene.fog.enabled;
        fogParams.sceneMode = activeScene.fog.mode;
        fogParams.sceneColor = activeScene.fog.color;
        fogParams.sceneDensity = activeScene.fog.density;
        fogParams.sceneStart = activeScene.fog.startDistance;
        fogParams.sceneEnd = activeScene.fog.endDistance;
        fogParams.sceneMaxOpacity = activeScene.fog.maxOpacity;
        fogParams.sceneAffectSkybox = activeScene.fog.affectSkybox;
        if (auto* terrains = activeScene.GetRegistry().GetPool<TerrainComponent>())
        {
            for (auto& [tEntity, terrain] : terrains->data)
            {
                if (!terrain.enabled || !terrain.fog.enabled || !IsEntityActive(activeScene.GetRegistry(), tEntity))
                {
                    continue;
                }
                float baseY = 0.0f;
                if (activeScene.GetRegistry().HasComponent<TransformComponent>(tEntity))
                {
                    const auto tw = CrashOut::TransformSystem::GetWorldMatrix(activeScene.GetRegistry(), tEntity);
                    baseY = DirectX::XMVectorGetY(tw.r[3]);
                }
                fogParams.heightEnabled = true;
                fogParams.heightColor = { terrain.fog.color[0], terrain.fog.color[1], terrain.fog.color[2] };
                fogParams.heightMin = terrain.fog.minHeight + baseY;
                fogParams.heightMax = terrain.fog.maxHeight + baseY;
                fogParams.heightSoftness = terrain.fog.edgeSoftness;
                fogParams.heightDensity = terrain.fog.density;
                fogParams.heightStart = terrain.fog.startDistance;
                fogParams.heightMaxOpacity = terrain.fog.maxOpacity;
                break;
            }
        }
        const bool postFx = postProcess.Begin(renderer, *activeCamera, width, height, &activeScene, &fogParams);
        if (!postFx) sceneTarget.Bind(renderer);

		lightingSystem.SetAmbient(
			activeScene.ambientColor,
			activeScene.ambientIntensity
		);

        // Submit the image first, then process its input and draw the overlay.
        // ImGui samples the target later, after the 3D render below.
        // An interactive item captures clicks rather than moving the dock window.
        if (sceneEditable)
            ImGui::InvisibleButton("##SceneViewport", size, ImGuiButtonFlags_MouseButtonLeft |
                ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
        else ImGui::Dummy(size); // Leave interactive game UI items available for mouse input.
        const ImVec2 imageMin = ImGui::GetItemRectMin();
        const ImVec2 imageMax = ImGui::GetItemRectMax();
        if (sceneEditable)
        {
            if (auto path=AcceptAsset({L".prefab",L".obj",L".fbx",L".material",L".ui"}))
            {
                try
                {
                    auto full=EditorProjectRoot()/std::filesystem::u8path(*path);
                    Entity parent=document.IsPrefab()?document.prefabRoot:0;
                    auto ext=full.extension().wstring();
                    std::transform(ext.begin(),ext.end(),ext.begin(),[](wchar_t c){return std::towlower(c);});
                    if(ext==L".material")
                    {
                        auto target=sceneView.PickMaterialTarget(*scene,editorCamera,imageMin,imageMax,ImGui::GetMousePos());
                        if(!target) throw std::runtime_error("Drop the material directly onto a model mesh.");
                        scene->SetPartMaterialAsset(target->first,resources,target->second,*path);
                        selectedEntity=target->first;
                    }
                    else if (ext==L".ui")
                    {
                        auto entity=scene->CreateEntity(EditorPathText(full.stem()));
                        auto& ui=scene->GetRegistry().AddComponent<UICanvasComponent>(entity);
                        ui.assetPath=*path; CrashOut::ReloadUICanvas(ui,resources);
                        if(parent) scene->SetParent(entity,parent,false);
                        selectedEntity=entity;
                    }
                    else if (ext==L".prefab")
                        selectedEntity=CrashOut::SceneSerializer::InstantiatePrefab(*scene,full,resources,parent);
                    else
                    {
                        auto entity=scene->CreateEntity(EditorPathText(full.stem()));
                        try { scene->SetMesh(entity,resources,*path); if(parent) scene->SetParent(entity,parent,false); }
                        catch (...) { scene->DestroyEntity(entity); throw; }
                        selectedEntity=entity;
                    }
                    assetBrowser.ClearSelection();
                    if(ext==L".material") document.RecordEntityEdit(*scene,selectedEntity);
                    else document.RecordStructure(*scene);
                }
                catch(const std::exception& e) { document.status=e.what(); }
            }
        }
        ImGui::GetWindowDrawList()->AddImage((ImTextureID)(intptr_t)sceneTarget.GetSRV(), imageMin, imageMax);
        if (sceneEditable)
            sceneView.Update(*scene, editorCamera, document, selectedEntity,
                imageMin, imageMax, ImGui::IsItemHovered());
        else
            sceneView.Finish(*scene, document);
        if (runtime.IsPlaying() || useGameCamera)
            CrashOut::UI::DrawCanvases(activeScene.GetRegistry(),resources,imageMin,imageMax,runtime.IsPlaying(),
                runtime.IsPlaying()?nullptr:&scriptModule.GetRegistry().GetUIObjects());

        // Advance the edit-scene preview once per visible viewport frame,
        // after inspector/gizmo edits and never alongside a runtime tick.
        if (!runtime.IsPlaying())
            CrashOut::UpdateParticlePreviews(activeScene.GetRegistry(),
                ImGui::GetIO().DeltaTime, true);

        {
            Scope timing(Stage::Scene);
            projectSettingsPanel.DrawBackground(renderer, *activeCamera, activeCamera == &editorCamera, activeScene);
            renderSystem.Render(
                activeScene.GetRegistry(),
                *activeCamera,
                *shader,
                *defaultMaterial,
                lightingSystem,
                shadowSystem, &resources
            );
            if (postFx)
                postProcess.End(renderer, *activeCamera, sceneTarget.GetRTV());
        }
		if (useGizmos && !useGameCamera && !runtime.IsPlaying())
		{
			auto& registry = scene->GetRegistry();
            Scope timing(Stage::Gizmos);
			myGizmoSystem.RenderColliders(registry, editorCamera);
		}

		auto* backBuffer = renderer.GetRenderTargetView();

		context->OMSetRenderTargets(
			1, &backBuffer, nullptr);

	}
    else
    {
        postProcess.ResetHistory();
        sceneView.Finish(*scene, document);
    }
    if (!fullscreenGame)
        sceneView.DrawObjectMenus(*scene, document, selectedEntity, sceneEditable && sceneVisible);

    ImGui::End();
    if (stopFromFullscreen) runtime.Stop();

    // Execute only once, after both the hierarchy and the viewport are finished
    // drawing. Undo/redo apply only the affected commands in the live scene.
    if (CanEditAssets() && !EditorTheme::IsBusy() && !animationGraph.IsFocused() && !uiEditor.IsFocused() && ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_S))
    {
        sceneView.Finish(*scene, document);
        const bool isPrefab = document.IsPrefab();
        EditorTheme::RunAsyncBusy(
            isPrefab ? "Saving Prefab..." : "Saving Scene...",
            "Saving scene data and terrain maps to disk...",
            [this]()
            {
                if (scene)
                {
                    document.Save(*scene);
                }
            },
            nullptr,
            true); // lockScene: main thread draws only the spinning popup until done
    }

    const auto& input = ImGui::GetIO();
    const bool sceneShortcuts = CanEditAssets() && !animationGraph.IsFocused() && !uiEditor.IsFocused() && !input.AppFocusLost &&
        !input.WantTextInput && !ImGui::IsAnyItemActive() &&
        !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel) &&
        !ImGui::IsMouseDown(ImGuiMouseButton_Right) && !ImGui::IsMouseDown(ImGuiMouseButton_Middle);
    if (menuUndo || (sceneShortcuts && ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Z)))
        StepSceneEdit(false);
    else if (menuRedo || (sceneShortcuts && (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Y) ||
        ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Z))))
        StepSceneEdit(true);
    else if (sceneShortcuts)
    {
        if ((sceneFocused && sceneEditable) || hierarchy.IsFocused())
        {
            using ClipboardAction = Hierarchy::ClipboardAction;
            if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_D))
                PerformSceneClipboard(ClipboardAction::Duplicate);
            else if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_C))
                PerformSceneClipboard(ClipboardAction::Copy);
            else if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_V))
                PerformSceneClipboard(ClipboardAction::Paste);
        }
    }
	///
	/// ENDING
	///

    profilerPanel.CaptureScene(runtime.IsPlaying() ? runtime.GetScene() : *scene, resources, runtime.IsPlaying());
    profilerPanel.Draw();
    myConsolePanel.Draw();
    if (fullscreenGame &&
        !ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopupId|ImGuiPopupFlags_AnyPopupLevel))
        ImGui::SetWindowFocus("Game Fullscreen###CrashOutFullscreenGame");

    EditorTheme::DrawBusyOverlay();
    if (EditorTheme::IsBusy())
    {
        ImGui::SetMouseCursor(ImGuiMouseCursor_NotAllowed);
    }

    {
        Scope timing(Stage::ImGuiRender);
        ImGui::Render();

        auto* renderTargetView = renderer.GetRenderTargetView();
        context->OMSetRenderTargets(1, &renderTargetView, nullptr);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());

        if (io->ConfigFlags & ImGuiConfigFlags_ViewportsEnable)
        {
            ImGui::UpdatePlatformWindows();
            ImGui::RenderPlatformWindowsDefault();
        }
    }
    profilerPanel.FinishGpu(context);

    {
        Scope timing(Stage::Present);
        renderer.EndFrame();
    }
    profilerPanel.EndFrame();
    EditorTheme::StepBusyTaskAfterPresent();
	

	

	

	return 0;
	
}

void EditorApp::Shutdown()
{
    EditorTheme::WaitForBusyTask();
    if (scene) sceneView.Finish(*scene, document);
	runtime.Stop();

	scriptModule.Unload();

	ImGui_ImplDX11_Shutdown();
	ImGui_ImplWin32_Shutdown();
	CrashOut::UI::ClearFontCache();
	ImGui::DestroyContext();
	CrashOut::Debug::UninstallStreamRedirectors();
}

void EditorApp::OnResize(UINT width, UINT height)
{
	editorCamera.UpdateAspectRatio(width, height);
	gameCamera.UpdateAspectRatio(width, height);
}
void EditorApp::Resized()
{
	UINT width = myScreenWidth;
	UINT height = myScreenHeight;
	if (editorWindow.WasResized())
	{
		if (width > 0 && myScreenHeight > 0)
		{
			renderer.Resize(width, height);

			OnResize(width, height);
		}
	}

}