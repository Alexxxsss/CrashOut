#include "Hierarchy.h"
#include "imgui.h"
#include "../InspectorPanel/Inspector.h"
#include "EditorDocument.h"
#include "Terrain/TerrainSystem.h"
#include <algorithm>
#include <cstring>
#include <stdexcept>

Hierarchy::Hierarchy(EditorDocument& document, ResourceManager& resources)
    : myDocument(document), myResources(resources)
{
}

void Hierarchy::Init() {}

void Hierarchy::Update(CrashOut::Scene& scene, Entity& selectedEntity, Inspector& inspector, bool canEdit)
{
    auto& registry = scene.GetRegistry();
    myFocused = false;
    if (!ImGui::Begin("Hierarchy"))
    {
        ImGui::End();
        return;
    }

    myFocused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
    const bool hasSelection = registry.HasEntity(selectedEntity);
    const bool isPrefabRoot = myDocument.IsPrefab() && selectedEntity == myDocument.prefabRoot;
    const bool shortcuts = canEdit && myFocused &&
        !ImGui::GetIO().WantTextInput && !ImGui::IsAnyItemActive() &&
        !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel) &&
        !ImGui::IsMouseDown(ImGuiMouseButton_Right);

    if (shortcuts)
    {
        if (hasSelection && !isPrefabRoot && ImGui::IsKeyPressed(ImGuiKey_Delete, false))
            Queue(Action::Delete, selectedEntity);
        else if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_N))
            Queue(Action::CreateRoot);
        else if (hasSelection && ImGui::IsKeyPressed(ImGuiKey_F2, false))
            Queue(Action::Rename, selectedEntity);
    }

    ImGui::TextDisabled("This is the root for your scene stuffies.");
    if (!canEdit) ImGui::TextDisabled("Stop Play / wait for builds to edit.");

    // Retain the existing drag-to-root workflow alongside the context menu.
    ImGui::BeginDisabled(!canEdit);
    if (ImGui::Button(myDocument.IsPrefab() ? "Prefab Root" : "Scene Root", ImVec2(-1, 0)))
        selectedEntity = myDocument.IsPrefab() ? myDocument.prefabRoot : 0;
    if (canEdit) AcceptReparentDrop(myDocument.IsPrefab() ? myDocument.prefabRoot : 0);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Drop an entity here to move it to the root.");
    ImGui::EndDisabled();
    if (ImGui::BeginPopupContextItem("RootActions"))
    {
        if (ImGui::MenuItem("Create Empty...", "Ctrl+Shift+N", false, canEdit))
            Queue(Action::CreateRoot);
        if (ImGui::MenuItem("Paste", "Ctrl+V", false, canEdit && !myClipboard.empty()))
            Queue(Action::Paste);
        ImGui::EndPopup();
    }
    ImGui::Separator();

    myRevealSelection = selectedEntity != myLastSelection;
    for (Entity entity : scene.GetChildren(0))
        DrawEntityNode(scene, entity, selectedEntity, inspector, canEdit);
    myLastSelection = selectedEntity;
    myRevealSelection = false;

    if (ImGui::BeginPopupContextWindow("HierarchyBackground",
        ImGuiPopupFlags_MouseButtonRight | ImGuiPopupFlags_NoOpenOverItems))
    {
        if (ImGui::MenuItem("Create Empty", "Ctrl+Shift+N", false, canEdit))
            Queue(Action::CreateRoot);
        if (ImGui::MenuItem("Paste", "Ctrl+V", false, canEdit && !myClipboard.empty()))
            Queue(Action::Paste);
        ImGui::EndPopup();
    }

    // Apply changes only after the tree has finished traversing. The same
    // commands serve keyboard shortcuts and context menus.
    ExecuteAction(scene, selectedEntity, inspector, canEdit);
    if (myPendingChild != 0)
    {
        if (canEdit)
        {
            if ((!myDocument.IsPrefab() || (myPendingChild != myDocument.prefabRoot && myPendingParent != 0)) &&
                scene.SetParent(myPendingChild, myPendingParent, true))
            {
                selectedEntity = myPendingChild;
                SaveHierarchy(scene,myPendingChild);
            }
            else myDocument.status = "Cannot reparent entity (invalid hierarchy or physics constraint).";
        }
        myPendingChild = myPendingParent = 0;
    }
    DrawDialogs(scene, selectedEntity, inspector, canEdit);
    ImGui::End();
}

