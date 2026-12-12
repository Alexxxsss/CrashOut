#pragma once
#include "Renderer/Model.h"
#include "FbxMaterials.h"

namespace CrashOut
{
    struct FbxModelData
    {
        Skeleton skeleton;
        std::vector<AnimationClip> clips;
        std::vector<Vertex> vertices;
        std::vector<uint32_t> indices;
        std::vector<ModelPart> parts;
        FbxMaterials materials;
        std::vector<SkinBinding> bindings;
        std::vector<std::vector<SkinInfluence>> influences;
    };
    FbxModelData ImportFbxModel(const std::filesystem::path& file);
}
