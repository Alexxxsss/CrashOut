#pragma once

#include <d3d11.h>
#include <wrl/client.h>
#include <filesystem>
#include <vector>
#include "Animation/Animation.h"

struct Vertex;

namespace CrashOut
{
    // Match Skinning.hlsl. DirectXMath uses row vectors and row-major storage.
    struct SkinMatrix
    {
        DirectX::XMFLOAT4X4 position;
        DirectX::XMFLOAT4X4 normal;
    };

    // A model owns immutable source vertices/influences and one writable
    // vertex buffer. Different poses can reuse it in immediate-context order.
    class GpuSkinning
    {
    public:
        void Initialize(ID3D11Device* device, const std::filesystem::path& shaderPath,
            const std::vector<Vertex>& vertices,
            const std::vector<std::vector<SkinInfluence>>& influences, size_t bindingCount);
        void Deform(ID3D11DeviceContext* context, const std::vector<SkinMatrix>& palette);
        ID3D11Buffer* GetVertexBuffer() const { return myOutput.Get(); }

    private:
        Microsoft::WRL::ComPtr<ID3D11ComputeShader> myShader;
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> mySource, myRanges, myInfluences, myPaletteView;
        Microsoft::WRL::ComPtr<ID3D11Buffer> myPalette, myOutput;
        Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> myOutputView;
        UINT myVertexCount = 0;
        size_t myBindingCount = 0;
    };
}
