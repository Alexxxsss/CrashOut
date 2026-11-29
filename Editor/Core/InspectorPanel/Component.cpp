#include "Component.h"
#include "imgui.h"
#include "imgui_impl_win32.h"
#include "imgui_impl_dx11.h"
#include <EditorVector.h>
#include <string>
#include <iostream>
#include <random>
#include <CrashOut/Scene/SceneSerializer.h>
#include <CrashOut/Core/AssetPath.h>
#include <CrashOut/Scene/Scene.h>
#include <tuple>
#include "Inspector.h"
#include "PropertyDrawer.h"
#include <unordered_map>
#include <commdlg.h>
#include <filesystem>
#include <optional>
#include <stdexcept>


static std::optional<std::string> OpenFileDialog(bool isModel, const std::string& currentPath)
{
	namespace fs = std::filesystem;

	wchar_t filename[32768] = {};

	auto initialDir = CrashOut::AssetPath(
		fs::u8path(currentPath)
	).parent_path();

	if (currentPath.empty() || !fs::is_directory(initialDir))
	{
		initialDir = CrashOut::AssetPath(L"Assets");
	}

	std::wstring directory = initialDir.wstring();

	OPENFILENAMEW dialog{};

	dialog.lStructSize = sizeof(dialog);
	dialog.hwndOwner = static_cast<HWND>(
		ImGui::GetWindowViewport()->PlatformHandleRaw
		);

	dialog.lpstrFile = filename;
	dialog.nMaxFile = 32768;
	dialog.lpstrInitialDir = directory.c_str();

	dialog.lpstrFilter = isModel
		? L"OBJ Models\0*.obj\0"
		: L"Textures\0*.png;*.jpg;*.jpeg;*.bmp\0";

	dialog.nFilterIndex = 1;

	dialog.lpstrTitle = isModel
		? L"Select Model"
		: L"Select Texture";

	dialog.Flags =
		OFN_FILEMUSTEXIST |
		OFN_PATHMUSTEXIST |
		OFN_NOCHANGEDIR |
		OFN_EXPLORER;

	if (!GetOpenFileNameW(&dialog))
	{
		return std::nullopt;
	}

	auto relativePath = fs::relative(
		fs::path(filename),
		CrashOut::AssetPath(L"Assets")
	);

	if (relativePath.empty() ||
		relativePath.has_root_path() ||
		*relativePath.begin() == L"..")
	{
		throw std::runtime_error(
			"Select a file inside the Assets folder"
		);
	}

	auto path = (fs::path("Assets") / relativePath)
		.generic_u8string();

	return std::string(path.begin(), path.end());
}



template<typename T>
void DrawAutoComponent(Entity entity, CrashOut::Scene& scene, Inspector& inspector)
{
	auto* component = scene.GetRegistry().GetComponent<T>(entity);

	if (!component) return;

	bool wasPrimary = false;

	if constexpr (std::is_same_v<T, CameraComponent>)
	{
		wasPrimary = component->primary;
	}

	auto result = PropertyDrawer::Draw(*component);
	try
	{
		if constexpr (std::is_same_v<T, MeshComponent>)
		{
			ImGui::TextUnformatted("assetPath");

			std::string label = component->assetPath.empty()
				? "Select model..."
				: component->assetPath;

			label += "###ModelPath";

			if (ImGui::Button(
				label.c_str(), ImVec2(-1.0f, 0.0f)))
			{
				auto path = OpenFileDialog(
					true,
					component->assetPath
				);

				if (path && *path != component->assetPath)
				{
					scene.SetMesh(
						entity,
						inspector.GetResources(),
						*path,
						component->castShadows
					);

					result.changed = true;
					result.finished = true;
				}
			}
		}

		if constexpr (std::is_same_v<T, MaterialComponent>)
		{
			ImGui::TextUnformatted("texturePath");

			std::string label = component->texturePath.empty()
				? "Select texture..."
				: component->texturePath;

			label += "###TexturePath";

			if (ImGui::Button(
				label.c_str(), ImVec2(-1.0f, 0.0f)))
			{
				auto path = OpenFileDialog(
					false,
					component->texturePath
				);

				if (path && *path != component->texturePath)
				{
					scene.SetMaterial(
						entity,
						inspector.GetResources(),
						*path
					);

					result.changed = true;
					result.finished = true;
				}
			}
		}
	}
	catch (const std::exception& e)
	{
		std::cerr << e.what() << std::endl;
	}


	if constexpr (std::is_same_v<T, CameraComponent>)
	{
		if (wasPrimary != component->primary)
		{
			scene.SetPrimaryCamera(
				component->primary ? entity : 0
			);
		}
	}

	if constexpr (std::is_same_v<T, BoxColliderComponent>)
	{
		if (result.changed && component->isInitialized)
		{
			scene.GetPhysics().DestroyBoxCollider(
				*component
			);
		}
	}

	if (result.finished)
	{
		inspector.SaveInspector(scene);
	}
}