bool Hierarchy::SaveHierarchy(CrashOut::Scene& scene,Entity entity)
{ return entity?myDocument.RecordEntityEdit(scene,entity):myDocument.RecordStructure(scene); }

void Hierarchy::AcceptReparentDrop(Entity parent)
{
    if (ImGui::BeginDragDropTarget())
    {
        if (const auto* payload = ImGui::AcceptDragDropPayload("CRASHOUT_ENTITY"))
        {
            if (payload->IsDelivery() && payload->DataSize == sizeof(Entity))
            {
                myPendingChild = *static_cast<const Entity*>(payload->Data);
                myPendingParent = parent;
            }
        }
        ImGui::EndDragDropTarget();
    }
}

void Hierarchy::DrawEntityNode(CrashOut::Scene& scene, Entity entity, Entity& selectedEntity,
    Inspector& inspector, bool canEdit)
{
    auto& registry = scene.GetRegistry();
    const auto* name = registry.GetComponent<NameComponent>(entity);
    if (!name) return;

    const auto children = scene.GetChildren(entity);
    ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_OpenOnArrow;
    if (selectedEntity == entity) flags |= ImGuiTreeNodeFlags_Selected;
    if (children.empty()) flags |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;
    if (myRevealSelection && !children.empty())
    {
        for (Entity parent = scene.GetParent(selectedEntity); parent != 0; parent = scene.GetParent(parent))
            if (parent == entity) { ImGui::SetNextItemOpen(true, ImGuiCond_Always); break; }
    }

    const bool activeInHierarchy = IsEntityActive(registry, entity);
    if (!activeInHierarchy)
    {
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.46f, 0.46f, 0.46f, 1.0f));
    }
    const bool opened = ImGui::TreeNodeEx(reinterpret_cast<void*>(static_cast<intptr_t>(entity)), flags, "%s", name->name.c_str());
    if (!activeInHierarchy)
    {
        ImGui::PopStyleColor();
    }
    if (myRevealSelection && selectedEntity == entity) ImGui::SetScrollHereY(0.5f);
    if ((ImGui::IsItemClicked(ImGuiMouseButton_Left) && !ImGui::IsItemToggledOpen()) ||
        ImGui::IsItemClicked(ImGuiMouseButton_Right))
    {
        selectedEntity = entity;
        inspector.LoadInspectorComponents(scene, selectedEntity);
    }

    if (canEdit && ImGui::BeginDragDropSource())
    {
        ImGui::SetDragDropPayload("CRASHOUT_ENTITY", &entity, sizeof(Entity));
        ImGui::TextUnformatted(name->name.c_str());
        ImGui::EndDragDropSource();
    }
    if (canEdit) AcceptReparentDrop(entity);

    if (ImGui::BeginPopupContextItem())
    {
        const bool protectedRoot = myDocument.IsPrefab() && entity == myDocument.prefabRoot;
        const Entity root = myDocument.IsPrefab() ? myDocument.prefabRoot : 0;
        const bool canUnparent = !protectedRoot && scene.GetParent(entity) != root;
        if (ImGui::BeginMenu("Add", canEdit))
        {
            if (ImGui::MenuItem("Empty Child...")) Queue(Action::CreateChild, entity);
            if (ImGui::MenuItem("Component...")) Queue(Action::AddComponent, entity);
            ImGui::EndMenu();
        }
        if (ImGui::MenuItem("Rename...", "F2", false, canEdit)) Queue(Action::Rename, entity);
        if (ImGui::MenuItem(myDocument.IsPrefab() ? "Move to Prefab Root" : "Unparent",
            nullptr, false, canEdit && canUnparent)) Queue(Action::Unparent, entity);
        ImGui::Separator();
        if (ImGui::MenuItem("Copy", "Ctrl+C", false, canEdit)) Queue(Action::Copy, entity);
        if (ImGui::MenuItem("Paste", "Ctrl+V", false, canEdit && !myClipboard.empty())) Queue(Action::Paste, entity);
        if (ImGui::MenuItem("Duplicate", "Ctrl+D", false, canEdit && !protectedRoot)) Queue(Action::Duplicate, entity);
        ImGui::Separator();
        if (ImGui::MenuItem("Delete...", "Del", false, canEdit && !protectedRoot)) Queue(Action::Delete, entity);
        ImGui::EndPopup();
    }

    if (opened && !children.empty())
    {
        for (Entity child : children) DrawEntityNode(scene, child, selectedEntity, inspector, canEdit);
        ImGui::TreePop();
    }
}

