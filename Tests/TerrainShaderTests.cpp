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
        for(const auto* name:{"Pixel.hlsl","Terrain.hlsl","TerrainFoliage.hlsl","TerrainFoliageInstancedPS.hlsl"})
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
            if(std::string(name)!="Pixel.hlsl")
            {
                for(UINT slot = 0; slot < 17; ++slot)
                {
                    const std::string bindingName = "gGroundTextures[" + std::to_string(slot) + "]";
                    CHECK(SUCCEEDED(reflection->GetResourceBindingDescByName(bindingName.c_str(), &desc)));
                    CHECK(desc.BindPoint == 16 + slot && desc.BindCount == 1);
                }
                CHECK(SUCCEEDED(reflection->GetResourceBindingDescByName("TerrainBuffer",&desc)));
                CHECK(desc.BindPoint==4 && desc.Type==D3D_SIT_CBUFFER);
            }
            if(std::string(name)=="Terrain.hlsl")
            {
                CHECK(SUCCEEDED(reflection->GetResourceBindingDescByName("gTerrainSplat",&desc)));
                CHECK(desc.BindPoint==7 && desc.Dimension==D3D_SRV_DIMENSION_TEXTURE2DARRAY);
            }
            if(std::string(name)=="Terrain.hlsl" || std::string(name)=="TerrainFoliageInstancedPS.hlsl")
            {
                // Both triplanar PS variants require the terrain-local normal,
                // never the potentially transformed world/foliage card normal.
                const UINT semanticIndex=std::string(name)=="Terrain.hlsl"?9:10;
                D3D11_SHADER_DESC shaderDesc{};
                CHECK(SUCCEEDED(reflection->GetDesc(&shaderDesc)));
                bool hasNormal=false;
                for(UINT i=0;i<shaderDesc.InputParameters;++i)
                {
                    D3D11_SIGNATURE_PARAMETER_DESC input{};
                    CHECK(SUCCEEDED(reflection->GetInputParameterDesc(i,&input)));
                    if(std::string(input.SemanticName)=="TEXCOORD" && input.SemanticIndex==semanticIndex)
                        hasNormal=(input.Mask&7)==7;
                }
                CHECK(hasNormal);
            }
            if(std::string(name)=="TerrainFoliage.hlsl" || std::string(name)=="TerrainFoliageInstancedPS.hlsl")
            {
                CHECK(SUCCEEDED(reflection->GetResourceBindingDescByName("gFoliageClampSampler",&desc)));
                CHECK(desc.BindPoint==2 && desc.Type==D3D_SIT_SAMPLER);
            }
        }
        // The dedicated surface VS must provide its smooth local normal to
        // Terrain.hlsl, without changing the general-purpose Vertex.hlsl.
        {
            ComPtr<ID3DBlob> code,errors;
            auto path=dir/"TerrainVS.hlsl";
            auto hr=D3DCompileFromFile(path.c_str(),nullptr,D3D_COMPILE_STANDARD_FILE_INCLUDE,
                "main","vs_5_0",D3DCOMPILE_ENABLE_STRICTNESS|D3DCOMPILE_OPTIMIZATION_LEVEL3,0,
                code.GetAddressOf(),errors.GetAddressOf());
            if(errors) std::cerr<<static_cast<const char*>(errors->GetBufferPointer())<<'\n';
            CHECK(SUCCEEDED(hr));
            ComPtr<ID3D11ShaderReflection> reflection;
            CHECK(SUCCEEDED(D3DReflect(code->GetBufferPointer(),code->GetBufferSize(),
                IID_ID3D11ShaderReflection,reinterpret_cast<void**>(reflection.GetAddressOf()))));
            D3D11_SHADER_DESC shaderDesc{};
            CHECK(SUCCEEDED(reflection->GetDesc(&shaderDesc)));
            bool hasNormal=false;
            for(UINT i=0;i<shaderDesc.OutputParameters;++i)
            {
                D3D11_SIGNATURE_PARAMETER_DESC output{};
                CHECK(SUCCEEDED(reflection->GetOutputParameterDesc(i,&output)));
                if(std::string(output.SemanticName)=="TEXCOORD" && output.SemanticIndex==9)
                    hasNormal=(output.Mask&7)==7;
            }
            CHECK(hasNormal);
        }
        // Validate the actual VS entry point and the structured-buffer slot.
        {
            ComPtr<ID3DBlob> code,errors;
            auto path=dir/"TerrainFoliageInstancedVS.hlsl";
            auto hr=D3DCompileFromFile(path.c_str(),nullptr,D3D_COMPILE_STANDARD_FILE_INCLUDE,
                "main","vs_5_0",D3DCOMPILE_ENABLE_STRICTNESS|D3DCOMPILE_OPTIMIZATION_LEVEL3,0,
                code.GetAddressOf(),errors.GetAddressOf());
            if(errors) std::cerr<<static_cast<const char*>(errors->GetBufferPointer())<<'\n';
            CHECK(SUCCEEDED(hr));
            ComPtr<ID3D11ShaderReflection> reflection;
            CHECK(SUCCEEDED(D3DReflect(code->GetBufferPointer(),code->GetBufferSize(),
                IID_ID3D11ShaderReflection,reinterpret_cast<void**>(reflection.GetAddressOf()))));
            D3D11_SHADER_INPUT_BIND_DESC desc{};
            CHECK(SUCCEEDED(reflection->GetResourceBindingDescByName("gFoliageInstances",&desc)));
            CHECK(desc.BindPoint==8 && desc.Type==D3D_SIT_STRUCTURED);
            CHECK(SUCCEEDED(reflection->GetResourceBindingDescByName("FoliageFrameBuffer",&desc)));
            CHECK(desc.BindPoint==5 && desc.Type==D3D_SIT_CBUFFER);
            D3D11_SHADER_BUFFER_DESC frameDesc{};
            CHECK(SUCCEEDED(reflection->GetConstantBufferByName("FoliageFrameBuffer")->GetDesc(&frameDesc)));
            CHECK(frameDesc.Size==32);
            D3D11_SHADER_DESC shaderDesc{};
            CHECK(SUCCEEDED(reflection->GetDesc(&shaderDesc)));
            bool hasInstanceID=false;
            for(UINT i=0;i<shaderDesc.InputParameters;++i)
            {
                D3D11_SIGNATURE_PARAMETER_DESC input{};
                CHECK(SUCCEEDED(reflection->GetInputParameterDesc(i,&input)));
                if(input.SystemValueType==D3D_NAME_INSTANCE_ID) hasInstanceID=true;
            }
            CHECK(hasInstanceID);
            bool hasGroundNormal=false;
            for(UINT i=0;i<shaderDesc.OutputParameters;++i)
            {
                D3D11_SIGNATURE_PARAMETER_DESC output{};
                CHECK(SUCCEEDED(reflection->GetOutputParameterDesc(i,&output)));
                if(std::string(output.SemanticName)=="TEXCOORD" && output.SemanticIndex==10)
                    hasGroundNormal=(output.Mask&7)==7;
            }
            CHECK(hasGroundNormal);
        }
        return 0;
    }
    catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
