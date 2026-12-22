#include "PostProcessSystem.h"
#include "Camera.h"
#include "Core/AssetPath.h"
#include "Core/AssetPack.h"
#include "Core/Profiler.h"
#include <algorithm>
#include <cmath>

using namespace DirectX;
namespace
{
    // Match PostProcess.hlsl; matrices are explicitly row-major.
    struct Constants
    {
        XMFLOAT4X4 inverseView, previousVP;
        XMFLOAT4 eye, size, grade, bloomAO, volumeLens, lensFinish, temporal, direction, projection, style;
        XMFLOAT4 lensFlare, lensWater, lensExtra;
        XMFLOAT4 fogSceneColor, fogSceneParams, fogHeightColor, fogHeightBounds, fogHeightExtra;
    };
    static_assert(sizeof(Constants) == 416);

    PostProcessSettings DisabledPostSettings()
    {
        PostProcessSettings blank;
        blank.enabled = false;
        blank.fxaa = false;
        blank.autoExposure = false;
        blank.colorGradingEnabled = false;
        blank.bloomEnabled = false;
        blank.ambientOcclusionEnabled = false;
        blank.volumetricLightEnabled = false;
        blank.depthOfFieldEnabled = false;
        blank.motionBlurEnabled = false;
        blank.vignetteEnabled = false;
        blank.sharpeningEnabled = false;
        blank.artStyleEnabled = false;
        blank.lensFlareEnabled = false;
        blank.lensDirtEnabled = false;
        blank.rainDropsEnabled = false;
        blank.chromaticAberrationEnabled = false;
        blank.filmGrainEnabled = false;
        blank.heatHazeEnabled = false;
        return blank.Effective();
    }

    ComPtr<ID3DBlob> Compile(const char* entry, const char* target)
    {
        auto path = CrashOut::AssetPath(L"Shaders/PostProcess.hlsl");
        return CrashOut::AssetPack::LoadOrCompileShader(
            path, entry, target, D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3);
    }
}

void PostProcessSystem::Surface::Resize(ID3D11Device* device, UINT w, UINT h, DXGI_FORMAT format)
{
    if (rtv && w == width && h == height) return;
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = w; desc.Height = h; desc.MipLevels = 1; desc.ArraySize = 1;
    desc.Format = format; desc.SampleDesc.Count = 1; desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11RenderTargetView> newRTV;
    ComPtr<ID3D11ShaderResourceView> newSRV;
    DX::Check(device->CreateTexture2D(&desc, nullptr, texture.GetAddressOf()));
    DX::Check(device->CreateRenderTargetView(texture.Get(), nullptr, newRTV.GetAddressOf()));
    DX::Check(device->CreateShaderResourceView(texture.Get(), nullptr, newSRV.GetAddressOf()));
    rtv = newRTV; srv = newSRV; width = w; height = h;
}

void PostProcessSystem::Init(ID3D11Device* device)
{
    if (myConstants) return;
    auto vs = Compile("FullscreenVS", "vs_5_0");
    DX::Check(device->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, myVS.GetAddressOf()));
    auto pixel = [&](const char* entry, ComPtr<ID3D11PixelShader>& shader) {
        auto code = Compile(entry, "ps_5_0");
        DX::Check(device->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, shader.GetAddressOf()));
    };
    pixel("ExtractBloom", myExtract); pixel("BlurBloom", myBlur);
    pixel("LogLuminance", myLumaPS); pixel("AdaptExposure", myAdapt);
    pixel("Volumetric", myVolumePS); pixel("BlurVolume", myVolumeBlurPS);
    pixel("Composite", myComposite); pixel("Finish", myFinish);
    D3D11_RASTERIZER_DESC raster{};
    raster.FillMode = D3D11_FILL_SOLID; raster.CullMode = D3D11_CULL_NONE; raster.DepthClipEnable = TRUE;
    DX::Check(device->CreateRasterizerState(&raster, myRaster.GetAddressOf()));
    D3D11_DEPTH_STENCIL_DESC depth{};
    depth.DepthEnable = FALSE; depth.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO; depth.DepthFunc = D3D11_COMPARISON_ALWAYS;
    DX::Check(device->CreateDepthStencilState(&depth, myDepth.GetAddressOf()));
    D3D11_SAMPLER_DESC sampler{};
    sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sampler.ComparisonFunc = D3D11_COMPARISON_NEVER; sampler.MaxAnisotropy = 1; sampler.MaxLOD = D3D11_FLOAT32_MAX;
    sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    DX::Check(device->CreateSamplerState(&sampler, myLinear.GetAddressOf()));
    sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
    DX::Check(device->CreateSamplerState(&sampler, myPoint.GetAddressOf()));
    D3D11_BUFFER_DESC buffer{};
    buffer.ByteWidth = sizeof(Constants); buffer.Usage = D3D11_USAGE_DEFAULT; buffer.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    DX::Check(device->CreateBuffer(&buffer, nullptr, myConstants.GetAddressOf()));
}

