#include "Core/Profiler.h"
#include "PhysicsSystem.h"
#include "../Ecs/Components.h"
#include "../Ecs/Registry.h"
#include "../Ecs/TransformSystem.h"
#include <cmath>
#include <memory>

PhysicsSystem::PhysicsSystem()
{
    b3WorldDef worldDef = b3DefaultWorldDef();
    worldDef.gravity = { 0.0f, -9.81f, 0.0f };
    myWorldId = b3CreateWorld(&worldDef);
}

PhysicsSystem::~PhysicsSystem()
{
    if (b3World_IsValid(myWorldId))
    {
        b3DestroyWorld(myWorldId);
        myWorldId = b3_nullWorldId;
    }
}

void PhysicsSystem::CreateBoxCollider(TransformComponent& transform, BoxColliderComponent& collider)
{
    if (collider.isInitialized ||
        !b3World_IsValid(myWorldId))
    {
        return;
    }

    // Calculate scaled collider dimensions
    float hx = collider.halfExtents.x *
        std::abs(transform.scale.x);

    float hy = collider.halfExtents.y *
        std::abs(transform.scale.y);

    float hz = collider.halfExtents.z *
        std::abs(transform.scale.z);

    if (!std::isfinite(hx) || hx <= 0.0f ||
        !std::isfinite(hy) || hy <= 0.0f ||
        !std::isfinite(hz) || hz <= 0.0f)
    {
        throw std::runtime_error("Invalid collider size");
    }

    // Scale the collider's local position as well
    b3Vec3 offset = {
        collider.localOffset.x * transform.scale.x,
        collider.localOffset.y * transform.scale.y,
        collider.localOffset.z * transform.scale.z
    };

    // Create the body
    b3BodyDef bodyDef = b3DefaultBodyDef();

    bodyDef.type = collider.isStatic
        ? b3_staticBody
        : b3_dynamicBody;

    bodyDef.position = {
        transform.position.x,
        transform.position.y,
        transform.position.z
    };

    bodyDef.rotation.v = {
        transform.rotation.x,
        transform.rotation.y,
        transform.rotation.z
    };

    bodyDef.rotation.s = transform.rotation.w;

    collider.bodyId = b3CreateBody(myWorldId, &bodyDef);

    if (!b3Body_IsValid(collider.bodyId))
        return;

    // Create the scaled box hull
    b3BoxHull boxHull =
        b3MakeOffsetBoxHull(hx, hy, hz, offset);

    b3ShapeDef shapeDef = b3DefaultShapeDef();

    shapeDef.baseMaterial.friction = collider.friction;
    shapeDef.baseMaterial.restitution = collider.restitution;

    shapeDef.density = collider.isStatic
        ? 0.0f
        : collider.density;

    shapeDef.isSensor = collider.isSensor;
    shapeDef.enableContactEvents = true;
    shapeDef.enableSensorEvents = true;

    collider.shapeId = b3CreateHullShape(
        collider.bodyId,
        &shapeDef,
        &boxHull.base
    );

    if (!b3Shape_IsValid(collider.shapeId))
    {
        b3DestroyBody(collider.bodyId);

        collider.bodyId = b3_nullBodyId;
        collider.shapeId = b3_nullShapeId;

        return;
    }

    collider.isInitialized = true;
}



void PhysicsSystem::UpdateTransforms(Registry& ecsRegistry, float timeStep)
{
    CrashOut::Profiler::Scope timing(CrashOut::Profiler::Stage::Physics);
    myCollisionEvents.clear();

    if (!b3World_IsValid(myWorldId))
        return;

    EnsureBodies(ecsRegistry);

    SyncECSToPhysics(ecsRegistry);

    b3World_Step(myWorldId, timeStep, 4);

    SyncPhysicsToECS(ecsRegistry);

    CollectCollisionEvents();
}