bool Hierarchy::CanClipboardAction(ClipboardAction action, const CrashOut::Scene& scene,
    Entity selection) const
{
    if (action == ClipboardAction::Paste) return !myClipboard.empty();
    if (!scene.GetRegistry().HasEntity(selection)) return false;
    return action != ClipboardAction::Duplicate || !myDocument.IsPrefab() || selection != myDocument.prefabRoot;
}

bool Hierarchy::PerformClipboardAction(ClipboardAction action, CrashOut::Scene& scene,
    Entity& selection, Inspector& inspector)
{
    if (!CanClipboardAction(action, scene, selection)) return false;
    try
    {
        if (action == ClipboardAction::Copy)
        {
            myClipboard = CrashOut::SceneSerializer::CopySubtree(scene, selection);
            myDocument.status = "Copied entity and children";
            return true;
        }

        const auto snapshot = action == ClipboardAction::Duplicate
            ? CrashOut::SceneSerializer::CopySubtree(scene, selection) : myClipboard;
        const Entity root = myDocument.IsPrefab() ? myDocument.prefabRoot : 0;
        Entity parent = scene.GetRegistry().HasEntity(selection) ? scene.GetParent(selection) : root;
        if (myDocument.IsPrefab() && parent == 0) parent = root;
        selection = CrashOut::SceneSerializer::PasteSubtree(scene, snapshot, myResources, parent);
        if (auto* name = scene.GetRegistry().GetComponent<NameComponent>(selection))
            name->name += " (Copy)";
        inspector.LoadInspectorComponents(scene, selection);
        SaveHierarchy(scene);
        return true;
    }
    catch (const std::exception& e)
    {
        myDocument.status = std::string("Clipboard: ") + e.what();
        return false;
    }
}

void Hierarchy::ExecuteAction(CrashOut::Scene& scene, Entity& selectedEntity, Inspector& inspector, bool canEdit)
{
    const auto action = myAction;
    const auto entity = myActionEntity;
    myAction = Action::None;
    myActionEntity = 0;
    if (!canEdit || action == Action::None) return;

    auto& registry = scene.GetRegistry();
    const bool exists = registry.HasEntity(entity);
    const bool protectedRoot = myDocument.IsPrefab() && entity == myDocument.prefabRoot;
    const Entity root = myDocument.IsPrefab() ? myDocument.prefabRoot : 0;
    try
    {
        switch (action)
        {
        case Action::CreateRoot:
        case Action::CreateChild:
        {
            if (action == Action::CreateChild && !exists)
            {
                break;
            }
            myCreateParent = action == Action::CreateChild ? entity : root;
            std::memcpy(myCreateBuffer, "New Entity", sizeof("New Entity"));
            ImGui::OpenPopup("Create Entity");
            break;
        }
        case Action::AddComponent:
        {
            if (exists)
            {
                selectedEntity = entity;
                inspector.RequestAddComponent(entity);
            }
            break;
        }
        case Action::Rename:
        {
            if (const auto* name = registry.GetComponent<NameComponent>(entity))
            {
                myRenameEntity = entity;
                const auto count = (std::min)(name->name.size(), sizeof(myRenameBuffer)-1);
                std::memcpy(myRenameBuffer, name->name.data(), count);
                myRenameBuffer[count] = '\0';
                ImGui::OpenPopup("Rename Entity");
            }
            break;
        }
        case Action::Delete:
        {
            if (exists && !protectedRoot)
            {
                myDeleteEntity = entity;
                ImGui::OpenPopup("Delete Entity");
            }
            break;
        }
        case Action::Unparent:
        {
            if (exists && !protectedRoot && scene.GetParent(entity) != root)
            {
                if (!scene.SetParent(entity, root, true))
                {
                    throw std::runtime_error("Could not unparent entity.");
                }
                selectedEntity = entity;
                SaveHierarchy(scene,entity);
            }
            break;
        }
        case Action::Copy:
        case Action::Paste:
        case Action::Duplicate:
        {
            // Context-menu actions and the viewport shortcuts share the clipboard.
            Entity target = exists ? entity : 0;
            const bool performed = PerformClipboardAction(action == Action::Copy ? ClipboardAction::Copy :
                action == Action::Paste ? ClipboardAction::Paste : ClipboardAction::Duplicate,
                scene, target, inspector);
            if (performed && action != Action::Copy)
            {
                selectedEntity = target;
            }
            break;
        }
        default:
        {
            break;
        }
        }
    }
    catch (const std::exception& e) { myDocument.status = std::string("Hierarchy: ") + e.what(); }
}

