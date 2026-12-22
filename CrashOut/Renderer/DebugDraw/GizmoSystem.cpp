
#include "GizmoSystem.h"
#include "DebugDraw.h"
#include <cmath>
#include "../Renderer.h"
#include "../Camera.h"
#include "../Model.h"
#include "Physics/ColliderGeometry.h"
#include <algorithm>

#include "../../Ecs/Registry.h"
#include "../../Ecs/Components.h"
#include "../../Ecs/TransformSystem.h"

using namespace DirectX;

void GizmoSystem::Init(Renderer* renderer)
{
    myRenderer = renderer;

    auto* device = renderer->GetDevice();
    auto* context = renderer->GetContext();

    myStates = std::make_unique<CommonStates>(device);

    myBatch = std::make_unique<
        PrimitiveBatch<VertexPositionColor>>(context);

    myEffect = std::make_unique<BasicEffect>(device);

    myEffect->SetVertexColorEnabled(true);
    myEffect->SetLightingEnabled(false);
    myEffect->SetWorld(XMMatrixIdentity());

    const void* shaderByteCode = nullptr;
    size_t byteCodeLength = 0;

    myEffect->GetVertexShaderBytecode(
        &shaderByteCode,
        &byteCodeLength
    );

    DX::Check(device->CreateInputLayout(
        VertexPositionColor::InputElements,
        VertexPositionColor::InputElementCount,
        shaderByteCode,
        byteCodeLength,
        myLayout.ReleaseAndGetAddressOf()
    ));
}

