#pragma once
#include <filesystem>
#include <optional>
#include <string>
#include <map>
#include "AssetThumbnails.h"

class AssetBrowser
{
public:
    AssetBrowser();
    explicit AssetBrowser(std::filesystem::path projectRoot);
    enum class Action { Open, Instantiate, CreateEntity, CreateScene, CreatePrefab, Inspect, OpenAnimationGraph, OpenUI };
    struct Request { Action action; std::filesystem::path path; };
    const std::filesystem::path& SelectedAsset() const { return selectedAsset; }
    void ClearSelection() { selectedAsset.clear(); }
    void SetPreviewDevice(ID3D11Device* device) { thumbnails.SetDevice(device); }
    std::optional<Request> Draw(const std::filesystem::path& activePath,
        bool canEdit, bool inPrefab, const std::filesystem::path& returnScenePath = {});

private:
    std::optional<Request> DrawAssets(bool canEdit);
    std::string status;
    enum class CreateKind { UI, AnimationGraph, Material, Folder, PixelShader, VertexShader, Prefab, Scene, Delete };
    CreateKind pendingKind=CreateKind::Material;
    std::filesystem::path pendingPath, myActivePath, myReturnScenePath;
    std::string dialogError;
    char nameBuffer[128]{};
    char myAssetSearch[256]{};
    void DrawCreateMenu(const std::filesystem::path& directory, bool canEdit, int category,
        std::optional<Request>& request, bool& openDialog);
    std::string FolderColorKey(const std::filesystem::path& path) const;
    void LoadFolderColors();
    void SaveFolderColors() const;
    int FolderColorIndex(const std::filesystem::path& path) const;
    void DrawFolderColorMenu(const std::filesystem::path& path);
    void DrawExplorerItem(const std::filesystem::path& path,bool select);
    bool CanDelete(const std::filesystem::path& path) const;
    void DrawDeleteItem(const std::filesystem::path& path,bool canEdit,bool& openDialog);
    void DrawDialogs(bool canEdit,bool openDialog,std::optional<Request>& request);
    std::optional<Request> DrawDocuments(const std::filesystem::path& activePath,
        bool canEdit, bool inPrefab);
    std::optional<Request> DrawDocumentList(bool prefabs,
        const std::filesystem::path& activePath, bool canEdit, bool inPrefab);

    std::map<std::string,int> folderColors;
    AssetThumbnails thumbnails;
    bool resetAssetScroll = false;
    std::filesystem::path projectRoot;
    std::filesystem::path assetDirectory;
    std::filesystem::path selectedAsset;
    std::filesystem::path selectedPrefab;
    std::filesystem::path selectedScene;
};
