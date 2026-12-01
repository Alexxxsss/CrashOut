#include "AssetBrowser.h"
#include "EditorScenePath.h"
#include "imgui.h"
#include <algorithm>
#include <vector>
#include <cwctype>
#include <utility>
#include <string>

namespace fs = std::filesystem;
namespace
{
    std::string Utf8(const fs::path& path)
    {
        const auto text = path.generic_u8string();
        return std::string(text.begin(), text.end());
    }

    std::wstring Extension(const fs::path& path)
    {
        auto ext = path.extension().wstring();
        std::transform(ext.begin(), ext.end(), ext.begin(),
            [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
        return ext;
    }
}

AssetBrowser::AssetBrowser() : AssetBrowser(EditorProjectRoot()) {}

AssetBrowser::AssetBrowser(fs::path root) : projectRoot(std::move(root)) {}

std::optional<AssetBrowser::Request> AssetBrowser::Draw(
    const fs::path& activePath, bool canEdit, bool inPrefab)
{
    DrawAssets();
    return DrawDocuments(activePath, canEdit, inPrefab);
}

void AssetBrowser::DrawAssets()
{
    const auto assets = projectRoot / "Assets";
    if (assetDirectory.empty()) assetDirectory = assets;
    ImGui::SetNextWindowSize(ImVec2(340, 280), ImGuiCond_FirstUseEver);
    if (ImGui::Begin("Assets"))
    {
        if (ImGui::Button("Root")) { assetDirectory = assets; selectedAsset.clear(); }
        ImGui::SameLine();
        ImGui::BeginDisabled(assetDirectory == assets);
        if (ImGui::Button("Up")) { assetDirectory = assetDirectory.parent_path(); selectedAsset.clear(); }
        ImGui::EndDisabled();
        ImGui::TextWrapped("%s", Utf8(assetDirectory.lexically_relative(projectRoot)).c_str());
        ImGui::TextDisabled("Double-click a folder to browse assets.");
        ImGui::Separator();

        if (ImGui::BeginChild("AssetFiles"))
        {
            try
            {
                std::vector<std::pair<fs::path, bool>> entries;
                for (const auto& entry : fs::directory_iterator(assetDirectory))
                {
                    if (entry.is_symlink()) continue;
                    if (entry.is_directory())
                    {
                        // The dedicated prefab directory belongs to Prefabs & Scenes.
                        if (entry.path() != assets / "Prefabs")
                            entries.emplace_back(entry.path(), true);
                    }
                    else if (entry.is_regular_file() && Extension(entry.path()) != L".prefab")
                        entries.emplace_back(entry.path(), false);
                }
                std::sort(entries.begin(), entries.end(), [](const auto& a, const auto& b)
                {
                    if (a.second != b.second) return a.second > b.second;
                    return a.first.filename() < b.first.filename();
                });
                if (entries.empty()) ImGui::TextDisabled("No assets in this folder.");
                for (const auto& [path, folder] : entries)
                {
                    const auto ext = Extension(path);
                    const char* type = folder ? "[Folder] " : ext == L".obj" ? "[Model] " : ext == L".dds" ? "[DDS] " :
                        (ext == L".png" || ext == L".jpg" || ext == L".jpeg" || ext == L".bmp")
                            ? "[Texture] " : "[File] ";
                    auto label = std::string(type) + Utf8(path.filename());
                    ImGui::PushID(Utf8(path).c_str());
                    if (ImGui::Selectable(label.c_str(), selectedAsset == path,
                        ImGuiSelectableFlags_AllowDoubleClick))
                    {
                        selectedAsset = path;
                        if (folder && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
                        {
                            assetDirectory = path;
                            selectedAsset.clear();
                        }
                    }
                    ImGui::PopID();
                    if (folder && assetDirectory == path) break;
                }
            }
            catch (const fs::filesystem_error& e)
            {
                ImGui::TextWrapped("Cannot read folder: %s", e.what());
            }
        }
        ImGui::EndChild();
    }
    ImGui::End();
}

std::optional<AssetBrowser::Request> AssetBrowser::DrawDocuments(
    const fs::path& activePath, bool canEdit, bool inPrefab)
{
    std::optional<Request> request;
    // Separate dockable window; saved ImGui layouts take precedence after first use.
    const auto* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x + viewport->WorkSize.x * 0.62f,
        viewport->WorkPos.y + viewport->WorkSize.y * 0.40f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(340, 300), ImGuiCond_FirstUseEver);
    if (ImGui::Begin("Prefabs & Scenes"))
    {
        ImGui::TextDisabled("Double-click to open for editing.");
        if (!canEdit) ImGui::TextDisabled("Stop Play / wait for builds to edit.");
        if (ImGui::BeginTabBar("DocumentCategories"))
        {
            if (ImGui::BeginTabItem("Prefabs"))
            {
                request = DrawDocumentList(true, activePath, canEdit, inPrefab);
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Scenes"))
            {
                auto sceneRequest = DrawDocumentList(false, activePath, canEdit, inPrefab);
                if (sceneRequest) request = std::move(sceneRequest);
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }
    }
    ImGui::End();
    return request;
}

std::optional<AssetBrowser::Request> AssetBrowser::DrawDocumentList(bool prefabs,
    const fs::path& activePath, bool canEdit, bool inPrefab)
{
    const auto root = projectRoot / (prefabs ? "Assets" : "Scenes");
    auto& selected = prefabs ? selectedPrefab : selectedScene;
    std::optional<Request> request;
    if (ImGui::BeginChild(prefabs ? "PrefabFiles" : "SceneFiles"))
    {
        try
        {
            // Include prefabs saved in other asset subfolders as well as Assets/Prefabs.
            // The default recursive iterator does not follow directory symlinks.
            std::vector<fs::path> entries;
            if (fs::exists(root))
            {
                for (const auto& entry : fs::recursive_directory_iterator(root))
                {
                    if (!entry.is_symlink() && entry.is_regular_file() &&
                        Extension(entry.path()) == (prefabs ? L".prefab" : L".json"))
                        entries.push_back(entry.path());
                }
            }
            std::sort(entries.begin(), entries.end());
            if (entries.empty()) ImGui::TextDisabled(prefabs ? "No prefabs found." : "No scenes found.");
            for (const auto& path : entries)
            {
                // Show nested locations so same-named documents remain distinguishable.
                auto relative = path.lexically_relative(root);
                if (prefabs && *relative.begin() == fs::path("Prefabs"))
                    relative = path.lexically_relative(root / "Prefabs");
                auto label = std::string(prefabs ? "[Prefab] " : "[Scene] ") + Utf8(relative);
                const bool open = path == activePath;
                if (open) label += " (open)";
                ImGui::PushID(Utf8(path).c_str());
                if (ImGui::Selectable(label.c_str(), selected == path || open,
                    ImGuiSelectableFlags_AllowDoubleClick))
                {
                    selected = path;
                    if (canEdit && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
                        request = Request{Action::Open, path};
                }
                if (ImGui::BeginPopupContextItem())
                {
                    if (ImGui::MenuItem("Open", nullptr, false, canEdit))
                        request = Request{Action::Open, path};
                    if (prefabs && ImGui::MenuItem("Add to Scene", nullptr, false, canEdit && !inPrefab))
                        request = Request{Action::Instantiate, path};
                    ImGui::EndPopup();
                }
                ImGui::PopID();
            }
        }
        catch (const fs::filesystem_error& e)
        {
            ImGui::TextWrapped("Cannot read documents: %s", e.what());
        }
    }
    ImGui::EndChild();
    return request;
}
