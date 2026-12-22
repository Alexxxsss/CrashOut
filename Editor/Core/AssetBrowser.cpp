#include "AssetBrowser.h"
#include "EditorScenePath.h"
#include "imgui.h"
#include "AssetDragDrop.h"
#include "Renderer/MaterialAsset.h"
#include "UI/UIAsset.h"
#include "Scripting/ScriptSource.h"
#include <fstream>
#include <External/nlohmann/json.hpp>
#include <array>
#include <system_error>
#include <stdexcept>
#include <algorithm>
#include <vector>
#include <cctype>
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
    struct FolderColorChoice { const char* name; ImU32 color; };
    constexpr std::array<FolderColorChoice,10> FolderPalette{{
        {"Gray (Default)", IM_COL32(138,138,138,255)},
        {"Orange", IM_COL32(244,129,69,255)},
        {"Red", IM_COL32(225,91,97,255)},
        {"Pink", IM_COL32(231,127,178,255)},
        {"Purple", IM_COL32(177,133,236,255)},
        {"Blue", IM_COL32(96,156,244,255)},
        {"Cyan", IM_COL32(73,199,221,255)},
        {"Green", IM_COL32(88,190,135,255)},
        {"Lime", IM_COL32(169,207,91,255)},
        {"Gray", IM_COL32(157,157,157,255)}
    }};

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

AssetBrowser::AssetBrowser(fs::path root) : projectRoot(std::move(root))
{
    LoadFolderColors();
}

std::string AssetBrowser::FolderColorKey(const fs::path& path) const
{
    // Relative keys survive moving the project and distinguish the virtual
    // Scripts tree from physical folders inside Assets.
    const auto scripts=ScriptSource::Directory(projectRoot);
    if(ContainsPath(scripts,path))
        return "scripts:"+Utf8(path.lexically_relative(scripts));
    return "assets:"+Utf8(path.lexically_relative(projectRoot/"Assets"));
}

void AssetBrowser::LoadFolderColors()
{
    try
    {
        const auto file=projectRoot/"EditorFolderColors.json";
        if(!fs::exists(file)) return;
        std::ifstream input(file);
        if(!input) throw std::runtime_error("Cannot open folder colors.");
        const auto data=nlohmann::json::parse(input);
        if(!data.is_object() || data.value("version",0)!=1 ||
            !data.contains("colors") || !data["colors"].is_object())
            throw std::runtime_error("Unsupported folder colors format.");
        for(const auto& [key,value]:data["colors"].items())
        {
            if(!value.is_number_integer()) continue;
            const auto index=value.get<int>();
            if(index>0 && index<static_cast<int>(FolderPalette.size()))
                folderColors[key]=index;
        }
    }
    catch(const std::exception& e)
    {
        folderColors.clear();
        status=std::string("Folder colors: ")+e.what();
    }
}

void AssetBrowser::SaveFolderColors() const
{
    // Editor metadata stays outside Assets, so it is never exported with a game.
    const auto path=projectRoot/"EditorFolderColors.json";
    auto temp=path; temp+=L".tmp";
    {
        std::ofstream output(temp,std::ios::trunc);
        if(!output) throw std::runtime_error("Cannot write folder colors.");
        output<<nlohmann::json{{"version",1},{"colors",folderColors}}.dump(2)<<'\n';
        output.close();
        if(!output) throw std::runtime_error("Cannot write folder colors.");
    }
    if(!MoveFileExW(temp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))
        throw std::system_error(GetLastError(),std::system_category(),"Cannot save folder colors");
}

int AssetBrowser::FolderColorIndex(const fs::path& path) const
{
    const auto it=folderColors.find(FolderColorKey(path));
    return it==folderColors.end()?0:it->second;
}

