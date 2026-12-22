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
    // Shared b4 layout for WaterVS.hlsl and Water.hlsl (112 bytes).
    struct TerrainWaterShaderData
    {
        DirectX::XMFLOAT4 timeLevel{};  // x: time, y: water level, z: style (0..3), w: opacity
        DirectX::XMFLOAT4 waves{};      // x: wave height, y: wave speed, z: wave scale, w: foam width
        DirectX::XMFLOAT4 bounds{};     // x: terrain width, y: terrain depth, z: minY, w: maxY
        DirectX::XMFLOAT4 shallow{};    // rgb: shallow color, w: hasHeightmap (0/1)
        DirectX::XMFLOAT4 deep{};       // rgb: deep color, w: extendEnabled (0/1)
        DirectX::XMFLOAT4 foam{};       // rgb: foam color, w: extendRange
        DirectX::XMFLOAT4 eye{};        // xyz: camera world pos, w: 0
    };
    struct TerrainWaterDraw
    {
        std::shared_ptr<Model> model;
        std::shared_ptr<Shader> shader;
        DirectX::XMFLOAT4X4 world;
        Microsoft::WRL::ComPtr<ID3D11Buffer> constants;
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> heightmap;
        Microsoft::WRL::ComPtr<ID3D11SamplerState> sampler;
        TerrainWaterShaderData data;
    };
    class TerrainSystem
    {
    public:
        // Only active chunks own generated models and splat textures.
        std::vector<TerrainDraw> Prepare(Registry& registry, ResourceManager& resources,
            const DirectX::XMFLOAT3& eye, DirectX::FXMMATRIX view,
            const DirectX::BoundingFrustum& frustum);
        std::vector<TerrainWaterDraw> PrepareWater(Registry& registry, ResourceManager& resources,
            const DirectX::XMFLOAT3& eye, DirectX::FXMMATRIX view,
            const DirectX::BoundingFrustum& frustum);
        static void Draw(const std::vector<TerrainDraw>& draws, Shader& standard,
            DirectX::FXMMATRIX viewProjection, const DirectX::XMFLOAT3& eye,
            ID3D11RasterizerState* normalRaster,ID3D11RasterizerState* cutoutRaster);
        static void DrawWater(const std::vector<TerrainWaterDraw>& draws,
            ID3D11DeviceContext* context,
            DirectX::FXMMATRIX viewProjection,
            ID3D11RasterizerState* doubleSidedRaster);
        static void ReloadWaterShader(TerrainComponent& terrain);
        static bool Raycast(const TerrainComponent& terrain, DirectX::FXMVECTOR localOrigin,
            DirectX::FXMVECTOR unitLocalDirection, float& distance);
        static std::vector<TerrainObjectFootprint> BuildTerrainObjectFootprints(
            const Registry& registry, uint64_t terrainEntity);
        static bool ApplyTerrainObjects(Registry& registry, uint64_t terrainEntity = 0);
        static std::vector<TerrainSplineData> BuildTerrainSplineData(
            const Registry& registry, uint64_t terrainEntity);
        static bool ApplyTerrainSplines(Registry& registry, uint64_t terrainEntity = 0, bool aRefreshFoliage = true);
        static size_t LoadedChunks(const TerrainComponent& terrain);
        static const std::string& Error(const TerrainComponent& terrain);
    };
}
