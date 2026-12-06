#include "ResourceManager.h"
#include "Core/AssetPath.h"

#include "../Renderer/Renderer.h"
#include "../Renderer/Model.h"
#include "../Renderer/Texture.h"
#include "../Renderer/Material.h"
#include "../Renderer/Shader.h"

#include <stdexcept>
#include <iostream>
#include <algorithm>
#include <cwctype>

ResourceManager::ResourceManager(Renderer& aRenderer)
    : myRenderer(aRenderer)
{
}

void ResourceManager::SetAssetRoot(const std::filesystem::path& root)
{
    myAssetRoot = root;
}

std::filesystem::path ResourceManager::ResolveAssetPath(const std::filesystem::path& relative) const
{
    return myAssetRoot.empty() ? CrashOut::AssetPath(relative)
        : (myAssetRoot / relative).lexically_normal();
}

std::shared_ptr<Model> ResourceManager::LoadModel(
    const std::string& aPath)
{
    auto it = myModels.find(aPath);

    if (it != myModels.end())
    {
        return it->second;
    }

    auto model = std::make_shared<Model>();

    model->Init(&myRenderer);
    model->Create(aPath);

    myModels.emplace(aPath, model);

    return model;
}

std::filesystem::path ResourceManager::ResolveAnimationAsset(const std::string& path,const wchar_t* extension) const
{
    auto p=std::filesystem::u8path(path).lexically_normal();
    if(p.empty() || p.has_root_path() || *p.begin()!=L"Assets")
        throw std::runtime_error("Animation assets must be inside Assets");
    for(const auto& part:p) if(part==L"..") throw std::runtime_error("Invalid animation asset path");
    auto ext=p.extension().wstring();
    std::transform(ext.begin(),ext.end(),ext.begin(),[](wchar_t c){return std::towlower(c);});
    if(ext!=extension) throw std::runtime_error("Invalid animation asset extension: "+path);
    return ResolveAssetPath(p);
}
std::shared_ptr<const CrashOut::AnimationGraph> ResourceManager::LoadAnimationGraph(const std::string& path)
{
    if(path.empty()) return {};
    return CrashOut::AnimationGraph::Load(ResolveAnimationAsset(path,L".animgraph"),
        [this](const std::string& clip){return ResolveAnimationAsset(clip,L".fbx");});
}

std::shared_ptr<Texture> ResourceManager::LoadTexture(
    const std::wstring& aPath, bool linear)
{
    const auto key=(linear ? L"linear:" : L"color:")+aPath;
    auto it = myTextures.find(key);

    if (it != myTextures.end())
    {
        return it->second;
    }

    auto texture = std::make_shared<Texture>();

    texture->Load(myRenderer, aPath,linear);

    myTextures.emplace(key, texture);

    return texture;
}


std::shared_ptr<Material> ResourceManager::CreateMaterial(
    const std::string& aName,
    std::shared_ptr<Texture> aTexture)
{
    auto it = myMaterials.find(aName);

    if (it != myMaterials.end())
    {
        return it->second;
    }

    if (!aTexture)
    {
        throw std::invalid_argument(
            "Material requires a valid texture"
        );
    }

    auto material = std::make_shared<Material>();

    material->Init(&myRenderer);
    material->SetTexture(aTexture);

    myMaterials.emplace(aName, material);

    return material;
}

