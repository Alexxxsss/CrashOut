#include "TestSupport.h"
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <filesystem>
#include <iostream>

int main()
{
    using Microsoft::WRL::ComPtr;
    try
    {
        const auto path = std::filesystem::path(CRASHOUT_SOURCE_DIR)/"CrashOut/Shaders/Particles.hlsl";
        for (bool vertex : {true, false})
        {
            ComPtr<ID3DBlob> code, errors;
            const auto result = D3DCompileFromFile(path.c_str(), nullptr,
                D3D_COMPILE_STANDARD_FILE_INCLUDE, vertex ? "VSMain" : "PSMain",
                vertex ? "vs_5_0" : "ps_5_0", D3DCOMPILE_ENABLE_STRICTNESS, 0,
                code.GetAddressOf(), errors.GetAddressOf());
            if (errors) std::cerr << static_cast<const char*>(errors->GetBufferPointer()) << '\n';
            CHECK(SUCCEEDED(result));
        }
        return 0;
    }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
