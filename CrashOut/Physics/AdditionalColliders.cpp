#include "PhysicsSystem.h"
#include "ColliderGeometry.h"
#include "Renderer/Model.h"
#include "Ecs/Components.h"
#include "Ecs/TransformSystem.h"
#include <algorithm>
#include <cmath>

using namespace DirectX;
namespace Geometry = CrashOut::ColliderGeometry;
namespace
{
    bool Finite(const XMFLOAT3& v)
    {
        return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
    }
    bool ValidTransform(const TransformComponent& t)
    {
        if(!Finite(t.position) || !Finite(t.scale) || t.scale.x==0 || t.scale.y==0 || t.scale.z==0) return false;
        const auto q=XMLoadFloat4(&t.rotation);
        const float length=XMVectorGetX(XMVector4LengthSq(q));
        return std::isfinite(length) && length>1e-8f;
    }
    b3Quat BodyRotation(const TransformComponent& t)
    {
        XMFLOAT4 q;
        XMStoreFloat4(&q,XMQuaternionNormalize(XMLoadFloat4(&t.rotation)));
        return {{q.x,q.y,q.z},q.w};
    }
    b3Pos BodyPosition(const TransformComponent& t)
    {
        return {t.position.x,t.position.y,t.position.z};
    }
    bool ValidMaterial(float friction,float restitution)
    {
        return std::isfinite(friction) && friction>=0 && std::isfinite(restitution) && restitution>=0 && restitution<=1;
    }
    void WakeContacts(b3BodyId body)
    {
        if(!b3Body_IsValid(body) || b3Body_GetType(body)!=b3_staticBody) return;
        const int capacity=b3Body_GetContactCapacity(body);
        if(capacity<=0) return;
        std::vector<b3ContactData> contacts(capacity);
        const int count=b3Body_GetContactData(body,contacts.data(),capacity);
        for(int i=0;i<count;++i)
        {
            const auto& c=contacts[i];
            if(!b3Shape_IsValid(c.shapeIdA) || !b3Shape_IsValid(c.shapeIdB)) continue;
            const auto a=b3Shape_GetBody(c.shapeIdA),b=b3Shape_GetBody(c.shapeIdB);
            auto other=B3_ID_EQUALS(a,body)?b:a;
            if(b3Body_IsValid(other) && b3Body_GetType(other)==b3_dynamicBody) b3Body_SetAwake(other,true);
        }
    }
    void SyncStatic(b3BodyId body,const TransformComponent& t)
    {
        if(!b3Body_IsValid(body) || b3Body_GetType(body)!=b3_staticBody) return;
        const auto p=BodyPosition(t), old=b3Body_GetPosition(body);
        const auto q=BodyRotation(t), before=b3Body_GetRotation(body);
        constexpr float eps=0.00001f;
        if(std::abs(p.x-old.x)>eps || std::abs(p.y-old.y)>eps || std::abs(p.z-old.z)>eps ||
            std::abs(q.v.x-before.v.x)>eps || std::abs(q.v.y-before.v.y)>eps ||
            std::abs(q.v.z-before.v.z)>eps || std::abs(q.s-before.s)>eps)
        {
            WakeContacts(body);
            b3Body_SetTransform(body,p,q);
        }
    }
}

b3BodyId PhysicsSystem::GetColliderBody(const Registry& registry,Entity entity) const
{
    if(const auto* box=registry.GetComponent<BoxColliderComponent>(entity); box && b3Body_IsValid(box->bodyId))
        return box->bodyId;
    auto it=myAdditionalColliders.find(entity);
    return it!=myAdditionalColliders.end()?it->second.bodyId:b3_nullBodyId;
}

b3ShapeId PhysicsSystem::GetColliderShape(const Registry& registry,Entity entity) const
{
    if(const auto* box=registry.GetComponent<BoxColliderComponent>(entity); box && b3Shape_IsValid(box->shapeId))
        return box->shapeId;
    auto it=myAdditionalColliders.find(entity);
    return it!=myAdditionalColliders.end()?it->second.shapeId:b3_nullShapeId;
}

void PhysicsSystem::DestroyAdditionalCollider(Entity entity)
{
    auto it=myAdditionalColliders.find(entity);
    if(it==myAdditionalColliders.end()) return;
    auto& state=it->second;
    if(b3StoreShapeId(state.shapeId)!=b3StoreShapeId(b3_nullShapeId))
        myRetiredShapes.push_back(b3StoreShapeId(state.shapeId));
    if(b3Body_IsValid(state.bodyId))
    {
        WakeContacts(state.bodyId);
        b3DestroyBody(state.bodyId);
    }
    // Erasing releases native mesh/heightfield memory only after body destruction.
    myAdditionalColliders.erase(it);
}

