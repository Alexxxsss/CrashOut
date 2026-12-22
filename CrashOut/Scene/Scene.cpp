#include "Scene.h"
#include "Resources/ResourceManager.h"
#include "Renderer/Camera.h"
#include "Renderer/Model.h"
#include <filesystem>
#include <stdexcept>
#include <utility>
#include "Ecs/TransformSystem.h"
#include <cmath>

namespace CrashOut
{
    namespace
    {
        std::string NormalizeAssetPath(const std::string& path)
        {
            auto p = std::filesystem::u8path(path);
            if (p.empty() || p.has_root_path())
                throw std::runtime_error("Expected a relative asset path");
            p = p.lexically_normal();
            for (const auto& part : p)
                if (part == "..") throw std::runtime_error("Asset path escapes root");
            auto utf8 = p.generic_u8string();
            return std::string(utf8.begin(), utf8.end());
        }
    }

    Scene::Scene(std::string name) : myName(std::move(name))
    {
        myRegistry.SetOnRemove<BoxColliderComponent>(
            [this](Entity, BoxColliderComponent& collider)
            {
                myPhysics.DestroyBoxCollider(collider);
            });
        myRegistry.SetOnRemove<StandaloneBoxColliderComponent>(
            [this](Entity entity, StandaloneBoxColliderComponent&)
            {
                myPhysics.DestroyStandaloneBoxCollider(entity);
            });
        myRegistry.SetOnRemove<SphereColliderComponent>(
            [this](Entity entity,SphereColliderComponent&) { myPhysics.DestroyAdditionalCollider(entity); });
        myRegistry.SetOnRemove<MeshColliderComponent>(
            [this](Entity entity,MeshColliderComponent&) { myPhysics.DestroyAdditionalCollider(entity); });
        myRegistry.SetOnRemove<TerrainColliderComponent>(
            [this](Entity entity,TerrainColliderComponent&) { myPhysics.DestroyAdditionalCollider(entity); });
        myRegistry.SetOnRemove<TerrainComponent>(
            [this](Entity entity,TerrainComponent&)
            {
                if(myRegistry.HasComponent<TerrainColliderComponent>(entity)) myPhysics.DestroyAdditionalCollider(entity);
            });
        myRegistry.SetOnRemove<MeshComponent>(
            [this](Entity entity, MeshComponent&)
            {
                if(auto* material=myRegistry.GetComponent<MaterialComponent>(entity)) material->parts.clear();
                if(myRegistry.HasComponent<MeshColliderComponent>(entity)) myPhysics.DestroyAdditionalCollider(entity);
            });
        myRegistry.SetOnRemove<TransformComponent>(
            [this](Entity entity, TransformComponent&)
            {
                myRegistry.RemoveComponent<BoxColliderComponent>(entity);
                myRegistry.RemoveComponent<StandaloneBoxColliderComponent>(entity);
                myRegistry.RemoveComponent<SphereColliderComponent>(entity);
                myRegistry.RemoveComponent<MeshColliderComponent>(entity);
                myRegistry.RemoveComponent<TerrainColliderComponent>(entity);
            });
    }

    Scene::~Scene()
    {
        myRegistry.Clear();
    }

    Entity Scene::AddDefaults(Entity entity, const std::string& name)
    {
        try
        {
            myRegistry.AddComponent<NameComponent>(entity, name);
            myRegistry.AddComponent<TransformComponent>(entity);
            myRegistry.AddComponent<RelationshipComponent>(entity);
        }
        catch (...)
        {
            myRegistry.DestroyEntity(entity);
            throw;
        }
        return entity;
    }

    Entity Scene::CreateEntity(const std::string& name)
    {
        return AddDefaults(myRegistry.CreateEntity(), name);
    }

    Entity Scene::RestoreEntity(Entity id, const std::string& name)
    {
        return AddDefaults(myRegistry.CreateEntity(id), name);
    }

    void Scene::DestroyEntity(Entity entity)
    {
        auto subtree = GetSubtree(entity);

        for (auto it = subtree.rbegin();
            it != subtree.rend();
            ++it)
        {
            myRegistry.DestroyEntity(*it);
        }
    }

    std::vector<Entity> Scene::GetEntities() const
    {
        return myRegistry.GetEntities();
    }

    Entity Scene::FindEntityByName(const std::string& name) const
    {
        for (Entity entity : GetEntities())
        {
            auto* tag = myRegistry.GetComponent<NameComponent>(entity);
            if (tag && tag->name == name) return entity;
        }
        return 0;
    }