void PhysicsSystem::DestroyBoxCollider(BoxColliderComponent& collider)
{
    if (b3Shape_IsValid(collider.shapeId))
    {
        myRetiredShapes.push_back(
            b3StoreShapeId(collider.shapeId)
        );
    }

    if (b3Body_IsValid(collider.bodyId))
    {
        b3DestroyBody(collider.bodyId);
    }

    collider.bodyId = b3_nullBodyId;
    collider.shapeId = b3_nullShapeId;
    collider.isInitialized = false;
}


void PhysicsSystem::EnsureBodies(Registry& registry)
{
    if (!b3World_IsValid(myWorldId)) return;
    auto* pool = registry.GetPool<BoxColliderComponent>();

    if (pool) for (auto& [entity, collider] : pool->data)
    {
        auto* transform =
            registry.GetComponent<TransformComponent>(entity);

        if (!transform || !collider.enabled || !IsEntityActive(registry, entity))
        {
            if (collider.isInitialized)
            {
                DestroyBoxCollider(collider);
            }
            continue;
        }

        if (!collider.isInitialized)
        {
            CreateBoxCollider(*transform, collider);
        }

        if (b3Shape_IsValid(collider.shapeId))
        {
            myShapeOwners[b3StoreShapeId(collider.shapeId)] = entity;
        }
    }

    EnsureAdditionalColliders(registry);
    EnsureStandaloneBoxes(registry);
}

namespace
{
    using namespace DirectX;

    b3Quat ToPhysicsRotation(FXMVECTOR q)
    {
        XMFLOAT4 value;
        XMStoreFloat4(&value, q);
        return {{value.x, value.y, value.z}, value.w};
    }

    bool Near(float a, float b)
    {
        return std::abs(a - b) <= 0.00001f;
    }

    // Express the unit box in the owning body's local coordinates. Ordinary
    // TRS boxes use the native box hull; a sheared hierarchy uses its 8 corners.
    template<class Apply>
    bool WithBoxHull(FXMMATRIX matrix, Apply apply)
    {
        XMVECTOR scale, rotation, position;
        bool decomposed = XMMatrixDecompose(&scale, &rotation, &position, matrix);
        if (decomposed)
        {
            // XMMatrixDecompose can accept mild shear. Only use the native box
            // if recomposing really reproduces its three transformed axes.
            rotation = XMQuaternionNormalize(rotation);
            XMMATRIX rebuilt = XMMatrixScalingFromVector(scale) *
                XMMatrixRotationQuaternion(rotation) * XMMatrixTranslationFromVector(position);
            XMFLOAT4X4 a, b;
            XMStoreFloat4x4(&a, matrix);
            XMStoreFloat4x4(&b, rebuilt);
            for (int r = 0; r < 3; ++r)
                for (int c = 0; c < 3; ++c)
                    decomposed &= Near(a.m[r][c], b.m[r][c]);
        }
        if (decomposed)
        {
            XMFLOAT3 s, p;
            XMStoreFloat3(&s, scale);
            XMStoreFloat3(&p, position);
            auto hull = b3MakeTransformedBoxHull(
                std::abs(s.x), std::abs(s.y), std::abs(s.z),
                b3Transform{{p.x, p.y, p.z}, ToPhysicsRotation(rotation)});
            return apply(&hull.base);
        }

        b3Vec3 points[8];
        for (int i = 0; i < 8; ++i)
        {
            XMFLOAT3 p;
            XMStoreFloat3(&p, XMVector3TransformCoord(XMVectorSet(
                i & 1 ? 1.f : -1.f, i & 2 ? 1.f : -1.f,
                i & 4 ? 1.f : -1.f, 1.f), matrix));
            points[i] = {p.x, p.y, p.z};
        }
        std::unique_ptr<b3HullData, decltype(&b3DestroyHull)> hull(
            b3CreateHull(points, 8, 8), b3DestroyHull);
        return hull && apply(hull.get());
    }
}

