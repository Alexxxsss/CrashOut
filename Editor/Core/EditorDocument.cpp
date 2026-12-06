#include "EditorDocument.h"
#include <CrashOut/Core/AssetPath.h>
#include <stdexcept>
#include <utility>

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
    undo.clear();
    undoBytes = 0;
    currentSnapshot.clear();
    try { currentSnapshot = CrashOut::SceneSerializer::Snapshot(scene); }
    catch (const std::exception& e) { status = std::string("Undo unavailable: ") + e.what(); }
}

void EditorDocument::RecordSnapshot(std::string snapshot)
{
    if (snapshot == currentSnapshot) return;
    if (!currentSnapshot.empty())
    {
        undo.push_back(std::move(currentSnapshot));
        undoBytes += undo.back().size();
    }
    currentSnapshot = std::move(snapshot);
    // Bound history for large levels; always retain the latest previous edit.
    constexpr std::size_t maxBytes = 64ull * 1024 * 1024;
    while (undo.size() > 64 || (undo.size() > 1 && undoBytes > maxBytes))
    {
        undoBytes -= undo.front().size();
        undo.pop_front();
    }
}

bool EditorDocument::Save(const CrashOut::Scene& scene)
{
    try
    {
        // Even a failed disk write should not lose an otherwise valid edit's undo state.
        RecordSnapshot(CrashOut::SceneSerializer::Snapshot(scene));
        SaveFile(scene);
        status = "Saved: " + EditorPathText(path.filename());
        return true;
    }
    catch (const std::exception& e)
    {
        status = std::string("Save failed: ") + e.what();
        return false;
    }
}

bool EditorDocument::Undo(std::unique_ptr<CrashOut::Scene>& scene, ResourceManager& resources)
{
    if (currentSnapshot.empty()) return false;
    try
    {
        bool unsavedEdit = false;
        try { unsavedEdit = CrashOut::SceneSerializer::Snapshot(*scene) != currentSnapshot; }
        catch (const std::exception&) { unsavedEdit = true; }

        if (!unsavedEdit && undo.empty()) { status = "Nothing to undo."; return false; }
        const auto& target = unsavedEdit ? currentSnapshot : undo.back();
        // Decode and validate before touching the active scene, preserving it on failure.
        auto restored = CrashOut::SceneSerializer::RestoreSnapshot(target, resources);
        // Decoding can normalize a quaternion, so store the canonical restored state.
        auto restoredSnapshot = CrashOut::SceneSerializer::Snapshot(*restored);
        SaveFile(*restored);
        scene = std::move(restored);
        if (!unsavedEdit)
        {
            undoBytes -= undo.back().size();
            undo.pop_back();
        }
        currentSnapshot = std::move(restoredSnapshot);
        status = "Undid scene edit.";
        return true;
    }
    catch (const std::exception& e)
    {
        status = std::string("Undo failed: ") + e.what();
        return false;
    }
}
