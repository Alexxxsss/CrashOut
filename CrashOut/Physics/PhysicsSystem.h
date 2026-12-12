#pragma once
#include <box3d/box3d.h>
#include "../Ecs/Registry.h"
#include <vector>
#include <unordered_map>
#include <cstdint>
#include <array>

class Registry;
struct TransformComponent;
struct BoxColliderComponent;

enum class CollisionEventType
{
    Begin,
    End,
    TriggerEnter,
    TriggerExit
};

struct CollisionEvent
{
    Entity entityA;
    Entity entityB;

    CollisionEventType type;
};

class PhysicsSystem
{
public:
    PhysicsSystem();
    ~PhysicsSystem();

    void CreateBoxCollider(TransformComponent& transform, BoxColliderComponent& collider);
    void UpdateTransforms(Registry& ecsRegistry, float timeStep = 1.0f / 60.0f);
    void DestroyBoxCollider(BoxColliderComponent& collider);

    PhysicsSystem(const PhysicsSystem&) = delete;
    PhysicsSystem& operator =(const PhysicsSystem&) = delete;

    const std::vector<CollisionEvent>& GetCollisionEvents() const
    {
        return m_CollisionEvents;
    }

    b3Counters GetCounters() const;
    void EnsureBodies(Registry& registry);
    void DestroyStandaloneBoxCollider(Entity entity);

    bool SetHorizontalVelocity(
        Registry& registry,
        Entity entity,
        float x,
        float z
    );

    // FPS controller helpers. Keep Box3D operations in the engine DLL,
    // where the physics world lives (GameScripts may link Box3D separately).
    bool SetUprightYaw(Registry& registry, Entity entity, float yawRadians);
    bool TryJump(Registry& registry, Entity entity, float upwardSpeed);

    bool SetAngularVelocity(
        Registry& registry,
        Entity entity,
        b3Vec3 velocity
    );

private:
    struct StandaloneBoxState
    {
        b3BodyId bodyId = b3_nullBodyId;
        b3ShapeId shapeId = b3_nullShapeId;
        bool ownsBody = false;
        bool isSensor = false;
        std::array<float, 16> geometry{};
    };
    std::unordered_map<Entity, StandaloneBoxState> m_StandaloneBoxes;
    void EnsureStandaloneBoxes(Registry& registry);
    void SyncPhysicsToECS(Registry& registry);
    void SyncECSToPhysics(Registry& registry);
    b3WorldId m_worldId = b3_nullWorldId;

    std::vector<CollisionEvent> m_CollisionEvents;
    std::unordered_map<uint64_t, Entity> m_ShapeOwners;
    std::vector<uint64_t> m_RetiredShapes;
    void CollectCollisionEvents();
};