    void Scene::SetMesh(Entity entity, ResourceManager& resources,
        const std::string& path, bool castShadows)
    {
        if (!myRegistry.HasEntity(entity)) throw std::runtime_error("Invalid entity");
        auto relative = NormalizeAssetPath(path);
        MeshComponent mesh;
        mesh.assetPath = relative;
        mesh.castShadows = castShadows;
        mesh.model = resources.LoadModel(resources.ResolveAssetPath(std::filesystem::u8path(relative)).string());
        if (auto* old = myRegistry.GetComponent<MeshComponent>(entity))
        {
            if(old->assetPath!=relative)
                if(auto* material=myRegistry.GetComponent<MaterialComponent>(entity)) material->parts.clear();
            *old = std::move(mesh);
        }
        else myRegistry.AddComponent<MeshComponent>(entity, std::move(mesh));
    }

    void Scene::SetMaterial(Entity entity, ResourceManager& resources,
        const std::string& texturePath)
    {
        if (!myRegistry.HasEntity(entity)) throw std::runtime_error("Invalid entity");
        auto relative = NormalizeAssetPath(texturePath);
        MaterialComponent material;
        material.texturePath = relative;
        auto texture = resources.LoadTexture(resources.ResolveAssetPath(std::filesystem::u8path(relative)).wstring());
        material.material = resources.CreateMaterial("SceneTexture:" + relative, texture);
        if (auto* old = myRegistry.GetComponent<MaterialComponent>(entity))
            *old = std::move(material);
        else myRegistry.AddComponent<MaterialComponent>(entity, std::move(material));
    }

    void Scene::SetMaterialAsset(Entity entity, ResourceManager& resources, const std::string& path)
    {
        if (!myRegistry.HasEntity(entity)) throw std::runtime_error("Invalid entity");
        MaterialComponent material;
        if (!path.empty())
        {
            material.assetPath=NormalizeAssetPath(path);
            material.material=resources.LoadMaterial(material.assetPath);
        }
        if (auto* old=myRegistry.GetComponent<MaterialComponent>(entity))
        {
            material.parts=std::move(old->parts);
            *old=std::move(material);
        }
        else myRegistry.AddComponent<MaterialComponent>(entity,std::move(material));
    }

    void Scene::SetPartMaterialAsset(Entity entity,ResourceManager& resources,size_t part,const std::string& path)
    {
        const auto* mesh=myRegistry.GetComponent<MeshComponent>(entity);
        if(!mesh || !mesh->model || part>=mesh->model->GetParts().size())
            throw std::runtime_error("Invalid model part");
        auto* component=myRegistry.GetComponent<MaterialComponent>(entity);
        if(path.empty())
        {
            if(component) component->parts.erase(part);
            return;
        }
        auto relative=NormalizeAssetPath(path);
        auto material=resources.LoadMaterial(relative); // Validate before modifying the entity.
        if(!component) component=&myRegistry.AddComponent<MaterialComponent>(entity);
        component->parts[part]={std::move(relative),std::move(material)};
    }

    void Scene::SetPrimaryCamera(Entity entity)
    {
        if (entity != 0 && !myRegistry.HasComponent<CameraComponent>(entity))
            throw std::runtime_error("Entity has no camera");
        if (auto* pool = myRegistry.GetPool<CameraComponent>())
            for (auto& [id, camera] : pool->data)
                camera.primary = (id == entity);
    }

    Entity Scene::GetPrimaryCamera() const
    {
        for (Entity entity : GetEntities())
        {
            auto* camera = myRegistry.GetComponent<CameraComponent>(entity);
            if (camera && camera->primary && camera->enabled && IsEntityActive(myRegistry, entity)) return entity;
        }
        return 0;
    }

    Entity Scene::GetPostProcessSource(Entity cameraEntity) const
    {
        if (!myRegistry.HasComponent<CameraComponent>(cameraEntity)) return 0;
        if (const auto* pp = myRegistry.GetComponent<PostProcessComponent>(cameraEntity))
            if (IsEntityActive(myRegistry, cameraEntity)) return cameraEntity;
        Entity source = 0;
        if (const auto* pool = myRegistry.GetPool<PostProcessComponent>())
            for (const auto& [id, profile] : pool->data)
                if (IsEntityActive(myRegistry, id) && !myRegistry.HasComponent<CameraComponent>(id) && (!source || id < source))
                    source = id;
        return source;
    }

