#pragma once
#include "TerrainComponent.h"
#include <DirectXMath.h>
#include <d3d11.h>
#include <wrl/client.h>
#include <memory>
#include <vector>

class Registry;
class ResourceManager;
class Model;
class Material;
class Shader;

namespace CrashOut
{
    // Shared PS b4 layout for terrain surfaces and ground-tinted cards.
    struct TerrainShaderData
    {
        DirectX::XMFLOAT4 tileX{},tileY{},weights{},anchor{};
    };
    struct TerrainDraw
    {
        std::shared_ptr<Model> model;
        std::shared_ptr<Material> material;
        DirectX::XMFLOAT4X4 world;
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> splat;
        bool shadow = true;
        Microsoft::WRL::ComPtr<ID3D11Buffer> terrainConstants;
        TerrainShaderData terrainData;
        Microsoft::WRL::ComPtr<ID3D11SamplerState> cardSampler;
    };
    class TerrainSystem
    {
    public:
        // Only active chunks own generated models and splat textures.
        std::vector<TerrainDraw> Prepare(Registry& registry, ResourceManager& resources,
            const DirectX::XMFLOAT3& eye);
        static void Draw(const std::vector<TerrainDraw>& draws, Shader& standard,
            DirectX::FXMMATRIX viewProjection, const DirectX::XMFLOAT3& eye);
        static bool Raycast(const TerrainComponent& terrain, DirectX::FXMVECTOR localOrigin,
            DirectX::FXMVECTOR unitLocalDirection, float& distance);
        static size_t LoadedChunks(const TerrainComponent& terrain);
        static const std::string& Error(const TerrainComponent& terrain);
    };
}
