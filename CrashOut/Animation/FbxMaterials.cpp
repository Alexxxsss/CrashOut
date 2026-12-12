#include "FbxMaterials.h"
#include <assimp/Importer.hpp>
#include <assimp/scene.h>
#include <assimp/material.h>
#include <assimp/config.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <unordered_map>

namespace fs = std::filesystem;
namespace CrashOut
{
    namespace
    {
        std::string Text(const fs::path& path)
        {
            auto s=path.generic_u8string();
            return {s.begin(),s.end()};
        }
        std::string SafeName(std::string s)
        {
            for(auto& c:s)
                if(!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='-'||c=='_')) c='_';
            if(s.size()>64) s.resize(64);
            return s.empty()?"Unnamed":s;
        }
        std::string Lower(std::string s)
        {
            for(auto& c:s) c=static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            return s;
        }
        float Unit(float v, float fallback=0)
        {
            return std::isfinite(v)?std::clamp(v,0.f,1.f):fallback;
        }
        void Put(std::vector<uint8_t>& b,size_t offset,uint32_t v,unsigned n=4)
        {
            for(unsigned i=0;i<n;++i) b[offset+i]=static_cast<uint8_t>(v>>(8*i));
        }
        // Uncompressed Assimp texels become a top-down BGRA BMP with explicit alpha masks.
        std::vector<uint8_t> Bitmap(const aiTexture& t)
        {
            const uint64_t count=uint64_t(t.mWidth)*t.mHeight;
            constexpr uint32_t header=122;
            if(!count || count>((std::numeric_limits<uint32_t>::max)()-header)/4)
                throw std::runtime_error("Invalid embedded FBX texture size.");
            std::vector<uint8_t> b(header+static_cast<size_t>(count)*4,0);
            b[0]='B'; b[1]='M'; Put(b,2,static_cast<uint32_t>(b.size())); Put(b,10,header);
            Put(b,14,108); Put(b,18,t.mWidth); Put(b,22,0u-t.mHeight);
            Put(b,26,1,2); Put(b,28,32,2); Put(b,30,3); Put(b,34,static_cast<uint32_t>(count*4));
            Put(b,54,0x00ff0000); Put(b,58,0x0000ff00); Put(b,62,0x000000ff); Put(b,66,0xff000000);
            Put(b,70,0x73524742);
            for(size_t i=0;i<count;++i)
            {
                const auto& p=t.pcData[i]; const auto at=header+i*4;
                b[at]=p.b; b[at+1]=p.g; b[at+2]=p.r; b[at+3]=p.a;
            }
            return b;
        }
        std::string Extension(const aiTexture& t)
        {
            if(t.mHeight) return ".bmp";
            if(!t.pcData) return ".bin";
            const auto* p=reinterpret_cast<const uint8_t*>(t.pcData);
            if(t.mWidth>=8 && p[0]==0x89 && p[1]=='P' && p[2]=='N' && p[3]=='G') return ".png";
            if(t.mWidth>=2 && p[0]==0xff && p[1]==0xd8) return ".jpg";
            if(t.mWidth>=4 && p[0]=='D' && p[1]=='D' && p[2]=='S' && p[3]==' ') return ".dds";
            if(t.mWidth>=2 && p[0]=='B' && p[1]=='M') return ".bmp";
            if(t.mWidth>=3 && p[0]=='G' && p[1]=='I' && p[2]=='F') return ".gif";
            if(t.mWidth>=4 && ((p[0]=='I' && p[1]=='I' && p[2]==42 && p[3]==0) ||
                (p[0]=='M' && p[1]=='M' && p[2]==0 && p[3]==42))) return ".tiff";
            std::string hint;
            for(char c:t.achFormatHint) { if(!c) break; hint+=c; }
            hint=Lower(hint);
            if(hint.empty()) hint=Lower(Text(fs::u8path(t.mFilename.C_Str()).extension()));
            if(!hint.empty() && hint.front()=='.') hint.erase(0,1);
            if(hint.empty() || hint.size()>8 || !std::all_of(hint.begin(),hint.end(),[](unsigned char c){return std::isalnum(c)!=0;}))
                return ".bin";
            return "."+hint;
        }
        fs::path External(const fs::path& file,std::string reference)
        {
            std::replace(reference.begin(),reference.end(),'\\','/');
            auto p=fs::u8path(reference);
            if(p.empty()) return {};
            const auto ext=Lower(Text(p.extension()));
            // The FBX may reference files outside its original folder. Copy image
            // formats only, never unrelated files named by an FBX texture property.
            static const char* const imageExtensions[]={".png",".jpg",".jpeg",".bmp",".dds",".tif",".tiff",
                ".gif",".tga",".hdr",".exr",".webp",".psd",".ico",".heic",".jxr",".ktx",".ktx2",".pcx",".ppm"};
            if(std::find(std::begin(imageExtensions),std::end(imageExtensions),ext)==std::end(imageExtensions)) return {};
            auto embedded= file; embedded.replace_extension(L".fbm");
            for(const auto& candidate:{file.parent_path()/p,file.parent_path()/p.filename(),
                embedded/p.filename(),file.parent_path()/L"Textures"/p.filename()})
            {
                std::error_code ec;
                if(fs::is_regular_file(candidate,ec)) return candidate;
            }
            return {};
        }
    }

    FbxMaterials ReadFbxMaterials(const aiScene& scene,const fs::path& file)
    {
        FbxMaterials result;
        std::unordered_map<const aiTexture*,int> embedded;
        std::unordered_map<std::string,int> references;
        for(unsigned i=0;i<scene.mNumTextures;++i)
        {
            const auto& t=*scene.mTextures[i];
            FbxTextureData texture;
            texture.name=Text(fs::u8path(t.mFilename.C_Str()).stem());
            texture.extension=Extension(t);
            if(t.mHeight && t.pcData) texture.bytes=Bitmap(t);
            else if(t.mWidth && t.pcData)
            {
                auto p=reinterpret_cast<const uint8_t*>(t.pcData);
                texture.bytes.assign(p,p+t.mWidth);
            }
            embedded.emplace(&t,static_cast<int>(result.textures.size()));
            result.textures.push_back(std::move(texture));
        }
        auto reference=[&](const aiString& value) {
            if(const auto* t=scene.GetEmbeddedTexture(value.C_Str()))
                if(auto it=embedded.find(t);it!=embedded.end()) return it->second;
            std::string key=value.C_Str();
            if(auto it=references.find(key);it!=references.end()) return it->second;
            FbxTextureData t;
            t.source=External(file,key);
            std::replace(key.begin(),key.end(),'\\','/');
            auto path=fs::u8path(key);
            t.name=Text(path.stem());
            t.extension=Lower(Text(path.extension()));
            if(t.extension.empty() || t.extension.size()>9 || !std::all_of(t.extension.begin()+1,t.extension.end(),[](unsigned char c){return std::isalnum(c)!=0;})) t.extension=".bin";
            int index=static_cast<int>(result.textures.size());
            references.emplace(value.C_Str(),index);
            result.textures.push_back(std::move(t));
            return index;
        };
        for(unsigned i=0;i<scene.mNumMaterials;++i)
        {
            const auto& m=*scene.mMaterials[i]; FbxMaterialData material;
            aiString name;
            if(m.Get(AI_MATKEY_NAME,name)==AI_SUCCESS) material.name=name.C_Str();
            if(material.name.empty()) material.name="Material "+std::to_string(i);
            auto& s=material.settings;
            aiColor4D color(1,1,1,1);
            if(aiGetMaterialColor(&m,AI_MATKEY_BASE_COLOR,&color)!=AI_SUCCESS)
                aiGetMaterialColor(&m,AI_MATKEY_COLOR_DIFFUSE,&color);
            float opacity=1;
            if(m.Get(AI_MATKEY_OPACITY,opacity)!=AI_SUCCESS) opacity=color.a;
            s.color={Unit(color.r,1),Unit(color.g,1),Unit(color.b,1),Unit(opacity,1)};
            s.transparent=s.color.w<0.999f;
            float v;
            if(m.Get(AI_MATKEY_ROUGHNESS_FACTOR,v)==AI_SUCCESS) s.roughness=Unit(v,0.65f);
            else if(m.Get(AI_MATKEY_SHININESS,v)==AI_SUCCESS && std::isfinite(v) && v>=0)
                s.roughness=std::sqrt(2.f/(v+2.f));
            if(m.Get(AI_MATKEY_METALLIC_FACTOR,v)==AI_SUCCESS) s.metallic=Unit(v);
            aiColor3D emission(0,0,0);
            if(m.Get(AI_MATKEY_COLOR_EMISSIVE,emission)==AI_SUCCESS)
                s.emission={Unit(emission.r),Unit(emission.g),Unit(emission.b)};
            auto first=[&](std::initializer_list<aiTextureType> types) {
                aiString path;
                for(auto type:types) if(m.GetTexture(type,0,&path)==AI_SUCCESS) return reference(path);
                return -1;
            };
            material.textures={first({aiTextureType_BASE_COLOR,aiTextureType_DIFFUSE}),
                first({aiTextureType_NORMALS,aiTextureType_NORMAL_CAMERA}),
                first({aiTextureType_DIFFUSE_ROUGHNESS}),first({aiTextureType_METALNESS}),
                first({aiTextureType_AMBIENT_OCCLUSION,aiTextureType_LIGHTMAP}),
                first({aiTextureType_EMISSION_COLOR,aiTextureType_EMISSIVE})};
            if(material.textures[2]>=0) s.roughness=1;
            if(material.textures[3]>=0) s.metallic=1;
            if(material.textures[5]>=0 && s.emission.x==0 && s.emission.y==0 && s.emission.z==0) s.emission={1,1,1};
            // Also extract textures from unsupported channels/layers, without treating bump maps as normals.
            for(unsigned type=1;type<=static_cast<unsigned>(AI_TEXTURE_TYPE_MAX);++type)
            {
                auto kind=static_cast<aiTextureType>(type);
                for(unsigned j=0;j<m.GetTextureCount(kind);++j)
                {
                    aiString path; if(m.GetTexture(kind,j,&path)==AI_SUCCESS) reference(path);
                }
            }
            result.materials.push_back(std::move(material));
        }
        return result;
    }

    std::string ExtractFbxAssets(const fs::path& file,const fs::path& projectRoot,bool materials)
    {
        auto root=fs::weakly_canonical(projectRoot);
        auto input=fs::weakly_canonical(file);
        auto relative=input.lexically_relative(root);
        if(relative.empty() || relative.has_root_path() || *relative.begin()!=L"Assets" ||
            Lower(Text(input.extension()))!=".fbx")
            throw std::runtime_error("Select an FBX inside Assets.");
        Assimp::Importer importer;
        importer.SetPropertyBool(AI_CONFIG_IMPORT_FBX_PRESERVE_PIVOTS,false);
        importer.SetPropertyBool(AI_CONFIG_IMPORT_FBX_READ_ALL_MATERIALS,true);
        const auto* scene=importer.ReadFile(Text(input),0);
        if(!scene) throw std::runtime_error(std::string("FBX import failed: ")+importer.GetErrorString());
        auto data=ReadFbxMaterials(*scene,input);
        auto output=input.parent_path()/input.filename(); output+=L".extracted";
        auto textureDir=output/L"Textures";
        auto materialDir=output/L"Materials";
        auto checked=[&](const fs::path& destination) {
            auto rel=fs::weakly_canonical(destination).lexically_relative(root);
            if(rel.empty() || rel.has_root_path() || *rel.begin()!=L"Assets")
                throw std::runtime_error("Extraction destination must stay inside Assets.");
        };
        checked(textureDir); checked(materialDir);
        fs::create_directories(textureDir);
        if(materials) fs::create_directories(materialDir);
        size_t written=0,kept=0,missing=0;
        std::vector<std::string> paths(data.textures.size());
        for(size_t i=0;i<data.textures.size();++i)
        {
            const auto& t=data.textures[i];
            auto dest=textureDir/fs::u8path("Texture_"+std::to_string(i)+"_"+SafeName(t.name)+t.extension);
            checked(dest);
            if(!fs::exists(dest))
            {
                if(!t.bytes.empty())
                {
                    std::ofstream f(dest,std::ios::binary);
                    f.write(reinterpret_cast<const char*>(t.bytes.data()),static_cast<std::streamsize>(t.bytes.size()));
                    f.close();
                    if(!f) { fs::remove(dest); throw std::runtime_error("Cannot write extracted texture."); }
                }
                else if(!t.source.empty()) fs::copy_file(t.source,dest);
                else { ++missing; continue; }
                ++written;
            }
            else
            {
                if(!fs::is_regular_file(dest)) throw std::runtime_error("Texture destination is not a file.");
                ++kept;
            }
            paths[i]=Text(dest.lexically_relative(root));
        }
        size_t materialCount=0,unsupportedMaps=0;
        if(materials) for(size_t i=0;i<data.materials.size();++i)
        {
            auto& m=data.materials[i]; auto& s=m.settings;
            std::string* refs[]={&s.albedo,&s.normal,&s.roughnessMap,&s.metallicMap,&s.occlusion,&s.emissiveMap};
            for(size_t j=0;j<6;++j) if(m.textures[j]>=0)
            {
                const auto& texture=paths[m.textures[j]];
                if(texture.empty()) continue;
                const auto ext=Lower(Text(fs::u8path(texture).extension()));
                // Still extract unsupported image formats as their original bytes;
                // do not create an unusable material referencing those formats.
                static const char* const supported[]={".png",".jpg",".jpeg",".bmp",".dds",".tif",".tiff",".gif"};
                if(std::find(std::begin(supported),std::end(supported),ext)!=std::end(supported)) *refs[j]=texture;
                else ++unsupportedMaps;
            }
            auto dest=materialDir/fs::u8path("Material_"+std::to_string(i)+"_"+SafeName(m.name)+".material");
            checked(dest);
            if(fs::exists(dest))
            {
                if(!fs::is_regular_file(dest)) throw std::runtime_error("Material destination is not a file.");
                ++kept; continue;
            }
            s.Save(dest); ++materialCount;
        }
        return "Extracted "+std::to_string(written)+" textures and "+std::to_string(materialCount)+
            " materials. Kept "+std::to_string(kept)+" existing files; "+std::to_string(missing)+
            " missing texture references; "+std::to_string(unsupportedMaps)+
            " unsupported material map formats left unassigned. Output: "+Text(output.lexically_relative(root));
    }
}
