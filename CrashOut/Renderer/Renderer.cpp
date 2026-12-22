#include "Renderer.h"
#include <iostream>

Renderer::~Renderer()
{
    if (mySwapChain) mySwapChain->SetFullscreenState(FALSE, nullptr);
}

bool Renderer::Initialize(HWND hwnd, UINT width, UINT height)
{
    // 1. Describe the Swap Chain
    DXGI_SWAP_CHAIN_DESC scd = {};
    scd.BufferCount = 1;
    scd.BufferDesc.Width = width;
    scd.BufferDesc.Height = height;
    scd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    scd.BufferDesc.RefreshRate.Numerator = 60;
    scd.BufferDesc.RefreshRate.Denominator = 1;
    scd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    scd.OutputWindow = hwnd;
    scd.SampleDesc.Count = 1;       // 1 = No multisampling
    scd.SampleDesc.Quality = 0;
    scd.Windowed = TRUE;
    scd.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH;

    UINT createDeviceFlags = 0;
#if defined(_DEBUG)
    createDeviceFlags |= D3D11_CREATE_DEVICE_DEBUG;
#endif

    D3D_FEATURE_LEVEL featureLevels[] = {
        D3D_FEATURE_LEVEL_11_1,
        D3D_FEATURE_LEVEL_11_0
    };
    D3D_FEATURE_LEVEL featureLevel;

    // 2. Create the Device, Device Context, and Swap Chain
    HRESULT hr = D3D11CreateDeviceAndSwapChain(
        nullptr,                   // Primary graphics adapter
        D3D_DRIVER_TYPE_HARDWARE,  // Hardware acceleration
        nullptr,
        createDeviceFlags,
        featureLevels,
        ARRAYSIZE(featureLevels),
        D3D11_SDK_VERSION,
        &scd,
        mySwapChain.GetAddressOf(),
        myDevice.GetAddressOf(),
        &featureLevel,
        myDeviceContext.GetAddressOf()
    );

    if (FAILED(hr))
    {
        std::cerr << "Failed to create Direct3D Device and Swap Chain! HR: " << std::hex << hr << std::endl;
        return false;
    }

    CreateRenderTarget();
    CreateDepthBuffer(width, height);
    CreateDepthStencilState();
    CreateViewport(width, height);

    myDeviceContext->OMSetRenderTargets(
        1,
        myRenderTargetView.GetAddressOf(),
        myDepthStencilView.Get()
    );

    myDeviceContext->OMSetDepthStencilState(
        myDepthStencilState.Get(),
        0
    );

    std::cout << "DirectX 11 initialized successfully."
        << std::endl;

    return true;
}


void Renderer::BeginFrame(float r, float g, float b, float a)
{
    const float clearColor[4] = { r, g, b, a };
    myDeviceContext->ClearRenderTargetView(myRenderTargetView.Get(), clearColor);

    if (myDepthStencilView)
    {
        myDeviceContext->ClearDepthStencilView(
            myDepthStencilView.Get(),
            D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL,
            1.0f, // Clear depth to 1.0 (furthest away)
            0     // Stencil clear value
        );
    }

    // Re-bind both views
    myDeviceContext->OMSetRenderTargets(1, myRenderTargetView.GetAddressOf(), myDepthStencilView.Get());
}

void Renderer::EndFrame()
{
    // Respect the standalone project setting (editor defaults to VSync on).
    mySwapChain->Present(myVSync ? 1 : 0, 0);
}

void Renderer::CleanUp()
{
    if (mySwapChain) mySwapChain->SetFullscreenState(FALSE, nullptr);
    // ComPtr cleans up automatically, but you can explicitly reset or release state if needed
    if (myDeviceContext)
    {
        myDeviceContext->ClearState();
    }
}


void Renderer::CreateDepthBuffer(UINT width, UINT height)
{
    D3D11_TEXTURE2D_DESC depthDesc = {};

    depthDesc.Width = width;
    depthDesc.Height = height;
    depthDesc.MipLevels = 1;
    depthDesc.ArraySize = 1;

    depthDesc.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;

    depthDesc.SampleDesc.Count = 1;
    depthDesc.SampleDesc.Quality = 0;

    depthDesc.Usage = D3D11_USAGE_DEFAULT;

    depthDesc.BindFlags =
        D3D11_BIND_DEPTH_STENCIL;

    HRESULT hr = myDevice->CreateTexture2D(
        &depthDesc,
        nullptr,
        &myDepthBuffer
    );

    if (FAILED(hr))
        throw std::runtime_error("Failed to create depth buffer");

    hr = myDevice->CreateDepthStencilView(
        myDepthBuffer.Get(),
        nullptr,
        &myDepthStencilView
    );

    if (FAILED(hr))
        throw std::runtime_error("Failed to create depth stencil view");
}



void Renderer::CreateDepthStencilState()
{
    D3D11_DEPTH_STENCIL_DESC desc = {};

    desc.DepthEnable = TRUE;

    desc.DepthWriteMask =
        D3D11_DEPTH_WRITE_MASK_ALL;

    desc.DepthFunc = D3D11_COMPARISON_LESS;

    desc.StencilEnable = FALSE;

    HRESULT hr = myDevice->CreateDepthStencilState(
        &desc,
        &myDepthStencilState
    );

    if (FAILED(hr))
        throw std::runtime_error("Failed to create depth state");
}


void Renderer::CreateRenderTarget()
{
    ComPtr<ID3D11Texture2D> backBuffer;

    DX::Check(mySwapChain->GetBuffer(
        0,
        IID_PPV_ARGS(backBuffer.GetAddressOf())
    ));

    DX::Check(myDevice->CreateRenderTargetView(
        backBuffer.Get(),
        nullptr,
        myRenderTargetView.ReleaseAndGetAddressOf()
    ));
}


void Renderer::CreateViewport(UINT width, UINT height)
{
    myViewport.TopLeftX = 0.0f;
    myViewport.TopLeftY = 0.0f;

    myViewport.Width = static_cast<float>(width);
    myViewport.Height = static_cast<float>(height);

    myViewport.MinDepth = 0.0f;
    myViewport.MaxDepth = 1.0f;

    myDeviceContext->RSSetViewports(
        1, &myViewport
    );
}


void Renderer::Resize(UINT width, UINT height)
{
    if (!mySwapChain || width == 0 || height == 0)
        return;

    // 1. Unbind the current render targets.
    myDeviceContext->OMSetRenderTargets(
        0, nullptr, nullptr
    );

    // 2. Release old size-dependent resources.
    myRenderTargetView.Reset();
    myDepthStencilView.Reset();
    myDepthBuffer.Reset();

    // 3. Resize the swap chain.
    DXGI_SWAP_CHAIN_DESC desc = {};

    DX::Check(mySwapChain->GetDesc(&desc));

    DX::Check(mySwapChain->ResizeBuffers(
        0,
        width,
        height,
        DXGI_FORMAT_UNKNOWN,
        desc.Flags
    ));

    // 4. Recreate the resources.
    CreateRenderTarget();
    CreateDepthBuffer(width, height);
    CreateViewport(width, height);

    // 5. Bind the new render targets.
    myDeviceContext->OMSetRenderTargets(
        1,
        myRenderTargetView.GetAddressOf(),
        myDepthStencilView.Get()
    );

    std::cout << "Renderer resized: "
        << width << " x " << height
        << std::endl;
}
