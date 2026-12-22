#pragma once
#include "Ecs/Registry.h"
#include "Ecs/Components.h"
#include "Physics/PhysicsSystem.h"
#include <string>
#include <vector>
#include <utility>

class Camera;
class ResourceManager;

namespace CrashOut
{
    class Scene
    {
    public:
        explicit Scene(std::string name = "Untitled");
        ~Scene();
        Scene(const Scene&) = delete;
        Scene& operator=(const Scene&) = delete;

        Entity CreateEntity(const std::string& name = "Entity");
        Entity RestoreEntity(Entity id, const std::string& name);
        void DestroyEntity(Entity entity);
        Entity FindEntityByName(const std::string& name) const;
        std::vector<Entity> GetEntities() const;

        Registry& GetRegistry() { return myRegistry; }
        const Registry& GetRegistry() const { return myRegistry; }
        PhysicsSystem& GetPhysics() { return myPhysics; }
        const std::string& GetName() const { return myName; }
        void SetName(std::string name) { myName = std::move(name); }

        void SetMesh(Entity entity, ResourceManager& resources,
            const std::string& path, bool castShadows = true);
        void SetMaterial(Entity entity, ResourceManager& resources,
            const std::string& texturePath);

        void SetMaterialAsset(Entity entity, ResourceManager& resources, const std::string& path);
        void SetPartMaterialAsset(Entity entity, ResourceManager& resources, size_t part, const std::string& path);

        void SetPrimaryCamera(Entity entity); // 0 clears primary camera
        Entity GetPrimaryCamera() const;
        bool BuildPrimaryCamera(Camera& camera, int width, int height) const;
        // A camera's local profile wins. Otherwise the lowest-ID profile entity
        // without a Camera is the scene-wide fallback. Zero means defaults.
        Entity GetPostProcessSource(Entity cameraEntity) const;


        Entity GetParent(Entity entity) const;

        std::vector<Entity> GetChildren(Entity entity) const;

        bool SetParent(Entity child, Entity parent,
            bool keepWorldTransform = true);

        std::vector<Entity> GetSubtree(Entity root) const;

        std::string skyboxPath;
        bool previewSkybox = true;
        DirectX::XMFLOAT3 ambientColor = {1, 1, 1};
        float ambientIntensity = 0.15f;

        struct SceneFogSettings
        {
            bool enabled = false;
            int mode = 0; // 0 = Exponential, 1 = Linear
            DirectX::XMFLOAT3 color = { 0.70f, 0.78f, 0.88f };
            float density = 0.015f;
            float startDistance = 10.0f;
            float endDistance = 220.0f;
            float maxOpacity = 0.95f;
            bool affectSkybox = false;
        };
        SceneFogSettings fog;

    private:
        Entity AddDefaults(Entity entity, const std::string& name);
        std::string myName;
        PhysicsSystem myPhysics; // Must outlive registry cleanup.
        Registry myRegistry;
    };
}
