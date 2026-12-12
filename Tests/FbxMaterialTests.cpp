#include "TestSupport.h"
#include "Animation/FbxImport.h"
#include "Animation/FbxMaterials.h"
#include "Renderer/MaterialAsset.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>

namespace fs=std::filesystem;
using namespace CrashOut;

namespace
{
    // Two attached meshes, with one triangle and a different material each.
    const char* TwoMeshes=R"FBX(; FBX 7.4.0 project file
FBXHeaderExtension: {
    FBXHeaderVersion: 1003
    FBXVersion: 7400
}
GlobalSettings: {
    Version: 1000
    Properties70: {
        P: "UpAxis", "int", "Integer", "",1
        P: "UpAxisSign", "int", "Integer", "",1
        P: "FrontAxis", "int", "Integer", "",2
        P: "FrontAxisSign", "int", "Integer", "",-1
        P: "CoordAxis", "int", "Integer", "",0
        P: "CoordAxisSign", "int", "Integer", "",1
        P: "UnitScaleFactor", "double", "Number", "",1
    }
}
Definitions: {
    Version: 100
    Count: 6
    ObjectType: "Model" { Count: 2 }
    ObjectType: "Geometry" { Count: 2 }
    ObjectType: "Material" { Count: 2 }
}
Objects: {
    Geometry: 1, "Geometry::Left", "Mesh" {
        GeometryVersion: 124
        Vertices: *9 { a: 0,0,0,1,0,0,0,1,0 }
        PolygonVertexIndex: *3 { a: 0,1,-3 }
        LayerElementMaterial: 0 {
            Version: 101
            Name: ""
            MappingInformationType: "AllSame"
            ReferenceInformationType: "IndexToDirect"
            Materials: *1 { a: 0 }
        }
        Layer: 0 {
            Version: 100
            LayerElement: {
                Type: "LayerElementMaterial"
                TypedIndex: 0
            }
        }
    }
    Geometry: 2, "Geometry::Right", "Mesh" {
        GeometryVersion: 124
        Vertices: *9 { a: 2,0,0,3,0,0,2,1,0 }
        PolygonVertexIndex: *3 { a: 0,1,-3 }
        LayerElementMaterial: 0 {
            Version: 101
            Name: ""
            MappingInformationType: "AllSame"
            ReferenceInformationType: "IndexToDirect"
            Materials: *1 { a: 0 }
        }
        Layer: 0 {
            Version: 100
            LayerElement: {
                Type: "LayerElementMaterial"
                TypedIndex: 0
            }
        }
    }
    Model: 3, "Model::Left", "Mesh" {
        Version: 232
        Shading: T
        Culling: "CullingOff"
    }
    Model: 4, "Model::Right", "Mesh" {
        Version: 232
        Shading: T
        Culling: "CullingOff"
    }
    Material: 5, "Material::Red", "" {
        Version: 102
        ShadingModel: "phong"
        MultiLayer: 0
        Properties70: {
            P: "DiffuseColor", "Color", "", "A",1,0,0
            P: "DiffuseFactor", "Number", "", "A",1
        }
    }
    Material: 6, "Material::Blue", "" {
        Version: 102
        ShadingModel: "phong"
        MultiLayer: 0
        Properties70: {
            P: "DiffuseColor", "Color", "", "A",0,0,1
            P: "DiffuseFactor", "Number", "", "A",1
        }
    }
}
Connections: {
    C: "OO",1,3
    C: "OO",2,4
    C: "OO",3,0
    C: "OO",4,0
    C: "OO",5,3
    C: "OO",6,4
}
)FBX";

    struct TempProject
    {
        fs::path path=fs::temp_directory_path()/("CrashOutFbxTest_"+
            std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        TempProject() { fs::create_directories(path/"Assets"); }
        ~TempProject() { std::error_code ec; fs::remove_all(path,ec); }
    };

    void CheckRanges(const FbxModelData& data)
    {
        size_t next=0;
        for(const auto& part:data.parts)
        {
            CHECK(part.firstIndex==next);
            CHECK(part.indexCount>0 && part.indexCount%3==0);
            CHECK(part.materialIndex<data.materials.materials.size());
            next+=part.indexCount;
        }
        CHECK(next==data.indices.size());
        CHECK(data.vertices.size()==data.influences.size());
    }
}

int main()
{
    try
    {
        TempProject temp;
        const auto model=temp.path/"Assets"/"TwoMeshes.fbx";
        { std::ofstream out(model); out<<TwoMeshes; CHECK(bool(out)); }
        auto data=ImportFbxModel(model);
        CHECK(data.parts.size()==2);
        CHECK(data.parts[0].materialIndex!=data.parts[1].materialIndex);
        CHECK(data.indices.size()==6);
        CheckRanges(data);
        const auto& a=data.materials.materials[data.parts[0].materialIndex].settings.color;
        const auto& b=data.materials.materials[data.parts[1].materialIndex].settings.color;
        CHECK(a.x!=b.x && a.z!=b.z);
        ExtractFbxAssets(model,temp.path,true);
        const auto materials=temp.path/"Assets"/"TwoMeshes.fbx.extracted"/"Materials";
        size_t count=0;
        for(const auto& entry:fs::directory_iterator(materials))
        {
            auto m=MaterialAsset::Load(entry.path());
            m.roughness=0.123f;
            m.Save(entry.path());
            ++count;
        }
        CHECK(count>=2);
        ExtractFbxAssets(model,temp.path,true);
        for(const auto& entry:fs::directory_iterator(materials))
            CHECK(MaterialAsset::Load(entry.path()).roughness==0.123f);

        // The supplied animated character contains multiple embedded PNGs.
        const auto character=temp.path/"Assets"/"man.fbx";
        fs::copy_file(fs::path(CRASHOUT_SOURCE_DIR)/"Sandbox/Assets/Models/Character/man.fbx",character);
        auto imported=ImportFbxModel(character);
        CheckRanges(imported);
        size_t embedded=0;
        for(const auto& t:imported.materials.textures) if(!t.bytes.empty()) ++embedded;
        CHECK(embedded>=4);
        ExtractFbxAssets(character,temp.path,false);
        const auto output=temp.path/"Assets"/"man.fbx.extracted";
        CHECK(!fs::exists(output/"Materials"));
        size_t images=0;
        for(const auto& entry:fs::directory_iterator(output/"Textures"))
            if(entry.path().extension()==".png" && fs::file_size(entry.path())>8) ++images;
        CHECK(images>=4);
        ExtractFbxAssets(character,temp.path,true);
        bool albedo=false;
        for(const auto& entry:fs::directory_iterator(output/"Materials"))
        {
            auto material=MaterialAsset::Load(entry.path());
            if(!material.albedo.empty())
            {
                albedo=true;
                CHECK(fs::is_regular_file(temp.path/fs::u8path(material.albedo)));
            }
        }
        CHECK(albedo);
        return 0;
    }
    catch(const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
