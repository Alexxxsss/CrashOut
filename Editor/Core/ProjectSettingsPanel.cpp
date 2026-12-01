#include "ProjectSettingsPanel.h"
#include "EditorScenePath.h"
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
        if (!mySettings.skyboxPath.empty())
            mySkybox.Load(renderer, EditorProjectRoot() / fs::u8path(mySettings.skyboxPath));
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
    ImGui::SetNextWindowSize(ImVec2(480, 430), ImGuiCond_FirstUseEver);
    if (ImGui::Begin("Project Settings", &myOpen))
    {
        ImGui::BeginDisabled(disabled);
        ImGui::SeparatorText("Environment");
        ImGui::TextWrapped("Skybox: %s", myDraft.skyboxPath.empty() ? "None" : myDraft.skyboxPath.c_str());
        if (ImGui::Button("Browse / Import Skybox..."))
        {
            try
            {
                if (auto path = BrowseSkybox(owner))
                {
                    // Validate the image before importing it into the project.
                    SkyboxRenderer validation;
                    validation.Load(renderer, *path);
                    myDraft.skyboxPath = ImportSkybox(*path);
                    myStatus = "Skybox selected. Save & Apply to use it.";
                }
            }
            catch (const std::exception& e) { myStatus = e.what(); }
        }
        ImGui::SameLine();
        if (ImGui::Button("Clear Skybox")) myDraft.skyboxPath.clear();
        ImGui::TextWrapped("DDS cubemap or 2:1 equirectangular PNG, JPG or BMP.");
        ImGui::Checkbox("Show skybox in Scene view", &myDraft.previewSkybox);
        ImGui::TextWrapped("Set a Camera component's Background to Skybox to use it in the game.");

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
                SkyboxRenderer candidate;
                if (!myDraft.skyboxPath.empty())
                    candidate.Load(renderer, EditorProjectRoot() / fs::u8path(myDraft.skyboxPath));
                myDraft.Save(SettingsFile());
                mySettings = myDraft;
                mySkybox = std::move(candidate);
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

void ProjectSettingsPanel::DrawBackground(Renderer& renderer, Camera& camera, bool editorView)
{
    if (editorView)
        camera.SetBackground(mySettings.previewSkybox ? CameraBackground::Skybox : CameraBackground::Color,
            {0.12f, 0.12f, 0.15f});
    mySkybox.Draw(renderer, camera);
}
