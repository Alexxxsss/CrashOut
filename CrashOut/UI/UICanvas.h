#pragma once
#include "UIAsset.h"
class ResourceManager;
namespace CrashOut
{
    // Missing or malformed assets are reported on the component; they do not
    // prevent the owner scene from opening.
    void ReloadUICanvas(UICanvasComponent& canvas, ResourceManager& resources);
}