void PhysicsSystem::EnsureAdditionalColliders(Registry& registry)
{
    // Handle direct Registry removals as well as Scene's immediate callbacks.
    for(auto it=myAdditionalColliders.begin();it!=myAdditionalColliders.end();)
    {
        const auto id=it->first;
        const auto kind=it++->second.kind;
        bool activeAndEnabled=IsEntityActive(registry,id);
        bool present=false;
        if(kind==ColliderKind::Sphere)
        {
            const auto* c=registry.GetComponent<SphereColliderComponent>(id);
            present=c!=nullptr; activeAndEnabled=activeAndEnabled && c && c->enabled;
        }
        else if(kind==ColliderKind::Mesh)
        {
            const auto* c=registry.GetComponent<MeshColliderComponent>(id);
            present=c!=nullptr; activeAndEnabled=activeAndEnabled && c && c->enabled;
        }
        else
        {
            const auto* c=registry.GetComponent<TerrainColliderComponent>(id);
            present=c!=nullptr; activeAndEnabled=activeAndEnabled && c && c->enabled;
        }
        if(!present || !activeAndEnabled || !registry.HasComponent<TransformComponent>(id) ||
            PrimaryColliderCount(registry,id)!=1 || CrashOut::TransformSystem::GetParent(registry,id)!=0)
            DestroyAdditionalCollider(id);
    }
    if(auto* pool=registry.GetPool<SphereColliderComponent>())
        for(const auto& [id,c]:pool->data) EnsureAdditionalCollider(registry,id,ColliderKind::Sphere);
    if(auto* pool=registry.GetPool<MeshColliderComponent>())
        for(const auto& [id,c]:pool->data) EnsureAdditionalCollider(registry,id,ColliderKind::Mesh);
    if(auto* pool=registry.GetPool<TerrainColliderComponent>())
        for(const auto& [id,c]:pool->data) EnsureAdditionalCollider(registry,id,ColliderKind::Terrain);
}

