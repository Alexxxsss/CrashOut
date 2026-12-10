#include <iostream>
#include <string>
#include "EditorWindow.h"
#include <CrashOut/Renderer/Renderer.h>
#include <CrashOut/Core/Engine.h>
#include "imgui.h"
#include "imgui_impl_win32.h"
#include "imgui_impl_dx11.h"
#include"InspectorPanel/Inspector.h"
#include "AssetDragDrop.h"
#include "HierarchyPanel/Hierarchy.h"
#include "Scene/Scene.h"
#include "Scene/SceneSerializer.h"
#include "Resources/ResourceManager.h"
#include "Core/AssetPath.h"
#include "Renderer/SceneRenderTarget.h"
#include "Resources/ResourceManager.h"
#include "Renderer/Texture.h"
#include "Core/AssetPath.h"
#include "EditorApp.h"
#include "EditorScenePath.h"
#include "Scripting/ScriptBuildManager.h"
#include <string>
#include <cwctype>

int EditorApp::Init()
{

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
	context = renderer.GetContext();
	swapChain = renderer.GetSwapChain();


	
	resterState.Init(&renderer);
	
	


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

	ImGui::StyleColorsDark();
	ImGui_ImplWin32_Init(hwnd);
	ImGui_ImplDX11_Init(device, context);


	inputHandler = editorWindow.GetInputHandler();


	return 0;
}

bool EditorApp::CanEditAssets() const
{
    return !runtime.IsPlaying() && !scriptBuildManager.IsBuilding() &&
        !gameBuildPanel.IsBuilding();
}

// The existing asynchronous GameScripts target build reloads its DLL only
// after a successful compilation (see Update). Keep all entry points in sync.
void EditorApp::BuildAndReloadScripts()
{
    if (!CanEditAssets()) return;
    try
    {
        scriptBuildManager.StartBuild();
        scriptBuildStatus = "Compiling GameScripts...";
    }
    catch (const std::exception& e) { scriptBuildStatus = e.what(); }
}

