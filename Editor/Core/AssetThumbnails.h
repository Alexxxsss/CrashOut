#pragma once
#include <filesystem>
#include <memory>
#include <string>
#include "imgui.h"

struct ID3D11Device;

enum class AssetVisual
{
    Folder, Script, Animation, Audio, Texture, Material, Model, Skybox, UI, Font,
    Shader, Scene, Prefab, Archive, File
};

AssetVisual GetAssetVisual(const std::filesystem::path& path, bool folder);
const char* AssetVisualName(AssetVisual visual);
void DrawAssetIcon(ImDrawList* draw, ImVec2 min, ImVec2 max, AssetVisual visual,
    ImU32 folderColor = IM_COL32(245,179,90,255));

// Per-browser cache. CPU decoding and mesh thumbnails run on a worker; D3D
// resources are created and released only by the UI thread.
class AssetThumbnails
{
public:
    AssetThumbnails();
    ~AssetThumbnails();
    void SetDevice(ID3D11Device* device);
    void BeginFrame();
    // Draws a cached preview if ready; otherwise the caller draws a type icon.
    bool Draw(ImDrawList* draw, const std::filesystem::path& path,
        const std::filesystem::path& projectRoot, AssetVisual& visual,
        ImVec2 min, ImVec2 max);

private:
    struct State;
    std::unique_ptr<State> state;
};
