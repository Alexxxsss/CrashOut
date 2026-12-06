#include "Texture.h"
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

void Texture::Bind(Renderer& aRenderer, UINT aSlot) const
{
    aRenderer.GetContext()->PSSetShaderResources(
        aSlot,
        1,
        myTextureView.GetAddressOf()
    );
}