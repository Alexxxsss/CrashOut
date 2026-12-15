#include "ProjectSettingsPanel.h"
#include "EditorScenePath.h"
#include "EditorDocument.h"
#include "AssetDragDrop.h"
#include "Renderer/Camera.h"
#include "imgui.h"
#include <commdlg.h>
#include <filesystem>
#include <optional>
#include <stdexcept>
#include <system_error>
#include <iostream>
#include <iterator>
#include <utility>

namespace fs = std::filesystem;

namespace
{
    fs::path SettingsFile() { return EditorProjectRoot() / L"ProjectSettings.json"; }

    std::optional<fs::path> BrowseSkybox(HWND owner)
    {
        wchar_t filename[32768]{};
        auto dir = (EditorProjectRoot() / L"Assets").wstring();
        OPENFILENAMEW dialog{};
        dialog.lStructSize = sizeof(dialog);
        dialog.hwndOwner = owner;
        dialog.lpstrFile = filename;
        dialog.nMaxFile = static_cast<DWORD>(std::size(filename));
        dialog.lpstrInitialDir = dir.c_str();
        dialog.lpstrFilter = L"Skybox files (*.dds;*.png;*.jpg;*.jpeg;*.bmp)\0*.dds;*.png;*.jpg;*.jpeg;*.bmp\0DDS cubemap\0*.dds\0Panorama images\0*.png;*.jpg;*.jpeg;*.bmp\0";
        dialog.lpstrTitle = L"Choose Skybox";
        dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_EXPLORER;
        if (GetOpenFileNameW(&dialog)) return fs::path(filename);
        if (CommDlgExtendedError()) throw std::runtime_error("Skybox file dialog failed.");
        return std::nullopt;
    }

    std::string ImportSkybox(const fs::path& source)
    {
        const auto root = fs::canonical(EditorProjectRoot());
        const auto assets = fs::canonical(root / L"Assets");
        const auto file = fs::canonical(source);
        auto relative = file.lexically_relative(assets);
        if (!relative.empty() && !relative.has_root_path() && *relative.begin() != L"..")
            return EditorPathText(fs::path(L"Assets") / relative);
        const auto folder = assets / L"Skyboxes";
        fs::create_directories(folder);
        auto dest = folder / file.filename();
        // Never overwrite an existing project asset during import.
        for (int i = 1; fs::exists(dest); ++i)
            dest = folder / (file.stem().wstring() + L"_" + std::to_wstring(i) + file.extension().wstring());
        fs::copy_file(file, dest);
        return EditorPathText(fs::path(L"Assets/Skyboxes") / dest.filename());
    }
}

void ProjectSettingsPanel::Init(Renderer& renderer)
{
    try
    {
        mySettings = CrashOut::ProjectSettings::Load(SettingsFile());

    }
    catch (const std::exception& e)
    {
        myStatus = e.what();
        std::cerr << "[Project Settings] " << myStatus << '\n';
    }
    myDraft = mySettings;
}

void ProjectSettingsPanel::Draw(HWND owner, Renderer& renderer, bool disabled)
{
    if (!myOpen) return;
    if (myFocusProject)
    {
        ImGui::SetNextWindowFocus();
        ImGui::SetNextWindowCollapsed(false);
        myFocusProject = false;
    }
    ImGui::SetNextWindowSize(ImVec2(480, 430), ImGuiCond_FirstUseEver);
    if (ImGui::Begin("Project Settings", &myOpen))
    {
        ImGui::BeginDisabled(disabled);
        ImGui::SeparatorText("Game Display");
        int mode = static_cast<int>(myDraft.windowMode);
        if (ImGui::Combo("Window Mode", &mode, "Windowed\0Fullscreen Window (Borderless)\0Fullscreen (Exclusive)\0"))
            myDraft.windowMode = static_cast<CrashOut::WindowMode>(mode);
        ImGui::BeginDisabled(myDraft.windowMode == CrashOut::WindowMode::Borderless);
        ImGui::InputInt("Width", &myDraft.width);
        ImGui::InputInt("Height", &myDraft.height);
        ImGui::EndDisabled();
        if (myDraft.windowMode == CrashOut::WindowMode::Borderless)
            ImGui::TextWrapped("Borderless uses the monitor's desktop resolution.");
        ImGui::Checkbox("VSync", &myDraft.vsync);
        ImGui::BeginDisabled(myDraft.windowMode != CrashOut::WindowMode::Windowed);
        ImGui::Checkbox("Resizable Window", &myDraft.resizable);
        ImGui::EndDisabled();
        ImGui::TextWrapped("Display options apply when launching a standalone game, not to the editor window.");
        ImGui::Separator();
        if (ImGui::Button("Save & Apply"))
        {
            try
            {
                myDraft.Validate();
                myDraft.Save(SettingsFile());
                mySettings = myDraft;
                myStatus = "Project settings saved.";
            }
            catch (const std::exception& e) { myStatus = e.what(); }
        }
        ImGui::SameLine();
        if (ImGui::Button("Revert")) { myDraft = mySettings; myStatus.clear(); }
        ImGui::SameLine();
        if (ImGui::Button("Reset Defaults")) { myDraft = {}; myStatus = "Defaults selected; save to apply."; }
        ImGui::EndDisabled();
        if (!myStatus.empty()) ImGui::TextWrapped("%s", myStatus.c_str());
        if (disabled) ImGui::TextWrapped("Stop Play / wait for builds to finish before changing settings.");
    }
    ImGui::End();
}

