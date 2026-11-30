#include "EditorDocument.h"
#include <CrashOut/Core/AssetPath.h>
#include <stdexcept>

bool EditorDocument::Save(const CrashOut::Scene& scene)
{
    namespace fs = std::filesystem;
    try
    {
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
        status = "Saved: " + EditorPathText(path.filename());
        return true;
    }
    catch (const std::exception& e)
    {
        status = std::string("Save failed: ") + e.what();
        return false;
    }
}
