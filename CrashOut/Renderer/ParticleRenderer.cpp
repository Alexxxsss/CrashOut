#include "ParticleRenderer.h"
#include "Camera.h"
#include "DXError.h"
#include "Texture.h"
#include "Core/AssetPath.h"
#include "Core/AssetPack.h"
#include "Core/Profiler.h"
#include "Ecs/Components.h"
#include "Ecs/Registry.h"
#include "Particles/ParticleSystemComponent.h"
#include "Particles/ParticleTexturePath.h"
#include "Resources/ResourceManager.h"
#include <DirectXCollision.h>
#include <d3dcompiler.h>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <type_traits>
#include <utility>
#include <functional>
#include <iostream>

namespace CrashOut
{
    using namespace DirectX;
    using Microsoft::WRL::ComPtr;

    namespace
    {
        ComPtr<ID3DBlob> CompileParticleShader(const char* entry, const char* target)
        {
            const auto path = AssetPath(L"Shaders/Particles.hlsl");
            return AssetPack::LoadOrCompileShader(path, entry, target, D3DCOMPILE_ENABLE_STRICTNESS);
        }

        float Lerp(float a, float b, float t) { return a+(b-a)*t; }
    }

    void ParticleRenderer::EnsureResources(ID3D11Device* device)
    {
        if (myDevice.Get() == device && mySampler) return;
        // Initialize atomically so a failed creation cannot leave a partial cache.
        ParticleRenderer fresh;
        fresh.myDevice = device;
        const auto vs = CompileParticleShader("VSMain", "vs_5_0");
        const auto ps = CompileParticleShader("PSMain", "ps_5_0");
        DX::Check(device->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(),
            nullptr, fresh.myVS.GetAddressOf()));
        DX::Check(device->CreatePixelShader(ps->GetBufferPointer(), ps->GetBufferSize(),
            nullptr, fresh.myPS.GetAddressOf()));

        const D3D11_INPUT_ELEMENT_DESC elements[] = {
            {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(Instance, center), D3D11_INPUT_PER_INSTANCE_DATA, 1},
            {"SIZE", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(Instance, size), D3D11_INPUT_PER_INSTANCE_DATA, 1},
            {"COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(Instance, color), D3D11_INPUT_PER_INSTANCE_DATA, 1},
            {"ROTATION", 0, DXGI_FORMAT_R32_FLOAT, 0, offsetof(Instance, rotation), D3D11_INPUT_PER_INSTANCE_DATA, 1},
            {"TEXTURED", 0, DXGI_FORMAT_R32_FLOAT, 0, offsetof(Instance, textured), D3D11_INPUT_PER_INSTANCE_DATA, 1}
        };
        DX::Check(device->CreateInputLayout(elements, ARRAYSIZE(elements),
            vs->GetBufferPointer(), vs->GetBufferSize(), fresh.myLayout.GetAddressOf()));

        D3D11_BUFFER_DESC buffer{};
        buffer.Usage = D3D11_USAGE_DYNAMIC;
        buffer.ByteWidth = BatchCapacity * sizeof(Instance);
        buffer.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        buffer.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        DX::Check(device->CreateBuffer(&buffer, nullptr, fresh.myInstances.GetAddressOf()));
        buffer = {};
        buffer.ByteWidth = sizeof(XMFLOAT4X4);
        buffer.Usage = D3D11_USAGE_DEFAULT;
        buffer.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        DX::Check(device->CreateBuffer(&buffer, nullptr, fresh.myProjection.GetAddressOf()));

        D3D11_BLEND_DESC blend{};
        auto& rt = blend.RenderTarget[0];
        rt.BlendEnable = TRUE;
        rt.SrcBlend = D3D11_BLEND_SRC_ALPHA;
        rt.DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
        rt.BlendOp = D3D11_BLEND_OP_ADD;
        rt.SrcBlendAlpha = D3D11_BLEND_ONE;
        rt.DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
        rt.BlendOpAlpha = D3D11_BLEND_OP_ADD;
        rt.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
        DX::Check(device->CreateBlendState(&blend, fresh.myAlpha.GetAddressOf()));
        rt.DestBlend = D3D11_BLEND_ONE;
        rt.SrcBlendAlpha = D3D11_BLEND_ZERO;
        rt.DestBlendAlpha = D3D11_BLEND_ONE;
        DX::Check(device->CreateBlendState(&blend, fresh.myAdditive.GetAddressOf()));

        D3D11_DEPTH_STENCIL_DESC depth{};
        depth.DepthEnable = TRUE;
        depth.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
        depth.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
        DX::Check(device->CreateDepthStencilState(&depth, fresh.myDepth.GetAddressOf()));

        D3D11_RASTERIZER_DESC raster{};
        raster.FillMode = D3D11_FILL_SOLID;
        raster.CullMode = D3D11_CULL_NONE;
        raster.DepthClipEnable = TRUE;
        DX::Check(device->CreateRasterizerState(&raster, fresh.myRaster.GetAddressOf()));

        D3D11_SAMPLER_DESC sampler{};
        sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        sampler.ComparisonFunc = D3D11_COMPARISON_NEVER;
        sampler.MaxAnisotropy = 1;
        sampler.MaxLOD = D3D11_FLOAT32_MAX;
        DX::Check(device->CreateSamplerState(&sampler, fresh.mySampler.GetAddressOf()));

        fresh.myDraws.swap(myDraws);
        *this = std::move(fresh);
    }

