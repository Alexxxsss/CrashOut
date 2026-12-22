#include "Core/Profiler.h"
#include "Core/AssetPack.h"
#include "Core/Debug.h"
#include "Shader.h"
#include "Renderer.h"
#include "DXError.h"

#include <d3dcompiler.h>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>


namespace
{
    Microsoft::WRL::ComPtr<ID3DBlob> CompileShader(
        const std::filesystem::path& aPath,
        const char* aEntryPoint,
        const char* aTarget)
    {
        UINT flags = D3DCOMPILE_ENABLE_STRICTNESS;

#ifdef _DEBUG
        flags |= D3DCOMPILE_DEBUG;
        flags |= D3DCOMPILE_SKIP_OPTIMIZATION;
#else
        flags |= D3DCOMPILE_OPTIMIZATION_LEVEL3;
#endif

        std::string diagnostics;
        auto shaderBlob = CrashOut::AssetPack::LoadOrCompileShader(
            aPath, aEntryPoint, aTarget, flags, &diagnostics);

        if (!diagnostics.empty())
        {
            CrashOut::Debug::LogWarning(diagnostics, "Shader");
        }

        return shaderBlob;
    }
}


Shader::~Shader() = default;

void Shader::Init(Renderer* renderer)
{
    myRenderer = renderer;
}


void Shader::LoadVertexShader(const std::filesystem::path& aPath)
{
    ID3D11Device* device =
        myRenderer->GetDevice();

    auto shaderBlob = CompileShader(
        aPath,
        "main",
        "vs_5_0"
    );

    DX::Check(
        device->CreateVertexShader(
            shaderBlob->GetBufferPointer(),
            shaderBlob->GetBufferSize(),
            nullptr,
            myVertexShader.ReleaseAndGetAddressOf()
        ),
        "Failed to create vertex shader"
    );

    D3D11_INPUT_ELEMENT_DESC layout[] =
    {
        {
            "POSITION",
            0,
            DXGI_FORMAT_R32G32B32_FLOAT,
            0,
            0,
            D3D11_INPUT_PER_VERTEX_DATA,
            0
        },
        {
            "TEXTURE",
            0,
            DXGI_FORMAT_R32G32_FLOAT,
            0,
            12,
            D3D11_INPUT_PER_VERTEX_DATA,
            0
        },
        {
            "NORMAL",
            0,
            DXGI_FORMAT_R32G32B32_FLOAT,
            0,
            20, // position (12 bytes) + UV (8 bytes)
            D3D11_INPUT_PER_VERTEX_DATA,
            0
        }
    };

    DX::Check(
        device->CreateInputLayout(
            layout,
            ARRAYSIZE(layout),
            shaderBlob->GetBufferPointer(),
            shaderBlob->GetBufferSize(),
            myVertexLayout.ReleaseAndGetAddressOf()
        ),
        "Failed to create vertex input layout"
    );
}




void Shader::LoadPixelShader(const std::filesystem::path& aPath)
{
    ID3D11Device* device =
        myRenderer->GetDevice();

    auto shaderBlob = CompileShader(
        aPath,
        "main",
        "ps_5_0"
    );

    DX::Check(
        device->CreatePixelShader(
            shaderBlob->GetBufferPointer(),
            shaderBlob->GetBufferSize(),
            nullptr,
            myPixelShader.ReleaseAndGetAddressOf()
        ),
        "Failed to create pixel shader"
    );
}




void Shader::CreateObjectConstantBuffer()
{
    ID3D11Device* device =
        myRenderer->GetDevice();

    D3D11_BUFFER_DESC bd = {};

    bd.Usage = D3D11_USAGE_DEFAULT;
    bd.ByteWidth = sizeof(ObjectConstantBuffer);
    bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;

    DX::Check(
        device->CreateBuffer(
            &bd,
            nullptr,
            myObjectConstantBuffer
            .ReleaseAndGetAddressOf()
        ),
        "Failed to create MVP constant buffer"
    );
}


void Shader::UpdateObjectBuffer(DirectX::XMMATRIX world,
    DirectX::XMMATRIX modelViewProjection)
{
    ObjectConstantBuffer buffer = {};
    buffer.modelViewProjection = DirectX::XMMatrixTranspose(modelViewProjection);
    buffer.world = DirectX::XMMatrixTranspose(world);

    // Inverse-transpose is needed for correct normals on non-uniformly
    // scaled objects (your floor is one such object).
    const DirectX::XMMATRIX normalMatrix =
        DirectX::XMMatrixTranspose(DirectX::XMMatrixInverse(nullptr, world));
    buffer.worldInverseTranspose = DirectX::XMMatrixTranspose(normalMatrix);

    myRenderer->GetContext()->UpdateSubresource(
        myObjectConstantBuffer.Get(), 0, nullptr, &buffer, 0, 0);
}





void Shader::Use()
{
    if (auto* sample = CrashOut::Profiler::GetFrame()) ++sample->shaderUses;
    ID3D11DeviceContext* context =
        myRenderer->GetContext();

    context->IASetInputLayout(
        myVertexLayout.Get()
    );

    context->VSSetShader(
        myVertexShader.Get(),
        nullptr,
        0
    );

    context->PSSetShader(
        myPixelShader.Get(),
        nullptr,
        0
    );

    context->VSSetConstantBuffers(
        0,
        1,
        myObjectConstantBuffer
        .GetAddressOf()
    );
}