void PhysicsSystem::DestroyStandaloneBoxCollider(Entity entity)
{
    auto it = myStandaloneBoxes.find(entity);
    if (it == myStandaloneBoxes.end()) return;
    auto& state = it->second;
    if (b3StoreShapeId(state.shapeId) != b3StoreShapeId(b3_nullShapeId))
        myRetiredShapes.push_back(b3StoreShapeId(state.shapeId));

    if (state.ownsBody && b3Body_IsValid(state.bodyId))
        b3DestroyBody(state.bodyId);
    else if (b3Shape_IsValid(state.shapeId))
        b3DestroyShape(state.shapeId, true);

    myStandaloneBoxes.erase(it);
}

void PhysicsSystem::EnsureStandaloneBoxes(Registry& registry)
{
    using namespace DirectX;
    using CrashOut::TransformSystem;

    // Also support callers that use Registry directly without Scene callbacks.
    for (auto it = myStandaloneBoxes.begin(); it != myStandaloneBoxes.end();)
    {
        Entity entity = it++->first;
        const auto* col = registry.GetComponent<StandaloneBoxColliderComponent>(entity);
        if (!col || !col->enabled || !IsEntityActive(registry, entity) ||
            !registry.HasComponent<TransformComponent>(entity))
            DestroyStandaloneBoxCollider(entity);
    }

    auto* pool = registry.GetPool<StandaloneBoxColliderComponent>();
    if (!pool) return;

    for (const auto& [entity, collider] : pool->data)
    {
        if (!collider.enabled || !IsEntityActive(registry, entity) ||
            !registry.HasComponent<TransformComponent>(entity))
            continue;
        const auto& h = collider.halfExtents;
        if (!std::isfinite(h.x) || !std::isfinite(h.y) || !std::isfinite(h.z) ||
            h.x <= 0 || h.y <= 0 || h.z <= 0)
        {
            DestroyStandaloneBoxCollider(entity);
            continue;
        }

        // Find the nearest existing physics body (including our own entity).
        // Keep the geometry in that body's frame so a falling parent carries
        // the child shape without a separate body or self-collisions.
        Entity owner = 0;
        b3BodyId ownerBody = b3_nullBodyId;
        XMMATRIX relative = XMMatrixIdentity();
        std::unordered_set<Entity> visited;
        bool hierarchyValid = true;
        for (Entity current = entity; current != 0;
             current = TransformSystem::GetParent(registry, current))
        {
            if (!visited.insert(current).second)
                throw std::runtime_error("Hierarchy cycle");
            const auto* t = registry.GetComponent<TransformComponent>(current);
            if (!t)
            {
                hierarchyValid = false;
                break;
            }
            const auto body = GetColliderBody(registry,current);
            if (b3Body_IsValid(body))
            {
                owner = current;
                ownerBody = body;
                relative = relative * XMMatrixScaling(t->scale.x, t->scale.y, t->scale.z);
                break;
            }
            relative = relative * t->GetLocalMatrix();
        }

        if (!hierarchyValid)
        {
            DestroyStandaloneBoxCollider(entity);
            continue;
        }

        // Without an ancestor body use a static proxy driven by the ECS pose.
        // No gravity, velocity, or physics-to-transform writeback is involved.
        b3Pos position{};
        b3Quat rotation{{0, 0, 0}, 1};
        if (!owner)
        {
            XMFLOAT3 p;
            XMStoreFloat3(&p, relative.r[3]);
            position = {p.x, p.y, p.z};
            auto q = TransformSystem::GetWorldRotation(registry, entity);
            XMVECTOR orientation = XMLoadFloat4(&q);
            rotation = ToPhysicsRotation(orientation);
            relative.r[3] = XMVectorSet(0, 0, 0, 1);
            relative = relative * XMMatrixRotationQuaternion(XMQuaternionConjugate(orientation));
        }

        XMMATRIX geometry = XMMatrixScaling(h.x, h.y, h.z) *
            XMMatrixTranslation(collider.localOffset.x, collider.localOffset.y, collider.localOffset.z) * relative;
        XMFLOAT4X4 values;
        XMStoreFloat4x4(&values, geometry);
        std::array<float, 16> key{};
        bool valid = true;
        for (int r = 0; r < 4; ++r) for (int c = 0; c < 4; ++c)
        {
            key[r * 4 + c] = values.m[r][c];
            valid = valid && std::isfinite(values.m[r][c]);
        }
        const float determinant = XMVectorGetX(XMMatrixDeterminant(geometry));
        if (!valid || !std::isfinite(determinant) || determinant == 0 ||
            (!owner && (!std::isfinite(position.x) || !std::isfinite(position.y) || !std::isfinite(position.z) ||
                !std::isfinite(rotation.v.x) || !std::isfinite(rotation.v.y) ||
                !std::isfinite(rotation.v.z) || !std::isfinite(rotation.s))))
        {
            DestroyStandaloneBoxCollider(entity);
            continue;
        }

        auto it = myStandaloneBoxes.find(entity);
        if (it != myStandaloneBoxes.end())
        {
            const auto& state = it->second;
            if (!b3Body_IsValid(state.bodyId) || !b3Shape_IsValid(state.shapeId) ||
                state.ownsBody != (owner == 0) || state.isSensor != collider.isSensor ||
                (owner && b3StoreBodyId(state.bodyId) != b3StoreBodyId(ownerBody)))
            {
                DestroyStandaloneBoxCollider(entity);
                it = myStandaloneBoxes.end();
            }
        }

        if (it == myStandaloneBoxes.end())
        {
            StandaloneBoxState state;
            state.ownsBody = owner == 0;
            state.bodyId = ownerBody;
            state.isSensor = collider.isSensor;
            if (state.ownsBody)
            {
                b3BodyDef def = b3DefaultBodyDef();
                def.type = b3_staticBody;
                def.position = position;
                def.rotation = rotation;
                state.bodyId = b3CreateBody(myWorldId, &def);
            }
            if (!b3Body_IsValid(state.bodyId)) continue;

            b3ShapeDef def = b3DefaultShapeDef();
            def.density = 0.0f; // No added mass, even on a dynamic parent.
            def.baseMaterial.friction = 0.3f;
            def.baseMaterial.restitution = 0.2f;
            def.isSensor = collider.isSensor;
            def.enableContactEvents = true;
            def.enableSensorEvents = true;
            def.invokeContactCreation = true;
            if (!WithBoxHull(geometry, [&](const b3HullData* hull) {
                state.shapeId = b3CreateHullShape(state.bodyId, &def, hull);
                return b3Shape_IsValid(state.shapeId);
            }))
            {
                if (state.ownsBody) b3DestroyBody(state.bodyId);
                continue;
            }
            state.geometry = key;
            myShapeOwners[b3StoreShapeId(state.shapeId)] = entity;
            it = myStandaloneBoxes.emplace(entity, state).first;
        }
        else
        {
            auto& state = it->second;
            bool changed = false;
            for (size_t i = 0; i < key.size(); ++i)
                changed |= !Near(key[i], state.geometry[i]);
            if (changed)
            {
                if (!WithBoxHull(geometry, [&](const b3HullData* hull) {
                    b3Shape_SetHull(state.shapeId, hull);
                    return true;
                }))
                {
                    DestroyStandaloneBoxCollider(entity);
                    continue;
                }
                state.geometry = key;
            }
        }

        const auto& state = it->second;
        if (state.ownsBody)
        {
            const auto p = b3Body_GetPosition(state.bodyId);
            const auto q = b3Body_GetRotation(state.bodyId);
            if (std::abs(p.x - position.x) > 0.00001 ||
                std::abs(p.y - position.y) > 0.00001 ||
                std::abs(p.z - position.z) > 0.00001 ||
                !Near(q.v.x, rotation.v.x) || !Near(q.v.y, rotation.v.y) ||
                !Near(q.v.z, rotation.v.z) || !Near(q.s, rotation.s))
            {
                // A static body can support sleeping dynamic bodies. Wake those
                // contacts before teleporting it so they do not remain suspended.
                const int capacity = b3Body_GetContactCapacity(state.bodyId);
                if (capacity > 0)
                {
                    std::vector<b3ContactData> contacts(capacity);
                    const int count = b3Body_GetContactData(state.bodyId, contacts.data(), capacity);
                    for (int i = 0; i < count; ++i)
                    {
                        const auto& contact = contacts[i];
                        b3ShapeId other = b3StoreShapeId(contact.shapeIdA) == b3StoreShapeId(state.shapeId)
                            ? contact.shapeIdB : contact.shapeIdA;
                        if (b3Shape_IsValid(other))
                        {
                            b3BodyId otherBody = b3Shape_GetBody(other);
                            if (b3Body_GetType(otherBody) == b3_dynamicBody)
                                b3Body_SetAwake(otherBody, true);
                        }
                    }
                }
                b3Body_SetTransform(state.bodyId, position, rotation);
            }
        }
    }
}

