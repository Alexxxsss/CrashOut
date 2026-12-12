#pragma once
#include "Renderer/MaterialAsset.h"
#include <array>
#include <filesystem>
#include <vector>
#include <cstdint>

struct aiScene;
namespace CrashOut
{
    struct FbxTextureData
    {
        std::string name;
        std::string extension;
        std::filesystem::path source; // External file, if available.
        std::vector<uint8_t> bytes; // Embedded encoded image.
    };
    struct FbxMaterialData
    {
        std::string name;
        MaterialAsset settings;
        std::array<int,6> textures{{-1,-1,-1,-1,-1,-1}};
    };
    struct FbxMaterials
    {
        std::vector<FbxTextureData> textures;
        std::vector<FbxMaterialData> materials;
    };
    FbxMaterials ReadFbxMaterials(const aiScene& scene, const std::filesystem::path& file);
    // Writes alongside the FBX, beneath Assets; existing extracted files are preserved.
    std::string ExtractFbxAssets(const std::filesystem::path& file,
        const std::filesystem::path& projectRoot, bool materials);
}
