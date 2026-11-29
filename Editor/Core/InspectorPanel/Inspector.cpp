#include "Inspector.h"
#include "imgui.h"
#include "imgui_impl_win32.h"
#include "imgui_impl_dx11.h"
#include <EditorVector.h>
#include "Component.h"
#include "../HierarchyPanel/Hierarchy.h"
#include <CrashOut/Core/AssetPath.h>
#include "Scripting/ScriptComponent.h"
#include "PropertyDrawer.h"
#include "EditorScenePath.h"
#include "Scripting/ScriptGenerator.h"

template<typename T>
void DrawAddComponentItem(const char* name, Registry& registry, Entity entity)
{
	bool exists = registry.HasComponent<T>(entity);

	if (ImGui::MenuItem(name, nullptr, false, !exists))
	{
		registry.AddComponent<T>(entity);
	}
}

template<typename T>
void DrawScriptField(
    nlohmann::json& properties,
    const CrashOut::ScriptField& field)
{
    T value = properties.contains(field.name)
        ? properties.at(field.name).get<T>()
        : field.defaultValue.get<T>();

    auto result =
        PropertyDrawer::DrawField(field.name, value);

    if (result.changed)
    {
        properties[field.name] = value;
    }
}


Inspector::Inspector(ResourceManager& resources) : myResources(resources)
{
}
void Inspector::Init()
{

}

void Inspector::Update(CrashOut::Scene& scene, Entity& selectedEntity, const CrashOut::ScriptRegistry& scriptRegistry)
{
    ImGui::Begin("Inspector");

    auto& registry = scene.GetRegistry();

    if (registry.HasEntity(selectedEntity))
    {
        LoadInspectorComponents(
            scene,
            selectedEntity
        );

        for (Component& component : allComponents)
        {
            component.Update(
                selectedEntity,
                scene,
                *this
            );
        }

        DrawScripts(
            scene,
            selectedEntity,
            scriptRegistry
        );

        DrawAddComponent(
            scene,
            selectedEntity,
            scriptRegistry
        );
    }

    ImGui::End();
}

void Inspector::LoadInspectorComponents(CrashOut::Scene& scene, Entity& selectedEntity)
{
    allComponents.clear();

    auto& registry = scene.GetRegistry();

    for (const auto& type :
        registry.GetComponentTypes(selectedEntity))
    {
        if (type == typeid(CrashOut::ScriptComponent))
            continue;

        allComponents.emplace_back(type);
    }
}

bool Inspector::SaveInspector(CrashOut::Scene& scene)
{
	try
	{
		CrashOut::SceneSerializer::Save(
			scene,
            EditorScenePath()
		);
		std::cout << "SAVED! \n";
		return true;
	}
	catch (const std::exception& e)
	{
		std::cout << "Could not save the scene! : " << e.what() << "\n";
		return false;
	}
}




