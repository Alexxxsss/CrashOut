#pragma once

#include <d3d11.h>
#include <wrl/client.h>
class Registry;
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
        ShadowSystem& aShadowSystem
    );
private:
    Microsoft::WRL::ComPtr<ID3D11BlendState> myTransparentBlend;
    Microsoft::WRL::ComPtr<ID3D11DepthStencilState> myTransparentDepth;
};
