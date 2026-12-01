#include <iostream>
#include <string>
#include "EditorWindow.h"
#include <CrashOut/Renderer/Renderer.h>
#include <CrashOut/Core/Engine.h>
#include "imgui.h"
#include "imgui_impl_win32.h"
#include "imgui_impl_dx11.h"
#include"InspectorPanel/Inspector.h"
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

void EditorApp::HandleAssetRequest(const AssetBrowser::Request& request)
{
    if (!CanEditAssets()) return;
    sceneView.Finish(*scene, document);
    try
    {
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
        }
        else if (!prefab)
        {
            previousScene.reset();
            previousScenePath.clear();
        }
        scene = std::move(next);
        document.path = std::move(nextPath);
        document.prefabRoot = root;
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
    document.path = std::move(previousScenePath);
    document.prefabRoot = 0;
    selectedEntity = previousSelection;
    useGameCamera = previousGameCamera;
    editorCamera = previousEditorCamera;
    document.status = "Returned to: " + EditorPathText(document.path.filename());
}

int EditorApp::Update()
{
	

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

	ImGui::DockSpaceOverViewport(0, ImGui::GetMainViewport(), ImGuiDockNodeFlags_PassthruCentralNode);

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


	// Check if the Inspector has requested a script build.
	if (!runtime.IsPlaying() &&
		!scriptBuildManager.IsBuilding() &&
		!gameBuildPanel.IsBuilding() &&
		inspector.ConsumeBuildRequest())
	{
		try
		{
			scriptBuildManager.StartBuild();

			scriptBuildStatus = "Compiling new script...";
		}
		catch (const std::exception& e)
		{
			scriptBuildStatus = e.what();
		}
	}


	// Toolbar.
	ImGui::Begin("Toolbar");
    if (ImGui::Button("Project Settings")) projectSettingsPanel.Open();
    ImGui::SameLine();

	ImGui::Checkbox("Game Camera", &useGameCamera);
	ImGui::SameLine();

	ImGui::Checkbox("Gizmos", &useGizmos);
	ImGui::SameLine();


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


	ImGui::BeginDisabled(
		runtime.IsPlaying() ||
		scriptBuildManager.IsBuilding() || gameBuildPanel.IsBuilding()
	);


	if (ImGui::Button("Build & Reload Scripts"))
	{
		try
		{
			scriptBuildManager.StartBuild();

			scriptBuildStatus = "Compiling GameScripts...";
		}
		catch (const std::exception& e)
		{
			scriptBuildStatus = e.what();
		}
	}

	ImGui::SameLine();


	if (ImGui::Button("Reload Scripts"))
	{
		try
		{
			scriptModule.Reload(CRASHOUT_SCRIPT_DLL);

			scriptBuildStatus =
				"Scripts reloaded successfully!";
		}
		catch (const std::exception& e)
		{
			scriptBuildStatus =
				std::string("Reload failed: ") + e.what();

			std::cerr << scriptBuildStatus << '\n';
		}
	}

	ImGui::EndDisabled();


	ImGui::SameLine();
	gameBuildPanel.Draw(editorWindow.GetHwnd(), *scene, document.path,
		document.IsPrefab() || runtime.IsPlaying() || scriptBuildManager.IsBuilding());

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

    if (auto request = assetBrowser.Draw(document.path, CanEditAssets(), document.IsPrefab()))
        HandleAssetRequest(*request);

    if (CanEditAssets() && ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_S))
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
			inspector
		);

		inspector.Update(
			*scene,
			selectedEntity,
			scriptModule.GetRegistry()
		);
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
		ImGui::TextUnformatted("Stop Play to edit components.");
		ImGui::End();
	}





	///
	/// Starting
	///
	projectSettingsPanel.Draw(editorWindow.GetHwnd(), renderer, !CanEditAssets());
    const bool sceneVisible = ImGui::Begin("Scene", nullptr, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    const bool sceneEditable = CanEditAssets() && !useGameCamera;

	ImVec2 size = ImGui::GetContentRegionAvail();

	if (sceneVisible && size.x >= 1 && size.y >= 1)
	{
		UINT width = static_cast<UINT>(size.x);
		UINT height = static_cast<UINT>(size.y);

		sceneTarget.Resize(renderer, width, height);
		sceneTarget.Bind(renderer);

		resterState.Use();

		editorCamera.UpdateAspectRatio(width, height);

		Camera* activeCamera = &editorCamera;

		if ((runtime.IsPlaying() || useGameCamera) && activeScene.BuildPrimaryCamera(gameCamera, width, height))
		{
			activeCamera = &gameCamera;
		}

		lightingSystem.SetAmbient(
			activeScene.ambientColor,
			activeScene.ambientIntensity
		);

        // Submit the image first, then process its input and draw the overlay.
        // ImGui samples the target later, after the 3D render below.
        // An interactive item captures clicks rather than moving the dock window.
        ImGui::InvisibleButton("##SceneViewport", size, ImGuiButtonFlags_MouseButtonLeft |
            ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
        const ImVec2 imageMin = ImGui::GetItemRectMin();
        const ImVec2 imageMax = ImGui::GetItemRectMax();
        ImGui::GetWindowDrawList()->AddImage((ImTextureID)(intptr_t)sceneTarget.GetSRV(), imageMin, imageMax);
        if (sceneEditable)
            sceneView.Update(*scene, editorCamera, document, selectedEntity,
                imageMin, imageMax, ImGui::IsItemHovered());
        else
            sceneView.Finish(*scene, document);

        projectSettingsPanel.DrawBackground(renderer, *activeCamera, activeCamera == &editorCamera);
		renderSystem.Render(
			activeScene.GetRegistry(),
			*activeCamera,
			*shader,
			*defaultMaterial,
			lightingSystem,
			shadowSystem
		);

		if (useGizmos && !useGameCamera && !runtime.IsPlaying())
		{
			auto& registry = scene->GetRegistry();
			myGizmoSystem.RenderColliders(registry, editorCamera);
		}

		auto* backBuffer = renderer.GetRenderTargetView();

		context->OMSetRenderTargets(
			1, &backBuffer, nullptr);

	}
    else
        sceneView.Finish(*scene, document);

	ImGui::End();
	///
	/// ENDING
	///

	ImGui::Render();

	auto* renderTargetView = renderer.GetRenderTargetView();

	context->OMSetRenderTargets(
		1, &renderTargetView, nullptr
	);

	ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());

	if (io->ConfigFlags & ImGuiConfigFlags_ViewportsEnable)
	{
		ImGui::UpdatePlatformWindows();
		ImGui::RenderPlatformWindowsDefault();
	}



	//Resized();

	renderer.EndFrame();
	

	

	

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