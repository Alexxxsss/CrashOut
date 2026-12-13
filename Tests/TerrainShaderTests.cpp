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
        const auto dir=std::filesystem::path(CRASHOUT_SOURCE_DIR)/"CrashOut/Shaders";
        for(const auto* name:{"Pixel.hlsl","Terrain.hlsl","TerrainFoliage.hlsl"})
        {
            ComPtr<ID3DBlob> code,errors;
            auto path=dir/name;
            auto hr=D3DCompileFromFile(path.c_str(),nullptr,D3D_COMPILE_STANDARD_FILE_INCLUDE,
                "main","ps_5_0",D3DCOMPILE_ENABLE_STRICTNESS|D3DCOMPILE_OPTIMIZATION_LEVEL3,0,
                code.GetAddressOf(),errors.GetAddressOf());
            if(errors) std::cerr<<static_cast<const char*>(errors->GetBufferPointer())<<'\n';
            CHECK(SUCCEEDED(hr));
            ComPtr<ID3D11ShaderReflection> reflection;
            CHECK(SUCCEEDED(D3DReflect(code->GetBufferPointer(),code->GetBufferSize(),
                IID_ID3D11ShaderReflection,reinterpret_cast<void**>(reflection.GetAddressOf()))));
            D3D11_SHADER_INPUT_BIND_DESC desc{};
            CHECK(SUCCEEDED(reflection->GetResourceBindingDescByName("gTextureSampler",&desc)));
            CHECK(desc.BindPoint==0);
            if(std::string(name)=="TerrainFoliage.hlsl")
            {
                CHECK(SUCCEEDED(reflection->GetResourceBindingDescByName("gFoliageClampSampler",&desc)));
                CHECK(desc.BindPoint==2 && desc.Type==D3D_SIT_SAMPLER);
            }
        }
        return 0;
    }
    catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
