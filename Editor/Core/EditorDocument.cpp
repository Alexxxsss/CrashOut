#include "EditorDocument.h"
#include "CrashOut/Core/AssetPath.h"
#include <stdexcept>
#include <utility>
#include <algorithm>
#include <set>

namespace
{
    Entity PrimaryCamera(const CrashOut::Scene& scene)
    {
        Entity result=0;
        if(const auto* pool=scene.GetRegistry().GetPool<CameraComponent>())
            for(const auto& [id,camera]:pool->data)
                if(camera.primary && (!result || id<result)) result=id;
        return result;
    }
}

using namespace EditorHistory;

void EditorDocument::SaveFile(const CrashOut::Scene& scene)
{
    namespace fs = std::filesystem;
    if (IsPrefab())
    {
        const auto roots = scene.GetChildren(0);
        if (roots.size() != 1 || roots.front() != prefabRoot)
            throw std::runtime_error("A prefab must have exactly one root entity.");
        CrashOut::SceneSerializer::SavePrefab(scene, prefabRoot, path);

        // Keep the executable's asset copy current for scripts that use AssetPath.
        const auto relative = fs::relative(path, EditorProjectRoot());
        const auto runtimePath = CrashOut::AssetPath(relative);
        if (!fs::exists(runtimePath) || !fs::equivalent(path, runtimePath))
        {
            fs::create_directories(runtimePath.parent_path());
            fs::copy_file(path, runtimePath, fs::copy_options::overwrite_existing);
        }
    }
    else
    {
        CrashOut::SceneSerializer::Save(scene, path);
    }
}

void EditorDocument::ResetHistory(const CrashOut::Scene& scene)
{
    undo.clear(); redo.clear(); historyBytes=0;
    baseline.clear(); terrainBaseline.clear();
    currentRevision=savedRevision=0; nextRevision=1; saveFailed=false;
    settingsBaseline=SceneSettings::Capture(scene);
    primaryBaseline=PrimaryCamera(scene);
    // One authored native baseline, built on document load (not every edit).
    for(Entity entity:scene.GetEntities())
    {
        baseline.emplace(entity,EntityState::Capture(scene,entity));
        if(const auto* terrain=scene.GetRegistry().GetComponent<TerrainComponent>(entity))
            terrainBaseline.emplace(entity,static_cast<const CrashOut::TerrainData&>(*terrain));
    }
}

void EditorDocument::UpdateBaseline(const EditorCommand& command,bool forward)
{
    for(const auto& change:command.entities)
    {
        const auto& target=forward?change.after:change.before;
        if(!target) {baseline.erase(change.id); terrainBaseline.erase(change.id); continue;}
        baseline.insert_or_assign(change.id,*target);
        if(!target->hasTerrain) terrainBaseline.erase(change.id);
        else if(const auto& terrain=forward?change.terrainAfter:change.terrainBefore)
            terrainBaseline.insert_or_assign(change.id,*terrain);
    }
    for(const auto& change:command.terrain)
        change.patch.Apply(terrainBaseline.at(change.id),forward,false);
    if(command.settings) settingsBaseline=forward?command.settings->second:command.settings->first;
}

void EditorDocument::Push(EditorCommand command)
{
    if(command.Empty()) return;
    command.beforeRevision=currentRevision;
    command.afterRevision=nextRevision++;
    for(const auto& item:redo) historyBytes-=item.Bytes();
    redo.clear();
    const auto bytes=command.Bytes();
    UpdateBaseline(command,true);
    currentRevision=command.afterRevision;
    undo.push_back(std::move(command)); historyBytes+=bytes;
    // Bound the command history; a single large destructive operation remains
    // undoable even if it exceeds the budget. The baseline is not history.
    constexpr size_t budget=64ull*1024*1024;
    while(undo.size()>64 || (undo.size()>1 && historyBytes>budget))
    {
        historyBytes-=undo.front().Bytes();
        undo.pop_front();
    }
}

bool EditorDocument::RecordChanges(const CrashOut::Scene& scene,std::vector<Entity> ids,
    bool includeTerrain,bool includeSettings,TerrainEditScope scope,const std::unordered_set<int>* changedSamples)
{
    try
    {
        EditorCommand command;
        const auto& registry=scene.GetRegistry();
        const auto primary=PrimaryCamera(scene);
        // Choosing a new primary camera changes two components at once.
        if(primary!=primaryBaseline)
        {
            if(primary) ids.push_back(primary);
            if(primaryBaseline) ids.push_back(primaryBaseline);
        }
        std::sort(ids.begin(),ids.end());
        ids.erase(std::unique(ids.begin(),ids.end()),ids.end());
        for(Entity id:ids)
        {
            if(!id) continue;
            const auto prior=baseline.find(id);
            const bool exists=registry.HasEntity(id);
            if(prior==baseline.end() && !exists) continue;
            std::optional<EntityState> after;
            if(exists) after=EntityState::Capture(scene,id);
            const bool hadTerrain=prior!=baseline.end() && prior->second.hasTerrain;
            const bool hasTerrain=after && after->hasTerrain;
            if(prior==baseline.end() || !after || prior->second!=*after)
            {
                EntityChange change; change.id=id;
                if(prior!=baseline.end()) change.before=prior->second;
                change.after=std::move(after);
                if(hadTerrain && !hasTerrain)
                    change.terrainBefore=std::make_shared<const CrashOut::TerrainData>(terrainBaseline.at(id));
                if(hasTerrain && !hadTerrain)
                    change.terrainAfter=std::make_shared<const CrashOut::TerrainData>(
                        static_cast<const CrashOut::TerrainData&>(*registry.GetComponent<TerrainComponent>(id)));
                command.entities.push_back(std::move(change));
            }
            if(hadTerrain && hasTerrain)
            {
                const auto& previous=terrainBaseline.at(id);
                const auto& live=*registry.GetComponent<TerrainComponent>(id);
                const bool settingsChanged=static_cast<const CrashOut::TerrainSettings&>(previous)!=
                    static_cast<const CrashOut::TerrainSettings&>(live);
                if(includeTerrain || settingsChanged)
                {
                    auto patch=TerrainPatch::Between(previous,live,scope,changedSamples);
                    if(!patch.Empty()) command.terrain.push_back({id,std::move(patch)});
                }
            }
        }
        if(includeSettings)
        {
            auto after=SceneSettings::Capture(scene);
            if(after!=settingsBaseline) command.settings.emplace(settingsBaseline,std::move(after));
        }
        if(!command.Empty())
        {
            Push(std::move(command));
            status=IsDirty()?"Unsaved changes (Ctrl+S).":"All changes saved.";
        }
        primaryBaseline=primary;
        return true;
    }
    catch(const std::exception& e)
    {
        // Never allow an unrecorded edit to appear saved. Drop redo because its
        // branch may no longer correspond to the live scene.
        saveFailed=true;
        for(const auto& item:redo) historyBytes-=item.Bytes();
        redo.clear();
        status=std::string("Could not record edit: ")+e.what();
        return false;
    }
}