void PhysicsSystem::SyncPhysicsToECS(Registry& registry)
{
    auto* pool = registry.GetPool<BoxColliderComponent>();

    if (pool) for (auto& [entity, collider] : pool->data)
    {
        if (!b3Body_IsValid(collider.bodyId))
            continue;

        if (b3Body_GetType(collider.bodyId) != b3_dynamicBody)
            continue;

        auto* transform =
            registry.GetComponent<TransformComponent>(entity);

        if (!transform)
            continue;

        b3Pos position =
            b3Body_GetPosition(collider.bodyId);

        b3Quat rotation =
            b3Body_GetRotation(collider.bodyId);

        transform->position = {
            static_cast<float>(position.x),
            static_cast<float>(position.y),
            static_cast<float>(position.z)
        };

        transform->rotation = {
            rotation.v.x,
            rotation.v.y,
            rotation.v.z,
            rotation.s
        };
    }
    for(const auto& [entity,state]:myAdditionalColliders)
    {
        if(state.kind!=ColliderKind::Sphere || !b3Body_IsValid(state.bodyId) ||
            b3Body_GetType(state.bodyId)!=b3_dynamicBody) continue;
        auto* transform=registry.GetComponent<TransformComponent>(entity);
        if(!transform) continue;
        const auto position=b3Body_GetPosition(state.bodyId);
        const auto rotation=b3Body_GetRotation(state.bodyId);
        transform->position={static_cast<float>(position.x),static_cast<float>(position.y),static_cast<float>(position.z)};
        transform->rotation={rotation.v.x,rotation.v.y,rotation.v.z,rotation.s};
    }
}