void AssetBrowser::DrawFolderColorMenu(const fs::path& path)
{
    if(!ImGui::BeginMenu("Color")) return;
    const auto current=FolderColorIndex(path);
    for(int i=0;i<static_cast<int>(FolderPalette.size());++i)
    {
        const auto& choice=FolderPalette[i];
        ImGui::PushID(i);
        // Keep the entire swatch-and-label row clickable, including keyboard navigation.
        const float h=ImGui::GetFrameHeight();
        const bool pressed=ImGui::Selectable("##FolderColor",current==i,
            ImGuiSelectableFlags_None,ImVec2(ImGui::GetFontSize()*11.f,h));
        const auto min=ImGui::GetItemRectMin(),max=ImGui::GetItemRectMax();
        const float inset=ImGui::GetStyle().FramePadding.x+2;
        const float swatch=h*.65f;
        const ImVec2 a(min.x+inset,(min.y+max.y-swatch)*.5f);
        auto* draw=ImGui::GetWindowDrawList();
        draw->AddRectFilled(a,ImVec2(a.x+swatch,a.y+swatch),choice.color,3.f);
        draw->AddText(ImVec2(a.x+swatch+8,(min.y+max.y-ImGui::GetTextLineHeight())*.5f),
            ImGui::GetColorU32(ImGuiCol_Text),choice.name);
        ImGui::LogText("%s\n",choice.name);
        if(pressed && i!=current)
        {
            const auto key=FolderColorKey(path);
            if(i==0) folderColors.erase(key);
            else folderColors[key]=i;
            try { SaveFolderColors(); status.clear(); }
            catch(const std::exception& e)
            {
                // Keep the in-session choice and make failure to persist visible.
                status=std::string("Folder color not saved: ")+e.what();
            }
        }
        ImGui::PopID();
    }
    ImGui::EndMenu();
}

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
    thumbnails.BeginFrame();
    if (assetDirectory.empty()) assetDirectory = assets;
    // Recover if the current folder was removed outside the editor.
    std::error_code dirError;
    if (assetDirectory != assets && assetDirectory != scripts &&
        !fs::is_directory(assetDirectory,dirError))
    {
        assetDirectory=assets;
        selectedAsset.clear();
        resetAssetScroll=true;
    }
    ImGui::SetNextWindowSize(ImVec2(480, 300), ImGuiCond_FirstUseEver);
    if (ImGui::Begin("Assets"))
    {
        // Keep the virtual source tree under Assets/Scripts in the UI even
        // though it lives in GameScripts/Scripts on disk.
        const bool sourceLocation=ContainsPath(scripts,assetDirectory);
        std::vector<std::pair<fs::path,std::string>> crumbs{{assets,"Assets"}};
        if(sourceLocation) crumbs.emplace_back(scripts,"Scripts");
        const auto base=sourceLocation?scripts:assets;
        auto cumulative=base;
        for(const auto& part:assetDirectory.lexically_relative(base))
        {
            if(part==L"." || part.empty()) continue;
            cumulative/=part;
            crumbs.emplace_back(cumulative,Utf8(part));
        }
        ImGui::PushStyleColor(ImGuiCol_Button,ImVec4(0,0,0,0));
        for(size_t i=0;i<crumbs.size();++i)
        {
            if(i)
            {
                const float extent=ImGui::CalcTextSize(crumbs[i].second.c_str()).x+
                    ImGui::CalcTextSize(">").x+ImGui::GetStyle().FramePadding.x*2+
                    ImGui::GetStyle().ItemSpacing.x*2;
                ImGui::SameLine();
                if(ImGui::GetContentRegionAvail().x<extent) ImGui::NewLine();
                ImGui::TextDisabled(">");
                ImGui::SameLine();
            }
            ImGui::PushID(static_cast<int>(i));
            if(i+1==crumbs.size())
                ImGui::PushStyleColor(ImGuiCol_Text,ImGui::GetStyleColorVec4(ImGuiCol_Text));
            else ImGui::PushStyleColor(ImGuiCol_Text,ImVec4(.70f,.70f,.70f,1));
            if(ImGui::SmallButton(crumbs[i].second.c_str()) && assetDirectory!=crumbs[i].first)
            {
                assetDirectory=crumbs[i].first;
                selectedAsset.clear();
                resetAssetScroll=true;
            }
            ImGui::PopStyleColor();
            ImGui::PopID();
        }
        ImGui::PopStyleColor();
        const bool inScripts=ContainsPath(scripts,assetDirectory);
        const bool hasSearch = myAssetSearch[0] != '\0';
        const float clearBtnWidth = hasSearch ? (ImGui::CalcTextSize("X").x + ImGui::GetStyle().FramePadding.x * 2.0f + 4.0f) : 0.0f;
        ImGui::SetNextItemWidth((std::max)(80.0f, ImGui::GetContentRegionAvail().x - clearBtnWidth));
        if (ImGui::InputTextWithHint("##AssetSearch", "Search assets...", myAssetSearch, sizeof(myAssetSearch)))
        {
            resetAssetScroll = true;
        }
        if (hasSearch)
        {
            ImGui::SameLine(0.0f, 4.0f);
            if (ImGui::Button("X##ClearAssetSearch"))
            {
                myAssetSearch[0] = '\0';
                resetAssetScroll = true;
            }
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip))
            {
                ImGui::SetTooltip("Clear search");
            }
        }
        bool openDialog=false;
        if (!status.empty()) ImGui::TextWrapped("%s",status.c_str());
        ImGui::Separator();

        if (resetAssetScroll)
        {
            ImGui::SetNextWindowScroll(ImVec2(0,0));
            resetAssetScroll=false;
        }
        if (ImGui::BeginChild("AssetFiles"))
        {
            try
            {
                std::vector<std::pair<fs::path, bool>> entries;
                if (myAssetSearch[0] != '\0')
                {
                    std::string needle(myAssetSearch);
                    std::transform(needle.begin(), needle.end(), needle.begin(),
                        [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                    auto matches = [&](const std::string& aText)
                    {
                        std::string lower = aText;
                        std::transform(lower.begin(), lower.end(), lower.begin(),
                            [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                        return lower.find(needle) != std::string::npos;
                    };
                    auto scanRoot = [&](const fs::path& aRoot, bool aScriptsTree)
                    {
                        std::error_code ec;
                        if (!fs::exists(aRoot, ec))
                        {
                            return;
                        }
                        for (const auto& entry : fs::recursive_directory_iterator(
                            aRoot, fs::directory_options::skip_permission_denied, ec))
                        {
                            if (ec) { ec.clear(); continue; }
                            if (entry.is_symlink(ec)) continue;
                            const auto& p = entry.path();
                            if (!aScriptsTree && ContainsPath(assets / "Prefabs", p)) continue;
                            const bool isDir = entry.is_directory(ec);
                            if (isDir)
                            {
                                if (matches(Utf8(p.filename())))
                                {
                                    entries.emplace_back(p, true);
                                }
                            }
                            else if (entry.is_regular_file(ec) &&
                                (aScriptsTree ? ScriptSource::IsSourceFile(p) : Extension(p) != L".prefab"))
                            {
                                if (matches(Utf8(p.filename())))
                                {
                                    entries.emplace_back(p, false);
                                }
                            }
                        }
                    };
                    scanRoot(assetDirectory, inScripts);
                    if (assetDirectory == assets)
                    {
                        if (matches("Scripts"))
                        {
                            entries.emplace_back(scripts, true);
                        }
                        scanRoot(scripts, true);
                    }
                }
                else
                {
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
                }
                std::sort(entries.begin(), entries.end(), [](const auto& a, const auto& b)
                {
                    if (a.second != b.second) return a.second > b.second;
                    return a.first.filename() < b.first.filename();
                });
                if (entries.empty())
                {
                    ImGui::TextDisabled(myAssetSearch[0] != '\0'
                        ? "No matching assets found."
                        : (inScripts ? "No script source files here." : "No assets in this folder."));
                }
                // Responsive square thumbnail grid. The invisible/selectable
                // item covers both the artwork and label, so drag/drop and
                // context menus work from anywhere within a tile.
                const float spacing=ImGui::GetStyle().ItemSpacing.x;
                const float tile=ImGui::GetFontSize()*6.0f;
                const float height=tile+ImGui::GetTextLineHeight()*2+8;
                const float available=ImGui::GetContentRegionAvail().x;
                const int columns=(std::max)(1,static_cast<int>((available+spacing)/(tile+spacing)));
                const float width=(std::max)(1.f,(std::min)(tile,available));
                int column=0;
                fs::path navigate;
                for (const auto& [path, folder] : entries)
                {
                    if(column++%columns!=0) ImGui::SameLine();
                    const auto ext = Extension(path);
                    const bool source = !folder && ScriptSource::IsSourceFile(path);
                    const bool sourceTree = ContainsPath(scripts, path);
                    auto visual=GetAssetVisual(path,folder);
                    const auto label=path==scripts?std::string("Scripts"):Utf8(path.filename());
                    ImGui::PushID(Utf8(path).c_str());
                    const bool pressed=ImGui::Selectable("##AssetTile",selectedAsset==path,
                        ImGuiSelectableFlags_AllowDoubleClick,ImVec2((std::max)(1.f,width),height));
                    const bool hovered=ImGui::IsItemHovered();
                    const auto min=ImGui::GetItemRectMin();
                    const auto max=ImGui::GetItemRectMax();
                    if(ImGui::IsItemVisible())
                    {
                        auto* draw=ImGui::GetWindowDrawList();
                        const float iconSize=(std::max)(1.f,(std::min)(width-12,tile-12));
                        const float iconX=(min.x+max.x-iconSize)*.5f;
                        const ImVec2 iconMin(iconX,min.y+6),iconMax(iconX+iconSize,min.y+6+iconSize);
                        if(visual!=AssetVisual::Folder)
                            draw->AddRectFilled(ImVec2(iconMin.x-3,iconMin.y-3),
                                ImVec2(iconMax.x+3,iconMax.y+3),IM_COL32(32,32,32,190),5);
                        if(folder)
                            DrawAssetIcon(draw,iconMin,iconMax,visual,FolderPalette[FolderColorIndex(path)].color);
                        else if(!thumbnails.Draw(draw,path,projectRoot,visual,iconMin,iconMax))
                            DrawAssetIcon(draw,iconMin,iconMax,visual);
                        const float textWidth=(std::max)(1.f,width-6);
                        const float textX=(min.x+max.x-textWidth)*.5f;
                        const float textY=min.y+tile+2;
                        const ImVec4 clip(textX,textY,textX+textWidth,max.y-3);
                        const char* begin=label.c_str();
                        const char* end=begin+label.size();
                        auto* font=ImGui::GetFont();
                        const float fontSize=ImGui::GetFontSize();
                        for(int line=0;line<2 && begin<end;++line)
                        {
                            const char* remaining=begin;
                            font->CalcTextSizeA(fontSize,textWidth,0,begin,end,&remaining);
                            if(remaining==begin) break;
                            std::string text(begin,remaining);
                            if(line==1 && remaining<end)
                            {
                                const char* shortened=begin;
                                const float ellipsis=ImGui::CalcTextSize("...").x;
                                font->CalcTextSizeA(fontSize,(std::max)(1.f,textWidth-ellipsis),0,begin,end,&shortened);
                                text.assign(begin,shortened);
                                text+="...";
                            }
                            const float tw=ImGui::CalcTextSize(text.c_str()).x;
                            draw->AddText(font,fontSize,ImVec2(textX+(std::max)(0.f,(textWidth-tw)*.5f),
                                textY+line*ImGui::GetTextLineHeight()),ImGui::GetColorU32(ImGuiCol_Text),
                                text.c_str(),nullptr,0,&clip);
                            begin=remaining;
                        }
                        // Custom draw-list text is not logged automatically by ImGui.
                        ImGui::LogText("[%s] %s\n",AssetVisualName(visual),label.c_str());
                    }
                    if (pressed)
                    {
                        selectedAsset = path;
                        request=Request{Action::Inspect,path};
                        if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
                        {
                            if (folder)
                            {
                                navigate=path;
                                selectedAsset.clear();
                            }
                            else if (ext==L".ui")
                                request=Request{Action::OpenUI,path};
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
                        if(folder) DrawFolderColorMenu(path);
                        if (ext==L".ui" && ImGui::MenuItem("Open UI Editor"))
                            request=Request{Action::OpenUI,path};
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
                    if(hovered && !ImGui::IsMouseDragging(ImGuiMouseButton_Left) && !ImGui::IsPopupOpen("AssetItem"))
                    {
                        ImGui::BeginTooltip();
                        ImGui::TextUnformatted(label.c_str());
                        ImGui::TextDisabled("%s",AssetVisualName(visual));
                        ImGui::EndTooltip();
                    }
                    ImGui::PopID();
                }
                if (!navigate.empty())
                {
                    assetDirectory=navigate;
                    myAssetSearch[0]='\0';
                    resetAssetScroll=true;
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
            item("UI Asset",CreateKind::UI,"New UI");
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
                    : pendingKind==CreateKind::UI ? L".ui"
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
                    else if (pendingKind==CreateKind::UI) CrashOut::UIAsset{}.Save(path);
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
    float4 cUVTileSize;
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
    if (cTextureFlags & 1u) color *= gTextureDiffuse.Sample(gTextureSampler,input.tex / max(cUVTileSize.xy,float2(.001,.001)));
    if (cSurface.w > 0.0f) clip(color.a - cSurface.w);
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