void GizmoSystem::RenderColliders(
    Registry& registry,
    Camera& camera)
{
    if (!enabled)
        return;

    auto* pool = registry.GetPool<BoxColliderComponent>();

    auto* standalone = registry.GetPool<StandaloneBoxColliderComponent>();
    auto* spheres=registry.GetPool<SphereColliderComponent>();
    auto* meshes=registry.GetPool<MeshColliderComponent>();
    auto* terrains=registry.GetPool<TerrainColliderComponent>();
    auto* terrainObjects=registry.GetPool<TerrainObjectComponent>();
    auto* terrainSplines=registry.GetPool<TerrainSplineComponent>();
    if (!pool && !standalone && !spheres && !meshes && !terrains && !terrainObjects && !terrainSplines)
        return;

    auto* context = myRenderer->GetContext();

    // Save existing render states.
    Microsoft::WRL::ComPtr<ID3D11DepthStencilState> oldDepth;
    Microsoft::WRL::ComPtr<ID3D11RasterizerState> oldRaster;
    Microsoft::WRL::ComPtr<ID3D11BlendState> oldBlend;

    UINT stencilRef;
    UINT sampleMask;
    float blendFactor[4];

    context->OMGetDepthStencilState(
        oldDepth.GetAddressOf(), &stencilRef
    );

    context->RSGetState(oldRaster.GetAddressOf());

    context->OMGetBlendState(
        oldBlend.GetAddressOf(), blendFactor, &sampleMask
    );

    // Setup gizmo rendering.
    context->OMSetBlendState(
        myStates->Opaque(), nullptr, 0xFFFFFFFF
    );

    context->OMSetDepthStencilState(
        showThroughWalls
        ? myStates->DepthNone()
        : myStates->DepthRead(),
        0
    );

    context->RSSetState(myStates->CullNone());

    myEffect->SetView(camera.GetView());
    myEffect->SetProjection(camera.GetProjection());
    myEffect->Apply(context);

    context->IASetInputLayout(myLayout.Get());

    myBatch->Begin();

    if (pool) for (auto& [entity, collider] : pool->data)
    {
        if (!collider.enabled || !IsEntityActive(registry, entity)) continue;
        auto* transform = registry.GetComponent<TransformComponent>(entity);
        if (!transform) continue;

        // Same scaled dimensions and offset as PhysicsSystem::CreateBoxCollider.
        const auto& scale = transform->scale;
        BoundingOrientedBox box;
        box.Extents = {
            std::abs(collider.halfExtents.x * scale.x),
            std::abs(collider.halfExtents.y * scale.y),
            std::abs(collider.halfExtents.z * scale.z)
        };
        XMVECTOR q = XMLoadFloat4(&transform->rotation);
        float lengthSq = XMVectorGetX(XMVector4LengthSq(q));
        if (!std::isfinite(lengthSq) || lengthSq < 1e-8f) continue;
        q = XMQuaternionNormalize(q);
        XMVECTOR offset = XMVectorSet(collider.localOffset.x * scale.x,
            collider.localOffset.y * scale.y, collider.localOffset.z * scale.z, 0);
        XMStoreFloat3(&box.Center, XMVectorAdd(XMLoadFloat3(&transform->position), XMVector3Rotate(offset, q)));
        XMStoreFloat4(&box.Orientation, q);

        XMVECTOR color = Colors::Lime;

        if (collider.isStatic)
            color = Colors::Cyan;

        if (collider.isSensor)
            color = Colors::Yellow;

        Draw(myBatch.get(), box, color);
    }

    if (standalone) for (const auto& [entity, collider] : standalone->data)
    {
        if (!collider.enabled || !IsEntityActive(registry, entity) || !registry.HasComponent<TransformComponent>(entity)) continue;
        const auto& h = collider.halfExtents;
        const auto& o = collider.localOffset;
        const XMMATRIX matrix = XMMatrixScaling(h.x, h.y, h.z) *
            XMMatrixTranslation(o.x, o.y, o.z) *
            CrashOut::TransformSystem::GetWorldMatrix(registry, entity);
        VertexPositionColor vertices[8];
        const XMVECTOR color = collider.isSensor ? Colors::Yellow : Colors::Cyan;
        for (int i = 0; i < 8; ++i)
        {
            XMStoreFloat3(&vertices[i].position, XMVector3TransformCoord(XMVectorSet(
                i & 1 ? 1.f : -1.f, i & 2 ? 1.f : -1.f,
                i & 4 ? 1.f : -1.f, 1.f), matrix));
            XMStoreFloat4(&vertices[i].color, color);
        }
        for (int i = 0; i < 8; ++i)
            for (int bit = 1; bit <= 4; bit <<= 1)
                if (!(i & bit)) myBatch->DrawLine(vertices[i], vertices[i | bit]);
    }

    if(spheres) for(const auto& [entity,c]:spheres->data)
    {
        if(!c.enabled || !IsEntityActive(registry,entity)) continue;
        const auto* t=registry.GetComponent<TransformComponent>(entity);
        if(!t) continue;
        BoundingSphere sphere;
        sphere.Radius=CrashOut::ColliderGeometry::SphereRadius(c.radius,t->scale);
        if(!std::isfinite(sphere.Radius) || sphere.Radius<=0) continue;
        XMStoreFloat3(&sphere.Center,XMVector3TransformCoord(XMLoadFloat3(&c.localOffset),t->GetLocalMatrix()));
        Draw(myBatch.get(),sphere,c.isSensor?Colors::Yellow:(c.isStatic?Colors::Cyan:Colors::Lime));
    }
    if(meshes) for(const auto& [entity,c]:meshes->data)
    {
        if(!c.enabled || !IsEntityActive(registry,entity)) continue;
        const auto* t=registry.GetComponent<TransformComponent>(entity);
        const auto* mesh=registry.GetComponent<MeshComponent>(entity);
        if(!t || !mesh || !mesh->model) continue;
        const auto bounds=mesh->model->GetBounds();
        BoundingOrientedBox box;
        XMStoreFloat3(&box.Center,XMVector3TransformCoord(XMLoadFloat3(&bounds.Center),t->GetLocalMatrix()));
        box.Extents={(std::max)(.01f,std::abs(bounds.Extents.x*t->scale.x)),
            (std::max)(.01f,std::abs(bounds.Extents.y*t->scale.y)),
            (std::max)(.01f,std::abs(bounds.Extents.z*t->scale.z))};
        const auto q=XMLoadFloat4(&t->rotation);
        if(XMVectorGetX(XMVector4LengthSq(q))<1e-8f) continue;
        XMStoreFloat4(&box.Orientation,XMQuaternionNormalize(q));
        // Low is this exact box, higher details show a cheap bounds preview.
        Draw(myBatch.get(),box,Colors::Cyan);
    }
    if(terrains) for(const auto& [entity,c]:terrains->data)
    {
        if(!c.enabled || !IsEntityActive(registry,entity)) continue;
        const auto* t=registry.GetComponent<TransformComponent>(entity);
        const auto* terrain=registry.GetComponent<TerrainComponent>(entity);
        if(!t || !terrain || t->scale.x<=0 || t->scale.y<=0 || t->scale.z<=0) continue;
        const auto world=t->GetLocalMatrix();
        auto vertex=[&](int x,int z) {
            VertexPositionColor result;
            XMStoreFloat3(&result.position,XMVector3TransformCoord(
                XMVectorSet(x*terrain->HeightCellSize(),terrain->Get(x,z).height+.015f,z*terrain->HeightCellSize(),1),world));
            XMStoreFloat4(&result.color,Colors::Cyan);
            return result;
        };
        // Keep preview density at four lines per chunk regardless of resolution.
        const int step=terrain->heightResolution/4;
        for(int z=0;z<=terrain->Depth();z+=step)
            for(int x=0;x<=terrain->Width();x+=step)
            {
                auto p=vertex(x,z);
                if(x<terrain->Width()) myBatch->DrawLine(p,vertex((std::min)(x+step,terrain->Width()),z));
                if(z<terrain->Depth()) myBatch->DrawLine(p,vertex(x,(std::min)(z+step,terrain->Depth())));
            }
    }
    if(terrainObjects) for(const auto& [entity,obj]:terrainObjects->data)
    {
        if(!obj.enabled || !IsEntityActive(registry,entity)) continue;
        const auto* t=registry.GetComponent<TransformComponent>(entity);
        if(!t) continue;
        const auto& scale=t->scale;
        BoundingOrientedBox box;
        box.Extents={
            (std::max)(0.01f,std::abs(obj.halfExtents.x*scale.x)),
            (std::max)(0.01f,std::abs(obj.halfExtents.y*scale.y)),
            (std::max)(0.01f,std::abs(obj.halfExtents.z*scale.z))
        };
        const auto world=CrashOut::TransformSystem::GetWorldMatrix(registry,entity);
        XMStoreFloat3(&box.Center,XMVector3TransformCoord(XMLoadFloat3(&obj.localOffset),world));
        const auto q=CrashOut::TransformSystem::GetWorldRotation(registry,entity);
        XMStoreFloat4(&box.Orientation,XMQuaternionNormalize(XMLoadFloat4(&q)));
        Draw(myBatch.get(),box,Colors::Gold);

        // Outer pad footprint preview showing blendRadius at the object's base.
        BoundingOrientedBox padBox;
        padBox.Extents={box.Extents.x+obj.blendRadius,0.02f,box.Extents.z+obj.blendRadius};
        const XMVECTOR localPad=XMVectorSet(obj.localOffset.x,obj.localOffset.y-obj.halfExtents.y+obj.heightOffset,obj.localOffset.z,1.0f);
        XMStoreFloat3(&padBox.Center,XMVector3TransformCoord(localPad,world));
        padBox.Orientation=box.Orientation;
        Draw(myBatch.get(),padBox,XMVectorSet(0.95f,0.72f,0.22f,0.8f));
    }
    if(terrainSplines) for(const auto& [entity,sp]:terrainSplines->data)
    {
        if(!sp.enabled || !IsEntityActive(registry,entity) || sp.points.size()<2) continue;
        const auto* t=registry.GetComponent<TransformComponent>(entity);
        if(!t) continue;
        const auto world=CrashOut::TransformSystem::GetWorldMatrix(registry,entity);
        const bool isClosed=(sp.mode==TerrainSplineMode::LakeCircle);
        const size_t n=sp.points.size();
        if(isClosed && n<3) continue;
        const XMVECTOR lineCol=(sp.mode==TerrainSplineMode::River)
            ? XMVectorSet(0.22f,0.78f,0.98f,1.0f)
            : ((sp.mode==TerrainSplineMode::Road)
                ? XMVectorSet(0.96f,0.74f,0.24f,1.0f)
                : ((sp.mode==TerrainSplineMode::LakeCircle)
                    ? XMVectorSet(0.16f,0.72f,0.90f,1.0f)
                    : XMVectorSet(0.92f,0.45f,0.36f,1.0f)));
        const XMVECTOR edgeCol=XMVectorScale(lineCol,0.68f);
        auto eval=[&](size_t seg,float u)->XMVECTOR
        {
            const auto& p0=isClosed?sp.points[(seg+n-1)%n]:sp.points[seg==0?0:seg-1];
            const auto& p1=sp.points[seg%n];
            const auto& p2=isClosed?sp.points[(seg+1)%n]:sp.points[seg+1];
            const auto& p3=isClosed?sp.points[(seg+2)%n]:sp.points[(seg+2<n)?seg+2:n-1];
            const float u2=u*u, u3=u2*u;
            auto f=[&](float a,float b,float c,float d){return 0.5f*((2*b)+(-a+c)*u+(2*a-5*b+4*c-d)*u2+(-a+3*b-3*c+d)*u3);};
            return XMVector3TransformCoord(XMVectorSet(f(p0.x,p1.x,p2.x,p3.x),f(p0.y,p1.y,p2.y,p3.y)+0.08f,f(p0.z,p1.z,p2.z,p3.z),1.0f),world);
        };
        const float halfW=(std::max)(0.25f,sp.width*0.5f);
        constexpr int kSteps=12;
        const size_t segCount=isClosed?n:(n-1);
        XMVECTOR prev=eval(0,0.0f);
        for(size_t seg=0;seg<segCount;++seg)
        {
            for(int s=1;s<=kSteps;++s)
            {
                const XMVECTOR cur=eval(seg,static_cast<float>(s)/static_cast<float>(kSteps));
                VertexPositionColor a{}, b{};
                XMStoreFloat3(&a.position,prev); XMStoreFloat4(&a.color,lineCol);
                XMStoreFloat3(&b.position,cur);  XMStoreFloat4(&b.color,lineCol);
                myBatch->DrawLine(a,b);
                if(!isClosed)
                {
                    const XMVECTOR tangent=XMVector3Normalize(XMVectorSet(XMVectorGetX(cur-prev),0.0f,XMVectorGetZ(cur-prev),0.0f));
                    const XMVECTOR side=XMVectorScale(XMVectorSet(-XMVectorGetZ(tangent),0.0f,XMVectorGetX(tangent),0.0f),halfW);
                    VertexPositionColor la{},lb{},ra{},rb{};
                    XMStoreFloat3(&la.position,prev-side); XMStoreFloat4(&la.color,edgeCol);
                    XMStoreFloat3(&lb.position,cur-side);  XMStoreFloat4(&lb.color,edgeCol);
                    XMStoreFloat3(&ra.position,prev+side); XMStoreFloat4(&ra.color,edgeCol);
                    XMStoreFloat3(&rb.position,cur+side);  XMStoreFloat4(&rb.color,edgeCol);
                    myBatch->DrawLine(la,lb);
                    myBatch->DrawLine(ra,rb);
                }
                prev=cur;
            }
        }
        // Draw small cross markers at each control point.
        for(const auto& pt:sp.points)
        {
            const XMVECTOR wp=XMVector3TransformCoord(XMVectorSet(pt.x,pt.y+0.12f,pt.z,1.0f),world);
            const float m=0.45f;
            VertexPositionColor a{},b{};
            XMStoreFloat4(&a.color,Colors::White); XMStoreFloat4(&b.color,Colors::White);
            XMStoreFloat3(&a.position,wp-XMVectorSet(m,0,0,0)); XMStoreFloat3(&b.position,wp+XMVectorSet(m,0,0,0)); myBatch->DrawLine(a,b);
            XMStoreFloat3(&a.position,wp-XMVectorSet(0,m,0,0)); XMStoreFloat3(&b.position,wp+XMVectorSet(0,m,0,0)); myBatch->DrawLine(a,b);
            XMStoreFloat3(&a.position,wp-XMVectorSet(0,0,m,0)); XMStoreFloat3(&b.position,wp+XMVectorSet(0,0,m,0)); myBatch->DrawLine(a,b);
        }
    }

    myBatch->End();

    // Restore previous render states.
    context->OMSetDepthStencilState(
        oldDepth.Get(), stencilRef
    );

    context->RSSetState(oldRaster.Get());

    context->OMSetBlendState(
        oldBlend.Get(), blendFactor, sampleMask
    );
}
