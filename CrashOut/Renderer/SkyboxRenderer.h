#pragma once
#include "Renderer.h"
#include <filesystem>

class Camera;

// Draws an infinitely distant environment before scene geometry. No depth writes.
class SkyboxRenderer
{
public:
    void Load(Renderer& renderer, const std::filesystem::path& path);
    void Clear() { myTexture.Reset(); }
    bool HasTexture() const { return bool(myTexture); }
    void Draw(Renderer& renderer, const Camera& camera);

private:
    void Init(Renderer& renderer);
    ComPtr<ID3D11ShaderResourceView> myTexture;
    ComPtr<ID3D11VertexShader> myVS;
    ComPtr<ID3D11PixelShader> myCubePS, myPanoramaPS;
    ComPtr<ID3D11Buffer> myBuffer;
    ComPtr<ID3D11SamplerState> mySampler;
    ComPtr<ID3D11RasterizerState> myRaster;
    ComPtr<ID3D11DepthStencilState> myDepth;
    bool myIsCube = false;
};
