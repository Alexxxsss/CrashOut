#include "Hierarchy.h"
#include "imgui.h"
#include "imgui_impl_win32.h"
#include "imgui_impl_dx11.h"
#include <EditorVector.h>
#include <vector>
#include <CrashOut/Scene/SceneSerializer.h>
#include <CrashOut/Core/AssetPath.h>
#include <CrashOut/Scene/Scene.h>
#include "../InspectorPanel/Inspector.h"
#include "EditorScenePath.h"

Hierarchy::Hierarchy()
{

}

void Hierarchy::Init()
{

}

void Hierarchy::Update(CrashOut::Scene& scene, Entity& selectedEntity, Inspector& inspector)
{
    auto& registry = scene.GetRegistry();

    int i = 0;
    ImGui::Begin("Hierarchy");

    ImGui::SameLine(0.0f, 20.f);
    static char entityName[128] = "New Entity";

    ///
    /// THIS IS FOR NEW ENTITY
    ///
    if (ImGui::Button("New"))
    {
        ImGui::OpenPopup("Create Entity");
    }

    if (ImGui::BeginPopupModal("Create Entity", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        ImGui::InputText("Name", entityName, sizeof(entityName));

        if (ImGui::Button("Create"))
        {
            selectedEntity = scene.CreateEntity(entityName);
            inspector.LoadInspectorComponents(scene, selectedEntity);

            ImGui::CloseCurrentPopup();
        }

        ImGui::SameLine();

        if (ImGui::Button("Cancel"))
        {
            ImGui::CloseCurrentPopup();
        }

        ImGui::EndPopup();
    }

    ImGui::SameLine();

    ///
    /// THIS IS FOR DELETING
    ///
    if (ImGui::Button("Del"))
    {
        ImGui::OpenPopup("Delete Entity");
    }

    if (ImGui::BeginPopupModal("Delete Entity", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        ImGui::Text(registry.GetComponent<NameComponent>(selectedEntity)->name.data());

        if (ImGui::Button("Delete"))
        {
            scene.DestroyEntity(selectedEntity);
            ImGui::CloseCurrentPopup();
            SaveHierarchy(scene);
            selectedEntity = 0;
        }

        ImGui::SameLine();

        if (ImGui::Button("Cancel"))
        {
            ImGui::CloseCurrentPopup();
        }

        ImGui::EndPopup();
    }

    ImGui::SameLine();


    ///
    /// THIS IS FOR UNPARENTING
    ///
    ImGui::Button(
        "Unparent");

    if (ImGui::BeginDragDropTarget())
    {
        if (const ImGuiPayload* payload =
            ImGui::AcceptDragDropPayload("CRASHOUT_ENTITY"))
        {
            if (payload->DataSize == sizeof(Entity))
            {
                myPendingChild =
                    *static_cast<const Entity*>(payload->Data);

                myPendingParent = 0;
            }
        }

        ImGui::EndDragDropTarget();
    }



    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    for (Entity entity : scene.GetChildren(0))
    {
        DrawEntityNode(
            scene,
            entity,
            selectedEntity,
            inspector);
    }

    ImGui::Spacing();

    

    if (myPendingChild != 0)
    {
        if (scene.SetParent(
            myPendingChild,
            myPendingParent,
            true))
        {
            SaveHierarchy(scene);
        }
        else
        {
            std::cout << "Cannot parent entity\n";
        }

        myPendingChild = 0;
        myPendingParent = 0;
    }

    ImGui::End();
}



bool Hierarchy::SaveHierarchy(CrashOut::Scene& scene)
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
	catch(const std::exception& e)
	{
		std::cout << "Could not save the scene! : " << e.what()<<"\n";
		return false;
	}
}





void Hierarchy::DrawEntityNode(CrashOut::Scene& scene, Entity entity, Entity& selectedEntity, Inspector& inspector)
{
	auto& registry = scene.GetRegistry();

	auto* name =
		registry.GetComponent<NameComponent>(entity);

	if (!name)
		return;

	auto children = scene.GetChildren(entity);

	ImGuiTreeNodeFlags flags =
		ImGuiTreeNodeFlags_SpanAvailWidth |
		ImGuiTreeNodeFlags_OpenOnArrow;

	if (selectedEntity == entity)
		flags |= ImGuiTreeNodeFlags_Selected;

	if (children.empty())
	{
		flags |= ImGuiTreeNodeFlags_Leaf;
		flags |= ImGuiTreeNodeFlags_NoTreePushOnOpen;
	}

	bool opened = ImGui::TreeNodeEx(
		(void*)(intptr_t)entity,
		flags,
		"%s",
		name->name.c_str());

	if (ImGui::IsItemClicked() &&
		!ImGui::IsItemToggledOpen())
	{
		selectedEntity = entity;

		inspector.LoadInspectorComponents(
			scene, selectedEntity);
	}



	if (ImGui::BeginDragDropSource())
	{
		ImGui::SetDragDropPayload(
			"CRASHOUT_ENTITY",
			&entity,
			sizeof(Entity));

		ImGui::TextUnformatted(name->name.c_str());

		ImGui::EndDragDropSource();
	}








	if (ImGui::BeginDragDropTarget())
	{
		if (const ImGuiPayload* payload =
			ImGui::AcceptDragDropPayload("CRASHOUT_ENTITY"))
		{
			if (payload->DataSize == sizeof(Entity))
			{
				Entity child =
					*static_cast<const Entity*>(payload->Data);

				myPendingChild = child;
				myPendingParent = entity;
			}
		}

		ImGui::EndDragDropTarget();
	}


	if (opened && !children.empty())
	{
		for (Entity child : children)
		{
			DrawEntityNode(
				scene,
				child,
				selectedEntity,
				inspector);
		}

		ImGui::TreePop();
	}
}