    bool ParticleRenderer::Render(Registry& registry, const Camera& camera,
        ID3D11DeviceContext* context, ResourceManager* resources)
    {
        auto* pool = registry.GetPool<ParticleSystemComponent>();
        if (!pool) return false;
        myDraws.clear();
        const auto view = camera.GetView();
        BoundingFrustum frustum;
        BoundingFrustum::CreateFromMatrix(frustum, camera.GetProjection());

        for (auto& [entity, emitter] : pool->data)
        {
            if (!emitter.enabled || !IsEntityActive(registry, entity) ||
                !emitter.IsValid() || emitter.runtime.particles.empty()) continue;
            auto& state = emitter.runtime;
            if (resources && state.loadedTexturePath != emitter.texturePath)
            {
                state.texture.reset();
                state.loadedTexturePath = emitter.texturePath;
                if (!emitter.texturePath.empty())
                {
                    try
                    {
                        const auto path = ParticleTexturePath(emitter.texturePath);
                        state.texture = resources->LoadTexture(resources->ResolveAssetPath(path).wstring());
                    }
                    catch (const std::exception& e)
                    {
                        std::cerr << "[Particles] " << e.what() << '\n';
                    }
                }
            }
            auto* texture = resources && state.texture ? state.texture->GetShaderResourceView() : nullptr;
            for (const auto& p : state.particles)
            {
                const float t = std::clamp(p.age/p.lifetime, 0.0f, 1.0f);
                float baseSize = Lerp(emitter.startSize, emitter.endSize, t);
                switch (emitter.sizeCurve)
                {
                case ParticleSizeCurve::EaseIn:
                {
                    baseSize = Lerp(emitter.startSize, emitter.endSize, t * t);
                    break;
                }
                case ParticleSizeCurve::EaseOut:
                {
                    const float inv = 1.0f - t;
                    baseSize = Lerp(emitter.startSize, emitter.endSize, 1.0f - inv * inv);
                    break;
                }
                case ParticleSizeCurve::SmoothStep:
                {
                    baseSize = Lerp(emitter.startSize, emitter.endSize, t * t * (3.0f - 2.0f * t));
                    break;
                }
                case ParticleSizeCurve::GrowAndShrink:
                {
                    baseSize = (std::max)(emitter.startSize, emitter.endSize) * std::sin(t * 3.14159265359f);
                    break;
                }
                case ParticleSizeCurve::PopInShrinkOut:
                {
                    const float pop = (std::min)(1.0f, t / 0.15f);
                    baseSize = (std::max)(emitter.startSize, emitter.endSize) * pop * (1.0f - t);
                    break;
                }
                case ParticleSizeCurve::Linear:
                default:
                {
                    break;
                }
                }
                const float size = baseSize * emitter.sizeMultiplier * p.sizeScale;
                const float sizeX = size * emitter.sizeScaleX;
                const float sizeY = size * emitter.sizeScaleY;
                const float alpha = Lerp(emitter.startColor.a, emitter.endColor.a, t);
                if ((sizeX <= 0 && sizeY <= 0) || alpha <= 0) continue;
                XMFLOAT3 center;
                XMStoreFloat3(&center, XMVector3TransformCoord(
                    XMVectorSet(p.position.x, p.position.y, p.position.z, 1), view));
                if (!std::isfinite(center.x) || !std::isfinite(center.y) || !std::isfinite(center.z))
                    continue;
                const float cullRadius = std::hypot(sizeX, sizeY) * 0.5f;
                if (!frustum.Intersects(BoundingSphere(center, cullRadius))) continue;
                const XMFLOAT4 color{Lerp(emitter.startColor.r, emitter.endColor.r, t),
                    Lerp(emitter.startColor.g, emitter.endColor.g, t),
                    Lerp(emitter.startColor.b, emitter.endColor.b, t), alpha};
                myDraws.push_back({{center, {sizeX, sizeY}, color, p.rotation, texture ? 1.0f : 0.0f},
                    texture, emitter.additive});
            }
        }
        if (myDraws.empty()) return false;
        Profiler::Scope timing(Profiler::Stage::Transparent);
        // Alpha billboards are sorted across emitters. Additive billboards
        // commute with each other, so group those by texture for larger batches.
        std::sort(myDraws.begin(), myDraws.end(), [](const DrawItem& a, const DrawItem& b) {
            if (a.additive != b.additive) return !a.additive;
            if (a.additive) return std::less<ID3D11ShaderResourceView*>{}(a.texture, b.texture);
            return a.instance.center.z > b.instance.center.z;
        });

        ComPtr<ID3D11Device> device;
        context->GetDevice(device.GetAddressOf());
        EnsureResources(device.Get());

        XMFLOAT4X4 projection;
        XMStoreFloat4x4(&projection, camera.GetProjection());
        context->UpdateSubresource(myProjection.Get(), 0, nullptr, &projection, 0, 0);

        // RenderSystem restores its own raster, blend, depth and default shaders
        // after this pass. Restore other bindings touched here as well.
        ComPtr<ID3D11ShaderResourceView> oldTexture;
        ComPtr<ID3D11SamplerState> oldSampler;
        ComPtr<ID3D11Buffer> oldVB;
        UINT oldStride = 0, oldOffset = 0;
        D3D11_PRIMITIVE_TOPOLOGY oldTopology;
        context->PSGetShaderResources(0, 1, oldTexture.GetAddressOf());
        context->PSGetSamplers(0, 1, oldSampler.GetAddressOf());
        context->IAGetVertexBuffers(0, 1, oldVB.GetAddressOf(), &oldStride, &oldOffset);
        context->IAGetPrimitiveTopology(&oldTopology);

        context->IASetInputLayout(myLayout.Get());
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        context->VSSetShader(myVS.Get(), nullptr, 0);
        context->PSSetShader(myPS.Get(), nullptr, 0);
        context->VSSetConstantBuffers(0, 1, myProjection.GetAddressOf());
        context->PSSetSamplers(0, 1, mySampler.GetAddressOf());
        context->RSSetState(myRaster.Get());
        context->OMSetDepthStencilState(myDepth.Get(), 0);

        const UINT stride = sizeof(Instance), offset = 0;
        context->IASetVertexBuffers(0, 1, myInstances.GetAddressOf(), &stride, &offset);

        // Upload contiguous chunks once, then draw adjacent same-state ranges.
        // Even many emitters sharing a texture can be drawn together.
        for (std::size_t base = 0; base < myDraws.size();)
        {
            const auto count = static_cast<UINT>((std::min)(
                static_cast<std::size_t>(BatchCapacity), myDraws.size()-base));
            D3D11_MAPPED_SUBRESOURCE mapped{};
            DX::Check(context->Map(myInstances.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped));
            static_assert(std::is_trivially_copyable_v<Instance>);
            auto* target = static_cast<unsigned char*>(mapped.pData);
            for (UINT i = 0; i < count; ++i)
                std::memcpy(target+i*sizeof(Instance), &myDraws[base+i].instance, sizeof(Instance));
            context->Unmap(myInstances.Get(), 0);
            for (UINT first = 0; first < count;)
            {
                const auto& item = myDraws[base+first];
                UINT end = first+1;
                while (end < count && myDraws[base+end].texture == item.texture &&
                    myDraws[base+end].additive == item.additive) ++end;
                context->OMSetBlendState(item.additive ? myAdditive.Get() : myAlpha.Get(), nullptr, 0xffffffff);
                auto* srv = item.texture;
                context->PSSetShaderResources(0, 1, &srv);
                context->DrawInstanced(6, end-first, 0, first);
                first = end;
            }
            base += count;
        }

        context->PSSetShaderResources(0, 1, oldTexture.GetAddressOf());
        context->PSSetSamplers(0, 1, oldSampler.GetAddressOf());
        context->IASetVertexBuffers(0, 1, oldVB.GetAddressOf(), &oldStride, &oldOffset);
        context->IASetPrimitiveTopology(oldTopology);
        return true;
    }
}
