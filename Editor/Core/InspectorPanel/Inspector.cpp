#include "Scripting/ScriptSource.h"
#include "AssetDragDrop.h"
#include "Renderer/Material.h"
#include "Animation/FbxMaterials.h"
#include <fstream>
#include <iterator>
#include <algorithm>
#include <cfloat>
#include "Inspector.h"
#include "EditorTheme.h"
#include "AssetThumbnails.h"
#include <imgui.h>
#include "imgui_impl_win32.h"
#include "imgui_impl_dx11.h"
#include "Component.h"
#include "../HierarchyPanel/Hierarchy.h"
#include "CrashOut/Core/AssetPath.h"
#include "Scripting/ScriptComponent.h"
#include "PropertyDrawer.h"
#include "EditorDocument.h"
#include "Scripting/ScriptGenerator.h"
#include <commdlg.h>
#include <filesystem>
#include <optional>
#include <stdexcept>


static std::optional<std::filesystem::path>
SavePrefabDialog()
{
    namespace fs = std::filesystem;

    fs::path assetsDirectory =
        fs::path(CRASHOUT_SOURCE_DIR) /
        "Sandbox" /
        "Assets";

    fs::path prefabDirectory =
        assetsDirectory / "Prefabs";

    fs::create_directories(prefabDirectory);

    std::wstring directory =
        prefabDirectory.wstring();

    wchar_t filename[32768] = L"NewPrefab.prefab";

    OPENFILENAMEW dialog{};

    dialog.lStructSize = sizeof(dialog);

    dialog.hwndOwner = static_cast<HWND>(
        ImGui::GetWindowViewport()->PlatformHandleRaw
        );

    dialog.lpstrFile = filename;
    dialog.nMaxFile = 32768;

    dialog.lpstrInitialDir = directory.c_str();

    dialog.lpstrFilter =
        L"CrashOut Prefab (*.prefab)\0*.prefab\0";

    dialog.nFilterIndex = 1;

    dialog.lpstrDefExt = L"prefab";

    dialog.lpstrTitle = L"Create Prefab";

    dialog.Flags =
        OFN_OVERWRITEPROMPT |
        OFN_PATHMUSTEXIST |
        OFN_NOCHANGEDIR |
        OFN_EXPLORER;

    if (!GetSaveFileNameW(&dialog))
    {
        if (CommDlgExtendedError() != 0)
            throw std::runtime_error(
                "Could not open prefab save dialog");

        return std::nullopt;
    }

    return fs::path(filename);
}



template<typename T>
bool DrawAddComponentItem(const char* name, Registry& registry, Entity entity)
{
    const bool exists = registry.HasComponent<T>(entity);
    const ImVec2 startPos = ImGui::GetCursorScreenPos();
    const float rowHeight = ImGui::GetFrameHeight();
    EditorTheme::IconKind iconKind = EditorTheme::IconKind::Cube;
    ImU32 iconColor = EditorTheme::Colors::ICON;
    EditorTheme::GetComponentIconInfo(typeid(T), iconKind, iconColor);
    if (exists)
    {
        iconColor = EditorTheme::Colors::ICON_DISABLED;
    }

    ImGui::Dummy(ImVec2(18.0f, rowHeight));
    EditorTheme::DrawIcon(
        ImGui::GetWindowDrawList(),
        ImVec2(startPos.x + 1.0f, startPos.y + (rowHeight - 14.0f) * 0.5f),
        ImVec2(startPos.x + 15.0f, startPos.y + (rowHeight + 14.0f) * 0.5f),
        iconKind,
        iconColor);
    ImGui::SameLine(0.0f, 4.0f);
    if (ImGui::MenuItem(name, nullptr, false, !exists))
    {
        registry.AddComponent<T>(entity);
        return true;
    }
    return false;
}

template<typename T>
bool DrawScriptField(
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
    return result.finished;
}


Inspector::Inspector(ResourceManager& resources, EditorDocument& document)
    : myResources(resources), myDocument(document)
{
}
void Inspector::Init()
{

}

void Inspector::FinishPendingEdit(CrashOut::Scene& scene)
{
    // A selection/window change can hide an active widget before ImGui reports
    // deactivation. Reconcile only the last edited entity (not the whole scene).
    if(myEditScene==&scene && myEditEntity && scene.GetRegistry().HasEntity(myEditEntity))
        myDocument.RecordEntityEdit(scene,myEditEntity);
    myEditScene=nullptr; myEditEntity=0;
}

