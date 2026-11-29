#pragma once

#include "Registry.h"
#include "Components.h"

namespace CrashOut
{
    class TransformSystem
    {
    public:
        static Entity GetParent(
            const Registry& registry,
            Entity entity)
        {
            auto* relationship =
                registry.GetComponent<RelationshipComponent>(entity);

            return relationship ? relationship->parent : 0;
        }

        static DirectX::XMMATRIX GetWorldMatrix(const Registry& registry, Entity entity)
        {
            using namespace DirectX;

            XMMATRIX world = XMMatrixIdentity();
            std::unordered_set<Entity> visited;

            while (entity != 0)
            {
                if (!visited.insert(entity).second)
                    throw std::runtime_error("Hierarchy cycle");

                const auto* transform =
                    registry.GetComponent<TransformComponent>(entity);

                if (!transform)
                    throw std::runtime_error("Missing transform");

                world = world * transform->GetLocalMatrix();

                entity = GetParent(registry, entity);
            }

            return world;
        }


        static DirectX::XMFLOAT3 GetWorldPosition(const Registry& registry, Entity entity)
        {
            using namespace DirectX;

            XMFLOAT3 position;

            XMStoreFloat3(&position, GetWorldMatrix(registry, entity).r[3]);

            return position;
        }


        static DirectX::XMFLOAT4 GetWorldRotation(const Registry& registry, Entity entity)
        {
            using namespace DirectX;

            XMVECTOR rotation = XMQuaternionIdentity();
            std::unordered_set<Entity> visited;

            while (entity != 0)
            {
                if (!visited.insert(entity).second)
                    throw std::runtime_error("Hierarchy cycle");

                auto* transform =
                    registry.GetComponent<TransformComponent>(entity);

                if (!transform)
                    throw std::runtime_error("Missing transform");

                rotation = XMQuaternionMultiply(
                    rotation,
                    XMLoadFloat4(&transform->rotation));

                entity = GetParent(registry, entity);
            }

            XMFLOAT4 result;

            XMStoreFloat4(
                &result, XMQuaternionNormalize(rotation));

            return result;
        }
    };
}