bool EditorDocument::RecordEntityEdit(const CrashOut::Scene& scene,Entity entity)
{ return RecordChanges(scene,{entity},false,false,TerrainEditScope::All); }

bool EditorDocument::RecordStructure(const CrashOut::Scene& scene)
{
    // Discover newly-created/deleted IDs without serializing unchanged entities
    // or touching any existing terrain's sample/foliage data.
    std::vector<Entity> ids;
    for(Entity id:scene.GetEntities()) if(!baseline.contains(id)) ids.push_back(id);
    for(const auto& [id,state]:baseline) if(!scene.GetRegistry().HasEntity(id)) ids.push_back(id);
    return RecordChanges(scene,std::move(ids),false,false,TerrainEditScope::All);
}

bool EditorDocument::PrepareDelete(const CrashOut::Scene& scene,Entity root)
{
    // Preserve in-progress authoring values on the actual subtree before it
    // disappears. Unrelated terrain entities are never inspected.
    return RecordChanges(scene,scene.GetSubtree(root),true,false,TerrainEditScope::All);
}

bool EditorDocument::RecordTerrainEdit(const CrashOut::Scene& scene,Entity entity,TerrainEditScope scope,
    const std::unordered_set<int>* changedSamples)
{ return RecordChanges(scene,{entity},true,false,scope,changedSamples); }

bool EditorDocument::CancelTerrainEdit(CrashOut::Scene& scene,Entity entity,TerrainEditScope scope,
    const std::unordered_set<int>* changedSamples)
{
    try
    {
        auto* terrain=scene.GetRegistry().GetComponent<TerrainComponent>(entity);
        auto it=terrainBaseline.find(entity);
        if(!terrain || it==terrainBaseline.end()) return false;
        auto patch=TerrainPatch::Between(it->second,*terrain,scope,changedSamples);
        if(!patch.Empty()) patch.Apply(*terrain,false);
        return true;
    }
    catch(const std::exception& e)
    {
        saveFailed=true; status=std::string("Could not cancel terrain edit: ")+e.what(); return false;
    }
}

bool EditorDocument::RecordSettings(const CrashOut::Scene& scene)
{ return RecordChanges(scene,{},false,true,TerrainEditScope::All); }

bool EditorDocument::RecordEdit(const CrashOut::Scene& scene)
{
    auto ids=scene.GetEntities();
    for(const auto& [id,state]:baseline) if(!scene.GetRegistry().HasEntity(id)) ids.push_back(id);
    return RecordChanges(scene,std::move(ids),true,true,TerrainEditScope::All);
}

bool EditorDocument::Save(const CrashOut::Scene& scene)
{
    try
    {
        // Reconcile any still-active inspector value before persisting.
        if(!RecordEdit(scene)) return false;
        SaveFile(scene);
        savedRevision=currentRevision; saveFailed=false;
        status="Saved: "+EditorPathText(path.filename());
        return true;
    }
    catch(const std::exception& e)
    {
        saveFailed=true; status=std::string("Save failed: ")+e.what(); return false;
    }
}

bool EditorDocument::Step(CrashOut::Scene& scene,bool forward)
{
    auto& from=forward?redo:undo;
    auto& to=forward?undo:redo;
    if(from.empty()) {status=forward?"Nothing to redo.":"Nothing to undo.";return false;}
    try
    {
        auto& command=from.back();
        command.Apply(scene,forward);
        UpdateBaseline(command,forward);
        currentRevision=forward?command.afterRevision:command.beforeRevision;
        primaryBaseline=PrimaryCamera(scene);
        to.push_back(std::move(command)); from.pop_back();
        status=forward?"Redid scene edit.":"Undid scene edit.";
        if(IsDirty()) status+=" (unsaved)";
        return true;
    }
    catch(const std::exception& e)
    {
        saveFailed=true;
        status=std::string(forward?"Redo failed: ":"Undo failed: ")+e.what();
        return false;
    }
}
bool EditorDocument::Undo(CrashOut::Scene& scene) { return Step(scene,false); }
bool EditorDocument::Redo(CrashOut::Scene& scene) { return Step(scene,true); }
