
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
    if (!pool && !standalone && !spheres && !meshes && !terrains)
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
        if (!registry.HasComponent<TransformComponent>(entity)) continue;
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
