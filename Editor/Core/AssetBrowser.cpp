#include "AssetBrowser.h"
#include "EditorScenePath.h"
#include "imgui.h"
#include "AssetDragDrop.h"
#include "Renderer/MaterialAsset.h"
#include "Scripting/ScriptSource.h"
#include <fstream>
#include <stdexcept>
#include <algorithm>
#include <vector>
#include <cwctype>
#include <utility>
#include <string>
#include <windows.h>
#include <shellapi.h>
#include <cfloat>
#include <cstdio>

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
    // Windows paths are case-insensitive. Compare by whole components, not prefixes.
    bool ContainsPath(const fs::path& parent, const fs::path& child)
    {
        if (parent.empty() || child.empty()) return false;
        auto normalize=[](const fs::path& value) {
            auto text=fs::absolute(value).lexically_normal().generic_wstring();
            std::transform(text.begin(),text.end(),text.begin(),
                [](wchar_t c){return static_cast<wchar_t>(std::towlower(c));});
            return fs::path(text);
        };
        const auto a=normalize(parent), b=normalize(child);
        auto i=a.begin(), j=b.begin();
        for (;i!=a.end();++i,++j)
            if (j==b.end() || *i!=*j) return false;
        return true;
    }

    void ShowInExplorer(const fs::path& path, bool select)
    {
        const auto absolute=fs::absolute(path).make_preferred();
        if (!fs::exists(absolute)) throw std::runtime_error("This item no longer exists.");
        const auto args=L"/select,\""+absolute.wstring()+L"\"";
        HINSTANCE result=select
            ? ShellExecuteW(nullptr,L"open",L"explorer.exe",args.c_str(),nullptr,SW_SHOWNORMAL)
            : ShellExecuteW(nullptr,L"open",absolute.c_str(),nullptr,nullptr,SW_SHOWNORMAL);
        if (reinterpret_cast<INT_PTR>(result)<=32)
            throw std::runtime_error("Could not open File Explorer.");
    }

    void RecycleAsset(const fs::path& path)
    {
        // Shell file operations require an explicitly double-NUL-terminated path.
        auto from=fs::absolute(path).make_preferred().wstring();
        from.push_back(L'\0');
        from.push_back(L'\0');
        SHFILEOPSTRUCTW op{};
        op.wFunc=FO_DELETE;
        op.pFrom=from.c_str();
        // Prefer the Recycle Bin; preserve Windows' permanent-delete warning.
        op.fFlags=FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_WANTNUKEWARNING;
        const int result=SHFileOperationW(&op);
        if (result!=0 || op.fAnyOperationsAborted || fs::exists(path))
            throw std::runtime_error("Delete failed or was cancelled by Windows.");
    }

    fs::path AssetName(const char* name, const wchar_t* extension)
    {
        const std::string text(name);
        auto base=fs::u8path(text);
        if (base.empty() || base.has_root_path() || base.has_parent_path() ||
            base==L"." || base==L".." || text.back()=='.' || text.back()==' ' ||
            text.find_first_of("<>:\"/\\|?*")!=std::string::npos ||
            std::any_of(text.begin(),text.end(),[](unsigned char c){return c<32;}))
            throw std::runtime_error("Enter a valid Windows file name.");
        auto stem=base.wstring();
        stem=stem.substr(0,stem.find(L'.'));
        std::transform(stem.begin(),stem.end(),stem.begin(),
            [](wchar_t c){return static_cast<wchar_t>(std::towupper(c));});
        if (stem==L"CON" || stem==L"PRN" || stem==L"AUX" || stem==L"NUL" ||
            (stem.size()==4 && (stem.substr(0,3)==L"COM" || stem.substr(0,3)==L"LPT") &&
             stem[3]>=L'1' && stem[3]<=L'9'))
            throw std::runtime_error("That name is reserved by Windows.");
        if (*extension && Extension(base)!=extension) base+=extension;
        return base;
    }

}

AssetBrowser::AssetBrowser() : AssetBrowser(EditorProjectRoot()) {}

AssetBrowser::AssetBrowser(fs::path root) : projectRoot(std::move(root)) {}

std::optional<AssetBrowser::Request> AssetBrowser::Draw(
    const fs::path& activePath, bool canEdit, bool inPrefab, const fs::path& returnScenePath)
{
    myActivePath=activePath;
    myReturnScenePath=returnScenePath;
    auto asset=DrawAssets(canEdit);
    auto document=DrawDocuments(activePath,canEdit,inPrefab);
    return document ? document : asset;
}

