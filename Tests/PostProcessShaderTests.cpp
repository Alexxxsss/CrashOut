#include "TestSupport.h"
#include <d3dcompiler.h>
#include <d3d11shader.h>
#include <wrl/client.h>
#include <filesystem>
#include <iostream>

int main()
{
    using Microsoft::WRL::ComPtr;
    try
    {
        const auto path = std::filesystem::path(CRASHOUT_SOURCE_DIR) / "CrashOut/Shaders/PostProcess.hlsl";
        for (const char* entry : {"FullscreenVS","ExtractBloom","BlurBloom","LogLuminance",
                                  "AdaptExposure","Volumetric","Composite","Finish"})
        {
            ComPtr<ID3DBlob> code, errors;
            const bool vertex = std::string(entry) == "FullscreenVS";
            HRESULT hr = D3DCompileFromFile(path.c_str(), nullptr, D3D_COMPILE_STANDARD_FILE_INCLUDE,
                entry, vertex ? "vs_5_0" : "ps_5_0",
                D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3, 0,
                code.GetAddressOf(), errors.GetAddressOf());
            if (errors) std::cerr << static_cast<const char*>(errors->GetBufferPointer()) << '\n';
            CHECK(SUCCEEDED(hr));
            if (std::string(entry) == "Composite")
            {
                ComPtr<ID3D11ShaderReflection> reflection;
                CHECK(SUCCEEDED(D3DReflect(code->GetBufferPointer(), code->GetBufferSize(),
                    IID_ID3D11ShaderReflection, reinterpret_cast<void**>(reflection.GetAddressOf()))));
                D3D11_SHADER_BUFFER_DESC desc{};
                CHECK(SUCCEEDED(reflection->GetConstantBufferByName("PostBuffer")->GetDesc(&desc)));
                CHECK(desc.Size == 272);
                auto* buffer = reflection->GetConstantBufferByName("PostBuffer");
                D3D11_SHADER_VARIABLE_DESC variable{};
                CHECK(SUCCEEDED(buffer->GetVariableByName("inverseView")->GetDesc(&variable)));
                CHECK(variable.StartOffset == 0 && variable.Size == 64);
                CHECK(SUCCEEDED(buffer->GetVariableByName("previousVP")->GetDesc(&variable)));
                CHECK(variable.StartOffset == 64 && variable.Size == 64);
                CHECK(SUCCEEDED(buffer->GetVariableByName("projection")->GetDesc(&variable)));
                CHECK(variable.StartOffset == 256 && variable.Size == 16);
            }
        }
        return 0;
    }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
