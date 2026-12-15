#pragma once
#include "TerrainComponent.h"
#include <DirectXMath.h>
#include <DirectXCollision.h>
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
        // xy = tile size, w = texture present. Colors contain the tint or
        // fallback color when the layer has no albedo texture.
        std::array<DirectX::XMFLOAT4,TerrainGroundTextureCount> layers{},colors{};
        std::array<DirectX::XMFLOAT4,TerrainGroundWeightGroups> weights{};
        DirectX::XMFLOAT4 anchor{};
    };
    using TerrainGroundViews=std::array<Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>,TerrainGroundTextureCount>;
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
        // Instanced main/shadow batches share the cached placement format
        // and animation constants; off-screen shadow casters use their own list.
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> instances;
        uint32_t instanceCount = 0;
        bool mainPass = true;
        Microsoft::WRL::ComPtr<ID3D11Buffer> foliageConstants;
        // Terrain-local conservative bounds of shadow-casting spatial groups.
        std::vector<DirectX::BoundingBox> shadowBounds;
        std::shared_ptr<const TerrainGroundViews> groundViews;
    };
    class TerrainSystem
    {
    public:
        // Only active chunks own generated models and splat textures.
        std::vector<TerrainDraw> Prepare(Registry& registry, ResourceManager& resources,
            const DirectX::XMFLOAT3& eye, DirectX::FXMMATRIX view,
            const DirectX::BoundingFrustum& frustum);
        static void Draw(const std::vector<TerrainDraw>& draws, Shader& standard,
            DirectX::FXMMATRIX viewProjection, const DirectX::XMFLOAT3& eye,
            ID3D11RasterizerState* normalRaster,ID3D11RasterizerState* cutoutRaster);
        static bool Raycast(const TerrainComponent& terrain, DirectX::FXMVECTOR localOrigin,
            DirectX::FXMVECTOR unitLocalDirection, float& distance);
        static size_t LoadedChunks(const TerrainComponent& terrain);
        static const std::string& Error(const TerrainComponent& terrain);
    };
}
