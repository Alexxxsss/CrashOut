#pragma once

#include <d3d11.h>
#include <wrl/client.h>
#include <string>
#include <vector>
#include <cstdint>

class Renderer;

class Texture
{
public:
    Texture() = default;
    ~Texture() = default;

    Texture(const Texture&) = delete;
    Texture& operator=(const Texture&) = delete;

    void Load(
        Renderer& aRenderer,
        const std::wstring& aPath, bool linear = false
    );

    void LoadMemory(Renderer& renderer, const std::vector<uint8_t>& bytes, bool linear = false);

    void Bind(
        Renderer& aRenderer,
        UINT aSlot = 0
    ) const;

    ID3D11ShaderResourceView* GetShaderResourceView() const { return myTextureView.Get(); }

private:
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>
        myTextureView;
};