std::optional<AssetBrowser::Request> AssetBrowser::DrawAssets(bool canEdit)
{
    std::optional<Request> request;
    const auto assets = projectRoot / "Assets";
    const auto scripts = ScriptSource::Directory(projectRoot);
    if (assetDirectory.empty()) assetDirectory = assets;
    ImGui::SetNextWindowSize(ImVec2(340, 280), ImGuiCond_FirstUseEver);
    if (ImGui::Begin("Assets"))
    {
        if (ImGui::Button("Root")) { assetDirectory = assets; selectedAsset.clear(); }
        ImGui::SameLine();
        ImGui::BeginDisabled(assetDirectory == assets);
        if (ImGui::Button("Up"))
        {
            assetDirectory = assetDirectory == scripts ? assets : assetDirectory.parent_path();
            selectedAsset.clear();
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Scripts")) { assetDirectory = scripts; selectedAsset.clear(); }
        const bool inScripts = ContainsPath(scripts, assetDirectory);
        ImGui::TextWrapped("%s", Utf8(assetDirectory.lexically_relative(inScripts ? projectRoot.parent_path() : projectRoot)).c_str());
        if (inScripts)
            ImGui::TextDisabled("This is your assets");
        else
            ImGui::TextDisabled("This is your assets");
        bool openDialog=false;
        if (!status.empty()) ImGui::TextWrapped("%s",status.c_str());
        ImGui::Separator();

        if (ImGui::BeginChild("AssetFiles"))
        {
            try
            {
                std::vector<std::pair<fs::path, bool>> entries;
                // Expose the real source tree as a virtual folder; no copies of
                // scripts are placed in Sandbox/Assets or exported with games.
                if (assetDirectory == assets) entries.emplace_back(scripts, true);
                if (fs::exists(assetDirectory))
                for (const auto& entry : fs::directory_iterator(assetDirectory))
                {
                    if (entry.is_symlink()) continue;
                    if (entry.is_directory())
                    {
                        // The dedicated prefab directory belongs to Prefabs & Scenes.
                        if (entry.path() != assets / "Prefabs")
                            entries.emplace_back(entry.path(), true);
                    }
                    else if (entry.is_regular_file() &&
                        (inScripts ? ScriptSource::IsSourceFile(entry.path()) : Extension(entry.path()) != L".prefab"))
                        entries.emplace_back(entry.path(), false);
                }
                std::sort(entries.begin(), entries.end(), [](const auto& a, const auto& b)
                {
                    if (a.second != b.second) return a.second > b.second;
                    return a.first.filename() < b.first.filename();
                });
                if (entries.empty()) ImGui::TextDisabled(inScripts ? "No script source files here." : "No assets in this folder.");
                for (const auto& [path, folder] : entries)
                {
                    const auto ext = Extension(path);
                    const bool source = !folder && ScriptSource::IsSourceFile(path);
                    const bool sourceTree = ContainsPath(scripts, path);
                    const char* type = folder ? "[Folder] " : source ? "[Script] " : ext == L".material" ? "[Material] " : ext == L".hlsl" ? "[Shader] " : (ext == L".obj" || ext == L".fbx") ? "[Model] " : ext == L".animgraph" ? "[Anim Graph] " : ext == L".dds" ? "[DDS] " :
                        (ext == L".png" || ext == L".jpg" || ext == L".jpeg" || ext == L".bmp")
                            ? "[Texture] " : "[File] ";
                    auto label = std::string(type) + (path == scripts ? "Scripts (GameScripts)" : Utf8(path.filename()));
                    ImGui::PushID(Utf8(path).c_str());
                    if (ImGui::Selectable(label.c_str(), selectedAsset == path,
                        ImGuiSelectableFlags_AllowDoubleClick))
                    {
                        selectedAsset = path;
                        request=Request{Action::Inspect,path};
                        if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
                        {
                            if (folder)
                            {
                                assetDirectory = path;
                                selectedAsset.clear();
                            }
                            else if (ext==L".animgraph")
                                request=Request{Action::OpenAnimationGraph,path};
                            else if (source)
                            {
                                try { ScriptSource::Open(path); status = "Opened: " + Utf8(path.filename()); }
                                catch (const std::exception& e) { status = e.what(); }
                            }
                        }
                    }
                    if (ImGui::IsItemClicked(ImGuiMouseButton_Right))
                    {
                        selectedAsset=path;
                        request=Request{Action::Inspect,path};
                    }
                    if (!folder && !sourceTree) DragAsset(path);
                    if (ImGui::BeginPopupContextItem("AssetItem"))
                    {
                        if (ext==L".animgraph" && ImGui::MenuItem("Open Animation Graph"))
                            request=Request{Action::OpenAnimationGraph,path};
                        if (source && ImGui::MenuItem("Open Script"))
                        {
                            try { ScriptSource::Open(path); status = "Opened: " + Utf8(path.filename()); }
                            catch (const std::exception& e) { status = e.what(); }
                        }
                        DrawExplorerItem(path,true);
                        // Keep project-asset creation/deletion scoped to Sandbox/Assets.
                        // Source files are edited in the external editor.
                        if (!sourceTree)
                        {
                            DrawCreateMenu(folder ? path : assetDirectory,canEdit,0,request,openDialog);
                            DrawDeleteItem(path,canEdit,openDialog);
                        }
                        ImGui::EndPopup();
                    }
                    ImGui::PopID();
                    if (folder && assetDirectory == path) break;
                }
            }
            catch (const fs::filesystem_error& e)
            {
                ImGui::TextWrapped("Cannot read folder: %s", e.what());
            }
            if (ImGui::BeginPopupContextWindow("AssetBackground",
                ImGuiPopupFlags_MouseButtonRight | ImGuiPopupFlags_NoOpenOverItems))
            {
                if (!inScripts) DrawCreateMenu(assetDirectory,canEdit,0,request,openDialog);
                DrawExplorerItem(assetDirectory,false);
                ImGui::EndPopup();
            }
            DrawDialogs(canEdit,openDialog,request);
        }
        ImGui::EndChild();
    }
    ImGui::End();
    return request;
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
        ImGui::TextDisabled("Prefabs and scenes.");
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
    bool openDialog=false;
    const auto createDirectory=prefabs ? root/"Prefabs" : root;
    const int category=prefabs ? 1 : 2;
    if (!status.empty()) ImGui::TextWrapped("%s",status.c_str());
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
                if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) selected=path;
                if (prefabs) DragAsset(path);
                if (ImGui::BeginPopupContextItem("DocumentItem"))
                {
                    if (ImGui::MenuItem("Open", nullptr, false, canEdit))
                        request = Request{Action::Open, path};
                    if (prefabs && ImGui::MenuItem("Add to Scene", nullptr, false, canEdit && !inPrefab))
                        request = Request{Action::Instantiate, path};
                    DrawExplorerItem(path,true);
                    DrawCreateMenu(createDirectory,canEdit,category,request,openDialog);
                    DrawDeleteItem(path,canEdit,openDialog);
                    ImGui::EndPopup();
                }
                ImGui::PopID();
            }
        }
        catch (const fs::filesystem_error& e)
        {
            ImGui::TextWrapped("Cannot read documents: %s", e.what());
        }
        if (ImGui::BeginPopupContextWindow("DocumentBackground",
            ImGuiPopupFlags_MouseButtonRight | ImGuiPopupFlags_NoOpenOverItems))
        {
            DrawCreateMenu(createDirectory,canEdit,category,request,openDialog);
            DrawExplorerItem(fs::exists(createDirectory) ? createDirectory : root,false);
            ImGui::EndPopup();
        }
        DrawDialogs(canEdit,openDialog,request);
    }
    ImGui::EndChild();
    return request;
}

