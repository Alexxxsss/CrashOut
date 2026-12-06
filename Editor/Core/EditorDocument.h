#pragma once

#include "EditorScenePath.h"
#include <CrashOut/Scene/SceneSerializer.h>
#include <string>
#include <deque>
#include <cstddef>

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

    // One history entry per completed edit (the existing autosave boundaries).
    void ResetHistory(const CrashOut::Scene& scene);
    bool CanUndo() const { return !undo.empty(); }
    bool Undo(std::unique_ptr<CrashOut::Scene>& scene, ResourceManager& resources);

private:
    void SaveFile(const CrashOut::Scene& scene);
    void RecordSnapshot(std::string snapshot);
    std::string currentSnapshot;
    std::deque<std::string> undo;
    std::size_t undoBytes = 0;
};