void EditorApp::UndoSceneEdit()
{
    if (!CanEditAssets()) return;
    sceneView.Finish(*scene, document);
    if (document.Undo(scene, resources))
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
            document.Save(*scene);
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
            document.Save(*scene);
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
	resterState.Use();


	ImGui_ImplDX11_NewFrame();
	ImGui_ImplWin32_NewFrame();
	ImGui::NewFrame();



	gameBuildPanel.Update();

	// Check whether the script build has finished.
	if (auto result = scriptBuildManager.Update();
		result.has_value())
	{
		if (*result)
		{
			try
			{
				scriptModule.Reload(CRASHOUT_SCRIPT_DLL);

				scriptBuildStatus =
					"Scripts compiled and reloaded successfully!";
			}
			catch (const std::exception& e)
			{
				scriptBuildStatus =
					std::string("Reload failed: ") + e.what();
			}
		}
		else
		{
			scriptBuildStatus =
				"Compilation failed. Check ScriptBuild.log.";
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

    // Main menu bar reserves the top of the viewport; the dockspace begins underneath.
    if (ImGui::BeginMainMenuBar())
    {
        const bool canEdit = CanEditAssets();
        if (ImGui::BeginMenu("File"))
        {
            if (ImGui::MenuItem(document.IsPrefab() ? "Save Prefab" : "Save Scene", "Ctrl+S", false, canEdit))
            {
                sceneView.Finish(*scene, document);
                document.Save(*scene);
            }
            if (document.IsPrefab() && ImGui::MenuItem("Save & Back to Scene", nullptr, false, canEdit))
                ReturnToScene();
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Edit"))
        {
            using ClipboardAction = Hierarchy::ClipboardAction;
            if (ImGui::MenuItem("Undo Scene Edit", "Ctrl+Z", false, canEdit && document.CanUndo()))
                UndoSceneEdit();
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
        ImGui::EndMainMenuBar();
    }
	ImGui::DockSpaceOverViewport(0, ImGui::GetMainViewport(), ImGuiDockNodeFlags_PassthruCentralNode);

	// Toolbar.
	ImGui::Begin("Toolbar");

	// Play / Stop.
	if (!runtime.IsPlaying())
	{
		ImGui::BeginDisabled(
			document.IsPrefab() || scriptBuildManager.IsBuilding() || gameBuildPanel.IsBuilding()
		);

		if (ImGui::Button("Play"))
		{
			try
			{
				sceneView.Finish(*scene, document);
				runtime.Start(
					*scene,
					resources,
					scriptModule.GetRegistry(),
					inputHandler
				);
			}
			catch (const std::exception& e)
			{
				std::cerr << e.what() << '\n';
			}
		}

		ImGui::EndDisabled();
	}
	else
	{
		if (ImGui::Button("Stop"))
		{
			runtime.Stop();
		}
	}

	ImGui::SameLine();
	ImGui::Checkbox("Game Camera", &useGameCamera);
	ImGui::SameLine();

    ImGui::Checkbox("Gizmos", &useGizmos);
    ImGui::SameLine();
    if (ImGui::Button("Stat")) profilerPanel.Toggle();

    // Make it easy to select the exact profile the preview camera is reading.
    if (useGameCamera && !runtime.IsPlaying())
    {
        const Entity camera = scene->GetPrimaryCamera();
        auto* lens = scene->GetRegistry().GetComponent<CameraComponent>(camera);
        if (!lens)
            ImGui::TextDisabled("Game Camera: no primary Camera selected.");
        else
        {
            Entity source = scene->GetPostProcessSource(camera);
            if (!lens->postFx) ImGui::TextDisabled("Game Camera Post FX: off");
            else if (!source) ImGui::TextDisabled("Game Camera Post FX: using defaults");
            else
            {
                const auto* name = scene->GetRegistry().GetComponent<NameComponent>(source);
                ImGui::TextDisabled("Game Camera Post FX: %s (#%u)",
                    name ? name->name.c_str() : "Entity", static_cast<unsigned>(source));
            }
            ImGui::BeginDisabled(!CanEditAssets());
            if (ImGui::Button("Edit Active Post FX"))
            {
                if (lens->postFx && !source)
                {
                    scene->GetRegistry().AddComponent<PostProcessComponent>(camera);
                    source = camera;
                    document.Save(*scene);
                }
                selectedEntity = lens->postFx && source ? source : camera;
                assetBrowser.ClearSelection();
            }
            ImGui::EndDisabled();
        }
    }
    if ((useGameCamera || runtime.IsPlaying()) && !postProcess.GetError().empty())
        ImGui::TextWrapped("Post FX renderer error (restart editor after fixing): %s",
            postProcess.GetError().c_str());

    // Transform modes live in the main Toolbar, not inside the Scene viewport.
    ImGui::BeginDisabled(!CanEditAssets() || useGameCamera);
    sceneView.DrawToolbar();
    ImGui::EndDisabled();

    if (gameBuildPanel.IsBuilding())
        ImGui::TextDisabled("Building game...");
	ImGui::Separator();

	if (scriptBuildManager.IsBuilding())
	{
		ImGui::TextColored(
			ImVec4(1.0f, 0.8f, 0.2f, 1.0f),
			"Building scripts..."
		);
	}
	else
	{
		ImGui::TextWrapped(
			"%s",
			scriptBuildStatus.c_str()
		);
	}

    ImGui::Separator();
    ImGui::Text("%s: %s", document.IsPrefab() ? "Prefab Mode" : "Scene",
        EditorPathText(document.path.filename()).c_str());
    ImGui::SameLine();
    ImGui::BeginDisabled(!CanEditAssets());
    if (ImGui::Button("Save")) document.Save(*scene);
    if (document.IsPrefab())
    {
        ImGui::SameLine();
        if (ImGui::Button("Save & Back to Scene")) ReturnToScene();
    }
    ImGui::EndDisabled();
    ImGui::TextWrapped("%s", document.status.c_str());
	ImGui::End();

    gameBuildPanel.Draw(editorWindow.GetHwnd(), *scene, document.path,
        document.IsPrefab() || runtime.IsPlaying() || scriptBuildManager.IsBuilding());

    if (auto request = assetBrowser.Draw(document.path, CanEditAssets(), document.IsPrefab(), previousScenePath))
        HandleAssetRequest(*request);

    animationGraph.Draw(CanEditAssets(), [this](const std::filesystem::path& path) {
        resources.LoadAnimationGraph(EditorPathText(path.lexically_relative(EditorProjectRoot())));
    });

    if (CanEditAssets() && !animationGraph.IsFocused() && ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_S))
    {
        sceneView.Finish(*scene, document);
        document.Save(*scene);
    }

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
            inspector.DrawAsset(assetBrowser.SelectedAsset(), !CanEditAssets());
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
    const bool sceneVisible = ImGui::Begin("Scene", nullptr, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    const bool sceneEditable = CanEditAssets() && !useGameCamera;
    const bool sceneFocused = sceneVisible && ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);

	ImVec2 size = ImGui::GetContentRegionAvail();

	if (sceneVisible && size.x >= 1 && size.y >= 1)
	{
		UINT width = static_cast<UINT>(size.x);
		UINT height = static_cast<UINT>(size.y);

		sceneTarget.Resize(renderer, width, height);

		resterState.Use();

		editorCamera.UpdateAspectRatio(width, height);

		Camera* activeCamera = &editorCamera;

		if ((runtime.IsPlaying() || useGameCamera) && activeScene.BuildPrimaryCamera(gameCamera, width, height))
		{
			activeCamera = &gameCamera;
		}

        const bool postFx = postProcess.Begin(renderer, *activeCamera, width, height, &activeScene);
        if (!postFx) sceneTarget.Bind(renderer);

		lightingSystem.SetAmbient(
			activeScene.ambientColor,
			activeScene.ambientIntensity
		);

        // Submit the image first, then process its input and draw the overlay.
        // ImGui samples the target later, after the 3D render below.
        // An interactive item captures clicks rather than moving the dock window.
        ImGui::InvisibleButton("##SceneViewport", size, ImGuiButtonFlags_MouseButtonLeft |
            ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
        if (sceneEditable)
        {
            if (auto path=AcceptAsset({L".prefab",L".obj",L".fbx"}))
            {
                try
                {
                    auto full=EditorProjectRoot()/std::filesystem::u8path(*path);
                    Entity parent=document.IsPrefab()?document.prefabRoot:0;
                    if (full.extension()==L".prefab")
                        selectedEntity=CrashOut::SceneSerializer::InstantiatePrefab(*scene,full,resources,parent);
                    else
                    {
                        auto entity=scene->CreateEntity(EditorPathText(full.stem()));
                        try { scene->SetMesh(entity,resources,*path); if(parent) scene->SetParent(entity,parent,false); }
                        catch (...) { scene->DestroyEntity(entity); throw; }
                        selectedEntity=entity;
                    }
                    assetBrowser.ClearSelection();
                    document.Save(*scene);
                }
                catch(const std::exception& e) { document.status=e.what(); }
            }
        }
        const ImVec2 imageMin = ImGui::GetItemRectMin();
        const ImVec2 imageMax = ImGui::GetItemRectMax();
        ImGui::GetWindowDrawList()->AddImage((ImTextureID)(intptr_t)sceneTarget.GetSRV(), imageMin, imageMax);
        if (sceneEditable)
            sceneView.Update(*scene, editorCamera, document, selectedEntity,
                imageMin, imageMax, ImGui::IsItemHovered());
        else
            sceneView.Finish(*scene, document);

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
    sceneView.DrawObjectMenus(*scene, document, selectedEntity, sceneEditable && sceneVisible);

	ImGui::End();

    // Execute only once, after both the hierarchy and the viewport are finished
    // drawing. Undo can replace the scene, so no activeScene reference is used after this.
    const auto& input = ImGui::GetIO();
    const bool sceneShortcuts = CanEditAssets() && !animationGraph.IsFocused() && !input.AppFocusLost &&
        !input.WantTextInput && !ImGui::IsAnyItemActive() &&
        !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel) &&
        !ImGui::IsMouseDown(ImGuiMouseButton_Right) && !ImGui::IsMouseDown(ImGuiMouseButton_Middle);
    if (sceneShortcuts)
    {
        if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Z))
            UndoSceneEdit();
        else if ((sceneFocused && sceneEditable) || hierarchy.IsFocused())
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
	//Resized();

    {
        Scope timing(Stage::Present);
        renderer.EndFrame();
    }
    profilerPanel.EndFrame();
	

	

	

	return 0;
	
}

void EditorApp::Shutdown()
{
    if (scene) sceneView.Finish(*scene, document);
	runtime.Stop();

	scriptModule.Unload();

	ImGui_ImplDX11_Shutdown();
	ImGui_ImplWin32_Shutdown();
	ImGui::DestroyContext();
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