using DrawFunction = void(*)(Entity, CrashOut::Scene&, Inspector&);

static const std::unordered_map<std::type_index, DrawFunction> componentDrawers =
{
	{ typeid(NameComponent), DrawAutoComponent<NameComponent> },

	{ typeid(TransformComponent), DrawAutoComponent<TransformComponent> },

	{ typeid(CameraComponent), DrawAutoComponent<CameraComponent> },

	{ typeid(MeshComponent), DrawAutoComponent<MeshComponent> },

	{ typeid(MaterialComponent), DrawAutoComponent<MaterialComponent> },

	{ typeid(BoxColliderComponent), DrawAutoComponent<BoxColliderComponent> },

	{ typeid(StandaloneBoxColliderComponent), DrawAutoComponent<StandaloneBoxColliderComponent> },

	{ typeid(PointLightComponent), DrawAutoComponent<PointLightComponent> },

	{ typeid(DirectionalLightComponent), DrawAutoComponent<DirectionalLightComponent> },

	{ typeid(SpotLightComponent), DrawAutoComponent<SpotLightComponent> }
};




Component::Component(std::type_index type) : myComponentType(type), myComponentName(type.name())
{
	if (type == typeid(StandaloneBoxColliderComponent))
		myComponentName = "Box Collider (No Physics)";
	if (myComponentName.rfind("struct ", 0) == 0)
		myComponentName.erase(0, 7);
}


void Component::Init(std::type_index aComponentType)
{

}

void Component::Update(Entity& entityId, CrashOut::Scene& scene, Inspector& aInspector)
{
	aInspector.LoadInspectorComponents(scene, entityId);

	auto& registry = scene.GetRegistry();

	ImGui::Begin("Inspector");

	ImGui::PushID(static_cast<int>(entityId));
	ImGui::PushID(myComponentType.name());
	ImGui::Text(myComponentName.data());
	ImGui::SameLine();


	float buttonWidth = ImGui::CalcTextSize("...").x + ImGui::GetStyle().FramePadding.x * 2.0f;
	float posX = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - buttonWidth;
	if (posX > ImGui::GetCursorPosX())
	{
		ImGui::SetCursorPosX(posX);
	}

	if (ImGui::SmallButton("..."))
	{
		ImGui::OpenPopup("ComponentSettings");
	}

	if (ImGui::BeginPopup("ComponentSettings"))
	{
		ImGui::TextColored(ImVec4(0, 0, 0, 1), myComponentName.data());
		bool removable =
			myComponentType != typeid(NameComponent) &&
			myComponentType != typeid(TransformComponent) &&
			myComponentType != typeid(RelationshipComponent);

		if (ImGui::MenuItem("Remove Component", nullptr, false, removable))
		{
			registry.RemoveComponent(
				entityId, myComponentType);

			aInspector.SaveInspector(scene);
		}

		ImGui::EndPopup();
	}
	ImGui::Separator();

	ImGui::PopID();
	ImGui::PopID();



	DrawProperties(entityId, scene, aInspector);

	ImGui::Dummy(ImVec2(0.0f, 20.0f));


	ImGui::End();

}


void Component::DrawProperties(Entity entityId, CrashOut::Scene& scene, Inspector& aInspector)
{
	auto it = componentDrawers.find(myComponentType);

	if (it != componentDrawers.end())
	{
		ImGui::PushID(static_cast<int>(entityId));
		ImGui::PushID(myComponentType.name());

		it->second(entityId, scene, aInspector);

		ImGui::PopID();
		ImGui::PopID();
		return;
	}

}