void Inspector::Update(CrashOut::Scene& scene, Entity& selectedEntity, const CrashOut::ScriptRegistry& scriptRegistry, bool canEdit)
{
    if(myEditScene!=&scene || myEditEntity!=selectedEntity || !canEdit)
        FinishPendingEdit(scene);
    if(canEdit) {myEditScene=&scene; myEditEntity=selectedEntity;}
    // Deleting an inspected asset must invalidate its draft, even if a new asset
    // is later created at the same path.
    std::error_code assetError;
    if (!myInspectedAsset.empty() && !std::filesystem::exists(myInspectedAsset,assetError) && !assetError)
        myInspectedAsset.clear();

    if (myAddComponentEntity != 0 && myAddComponentEntity == selectedEntity)
    {
        ImGui::SetNextWindowFocus();
        ImGui::SetNextWindowCollapsed(false);
    }
    if (!ImGui::Begin("Inspector"))
    {
        ImGui::End();
        return;
    }
    if (!canEdit)
    {
        myAddComponentEntity = 0;
        ImGui::TextDisabled("Wait for builds to finish before editing components.");
        ImGui::End();
        return;
    }

    auto& registry = scene.GetRegistry();

    if (registry.HasEntity(selectedEntity))
    {
        // Unity-style Entity Header Bar (cube/prefab icon + inline editable name + entity ID badge).
        {
            const float headerWidth = ImGui::GetContentRegionAvail().x;
            const float headerHeight = 42.0f;
            const ImVec2 hPos = ImGui::GetCursorScreenPos();
            ImDrawList* draw = ImGui::GetWindowDrawList();
            draw->AddRectFilled(hPos, ImVec2(hPos.x + headerWidth, hPos.y + headerHeight),
                ImGui::GetColorU32(EditorTheme::Colors::PANEL_ELEVATED), 3.0f);
            draw->AddRect(hPos, ImVec2(hPos.x + headerWidth, hPos.y + headerHeight),
                ImGui::GetColorU32(EditorTheme::Colors::BORDER), 3.0f);

            auto* nameComp = registry.GetComponent<NameComponent>(selectedEntity);
            const bool isActive = nameComp ? nameComp->active : true;
            const bool isPrefab = myDocument.IsPrefab();
            ImU32 cubeColor = isActive
                ? EditorTheme::Colors::ICON
                : EditorTheme::Colors::ICON_DISABLED;
            EditorTheme::DrawIcon(
                draw,
                ImVec2(hPos.x + 10.0f, hPos.y + (headerHeight - 22.0f) * 0.5f),
                ImVec2(hPos.x + 32.0f, hPos.y + (headerHeight + 22.0f) * 0.5f),
                isPrefab ? EditorTheme::IconKind::Prefab : EditorTheme::IconKind::Cube,
                cubeColor);

            const std::string idBadge = "#" + std::to_string(static_cast<unsigned>(selectedEntity));
            const float badgeWidth = ImGui::CalcTextSize(idBadge.c_str()).x + 12.0f;
            const float frameHeight = ImGui::GetFrameHeight();
            const float rowY = hPos.y + (headerHeight - frameHeight) * 0.5f;

            if (nameComp)
            {
                ImGui::SetCursorScreenPos(ImVec2(hPos.x + 38.0f, rowY));
                if (ImGui::Checkbox("##EntityActive", &nameComp->active))
                {
                    SaveInspector(scene, selectedEntity);
                }
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip))
                {
                    ImGui::SetTooltip("%s", nameComp->active ? "Deactivate GameObject" : "Activate GameObject");
                }

                const float nameX = hPos.x + 38.0f + frameHeight + 6.0f;
                ImGui::SetCursorScreenPos(ImVec2(nameX, rowY));
                ImGui::SetNextItemWidth((std::max)(60.0f, headerWidth - (nameX - hPos.x) - badgeWidth - 12.0f));

                char nameBuf[256] = {};
                nameComp->name.copy(nameBuf, sizeof(nameBuf) - 1);
                ImGui::PushFont(EditorTheme::GetBoldFont());
                if (!nameComp->active)
                {
                    ImGui::PushStyleColor(ImGuiCol_Text, EditorTheme::Colors::TEXT_MUTED);
                }
                const bool nameChanged = ImGui::InputText("##EntityHeaderName", nameBuf, sizeof(nameBuf));
                const bool nameFinished = ImGui::IsItemDeactivatedAfterEdit();
                if (!nameComp->active)
                {
                    ImGui::PopStyleColor();
                }
                ImGui::PopFont();
                if (nameChanged)
                {
                    nameComp->name = nameBuf;
                }
                if (nameFinished)
                {
                    SaveInspector(scene, selectedEntity);
                }
            }
            else
            {
                ImGui::SetCursorScreenPos(ImVec2(hPos.x + 40.0f, rowY));
                ImGui::SetNextItemWidth((std::max)(60.0f, headerWidth - 40.0f - badgeWidth - 12.0f));
                ImGui::PushFont(EditorTheme::GetBoldFont());
                ImGui::AlignTextToFramePadding();
                ImGui::Text("Entity %s", idBadge.c_str());
                ImGui::PopFont();
            }

            const ImVec2 badgeMin(hPos.x + headerWidth - badgeWidth - 6.0f, hPos.y + (headerHeight - 20.0f) * 0.5f);
            draw->AddRectFilled(badgeMin, ImVec2(badgeMin.x + badgeWidth, badgeMin.y + 20.0f),
                IM_COL32(28, 28, 28, 220), 3.0f);
            const ImVec2 ts = ImGui::CalcTextSize(idBadge.c_str());
            draw->AddText(ImVec2(badgeMin.x + (badgeWidth - ts.x) * 0.5f, badgeMin.y + (20.0f - ts.y) * 0.5f),
                ImGui::GetColorU32(EditorTheme::Colors::TEXT_MUTED), idBadge.c_str());

            ImGui::SetCursorScreenPos(ImVec2(hPos.x, hPos.y + headerHeight + 6.0f));
            ImGui::Dummy(ImVec2(0.0f, 0.0f));
        }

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
        if (!myDocument.IsPrefab())
        {
            DrawPrefab(scene, selectedEntity);
        }
    }
    else
    {
        ImGui::Dummy(ImVec2(0.0f, 16.0f));
        ImGui::TextDisabled("Select an entity or asset to inspect its properties.");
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
        if (type == typeid(CrashOut::ScriptComponent) ||
            type == typeid(RelationshipComponent) ||
            type == typeid(NameComponent))
        {
            continue;
        }

        if (type == typeid(TransformComponent))
        {
            allComponents.emplace(allComponents.begin(), type);
        }
        else
        {
            allComponents.emplace_back(type);
        }
    }
}