namespace
{
    std::string MaterialKey(const std::string& path)
    {
        auto p=std::filesystem::u8path(path).lexically_normal();
        if (p.empty() || p.has_root_path() || *p.begin()!=L"Assets")
            throw std::runtime_error("Expected an Assets/*.material file.");
        auto ext=p.extension().wstring();
        std::transform(ext.begin(),ext.end(),ext.begin(),[](wchar_t c){return std::towlower(c);});
        if (ext!=L".material") throw std::runtime_error("Expected a .material file.");
        for (const auto& part:p) if (part==L"..") throw std::runtime_error("Invalid material path.");
        auto utf8=p.generic_u8string();
        return std::string(utf8.begin(),utf8.end());
    }
}
std::shared_ptr<Material> ResourceManager::BuildMaterial(const MaterialAsset& settings)
{
    settings.Validate();
    auto result=std::make_shared<Material>();
    result->Init(&myRenderer);
    result->settings=settings;
    const std::string* paths[]={&settings.albedo,&settings.normal,&settings.roughnessMap,
        &settings.metallicMap,&settings.occlusion,&settings.emissiveMap};
    for (size_t i=0;i<6;++i)
        if (!paths[i]->empty()) result->textures[i]=LoadTexture(ResolveAssetPath(std::filesystem::u8path(*paths[i])).wstring(),i>=1 && i<=4);
    if (!settings.vertexShader.empty() || !settings.pixelShader.empty())
    {
        // Compile fresh before committing the asset, so shader edits are picked up.
        auto shader=std::make_shared<Shader>();
        shader->Init(&myRenderer);
        auto resolve=[&](const std::string& custom,const wchar_t* standard) {
            return custom.empty() ? CrashOut::AssetPath(standard) : ResolveAssetPath(std::filesystem::u8path(custom));
        };
        shader->LoadVertexShader(resolve(settings.vertexShader,L"Shaders/Vertex.hlsl"));
        shader->LoadPixelShader(resolve(settings.pixelShader,L"Shaders/Pixel.hlsl"));
        shader->CreateObjectConstantBuffer();
        result->customShader=std::move(shader);
    }
    return result;
}
std::shared_ptr<Material> ResourceManager::LoadMaterial(const std::string& path)
{
    auto key=MaterialKey(path);
    auto cacheKey=key;
    std::transform(cacheKey.begin(),cacheKey.end(),cacheKey.begin(),[](unsigned char c){return c>='A' && c<='Z' ? static_cast<char>(c-'A'+'a') : static_cast<char>(c);});
    auto it=myMaterials.find(cacheKey);
    if (it!=myMaterials.end()) return it->second;
    auto material=BuildMaterial(MaterialAsset::Load(ResolveAssetPath(std::filesystem::u8path(key))));
    myMaterials.emplace(cacheKey,material);
    return material;
}
void ResourceManager::SaveMaterial(const std::string& path,const MaterialAsset& settings)
{
    auto key=MaterialKey(path);
    auto candidate=BuildMaterial(settings);
    settings.Save(ResolveAssetPath(std::filesystem::u8path(key)));
    auto cacheKey=key;
    std::transform(cacheKey.begin(),cacheKey.end(),cacheKey.begin(),[](unsigned char c){return c>='A' && c<='Z' ? static_cast<char>(c-'A'+'a') : static_cast<char>(c);});
    auto it=myMaterials.find(cacheKey);
    if (it!=myMaterials.end()) *it->second=std::move(*candidate);
    else myMaterials.emplace(cacheKey,std::move(candidate));
}
std::shared_ptr<Material> ResourceManager::GetMaterial(
    const std::string& aName) const
{
    auto it = myMaterials.find(aName);
    if (it != myMaterials.end()) return it->second;
    try
    {
        auto key=MaterialKey(aName);
        std::transform(key.begin(),key.end(),key.begin(),[](unsigned char c){return c>='A' && c<='Z' ? static_cast<char>(c-'A'+'a') : static_cast<char>(c);});
        it=myMaterials.find(key);
        if (it!=myMaterials.end()) return it->second;
    }
    catch (const std::exception&) {} // Not a file-based material name.
    return nullptr;
}


std::shared_ptr<Shader> ResourceManager::LoadShader(
    const std::filesystem::path& aVertexPath,
    const std::filesystem::path& aPixelPath)
{
    ShaderKey key = {
        std::filesystem::absolute(aVertexPath)
            .lexically_normal(),

        std::filesystem::absolute(aPixelPath)
            .lexically_normal()
    };

    auto it = myShaders.find(key);

    if (it != myShaders.end())
    {
        return it->second;
    }

    auto shader = std::make_shared<Shader>();

    shader->Init(&myRenderer);

    shader->LoadVertexShader(key.first);
    shader->LoadPixelShader(key.second);

    shader->CreateObjectConstantBuffer();

    myShaders.emplace(key, shader);

    return shader;
}

namespace
{
    template<typename Cache>
    std::size_t RemoveUnused(Cache& cache)
    {
        std::size_t removed = 0;

        for (auto it = cache.begin();
            it != cache.end();)
        {
            if (it->second.use_count() == 1)
            {
                it = cache.erase(it);
                ++removed;
            }
            else
            {
                ++it;
            }
        }

        return removed;
    }
}


std::size_t ResourceManager::CollectUnused()
{
    std::size_t removed = 0;

    // Materials reference textures, so remove
    // unused materials before unused textures.
    removed += RemoveUnused(myMaterials);

    removed += RemoveUnused(myTextures);

    removed += RemoveUnused(myModels);

    removed += RemoveUnused(myShaders);

    return removed;
}