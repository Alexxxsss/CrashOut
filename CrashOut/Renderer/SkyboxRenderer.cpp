#include "SkyboxRenderer.h"
#include "Camera.h"
#include "Core/AssetPath.h"
#include "Core/AssetPack.h"
#include <DDSTextureLoader.h>
#include "../External/WICTextureLoader11.h"
#include <algorithm>
#include <cwctype>
#include <objbase.h>

using namespace DirectX;

namespace
{
    ComPtr<ID3DBlob> Compile(const char* entry, const char* target)
    {
        const auto path = CrashOut::AssetPath(L"Shaders/Skybox.hlsl");
        return CrashOut::AssetPack::LoadOrCompileShader(path, entry, target, D3DCOMPILE_ENABLE_STRICTNESS);
    }
}

void SkyboxRenderer::Init(Renderer& renderer)
{
    if (myDepth) return;
    auto* device = renderer.GetDevice();
    auto vs = Compile("VSMain", "vs_5_0");
    auto cube = Compile("PSCube", "ps_5_0");
    auto panorama = Compile("PSPanorama", "ps_5_0");
    DX::Check(device->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, myVS.ReleaseAndGetAddressOf()));
    DX::Check(device->CreatePixelShader(cube->GetBufferPointer(), cube->GetBufferSize(), nullptr, myCubePS.ReleaseAndGetAddressOf()));
    DX::Check(device->CreatePixelShader(panorama->GetBufferPointer(), panorama->GetBufferSize(), nullptr, myPanoramaPS.ReleaseAndGetAddressOf()));
    D3D11_BUFFER_DESC buffer{};
    buffer.ByteWidth = sizeof(XMFLOAT4X4);
    buffer.Usage = D3D11_USAGE_DEFAULT;
    buffer.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    DX::Check(device->CreateBuffer(&buffer, nullptr, myBuffer.ReleaseAndGetAddressOf()));
    D3D11_SAMPLER_DESC sampler{};
    sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sampler.AddressU = D3D11_TEXTURE_ADDRESS_WRAP;
    sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sampler.ComparisonFunc = D3D11_COMPARISON_NEVER;
    sampler.MaxLOD = D3D11_FLOAT32_MAX;
    sampler.MaxAnisotropy = 1;
    DX::Check(device->CreateSamplerState(&sampler, mySampler.ReleaseAndGetAddressOf()));
    D3D11_RASTERIZER_DESC raster{};
    raster.FillMode = D3D11_FILL_SOLID;
    raster.CullMode = D3D11_CULL_NONE;
    raster.DepthClipEnable = TRUE;
    DX::Check(device->CreateRasterizerState(&raster, myRaster.ReleaseAndGetAddressOf()));
    D3D11_DEPTH_STENCIL_DESC depth{};
    depth.DepthEnable = FALSE;
    depth.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    depth.DepthFunc = D3D11_COMPARISON_ALWAYS;
    DX::Check(device->CreateDepthStencilState(&depth, myDepth.ReleaseAndGetAddressOf()));
}