void Hierarchy::DrawDialogs(CrashOut::Scene& scene, Entity& selectedEntity, Inspector& inspector, bool canEdit)
{
    auto& registry = scene.GetRegistry();
    if (ImGui::BeginPopupModal("Create Entity", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        const auto* parentName = registry.GetComponent<NameComponent>(myCreateParent);
        ImGui::Text("Parent: %s", parentName ? parentName->name.c_str() : "Scene Root");
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        ImGui::BeginDisabled(!canEdit || (myCreateParent != 0 && !parentName));
        const bool enter = ImGui::InputText("Name", myCreateBuffer, sizeof(myCreateBuffer),
            ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
        if ((ImGui::Button("Create") || enter) && canEdit && (myCreateParent == 0 || parentName) && myCreateBuffer[0])
        {
            try
            {
                const Entity created = scene.CreateEntity(myCreateBuffer);
                if (myCreateParent && !scene.SetParent(created, myCreateParent, false))
                {
                    scene.DestroyEntity(created);
                    throw std::runtime_error("Could not attach child.");
                }
                selectedEntity = created;
                inspector.LoadInspectorComponents(scene, selectedEntity);
                SaveHierarchy(scene);
                ImGui::CloseCurrentPopup();
            }
            catch (const std::exception& e) { myDocument.status = e.what(); }
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    if (ImGui::BeginPopupModal("Rename Entity", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        auto* name = registry.GetComponent<NameComponent>(myRenameEntity);
        ImGui::BeginDisabled(!canEdit || !name);
        const bool enter = ImGui::InputText("Name", myRenameBuffer, sizeof(myRenameBuffer),
            ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
        if ((ImGui::Button("Rename") || enter) && canEdit && myRenameBuffer[0] && name)
        {
            name->name = myRenameBuffer;
            SaveHierarchy(scene,myRenameEntity);
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    if (ImGui::BeginPopupModal("Delete Entity", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        const auto* name = registry.GetComponent<NameComponent>(myDeleteEntity);
        const bool allowed = canEdit && name && (!myDocument.IsPrefab() || myDeleteEntity != myDocument.prefabRoot);
        ImGui::Text("Delete %s and its children?", name ? name->name.c_str() : "this entity");
        if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) ImGui::CloseCurrentPopup();
        ImGui::SetItemDefaultFocus();
        ImGui::SameLine();
        ImGui::BeginDisabled(!allowed);
        if (ImGui::Button("Delete") && allowed && myDocument.PrepareDelete(scene,myDeleteEntity))
        {
            bool hadSpline = false;
            bool hadObject = false;
            for (Entity sub : scene.GetSubtree(myDeleteEntity))
            {
                hadSpline |= registry.HasComponent<TerrainSplineComponent>(sub);
                hadObject |= registry.HasComponent<TerrainObjectComponent>(sub);
            }
            scene.DestroyEntity(myDeleteEntity);
            if (hadSpline)
            {
                CrashOut::TerrainSystem::ApplyTerrainSplines(registry, 0, true);
            }
            if (hadObject)
            {
                CrashOut::TerrainSystem::ApplyTerrainObjects(registry, 0);
            }
            if (!registry.HasEntity(selectedEntity)) selectedEntity = 0;
            SaveHierarchy(scene);
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndDisabled();
        ImGui::EndPopup();
    }
}
