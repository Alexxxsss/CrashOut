#include "ProjectSettingsPanel.h"
#include "EditorScenePath.h"
#include "EditorDocument.h"
#include "AssetDragDrop.h"
#include "Renderer/Camera.h"
#include "imgui.h"
#include <commdlg.h>
#include <cstdio>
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

    std::optional<fs::path> BrowseSplashAsset(HWND owner)
    {
        wchar_t filename[32768]{};
        auto dir = (EditorProjectRoot() / L"Assets").wstring();
        OPENFILENAMEW dialog{};
        dialog.lStructSize = sizeof(dialog);
        dialog.hwndOwner = owner;
        dialog.lpstrFile = filename;
        dialog.nMaxFile = static_cast<DWORD>(std::size(filename));
        dialog.lpstrInitialDir = dir.c_str();
        dialog.lpstrFilter = L"Splash screens (*.png;*.mp4)\0*.png;*.mp4\0PNG images (*.png)\0*.png\0MP4 videos (*.mp4)\0*.mp4\0";
        dialog.lpstrTitle = L"Add Splash Screen";
        dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_EXPLORER;
        if (GetOpenFileNameW(&dialog)) return fs::path(filename);
        if (CommDlgExtendedError()) throw std::runtime_error("Splash screen file dialog failed.");
        return std::nullopt;
    }

    std::string ImportSplashAsset(const fs::path& source)
    {
        const auto root = fs::canonical(EditorProjectRoot());
        const auto assets = fs::canonical(root / L"Assets");
        const auto file = fs::canonical(source);
        auto relative = file.lexically_relative(assets);
        if (!relative.empty() && !relative.has_root_path() && *relative.begin() != L"..")
            return EditorPathText(fs::path(L"Assets") / relative);
        const auto folder = assets / L"Splashes";
        fs::create_directories(folder);
        auto dest = folder / file.filename();
        for (int i = 1; fs::exists(dest); ++i)
            dest = folder / (file.stem().wstring() + L"_" + std::to_wstring(i) + file.extension().wstring());
        fs::copy_file(file, dest);
        return EditorPathText(fs::path(L"Assets/Splashes") / dest.filename());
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

        ImGui::SeparatorText("Splash Screens");
        static int sEditingSplash = -1;
        static bool sOpenSplashModal = false;
        ImGui::DragFloat("Time Between Screens", &myDraft.splashGapSeconds, 0.05f, 0.0f, 10.0f, "%.2f s", ImGuiSliderFlags_AlwaysClamp);
        ImGui::ColorEdit3("Between Screen Color", myDraft.splashGapColor.data());

        if (ImGui::Button("Add Splash Screen (.png / .mp4)..."))
        {
            try
            {
                if (auto picked = BrowseSplashAsset(owner))
                {
                    CrashOut::SplashScreenItem item;
                    item.assetPath = ImportSplashAsset(*picked);
                    myDraft.splashScreens.push_back(std::move(item));
                    myStatus = "Splash screen added; click Save & Apply.";
                }
            }
            catch (const std::exception& e)
            {
                myStatus = e.what();
            }
        }
        if (auto dropped = AcceptAsset({ L".png", L".mp4" }))
        {
            CrashOut::SplashScreenItem item;
            item.assetPath = *dropped;
            myDraft.splashScreens.push_back(std::move(item));
            myStatus = "Splash screen added; click Save & Apply.";
        }
        ImGui::TextDisabled("Right-click a splash screen below to edit its settings, reorder, or remove it.");

        if (ImGui::BeginChild("##SplashList", ImVec2(0, 140), true))
        {
            int removeIndex = -1;
            int moveFrom = -1;
            int moveTo = -1;
            for (int i = 0; i < static_cast<int>(myDraft.splashScreens.size()); ++i)
            {
                const auto& item = myDraft.splashScreens[static_cast<size_t>(i)];
                const bool isVideo = item.IsVideo();
                const std::string filename = EditorPathText(fs::u8path(item.assetPath).filename());
                char rowLabel[256] = {};
                if (isVideo)
                {
                    std::snprintf(rowLabel, sizeof(rowLabel), "[MP4] %s  (%.2fx)", filename.c_str(), item.playbackSpeed);
                }
                else
                {
                    std::snprintf(rowLabel, sizeof(rowLabel), "[PNG] %s  (%.1fs | fade %.1f/%.1fs)",
                        filename.c_str(), item.duration, item.fadeIn, item.fadeOut);
                }
                ImGui::PushID(i);
                ImGui::Selectable(rowLabel, sEditingSplash == i);
                if (ImGui::BeginPopupContextItem("##SplashItemMenu"))
                {
                    if (ImGui::MenuItem("Settings..."))
                    {
                        sEditingSplash = i;
                        sOpenSplashModal = true;
                    }
                    if (ImGui::MenuItem("Move Up", nullptr, false, i > 0))
                    {
                        moveFrom = i;
                        moveTo = i - 1;
                    }
                    if (ImGui::MenuItem("Move Down", nullptr, false, i + 1 < static_cast<int>(myDraft.splashScreens.size())))
                    {
                        moveFrom = i;
                        moveTo = i + 1;
                    }
                    ImGui::Separator();
                    if (ImGui::MenuItem("Remove"))
                    {
                        removeIndex = i;
                    }
                    ImGui::EndPopup();
                }
                ImGui::PopID();
            }
            if (myDraft.splashScreens.empty())
            {
                ImGui::TextDisabled("No splash screens added.");
            }
            if (moveFrom >= 0 && moveTo >= 0)
            {
                std::swap(myDraft.splashScreens[static_cast<size_t>(moveFrom)], myDraft.splashScreens[static_cast<size_t>(moveTo)]);
                if (sEditingSplash == moveFrom) sEditingSplash = moveTo;
            }
            if (removeIndex >= 0)
            {
                myDraft.splashScreens.erase(myDraft.splashScreens.begin() + removeIndex);
                if (sEditingSplash == removeIndex) sEditingSplash = -1;
                else if (sEditingSplash > removeIndex) --sEditingSplash;
            }
        }
        ImGui::EndChild();

        if (sOpenSplashModal)
        {
            ImGui::OpenPopup("Splash Screen Settings");
            sOpenSplashModal = false;
        }
        if (ImGui::BeginPopupModal("Splash Screen Settings", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
        {
            if (sEditingSplash >= 0 && sEditingSplash < static_cast<int>(myDraft.splashScreens.size()))
            {
                auto& item = myDraft.splashScreens[static_cast<size_t>(sEditingSplash)];
                ImGui::TextUnformatted(item.assetPath.c_str());
                ImGui::Separator();
                if (item.IsVideo())
                {
                    ImGui::TextDisabled("MP4 Video Options");
                    ImGui::SliderFloat("Playback Speed", &item.playbackSpeed, 0.25f, 4.0f, "%.2fx", ImGuiSliderFlags_AlwaysClamp);
                    ImGui::ColorEdit3("Base Color", item.baseColor.data());
                }
                else
                {
                    ImGui::TextDisabled("PNG Image Options");
                    ImGui::DragFloat("Duration", &item.duration, 0.1f, 0.1f, 60.0f, "%.2f s", ImGuiSliderFlags_AlwaysClamp);
                    ImGui::DragFloat("Fade In", &item.fadeIn, 0.05f, 0.0f, 15.0f, "%.2f s", ImGuiSliderFlags_AlwaysClamp);
                    ImGui::DragFloat("Fade Out", &item.fadeOut, 0.05f, 0.0f, 15.0f, "%.2f s", ImGuiSliderFlags_AlwaysClamp);
                    ImGui::ColorEdit3("Base Color", item.baseColor.data());
                }
            }
            ImGui::Spacing();
            if (ImGui::Button("Done", ImVec2(100, 0)))
            {
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }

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
        ImGui::SeparatorText("Fog");
        if (ImGui::Checkbox("Enable Fog", &scene.fog.enabled)) document.RecordSettings(scene);
        ImGui::BeginDisabled(!scene.fog.enabled);
        const char* fogModes[] = { "Exponential", "Linear" };
        if (ImGui::Combo("Fog Mode", &scene.fog.mode, fogModes, IM_ARRAYSIZE(fogModes))) document.RecordSettings(scene);
        ImGui::ColorEdit3("Fog Color", &scene.fog.color.x);
        if (ImGui::IsItemDeactivatedAfterEdit()) document.RecordSettings(scene);
        if (scene.fog.mode == 0)
        {
            ImGui::DragFloat("Fog Density", &scene.fog.density, 0.001f, 0.0f, 1.0f, "%.4f", ImGuiSliderFlags_AlwaysClamp);
            if (ImGui::IsItemDeactivatedAfterEdit()) document.RecordSettings(scene);
            ImGui::DragFloat("Start Distance", &scene.fog.startDistance, 0.5f, 0.0f, 2000.0f, "%.1f", ImGuiSliderFlags_AlwaysClamp);
            if (ImGui::IsItemDeactivatedAfterEdit()) document.RecordSettings(scene);
        }
        else
        {
            ImGui::DragFloat("Start Distance", &scene.fog.startDistance, 0.5f, 0.0f, 5000.0f, "%.1f", ImGuiSliderFlags_AlwaysClamp);
            if (ImGui::IsItemDeactivatedAfterEdit()) document.RecordSettings(scene);
            ImGui::DragFloat("End Distance", &scene.fog.endDistance, 1.0f, 0.1f, 10000.0f, "%.1f", ImGuiSliderFlags_AlwaysClamp);
            if (ImGui::IsItemDeactivatedAfterEdit()) document.RecordSettings(scene);
            if (scene.fog.endDistance < scene.fog.startDistance + 0.1f) scene.fog.endDistance = scene.fog.startDistance + 0.1f;
        }
        ImGui::SliderFloat("Max Opacity", &scene.fog.maxOpacity, 0.0f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        if (ImGui::IsItemDeactivatedAfterEdit()) document.RecordSettings(scene);
        if (ImGui::Checkbox("Affect Skybox", &scene.fog.affectSkybox)) document.RecordSettings(scene);
        ImGui::EndDisabled();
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