bool PostProcessSystem::Begin(Renderer& renderer, const Camera& camera, UINT w, UINT h, const void* scene, const RenderFogParams* fog)
{
    myFog = fog ? *fog : RenderFogParams{};
    const bool hasFog = myFog.AnyActive();
    auto* rawProfile = camera.GetPostProcess();
    if (!w || !h || myFailed) { ResetHistory(); return false; }
    const bool hasPost = rawProfile && rawProfile->HasActiveEffects();
    if (!hasPost && !hasFog) { ResetHistory(); return false; }
    const PostProcessSettings effective = hasPost ? rawProfile->Effective() : DisabledPostSettings();
    const auto* p = &effective;
    auto now = std::chrono::steady_clock::now();
    myDelta = std::chrono::duration<float>(now - myLastFrame).count();
    myLastFrame = now;
    if (myWidth != w || myHeight != h || scene != mySceneKey ||
        camera.GetPostProcessEntity() != myCamera || camera.GetPostProcessSource() != myProfileSource || myDelta > .25f) ResetHistory();
    myWidth = w; myHeight = h; mySceneKey = scene; myCamera = camera.GetPostProcessEntity();
    myProfileSource = camera.GetPostProcessSource();
    try
    {
        auto* device = renderer.GetDevice();
        Init(device);
        // FXAA/sharpening alone use exactly the original LDR scene format.
        // No composite or HDR tone mapping is necessary for these filters.
        const bool composite = p->NeedsComposite() || hasFog;
        myScene.Resize(renderer, w, h, composite);
        const UINT qw = (std::max)(1u, (w+3)/4), qh = (std::max)(1u, (h+3)/4);
        const bool needBloom = p->bloom > 0 || p->lensFlare > 0 || p->lensDirt > 0;
        if (needBloom) for (auto& surface : myBloom) surface.Resize(device, qw, qh, DXGI_FORMAT_R16G16B16A16_FLOAT);
        if (p->volumetricLight > 0)
        {
            const int vq = std::clamp(p->volumetricQuality, 0, 2);
            const UINT vw = vq == 2 ? w : (vq == 1 ? (std::max)(1u, (w+1)/2) : qw);
            const UINT vh = vq == 2 ? h : (vq == 1 ? (std::max)(1u, (h+1)/2) : qh);
            myVolume[0].Resize(device, vw, vh, DXGI_FORMAT_R16G16B16A16_FLOAT);
            if (vq >= 1) myVolume[1].Resize(device, vw, vh, DXGI_FORMAT_R16G16B16A16_FLOAT);
        }
        if (p->autoExposure)
        {
            myLuma.Resize(device, 16, 16, DXGI_FORMAT_R16_FLOAT);
            for (auto& surface : myExposure) surface.Resize(device, 1, 1, DXGI_FORMAT_R16_FLOAT);
        }
        else myExposureValid = false;
        if (composite && p->NeedsFinalFilter()) myLdr.Resize(device, w, h, DXGI_FORMAT_R8G8B8A8_UNORM);
        myScene.Bind(renderer);
        return true;
    }
    catch (const std::exception& e)
    {
        myError = e.what();
        std::cerr << "[Post FX] Disabled after initialization failure: " << myError << '\n';
        myFailed = true;
        ResetHistory();
        return false;
    }
}

