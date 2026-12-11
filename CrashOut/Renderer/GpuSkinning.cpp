#include "GpuSkinning.h"
#include "Model.h"
#include "DXError.h"
#include <d3dcompiler.h>
#include <cstddef>
#include <limits>
#include <algorithm>
#include <type_traits>

using Microsoft::WRL::ComPtr;

namespace
{
    struct InfluenceRange { uint32_t first, count; };

    static_assert(std::is_standard_layout_v<Vertex>);
    static_assert(sizeof(Vertex) == 32 && offsetof(Vertex, position) == 0 &&
        offsetof(Vertex, texture) == 12 && offsetof(Vertex, normal) == 20);
    static_assert(sizeof(InfluenceRange) == 8);
    static_assert(sizeof(CrashOut::SkinInfluence) == 8 && offsetof(CrashOut::SkinInfluence, weight) == 4);
    static_assert(sizeof(CrashOut::SkinMatrix) == 128 && offsetof(CrashOut::SkinMatrix, normal) == 64);

    template<class T>
    ComPtr<ID3D11Buffer> StructuredBuffer(ID3D11Device* device, size_t count,
        const T* data, ID3D11ShaderResourceView** view)
    {
        if (!count || count > (std::numeric_limits<UINT>::max)() / sizeof(T))
            throw std::runtime_error("Invalid skinning buffer size");

        D3D11_BUFFER_DESC desc{};
        desc.ByteWidth = static_cast<UINT>(count * sizeof(T));
        desc.Usage = data ? D3D11_USAGE_IMMUTABLE : D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        desc.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
        desc.StructureByteStride = sizeof(T);

        D3D11_SUBRESOURCE_DATA init{};
        init.pSysMem = data;
        ComPtr<ID3D11Buffer> buffer;
        DX::Check(device->CreateBuffer(&desc, data ? &init : nullptr, buffer.GetAddressOf()),
            "Create skinning structured buffer");

        D3D11_SHADER_RESOURCE_VIEW_DESC srv{};
        srv.Format = DXGI_FORMAT_UNKNOWN;
        srv.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
        srv.Buffer.NumElements = static_cast<UINT>(count);
        DX::Check(device->CreateShaderResourceView(buffer.Get(), &srv, view),
            "Create skinning SRV");
        return buffer;
    }
}

namespace CrashOut
{
    void GpuSkinning::Initialize(ID3D11Device* device, const std::filesystem::path& shaderPath,
        const std::vector<Vertex>& vertices,
        const std::vector<std::vector<SkinInfluence>>& influences, size_t bindingCount)
    {
        if (!device || vertices.empty() || influences.size() != vertices.size() ||
            vertices.size() > (std::numeric_limits<UINT>::max)() / sizeof(Vertex) || !bindingCount)
            throw std::runtime_error("Invalid skinning mesh");

        // Store every influence, not just the first four: existing FBX weights
        // and their normalization are preserved exactly.
        std::vector<InfluenceRange> ranges;
        std::vector<SkinInfluence> flat;
        ranges.reserve(vertices.size());
        for (const auto& weights : influences)
        {
            constexpr size_t maxInfluences = (std::numeric_limits<UINT>::max)() / sizeof(SkinInfluence);
            if (weights.size() > maxInfluences - flat.size())
                throw std::runtime_error("Too many skinning influences");
            ranges.push_back({static_cast<uint32_t>(flat.size()), static_cast<uint32_t>(weights.size())});
            for (const auto& w : weights)
            {
                if (w.binding >= bindingCount)
                    throw std::runtime_error("Invalid skinning binding index");
                flat.push_back(w);
            }
        }
        // D3D11 disallows empty buffers. Empty ranges still perform zero iterations.
        if (flat.empty()) flat.push_back({0, 0});

        ComPtr<ID3DBlob> code, errors;
        const HRESULT hr = D3DCompileFromFile(shaderPath.c_str(), nullptr, D3D_COMPILE_STANDARD_FILE_INCLUDE,
            "main", "cs_5_0", D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3,
            0, code.GetAddressOf(), errors.GetAddressOf());
        if (FAILED(hr) && errors)
            throw std::runtime_error(std::string("Skinning shader: ") +
                static_cast<const char*>(errors->GetBufferPointer()));
        DX::Check(hr, "Compile skinning shader");
        DX::Check(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(),
            nullptr, myShader.ReleaseAndGetAddressOf()), "Create skinning compute shader");

