#include "Material.h"
#include "ShadowSystem.h"
#include "Ecs/TransformSystem.h"
#include "Animation/AnimationSystem.h"
#include "Renderer.h"
#include "Model.h"
#include "Shader.h"
#include "Camera.h"
#include "ShadowCoverage.h"
#include <limits>
#include "DXError.h"
#include "../Core/AssetPath.h"
#include "../Ecs/Registry.h"
#include "../Ecs/Components.h"

#include <d3dcompiler.h>
#include <algorithm>
#include <cmath>
#include <string>
#include <stdexcept>

using namespace DirectX;
using Microsoft::WRL::ComPtr;

namespace
{
    static_assert(sizeof(XMMATRIX) == 64, "Expected 4x4 float matrix");

    XMFLOAT3 NormalizeOrDefault(const XMFLOAT3& direction)
    {
        XMVECTOR value = XMLoadFloat3(&direction);
        if (XMVectorGetX(XMVector3LengthSq(value)) < 0.000001f)
            return { 0.0f, -1.0f, 0.0f };
        XMFLOAT3 result;
        XMStoreFloat3(&result, XMVector3Normalize(value));
        return result;
    }
}

void ShadowSystem::SetCoverage(float width, float height)
{
    myCoverageWidth = (std::max)(1.0f, width);
    myCoverageHeight = (std::max)(1.0f, height);
}

void ShadowSystem::SetDistance(float distance)
{
    if(std::isfinite(distance)) myDistance=std::clamp(distance,16.f,8192.f);
}

void ShadowSystem::SetBias(float bias)
{
    myBias = (std::clamp)(bias, 0.0f, 0.02f);
}

