#include "SceneRenderTarget.h"

void SceneRenderTarget::Resize(
    Renderer& renderer, UINT width, UINT height, bool hdr)
{
    if (width == 0 || height == 0)
        return;

    if (myRTV && myDSV && width == myWidth && height == myHeight && hdr == myHDR)
        return;

    auto* device = renderer.GetDevice();

    // Build the replacement first. If any allocation fails, the previous
    // valid target and its recorded size/format remain intact.
    ComPtr<ID3D11Texture2D> texture, depthTexture;
    ComPtr<ID3D11RenderTargetView> rtv;
    ComPtr<ID3D11DepthStencilView> dsv;
    ComPtr<ID3D11ShaderResourceView> srv, depthSRV;

    // Color texture
    D3D11_TEXTURE2D_DESC desc = {};
    desc.Width = width;
    desc.Height = height;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = hdr ? DXGI_FORMAT_R16G16B16A16_FLOAT : DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags =
        D3D11_BIND_RENDER_TARGET |
        D3D11_BIND_SHADER_RESOURCE;

    DX::Check(device->CreateTexture2D(
        &desc, nullptr, texture.GetAddressOf()));

    DX::Check(device->CreateRenderTargetView(
        texture.Get(), nullptr, rtv.GetAddressOf()));

    DX::Check(device->CreateShaderResourceView(
        texture.Get(), nullptr, srv.GetAddressOf()));

    // Depth texture
    desc.Format = hdr ? DXGI_FORMAT_R24G8_TYPELESS : DXGI_FORMAT_D24_UNORM_S8_UINT;
    desc.BindFlags = D3D11_BIND_DEPTH_STENCIL | (hdr ? D3D11_BIND_SHADER_RESOURCE : 0);

    DX::Check(device->CreateTexture2D(
        &desc, nullptr, depthTexture.GetAddressOf()));

    D3D11_DEPTH_STENCIL_VIEW_DESC depth{};
    depth.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
    depth.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
    DX::Check(device->CreateDepthStencilView(depthTexture.Get(), &depth, dsv.GetAddressOf()));
    if (hdr)
    {
        D3D11_SHADER_RESOURCE_VIEW_DESC view{};
        view.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
        view.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        view.Texture2D.MipLevels = 1;
        DX::Check(device->CreateShaderResourceView(depthTexture.Get(), &view, depthSRV.GetAddressOf()));
    }
    myTexture = texture;
    myRTV = rtv;
    mySRV = srv;
    myDepthTexture = depthTexture;
    myDSV = dsv;
    myDepthSRV = depthSRV;
    myHDR = hdr;

    myWidth = width;
    myHeight = height;
}

void SceneRenderTarget::Bind(Renderer& renderer)
{
    auto* context = renderer.GetContext();

    // Avoid binding the same texture for reading and writing
    ID3D11ShaderResourceView* nullSRV = nullptr;
    context->PSSetShaderResources(0, 1, &nullSRV);

    context->OMSetRenderTargets(
        1, myRTV.GetAddressOf(), myDSV.Get());

    D3D11_VIEWPORT viewport = {};
    viewport.Width = static_cast<float>(myWidth);
    viewport.Height = static_cast<float>(myHeight);
    viewport.MinDepth = 0.0f;
    viewport.MaxDepth = 1.0f;

    context->RSSetViewports(1, &viewport);

    const float clearColor[] = {
        0.12f, 0.12f, 0.15f, 1.0f
    };

    context->ClearRenderTargetView(
        myRTV.Get(), clearColor);

    context->ClearDepthStencilView(
        myDSV.Get(), D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.0f, 0);
}