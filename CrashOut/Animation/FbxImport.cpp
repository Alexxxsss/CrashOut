#include "FbxImport.h"
#include "Core/AssetPack.h"
#include <assimp/Importer.hpp>
#include <assimp/scene.h>
#include <assimp/postprocess.h>
#include <assimp/config.h>
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <unordered_map>

using namespace DirectX;
namespace CrashOut
{
    namespace
    {
        const aiScene& Read(Assimp::Importer& importer,const std::filesystem::path& file,bool mesh)
        {
            // Fold FBX pivot helpers into the actual node transforms, equally for model and motion files.
            importer.SetPropertyBool(AI_CONFIG_IMPORT_FBX_PRESERVE_PIVOTS,false);
            const auto utf8=file.u8string();
            const std::string path(utf8.begin(),utf8.end());
            unsigned flags=aiProcess_ConvertToLeftHanded;
            if(mesh) flags|=aiProcess_Triangulate | aiProcess_GenSmoothNormals | aiProcess_ValidateDataStructure;
            const aiScene* scene=nullptr;
            std::vector<uint8_t> packedBytes;
            if(AssetPack::ReadBytes(file,packedBytes))
            {
                scene=importer.ReadFileFromMemory(packedBytes.data(),packedBytes.size(),flags,"fbx");
            }
            else
            {
                scene=importer.ReadFile(path,flags);
            }
            if(!scene || !scene->mRootNode)
                throw std::runtime_error("FBX import failed: "+path+" ("+importer.GetErrorString()+")");
            return *scene;
        }
        XMFLOAT4X4 Matrix(const aiMatrix4x4& m)
        {
            // Assimp uses column vectors; DirectXMath uses row vectors.
            return {m.a1,m.b1,m.c1,m.d1, m.a2,m.b2,m.c2,m.d2,
                    m.a3,m.b3,m.c3,m.d3, m.a4,m.b4,m.c4,m.d4};
        }
        XMFLOAT3 Vec(const aiVector3D& v) {return {v.x,v.y,v.z};}
        XMFLOAT4 Quat(const aiQuaternion& q)
        {
            XMFLOAT4 result{q.x,q.y,q.z,q.w};
            auto v=XMLoadFloat4(&result);
            if (XMVectorGetX(XMVector4LengthSq(v))<1e-12f) return {0,0,0,1};
            XMStoreFloat4(&result,XMQuaternionNormalize(v));
            return result;
        }
        BoneTransform Transform(const aiMatrix4x4& m)
        {
            aiVector3D s,t; aiQuaternion r; m.Decompose(s,r,t);
            return {Vec(t),Quat(r),Vec(s)};
        }
        template<class KeyType>
        void SortKeys(std::vector<KeyType>& keys)
        {
            std::stable_sort(keys.begin(),keys.end(),[](const auto& a,const auto& b){return a.time<b.time;});
        }
        std::vector<AnimationClip> Clips(const aiScene& scene)
        {
            std::vector<AnimationClip> result;
            for(unsigned i=0;i<scene.mNumAnimations;++i)
            {
                const auto& a=*scene.mAnimations[i];
                const double ticks=a.mTicksPerSecond>0?a.mTicksPerSecond:25.0;
                AnimationClip c;
                c.name=a.mName.length?a.mName.C_Str():"Clip "+std::to_string(i);
                c.duration=(std::max)(0.0,a.mDuration/ticks);
                for(unsigned j=0;j<a.mNumChannels;++j)
                {
                    const auto& ch=*a.mChannels[j];
                    const auto name=AnimationBoneName(ch.mNodeName.C_Str());
                    auto [it,inserted]=c.tracks.try_emplace(name);
                    if(!inserted) throw std::runtime_error("Ambiguous FBX animation channel: "+name);
                    auto& track=it->second;
                    for(unsigned k=0;k<ch.mNumPositionKeys;++k)
                        track.translations.push_back({ch.mPositionKeys[k].mTime/ticks,Vec(ch.mPositionKeys[k].mValue)});
                    for(unsigned k=0;k<ch.mNumRotationKeys;++k)
                        track.rotations.push_back({ch.mRotationKeys[k].mTime/ticks,Quat(ch.mRotationKeys[k].mValue)});
                    for(unsigned k=0;k<ch.mNumScalingKeys;++k)
                        track.scales.push_back({ch.mScalingKeys[k].mTime/ticks,Vec(ch.mScalingKeys[k].mValue)});
                    SortKeys(track.translations); SortKeys(track.rotations); SortKeys(track.scales);
                    if(!track.translations.empty()) c.duration=(std::max)(c.duration,track.translations.back().time);
                    if(!track.rotations.empty()) c.duration=(std::max)(c.duration,track.rotations.back().time);
                    if(!track.scales.empty()) c.duration=(std::max)(c.duration,track.scales.back().time);
                }
                result.push_back(std::move(c));
            }
            return result;
        }
        struct Builder
        {
            const aiScene& scene;
            FbxModelData data;
            std::unordered_map<std::string,int> names;
            std::vector<const aiNode*> nodes;

