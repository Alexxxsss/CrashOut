#include "TestSupport.h"
#include "Scene/Scene.h"
#include "Scene/SceneSerializer.h"
#include "Resources/ResourceManager.h"
#include "Renderer/Renderer.h"
#include <cmath>
#include <iostream>

int main()
{
    try
    {
        CrashOut::Scene scene;
        auto& r=scene.GetRegistry();
        auto& physics=scene.GetPhysics();
        const auto ground=scene.CreateEntity("Terrain");
        auto& terrain=r.AddComponent<TerrainComponent>(ground);
        terrain.chunksX=terrain.chunksZ=1;
        r.AddComponent<TerrainColliderComponent>(ground);
        const auto ball=scene.CreateEntity("Sphere");
        auto& t=*r.GetComponent<TransformComponent>(ball);
        t.position={4.2f,5.f,4.3f};
        auto& sphere=r.AddComponent<SphereColliderComponent>(ball);
        sphere.radius=.5f; sphere.restitution=0;
        const auto meshObject=scene.CreateEntity("Mesh (pending model)");
        r.AddComponent<MeshColliderComponent>(meshObject).detail=MeshColliderDetail::Medium;
        CHECK(!scene.SetParent(ball,ground,false));
        physics.EnsureBodies(r);
        const auto terrainShape=physics.GetColliderShape(r,ground);
        const auto ballShape=physics.GetColliderShape(r,ball);
        CHECK(b3Shape_IsValid(terrainShape) && b3Shape_GetType(terrainShape)==b3_heightShape);
        CHECK(b3Shape_IsValid(ballShape) && b3Shape_GetType(ballShape)==b3_sphereShape);
        CHECK(!b3Shape_IsValid(physics.GetColliderShape(r,meshObject)));
        physics.EnsureBodies(r);
        CHECK(B3_ID_EQUALS(terrainShape,physics.GetColliderShape(r,ground)));
        CHECK(B3_ID_EQUALS(ballShape,physics.GetColliderShape(r,ball)));
        bool collided=false;
        for(int i=0;i<240;++i)
        {
            physics.UpdateTransforms(r);
            for(const auto& event:physics.GetCollisionEvents())
                if(event.type==CollisionEventType::Begin &&
                    ((event.entityA==ball && event.entityB==ground) || (event.entityA==ground && event.entityB==ball)))
                    collided=true;
        }
        CHECK(collided);
        CHECK(t.position.y>.45f && t.position.y<.6f);
        CHECK(physics.SetHorizontalVelocity(r,ball,1,0));
        CHECK(physics.SetAngularVelocity(r,ball,{0,1,0}));

        // Edited heightfield rebuilds only on a geometry revision. Old body/borrowed data are retired.
        terrain.samples[5*CrashOut::TerrainStride+5].height=2.f;
        ++terrain.chunkVersions[0];
        physics.EnsureBodies(r);
        CHECK(!b3Shape_IsValid(terrainShape));
        const auto updated=physics.GetColliderShape(r,ground);
        CHECK(b3Shape_IsValid(updated));
        physics.EnsureBodies(r);
        CHECK(B3_ID_EQUALS(updated,physics.GetColliderShape(r,ground)));
        sphere.radius=.75f;
        physics.EnsureBodies(r);
        CHECK(!b3Shape_IsValid(ballShape));
        CHECK(std::abs(b3Shape_GetSphere(physics.GetColliderShape(r,ball)).radius-.75f)<.001f);

        // Serialized, cloned and pasted settings contain no live physics IDs.
        Renderer renderer;
        ResourceManager resources(renderer);
        auto loaded=CrashOut::SceneSerializer::RestoreSnapshot(CrashOut::SceneSerializer::Snapshot(scene),resources);
        CHECK(loaded->GetRegistry().GetComponent<SphereColliderComponent>(ball)->radius==.75f);
        CHECK(loaded->GetRegistry().GetComponent<MeshColliderComponent>(meshObject)->detail==MeshColliderDetail::Medium);
        CHECK(loaded->GetRegistry().HasComponent<TerrainColliderComponent>(ground));
        CHECK(!b3Body_IsValid(loaded->GetPhysics().GetColliderBody(loaded->GetRegistry(),ball)));
        auto pasted=CrashOut::SceneSerializer::PasteSubtree(scene,CrashOut::SceneSerializer::CopySubtree(scene,ball),resources);
        CHECK(r.GetComponent<SphereColliderComponent>(pasted)->radius==.75f);
        CHECK(!b3Body_IsValid(physics.GetColliderBody(r,pasted)));

        auto active=physics.GetColliderBody(r,ball);
        CHECK(r.RemoveComponent<SphereColliderComponent>(ball));
        CHECK(!b3Body_IsValid(active));
        CHECK(r.RemoveComponent<TerrainComponent>(ground));
        CHECK(!b3Shape_IsValid(updated));
        physics.EnsureBodies(r); // collider without a source is harmless
        CHECK(!b3Shape_IsValid(physics.GetColliderShape(r,ground)));
        return 0;
    }
    catch(const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
