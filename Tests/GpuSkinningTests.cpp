#include "TestSupport.h"
#include "Renderer/Model.h"
#include "Renderer/GpuSkinning.h"
#include <DirectXMath.h>
#include <cmath>
#include <iostream>

using namespace DirectX;
using namespace CrashOut;
using Microsoft::WRL::ComPtr;

namespace
{
    bool Near(float a, float b) { return std::abs(a - b) < 0.0001f; }

    SkinMatrix MakeMatrix(FXMMATRIX transform)
    {
        SkinMatrix result;
        XMStoreFloat4x4(&result.position, transform);
        XMStoreFloat4x4(&result.normal, XMMatrixTranspose(XMMatrixInverse(nullptr, transform)));
        return result;
    }

    void CheckVertices(ID3D11Device* device, ID3D11DeviceContext* context,
        ID3D11Buffer* output, const std::vector<Vertex>& source,
        const std::vector<std::vector<SkinInfluence>>& influences,
        const std::vector<SkinMatrix>& palette)
    {
        D3D11_BUFFER_DESC desc{};
        output->GetDesc(&desc);
        CHECK((desc.BindFlags & D3D11_BIND_VERTEX_BUFFER) != 0);
        desc.BindFlags = 0;
        desc.MiscFlags = 0;
        desc.StructureByteStride = 0;
        desc.Usage = D3D11_USAGE_STAGING;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        ComPtr<ID3D11Buffer> staging;
        CHECK(SUCCEEDED(device->CreateBuffer(&desc, nullptr, staging.GetAddressOf())));
        context->CopyResource(staging.Get(), output);
        D3D11_MAPPED_SUBRESOURCE mapped{};
        CHECK(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
        const auto* actual = static_cast<const Vertex*>(mapped.pData);
        bool match = true;
        for (size_t i = 0; i < source.size(); ++i)
        {
            const auto& v = source[i];
            auto p = XMVectorSet(v.position.x, v.position.y, v.position.z, 1);
            auto n = XMVectorSet(v.normal.x, v.normal.y, v.normal.z, 0);
            auto xp = XMVectorZero(), xn = XMVectorZero();
            for (const auto& w : influences[i])
            {
                xp = XMVectorAdd(xp, XMVectorScale(
                    XMVector3TransformCoord(p, XMLoadFloat4x4(&palette[w.binding].position)), w.weight));
                xn = XMVectorAdd(xn, XMVectorScale(
                    XMVector3TransformNormal(n, XMLoadFloat4x4(&palette[w.binding].normal)), w.weight));
            }
            xn = XMVectorGetX(XMVector3LengthSq(xn)) > 1e-12f ? XMVector3Normalize(xn) : n;
            const auto& a = actual[i];
            match &= Near(a.position.x, XMVectorGetX(xp)) && Near(a.position.y, XMVectorGetY(xp)) &&
                Near(a.position.z, XMVectorGetZ(xp)) && Near(a.normal.x, XMVectorGetX(xn)) &&
                Near(a.normal.y, XMVectorGetY(xn)) && Near(a.normal.z, XMVectorGetZ(xn)) &&
                Near(a.texture.u, v.texture.u) && Near(a.texture.v, v.texture.v);
        }
        context->Unmap(staging.Get(), 0);
        CHECK(match);
    }
}

int main()
{
    try
    {
        // WARP runs D3D11 in software: no discrete GPU or window needed.
        ComPtr<ID3D11Device> device;
        ComPtr<ID3D11DeviceContext> context;
        D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
        CHECK(SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0,
            &level, 1, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr, context.GetAddressOf())));

        std::vector<Vertex> source;
        std::vector<std::vector<SkinInfluence>> influences;
        for (unsigned i = 0; i < 65; ++i) // Exercise a partial 64-thread group.
        {
            source.push_back({VertexPosition(static_cast<float>(i), 2, -3), VertexTextureUV(0.25f, 0.75f), VertexNormal(0.6f, 0.8f, 0)});
            influences.push_back({{0, .1f}, {1, .2f}, {2, .15f}, {3, .15f}, {4, .4f}});
        }
        influences[0] = {{0, 1}};
        influences[1] = {}; // Match CPU behavior for an empty range.
        std::vector<SkinMatrix> palette{
            MakeMatrix(XMMatrixIdentity()),
            MakeMatrix(XMMatrixScaling(2, 1, 0.5f) * XMMatrixTranslation(2, 3, 4)),
            MakeMatrix(XMMatrixRotationY(.5f)),
            MakeMatrix(XMMatrixRotationZ(.3f) * XMMatrixTranslation(-1, 5, 2)),
            MakeMatrix(XMMatrixTranslation(6, -2, 3))
        };
        GpuSkinning gpu;
        gpu.Initialize(device.Get(), std::filesystem::path(CRASHOUT_SOURCE_DIR) / "CrashOut/Shaders/Skinning.hlsl",
            source, influences, palette.size());
        gpu.Deform(context.Get(), palette);
        CheckVertices(device.Get(), context.Get(), gpu.GetVertexBuffer(), source, influences, palette);

        // Simulate the output still bound by an earlier graphics pass, then
        // skin a second pose for a different entity sharing the same model.
        auto* output = gpu.GetVertexBuffer();
        UINT stride = sizeof(Vertex), offset = 0;
        context->IASetVertexBuffers(0, 1, &output, &stride, &offset);
        palette[4] = MakeMatrix(XMMatrixScaling(1, 2, 3) * XMMatrixTranslation(-4, 7, 9));
        gpu.Deform(context.Get(), palette);
        CheckVertices(device.Get(), context.Get(), gpu.GetVertexBuffer(), source, influences, palette);

        // The compute output must no longer be UAV-bound once ready to draw.
        ComPtr<ID3D11UnorderedAccessView> bound;
        context->CSGetUnorderedAccessViews(0, 1, bound.GetAddressOf());
        CHECK(!bound);
        return 0;
    }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
