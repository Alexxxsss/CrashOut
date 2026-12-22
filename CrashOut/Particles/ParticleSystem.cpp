#include "ParticleSystem.h"
#include "ParticleSimulation.h"
#include "Ecs/TransformSystem.h"

namespace CrashOut
{
    namespace
    {
        ParticleEmitterFrame GetEmitterFrame(const Registry& registry, Entity entity)
        {
            using namespace DirectX;
            auto toVec = [](FXMVECTOR value) {
                XMFLOAT3 v;
                XMStoreFloat3(&v, value);
                return ParticleVec3{v.x, v.y, v.z};
            };
            const auto position = TransformSystem::GetWorldPosition(registry, entity);
            const auto rotation = TransformSystem::GetWorldRotation(registry, entity);
            const auto basis = XMMatrixRotationQuaternion(XMLoadFloat4(&rotation));
            ParticleEmitterFrame frame;
            frame.position = {position.x, position.y, position.z};
            frame.right = toVec(basis.r[0]);
            frame.up = toVec(basis.r[1]);
            frame.forward = toVec(basis.r[2]);
            return frame;
        }
    }

    void UpdateParticles(Registry& registry, float deltaTime)
    {
        auto* pool = registry.GetPool<ParticleSystemComponent>();
        if (!pool) return;
        for (auto& [entity, emitter] : pool->data)
        {
            if (!emitter.enabled || !IsEntityActive(registry, entity) ||
                !registry.HasComponent<TransformComponent>(entity)) continue;
            AdvanceParticles(emitter, GetEmitterFrame(registry, entity), deltaTime, entity);
        }
    }

    void UpdateParticlePreviews(Registry& registry, float deltaTime, bool enabled)
    {
        auto* pool = registry.GetPool<ParticleSystemComponent>();
        if (!pool) return;
        for (auto& [entity, emitter] : pool->data)
        {
            // Skip hierarchy queries for disabled emitters, and clear anything
            // previously previewed when the emitter checkbox is turned off.
            if (!enabled || !emitter.IsPreviewEnabled() || !emitter.enabled ||
                !IsEntityActive(registry, entity) ||
                !registry.HasComponent<TransformComponent>(entity))
                AdvanceParticlePreview(emitter, {}, deltaTime, entity, false);
            else
                AdvanceParticlePreview(emitter, GetEmitterFrame(registry, entity), deltaTime, entity);
        }
    }
}
