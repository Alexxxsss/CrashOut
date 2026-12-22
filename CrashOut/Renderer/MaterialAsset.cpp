#include "MaterialAsset.h"
#include "Core/AssetPack.h"
#include <External/nlohmann/json.hpp>
#include <windows.h>
#include <fstream>
#include <array>
#include <cmath>
#include <stdexcept>
#include <system_error>

using Json = nlohmann::json;
namespace fs = std::filesystem;
void MaterialAsset::Validate() const
{
    for (const auto* value : {&albedo,&normal,&roughnessMap,&metallicMap,&occlusion,&emissiveMap,&vertexShader,&pixelShader})
    {
        if (value->empty()) continue;
        const auto p = fs::u8path(*value);
        if (p.has_root_path() || *p.begin() != L"Assets")
            throw std::runtime_error("Material references must be inside Assets.");
        for (const auto& part : p)
            if (part == L"..") throw std::runtime_error("Invalid material path.");
    }
    auto unit = [](float v) { return std::isfinite(v) && v >= 0 && v <= 1; };
    if (!unit(color.x) || !unit(color.y) || !unit(color.z) || !unit(color.w) ||
        !unit(roughness) || !unit(metallic) || !unit(alphaCutoff) || !std::isfinite(normalStrength) || normalStrength < 0 || normalStrength > 4)
        throw std::runtime_error("Invalid material parameters.");
    for(float v:{tileSize.x,tileSize.y})
        if(!std::isfinite(v)||v<.001f||v>1024.f) throw std::runtime_error("Invalid material tile size.");
    if (!std::isfinite(emissionIntensity) || emissionIntensity < 0 || emissionIntensity > 100)
        throw std::runtime_error("Invalid emission intensity.");
    for (float v : {emission.x,emission.y,emission.z,customParameters.x,customParameters.y,customParameters.z,customParameters.w})
        if (!std::isfinite(v)) throw std::runtime_error("Non-finite material parameter.");
}
MaterialAsset MaterialAsset::Load(const fs::path& path)
{
    Json j;
    if (auto packed = CrashOut::AssetPack::ReadText(path))
    {
        j = Json::parse(*packed);
    }
    else
    {
        std::ifstream f(path);
        if (!f) throw std::runtime_error("Cannot open material: " + path.string());
        j = Json::parse(f);
    }
    if (j.value("version",0) != 1) throw std::runtime_error("Unsupported material version.");
    MaterialAsset a;
    a.albedo=j.value("albedo",a.albedo); a.normal=j.value("normal",a.normal);
    a.roughnessMap=j.value("roughness_map",a.roughnessMap);
    a.metallicMap=j.value("metallic_map",a.metallicMap);
    a.occlusion=j.value("occlusion",a.occlusion); a.emissiveMap=j.value("emissive_map",a.emissiveMap);
    a.vertexShader=j.value("vertex_shader",a.vertexShader); a.pixelShader=j.value("pixel_shader",a.pixelShader);
    a.emissionIntensity=j.value("emission_intensity",a.emissionIntensity);
    a.normalStrength=j.value("normal_strength",a.normalStrength);
    a.roughness=j.value("roughness",a.roughness); a.metallic=j.value("metallic",a.metallic);
    a.alphaCutoff=j.value("alpha_cutoff",a.alphaCutoff);
    a.transparent=j.value("transparent",false); a.unlit=j.value("unlit",false);
    auto vec = [&](const char* key, auto& v) {
        const size_t n=v.size();
        if (!j.contains(key)) return;
        const auto& arr=j.at(key);
        if (!arr.is_array() || arr.size()!=n) throw std::runtime_error("Invalid material vector.");
        for (size_t i=0;i<n;++i) v[i]=arr.at(i).get<float>();
    };
    std::array<float,4> color{1,1,1,1}, custom{0,0,0,0};
    std::array<float,3> emission{0,0,0};
    std::array<float,2> tile{1,1};
    vec("tile_size",tile); a.tileSize={tile[0],tile[1]};
    vec("color",color); vec("emission",emission); vec("custom_parameters",custom);
    a.color={color[0],color[1],color[2],color[3]};
    a.emission={emission[0],emission[1],emission[2]};
    a.customParameters={custom[0],custom[1],custom[2],custom[3]};
    a.Validate(); return a;
}
void MaterialAsset::Save(const fs::path& path) const
{
    Validate();
    Json j={{"version",1},{"albedo",albedo},{"normal",normal},{"roughness_map",roughnessMap},
        {"metallic_map",metallicMap},{"occlusion",occlusion},{"emissive_map",emissiveMap},
        {"vertex_shader",vertexShader},{"pixel_shader",pixelShader},{"normal_strength",normalStrength},
        {"roughness",roughness},{"metallic",metallic},{"alpha_cutoff",alphaCutoff},{"transparent",transparent},{"unlit",unlit},
        {"color",{color.x,color.y,color.z,color.w}},{"emission",{emission.x,emission.y,emission.z}},{"emission_intensity",emissionIntensity},
        {"tile_size",{tileSize.x,tileSize.y}},
        {"custom_parameters",{customParameters.x,customParameters.y,customParameters.z,customParameters.w}}};
    auto tmp=path; tmp+=L".tmp";
    std::ofstream f(tmp,std::ios::trunc);
    if (!f) throw std::runtime_error("Cannot write material.");
    f<<j.dump(2)<<'\n'; f.close();
    if (!f) throw std::runtime_error("Cannot write material.");
    if (!MoveFileExW(tmp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))
        throw std::system_error(GetLastError(),std::system_category(),"Cannot replace material");
}
