#pragma once
#include <d3d11.h>
#include <wrl/client.h>
#include <DirectXMath.h>
#include <vector>

class Registry;
class ResourceManager;
class Camera;

namespace CrashOut
{
    class ParticleRenderer
    {
    public:
        // Draw after opaque/transparent scene geometry, before post processing.
        // Returns whether graphics state was changed.
        bool Render(Registry& registry, const Camera& camera,
            ID3D11DeviceContext* context, ResourceManager* resources);

    private:
        struct Instance
        {
            DirectX::XMFLOAT3 center;
            DirectX::XMFLOAT2 size;
            DirectX::XMFLOAT4 color;
            float rotation, textured;
        };
        struct DrawItem
        {
            Instance instance;
            ID3D11ShaderResourceView* texture = nullptr;
            bool additive = false;
        };

        // Reused scratch and a fixed-size streaming instance buffer. No GPU
        // buffer per emitter or draw call per particle.
        static constexpr UINT BatchCapacity = 8192;
        std::vector<DrawItem> myDraws;
        Microsoft::WRL::ComPtr<ID3D11Device> myDevice;
        Microsoft::WRL::ComPtr<ID3D11VertexShader> myVS;
        Microsoft::WRL::ComPtr<ID3D11PixelShader> myPS;
        Microsoft::WRL::ComPtr<ID3D11InputLayout> myLayout;
        Microsoft::WRL::ComPtr<ID3D11Buffer> myInstances, myProjection;
        Microsoft::WRL::ComPtr<ID3D11BlendState> myAlpha, myAdditive;
        Microsoft::WRL::ComPtr<ID3D11DepthStencilState> myDepth;
        Microsoft::WRL::ComPtr<ID3D11RasterizerState> myRaster;
        Microsoft::WRL::ComPtr<ID3D11SamplerState> mySampler;
        void EnsureResources(ID3D11Device* device);
    };
}