void Inspector::DrawAddComponent(
    CrashOut::Scene& scene,
    Entity entity,
    const CrashOut::ScriptRegistry& scriptRegistry)
{
    auto& registry = scene.GetRegistry();

    bool openCreateScript = false;

    // Add Component button.
    if (ImGui::Button("Add Component", ImVec2(-1, 0)))
    {
        ImGui::OpenPopup("AddComponentPopup");
    }

    // Add Component popup.
    if (ImGui::BeginPopup("AddComponentPopup"))
    {
        ImGui::TextDisabled("Built-in Components");

        DrawAddComponentItem<MeshComponent>(
            "Mesh", registry, entity);

        DrawAddComponentItem<MaterialComponent>(
            "Material", registry, entity);

        DrawAddComponentItem<CameraComponent>(
            "Camera", registry, entity);

        DrawAddComponentItem<BoxColliderComponent>(
            "Box Collider", registry, entity);

        DrawAddComponentItem<PointLightComponent>(
            "Point Light", registry, entity);

        DrawAddComponentItem<DirectionalLightComponent>(
            "Directional Light", registry, entity);

        DrawAddComponentItem<SpotLightComponent>(
            "Spot Light", registry, entity);

        ImGui::Separator();

        ImGui::TextDisabled("Game Scripts");

        if (scriptRegistry.GetTypes().empty())
        {
            ImGui::TextDisabled("No scripts registered");
        }

        for (const auto& [name, type] :
            scriptRegistry.GetTypes())
        {
            if (ImGui::MenuItem(name.c_str()))
            {
                auto* scripts =
                    registry.GetComponent<
                    CrashOut::ScriptComponent
                    >(entity);

                if (!scripts)
                {
                    scripts =
                        &registry.AddComponent<
                        CrashOut::ScriptComponent
                        >(entity);
                }

                CrashOut::ScriptEntry entry;

                entry.type = name;

                for (const auto& field : type.fields)
                {
                    entry.properties[field.name] =
                        field.defaultValue;
                }

                scripts->scripts.push_back(
                    std::move(entry)
                );
            }
        }

        ImGui::Separator();

        if (ImGui::MenuItem("Create New Script"))
        {
            openCreateScript = true;
        }

        ImGui::EndPopup();

    } // IMPORTANT: Close the Add Component if here.


    // Open the modal outside the previous popup.
    if (openCreateScript)
    {
        ImGui::OpenPopup("Create Script");
    }

    static char scriptName[128] = "";
    static std::string errorMessage;
    static std::string statusMessage;

    // Create Script modal.
    // This must be evaluated every frame.
    if (ImGui::BeginPopupModal(
        "Create Script",
        nullptr,
        ImGuiWindowFlags_AlwaysAutoResize))
    {
        ImGui::InputText(
            "Script Name",
            scriptName,
            sizeof(scriptName)
        );

        if (ImGui::Button("Create"))
        {
            try
            {
                auto path =
                    ScriptGenerator::Create(scriptName);
                myBuildRequested = true;
                statusMessage =
                    "Created: " + path.string() +
                    "\nScript build requested.";

                std::cout
                    << statusMessage << '\n';

                scriptName[0] = '\0';

                errorMessage.clear();

                ImGui::CloseCurrentPopup();
            }
            catch (const std::exception& e)
            {
                errorMessage = e.what();
            }
        }

        ImGui::SameLine();

        if (ImGui::Button("Cancel"))
        {
            scriptName[0] = '\0';

            errorMessage.clear();

            ImGui::CloseCurrentPopup();
        }

        if (!errorMessage.empty())
        {
            ImGui::TextColored(
                ImVec4(1.0f, 0.3f, 0.3f, 1.0f),
                "%s",
                errorMessage.c_str()
            );
        }

        ImGui::EndPopup();
    }

    // Display feedback directly in the Inspector.
    if (!statusMessage.empty())
    {
        ImGui::TextWrapped(
            "%s",
            statusMessage.c_str()
        );

        ImGui::TextWrapped(
            "Build and reload scripts to attach "
            "the new component."
        );

        if (ImGui::Button("Dismiss"))
        {
            statusMessage.clear();
        }
    }
}









void Inspector::DrawScripts(CrashOut::Scene& scene, Entity entity, const CrashOut::ScriptRegistry& scriptRegistry)
{
    auto* component =
        scene.GetRegistry().GetComponent<
        CrashOut::ScriptComponent
        >(entity);

    if (!component)
        return;

    for (size_t i = 0; i < component->scripts.size(); ++i)
    {
        auto& entry = component->scripts[i];

        ImGui::PushID(static_cast<int>(i));

        ImGui::Separator();

        bool expanded =
            ImGui::CollapsingHeader(
                entry.type.c_str(),
                ImGuiTreeNodeFlags_DefaultOpen
            );

        if (expanded)
        {
            ImGui::Checkbox(
                "Enabled",
                &entry.enabled
            );

            auto* type =
                scriptRegistry.Find(entry.type);

            if (!type)
            {
                ImGui::TextColored(
                    ImVec4(1, 0.4f, 0.2f, 1),
                    "Missing Script"
                );
            }
            else
            {
                for (const auto& field : type->fields)
                {
                    try
                    {
                        if (field.defaultValue.is_boolean())
                        {
                            DrawScriptField<bool>(
                                entry.properties, field);
                        }
                        else if (
                            field.defaultValue.is_number_float())
                        {
                            DrawScriptField<float>(
                                entry.properties, field);
                        }
                        else if (
                            field.defaultValue.is_number_integer())
                        {
                            DrawScriptField<int>(
                                entry.properties, field);
                        }
                        else if (
                            field.defaultValue.is_string())
                        {
                            DrawScriptField<std::string>(
                                entry.properties, field);
                        }
                    }
                    catch (const std::exception&)
                    {
                        ImGui::Text(
                            "Invalid property: %s",
                            field.name.c_str()
                        );

                        ImGui::PushID(field.name.c_str());

                        if (ImGui::Button("Reset Property"))
                        {
                            entry.properties[field.name] =
                                field.defaultValue;
                        }

                        ImGui::PopID();
                    }
                }
            }

            if (ImGui::Button("Remove Script"))
            {
                component->scripts.erase(
                    component->scripts.begin() + i
                );

                ImGui::PopID();

                break;
            }
        }

        ImGui::PopID();
    }
}