#pragma once

#include <d3d11.h>
#include "Terrain/TerrainSystem.h"
#include "ParticleRenderer.h"
#include <wrl/client.h>
class Registry;
class ResourceManager;
class Camera;
class Shader;
class Material;
class LightingSystem;
class ShadowSystem;

class RenderSystem
{
public:
    RenderSystem() = default;
    ~RenderSystem() = default;

    void Render(
        Registry& aRegistry,
        Camera& aCamera,
        Shader& aShader,
        Material& aDefaultMaterial,
        LightingSystem& aLightingSystem,
        ShadowSystem& aShadowSystem,
        ResourceManager* resources = nullptr
    );
private:
    CrashOut::TerrainSystem myTerrainSystem;
    CrashOut::ParticleRenderer myParticleRenderer;
    Microsoft::WRL::ComPtr<ID3D11RasterizerState> myCutoutRaster, myCutoutRasterSource;
    Microsoft::WRL::ComPtr<ID3D11BlendState> myTransparentBlend;
    Microsoft::WRL::ComPtr<ID3D11DepthStencilState> myTransparentDepth;
};
