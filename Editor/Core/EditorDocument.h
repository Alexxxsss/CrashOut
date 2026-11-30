#pragma once

#include "EditorScenePath.h"
#include <CrashOut/Scene/SceneSerializer.h>
#include <string>

// All editor save paths (including inspector and hierarchy autosaves) use this
// document. Prefab editing never serializes a prefab as an ordinary scene.
class EditorDocument
{
public:
    std::filesystem::path path = EditorScenePath();
    Entity prefabRoot = 0;
    std::string status;

    bool IsPrefab() const { return prefabRoot != 0; }
    bool Save(const CrashOut::Scene& scene);
};
