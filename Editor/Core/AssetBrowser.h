#pragma once
#include <filesystem>
#include <optional>

class AssetBrowser
{
public:
    AssetBrowser();
    explicit AssetBrowser(std::filesystem::path projectRoot);
    enum class Action { Open, Instantiate };
    struct Request { Action action; std::filesystem::path path; };
    std::optional<Request> Draw(const std::filesystem::path& activePath,
        bool canEdit, bool inPrefab);

private:
    void DrawAssets();
    std::optional<Request> DrawDocuments(const std::filesystem::path& activePath,
        bool canEdit, bool inPrefab);
    std::optional<Request> DrawDocumentList(bool prefabs,
        const std::filesystem::path& activePath, bool canEdit, bool inPrefab);

    std::filesystem::path projectRoot;
    std::filesystem::path assetDirectory;
    std::filesystem::path selectedAsset;
    std::filesystem::path selectedPrefab;
    std::filesystem::path selectedScene;
};