void PhysicsSystem::EnsureAdditionalCollider(Registry& registry,Entity entity,ColliderKind kind)
{
    const auto* t=registry.GetComponent<TransformComponent>(entity);
    if(!IsEntityActive(registry,entity) || !t || !ValidTransform(*t) || PrimaryColliderCount(registry,entity)!=1 ||
        CrashOut::TransformSystem::GetParent(registry,entity)!=0)
    { DestroyAdditionalCollider(entity); return; }

    std::array<float,12> key{};
    key[0]=t->scale.x; key[1]=t->scale.y; key[2]=t->scale.z;
    std::shared_ptr<Model> model;
    const TerrainComponent* terrain=nullptr;
    const SphereColliderComponent* sphere=nullptr;
    MeshColliderDetail detail=MeshColliderDetail::Low;
    bool staticBody=true, sensor=false;
    float density=0,friction=0,restitution=0;
    if(kind==ColliderKind::Sphere)
    {
        sphere=registry.GetComponent<SphereColliderComponent>(entity);
        if(!sphere || !sphere->enabled) { DestroyAdditionalCollider(entity); return; }
        staticBody=sphere->isStatic; sensor=sphere->isSensor;
        friction=sphere->friction; restitution=sphere->restitution;
        density=staticBody?0:sphere->density;
        key[5]=sphere->radius; key[6]=sphere->localOffset.x;
        key[7]=sphere->localOffset.y; key[8]=sphere->localOffset.z;
        key[9]=sphere->density; key[10]=float(staticBody); key[11]=float(sensor);
        const float r=Geometry::SphereRadius(sphere->radius,t->scale);
        if(!std::isfinite(r) || r<=0 || !Finite(sphere->localOffset) ||
            !std::isfinite(sphere->localOffset.x*t->scale.x) ||
            !std::isfinite(sphere->localOffset.y*t->scale.y) ||
            !std::isfinite(sphere->localOffset.z*t->scale.z) ||
            (!staticBody && (!std::isfinite(density) || density<=0)))
        { DestroyAdditionalCollider(entity); return; }
    }
    else if(kind==ColliderKind::Mesh)
    {
        const auto* c=registry.GetComponent<MeshColliderComponent>(entity);
        const auto* mesh=registry.GetComponent<MeshComponent>(entity);
        if(!c || !c->enabled || !mesh || !mesh->model || mesh->model->GetCollisionVertices().empty())
        { DestroyAdditionalCollider(entity); return; }
        model=mesh->model; detail=c->detail;
        if(detail!=MeshColliderDetail::Low && detail!=MeshColliderDetail::Medium && detail!=MeshColliderDetail::High)
        { DestroyAdditionalCollider(entity); return; }
        const auto bounds=model->GetBounds();
        if(!Finite(bounds.Center) || !Finite(bounds.Extents) ||
            !std::isfinite(bounds.Center.x*t->scale.x) || !std::isfinite(bounds.Center.y*t->scale.y) ||
            !std::isfinite(bounds.Center.z*t->scale.z) || !std::isfinite(bounds.Extents.x*t->scale.x) ||
            !std::isfinite(bounds.Extents.y*t->scale.y) || !std::isfinite(bounds.Extents.z*t->scale.z))
        { DestroyAdditionalCollider(entity); return; }
        key[5]=static_cast<float>(detail);
        friction=c->friction; restitution=c->restitution;
    }
    else
    {
        const auto* c=registry.GetComponent<TerrainColliderComponent>(entity);
        terrain=registry.GetComponent<TerrainComponent>(entity);
        if(!c || !c->enabled || !terrain || t->scale.x<=0 || t->scale.y<=0 || t->scale.z<=0)
        { DestroyAdditionalCollider(entity); return; }
        key[5]=float(terrain->chunksX); key[6]=float(terrain->chunksZ); key[7]=terrain->HeightCellSize(); key[8]=float(terrain->heightResolution);
        friction=c->friction; restitution=c->restitution;
    }
    key[3]=friction; key[4]=restitution;
    if(!ValidMaterial(friction,restitution) ||
        !std::all_of(key.begin(),key.end(),[](float v){return std::isfinite(v);}))
    { DestroyAdditionalCollider(entity); return; }

    auto found=myAdditionalColliders.find(entity);
    b3Vec3 linear{},angular{};
    bool preserveVelocity=false;
    if(found!=myAdditionalColliders.end())
    {
        const auto& old=found->second;
        if(old.kind==kind && old.key==key && old.model==model &&
            (!terrain || (old.terrainRevision==terrain->geometryRevision && old.terrainVersions==terrain->chunkVersions)) &&
            (old.geometryFailed || (b3Body_IsValid(old.bodyId) && b3Shape_IsValid(old.shapeId))))
        {
            if(!old.geometryFailed) SyncStatic(old.bodyId,*t);
            return; // No geometry baking or allocations on unchanged physics ticks.
        }
        if(!staticBody && b3Body_IsValid(old.bodyId) && b3Body_GetType(old.bodyId)==b3_dynamicBody)
        {
            preserveVelocity=true;
            linear=b3Body_GetLinearVelocity(old.bodyId);
            angular=b3Body_GetAngularVelocity(old.bodyId);
        }
        DestroyAdditionalCollider(entity);
    }

    auto& state=myAdditionalColliders.try_emplace(entity).first->second;
    state.kind=kind; state.key=key; state.model=model;
    try
    {
        if(terrain)
        {
            state.height=Geometry::TerrainHeightField(*terrain,t->scale);
            state.terrainRevision=terrain->geometryRevision;
            state.terrainVersions=terrain->chunkVersions;
            if(!state.height) { state.geometryFailed=true; return; }
        }
        else if(model && detail==MeshColliderDetail::High)
        {
            state.mesh=Geometry::TriangleMesh(model->GetCollisionVertices(),model->GetCollisionIndices(),t->scale);
            if(!state.mesh) { state.geometryFailed=true; return; }
        }

        b3BodyDef bodyDef=b3DefaultBodyDef();
        bodyDef.type=staticBody?b3_staticBody:b3_dynamicBody;
        bodyDef.position=BodyPosition(*t); bodyDef.rotation=BodyRotation(*t);
        state.bodyId=b3CreateBody(myWorldId,&bodyDef);
        if(!b3Body_IsValid(state.bodyId)) { DestroyAdditionalCollider(entity); return; }

        b3ShapeDef def=b3DefaultShapeDef();
        def.baseMaterial.friction=friction; def.baseMaterial.restitution=restitution;
        def.density=density; def.isSensor=sensor;
        def.enableContactEvents=true; def.enableSensorEvents=true;
        def.invokeContactCreation=true;
        if(sphere)
        {
            const b3Sphere shape{{sphere->localOffset.x*t->scale.x,
                sphere->localOffset.y*t->scale.y,sphere->localOffset.z*t->scale.z},
                Geometry::SphereRadius(sphere->radius,t->scale)};
            state.shapeId=b3CreateSphereShape(state.bodyId,&def,&shape);
        }
        else if(state.height)
            state.shapeId=b3CreateHeightFieldShape(state.bodyId,&def,state.height.get());
        else if(state.mesh)
            state.shapeId=b3CreateMeshShape(state.bodyId,&def,state.mesh.get(),{1,1,1});
        else
        {
            // Low is exactly one box. Medium is one bounded-size convex hull;
            // flat or otherwise non-hullable models fall back to the thin box.
            if(detail==MeshColliderDetail::Medium)
            {
                auto hull=Geometry::SimplifiedHull(model->GetCollisionVertices(),t->scale);
                if(hull) state.shapeId=b3CreateHullShape(state.bodyId,&def,hull.get());
            }
            if(!b3Shape_IsValid(state.shapeId))
            {
                auto hull=Geometry::BoundsHull(model->GetBounds(),t->scale);
                state.shapeId=b3CreateHullShape(state.bodyId,&def,&hull.base);
            }
        }
        if(!b3Shape_IsValid(state.shapeId))
        { DestroyAdditionalCollider(entity); return; }
        myShapeOwners[b3StoreShapeId(state.shapeId)]=entity;
        if(preserveVelocity)
        {
            b3Body_SetLinearVelocity(state.bodyId,linear);
            b3Body_SetAngularVelocity(state.bodyId,angular);
        }
    }
    catch(...)
    {
        DestroyAdditionalCollider(entity);
        throw;
    }
}