bool Inspector::SaveInspector(CrashOut::Scene& scene,Entity entity,bool terrain)
{
    return terrain?myDocument.RecordTerrainEdit(scene,entity):myDocument.RecordEntityEdit(scene,entity);
}

void Inspector::DrawAddComponent(
    CrashOut::Scene& scene,
    Entity entity,
    const CrashOut::ScriptRegistry& scriptRegistry)
{
    auto& registry = scene.GetRegistry();

    bool openCreateScript = false;

    // The hierarchy's Add > Component action uses this same picker.
    const bool requested = myAddComponentEntity == entity;
    myAddComponentEntity = 0;
    static ImGuiTextFilter search;
    ImGui::Spacing();
    const float availWidth = ImGui::GetContentRegionAvail().x;
    const float buttonWidth = 18.0f + 14.0f + 6.0f + ImGui::CalcTextSize("Add Component").x;
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (std::max)(0.0f, (availWidth - buttonWidth) * 0.5f));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 4.0f);
    const bool openPopup = EditorTheme::IconButton(
        "##AddComponentBtn",
        EditorTheme::IconKind::Plus,
        "Add Component",
        false,
        EditorTheme::Colors::ACCENT,
        0,
        28.0f,
        "Add a built-in component or C++ script to this entity.");
    ImGui::PopStyleVar();
    if (openPopup || requested)
    {
        search.Clear();
        ImGui::OpenPopup("AddComponentPopup");
    }

    ImGui::SetNextWindowSizeConstraints(ImVec2(300, 0), ImVec2(FLT_MAX, 450));
    if (ImGui::BeginPopup("AddComponentPopup"))
    {
        bool changed = false;
        int matches = 0;
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        ImGui::SetNextItemWidth(-1);
        if (ImGui::InputTextWithHint("##ComponentSearch", "Search components and scripts...",
                                   search.InputBuf, sizeof(search.InputBuf)))
            search.Build();

        auto matchesSearch = [&](const char* name)
        {
            if (!search.PassFilter(name)) return false;
            ++matches;
            return true;
        };
        auto add = [&]<typename T>(const char* name, bool allowed = true)
        {
            if (!matchesSearch(name)) return;
            if (allowed)
                changed |= DrawAddComponentItem<T>(name, registry, entity);
            else
                ImGui::MenuItem((std::string(name)+" - root entity, no other primary collider").c_str(),nullptr,false,false);
        };

        ImGui::SeparatorText("Built-in Components");
        add.operator()<TerrainComponent>("Terrain");
        add.operator()<TerrainObjectComponent>("Terrain Object");
        add.operator()<TerrainSplineComponent>("Terrain Spline");
        add.operator()<InGameStatsComponent>("In Game Stats");
        add.operator()<MeshComponent>("Mesh");
        add.operator()<AnimatorComponent>("Animator");
        add.operator()<UICanvasComponent>("UI Canvas");
        add.operator()<MaterialComponent>("Material");
        add.operator()<AudioSourceComponent>("Audio Source");
        add.operator()<ParticleSystemComponent>("Particle System");
        add.operator()<CameraComponent>("Camera");
        add.operator()<PostProcessComponent>("Post Processing");
        const bool canAddPrimary=scene.GetParent(entity)==0 && PrimaryColliderCount(registry,entity)==0;
        add.operator()<BoxColliderComponent>("Box Collider (Physics)",canAddPrimary);
        add.operator()<StandaloneBoxColliderComponent>("Box Collider (No Physics)");
        add.operator()<SphereColliderComponent>("Sphere Collider",canAddPrimary);
        add.operator()<MeshColliderComponent>("Mesh Collider",canAddPrimary);
        add.operator()<TerrainColliderComponent>("Terrain Collider",canAddPrimary);
        add.operator()<PointLightComponent>("Point Light");
        add.operator()<DirectionalLightComponent>("Directional Light");
        add.operator()<SpotLightComponent>("Spot Light");

        ImGui::SeparatorText("Game Scripts");
        if (scriptRegistry.GetTypes().empty() && !search.IsActive())
            ImGui::TextDisabled("No scripts registered");

        for (const auto& [name, type] : scriptRegistry.GetTypes())
        {
            if (!matchesSearch(name.c_str())) continue;
            ImGui::PushID("GameScript");
            if (ImGui::MenuItem(name.c_str()))
            {
                auto* scripts = registry.GetComponent<CrashOut::ScriptComponent>(entity);
                if (!scripts)
                    scripts = &registry.AddComponent<CrashOut::ScriptComponent>(entity);

                CrashOut::ScriptEntry entry;
                entry.type = name;
                for (const auto& field : type.fields)
                    entry.properties[field.name] = field.defaultValue;
                scripts->scripts.push_back(std::move(entry));
                changed = true;
            }
            ImGui::PopID();
        }

        if (matchesSearch("Create New Script"))
        {
            ImGui::Separator();
            if (ImGui::MenuItem("Create New Script")) openCreateScript = true;
        }
        if (!matches) ImGui::TextDisabled("No matching components or scripts.");

        ImGui::EndPopup();
        if (changed) SaveInspector(scene,entity);
    }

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

    ImGui::PushID(static_cast<int>(entity));
    for (size_t i = 0; i < component->scripts.size(); ++i)
    {
        auto& entry = component->scripts[i];

        ImGui::PushID(static_cast<int>(i));

        bool settingsClicked = false;
        bool rightClicked = false;
        bool enabledChanged = false;
        const bool expanded = EditorTheme::BeginComponentCard(
            entry.type.c_str(),
            typeid(CrashOut::ScriptComponent),
            true,
            settingsClicked,
            rightClicked,
            0,
            EditorTheme::IconKind::Count,
            &entry.enabled,
            &enabledChanged);
        if (enabledChanged)
        {
            SaveInspector(scene, entity);
        }
        if (settingsClicked || rightClicked)
        {
            ImGui::OpenPopup("ScriptSettings");
        }

        bool remove = false;
        if (ImGui::BeginPopup("ScriptSettings"))
        {
            if (ImGui::MenuItem("Open Script"))
            {
                try
                {
                    const auto path = ScriptSource::FindRegistered(entry.type,
                        ScriptSource::Directory(EditorProjectRoot()));
                    ScriptSource::Open(path);
                    myScriptSourceStatus = "Opened script: " + EditorPathText(path.filename());
                }
                catch (const std::exception& e) { myScriptSourceStatus = e.what(); }
            }
            if (ImGui::MenuItem("Remove Script")) remove = true;
            ImGui::EndPopup();
        }
        if (remove)
        {
            component->scripts.erase(component->scripts.begin() + i);
            SaveInspector(scene,entity);
            ImGui::PopID();
            break;
        }

        if (expanded)
        {
            bool finished = false;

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
                            finished |= DrawScriptField<bool>(
                                entry.properties, field);
                        }
                        else if (
                            field.defaultValue.is_number_float())
                        {
                            finished |= DrawScriptField<float>(
                                entry.properties, field);
                        }
                        else if (
                            field.defaultValue.is_number_integer())
                        {
                            finished |= DrawScriptField<int>(
                                entry.properties, field);
                        }
                        else if (
                            field.defaultValue.is_string())
                        {
                            finished |= DrawScriptField<std::string>(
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
                            finished = true;
                        }

                        ImGui::PopID();
                    }
                }
            }

            if (finished) SaveInspector(scene,entity);
        }
        if (expanded)
        {
            EditorTheme::EndComponentCard();
        }

        ImGui::PopID();
    }
    if (!myScriptSourceStatus.empty())
        ImGui::TextWrapped("%s", myScriptSourceStatus.c_str());
    ImGui::PopID();
}