        StructuredBuffer(device, vertices.size(), vertices.data(), mySource.ReleaseAndGetAddressOf());
        StructuredBuffer(device, ranges.size(), ranges.data(), myRanges.ReleaseAndGetAddressOf());
        StructuredBuffer(device, flat.size(), flat.data(), myInfluences.ReleaseAndGetAddressOf());
        myPalette = StructuredBuffer<SkinMatrix>(device, bindingCount, nullptr, myPaletteView.ReleaseAndGetAddressOf());

        // The raw UAV writes the existing 32-byte Vertex layout directly.
        // This buffer also binds to the input assembler; no readback or copy
        // is needed before drawing with the existing graphics shaders.
        D3D11_BUFFER_DESC output{};
        output.ByteWidth = static_cast<UINT>(vertices.size() * sizeof(Vertex));
        output.Usage = D3D11_USAGE_DEFAULT;
        output.BindFlags = D3D11_BIND_VERTEX_BUFFER | D3D11_BIND_UNORDERED_ACCESS;
        output.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS;
        DX::Check(device->CreateBuffer(&output, nullptr, myOutput.ReleaseAndGetAddressOf()),
            "Create GPU-skinned vertex buffer");

        D3D11_UNORDERED_ACCESS_VIEW_DESC uav{};
        uav.Format = DXGI_FORMAT_R32_TYPELESS;
        uav.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
        uav.Buffer.NumElements = output.ByteWidth / sizeof(uint32_t);
        uav.Buffer.Flags = D3D11_BUFFER_UAV_FLAG_RAW;
        DX::Check(device->CreateUnorderedAccessView(myOutput.Get(), &uav, myOutputView.ReleaseAndGetAddressOf()),
            "Create GPU-skinned vertex UAV");
        myVertexCount = static_cast<UINT>(vertices.size());
        myBindingCount = bindingCount;
    }

    void GpuSkinning::Deform(ID3D11DeviceContext* context, const std::vector<SkinMatrix>& palette)
    {
        if (!myShader || palette.size() != myBindingCount)
            throw std::runtime_error("Invalid skinning palette");

        // A previous draw may still have the output bound at IA slot 0.
        // D3D11 cannot bind one resource as an input and UAV simultaneously.
        ID3D11Buffer* emptyBuffer = nullptr;
        UINT zero = 0;
        context->IASetVertexBuffers(0, 1, &emptyBuffer, &zero, &zero);
        context->UpdateSubresource(myPalette.Get(), 0, nullptr, palette.data(), 0, 0);

        ID3D11ShaderResourceView* inputs[] = {mySource.Get(), myRanges.Get(),
            myInfluences.Get(), myPaletteView.Get()};
        context->CSSetShader(myShader.Get(), nullptr, 0);
        context->CSSetShaderResources(0, 4, inputs);
        context->CSSetUnorderedAccessViews(0, 1, myOutputView.GetAddressOf(), nullptr);
        constexpr UINT threads = 64;
        constexpr UINT maxGroups = D3D11_CS_DISPATCH_MAX_THREAD_GROUPS_PER_DIMENSION;
        const UINT groups = (myVertexCount + threads - 1) / threads;
        context->Dispatch((std::min)(groups, maxGroups), (groups + maxGroups - 1) / maxGroups, 1);

        // Release all compute bindings before binding the output as a vertex buffer.
        ID3D11UnorderedAccessView* emptyUav = nullptr;
        ID3D11ShaderResourceView* emptyInputs[4]{};
        context->CSSetUnorderedAccessViews(0, 1, &emptyUav, nullptr);
        context->CSSetShaderResources(0, 4, emptyInputs);
        context->CSSetShader(nullptr, nullptr, 0);
    }
}
