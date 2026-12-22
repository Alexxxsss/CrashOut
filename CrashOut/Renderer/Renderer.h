#pragma once
#include <windows.h>
#include <d3d11.h>
#include <wrl/client.h> // For Microsoft::WRL::ComPtr
#include <d3dcompiler.h>
#include <iostream>
#include "DXError.h"

// Link required DirectX libraries (or link them in your CMakeLists.txt)
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "d3dcompiler.lib")


using Microsoft::WRL::ComPtr;


class Renderer
{
public:
    Renderer() = default;
    ~Renderer();

    bool Initialize(HWND hwnd, UINT width, UINT height);
    void BeginFrame(float r = 0.1f, float g = 0.2f, float b = 0.4f, float a = 1.0f);
    void EndFrame();
    void SetVSync(bool enabled) { myVSync = enabled; }
    void CleanUp();

    // Getters for when you start drawing triangles & shaders
    ID3D11Device* GetDevice() const { return myDevice.Get(); }
    ID3D11DeviceContext* GetContext() const { return myDeviceContext.Get(); }
    IDXGISwapChain* GetSwapChain() const { return mySwapChain.Get(); }
    ID3D11RenderTargetView* GetRenderTargetView() const { return myRenderTargetView.Get(); }

    void CreateDepthBuffer(UINT width, UINT height);
    void CreateDepthStencilState();

    void Resize(UINT width, UINT height);

    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;
private:
    void CreateRenderTarget();
    void CreateViewport(UINT width, UINT height);

    ComPtr<ID3D11Device> myDevice;
    ComPtr<ID3D11DeviceContext> myDeviceContext;
    ComPtr<IDXGISwapChain> mySwapChain;
    ComPtr<ID3D11RenderTargetView> myRenderTargetView;


    Microsoft::WRL::ComPtr<ID3D11Texture2D> myDepthBuffer;

    Microsoft::WRL::ComPtr<ID3D11DepthStencilView> myDepthStencilView;

    Microsoft::WRL::ComPtr<ID3D11DepthStencilState> myDepthStencilState;


    bool myVSync = true;
    D3D11_VIEWPORT myViewport = {};
};