void Inspector::DrawPrefab(
    CrashOut::Scene& scene,
    Entity entity)
{
    namespace fs = std::filesystem;

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    if (EditorTheme::IconButton(
        "##CreatePrefabBtn",
        EditorTheme::IconKind::Prefab,
        "Create Prefab...",
        false,
        EditorTheme::Colors::ACCENT,
        0,
        26.0f,
        "Save this entity hierarchy as a reusable .prefab asset."))
    {
        try
        {
            auto path = SavePrefabDialog();

            if (!path)
                return;

            if (path->extension() != L".prefab")
            {
                throw std::runtime_error(
                    "Expected a .prefab file");
            }

            fs::path assetsDirectory =
                fs::path(CRASHOUT_SOURCE_DIR) /
                "Sandbox" /
                "Assets";

            fs::path relativePath = fs::relative(
                *path,
                assetsDirectory
            );

            if (relativePath.empty() ||
                relativePath.has_root_path() ||
                *relativePath.begin() == L"..")
            {
                throw std::runtime_error(
                    "Save the prefab inside Sandbox/Assets");
            }

            CrashOut::SceneSerializer::SavePrefab(
                scene,
                entity,
                *path
            );

            fs::path assetPath =
                fs::path("Assets") / relativePath;

            fs::path runtimePath =
                CrashOut::AssetPath(assetPath);

            if (!fs::exists(runtimePath) || !fs::equivalent(*path, runtimePath))
            {
                fs::create_directories(runtimePath.parent_path());
                fs::copy_file(*path, runtimePath, fs::copy_options::overwrite_existing);
            }

            auto utf8 = assetPath.generic_u8string();

            myPrefabStatus =
                "Created: " +
                std::string(utf8.begin(), utf8.end());
        }
        catch (const std::exception& e)
        {
            myPrefabStatus =
                std::string("Prefab error: ") +
                e.what();
        }
    }

    if (!myPrefabStatus.empty())
    {
        ImGui::TextWrapped(
            "%s",
            myPrefabStatus.c_str()
        );

        if (ImGui::Button("Dismiss Prefab Message"))
        {
            myPrefabStatus.clear();
        }
    }
}