void ShadowSystem::Init(Renderer& renderer, UINT resolution)
{
    if (resolution == 0)
        throw std::invalid_argument("Shadow resolution cannot be zero");
    myRenderer = &renderer;
    auto* device = renderer.GetDevice();

    // Same typeless texture is a D32 depth target during the shadow pass,
    // and an R32 shader-readable texture during the regular color pass.
    D3D11_TEXTURE2D_DESC texture = {};
    texture.Width = resolution;
    texture.Height = resolution;
    texture.MipLevels = 1;
    texture.ArraySize = 1;
    texture.Format = DXGI_FORMAT_R32_TYPELESS;
    texture.SampleDesc.Count = 1;
    texture.Usage = D3D11_USAGE_DEFAULT;
    texture.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
    DX::Check(device->CreateTexture2D(
        &texture, nullptr, myDepthTexture.ReleaseAndGetAddressOf()),
        "Create shadow depth texture");

    D3D11_DEPTH_STENCIL_VIEW_DESC dsv = {};
    dsv.Format = DXGI_FORMAT_D32_FLOAT;
    dsv.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
    dsv.Texture2D.MipSlice = 0;
    DX::Check(device->CreateDepthStencilView(
        myDepthTexture.Get(), &dsv, myDepthView.ReleaseAndGetAddressOf()),
        "Create shadow DSV");

    D3D11_SHADER_RESOURCE_VIEW_DESC srv = {};
    srv.Format = DXGI_FORMAT_R32_FLOAT;
    srv.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    srv.Texture2D.MostDetailedMip = 0;
    srv.Texture2D.MipLevels = 1;
    DX::Check(device->CreateShaderResourceView(
        myDepthTexture.Get(), &srv, myShaderResource.ReleaseAndGetAddressOf()),
        "Create shadow SRV");

    myViewport.TopLeftX = 0.0f;
    myViewport.TopLeftY = 0.0f;
    myViewport.Width = static_cast<float>(resolution);
    myViewport.Height = static_cast<float>(resolution);
    myViewport.MinDepth = 0.0f;
    myViewport.MaxDepth = 1.0f;

    D3D11_SAMPLER_DESC sampler = {};
    sampler.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
    sampler.AddressU = D3D11_TEXTURE_ADDRESS_BORDER;
    sampler.AddressV = D3D11_TEXTURE_ADDRESS_BORDER;
    sampler.AddressW = D3D11_TEXTURE_ADDRESS_BORDER;
    sampler.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL;
    sampler.BorderColor[0] = 1.0f;
    sampler.BorderColor[1] = 1.0f;
    sampler.BorderColor[2] = 1.0f;
    sampler.BorderColor[3] = 1.0f;
    sampler.MinLOD = 0.0f;
    sampler.MaxLOD = D3D11_FLOAT32_MAX;
    DX::Check(device->CreateSamplerState(
        &sampler, myComparisonSampler.ReleaseAndGetAddressOf()),
        "Create comparison sampler");

    D3D11_RASTERIZER_DESC raster = {};
    raster.FillMode = D3D11_FILL_SOLID;
    raster.CullMode = D3D11_CULL_BACK;
    raster.FrontCounterClockwise = FALSE;
    raster.DepthClipEnable = TRUE;
    raster.DepthBias = 1200;
    raster.SlopeScaledDepthBias = 1.5f;
    raster.DepthBiasClamp = 0.0f;
    DX::Check(device->CreateRasterizerState(
        &raster, myShadowRasterizer.ReleaseAndGetAddressOf()),
        "Create depth-bias rasterizer");
    raster.CullMode = D3D11_CULL_NONE;
    DX::Check(device->CreateRasterizerState(&raster,myCutoutShadowRasterizer.ReleaseAndGetAddressOf()),
        "Create two-sided shadow rasterizer");

    D3D11_DEPTH_STENCIL_DESC depth = {};
    depth.DepthEnable = TRUE;
    depth.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
    depth.DepthFunc = D3D11_COMPARISON_LESS;
    depth.StencilEnable = FALSE;
    DX::Check(device->CreateDepthStencilState(
        &depth, myShadowDepthState.ReleaseAndGetAddressOf()),
        "Create shadow depth state");

    D3D11_BUFFER_DESC objectBuffer = {};
    objectBuffer.ByteWidth = sizeof(ShadowObjectConstants);
    objectBuffer.Usage = D3D11_USAGE_DEFAULT;
    objectBuffer.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    DX::Check(device->CreateBuffer(
        &objectBuffer, nullptr, myDepthObjectBuffer.ReleaseAndGetAddressOf()),
        "Create shadow object constant buffer");

    D3D11_BUFFER_DESC pixelBuffer = {};
    pixelBuffer.ByteWidth = sizeof(ShadowPixelConstants);
    pixelBuffer.Usage = D3D11_USAGE_DEFAULT;
    pixelBuffer.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    DX::Check(device->CreateBuffer(
        &pixelBuffer, nullptr, myShadowPixelBuffer.ReleaseAndGetAddressOf()),
        "Create shadow pixel constant buffer");

    const auto shaderPath = CrashOut::AssetPath(L"Shaders/ShadowDepth.hlsl");
    ComPtr<ID3DBlob> compiled;
    ComPtr<ID3DBlob> errors;
    UINT flags = D3DCOMPILE_ENABLE_STRICTNESS;
#ifdef _DEBUG
    flags |= D3DCOMPILE_DEBUG | D3DCOMPILE_SKIP_OPTIMIZATION;
#endif
    HRESULT hr = D3DCompileFromFile(
        shaderPath.c_str(), nullptr, D3D_COMPILE_STANDARD_FILE_INCLUDE,
        "main", "vs_5_0", flags, 0,
        compiled.GetAddressOf(), errors.GetAddressOf());
    if (FAILED(hr))
    {
        const std::string detail = errors
            ? std::string(static_cast<const char*>(errors->GetBufferPointer()),
                errors->GetBufferSize())
            : "No compiler output";
        throw std::runtime_error(
            "Failed to compile Shaders/ShadowDepth.hlsl: " + detail);
    }

    DX::Check(device->CreateVertexShader(
        compiled->GetBufferPointer(), compiled->GetBufferSize(),
        nullptr, myDepthVS.ReleaseAndGetAddressOf()),
        "Create shadow depth vertex shader");

    // Match Model's position (byte 0) and UV (byte 12) layout.
    D3D11_INPUT_ELEMENT_DESC layout[] = {
        {"POSITION",0,DXGI_FORMAT_R32G32B32_FLOAT,0,0,D3D11_INPUT_PER_VERTEX_DATA,0},
        {"TEXTURE",0,DXGI_FORMAT_R32G32_FLOAT,0,12,D3D11_INPUT_PER_VERTEX_DATA,0}
    };
    DX::Check(device->CreateInputLayout(layout,2,
        compiled->GetBufferPointer(),compiled->GetBufferSize(),myInputLayout.ReleaseAndGetAddressOf()),
        "Create shadow vertex layout");

    compiled.Reset(); errors.Reset();
    const auto cutoutPath=CrashOut::AssetPath(L"Shaders/ShadowCutout.hlsl");
    hr=D3DCompileFromFile(cutoutPath.c_str(),nullptr,D3D_COMPILE_STANDARD_FILE_INCLUDE,
        "main","ps_5_0",flags,0,compiled.GetAddressOf(),errors.GetAddressOf());
    if(FAILED(hr))
    {
        const std::string detail=errors
            ? std::string(static_cast<const char*>(errors->GetBufferPointer()),errors->GetBufferSize())
            : "No compiler output";
        throw std::runtime_error("Failed to compile Shaders/ShadowCutout.hlsl: "+detail);
    }
    DX::Check(device->CreatePixelShader(compiled->GetBufferPointer(),compiled->GetBufferSize(),
        nullptr,myCutoutPS.ReleaseAndGetAddressOf()),"Create masked shadow pixel shader");
}