void PhysicsSystem::SyncECSToPhysics(Registry& registry)
{
    auto* pool = registry.GetPool<BoxColliderComponent>();

    if (!pool)
        return;

    for (auto& [entity, collider] : pool->data)
    {
        if (!b3Body_IsValid(collider.bodyId))
            continue;

        if (b3Body_GetType(collider.bodyId) != b3_staticBody)
            continue;

        auto* transform =
            registry.GetComponent<TransformComponent>(entity);

        if (!transform)
            continue;

        b3Pos oldPosition =
            b3Body_GetPosition(collider.bodyId);

        b3Quat oldRotation =
            b3Body_GetRotation(collider.bodyId);

        b3Pos newPosition = {
            transform->position.x,
            transform->position.y,
            transform->position.z
        };

        b3Quat newRotation;

        newRotation.v = {
            transform->rotation.x,
            transform->rotation.y,
            transform->rotation.z
        };

        newRotation.s = transform->rotation.w;

        constexpr float epsilon = 0.00001f;

        bool positionChanged =
            std::abs(oldPosition.x - newPosition.x) > epsilon ||
            std::abs(oldPosition.y - newPosition.y) > epsilon ||
            std::abs(oldPosition.z - newPosition.z) > epsilon;

        bool rotationChanged =
            std::abs(oldRotation.v.x - newRotation.v.x) > epsilon ||
            std::abs(oldRotation.v.y - newRotation.v.y) > epsilon ||
            std::abs(oldRotation.v.z - newRotation.v.z) > epsilon ||
            std::abs(oldRotation.s - newRotation.s) > epsilon;

        if (positionChanged || rotationChanged)
        {
            b3Body_SetTransform(
                collider.bodyId,
                newPosition,
                newRotation
            );
        }
    }
}