namespace
{
    bool DrawMaterialReference(const char* title,std::string& value,bool shader)
    {
        namespace fs=std::filesystem;
        ImGui::PushID(title);
        ImGui::TextUnformatted(title);
        bool changed=false;
        std::string label=(value.empty() ? std::string("Select / drop asset...") : value)+"###Path";
        if (ImGui::Button(label.c_str(),ImVec2(-1,0)))
        {
            wchar_t filename[32768]{};
            auto initial=(EditorProjectRoot()/L"Assets").wstring();
            OPENFILENAMEW dialog{};
            dialog.lStructSize=sizeof(dialog);
            dialog.hwndOwner=static_cast<HWND>(ImGui::GetWindowViewport()->PlatformHandleRaw);
            dialog.lpstrFile=filename; dialog.nMaxFile=32768; dialog.lpstrInitialDir=initial.c_str();
            dialog.lpstrFilter=shader ? L"HLSL Shader\0*.hlsl\0" : L"Textures\0*.png;*.jpg;*.jpeg;*.bmp;*.dds;*.tif;*.tiff;*.gif\0";
            dialog.Flags=OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR|OFN_EXPLORER;
            if (GetOpenFileNameW(&dialog))
            {
                auto relative=fs::path(filename).lexically_relative(EditorProjectRoot());
                if (relative.empty() || relative.has_root_path() || *relative.begin()!=L"Assets")
                { ImGui::PopID(); throw std::runtime_error("Choose a file inside Assets."); }
                value=EditorPathText(relative); changed=true;
            }
        }
        auto drop=shader ? AcceptAsset({L".hlsl"}) : AcceptAsset({L".png",L".jpg",L".jpeg",L".bmp",L".dds",L".tif",L".tiff",L".gif"});
        if (drop) { value=*drop; changed=true; }
        if (!value.empty() && ImGui::SmallButton("Clear")) { value.clear(); changed=true; }
        ImGui::PopID();
        return changed;
    }
}