void PostProcessSystem::End(Renderer& renderer, const Camera& camera, ID3D11RenderTargetView* output)
{
    CrashOut::Profiler::Scope timing(CrashOut::Profiler::Stage::PostProcess);
    auto* ctx = renderer.GetContext();
    const auto* rawProfile = camera.GetPostProcess();
    const auto p = (rawProfile && rawProfile->HasActiveEffects()) ? rawProfile->Effective() : DisabledPostSettings();
    const auto projection = camera.GetProjection();
    const auto vp = camera.GetView() * projection;
    const auto cameraWorld = XMMatrixInverse(nullptr, camera.GetView());
    XMFLOAT3 eye, forward, up;
    XMStoreFloat3(&eye, cameraWorld.r[3]);
    XMStoreFloat3(&forward, cameraWorld.r[2]);
    XMStoreFloat3(&up, cameraWorld.r[1]);
    // Do not smear teleports, large rotations or projection changes across
    // the screen. Keep exposure adaptation independent of motion history.
    XMFLOAT4X4 projectionMatrix;
    XMStoreFloat4x4(&projectionMatrix, projection);
    const XMFLOAT4 projectionParams{projectionMatrix._11, projectionMatrix._22,
        projectionMatrix._33, projectionMatrix._43};
    if (myHistory)
    {
        const auto displacement = XMVectorSubtract(XMLoadFloat3(&eye), XMLoadFloat3(&myPreviousEye));
        const float distanceSquared = XMVectorGetX(XMVector3LengthSq(displacement));
        const float alignment = (std::min)(
            XMVectorGetX(XMVector3Dot(XMLoadFloat3(&forward), XMLoadFloat3(&myPreviousForward))),
            XMVectorGetX(XMVector3Dot(XMLoadFloat3(&up), XMLoadFloat3(&myPreviousUp))));
        if (distanceSquared > 100.f || alignment < .7071068f ||
            std::abs(projectionParams.x - myPreviousProjection.x) > .0001f ||
            std::abs(projectionParams.y - myPreviousProjection.y) > .0001f ||
            std::abs(projectionParams.z - myPreviousProjection.z) > .000001f ||
            std::abs(projectionParams.w - myPreviousProjection.w) > .000001f)
            myHistory = false;
    }
    Constants c{};
    XMStoreFloat4x4(&c.inverseView, cameraWorld);
    XMStoreFloat4x4(&c.previousVP, vp);
    if (myHistory) c.previousVP = myPreviousVP;
    static const auto startClock = std::chrono::steady_clock::now();
    const float elapsedSeconds = std::chrono::duration<float>(std::chrono::steady_clock::now() - startClock).count();
    c.eye = { eye.x, eye.y, eye.z, std::fmod(elapsedSeconds, 10000.0f) };
    const int activeArtStyle = p.artStyleEnabled ? std::clamp(p.artStyle, 0, 7) : 0;
    const float noirFlags = static_cast<float>(
        (std::clamp(p.artStyleAccent, 0, 7) & 7) | (p.artStyleOutlines ? 8 : 0));
    c.style = {
        static_cast<float>(activeArtStyle),
        std::clamp(p.artStyleStrength, 0.0f, 1.0f),
        std::clamp(p.artStyleParameter, 0.0f, 1.0f),
        activeArtStyle == 6 ? noirFlags : std::clamp(p.artStyleBands, 2.0f, 12.0f)
    };
    c.projection = projectionParams;
    c.size = { 1.f/myWidth, 1.f/myHeight, static_cast<float>(myWidth), static_cast<float>(myHeight) };
    c.grade = { std::exp2(p.exposure), p.contrast, p.saturation, p.temperature };
    c.bloomAO = { p.bloom, p.bloomThreshold, p.ambientOcclusion, p.aoRadius };
    c.volumeLens = { p.volumetricLight, p.volumetricDistance, p.depthOfField, p.focusDistance };
    c.lensFinish = { p.focusRange, myHistory ? p.motionBlur * std::clamp(1.f / (60.f * (std::max)(myDelta,.0001f)),.25f,2.f) : 0.f, p.vignette, p.sharpening };
    c.temporal = { p.autoExposure ? 1.f : 0.f, myExposureValid ? 1.f : 0.f,
        1.f - std::exp(-2.f * (std::min)(myDelta, .25f)), p.fxaa ? 1.f : 0.f };
    // direction.xy = blur offset; direction.z = explicit grading flag; direction.w = volumetric quality.
    const int volumetricQuality = std::clamp(p.volumetricQuality, 0, 2);
    c.direction.z = p.colorGradingEnabled ? 1.f : 0.f;
    c.direction.w = static_cast<float>(volumetricQuality);
    c.lensFlare = {
        std::clamp(p.lensFlare, 0.0f, 3.0f),
        std::clamp(p.lensFlareThreshold, 0.05f, 10.0f),
        std::clamp(p.lensDirt, 0.0f, 2.0f),
        std::clamp(p.filmGrain, 0.0f, 1.0f)
    };
    c.lensWater = {
        std::clamp(p.rainDrops, 0.0f, 1.0f),
        std::clamp(p.rainDropsSpeed, -4.0f, 4.0f),
        std::clamp(p.chromaticAberration, 0.0f, 1.0f),
        std::clamp(p.lensDistortion, -0.5f, 0.5f)
    };
    c.lensExtra = {
        std::clamp(p.heatHaze, 0.0f, 1.0f),
        std::clamp(p.rainDropsSize, 0.25f, 3.0f),
        std::clamp(p.rainDropsRandomness, 0.0f, 1.0f),
        std::clamp(p.rainDropsDensity, 0.1f, 2.5f)
    };
    c.fogSceneColor = {
        std::clamp(myFog.sceneColor.x, 0.0f, 1.0f),
        std::clamp(myFog.sceneColor.y, 0.0f, 1.0f),
        std::clamp(myFog.sceneColor.z, 0.0f, 1.0f),
        myFog.sceneEnabled ? std::clamp(myFog.sceneMaxOpacity, 0.0f, 1.0f) : 0.0f
    };
    c.fogSceneParams = {
        static_cast<float>(std::clamp(myFog.sceneMode, 0, 1)),
        (std::max)(0.0f, myFog.sceneStart),
        (std::max)(myFog.sceneStart + 0.001f, myFog.sceneEnd),
        std::clamp(myFog.sceneDensity, 0.0f, 2.0f)
    };
    c.fogHeightColor = {
        std::clamp(myFog.heightColor.x, 0.0f, 1.0f),
        std::clamp(myFog.heightColor.y, 0.0f, 1.0f),
        std::clamp(myFog.heightColor.z, 0.0f, 1.0f),
        myFog.heightEnabled ? 1.0f : 0.0f
    };
    c.fogHeightBounds = {
        myFog.heightMin,
        myFog.heightMax,
        (std::max)(0.05f, myFog.heightSoftness),
        std::clamp(myFog.heightDensity, 0.0f, 2.0f)
    };
    c.fogHeightExtra = {
        (std::max)(0.0f, myFog.heightStart),
        std::clamp(myFog.heightMaxOpacity, 0.0f, 1.0f),
        myFog.sceneAffectSkybox ? 1.0f : 0.0f,
        0.0f
    };
    // Only the post slots are touched; lighting/shadow constants and map remain bound.
    ComPtr<ID3D11VertexShader> oldVS;
    ComPtr<ID3D11PixelShader> oldPS;
    ComPtr<ID3D11InputLayout> oldLayout;
    D3D11_PRIMITIVE_TOPOLOGY oldTopology{};
    ctx->VSGetShader(oldVS.GetAddressOf(), nullptr, nullptr);
    ctx->PSGetShader(oldPS.GetAddressOf(), nullptr, nullptr);
    ctx->IAGetInputLayout(oldLayout.GetAddressOf());
    ctx->IAGetPrimitiveTopology(&oldTopology);
    ComPtr<ID3D11RasterizerState> oldRaster;
    ComPtr<ID3D11DepthStencilState> oldDepth;
    ComPtr<ID3D11BlendState> oldBlend;
    UINT stencil=0, mask=0; FLOAT factors[4]{};
    ctx->RSGetState(oldRaster.GetAddressOf());
    ctx->OMGetDepthStencilState(oldDepth.GetAddressOf(), &stencil);
    ctx->OMGetBlendState(oldBlend.GetAddressOf(), factors, &mask);
    ComPtr<ID3D11Buffer> oldConstants;
    ctx->PSGetConstantBuffers(4, 1, oldConstants.GetAddressOf());
    ComPtr<ID3D11SamplerState> oldLinear, oldPoint;
    ctx->PSGetSamplers(2, 1, oldLinear.GetAddressOf());
    ctx->PSGetSamplers(3, 1, oldPoint.GetAddressOf());
    ctx->RSSetState(myRaster.Get());
    ctx->OMSetDepthStencilState(myDepth.Get(), 0);
    ctx->OMSetBlendState(nullptr, nullptr, 0xffffffff);
    ctx->IASetInputLayout(nullptr);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx->VSSetShader(myVS.Get(), nullptr, 0);
    ctx->PSSetConstantBuffers(4, 1, myConstants.GetAddressOf());
    ID3D11SamplerState* samplers[] = {myLinear.Get(), myPoint.Get()};
    ctx->PSSetSamplers(2, 2, samplers);
    ctx->UpdateSubresource(myConstants.Get(), 0, nullptr, &c, 0, 0);
    auto draw = [&](ID3D11RenderTargetView* target, UINT w, UINT h, ID3D11PixelShader* ps,
        ID3D11ShaderResourceView* input, ID3D11ShaderResourceView* depth = nullptr,
        ID3D11ShaderResourceView* bloom = nullptr, ID3D11ShaderResourceView* exposure = nullptr,
        ID3D11ShaderResourceView* volume = nullptr)
    {
        ID3D11ShaderResourceView* views[] = {input, depth, bloom, exposure, volume};
        ctx->OMSetRenderTargets(1, &target, nullptr); // Unbind scene DSV before reading it.
        D3D11_VIEWPORT viewport{0,0,static_cast<float>(w),static_cast<float>(h),0,1};
        ctx->RSSetViewports(1, &viewport);
        ctx->PSSetShaderResources(8, 5, views);
        ctx->PSSetShader(ps, nullptr, 0);
        ctx->Draw(3, 0);
        ID3D11ShaderResourceView* empty[5]{};
        ctx->PSSetShaderResources(8, 5, empty);
    };
    if (p.autoExposure)
    {
        draw(myLuma.rtv.Get(),16,16,myLumaPS.Get(),myScene.GetSRV());
        const UINT next = 1-myExposureIndex;
        draw(myExposure[next].rtv.Get(),1,1,myAdapt.Get(),myLuma.srv.Get(),nullptr,nullptr,
            myExposureValid ? myExposure[myExposureIndex].srv.Get() : nullptr);
        myExposureIndex = next; myExposureValid = true;
    }
    auto* exposure = p.autoExposure ? myExposure[myExposureIndex].srv.Get() : nullptr;
    const bool runBloom = p.bloom > 0 || p.lensFlare > 0 || p.lensDirt > 0;
    if (runBloom)
    {
        auto& a = myBloom[0]; auto& b = myBloom[1];
        draw(a.rtv.Get(),a.width,a.height,myExtract.Get(),myScene.GetSRV(),nullptr,nullptr,exposure);
        c.direction.x = 1.f/a.width; c.direction.y = 0;
        ctx->UpdateSubresource(myConstants.Get(), 0, nullptr, &c, 0, 0);
        draw(b.rtv.Get(),b.width,b.height,myBlur.Get(),a.srv.Get());
        c.direction.x = 0; c.direction.y = 1.f/a.height;
        ctx->UpdateSubresource(myConstants.Get(), 0, nullptr, &c, 0, 0);
        draw(a.rtv.Get(),a.width,a.height,myBlur.Get(),b.srv.Get());
    }
    if (p.volumetricLight > 0)
    {
        auto& va = myVolume[0];
        auto& vb = myVolume[1];
        draw(va.rtv.Get(),va.width,va.height,myVolumePS.Get(),nullptr,myScene.GetDepthSRV());
        if (volumetricQuality >= 1)
        {
            // Separable depth-aware bilateral blur removes raymarch jitter while keeping sharp silhouettes.
            const int blurPasses = volumetricQuality == 2 ? 2 : 1;
            for (int pass = 0; pass < blurPasses; ++pass)
            {
                c.direction.x = 1.f / va.width;
                c.direction.y = 0.f;
                ctx->UpdateSubresource(myConstants.Get(), 0, nullptr, &c, 0, 0);
                draw(vb.rtv.Get(),vb.width,vb.height,myVolumeBlurPS.Get(),va.srv.Get(),myScene.GetDepthSRV());
                c.direction.x = 0.f;
                c.direction.y = 1.f / va.height;
                ctx->UpdateSubresource(myConstants.Get(), 0, nullptr, &c, 0, 0);
                draw(va.rtv.Get(),va.width,va.height,myVolumeBlurPS.Get(),vb.srv.Get(),myScene.GetDepthSRV());
            }
        }
    }
    const bool finish = p.NeedsFinalFilter();
    const bool runComposite = p.NeedsComposite() || myFog.AnyActive();
    if (runComposite)
    {
        draw(finish ? myLdr.rtv.Get() : output,myWidth,myHeight,myComposite.Get(),myScene.GetSRV(),myScene.GetDepthSRV(),
            runBloom ? myBloom[0].srv.Get() : nullptr, exposure, p.volumetricLight > 0 ? myVolume[0].srv.Get() : nullptr);
        if (finish) draw(output,myWidth,myHeight,myFinish.Get(),myLdr.srv.Get());
    }
    else if (finish)
    {
        // Read the original LDR scene directly: no grading/composite pass.
        draw(output,myWidth,myHeight,myFinish.Get(),myScene.GetSRV());
    }
    ctx->PSSetConstantBuffers(4, 1, oldConstants.GetAddressOf());
    ID3D11SamplerState* restoreSamplers[] = {oldLinear.Get(), oldPoint.Get()};
    ctx->PSSetSamplers(2, 2, restoreSamplers);
    ctx->OMSetRenderTargets(1, &output, myScene.GetDSV());
    ctx->IASetInputLayout(oldLayout.Get());
    ctx->IASetPrimitiveTopology(oldTopology);
    ctx->VSSetShader(oldVS.Get(), nullptr, 0);
    ctx->PSSetShader(oldPS.Get(), nullptr, 0);
    ctx->RSSetState(oldRaster.Get());
    ctx->OMSetDepthStencilState(oldDepth.Get(), stencil);
    ctx->OMSetBlendState(oldBlend.Get(), factors, mask);
    XMStoreFloat4x4(&myPreviousVP, vp);
    myPreviousEye = eye;
    myPreviousForward = forward;
    myPreviousUp = up;
    myPreviousProjection = projectionParams;
    myHistory = true;
}