void PhysicsSystem::CollectCollisionEvents()
{
    auto addEvent = [this](
        b3ShapeId shapeA,
        b3ShapeId shapeB,
        CollisionEventType type)
        {
            auto a = myShapeOwners.find(
                b3StoreShapeId(shapeA)
            );

            auto b = myShapeOwners.find(
                b3StoreShapeId(shapeB)
            );

            if (a == myShapeOwners.end() ||
                b == myShapeOwners.end())
            {
                return;
            }

            myCollisionEvents.push_back({
                a->second,
                b->second,
                type
                });
        };

    // Regular collision events
    b3ContactEvents contacts =
        b3World_GetContactEvents(myWorldId);

    for (int i = 0; i < contacts.beginCount; i++)
    {
        const auto& event = contacts.beginEvents[i];

        addEvent(
            event.shapeIdA,
            event.shapeIdB,
            CollisionEventType::Begin
        );
    }

    for (int i = 0; i < contacts.endCount; i++)
    {
        const auto& event = contacts.endEvents[i];

        addEvent(
            event.shapeIdA,
            event.shapeIdB,
            CollisionEventType::End
        );
    }

    // Sensor events
    b3SensorEvents sensors =
        b3World_GetSensorEvents(myWorldId);

    for (int i = 0; i < sensors.beginCount; i++)
    {
        const auto& event = sensors.beginEvents[i];

        addEvent(
            event.sensorShapeId,
            event.visitorShapeId,
            CollisionEventType::TriggerEnter
        );
    }

    for (int i = 0; i < sensors.endCount; i++)
    {
        const auto& event = sensors.endEvents[i];

        addEvent(
            event.sensorShapeId,
            event.visitorShapeId,
            CollisionEventType::TriggerExit
        );
    }

    // Remove retired shape mappings
    for (uint64_t shape : myRetiredShapes)
    {
        myShapeOwners.erase(shape);
    }

    myRetiredShapes.clear();
}




bool PhysicsSystem::SetHorizontalVelocity(
    Registry& registry,
    Entity entity,
    float x,
    float z)
{
    const auto body=GetColliderBody(registry,entity);
    if (!b3Body_IsValid(body))
    {
        return false;
    }

    if (b3Body_GetType(body) != b3_dynamicBody)
        return false;

    b3Vec3 velocity =
        b3Body_GetLinearVelocity(body);

    velocity.x = x;
    velocity.z = z;

    // Preserve Y velocity so gravity continues working.
    b3Body_SetAwake(body, true);
    b3Body_SetLinearVelocity(body, velocity);

    return true;
}