void ShadowSystem::RenderDepth(Registry& registry, const std::vector<CrashOut::TerrainDraw>& terrain,const Camera* camera)
{
    myHasShadow = false;
    if (!myEnabled || !myRenderer)
        return;

    // Match LightingSystem: only its first enabled directional light is used.
    const auto* lightPool = registry.GetPool<DirectionalLightComponent>();
    if (!lightPool)
        return;

    const DirectionalLightComponent* sun = nullptr;
    for (const auto& [entity, light] : lightPool->data)
    {
        if (light.enabled)
        {
            sun = &light;
            break;
        }
    }
    if (!sun || !sun->castsShadows)
        return;

    auto* meshPool = registry.GetPool<MeshComponent>();
    if (!meshPool && terrain.empty())
        return;

    const XMFLOAT3 direction = NormalizeOrDefault(sun->direction);
    const XMVECTOR dir = XMLoadFloat3(&direction);
    const XMVECTOR up =
        (std::abs(direction.y) > 0.98f)
        ? XMVectorSet(0.0f, 0.0f, 1.0f, 0.0f)
        : XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f);
    // Fit the directional light to the current camera, not the world origin.
    // Use a rotation-only light space so both camera and caster bounds can be
    // projected consistently, including objects outside the camera frustum.
    const XMMATRIX rotation=XMMatrixLookToLH(XMVectorZero(),dir,up);
    constexpr float inf=(std::numeric_limits<float>::max)();
    XMFLOAT3 lo{inf,inf,inf},hi{-inf,-inf,-inf};
    auto include=[&](FXMVECTOR worldPoint)
    {
        XMFLOAT3 p; XMStoreFloat3(&p,XMVector3TransformCoord(worldPoint,rotation));
        lo.x=(std::min)(lo.x,p.x); lo.y=(std::min)(lo.y,p.y); lo.z=(std::min)(lo.z,p.z);
        hi.x=(std::max)(hi.x,p.x); hi.y=(std::max)(hi.y,p.y); hi.z=(std::max)(hi.z,p.z);
    };
    if(camera)
    {
        XMFLOAT4X4 projection; XMStoreFloat4x4(&projection,camera->GetProjection());
        float sx=1.f/projection._11,sy=1.f/projection._22;
        const auto view=camera->GetView();
        const auto inverseView=XMMatrixInverse(nullptr,view);
        const float ne=camera->GetNearPlane();
        const float distance=std::isfinite(sun->shadowDistance)&&sun->shadowDistance>0?
            std::clamp(sun->shadowDistance,16.f,8192.f):myDistance;
        // When looking down from a high editor overview, extend coverage to
        // the nearest visible resident terrain rather than stopping in midair.
        float nearest=inf;
        for(const auto& item:terrain) if(item.splat && item.model)
        {
            BoundingBox box;
            item.model->GetBounds().Transform(box,XMLoadFloat4x4(&item.world)*view);
            float front=box.Center.z-box.Extents.z,back=box.Center.z+box.Extents.z;
            if(back<ne || front>camera->GetFarPlane()) continue;
            if(std::abs(box.Center.x)-box.Extents.x>back*sx ||
                std::abs(box.Center.y)-box.Extents.y>back*sy) continue;
            nearest=(std::min)(nearest,(std::max)(ne,front));
        }
        const float shadowFar=CrashOut::ShadowViewDistance(distance,ne,camera->GetFarPlane(),
            nearest==inf?std::numeric_limits<float>::infinity():nearest);
        for(float z:{ne,shadowFar})
            for(float x:{-1.f,1.f}) for(float y:{-1.f,1.f})
                include(XMVector3TransformCoord(XMVectorSet(x*sx*z,y*sy*z,z,1),inverseView));
    }
    else
    {
        // Preserve the explicit focus/coverage API for callers without a camera.
        XMFLOAT3 p; XMStoreFloat3(&p,XMVector3TransformCoord(XMLoadFloat3(&myFocus),rotation));
        lo={p.x-myCoverageWidth*.5f,p.y-myCoverageHeight*.5f,p.z-70};
        hi={p.x+myCoverageWidth*.5f,p.y+myCoverageHeight*.5f,p.z+110};
    }
    // Rounded coverage plus a texel-aligned center reduce flicker during motion.
    const auto horizontal=CrashOut::FitShadowAxis(lo.x,hi.x,myCoverageWidth,myViewport.Width);
    const auto vertical=CrashOut::FitShadowAxis(lo.y,hi.y,myCoverageHeight,myViewport.Height);
    const float width=horizontal.span,height=vertical.span;
    const float cx=horizontal.center,cy=vertical.center;
    // Include off-screen casters whose light-space footprints overlap the map.
    // This also removes the old fixed 70/180-unit depth clipping.
    auto includeCaster=[&](const BoundingBox& bounds,FXMMATRIX world)
    {
        BoundingBox box;
        bounds.Transform(box,world*rotation);
        if(!horizontal.Overlaps(box.Center.x,box.Extents.x) ||
           !vertical.Overlaps(box.Center.y,box.Extents.y)) return;
        lo.z=(std::min)(lo.z,box.Center.z-box.Extents.z);
        hi.z=(std::max)(hi.z,box.Center.z+box.Extents.z);
    };
    if(meshPool) for(const auto& [entity,mesh]:meshPool->data)
        if(mesh.model && mesh.castShadows && registry.HasComponent<TransformComponent>(entity))
            includeCaster(mesh.model->GetBounds(),CrashOut::TransformSystem::GetWorldMatrix(registry,entity));
    for(const auto& item:terrain)
    {
        if(!item.shadow || !item.model) continue;
        const auto world=XMLoadFloat4x4(&item.world);
        if(item.instanceCount)
        {
            // Animated instances use cached conservative bounds per group,
            // not the origin/extent of a single undeformed plant.
            for(const auto& bound:item.shadowBounds) includeCaster(bound,world);
        }
        else includeCaster(item.model->GetBounds(),world);
    }
    const float zOrigin=lo.z-20.f;
    const float depth=(std::max)(1.f,hi.z-zOrigin+20.f);
    const auto lightView=rotation*XMMatrixTranslation(-cx,-cy,-zOrigin);
    const auto lightProjection=XMMatrixOrthographicLH(width,height,.1f,depth);
    myLightViewProjection=lightView*lightProjection;
    myFrameBias=std::clamp(myBias*180.f/depth,0.f,.02f);

    auto* context = myRenderer->GetContext();

    // A depth texture cannot be used as SRV and DSV at the same time.
    // Unbind last frame's PS texture t1 before we write it again.
    ID3D11ShaderResourceView* nullSRV = nullptr;
    context->PSSetShaderResources(1, 1, &nullSRV);

    ComPtr<ID3D11RenderTargetView> previousRTV;
    ComPtr<ID3D11DepthStencilView> previousDSV;
    ComPtr<ID3D11RasterizerState> previousRaster;
    ComPtr<ID3D11DepthStencilState> previousDepthState;
    UINT previousStencilRef = 0;
    D3D11_VIEWPORT previousViewports[
        D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE] = {};
        UINT viewportCount = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;

        context->OMGetRenderTargets(
            1, previousRTV.GetAddressOf(), previousDSV.GetAddressOf());
        context->RSGetViewports(&viewportCount, previousViewports);
        context->RSGetState(previousRaster.GetAddressOf());
        context->OMGetDepthStencilState(
            previousDepthState.GetAddressOf(), &previousStencilRef);

        // Depth-only pass: no color RTV; only cutout casters need a pixel shader.
        context->OMSetRenderTargets(0, nullptr, myDepthView.Get());
        context->ClearDepthStencilView(
            myDepthView.Get(), D3D11_CLEAR_DEPTH, 1.0f, 0);
        context->RSSetViewports(1, &myViewport);
        context->RSSetState(myShadowRasterizer.Get());
        context->OMSetDepthStencilState(myShadowDepthState.Get(), 0);
        context->IASetInputLayout(myInputLayout.Get());
        context->VSSetShader(myDepthVS.Get(), nullptr, 0);
        context->VSSetConstantBuffers(
            0, 1, myDepthObjectBuffer.GetAddressOf());
        context->PSSetShader(nullptr, nullptr, 0);

        bool cutoutBound=false;
        Material* boundCutoutMaterial=nullptr;
        auto bindShadowMaterial = [&](Material* material,bool forcePixel=false)
        {
            const bool cutout=material && material->IsAlphaCutout();
            if(cutout!=cutoutBound)
                context->RSSetState(cutout?myCutoutShadowRasterizer.Get():myShadowRasterizer.Get());
            if(cutout!=cutoutBound || forcePixel)
                context->PSSetShader(cutout?myCutoutPS.Get():nullptr,nullptr,0);
            if(cutout && material!=boundCutoutMaterial)
            {
                material->Use();
                boundCutoutMaterial=material;
            }
            cutoutBound=cutout;
        };

        if(meshPool) for (const auto& [entity, mesh] : meshPool->data)
        {
            if (!mesh.model || !mesh.castShadows)
                continue;
            const auto* material=registry.GetComponent<MaterialComponent>(entity);

            const auto* transform = registry.GetComponent<TransformComponent>(entity);
            if (!transform)
                continue;

            ShadowObjectConstants object = {};

            object.worldLightViewProjection = XMMatrixTranspose(CrashOut::TransformSystem::GetWorldMatrix(registry, entity) * myLightViewProjection);

            context->UpdateSubresource(
                myDepthObjectBuffer.Get(), 0, nullptr, &object, 0, 0);
            const auto* pose=CrashOut::GetAnimationPose(registry,entity,mesh);
            for(size_t part=0;part<mesh.model->GetParts().size();++part)
            {
                auto* resolved=mesh.model->ResolveMaterial(part,material);
                if(resolved && resolved->IsTransparent()) continue;
                bindShadowMaterial(resolved);
                mesh.model->RenderPart(part,pose);
            }
        }

        for(const auto& item:terrain)
        {
            if(!item.shadow || !item.model) continue;
            if(item.instanceCount)
            {
                if(!item.material || !item.material->customShader || !item.instances || !item.foliageConstants) continue;
                // Reuse the production vertex animation for mesh-foliage
                // shadows, with the same time and wind and light MVP.
                auto& shader=*item.material->customShader;
                const auto world=XMLoadFloat4x4(&item.world);
                shader.Use();
                shader.UpdateObjectBuffer(world,world*myLightViewProjection);
                bindShadowMaterial(item.material.get(),true);
                context->VSSetShaderResources(8,1,item.instances.GetAddressOf());
                context->VSSetConstantBuffers(5,1,item.foliageConstants.GetAddressOf());
                item.model->RenderInstanced(item.instanceCount);

                ID3D11ShaderResourceView* emptySrv=nullptr;
                ID3D11Buffer* emptyBuffer=nullptr;
                context->VSSetShaderResources(8,1,&emptySrv);
                context->VSSetConstantBuffers(5,1,&emptyBuffer);
                // Later non-instanced terrain draws still use the depth shader.
                context->IASetInputLayout(myInputLayout.Get());
                context->VSSetShader(myDepthVS.Get(),nullptr,0);
                context->VSSetConstantBuffers(0,1,myDepthObjectBuffer.GetAddressOf());
                continue;
            }
            bindShadowMaterial(item.material.get());
            ShadowObjectConstants object{};
            object.worldLightViewProjection=XMMatrixTranspose(XMLoadFloat4x4(&item.world)*myLightViewProjection);
            context->UpdateSubresource(myDepthObjectBuffer.Get(),0,nullptr,&object,0,0);
            item.model->Render();
        }

        context->PSSetShader(nullptr,nullptr,0);
        // Restore the viewport, screen framebuffer, depth state, and rasterizer.
        // The ordinary shader is bound again by RenderSystem immediately after.
        context->OMSetRenderTargets(
            1, previousRTV.GetAddressOf(), previousDSV.Get());
        if (viewportCount > 0)
            context->RSSetViewports(viewportCount, previousViewports);
        context->RSSetState(previousRaster.Get());
        context->OMSetDepthStencilState(previousDepthState.Get(), previousStencilRef);
        myHasShadow = true;
}

void ShadowSystem::BindForLighting()
{
    if (!myRenderer)
        return;
    auto* context = myRenderer->GetContext();

    ShadowPixelConstants constants = {};
    constants.lightViewProjection = XMMatrixTranspose(myLightViewProjection);
    constants.settings = {
        myEnabled && myHasShadow ? 1.0f : 0.0f,
        myFrameBias, 0.0f, 0.0f
    };
    context->UpdateSubresource(
        myShadowPixelBuffer.Get(), 0, nullptr, &constants, 0, 0);
    context->PSSetConstantBuffers(
        2, 1, myShadowPixelBuffer.GetAddressOf());
    context->PSSetShaderResources(
        1, 1, myShaderResource.GetAddressOf());
    context->PSSetSamplers(
        1, 1, myComparisonSampler.GetAddressOf());
}
