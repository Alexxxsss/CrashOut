#pragma once

#include <d3d11.h>
#include <wrl/client.h>
#include <memory>
#include <array>
#include "MaterialAsset.h"

class Renderer;
class Texture;
class Shader;

class Material
{
public:
    Material() = default;
    ~Material() = default;

    Material(const Material&) = delete;
    Material& operator=(const Material&) = delete;

    void Init(Renderer* renderer);

    void SetTexture(std::shared_ptr<Texture> aTexture);

    Material(Material&&) = default;
    Material& operator=(Material&&) = default;
    void Use(const DirectX::XMFLOAT3& cameraPosition = {0,0,0});
    MaterialAsset settings;
    std::array<std::shared_ptr<Texture>, 6> textures;
    std::shared_ptr<Shader> customShader;
    bool IsAlphaCutout() const { return settings.alphaCutoff > 0.0f; }
    bool IsTransparent() const { return settings.transparent && !IsAlphaCutout(); }
    ID3D11DeviceContext* GetContext() const;


private:
    Renderer* myRenderer = nullptr;

    Microsoft::WRL::ComPtr<ID3D11Buffer> myConstants;

    Microsoft::WRL::ComPtr<ID3D11SamplerState>
        mySamplerState;
};