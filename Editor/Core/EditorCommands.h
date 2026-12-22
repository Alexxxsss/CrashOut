#pragma once
#include "CrashOut/Scene/Scene.h"
#include "CrashOut/Scripting/ScriptComponent.h"
#include <memory>
#include <optional>
#include <tuple>
#include <vector>

// Editor commands contain authored state only. Runtime GPU caches, physics
// handles and animation playback are never captured or recreated globally.
namespace EditorHistory
{
    using Components = std::tuple<
        std::optional<NameComponent>, std::optional<TransformComponent>,
        std::optional<RelationshipComponent>, std::optional<MeshComponent>,
        std::optional<AnimatorComponent>, std::optional<MaterialComponent>,
        std::optional<CameraComponent>, std::optional<PostProcessComponent>,
        std::optional<BoxColliderComponent>, std::optional<StandaloneBoxColliderComponent>,
        std::optional<SphereColliderComponent>, std::optional<MeshColliderComponent>,
        std::optional<TerrainColliderComponent>, std::optional<DirectionalLightComponent>,
        std::optional<PointLightComponent>, std::optional<SpotLightComponent>,
        std::optional<AudioSourceComponent>, std::optional<ParticleSystemComponent>,
        std::optional<CrashOut::ScriptComponent>, std::optional<UICanvasComponent>>;

    struct EntityState
    {
        Components components;
        bool hasTerrain=false;
        static EntityState Capture(const CrashOut::Scene& scene, Entity entity);
        bool operator==(const EntityState& other) const;
        void Apply(CrashOut::Scene& scene, Entity entity) const;
    };

    struct SceneSettings
    {
        std::string name, skybox;
        bool previewSkybox=true;
        DirectX::XMFLOAT3 ambientColor{};
        float ambientIntensity=0;
        CrashOut::Scene::SceneFogSettings fog{};
        static SceneSettings Capture(const CrashOut::Scene& scene);
        bool operator==(const SceneSettings& other) const;
        void Apply(CrashOut::Scene& scene) const;
    };

    enum class TerrainEditScope { All, Heights, Textures, Foliage };
    struct SampleChange
    {
        int key=0;
        std::optional<CrashOut::TerrainSample> before, after;
    };
    struct IndexedPlant
    {
        size_t index=0;
        CrashOut::TerrainPlant plant;
    };
    struct TerrainPatch
    {
        std::optional<std::pair<CrashOut::TerrainSettings,CrashOut::TerrainSettings>> settings;
        std::vector<SampleChange> heights, textures;
        // Indices refer to the vectors on their respective sides; unchanged
        // placements are not stored, including for scattered foliage erasures.
        std::vector<IndexedPlant> removed, added;
        static TerrainPatch Between(const CrashOut::TerrainData& before,
                                    const CrashOut::TerrainData& after,
                                    TerrainEditScope scope=TerrainEditScope::All,
                                    const std::unordered_set<int>* changedSamples=nullptr);
        bool Empty() const;
        void Apply(CrashOut::TerrainData& target, bool forward, bool invalidate=true) const;
        size_t Bytes() const;
    };

    struct EntityChange
    {
        Entity id=0;
        std::optional<EntityState> before, after;
        // Only used when adding/removing a terrain component or entity.
        std::shared_ptr<const CrashOut::TerrainData> terrainBefore, terrainAfter;
    };
    struct TerrainChange { Entity id=0; TerrainPatch patch; };

    struct EditorCommand
    {
        uint64_t beforeRevision=0, afterRevision=0;
        std::vector<EntityChange> entities;
        std::vector<TerrainChange> terrain;
        std::optional<std::pair<SceneSettings,SceneSettings>> settings;
        bool Empty() const { return entities.empty() && terrain.empty() && !settings; }
        void Apply(CrashOut::Scene& scene, bool forward) const;
        size_t Bytes() const;
    };
}
