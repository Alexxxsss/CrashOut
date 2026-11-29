#include "TestSupport.h"
#include "Physics/PhysicsSystem.h"
#include "Ecs/Components.h"
#include "Ecs/TransformSystem.h"
#include <cmath>
#include <iostream>
#include <string>

// No Application or DirectX window needed.
struct PhysicsFixture
{
    PhysicsSystem physics; // Declare before registry so it outlives it.
    Registry registry;

    PhysicsFixture()
    {
        // Destroy physics body when a collider is removed.
        registry.SetOnRemove<BoxColliderComponent>(
            [this](Entity entity, BoxColliderComponent& collider)
            {
                physics.DestroyBoxCollider(collider);
            }
        );

        registry.SetOnRemove<StandaloneBoxColliderComponent>(
            [this](Entity entity, StandaloneBoxColliderComponent&)
            {
                physics.DestroyStandaloneBoxCollider(entity);
            });

        // If a transform is removed, remove its collider too.
        registry.SetOnRemove<TransformComponent>(
            [this](Entity entity, TransformComponent&)
            {
                registry.RemoveComponent<BoxColliderComponent>(
                    entity
                );
                registry.RemoveComponent<StandaloneBoxColliderComponent>(entity);
            }
        );
    }

    Entity CreateBox()
    {
        Entity e = registry.CreateEntity();
        auto& transform = registry.AddComponent<TransformComponent>(e);
        transform.position = { 0.0f, 4.0f, 0.0f };
        registry.AddComponent<BoxColliderComponent>(e);

        // Works with either PrepareBodies (original) or EnsureBodies (Part 2).
        physics.UpdateTransforms(registry, 1.0f / 60.0f);
        auto* collider = registry.GetComponent<BoxColliderComponent>(e);
        CHECK(collider != nullptr);
        CHECK(collider->isInitialized);
        CHECK(b3Body_IsValid(collider->bodyId));
        CHECK(b3Shape_IsValid(collider->shapeId));
        return e;
    }
};

void TestDestroyEntity()
{
    PhysicsFixture fixture;
    Entity e = fixture.CreateBox();
    auto* collider = fixture.registry.GetComponent<BoxColliderComponent>(e);
    b3BodyId oldBody = collider->bodyId;
    b3ShapeId oldShape = collider->shapeId;

    fixture.registry.DestroyEntity(e);
    CHECK(!fixture.registry.HasEntity(e));
    CHECK(!b3Body_IsValid(oldBody));
    CHECK(!b3Shape_IsValid(oldShape));
    fixture.registry.DestroyEntity(e); // Idempotent.
}

void TestRemoveComponents()
{
    PhysicsFixture fixture;
    Entity a = fixture.CreateBox();
    b3BodyId bodyA = fixture.registry.GetComponent<BoxColliderComponent>(a)->bodyId;

    CHECK(fixture.registry.RemoveComponent<BoxColliderComponent>(a));
    CHECK(!b3Body_IsValid(bodyA));
    CHECK(fixture.registry.HasComponent<TransformComponent>(a));
    CHECK(!fixture.registry.HasComponent<BoxColliderComponent>(a));

    Entity b = fixture.CreateBox();
    b3BodyId bodyB = fixture.registry.GetComponent<BoxColliderComponent>(b)->bodyId;
    CHECK(fixture.registry.RemoveComponent<TransformComponent>(b));
    CHECK(!fixture.registry.HasComponent<BoxColliderComponent>(b));
    CHECK(!b3Body_IsValid(bodyB));
}

void TestStress()
{
    PhysicsFixture fixture;
    for (int i = 0; i < 200; ++i)
    {
        Entity e = fixture.CreateBox();
        b3BodyId oldBody = fixture.registry.GetComponent<BoxColliderComponent>(e)->bodyId;
        fixture.registry.DestroyEntity(e);
        CHECK(!fixture.registry.HasEntity(e));
        CHECK(!b3Body_IsValid(oldBody));
    }
}