void SkyboxRenderer::Load(Renderer& renderer, const std::filesystem::path& path)
{
    std::vector<uint8_t> packedBytes;
    const bool fromPack = CrashOut::AssetPack::ReadBytes(path, packedBytes);
    if (!fromPack && !std::filesystem::is_regular_file(path)) throw std::runtime_error("Skybox file not found.");
    auto extension = path.extension().wstring();
    std::transform(extension.begin(), extension.end(), extension.begin(), [](wchar_t c) { return std::towlower(c); });
    ComPtr<ID3D11ShaderResourceView> texture;
    ComPtr<ID3D11Resource> resource;
    bool cube = extension == L".dds";
    if (cube)
    {
        if (fromPack)
            DX::Check(CreateDDSTextureFromMemory(renderer.GetDevice(), packedBytes.data(), packedBytes.size(), resource.GetAddressOf(), texture.GetAddressOf()), "Cannot load DDS skybox");
        else
            DX::Check(CreateDDSTextureFromFile(renderer.GetDevice(), path.c_str(), resource.GetAddressOf(), texture.GetAddressOf()), "Cannot load DDS skybox");
    }
    else if (extension == L".png" || extension == L".jpg" || extension == L".jpeg" || extension == L".bmp")
    {
        // WIC requires COM; balance initialization even on loader failure.
        const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        if (FAILED(com) && com != RPC_E_CHANGED_MODE) DX::Check(com, "Cannot initialize image loader");
        const HRESULT result = fromPack
            ? CreateWICTextureFromMemory(renderer.GetDevice(), renderer.GetContext(),
                packedBytes.data(), packedBytes.size(), resource.GetAddressOf(), texture.GetAddressOf())
            : CreateWICTextureFromFile(renderer.GetDevice(), renderer.GetContext(),
                path.c_str(), resource.GetAddressOf(), texture.GetAddressOf());
        if (SUCCEEDED(com)) CoUninitialize();
        DX::Check(result, "Cannot load panorama skybox");
    }
    else throw std::runtime_error("Use a DDS cubemap or 2:1 PNG/JPG/BMP panorama.");
    D3D11_SHADER_RESOURCE_VIEW_DESC view{};
    texture->GetDesc(&view);
    if (cube && view.ViewDimension != D3D11_SRV_DIMENSION_TEXTURECUBE)
        throw std::runtime_error("DDS must contain a single complete cubemap (six faces).");
    if (!cube)
    {
        ComPtr<ID3D11Texture2D> image;
        DX::Check(resource.As(&image));
        D3D11_TEXTURE2D_DESC desc{};
        image->GetDesc(&desc);
        if (view.ViewDimension != D3D11_SRV_DIMENSION_TEXTURE2D || desc.Width != 2 * desc.Height)
            throw std::runtime_error("Panorama must be a 2:1 equirectangular image.");
    }
    Init(renderer);
    myTexture = texture;
    myIsCube = cube;
}

void SkyboxRenderer::Draw(Renderer& renderer, const Camera& camera)
{
    auto* context = renderer.GetContext();
    // Always use the camera's color, also as fallback if the skybox cannot load.
    ComPtr<ID3D11RenderTargetView> target;
    context->OMGetRenderTargets(1, target.GetAddressOf(), nullptr);
    if (!target) return;
    const auto& color = camera.GetBackgroundColor();
    const float clear[] = {color.x, color.y, color.z, 1.0f};
    context->ClearRenderTargetView(target.Get(), clear);
    if (camera.GetBackgroundMode() != CameraBackground::Skybox || !myTexture) return;

    XMMATRIX view = camera.GetView();
    view.r[3] = XMVectorSet(0, 0, 0, 1); // Rotation only: translation never moves the sky.
    XMFLOAT4X4 inverse;
    XMStoreFloat4x4(&inverse, XMMatrixInverse(nullptr, view * camera.GetProjection()));
    context->UpdateSubresource(myBuffer.Get(), 0, nullptr, &inverse, 0, 0);

    ComPtr<ID3D11RasterizerState> oldRaster;
    ComPtr<ID3D11DepthStencilState> oldDepth;
    ComPtr<ID3D11BlendState> oldBlend;
    UINT stencil = 0, mask = 0;
    float factors[4]{};
    context->RSGetState(oldRaster.GetAddressOf());
    context->OMGetDepthStencilState(oldDepth.GetAddressOf(), &stencil);
    context->OMGetBlendState(oldBlend.GetAddressOf(), factors, &mask);
    context->RSSetState(myRaster.Get());
    context->OMSetDepthStencilState(myDepth.Get(), 0);
    context->OMSetBlendState(nullptr, nullptr, 0xffffffff);
    context->IASetInputLayout(nullptr);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(myVS.Get(), nullptr, 0);
    context->PSSetShader(myIsCube ? myCubePS.Get() : myPanoramaPS.Get(), nullptr, 0);
    context->VSSetConstantBuffers(0, 1, myBuffer.GetAddressOf());
    const UINT textureSlot = myIsCube ? 0 : 2;
    context->PSSetShaderResources(textureSlot, 1, myTexture.GetAddressOf());
    context->PSSetSamplers(0, 1, mySampler.GetAddressOf());
    context->Draw(3, 0);
    ID3D11ShaderResourceView* nullView = nullptr;
    context->PSSetShaderResources(textureSlot, 1, &nullView);
    context->RSSetState(oldRaster.Get());
    context->OMSetDepthStencilState(oldDepth.Get(), stencil);
    context->OMSetBlendState(oldBlend.Get(), factors, mask);
}