void AssetBrowser::DrawExplorerItem(const fs::path& path, bool select)
{
    if (ImGui::MenuItem("Show in Explorer"))
    {
        try { ShowInExplorer(path,select); status.clear(); }
        catch (const std::exception& e) { status=e.what(); }
    }
}

void AssetBrowser::DrawCreateMenu(const fs::path& directory, bool canEdit, int category,
    std::optional<Request>& request, bool& openDialog)
{
    if (ImGui::BeginMenu("Create",canEdit))
    {
        auto item=[&](const char* label, CreateKind kind, const char* defaultName) {
            if (!ImGui::MenuItem(label)) return;
            pendingKind=kind;
            pendingPath=directory;
            std::snprintf(nameBuffer,sizeof(nameBuffer),"%s",defaultName);
            dialogError.clear();
            openDialog=true;
        };
        if (category==0)
        {
            item("Material",CreateKind::Material,"New Material");
            item("Animation Graph",CreateKind::AnimationGraph,"New Animation Graph");
            item("Folder",CreateKind::Folder,"New Folder");
            item("Pixel Shader",CreateKind::PixelShader,"New Pixel Shader");
            item("Vertex Shader",CreateKind::VertexShader,"New Vertex Shader");
        }
        else if (category==1) item("Prefab",CreateKind::Prefab,"New Prefab");
        else item("Scene",CreateKind::Scene,"New Scene");
        ImGui::Separator();
        if (ImGui::MenuItem("Entity in current document")) request=Request{Action::CreateEntity,{}};
        ImGui::EndMenu();
    }
}