bool PhysicsSystem::SetUprightYaw(Registry& registry, Entity entity, float yawRadians)
{
    const auto body=GetColliderBody(registry,entity);
    const auto shape=GetColliderShape(registry,entity);
    auto* transform = registry.GetComponent<TransformComponent>(entity);
    if (!transform || !std::isfinite(yawRadians) || !b3Shape_IsValid(shape) || b3Shape_IsSensor(shape) ||
        !b3Body_IsValid(body) || b3Body_GetType(body) != b3_dynamicBody)
        return false;
    // Keep gravity and translation active, but prevent impacts from tipping
    // or spinning the player. Yaw is explicitly controlled by mouse input.
    auto locks = b3Body_GetMotionLocks(body);
    if (!locks.angularX || !locks.angularY || !locks.angularZ)
    {
        locks.angularX = locks.angularY = locks.angularZ = true;
        b3Body_SetMotionLocks(body, locks);
    }

    const float halfYaw = yawRadians * .5f;
    const b3Quat rotation{{0.f, std::sin(halfYaw), 0.f}, std::cos(halfYaw)};
    const auto current = b3Body_GetRotation(body);
    constexpr float epsilon = .000001f;
    if (std::abs(current.v.x - rotation.v.x) > epsilon ||
        std::abs(current.v.y - rotation.v.y) > epsilon ||
        std::abs(current.v.z - rotation.v.z) > epsilon ||
        std::abs(current.s - rotation.s) > epsilon)
    {
        // Preserve the physics body's position and velocity. Update its
        // actual rotation, not just the ECS copy that physics overwrites.
        b3Body_SetAwake(body, true);
        b3Body_SetTransform(body, b3Body_GetPosition(body), rotation);
    }
    const auto actual = b3Body_GetRotation(body);
    transform->rotation = {actual.v.x, actual.v.y, actual.v.z, actual.s};
    return true;
}

bool PhysicsSystem::TryJump(Registry& registry, Entity entity, float upwardSpeed)
{
    const auto body=GetColliderBody(registry,entity);
    const auto shape=GetColliderShape(registry,entity);
    if (!b3Shape_IsValid(shape) || b3Shape_IsSensor(shape) || !(upwardSpeed > 0.f) ||
        !std::isfinite(upwardSpeed) || !b3Body_IsValid(body) ||
        b3Body_GetType(body) != b3_dynamicBody)
        return false;
    auto velocity = b3Body_GetLinearVelocity(body);
    // No repeated jumps while the original contact is still being cleared.
    if (velocity.y > .1f) return false;

    const int capacity = b3Body_GetContactCapacity(body);
    if (capacity <= 0) return false;
    std::vector<b3ContactData> contacts(capacity);
    const int count = b3Body_GetContactData(body, contacts.data(), capacity);
    for (int i = 0; i < count; ++i)
    {
        const auto& contact = contacts[i];
        if (!b3Shape_IsValid(contact.shapeIdA) || !b3Shape_IsValid(contact.shapeIdB) ||
            b3Shape_IsSensor(contact.shapeIdA) || b3Shape_IsSensor(contact.shapeIdB))
            continue;

        // Box3D's manifold normal points from shape A toward shape B.
        // A ground contact must point upward toward the player, not toward a wall.
        const bool playerIsA = B3_ID_EQUALS(b3Shape_GetBody(contact.shapeIdA), body);
        for (int m = 0; m < contact.manifoldCount; ++m)
        {
            const auto& manifold = contact.manifolds[m];
            const float supportY = playerIsA ? -manifold.normal.y : manifold.normal.y;
            if (supportY < .65f) continue;
            for (int j = 0; j < manifold.pointCount; ++j)
            {
                if (manifold.points[j].separation > .03f) continue;
                velocity.y = upwardSpeed; // keep horizontal momentum
                b3Body_SetAwake(body, true);
                b3Body_SetLinearVelocity(body, velocity);
                return true;
            }
        }
    }
    return false;
}

bool PhysicsSystem::SetAngularVelocity(
    Registry& registry,
    Entity entity,
    b3Vec3 velocity)
{
    const auto body=GetColliderBody(registry,entity);
    if (!b3Body_IsValid(body))
    {
        return false;
    }

    if (b3Body_GetType(body) != b3_dynamicBody)
        return false;

    b3Body_SetAwake(body, true);
    b3Body_SetAngularVelocity(body, velocity);

    return true;
}

b3Counters PhysicsSystem::GetCounters() const
{
    return b3World_IsValid(myWorldId) ? b3World_GetCounters(myWorldId) : b3Counters{};
}