            void AddNode(const aiNode* node,int parent)
            {
                int id=static_cast<int>(nodes.size());
                nodes.push_back(node);
                auto [it,inserted]=names.emplace(node->mName.C_Str(),id);
                if(!inserted) it->second=-1; // Reject ambiguous bone references below.
                data.skeleton.nodes.push_back({node->mName.C_Str(),parent,Transform(node->mTransformation)});
                for(unsigned i=0;i<node->mNumChildren;++i) AddNode(node->mChildren[i],id);
            }
            unsigned AddBinding(unsigned node,const XMFLOAT4X4& inv)
            {
                auto index=static_cast<unsigned>(data.bindings.size());
                data.bindings.push_back({node,inv});
                return index;
            }
            void Mesh(const aiMesh& mesh,unsigned attachment)
            {
                if(mesh.mNumVertices==0) return;
                if(data.vertices.size()+mesh.mNumVertices> (std::numeric_limits<uint32_t>::max)())
                    throw std::runtime_error("FBX has too many vertices");
                const auto base=static_cast<uint32_t>(data.vertices.size());
                const auto first=data.indices.size();
                for(unsigned i=0;i<mesh.mNumVertices;++i)
                {
                    const auto& p=mesh.mVertices[i];
                    auto n=mesh.HasNormals()?mesh.mNormals[i]:aiVector3D(0,1,0);
                    auto uv=mesh.HasTextureCoords(0)?mesh.mTextureCoords[0][i]:aiVector3D();
                    data.vertices.push_back({VertexPosition(p.x,p.y,p.z),VertexTextureUV(uv.x,uv.y),VertexNormal(n.x,n.y,n.z)});
                    data.influences.emplace_back();
                }
                for(unsigned i=0;i<mesh.mNumBones;++i)
                {
                    const auto& bone=*mesh.mBones[i];
                    auto it=names.find(bone.mName.C_Str());
                    if(it==names.end() || it->second<0)
                        throw std::runtime_error("Missing or ambiguous FBX bone: "+std::string(bone.mName.C_Str()));
                    auto binding=AddBinding(static_cast<unsigned>(it->second),Matrix(bone.mOffsetMatrix));
                    for(unsigned j=0;j<bone.mNumWeights;++j)
                    {
                        auto w=bone.mWeights[j];
                        if(w.mVertexId>=mesh.mNumVertices) throw std::runtime_error("Invalid FBX skin vertex");
                        if(w.mWeight>0 && std::isfinite(w.mWeight))
                            data.influences[base+w.mVertexId].push_back({binding,w.mWeight});
                    }
                }
                XMFLOAT4X4 identity; XMStoreFloat4x4(&identity,XMMatrixIdentity());
                const auto rigid=AddBinding(attachment,identity);
                for(unsigned i=0;i<mesh.mNumVertices;++i)
                {
                    auto& weights=data.influences[base+i];
                    float sum=0; for(const auto& w:weights) sum+=w.weight;
                    if(sum<=1e-8f || !std::isfinite(sum)) weights={{rigid,1}};
                    else for(auto& w:weights) w.weight/=sum;
                }
                for(unsigned i=0;i<mesh.mNumFaces;++i)
                {
                    const auto& face=mesh.mFaces[i];
                    if(face.mNumIndices!=3) continue;
                    for(unsigned j=0;j<3;++j)
                    {
                        if(face.mIndices[j]>=mesh.mNumVertices) throw std::runtime_error("Invalid FBX index");
                        if(data.indices.size()==(std::numeric_limits<uint32_t>::max)())
                            throw std::runtime_error("FBX has too many indices");
                        data.indices.push_back(base+face.mIndices[j]);
                    }
                }
                if(data.indices.size()!=first)
                {
                    std::string name=nodes[attachment]->mName.C_Str();
                    if(mesh.mName.length && name!=mesh.mName.C_Str()) name+=" / "+std::string(mesh.mName.C_Str());
                    data.parts.push_back({name,static_cast<uint32_t>(first),
                        static_cast<uint32_t>(data.indices.size()-first),mesh.mMaterialIndex});
                }
            }
            FbxModelData Build()
            {
                AddNode(scene.mRootNode,-1);
                for(unsigned i=0;i<nodes.size();++i)
                    for(unsigned j=0;j<nodes[i]->mNumMeshes;++j)
                        Mesh(*scene.mMeshes[nodes[i]->mMeshes[j]],i);
                if(data.vertices.empty() || data.indices.empty())
                    throw std::runtime_error("FBX has no triangle mesh (use it as an animation clip instead)");
                data.clips=Clips(scene);
                return std::move(data);
            }
        };
    }
    FbxModelData ImportFbxModel(const std::filesystem::path& file)
    {
        Assimp::Importer importer;
        const auto& scene=Read(importer,file,true);
        auto data=Builder{scene}.Build();
        data.materials=ReadFbxMaterials(scene,file);
        return data;
    }
    std::vector<AnimationClip> LoadFbxAnimations(const std::filesystem::path& file)
    {
        Assimp::Importer importer;
        auto result=Clips(Read(importer,file,false));
        if(result.empty()) throw std::runtime_error("FBX contains no animation: "+file.string());
        return result;
    }
}