void TestStandaloneChild()
{
    PhysicsFixture fixture;
    auto& r = fixture.registry;
    Entity parent = r.CreateEntity();
    auto& parentT = r.AddComponent<TransformComponent>(parent);
    parentT.position = {10, 0, 0};
    parentT.scale = {2, 1, 1};
    Entity child = r.CreateEntity();
    auto& childT = r.AddComponent<TransformComponent>(child);
    childT.position = {1, 0, 0};
    r.AddComponent<RelationshipComponent>(child).parent = parent;
    auto& collider = r.AddComponent<StandaloneBoxColliderComponent>(child);
    collider.halfExtents = {1, 0.5f, 2};
    collider.localOffset = {0.5f, 0, 0};

    // Initialize before any legacy collider exists.
    fixture.physics.EnsureBodies(r);
    Entity falling = r.CreateEntity();
    r.AddComponent<TransformComponent>(falling).position = {13, 4, 0};
    r.AddComponent<BoxColliderComponent>(falling);
    bool collided = false;
    for (int i = 0; i < 180; ++i)
    {
        fixture.physics.UpdateTransforms(r);
        for (auto event : fixture.physics.GetCollisionEvents())
            if (event.type == CollisionEventType::Begin &&
                ((event.entityA == child && event.entityB == falling) ||
                 (event.entityB == child && event.entityA == falling)))
                collided = true;
    }
    CHECK(collided);
    CHECK(r.GetComponent<TransformComponent>(falling)->position.y > 0.8f);
    CHECK(childT.position.x == 1 && childT.position.y == 0);
    CHECK(parentT.position.x == 10);
    CHECK(!fixture.physics.SetHorizontalVelocity(r, child, 1, 1));

    // A moved parent moves the collider. Drop a new box at its new position.
    parentT.position.x = 20;
    Entity second = r.CreateEntity();
    r.AddComponent<TransformComponent>(second).position = {23, 4, 0};
    r.AddComponent<BoxColliderComponent>(second);
    collided = false;
    for (int i = 0; i < 180; ++i)
    {
        fixture.physics.UpdateTransforms(r);
        for (auto event : fixture.physics.GetCollisionEvents())
            if (event.type == CollisionEventType::Begin &&
                ((event.entityA == child && event.entityB == second) ||
                 (event.entityB == child && event.entityA == second)))
                collided = true;
    }
    CHECK(collided);
    CHECK(r.GetComponent<TransformComponent>(second)->position.y > 0.8f);
    CHECK(r.RemoveComponent<StandaloneBoxColliderComponent>(child));
    CHECK(r.HasComponent<TransformComponent>(child));
}

void TestCompoundChild()
{
    PhysicsFixture fixture;
    auto& r = fixture.registry;
    Entity parent = fixture.CreateBox();
    auto body = r.GetComponent<BoxColliderComponent>(parent)->bodyId;
    const float mass = b3Body_GetMass(body);
    Entity child = r.CreateEntity();
    auto& transform = r.AddComponent<TransformComponent>(child);
    transform.position = {2, 0, 0};
    r.AddComponent<RelationshipComponent>(child).parent = parent;
    auto& collider = r.AddComponent<StandaloneBoxColliderComponent>(child);
    fixture.physics.EnsureBodies(r);
    CHECK(b3Body_GetShapeCount(body) == 2);
    CHECK(std::abs(b3Body_GetMass(body) - mass) < 0.0001f);
    b3ShapeId shapes[2];
    CHECK(b3Body_GetShapes(body, shapes, 2) == 2);
    auto mainShape = r.GetComponent<BoxColliderComponent>(parent)->shapeId;
    auto extra = b3StoreShapeId(shapes[0]) == b3StoreShapeId(mainShape) ? shapes[1] : shapes[0];
    const auto* hull = b3Shape_GetHull(extra);
    CHECK(hull != nullptr);
    // The parent falls, but the child keeps its local transform and shape ID.
    for (int i = 0; i < 10; ++i) fixture.physics.UpdateTransforms(r);
    CHECK(transform.position.x == 2 && transform.position.y == 0);
    CHECK(b3Shape_IsValid(extra));
    collider.halfExtents = {1, 1, 1};
    fixture.physics.EnsureBodies(r);
    CHECK(b3Shape_IsValid(extra));
    CHECK(b3Body_GetShapeCount(body) == 2);
    collider.isSensor = true;
    fixture.physics.EnsureBodies(r);
    CHECK(b3Body_GetShapeCount(body) == 2);
    CHECK(b3Body_GetShapes(body, shapes, 2) == 2);
    extra = b3StoreShapeId(shapes[0]) == b3StoreShapeId(mainShape) ? shapes[1] : shapes[0];
    CHECK(b3Shape_IsSensor(extra));
    CHECK(r.RemoveComponent<TransformComponent>(child));
    CHECK(!r.HasComponent<StandaloneBoxColliderComponent>(child));
    CHECK(b3Body_IsValid(body));
    CHECK(b3Body_GetShapeCount(body) == 1);
    CHECK(!b3Shape_IsValid(extra));
}

int main(int argc, char** argv)
{
    try
    {
        CHECK(argc == 2);
        std::string which = argv[1];
        if (which == "destroy-entity") TestDestroyEntity();
        else if (which == "remove-components") TestRemoveComponents();
        else if (which == "stress") TestStress();
        else if (which == "standalone-child") TestStandaloneChild();
        else if (which == "compound-child") TestCompoundChild();
        else throw std::runtime_error("Unknown physics test: " + which);
        std::cout << "PASS: " << which << '\n';
        return 0;
    }
    catch (const std::exception& ex)
    {
        std::cerr << "FAIL: " << ex.what() << '\n';
        return 1;
    }
}
