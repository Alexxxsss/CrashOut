#pragma once
#include <filesystem>
#include <memory>
#include "Scene.h"

class ResourceManager;

namespace CrashOut
{
    class SceneSerializer
    {
    public:
        static void Save(const Scene& scene, const std::filesystem::path& path);
        // Atomic write for pre-serialized snapshots (safe to call from a worker thread).
        static void WriteSnapshotFile(const std::string& data, const std::filesystem::path& path);
        static std::unique_ptr<Scene> Load(const std::filesystem::path& path,
            ResourceManager& resources);
        // Full scene snapshots preserve entity IDs, hierarchy, and scene settings.
        static std::string Snapshot(const Scene& scene);
        static std::unique_ptr<Scene> RestoreSnapshot(const std::string& snapshot,
            ResourceManager& resources);

        static std::unique_ptr<Scene> Clone(const Scene& scene,
            ResourceManager& resources);


        // Load an isolated, editable prefab and return its preserved root ID.
        static std::unique_ptr<Scene> LoadPrefab(const std::filesystem::path& path,
            ResourceManager& resources, Entity& root);

        static void SavePrefab(const Scene& scene, Entity root, const std::filesystem::path& path);

        // In-memory prefab-format subtree snapshot for editor copy/paste.
        static std::string CopySubtree(const Scene& scene, Entity root);
        static Entity PasteSubtree(Scene& scene, const std::string& snapshot,
            ResourceManager& resources, Entity parent = 0);

        static Entity InstantiatePrefab(Scene& scene, const std::filesystem::path& path, ResourceManager& resources, Entity parent = 0);
    };
}
