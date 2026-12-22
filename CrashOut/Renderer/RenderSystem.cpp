#include "Core/Profiler.h"
#include "RenderSystem.h"
#include "RenderVisibility.h"

#include "Camera.h"
#include "Shader.h"
#include "Model.h"
#include "Material.h"
#include "LightingSystem.h"
#include "ShadowSystem.h"

#include "../Ecs/Registry.h"
#include "../Ecs/Components.h"
#include "Ecs/TransformSystem.h"
#include "Animation/AnimationSystem.h"
#include <DirectXMath.h>
#include "DXError.h"
#include <algorithm>
#include <vector>

using namespace DirectX;

void RenderSystem::Render(
    Registry& aRegistry,
    Camera& aCamera,
    Shader& aShader,
    Material& aDefaultMaterial,
    LightingSystem& aLightingSystem,
    ShadowSystem& aShadowSystem, ResourceManager* resources)
{
    XMMATRIX view = aCamera.GetView();
    XMMATRIX projection = aCamera.GetProjection();

    XMMATRIX viewProjection = view * projection;

    auto* meshPool = aRegistry.GetPool<MeshComponent>();

    auto cameraWorld = XMMatrixInverse(nullptr,view);
    XMFLOAT3 eye;
    XMStoreFloat3(&eye,cameraWorld.r[3]);
    BoundingFrustum frustum;
    BoundingFrustum::CreateFromMatrix(frustum, projection);
    auto terrain = resources ? myTerrainSystem.Prepare(aRegistry,*resources,eye,view,frustum) :
        std::vector<CrashOut::TerrainDraw>{};
    auto waterDraws = resources ? myTerrainSystem.PrepareWater(aRegistry,*resources,eye,view,frustum) :
        std::vector<CrashOut::TerrainWaterDraw>{};

    {
        CrashOut::Profiler::Scope timing(CrashOut::Profiler::Stage::Shadows);
        aShadowSystem.RenderDepth(aRegistry,terrain,&aCamera); // First pass: write sun depth map.
    }

    aLightingSystem.UpdateAndBind(aRegistry); // PS b1: colors/intensity.
    aShadowSystem.BindForLighting();          // PS b2/t1/s1: sun shadows.

    auto* context = aDefaultMaterial.GetContext();
    Microsoft::WRL::ComPtr<ID3D11RasterizerState> oldRaster;
    context->RSGetState(oldRaster.GetAddressOf());
    if (!myCutoutRaster || myCutoutRasterSource.Get()!=oldRaster.Get())
    {
        D3D11_RASTERIZER_DESC desc{};
        desc.FillMode=D3D11_FILL_SOLID;
        desc.DepthClipEnable=TRUE;
        if(oldRaster) oldRaster->GetDesc(&desc);
        desc.CullMode=D3D11_CULL_NONE;
        Microsoft::WRL::ComPtr<ID3D11Device> device;
        context->GetDevice(device.GetAddressOf());
        DX::Check(device->CreateRasterizerState(&desc,myCutoutRaster.ReleaseAndGetAddressOf()));
        myCutoutRasterSource=oldRaster;
    }
    struct DrawItem { Entity entity; MeshComponent* mesh; Material* material; size_t part; XMFLOAT4X4 world; float z; };
    std::vector<DrawItem> opaque, transparent;
    std::size_t culled = 0, skipped = 0;
    if (meshPool) for (auto& [entity, mesh] : meshPool->data)
    {
        if (!mesh.enabled || !IsEntityActive(aRegistry, entity) || !mesh.model || !aRegistry.GetComponent<TransformComponent>(entity))
        {
            ++skipped;
            continue;
        }
        auto* component = aRegistry.GetComponent<MaterialComponent>(entity);
        bool custom=false;
        for(size_t part=0;part<mesh.model->GetParts().size();++part)
            if(auto* material=mesh.model->ResolveMaterial(part,component); material && material->customShader) custom=true;
        XMMATRIX world = CrashOut::TransformSystem::GetWorldMatrix(aRegistry, entity);
        // Bind-pose bounds cannot safely reject animated vertices or a custom
        // vertex shader that displaces them. Keep those meshes on the old path.
        // This is the camera pass only: off-screen shadow casters still render.
        if (!mesh.model->HasSkeleton() && !custom &&
            !CrashOut::IsStaticMeshVisible(frustum, mesh.model->GetBounds(), world * view))
        {
            ++culled;
            continue;
        }
        for(size_t part=0;part<mesh.model->GetParts().size();++part)
        {
            auto* material=mesh.model->ResolveMaterial(part,component);
            if(!material) material=&aDefaultMaterial;
            const auto center=XMLoadFloat3(&mesh.model->GetParts()[part].center);
            DrawItem item{entity,&mesh,material,part,{},XMVectorGetZ(XMVector3TransformCoord(center,world*view))};
            XMStoreFloat4x4(&item.world,world);
            (material->IsTransparent() ? transparent : opaque).push_back(item);
        }
    }
    if (auto* sample = CrashOut::Profiler::GetFrame())
    {
        sample->opaqueMeshes += opaque.size();
        sample->transparentMeshes += transparent.size();
        sample->skippedMeshes += skipped;
        sample->culledMeshes += culled;
    }
    // Consecutive draws can reuse the previous graphics shader and material.
    // These are local to this pass, so terrain or shadow bindings never leak in.
    Shader* boundShader = nullptr;
    Material* boundMaterial = nullptr;
    auto draw = [&](const DrawItem& item) {
        Shader& shader = item.material->customShader ? *item.material->customShader : aShader;
        auto world = XMLoadFloat4x4(&item.world);
        if (boundShader != &shader)
        {
            shader.Use();
            boundShader = &shader;
        }
        shader.UpdateObjectBuffer(world,world*viewProjection);
        if (boundMaterial != item.material)
        {
            item.material->Use(eye);
            context->RSSetState(item.material->IsAlphaCutout()?myCutoutRaster.Get():oldRaster.Get());
            boundMaterial = item.material;
        }
        item.mesh->model->RenderPart(item.part,CrashOut::GetAnimationPose(aRegistry,item.entity,*item.mesh));
    };
    // Save incoming state. Opaque geometry uses the ordinary depth-write state.
    Microsoft::WRL::ComPtr<ID3D11BlendState> oldBlend;
    Microsoft::WRL::ComPtr<ID3D11DepthStencilState> oldDepth;
    FLOAT factors[4]; UINT mask, reference;
    context->OMGetBlendState(oldBlend.GetAddressOf(),factors,&mask);
    context->OMGetDepthStencilState(oldDepth.GetAddressOf(),&reference);
    context->OMSetBlendState(nullptr,nullptr,0xffffffff);
    {
        CrashOut::Profiler::Scope timing(CrashOut::Profiler::Stage::Opaque);
        CrashOut::TerrainSystem::Draw(terrain,aShader,viewProjection,eye,oldRaster.Get(),myCutoutRaster.Get());
        for (const auto& item:opaque) draw(item);
    }
    if (!transparent.empty() || !waterDraws.empty())
    {
        CrashOut::Profiler::Scope timing(CrashOut::Profiler::Stage::Transparent);
        if (!myTransparentBlend || !myTransparentDepth)
        {
            Microsoft::WRL::ComPtr<ID3D11Device> device;
            context->GetDevice(device.GetAddressOf());
            D3D11_BLEND_DESC blend{};
            auto& rt=blend.RenderTarget[0];
            rt.BlendEnable=TRUE;
            rt.SrcBlend=D3D11_BLEND_SRC_ALPHA; rt.DestBlend=D3D11_BLEND_INV_SRC_ALPHA;
            rt.BlendOp=D3D11_BLEND_OP_ADD; rt.SrcBlendAlpha=D3D11_BLEND_ONE;
            rt.DestBlendAlpha=D3D11_BLEND_INV_SRC_ALPHA; rt.BlendOpAlpha=D3D11_BLEND_OP_ADD;
            rt.RenderTargetWriteMask=D3D11_COLOR_WRITE_ENABLE_ALL;
            DX::Check(device->CreateBlendState(&blend,myTransparentBlend.ReleaseAndGetAddressOf()));
            D3D11_DEPTH_STENCIL_DESC depth{};
            depth.DepthEnable=TRUE; depth.DepthWriteMask=D3D11_DEPTH_WRITE_MASK_ZERO;
            depth.DepthFunc=D3D11_COMPARISON_LESS_EQUAL;
            DX::Check(device->CreateDepthStencilState(&depth,myTransparentDepth.ReleaseAndGetAddressOf()));
        }
        context->OMSetBlendState(myTransparentBlend.Get(),nullptr,0xffffffff);
        context->OMSetDepthStencilState(myTransparentDepth.Get(),0);
        if (!waterDraws.empty())
        {
            CrashOut::TerrainSystem::DrawWater(waterDraws,context,viewProjection,myCutoutRaster.Get());
            boundShader = nullptr;
            boundMaterial = nullptr;
        }
        if (!transparent.empty())
        {
            std::stable_sort(transparent.begin(),transparent.end(),[](const auto& a,const auto& b){ return a.z>b.z; });
            for (const auto& item:transparent) draw(item);
        }
    }
    const bool drewParticles = myParticleRenderer.Render(aRegistry, aCamera, context, resources);
    context->RSSetState(oldRaster.Get());
    context->OMSetBlendState(oldBlend.Get(),factors,mask);
    context->OMSetDepthStencilState(oldDepth.Get(),reference);
    if (drewParticles || boundShader != &aShader) aShader.Use();
}
