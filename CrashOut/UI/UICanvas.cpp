#include "UICanvas.h"
#include "Resources/ResourceManager.h"
#include <stdexcept>

void CrashOut::ReloadUICanvas(UICanvasComponent& canvas, ResourceManager& resources)
{
    canvas.loadedPath=canvas.assetPath;
    canvas.layout=UIAsset{};
    canvas.loadError.clear();
    if(canvas.assetPath.empty()) return;
    try
    {
        if(!IsUIAssetPath(canvas.assetPath)) throw std::runtime_error("Expected a project-relative Assets/*.ui path");
        canvas.layout=UIAsset::Load(resources.ResolveAssetPath(std::filesystem::u8path(canvas.assetPath)));
    }
    catch(const std::exception& e) { canvas.loadError=e.what(); }
}
