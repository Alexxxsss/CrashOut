#include "Texture.h"
#include "Core/AssetPack.h"
#include "Renderer.h"
#include <filesystem>
#include <DDSTextureLoader.h>
#include <algorithm>
#include <cwctype>
#include <stdexcept>
#include "../External/WICTextureLoader11.h"


void Texture::Load(
    Renderer& aRenderer,
    const std::wstring& aPath, bool linear)
{
    const std::filesystem::path path(aPath);
    std::vector<uint8_t> packedBytes;
    if (CrashOut::AssetPack::ReadBytes(path, packedBytes))
    {
        LoadMemory(aRenderer, packedBytes, linear);
        return;
    }

    if (!std::filesystem::is_regular_file(path))
    {
        throw std::runtime_error(
            "Texture file does not exist: " +
            path.string()
        );
    }

    auto ext=path.extension().wstring();
    std::transform(ext.begin(),ext.end(),ext.begin(),[](wchar_t c){return std::towlower(c);});
    HRESULT hr = ext==L".dds" ? DirectX::CreateDDSTextureFromFileEx(
        aRenderer.GetDevice(), aRenderer.GetContext(), aPath.c_str(), 0,
        D3D11_USAGE_DEFAULT,D3D11_BIND_SHADER_RESOURCE,0,0,
        linear ? DirectX::DDS_LOADER_IGNORE_SRGB : DirectX::DDS_LOADER_DEFAULT,
        nullptr,myTextureView.ReleaseAndGetAddressOf()) : DirectX::CreateWICTextureFromFileEx(
        aRenderer.GetDevice(), aRenderer.GetContext(), aPath.c_str(), 0,
        D3D11_USAGE_DEFAULT,D3D11_BIND_SHADER_RESOURCE,0,0,
        linear ? DirectX::WIC_LOADER_IGNORE_SRGB : DirectX::WIC_LOADER_DEFAULT,
        nullptr,myTextureView.ReleaseAndGetAddressOf());

    DX::Check(
        hr,
        "Failed to load texture: " +
        path.string()
    );
    D3D11_SHADER_RESOURCE_VIEW_DESC desc{};
    myTextureView->GetDesc(&desc);
    if (desc.ViewDimension!=D3D11_SRV_DIMENSION_TEXTURE2D)
        throw std::runtime_error("Material textures must be 2D: "+path.string());
}

void Texture::LoadMemory(Renderer& renderer,const std::vector<uint8_t>& bytes,bool linear)
{
    if(bytes.empty()) throw std::runtime_error("Empty embedded texture");
    const bool dds=bytes.size()>=4 && bytes[0]=='D' && bytes[1]=='D' && bytes[2]=='S' && bytes[3]==' ';
    HRESULT hr=dds ? DirectX::CreateDDSTextureFromMemoryEx(
        renderer.GetDevice(),renderer.GetContext(),bytes.data(),bytes.size(),0,
        D3D11_USAGE_DEFAULT,D3D11_BIND_SHADER_RESOURCE,0,0,
        linear?DirectX::DDS_LOADER_IGNORE_SRGB:DirectX::DDS_LOADER_DEFAULT,
        nullptr,myTextureView.ReleaseAndGetAddressOf()) : DirectX::CreateWICTextureFromMemoryEx(
        renderer.GetDevice(),renderer.GetContext(),bytes.data(),bytes.size(),0,
        D3D11_USAGE_DEFAULT,D3D11_BIND_SHADER_RESOURCE,0,0,
        linear?DirectX::WIC_LOADER_IGNORE_SRGB:DirectX::WIC_LOADER_DEFAULT,
        nullptr,myTextureView.ReleaseAndGetAddressOf());
    DX::Check(hr,"Failed to load embedded FBX texture");
    D3D11_SHADER_RESOURCE_VIEW_DESC desc{};
    myTextureView->GetDesc(&desc);
    if(desc.ViewDimension!=D3D11_SRV_DIMENSION_TEXTURE2D)
        throw std::runtime_error("Embedded FBX material textures must be 2D");
}

void Texture::Bind(Renderer& aRenderer, UINT aSlot) const
{
    aRenderer.GetContext()->PSSetShaderResources(
        aSlot,
        1,
        myTextureView.GetAddressOf()
    );
}