void Inspector::DrawAsset(const std::filesystem::path& path,bool disabled)
{
    namespace fs=std::filesystem;
    ImGui::Begin("Inspector");
    const std::string relativeText = EditorPathText(path.lexically_relative(EditorProjectRoot()));
    const bool isFolder = std::filesystem::is_directory(path);
    const AssetVisual visual = GetAssetVisual(path, isFolder);

    // Unity-style Asset Header Card with icon, name, type badge and reload button.
    {
        const float headerWidth = ImGui::GetContentRegionAvail().x;
        const float headerHeight = 48.0f;
        const ImVec2 hPos = ImGui::GetCursorScreenPos();
        ImDrawList* draw = ImGui::GetWindowDrawList();
        draw->AddRectFilled(hPos, ImVec2(hPos.x + headerWidth, hPos.y + headerHeight),
            ImGui::GetColorU32(EditorTheme::Colors::PANEL_ELEVATED), 3.0f);
        draw->AddRect(hPos, ImVec2(hPos.x + headerWidth, hPos.y + headerHeight),
            ImGui::GetColorU32(EditorTheme::Colors::BORDER), 3.0f);
        DrawAssetIcon(draw, ImVec2(hPos.x + 8.0f, hPos.y + 8.0f), ImVec2(hPos.x + 40.0f, hPos.y + 40.0f), visual);
        const std::string fileName = EditorPathText(path.filename());
        ImFont* bold = EditorTheme::GetBoldFont();
        draw->AddText(bold, ImGui::GetFontSize(), ImVec2(hPos.x + 48.0f, hPos.y + 9.0f),
            ImGui::GetColorU32(EditorTheme::Colors::TEXT_PRIMARY), fileName.c_str());
        draw->AddText(ImVec2(hPos.x + 48.0f, hPos.y + 27.0f),
            ImGui::GetColorU32(EditorTheme::Colors::TEXT_MUTED), AssetVisualName(visual));
        ImGui::SetCursorScreenPos(ImVec2(hPos.x, hPos.y + headerHeight + 4.0f));
        ImGui::Dummy(ImVec2(0.0f, 0.0f));
        ImGui::TextDisabled("%s", relativeText.c_str());
        ImGui::Separator();
    }
    auto ext=path.extension().wstring();
    std::transform(ext.begin(),ext.end(),ext.begin(),[](wchar_t c){return std::towlower(c);});
    if (path!=myInspectedAsset)
    {
        myInspectedAsset=path; myAssetLoaded=false; myAssetStatus.clear(); myShaderText.clear();
    }
    auto reload=[&]() {
        if (ext==L".material") myMaterialDraft=MaterialAsset::Load(path);
        else if (ext==L".hlsl")
        {
            std::ifstream f(path,std::ios::binary);
            if (!f) throw std::runtime_error("Cannot open asset.");
            std::string source((std::istreambuf_iterator<char>(f)),std::istreambuf_iterator<char>());
            if (source.size()>=256*1024) throw std::runtime_error("Asset too large for built-in editor.");
            myShaderText.assign(256*1024,0);
            std::copy(source.begin(),source.end(),myShaderText.begin());
        }
        myAssetLoaded=true; myAssetStatus.clear();
    };
    try
    {
        if (!myAssetLoaded && myAssetStatus.empty()) reload();
        ImGui::BeginDisabled(disabled);
        if (EditorTheme::IconButton("##ReloadAssetBtn", EditorTheme::IconKind::Refresh,
                "Reload from disk", false, EditorTheme::Colors::ACCENT, 0, 24.0f,
                "Discard unsaved edits and reload this asset from disk.")) { try { reload(); } catch(const std::exception& e) { myAssetStatus=e.what(); } }
        if (myAssetLoaded && ext==L".material")
        {
            auto& m=myMaterialDraft;
            ImGui::SeparatorText("Surface");
            ImGui::ColorEdit4("Base Color / Alpha",&m.color.x);
            ImGui::SliderFloat("Alpha cutoff",&m.alphaCutoff,0.f,1.f,"%.2f",ImGuiSliderFlags_AlwaysClamp);
            if(ImGui::IsItemHovered()) ImGui::SetTooltip("0 = disabled. Try 0.45 for foliage with alpha. Cutout writes depth, casts masked shadows and renders both sides. Custom pixel shaders must use cSurface.w to clip.");
            ImGui::BeginDisabled(m.alphaCutoff>0.f);
            ImGui::Checkbox("Transparent",&m.transparent);
            ImGui::EndDisabled();
            ImGui::Checkbox("Unlit",&m.unlit);
            ImGui::SliderFloat("Roughness",&m.roughness,0,1);
            ImGui::SliderFloat("Metallic",&m.metallic,0,1);
            ImGui::SliderFloat("Normal Strength",&m.normalStrength,0,4);
            ImGui::ColorEdit3("Emission Color",&m.emission.x,ImGuiColorEditFlags_HDR|ImGuiColorEditFlags_Float);
            ImGui::SliderFloat("Emission Intensity",&m.emissionIntensity,0,100,"%.2f",ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp);
            ImGui::SeparatorText("Texture Maps");
            ImGui::DragFloat2("Tile size X / Y",&m.tileSize.x,.01f,.001f,1024.f,"%.3f",ImGuiSliderFlags_AlwaysClamp);
            if(ImGui::IsItemHovered()) ImGui::SetTooltip("UV units per repeat. 1 = original size; 0.5 = two repeats.");
            if(ImGui::SmallButton("Reset tile size")) m.tileSize={1,1};
            // Each picker reports problems without aborting the ImGui ID stack.
            try
            {
                DrawMaterialReference("Albedo",m.albedo,false);
                DrawMaterialReference("Normal Map",m.normal,false);
                bool hadRoughness=!m.roughnessMap.empty(), hadMetallic=!m.metallicMap.empty();
                if (DrawMaterialReference("Roughness Map (R)",m.roughnessMap,false) && !hadRoughness && !m.roughnessMap.empty()) m.roughness=1;
                if (DrawMaterialReference("Metallic Map (R)",m.metallicMap,false) && !hadMetallic && !m.metallicMap.empty()) m.metallic=1;
                DrawMaterialReference("Ambient Occlusion (R)",m.occlusion,false);
                bool hadEmission=!m.emissiveMap.empty();
                if (DrawMaterialReference("Emission Map",m.emissiveMap,false) && !hadEmission && !m.emissiveMap.empty() &&
                    m.emission.x==0 && m.emission.y==0 && m.emission.z==0) m.emission={1,1,1};
                ImGui::SeparatorText("Custom Shaders");
                DrawMaterialReference("Vertex Shader",m.vertexShader,true);
                DrawMaterialReference("Pixel Shader",m.pixelShader,true);
            }
            catch (const std::exception& e) { myAssetStatus=e.what(); }
            ImGui::DragFloat4("Custom Parameters",&m.customParameters.x,0.01f);
            ImGui::TextWrapped("Empty shaders use engine defaults. Save & Apply saves your draft, recompiles custom shaders and updates every entity using this material.");
            if (ImGui::Button("Save & Apply"))
            {
                try
                {
                    myResources.SaveMaterial(EditorPathText(path.lexically_relative(EditorProjectRoot())),m);
                    myAssetStatus="Material saved; all references updated.";
                }
                catch(const std::exception& e) { myAssetStatus=e.what(); }
            }
        }
        else if (myAssetLoaded && ext==L".fbx" && fs::is_regular_file(path))
        {
            ImGui::SeparatorText("FBX Assets");
            ImGui::TextWrapped("Extract textures and material assets into a folder next to this FBX. Existing extracted files will not be overwritten. Extract Materials also copies the textures needed by its materials.");
            if(ImGui::Button("Extract Materials",ImVec2(-1,0)))
            {
                try { myAssetStatus=CrashOut::ExtractFbxAssets(path,EditorProjectRoot(),true); }
                catch(const std::exception& e) { myAssetStatus=e.what(); }
            }
            if(ImGui::Button("Extract Textures",ImVec2(-1,0)))
            {
                try { myAssetStatus=CrashOut::ExtractFbxAssets(path,EditorProjectRoot(),false); }
                catch(const std::exception& e) { myAssetStatus=e.what(); }
            }
            ImGui::TextWrapped("Drag extracted .material assets directly onto model parts in the Scene view, or assign them in the Material component.");
        }
        else if (myAssetLoaded && ext==L".ui")
        {
            ImGui::TextUnformatted("UI Asset");
            ImGui::TextWrapped("Double-click to open the UI Editor. Drag onto a UI Canvas component or into the Scene view.");
        }
        else if (myAssetLoaded && ext==L".animgraph")
        {
            ImGui::TextUnformatted("Animation Graph");
            ImGui::TextWrapped("Double-click this asset in Assets to open the visual Animation Graph panel. Drag it onto an Animator component to assign it.");
        }
        else if (myAssetLoaded && ext==L".hlsl")
        {
            ImGui::TextWrapped("Use main as the entry point. Assign this shader in a material and Save & Apply to compile.");
            ImGui::InputTextMultiline("##Shader",myShaderText.data(),myShaderText.size(),ImVec2(-1,360),ImGuiInputTextFlags_AllowTabInput);
            if (ImGui::Button("Save Shader"))
            {
                try
                {
                    auto temp=path; temp+=L".tmp";
                    std::ofstream f(temp,std::ios::binary|std::ios::trunc);
                    f<<myShaderText.data(); f.close();
                    if (!f || !MoveFileExW(temp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))
                        throw std::runtime_error("Cannot save shader.");
                    myAssetStatus="Shader saved. Reapply referencing materials to compile.";
                }
                catch(const std::exception& e) { myAssetStatus=e.what(); }
            }
        }
        else if (myAssetLoaded && ScriptSource::IsSourceFile(path) && fs::is_regular_file(path))
        {
            ImGui::TextWrapped("C/C++ source file. Save changes in your code editor, then press Ctrl+R to build and reload game scripts.");
            if (ImGui::Button("Open Script"))
            {
                try { ScriptSource::Open(path); myAssetStatus = "Script opened."; }
                catch (const std::exception& e) { myAssetStatus = e.what(); }
            }
        }
        else if (myAssetLoaded)
        {
            std::error_code ec;
            if (fs::is_regular_file(path,ec))
            {
                const auto size=fs::file_size(path,ec);
                if (!ec) ImGui::Text("Size: %llu bytes",static_cast<unsigned long long>(size));
                ImGui::TextWrapped("Drag this asset onto a compatible component or material field.");
            }
            else ImGui::TextUnformatted("Folder");
        }
        ImGui::EndDisabled();
    }
    catch(const std::exception& e) { myAssetStatus=e.what(); }
    if (!myAssetStatus.empty()) ImGui::TextWrapped("%s",myAssetStatus.c_str());
    ImGui::End();
}