void ProjectSettingsPanel::DrawScene(HWND owner, Renderer& renderer, CrashOut::Scene& scene, EditorDocument& document, bool disabled)
{
    if (!mySceneOpen) return;
    if (myFocusScene)
    {
        ImGui::SetNextWindowFocus();
        ImGui::SetNextWindowCollapsed(false);
        myFocusScene = false;
    }
    if (ImGui::Begin("Scene Settings",&mySceneOpen))
    {
        ImGui::TextWrapped("%s",scene.GetName().c_str());
        ImGui::BeginDisabled(disabled || document.IsPrefab());
        ImGui::SeparatorText("Environment");
        auto assign=[&](const std::string& path) {
            try
            {
                SkyboxRenderer candidate;
                if (!path.empty()) candidate.Load(renderer,EditorProjectRoot()/fs::u8path(path));
                scene.skyboxPath=path;
                mySkybox=std::move(candidate);
                myLoadedSkybox=path;
                document.RecordSettings(scene);
                mySceneStatus=document.status;
            }
            catch (const std::exception& e) { mySceneStatus=e.what(); }
        };
        ImGui::Button((scene.skyboxPath.empty() ? std::string("Drop skybox here###Skybox") : scene.skyboxPath+"###Skybox").c_str(),ImVec2(-1,0));
        if (!disabled && !document.IsPrefab())
            if (auto path=AcceptAsset({L".dds",L".png",L".jpg",L".jpeg",L".bmp"})) assign(*path);
        if (ImGui::Button("Browse / Import Skybox..."))
        {
            try
            {
                if (auto path=BrowseSkybox(owner))
                {
                    SkyboxRenderer validation; validation.Load(renderer,*path);
                    assign(ImportSkybox(*path));
                }
            }
            catch (const std::exception& e) { mySceneStatus=e.what(); }
        }
        ImGui::SameLine();
        if (ImGui::Button("Clear Skybox")) assign("");
        if (ImGui::Checkbox("Show skybox in Scene view",&scene.previewSkybox)) document.RecordSettings(scene);
        ImGui::TextWrapped("Set a camera's Background to Skybox to show it in game.");
        ImGui::SeparatorText("Ambient Lighting");
        ImGui::ColorEdit3("Ambient Color",&scene.ambientColor.x);
        if (ImGui::IsItemDeactivatedAfterEdit()) document.RecordSettings(scene);
        ImGui::DragFloat("Ambient Intensity",&scene.ambientIntensity,0.01f,0,10,"%.2f",ImGuiSliderFlags_AlwaysClamp);
        if (ImGui::IsItemDeactivatedAfterEdit()) document.RecordSettings(scene);
        ImGui::EndDisabled();
        if (document.IsPrefab()) ImGui::TextDisabled("Environment belongs to the scene, not the prefab.");
        if (!mySceneStatus.empty()) ImGui::TextWrapped("%s",mySceneStatus.c_str());
    }
    ImGui::End();
}
void ProjectSettingsPanel::DrawBackground(Renderer& renderer, Camera& camera, bool editorView, const CrashOut::Scene& scene)
{
    if (scene.skyboxPath!=myLoadedSkybox)
    {
        myLoadedSkybox=scene.skyboxPath;
        mySkybox.Clear();
        try { if (!myLoadedSkybox.empty()) mySkybox.Load(renderer,EditorProjectRoot()/fs::u8path(myLoadedSkybox)); }
        catch (const std::exception& e) { mySkybox.Clear(); mySceneStatus=e.what(); }
    }
    if (editorView)
        camera.SetBackground(scene.previewSkybox ? CameraBackground::Skybox : CameraBackground::Color,
            {0.12f,0.12f,0.15f});
    mySkybox.Draw(renderer,camera);
}
