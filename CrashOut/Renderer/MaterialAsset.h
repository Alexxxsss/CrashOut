#pragma once
#include <DirectXMath.h>
#include <filesystem>
#include <string>

// All paths are UTF-8, relative to the project (or exported game) root.
struct MaterialAsset
{
    std::string albedo, normal, roughnessMap, metallicMap, occlusion, emissiveMap;
    std::string vertexShader, pixelShader;
    DirectX::XMFLOAT4 color{1,1,1,1};
    DirectX::XMFLOAT3 emission{0,0,0};
    DirectX::XMFLOAT2 tileSize{1,1}; // UV units per texture repeat
    DirectX::XMFLOAT4 customParameters{0,0,0,0};
    float normalStrength = 1, roughness = 0.65f, metallic = 0;
    // 0 = disabled; positive values use depth-writing alpha cutout instead of blending.
    float alphaCutoff = 0.0f;
    bool transparent = false;
    bool unlit = false;
    float emissionIntensity = 1.0f;

    void Validate() const;
    static MaterialAsset Load(const std::filesystem::path& path);
    void Save(const std::filesystem::path& path) const;
};
