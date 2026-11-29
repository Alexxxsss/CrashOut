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

	defaultTexture = resources.LoadTexture(
		CrashOut::AssetPath(
			L"Assets/Textures/PrototypeTexture.png"
		).wstring()
	);

	defaultMaterial = resources.CreateMaterial(
		"DefaultMaterial", defaultTexture
	);

	scene = CrashOut::SceneSerializer::Load(
		EditorScenePath(),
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

	if (auto result = scriptBuildManager.Update();
		result.has_value())
	{
		if (*result)
		{
			try
			{
				scriptModule.Reload(
					CRASHOUT_SCRIPT_DLL
				);

				scriptBuildStatus =
					"Scripts compiled and reloaded successfully!";
			}
			catch (const std::exception& e)
			{
				scriptBuildStatus =
					std::string("Reload failed: ") +
					e.what();
			}
		}
		else
		{
			scriptBuildStatus =
				"Compilation failed. Check ScriptBuild.log.";
		}
	}

	if (!runtime.IsPlaying() &&
		!scriptBuildManager.IsBuilding() &&
		inspector.ConsumeBuildRequest())
	{
		try
		{
			scriptBuildManager.StartBuild();

			scriptBuildStatus =
				"Compiling new script...";
		}
		catch (const std::exception& e)
		{
			scriptBuildStatus = e.what();
		}
	}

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

	ImGui::Checkbox("Game Camera", &useGameCamera);
	ImGui::SameLine();

	ImGui::Checkbox("Gizmos", &useGizmos);
	ImGui::SameLine();


	// Play / Stop.
	if (!runtime.IsPlaying())
	{
		ImGui::BeginDisabled(
			scriptBuildManager.IsBuilding()
		);

		if (ImGui::Button("Play"))
		{
			try
			{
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


	// Disable script compilation and reloading
	// while playing or already compiling.
	ImGui::BeginDisabled(
		runtime.IsPlaying() ||
		scriptBuildManager.IsBuilding()
	);


	// Build and automatically reload scripts.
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


	// Manually reload an already compiled DLL.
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


	// Display script build status.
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

	ImGui::End();


	auto& activeScene = runtime.IsPlaying() ? runtime.GetScene() : *scene;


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





	ImGui::Begin("Assets");
	ImGui::Text("Properties go here");
	ImGui::End();

	if (ImGui::GetIO().KeyCtrl &&
		ImGui::IsKeyPressed(ImGuiKey_S, false))
	{
		CrashOut::SceneSerializer::Save(
			*scene,
			EditorScenePath()
		);
		std::cout << "SAVED! \n";
	}
	
	///
	/// Starting
	///
	ImGui::Begin("Scene");

	

	ImVec2 size = ImGui::GetContentRegionAvail();

	if (size.x >= 1 && size.y >= 1)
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

		float speed = 5.0f;
		float deltaTime = ImGui::GetIO().DeltaTime;

		float movement = speed * deltaTime;


		if (ImGui::IsWindowHovered() && !useGameCamera && !runtime.IsPlaying())
		{
			if (ImGui::IsWindowHovered() && !useGameCamera)
			{
				if (inputHandler->IsKeyDown('W'))
					editorCamera.Move(0, 0, movement);

				if (inputHandler->IsKeyDown('S'))
					editorCamera.Move(0, 0, -movement);

				if (inputHandler->IsKeyDown('A'))
					editorCamera.Move(-movement, 0, 0);

				if (inputHandler->IsKeyDown('D'))
					editorCamera.Move(movement, 0, 0);

				if (inputHandler->IsKeyDown('E'))
					editorCamera.Move(0, movement, 0);

				if (inputHandler->IsKeyDown('Q'))
					editorCamera.Move(0, -movement, 0);
			}
		}
		

		renderSystem.Render(
			activeScene.GetRegistry(),
			*activeCamera,
			*shader,
			*defaultMaterial,
			lightingSystem,
			shadowSystem
		);

		if (useGizmos && !useGameCamera)
		{
			auto& registry = scene->GetRegistry();
			myGizmoSystem.RenderColliders(registry, editorCamera);
		}

		auto* backBuffer = renderer.GetRenderTargetView();

		context->OMSetRenderTargets(
			1, &backBuffer, nullptr);

		ImGui::Image(
			(ImTextureID)(intptr_t)sceneTarget.GetSRV(),
			size
		);
	}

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