bool AssetBrowser::CanDelete(const fs::path& path) const
{
    if (path.empty()) return false;
    // Do not delete the open document, the scene behind prefab mode, or the
    // editor's required startup scene. A folder containing one is protected too.
    if (ContainsPath(path,myActivePath) || ContainsPath(path,myReturnScenePath) ||
        ContainsPath(path,projectRoot/"Scenes"/"CrashScene.json")) return false;
    const auto assets=projectRoot/"Assets", scenes=projectRoot/"Scenes";
    const auto strictChild=[](const fs::path& root,const fs::path& item) {
        return ContainsPath(root,item) && !ContainsPath(item,root);
    };
    return strictChild(assets,path) || strictChild(scenes,path);
}

void AssetBrowser::DrawDeleteItem(const fs::path& path,bool canEdit,bool& openDialog)
{
    const bool allowed=CanDelete(path);
    if (ImGui::MenuItem("Delete...",nullptr,false,canEdit && allowed))
    {
        pendingKind=CreateKind::Delete;
        pendingPath=path;
        dialogError.clear();
        openDialog=true;
    }
    if (canEdit && !allowed && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("Cannot delete an open document, the startup scene, or a protected folder.");
}

void AssetBrowser::DrawDialogs(bool canEdit,bool openDialog,std::optional<Request>& request)
{
    // Open the modal after leaving the item/context-menu ID scope, not from inside it.
    if (openDialog)
        ImGui::OpenPopup(pendingKind==CreateKind::Delete ? "Delete Asset" : "Create Asset");
    if (ImGui::IsPopupOpen("Create Asset"))
        ImGui::SetNextWindowSizeConstraints(ImVec2(360,0),ImVec2(560,FLT_MAX));
    if (ImGui::BeginPopupModal("Create Asset",nullptr,ImGuiWindowFlags_AlwaysAutoResize))
    {
        ImGui::TextWrapped("In: %s",Utf8(pendingPath.lexically_relative(projectRoot)).c_str());
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        ImGui::BeginDisabled(!canEdit);
        const bool enter=ImGui::InputText("Name",nameBuffer,sizeof(nameBuffer),ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
        if ((ImGui::Button("Create") || enter) && canEdit)
        {
            try
            {
                const wchar_t* extension=pendingKind==CreateKind::Material ? L".material"
                    : pendingKind==CreateKind::AnimationGraph ? L".animgraph"
                    : pendingKind==CreateKind::PixelShader || pendingKind==CreateKind::VertexShader ? L".hlsl"
                    : pendingKind==CreateKind::Prefab ? L".prefab"
                    : pendingKind==CreateKind::Scene ? L".json" : L"";
                auto path=pendingPath/AssetName(nameBuffer,extension);
                if (fs::exists(path)) throw std::runtime_error("An item with that name already exists.");
                if (pendingKind==CreateKind::Prefab || pendingKind==CreateKind::Scene)
                {
                    request=Request{pendingKind==CreateKind::Prefab ? Action::CreatePrefab : Action::CreateScene,path};
                }
                else
                {
                    if (!fs::is_directory(pendingPath)) throw std::runtime_error("The destination folder no longer exists.");
                    if (pendingKind==CreateKind::Material) MaterialAsset{}.Save(path);
                    else if (pendingKind==CreateKind::Folder)
                    {
                        if (!fs::create_directory(path)) throw std::runtime_error("Cannot create folder.");
                    }
                    else
                    {
                        std::ofstream f(path);
                        if (pendingKind==CreateKind::AnimationGraph)
                            f << R"JSON({
    "version": 1,
    "initial": "Idle",
    "parameters": { "Speed": 0.0 },
    "states": [
        { "name": "Idle", "clip": 0, "loop": true }
    ],
    "transitions": []
}
)JSON";
                        else if (pendingKind==CreateKind::PixelShader)
                            f << R"HLSL(cbuffer MaterialBuffer : register(b3)
{
    float4 cBaseColor, cEmission, cSurface, cCameraPosition, cCustomParameters;
    uint cTextureFlags, cTransparent, cUnlit, cPadding;
};
Texture2D gTextureDiffuse : register(t0);
SamplerState gTextureSampler : register(s0);
struct PixelInput
{
    float4 position : SV_POSITION;
    float2 tex : TEXTURE;
    float3 worldPosition : TEXCOORD0;
    float3 worldNormal : TEXCOORD1;
};
float4 main(PixelInput input) : SV_TARGET
{
    float4 color = cBaseColor;
    if (cTextureFlags & 1u) color *= gTextureDiffuse.Sample(gTextureSampler,input.tex);
    return float4(color.rgb + cEmission.rgb, cTransparent ? color.a : 1);
}
)HLSL";
                        else
                            f << R"HLSL(cbuffer ObjectBuffer : register(b0)
{
    matrix cModelViewProjection, cWorld, cWorldInverseTranspose;
};
struct VertexInput { float3 position : POSITION; float2 tex : TEXTURE; float3 normal : NORMAL; };
struct PixelInput
{
    float4 position : SV_POSITION;
    float2 tex : TEXTURE;
    float3 worldPosition : TEXCOORD0;
    float3 worldNormal : TEXCOORD1;
};
PixelInput main(VertexInput input)
{
    PixelInput output;
    output.position = mul(float4(input.position,1),cModelViewProjection);
    output.tex = input.tex;
    output.worldPosition = mul(float4(input.position,1),cWorld).xyz;
    output.worldNormal = mul(float4(input.normal,0),cWorldInverseTranspose).xyz;
    return output;
}
)HLSL";
                        f.close();
                        if (!f) throw std::runtime_error("Cannot write asset.");
                    }
                    assetDirectory=pendingPath;
                    selectedAsset=path;
                    request=Request{Action::Inspect,path};
                    status="Created: "+Utf8(path.filename());
                }
                ImGui::CloseCurrentPopup();
            }
            catch (const std::exception& e) { dialogError=e.what(); }
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
        if (!dialogError.empty()) ImGui::TextWrapped("%s",dialogError.c_str());
        ImGui::EndPopup();
    }
    if (ImGui::IsPopupOpen("Delete Asset"))
        ImGui::SetNextWindowSizeConstraints(ImVec2(380,0),ImVec2(560,FLT_MAX));
    if (ImGui::BeginPopupModal("Delete Asset",nullptr,ImGuiWindowFlags_AlwaysAutoResize))
    {
        ImGui::TextWrapped("Delete %s?",Utf8(pendingPath.lexically_relative(projectRoot)).c_str());
        std::error_code ec;
        if (fs::is_directory(pendingPath,ec))
            ImGui::TextWrapped("This also deletes everything inside the folder.");
        ImGui::TextWrapped("Windows will use the Recycle Bin when possible. References will not be rewritten. Scenes using this asset may fail to load until it is restored or reassigned.");
        if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
        ImGui::SetItemDefaultFocus();
        ImGui::SameLine();
        ImGui::BeginDisabled(!canEdit || !CanDelete(pendingPath));
        if (ImGui::Button("Delete") && canEdit && CanDelete(pendingPath))
        {
            try
            {
                // Recheck just before touching the filesystem, including stale selections.
                if (!fs::exists(pendingPath) || fs::is_symlink(pendingPath))
                    throw std::runtime_error("This item no longer exists or is a link.");
                RecycleAsset(pendingPath);
                if (ContainsPath(pendingPath,selectedAsset)) selectedAsset.clear();
                if (ContainsPath(pendingPath,selectedPrefab)) selectedPrefab.clear();
                if (ContainsPath(pendingPath,selectedScene)) selectedScene.clear();
                if (ContainsPath(pendingPath,assetDirectory)) assetDirectory=projectRoot/"Assets";
                status="Deleted: "+Utf8(pendingPath.filename());
                ImGui::CloseCurrentPopup();
            }
            catch (const std::exception& e) { dialogError=e.what(); }
        }
        ImGui::EndDisabled();
        if (!dialogError.empty()) ImGui::TextWrapped("%s",dialogError.c_str());
        ImGui::EndPopup();
    }
}
