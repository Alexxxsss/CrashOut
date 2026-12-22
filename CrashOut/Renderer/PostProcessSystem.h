#pragma once
#include "SceneRenderTarget.h"
#include "PostProcessSettings.h"
#include <DirectXMath.h>
#include <chrono>
#include <cstdint>
#include <string>

class Camera;

struct RenderFogParams
{
    bool sceneEnabled = false;
    int sceneMode = 0; // 0 = Exponential, 1 = Linear
    DirectX::XMFLOAT3 sceneColor{ 0.70f, 0.78f, 0.88f };
    float sceneDensity = 0.015f;
    float sceneStart = 10.0f;
    float sceneEnd = 220.0f;
    float sceneMaxOpacity = 0.95f;
    bool sceneAffectSkybox = false;

    bool heightEnabled = false;
    DirectX::XMFLOAT3 heightColor{ 0.82f, 0.88f, 0.94f };
    float heightMin = -5.0f;
    float heightMax = 14.0f;
    float heightSoftness = 4.0f;
    float heightDensity = 0.04f;
    float heightStart = 4.0f;
    float heightMaxOpacity = 0.90f;

    bool AnyActive() const { return sceneEnabled || heightEnabled; }
};

// One instance per viewport; all history stays GPU-side and is reset on camera changes.
class PostProcessSystem
{
public:
    bool Begin(Renderer&, const Camera&, UINT width, UINT height, const void* scene, const RenderFogParams* fog = nullptr);
    void End(Renderer&, const Camera&, ID3D11RenderTargetView* output);
    void ResetHistory() { myHistory = false; myExposureValid = false; }
    const std::string& GetError() const { return myError; }

private:
    struct Surface
    {
        ComPtr<ID3D11RenderTargetView> rtv;
        ComPtr<ID3D11ShaderResourceView> srv;
        UINT width = 0, height = 0;
        void Resize(ID3D11Device*, UINT w, UINT h, DXGI_FORMAT);
    };

    void Init(ID3D11Device*);
    SceneRenderTarget myScene;
    Surface myBloom[2], myVolume[2], myLuma, myExposure[2], myLdr;
    ComPtr<ID3D11VertexShader> myVS;
    ComPtr<ID3D11PixelShader> myExtract, myBlur, myLumaPS, myAdapt, myVolumePS, myVolumeBlurPS, myComposite, myFinish;
    ComPtr<ID3D11Buffer> myConstants;
    ComPtr<ID3D11RasterizerState> myRaster;
    ComPtr<ID3D11DepthStencilState> myDepth;
    ComPtr<ID3D11SamplerState> myLinear, myPoint;
    DirectX::XMFLOAT4X4 myPreviousVP{};
    DirectX::XMFLOAT3 myPreviousEye{}, myPreviousForward{}, myPreviousUp{};
    DirectX::XMFLOAT4 myPreviousProjection{};
    UINT myWidth = 0, myHeight = 0, myExposureIndex = 0;
    uint32_t myCamera = 0, myProfileSource = 0;
    std::string myError;
    const void* mySceneKey = nullptr;
    bool myHistory = false, myExposureValid = false, myFailed = false;
    float myDelta = 0;
    std::chrono::steady_clock::time_point myLastFrame{};
    RenderFogParams myFog{};
};
