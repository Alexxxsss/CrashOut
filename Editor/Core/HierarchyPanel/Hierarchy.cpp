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
#include "EditorDocument.h"
#include <cstring>
#include <iostream>

Hierarchy::Hierarchy(EditorDocument& document, ResourceManager& resources) : myDocument(document), myResources(resources)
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
    const bool shortcuts = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) &&
        !ImGui::GetIO().WantTextInput && !ImGui::IsAnyItemActive() &&
        !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel) &&
        !ImGui::IsMouseDown(ImGuiMouseButton_Right);
    const bool hasSelection = registry.HasEntity(selectedEntity);
    const bool isPrefabRoot = myDocument.IsPrefab() && selectedEntity == myDocument.prefabRoot;
    if (shortcuts)
    {
        try
        {
            if (hasSelection && ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_C))
            {
                myClipboard = CrashOut::SceneSerializer::CopySubtree(scene, selectedEntity);
                myDocument.status = "Copied entity and children";
            }
            const bool duplicate = hasSelection && !isPrefabRoot &&
                ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_D);
            const bool paste = !myClipboard.empty() &&
                ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_V);
            if (duplicate || paste)
            {
                // Paste/duplicate alongside selection. In prefab mode, never create a second root.
                Entity parent = hasSelection ? scene.GetParent(selectedEntity) : 0;
                if (myDocument.IsPrefab() && parent == 0) parent = myDocument.prefabRoot;
                const auto snapshot = duplicate
                    ? CrashOut::SceneSerializer::CopySubtree(scene, selectedEntity) : myClipboard;
                selectedEntity = CrashOut::SceneSerializer::PasteSubtree(scene, snapshot, myResources, parent);
                auto* name = registry.GetComponent<NameComponent>(selectedEntity);
                if (name) name->name += " (Copy)";
                inspector.LoadInspectorComponents(scene, selectedEntity);
                SaveHierarchy(scene);
            }
            if (hasSelection && !isPrefabRoot && ImGui::IsKeyPressed(ImGuiKey_Delete, false))
                ImGui::OpenPopup("Delete Entity");
            if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_N))
                ImGui::OpenPopup("Create Entity");
            if (hasSelection && ImGui::IsKeyPressed(ImGuiKey_F2, false))
            {
                myRenameEntity = selectedEntity;
                const auto* name = registry.GetComponent<NameComponent>(selectedEntity);
                if (name)
                {
                    const auto count = (std::min)(name->name.size(), sizeof(myRenameBuffer) - 1);
                    std::memcpy(myRenameBuffer, name->name.data(), count);
                    myRenameBuffer[count] = '\0';
                    ImGui::OpenPopup("Rename Entity");
                }
            }
        }
        catch (const std::exception& e)
        {
            myDocument.status = std::string("Hierarchy: ") + e.what();
        }
    }

    if (ImGui::BeginPopupModal("Rename Entity", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        bool enter = ImGui::InputText("Name", myRenameBuffer, sizeof(myRenameBuffer), ImGuiInputTextFlags_EnterReturnsTrue);
        if ((ImGui::Button("Rename") || enter) && myRenameBuffer[0])
        {
            if (auto* name = registry.GetComponent<NameComponent>(myRenameEntity))
            {
                name->name = myRenameBuffer;
                SaveHierarchy(scene);
            }
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    ///
    /// THIS IS FOR NEW ENTITY
    ///
    if (ImGui::Button("New"))
    {
        ImGui::OpenPopup("Create Entity");
    }

    if (ImGui::BeginPopupModal("Create Entity", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        const bool enter = ImGui::InputText("Name", entityName, sizeof(entityName), ImGuiInputTextFlags_EnterReturnsTrue);

        if ((ImGui::Button("Create") || enter) && entityName[0])
        {
            selectedEntity = scene.CreateEntity(entityName);
            if (myDocument.IsPrefab())
                scene.SetParent(selectedEntity, myDocument.prefabRoot, false);
            inspector.LoadInspectorComponents(scene, selectedEntity);

            SaveHierarchy(scene);
            ImGui::CloseCurrentPopup();
        }

        ImGui::SameLine();

        if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
        {
            ImGui::CloseCurrentPopup();
        }

        ImGui::EndPopup();
    }

    ImGui::SameLine();

    ///
    /// THIS IS FOR DELETING
    ///
    const bool canDelete = registry.HasEntity(selectedEntity) &&
        (!myDocument.IsPrefab() || selectedEntity != myDocument.prefabRoot);
    ImGui::BeginDisabled(!canDelete);
    if (ImGui::Button("Del"))
    {
        ImGui::OpenPopup("Delete Entity");
    }
    ImGui::EndDisabled();

    if (ImGui::BeginPopupModal("Delete Entity", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        const auto* name = registry.GetComponent<NameComponent>(selectedEntity);
        if (!canDelete || !name)
            ImGui::CloseCurrentPopup();
        else
            ImGui::TextUnformatted(name->name.c_str());

        if (ImGui::Button("Delete") && canDelete)
        {
            scene.DestroyEntity(selectedEntity);
            ImGui::CloseCurrentPopup();
            SaveHierarchy(scene);
            selectedEntity = 0;
        }

        ImGui::SameLine();

        if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
        {
            ImGui::CloseCurrentPopup();
        }

        ImGui::EndPopup();
    }

    ImGui::SameLine();


    ///
    /// THIS IS FOR UNPARENTING
    ///
    ImGui::Button(myDocument.IsPrefab() ? "Move to Prefab Root" : "Unparent");

    if (ImGui::BeginDragDropTarget())
    {
        if (const ImGuiPayload* payload =
            ImGui::AcceptDragDropPayload("CRASHOUT_ENTITY"))
        {
            if (payload->DataSize == sizeof(Entity))
            {
                myPendingChild =
                    *static_cast<const Entity*>(payload->Data);

                myPendingParent = myDocument.prefabRoot;
            }
        }

        ImGui::EndDragDropTarget();
    }



    ImGui::Spacing();
    //ImGui::TextDisabled("Ctrl+C / V / D | F2 | Del");
    ImGui::Separator();
    ImGui::Spacing();

    myRevealSelection = selectedEntity != myLastSelection;
    for (Entity entity : scene.GetChildren(0))
    {
        DrawEntityNode(
            scene,
            entity,
            selectedEntity,
            inspector);
    }

    myLastSelection = selectedEntity;
    myRevealSelection = false;
    ImGui::Spacing();

    if (myPendingChild != 0)
    {
        if ((!myDocument.IsPrefab() || myPendingChild != myDocument.prefabRoot) &&
            scene.SetParent(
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
    return myDocument.Save(scene);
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

    if (myRevealSelection && !children.empty())
    {
        for (Entity parent = scene.GetParent(selectedEntity); parent != 0; parent = scene.GetParent(parent))
        {
            if (parent == entity) { ImGui::SetNextItemOpen(true, ImGuiCond_Always); break; }
        }
    }

	bool opened = ImGui::TreeNodeEx(
		(void*)(intptr_t)entity,
		flags,
		"%s",
		name->name.c_str());

    if (myRevealSelection && selectedEntity == entity) ImGui::SetScrollHereY(0.5f);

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