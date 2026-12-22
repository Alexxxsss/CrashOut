#include "Core/Profiler.h"
#include "Material.h"
#include "Renderer.h"
#include "Texture.h"

#include <utility>

void Material::Init(Renderer* renderer)
{
    myRenderer = renderer;

    D3D11_SAMPLER_DESC desc = {};

    desc.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;

    desc.AddressU = D3D11_TEXTURE_ADDRESS_WRAP;
    desc.AddressV = D3D11_TEXTURE_ADDRESS_WRAP;
    desc.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;

    desc.ComparisonFunc = D3D11_COMPARISON_NEVER;
    desc.MaxAnisotropy = 1;
    desc.MinLOD = 0;
    desc.MaxLOD = D3D11_FLOAT32_MAX;

    DX::Check(myRenderer->GetDevice()->CreateSamplerState(
        &desc,
        mySamplerState.ReleaseAndGetAddressOf()
    ));
    D3D11_BUFFER_DESC buffer{};
    buffer.ByteWidth = 112;
    buffer.Usage = D3D11_USAGE_DEFAULT;
    buffer.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    DX::Check(myRenderer->GetDevice()->CreateBuffer(&buffer, nullptr, myConstants.GetAddressOf()));
}


void Material::SetTexture(std::shared_ptr<Texture> texture)
{
    textures[0] = std::move(texture);
}
ID3D11DeviceContext* Material::GetContext() const { return myRenderer->GetContext(); }

void Material::Use(const DirectX::XMFLOAT3& cameraPosition)
{
    if (auto* sample = CrashOut::Profiler::GetFrame()) ++sample->materialUses;
    // t1 is reserved for the shadow map. Match MaterialBuffer in ShaderData.hlsli.
    auto* context = GetContext();
    const UINT slots[] = {0,2,3,4,5,6};
    UINT flags = 0;
    for (UINT i=0;i<textures.size();++i)
    {
        if (textures[i])
        {
            textures[i]->Bind(*myRenderer, slots[i]);
            flags |= 1u << i;
        }
        else
        {
            ID3D11ShaderResourceView* empty = nullptr;
            context->PSSetShaderResources(slots[i], 1, &empty);
        }
    }
    struct Data
    {
        DirectX::XMFLOAT4 color, emission, factors, camera, custom;
        UINT flags, transparent, unlit, pad;
        DirectX::XMFLOAT4 tileSize;
    };
    const Data data{settings.color, {settings.emission.x*settings.emissionIntensity,settings.emission.y*settings.emissionIntensity,settings.emission.z*settings.emissionIntensity,0},
        {settings.normalStrength,settings.roughness,settings.metallic,settings.alphaCutoff},
        {cameraPosition.x,cameraPosition.y,cameraPosition.z,0}, settings.customParameters,
        flags, IsTransparent() ? 1u : 0u, settings.unlit ? 1u : 0u, 0, {settings.tileSize.x,settings.tileSize.y,0,0}};
    static_assert(sizeof(Data)==112);
    context->UpdateSubresource(myConstants.Get(),0,nullptr,&data,0,0);
    context->PSSetConstantBuffers(3,1,myConstants.GetAddressOf());
    context->VSSetConstantBuffers(3,1,myConstants.GetAddressOf());
    context->PSSetSamplers(0,1,mySamplerState.GetAddressOf());
}
