#pragma once
#include "Renderer.h"

class SceneRenderTarget
{
public:
    void Resize(Renderer& renderer, UINT width, UINT height, bool hdr = false);
    void Bind(Renderer& renderer);

    ID3D11ShaderResourceView* GetSRV() const
    {
        return mySRV.Get();
    }

    ID3D11RenderTargetView* GetRTV() const { return myRTV.Get(); }
    ID3D11DepthStencilView* GetDSV() const { return myDSV.Get(); }
    ID3D11ShaderResourceView* GetDepthSRV() const { return myDepthSRV.Get(); }

private:
    ComPtr<ID3D11ShaderResourceView> myDepthSRV;
    bool myHDR = false;
    ComPtr<ID3D11Texture2D> myTexture;
    ComPtr<ID3D11RenderTargetView> myRTV;
    ComPtr<ID3D11ShaderResourceView> mySRV;

    ComPtr<ID3D11Texture2D> myDepthTexture;
    ComPtr<ID3D11DepthStencilView> myDSV;

    UINT myWidth = 0;
    UINT myHeight = 0;
};