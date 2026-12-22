#pragma once

#include "EditorScenePath.h"
#include "EditorCommands.h"
#include "CrashOut/Scene/SceneSerializer.h"
#include <string>
#include <deque>
#include <map>
#include <cstddef>

// In-memory, reversible edit commands. Only Ctrl+S or a document switch
// persists the scene; saved revision identity is independent of undo/redo.
class EditorDocument
{
public:
    std::filesystem::path path = EditorScenePath();
    Entity prefabRoot = 0;
    std::string status;

    bool IsPrefab() const { return prefabRoot != 0; }
    bool IsDirty() const { return currentRevision != savedRevision || saveFailed; }
    bool Save(const CrashOut::Scene& scene);

    // Explicit editor transaction boundaries. The full reconcile is reserved
    // for save/close/build, not ordinary edits.
    bool RecordEntityEdit(const CrashOut::Scene& scene, Entity entity);
    bool RecordStructure(const CrashOut::Scene& scene);
    bool PrepareDelete(const CrashOut::Scene& scene, Entity root);
    bool RecordTerrainEdit(const CrashOut::Scene& scene, Entity entity,
        EditorHistory::TerrainEditScope scope=EditorHistory::TerrainEditScope::All,
        const std::unordered_set<int>* changedSamples=nullptr);
    bool CancelTerrainEdit(CrashOut::Scene& scene, Entity entity,
        EditorHistory::TerrainEditScope scope, const std::unordered_set<int>* changedSamples);
    bool RecordSettings(const CrashOut::Scene& scene);
    bool RecordEdit(const CrashOut::Scene& scene);
    uint64_t CurrentRevision() const { return currentRevision; }
    void MarkSaved(uint64_t aRevision, const std::string& aFileName)
    {
        savedRevision = aRevision;
        saveFailed = false;
        status = "Saved: " + aFileName;
    }
    void MarkSaveFailed(const std::string& aError)
    {
        saveFailed = true;
        status = "Save failed: " + aError;
    }

    void ResetHistory(const CrashOut::Scene& scene);
    bool CanUndo() const { return !undo.empty(); }
    bool CanRedo() const { return !redo.empty(); }
    bool Undo(CrashOut::Scene& scene);
    bool Redo(CrashOut::Scene& scene);

private:
    void SaveFile(const CrashOut::Scene& scene);
    bool RecordChanges(const CrashOut::Scene& scene, std::vector<Entity> ids,
        bool includeTerrain, bool includeSettings, EditorHistory::TerrainEditScope scope,
        const std::unordered_set<int>* changedSamples=nullptr);
    void UpdateBaseline(const EditorHistory::EditorCommand& command,bool forward);
    void Push(EditorHistory::EditorCommand command);
    bool Step(CrashOut::Scene& scene,bool forward);

    std::map<Entity,EditorHistory::EntityState> baseline;
    std::map<Entity,CrashOut::TerrainData> terrainBaseline;
    EditorHistory::SceneSettings settingsBaseline;
    Entity primaryBaseline=0;
    uint64_t currentRevision=0, savedRevision=0, nextRevision=1;
    bool saveFailed=false;
    std::deque<EditorHistory::EditorCommand> undo, redo;
    size_t historyBytes=0;
};
