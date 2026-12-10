#pragma once

#include <memory>
#include <string>
#include <unordered_map>
#include <filesystem>
#include <map>
#include <utility>
#include <cstddef>
namespace CrashOut { struct AnimationGraph; }
class Shader;
class Renderer;
class Model;
class Texture;
class Material;
struct MaterialAsset;

class ResourceManager
{
public:
    explicit ResourceManager(Renderer& aRenderer);
    Renderer& GetRenderer() const { return myRenderer; }

    std::shared_ptr<Model> LoadModel(
        const std::string& aPath
    );

    std::shared_ptr<const CrashOut::AnimationGraph> LoadAnimationGraph(const std::string& path);
    std::filesystem::path ResolveAnimationAsset(const std::string& path, const wchar_t* extension) const;

    std::shared_ptr<Texture> LoadTexture(
        const std::wstring& aPath, bool linear = false
    );

    std::shared_ptr<Material> CreateMaterial(
        const std::string& aName,
        std::shared_ptr<Texture> aTexture
    );

    std::shared_ptr<Material> LoadMaterial(const std::string& path);
    void SaveMaterial(const std::string& path, const MaterialAsset& settings);
    std::shared_ptr<Material> GetMaterial(
        const std::string& aName
    ) const;

    std::shared_ptr<Shader> LoadShader(
        const std::filesystem::path& aVertexPath,
        const std::filesystem::path& aPixelPath
    );

    std::size_t CollectUnused();

    std::size_t GetCachedModelCount() const noexcept { return myModels.size(); }
    std::size_t GetCachedTextureCount() const noexcept { return myTextures.size(); }
    std::size_t GetCachedMaterialCount() const noexcept { return myMaterials.size(); }
    std::size_t GetCachedShaderCount() const noexcept { return myShaders.size(); }

    // Editor uses the source project; standalone games keep executable-relative assets.
    void SetAssetRoot(const std::filesystem::path& root);
    std::filesystem::path ResolveAssetPath(const std::filesystem::path& relative) const;

private:
    std::shared_ptr<Material> BuildMaterial(const MaterialAsset& settings);
    Renderer& myRenderer;
    std::filesystem::path myAssetRoot;

    std::unordered_map<
        std::string,
        std::shared_ptr<Model>
    > myModels;

    std::unordered_map<
        std::wstring,
        std::shared_ptr<Texture>
    > myTextures;

    std::unordered_map<
        std::string,
        std::shared_ptr<Material>
    > myMaterials;


    using ShaderKey = std::pair<
        std::filesystem::path,
        std::filesystem::path
    >;

    std::map<
        ShaderKey,
        std::shared_ptr<Shader>
    > myShaders;
};