    bool Scene::BuildPrimaryCamera(Camera& camera, int width, int height) const
    {
        camera.SetPostProcess(nullptr);
        Entity entity = GetPrimaryCamera();
        auto* lens = myRegistry.GetComponent<CameraComponent>(entity);
        auto* transform = myRegistry.GetComponent<TransformComponent>(entity);
        if (!lens || !transform || width <= 0 || height <= 0) return false;

        camera.SetFromTransform(
            TransformSystem::GetWorldPosition(myRegistry, entity),
            TransformSystem::GetWorldRotation(myRegistry, entity),
            lens->fov,
            lens->nearPlane,
            lens->farPlane,
            width,
            height);
        camera.SetBackground(lens->backgroundMode, lens->backgroundColor);
        // Camera toggle is the master switch; a missing profile uses sensible defaults.
        const PostProcessSettings defaults;
        const Entity source = GetPostProcessSource(entity);
        const auto* profile = myRegistry.GetComponent<PostProcessComponent>(source);
        if (lens->postFx) camera.SetPostProcess(profile ? profile : &defaults, entity, source);

        return true;
    }







    Entity Scene::GetParent(Entity entity) const
    {
        const auto* relationship = myRegistry.GetComponent<RelationshipComponent>(entity);

        return relationship ? relationship->parent : 0;
    }



    std::vector<Entity> Scene::GetChildren(Entity entity) const
    {
        std::vector<Entity> children;

        for (Entity other : GetEntities())
        {
            if (GetParent(other) == entity)
            {
                children.push_back(other);
            }
        }

        return children;
    }













    bool Scene::SetParent(Entity child, Entity parent, bool keepWorldTransform)
    {
        using namespace DirectX;

        if (!myRegistry.HasEntity(child))
            return false;

        if (parent != 0 && !myRegistry.HasEntity(parent))
            return false;

        if (child == parent)
            return false;

        auto* relationship =
            myRegistry.GetComponent<RelationshipComponent>(child);

        auto* transform =
            myRegistry.GetComponent<TransformComponent>(child);

        if (!relationship || !transform)
            return false;

        if (parent != 0 &&
            !myRegistry.HasComponent<TransformComponent>(parent))
            return false;

        if (relationship->parent == parent)
            return true;

        if (parent != 0 && PrimaryColliderCount(myRegistry,child)>0)
            return false;

        std::unordered_set<Entity> visited;

        Entity ancestor = parent;

        while (ancestor != 0)
        {
            if (ancestor == child ||
                !visited.insert(ancestor).second)
                return false;

            ancestor = GetParent(ancestor);
        }

        if (keepWorldTransform)
        {
            XMMATRIX oldWorld =
                TransformSystem::GetWorldMatrix(myRegistry, child);

            XMMATRIX parentWorld = XMMatrixIdentity();

            if (parent != 0)
            {
                parentWorld =
                    TransformSystem::GetWorldMatrix(myRegistry, parent);
            }

            float determinant = XMVectorGetX(
                XMMatrixDeterminant(parentWorld));

            if (!std::isfinite(determinant) ||
                std::abs(determinant) < 0.00000001f)
                return false;

            XMMATRIX local =
                oldWorld * XMMatrixInverse(nullptr, parentWorld);

            XMVECTOR scale;
            XMVECTOR rotation;
            XMVECTOR position;

            if (!XMMatrixDecompose(
                &scale, &rotation, &position, local))
                return false;

            TransformComponent result = *transform;

            XMStoreFloat3(&result.position, position);
            XMStoreFloat4(&result.rotation, rotation);
            XMStoreFloat3(&result.scale, scale);

            XMFLOAT4X4 expected, reconstructed;

            XMStoreFloat4x4(&expected, local);
            XMStoreFloat4x4(
                &reconstructed, result.GetLocalMatrix());

            for (int r = 0; r < 4; ++r)
            {
                for (int c = 0; c < 4; ++c)
                {
                    float a = expected.m[r][c];
                    float b = reconstructed.m[r][c];

                    if (!std::isfinite(a) || !std::isfinite(b) ||
                        std::abs(a - b) >
                        0.0001f * (1.0f + std::abs(a)))
                        return false;
                }
            }

            *transform = result;
        }

        relationship->parent = parent;

        return true;
    }



    std::vector<Entity> Scene::GetSubtree(Entity root) const
    {
        if (!myRegistry.HasEntity(root))
            return {};

        std::vector<Entity> result;
        std::vector<Entity> pending = { root };

        while (!pending.empty())
        {
            Entity entity = pending.back();
            pending.pop_back();

            result.push_back(entity);

            for (Entity child : GetChildren(entity))
                pending.push_back(child);
        }

        return result;
    }
}
