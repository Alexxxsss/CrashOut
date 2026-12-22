#include "TerrainSystem.h"
#include "FoliageVisibility.h"
#include "TerrainFoliageSampling.h"
#include "Core/Profiler.h"
#include "Ecs/Components.h"
#include "Ecs/TransformSystem.h"
#include "Renderer/Renderer.h"
#include "Renderer/Model.h"
#include "Renderer/Material.h"
#include "Renderer/Texture.h"
#include "Renderer/Shader.h"
#include "Resources/ResourceManager.h"
#include "Core/AssetPath.h"
#include <DirectXCollision.h>
#include <limits>
#include <chrono>
#include <map>
#include <filesystem>
#include <unordered_set>
#include <cstring>
#include <iostream>
#include <utility>
#include <cwctype>

using namespace DirectX;
using Microsoft::WRL::ComPtr;
namespace CrashOut
{
    struct TerrainChunk
    {
        int step=0;
        uint64_t meshStamp=0, meshRevision=0, surfaceStamp=0, surfaceRevision=0;
        std::shared_ptr<Model> mesh;
        // Keep the texture and its SRV alive across paint stamps.
        int splatSize=0;
        // Automatic base coverage has distinct dependencies from the authored
        // blend weights. A texture brush must not resample the heightfield.
        std::vector<uint8_t> baseSlots;
        uint64_t baseGeometryStamp=0,baseGeometryRevision=0;
        ComPtr<ID3D11Texture2D> splatTexture;
        ComPtr<ID3D11ShaderResourceView> splat;
    };
    // Eleven float4 rows, shared with TerrainFoliageInstancedVS.hlsl.
    // Positions, ground heights, alignment and weights are resolved on cache
    // rebuild. GPU evaluates animation from the frame constants.
    struct FoliageInstance
    {
        XMFLOAT4 rootYaw, scaleWindBillboard;
        XMFLOAT4 alignment0Radius, alignment1, alignment2;
        TerrainGroundWeights weights{};
        XMFLOAT4 groundNormalHeight{0,1,0,0};
    };
    static_assert(sizeof(FoliageInstance)==176);
    static_assert(TerrainGroundTextureCount==17 && TerrainGroundWeightGroups==5);
    static_assert(sizeof(TerrainShaderData)==640);

    struct FoliageFrameData
    {
        XMFLOAT4 eyeTime, wind;
    };
    static_assert(sizeof(FoliageFrameData)==32);
    static_assert(sizeof(TerrainWaterShaderData)==112);

    struct FoliageGroup
    {
        std::vector<FoliageInstance> instances;
        BoundingBox bounds{};
    };
    struct FoliageChunk
    {
        uint64_t stamp=0;
        // A terrain chunk is subdivided into 8x8 spatial cells, then species.
        std::map<std::pair<int,int>,FoliageGroup> groups;
    };
    struct FoliageStream
    {
        std::vector<FoliageInstance> visible, uploaded;
        ComPtr<ID3D11Buffer> buffer;
        ComPtr<ID3D11ShaderResourceView> view;
        UINT capacity=0;
    };
    struct TerrainRenderCache
    {
        uint64_t revision=0, placementRevision=0;
        size_t placementCount=0;
        std::map<int,TerrainChunk> chunks;
        std::vector<std::array<float,4>> splatScratch; // reused between chunk uploads
        std::map<int,std::vector<size_t>> placementIndex;
        std::map<int,FoliageChunk> foliageChunks;
        std::shared_ptr<Material> surface;
        std::shared_ptr<TerrainGroundViews> groundViews;
        TerrainShaderData groundData;
        ComPtr<ID3D11Buffer> terrainConstants, foliageConstants;
        ComPtr<ID3D11SamplerState> cardSampler;
        struct PlantAsset
        {
            std::shared_ptr<Model> model;
            std::shared_ptr<Material> material;
            FoliageStream color, shadow;
            std::vector<BoundingBox> shadowBounds;
            float modelRadius=0;
        };
        std::map<int,PlantAsset> plantAssets;
        std::shared_ptr<Model> waterMesh;
        int waterChunksX=0, waterChunksZ=0;
        float waterCellSize=0.f, waterExtendRange=0.f;
        bool waterExtend=false;
        ComPtr<ID3D11Texture2D> waterHeightmapTex;
        ComPtr<ID3D11ShaderResourceView> waterHeightmapSRV;
        uint64_t waterHeightRevision=0;
        int waterHeightChunksX=0, waterHeightChunksZ=0;
        float waterHeightCellSize=0.f, waterMinY=0.f, waterMaxY=0.f;
        ComPtr<ID3D11Buffer> waterConstants;
        ComPtr<ID3D11SamplerState> waterSampler;
        std::shared_ptr<Shader> waterShader;
        std::string waterLoadedCustomShader;
        bool waterCustomFailed=false;
        std::string error;
    };

    namespace
    {
        // Keep GPU and CPU storage across frames. No upload when the visible
        // cached placement list is unchanged (wind does not modify it).
        void UploadInstances(Renderer& r,FoliageStream& stream)
        {
            const UINT count=static_cast<UINT>(stream.visible.size());
            if(!count) return;
            if(count>stream.capacity)
            {
                UINT capacity=1;
                while(capacity<count) capacity*=2;
                D3D11_BUFFER_DESC desc{};
                desc.ByteWidth=capacity*sizeof(FoliageInstance);
                desc.Usage=D3D11_USAGE_DEFAULT;
                desc.BindFlags=D3D11_BIND_SHADER_RESOURCE;
                desc.MiscFlags=D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
                desc.StructureByteStride=sizeof(FoliageInstance);
                ComPtr<ID3D11Buffer> buffer;
                DX::Check(r.GetDevice()->CreateBuffer(&desc,nullptr,buffer.GetAddressOf()));
                D3D11_SHADER_RESOURCE_VIEW_DESC viewDesc{};
                viewDesc.Format=DXGI_FORMAT_UNKNOWN;
                viewDesc.ViewDimension=D3D11_SRV_DIMENSION_BUFFER;
                viewDesc.Buffer.FirstElement=0;
                viewDesc.Buffer.NumElements=capacity;
                ComPtr<ID3D11ShaderResourceView> srv;
                DX::Check(r.GetDevice()->CreateShaderResourceView(buffer.Get(),&viewDesc,srv.GetAddressOf()));
                stream.buffer=std::move(buffer);
                stream.view=std::move(srv);
                stream.capacity=capacity;
                stream.uploaded.clear();
            }
            const UINT bytes=static_cast<UINT>(count*sizeof(FoliageInstance));
            if(stream.uploaded.size()==count &&
                std::memcmp(stream.uploaded.data(),stream.visible.data(),bytes)==0) return;
            D3D11_BOX box{0,0,0,bytes,1,1};
            r.GetContext()->UpdateSubresource(stream.buffer.Get(),0,&box,stream.visible.data(),0,0);
            stream.uploaded=stream.visible;
        }

        std::shared_ptr<Model> MakeModel(Renderer& renderer,const std::vector<Vertex>& v,const std::vector<uint32_t>& i)
        {
            auto m=std::make_shared<Model>(); m->Init(&renderer); m->CreateProcedural(v,i); return m;
        }
        // Every outer edge keeps full-resolution samples, even at coarse LOD.
        // Transition cells triangulate a fan to the edge, so neighbours share
        // exactly the same boundary (no skirts or T-junctions).
        std::shared_ptr<Model> BuildMesh(Renderer& r,const TerrainData& t,int cx,int cz,int step)
        {
            auto topology=BuildTerrainTopology(step,t.heightResolution);
            std::vector<Vertex> vertices; vertices.reserve(topology.points.size());
            for(auto point:topology.points)
            {
                int x=point[0],z=point[1];
                int gx=cx*t.heightResolution+x,gz=cz*t.heightResolution+z;
                const auto n=t.GroundNormalAt(gx,gz);
                vertices.push_back({{gx*t.HeightCellSize(),t.Get(gx,gz).height,gz*t.HeightCellSize()},
                    {float(x)/t.heightResolution,float(z)/t.heightResolution},{n[0],n[1],n[2]}});
            }
            return MakeModel(r,vertices,topology.indices);
        }
        void UpdateSplat(Renderer& r,TerrainData& t,TerrainChunk& chunk,int cx,int cz,
            std::vector<std::array<float,4>>& weights,Profiler::Frame* profile)
        {
            const int N=t.textureResolution+1;
            const bool allocate=!chunk.splatTexture || !chunk.splat || chunk.splatSize!=N;
            auto region=t.SurfaceDirtyRegion(cx,cz);
            // New/streamed chunks and changes to base rules or resolution
            // need every pixel. A missing rectangle is a safe full-update fallback.
            if(allocate || chunk.surfaceRevision!=t.surfaceRevision || region.Empty() ||
                region.left<0 || region.top<0 || region.right>N || region.bottom>N)
                region={0,0,N,N};
            const auto geometryStamp=t.ChunkVersion(cx,cz);
            {
                Profiler::Scope scope(Profiler::Stage::TerrainSplatCpu);
                if(t.HasAutomaticBaseRules())
                {
                    if(allocate || chunk.surfaceRevision!=t.surfaceRevision ||
                       chunk.baseGeometryStamp!=geometryStamp || chunk.baseGeometryRevision!=t.geometryRevision ||
                       chunk.baseSlots.size()!=size_t(N)*N)
                        t.BuildSurfaceBaseSlots(cx,cz,region,chunk.baseSlots);
                }
                else chunk.baseSlots.clear();
                t.BuildSurfaceRegion(cx,cz,region,weights,&chunk.baseSlots);
            }
            Profiler::Scope upload(Profiler::Stage::TerrainSplatGpu);
            const size_t area=size_t(region.Width())*region.Height();
            const UINT pitch=UINT(region.Width()*sizeof(weights[0]));
            if(allocate)
            {
                D3D11_TEXTURE2D_DESC desc{};
                desc.Width=N; desc.Height=N; desc.MipLevels=1; desc.ArraySize=TerrainGroundWeightGroups;
                desc.Format=DXGI_FORMAT_R32G32B32A32_FLOAT;
                desc.SampleDesc.Count=1; desc.Usage=D3D11_USAGE_DEFAULT; desc.BindFlags=D3D11_BIND_SHADER_RESOURCE;
                std::array<D3D11_SUBRESOURCE_DATA,TerrainGroundWeightGroups> data{};
                for(int group=0;group<TerrainGroundWeightGroups;++group)
                    data[group]={weights.data()+size_t(group)*area,pitch,0};
                ComPtr<ID3D11Texture2D> texture; ComPtr<ID3D11ShaderResourceView> srv;
                DX::Check(r.GetDevice()->CreateTexture2D(&desc,data.data(),texture.GetAddressOf()));
                DX::Check(r.GetDevice()->CreateShaderResourceView(texture.Get(),nullptr,srv.GetAddressOf()));
                chunk.splatTexture=std::move(texture);
                chunk.splat=std::move(srv);
                chunk.splatSize=N;
                if(profile) ++profile->terrainSplatAllocations;
            }
            else
            {
                // Update only the dirty rectangle in each array slice. The
                // source rows are packed to the rectangle width, not the chunk.
                const D3D11_BOX box{UINT(region.left),UINT(region.top),0,UINT(region.right),UINT(region.bottom),1};
                for(int group=0;group<TerrainGroundWeightGroups;++group)
                    r.GetContext()->UpdateSubresource(chunk.splatTexture.Get(),D3D11CalcSubresource(0,group,1),
                        &box,weights.data()+size_t(group)*area,pitch,0);
                if(profile) ++profile->terrainSplatUpdates;
            }
            if(profile) profile->terrainSplatTexels+=area; // lattice samples, all weight groups
            chunk.surfaceStamp=t.SurfaceChunkVersion(cx,cz);
            chunk.surfaceRevision=t.surfaceRevision;
            chunk.baseGeometryStamp=geometryStamp;
            chunk.baseGeometryRevision=t.geometryRevision;
            t.ClearSurfaceDirtyRegion(cx,cz);
        }
        std::shared_ptr<Model> BuildCards(Renderer& r,bool crossed)
        {
            std::vector<Vertex> v; std::vector<uint32_t> indices;
            for(int i=0;i<(crossed?2:1);++i)
            {
                float x=i?0:.5f, z=i?.5f:0;
                for(int back=0;back<2;++back)
                {
                    // Texture cards approximate a clump of vegetation, not a flat wall.
                    // Give both faces and both crossed planes the same terrain-local up
                    // lighting normal so camera-facing yaw and wind shear cannot flip the light.
                    uint32_t k=uint32_t(v.size());
                    v.insert(v.end(),{{{-x,0,-z},{0,1},{0,1,0}},{{-x,1,-z},{0,0},{0,1,0}},
                        {{x,1,z},{1,0},{0,1,0}},{{x,0,z},{1,1},{0,1,0}}});
                    if(back) indices.insert(indices.end(),{k,k+2,k+1,k,k+3,k+2});
                    else indices.insert(indices.end(),{k,k+1,k+2,k,k+2,k+3});
                }
            }
            return MakeModel(r,v,indices);
        }
        void LoadAssets(TerrainRenderCache& c,TerrainComponent& t,ResourceManager& resources)
        {
            auto& renderer=resources.GetRenderer();
            auto texture=[&](const std::string& p){return resources.LoadTexture(resources.ResolveAssetPath(std::filesystem::u8path(p)).wstring());};
            c.error.clear(); c.surface=std::make_shared<Material>(); c.surface->Init(&renderer);
            c.surface->customShader=resources.LoadShader(AssetPath(L"Shaders/TerrainVS.hlsl"),AssetPath(L"Shaders/Terrain.hlsl"));
            if(!c.terrainConstants)
            {
                D3D11_BUFFER_DESC desc{};
                desc.ByteWidth=sizeof(TerrainShaderData); desc.Usage=D3D11_USAGE_DEFAULT;
                desc.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
                DX::Check(renderer.GetDevice()->CreateBuffer(&desc,nullptr,c.terrainConstants.GetAddressOf()));
            }
            if(!c.foliageConstants)
            {
                D3D11_BUFFER_DESC desc{};
                desc.ByteWidth=sizeof(FoliageFrameData); desc.Usage=D3D11_USAGE_DEFAULT;
                desc.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
                DX::Check(renderer.GetDevice()->CreateBuffer(&desc,nullptr,c.foliageConstants.GetAddressOf()));
            }
            if(!c.cardSampler)
            {
                D3D11_SAMPLER_DESC desc{};
                desc.Filter=D3D11_FILTER_MIN_MAG_MIP_LINEAR;
                desc.AddressU=desc.AddressV=desc.AddressW=D3D11_TEXTURE_ADDRESS_CLAMP;
                desc.ComparisonFunc=D3D11_COMPARISON_NEVER;
                desc.MaxAnisotropy=1; desc.MaxLOD=D3D11_FLOAT32_MAX;
                DX::Check(renderer.GetDevice()->CreateSamplerState(&desc,c.cardSampler.GetAddressOf()));
            }
            c.groundViews=std::make_shared<TerrainGroundViews>();
            c.groundData={};
            const XMFLOAT4 palette[]={{.28f,.43f,.20f,1},{.36f,.24f,.13f,1},
                {.44f,.45f,.43f,1},{.72f,.65f,.42f,1}};
            for(int i=0;i<TerrainGroundTextureCount;++i)
            {
                const auto layer=t.GroundTexture(i);
                c.groundData.layers[i]={layer.tileSize[0],layer.tileSize[1],0,0};
                c.groundData.colors[i]=palette[layer.fallbackColor];
                if(!layer.asset.empty())
                    try
                    {
                        auto path=layer.asset;
                        auto ext=std::filesystem::u8path(path).extension().wstring();
                        std::transform(ext.begin(),ext.end(),ext.begin(),[](wchar_t ch){return std::towlower(ch);});
                        XMFLOAT4 tint{1,1,1,1};
                        if(ext==L".material")
                        {
                            // Terrain shares a diffuse blend and lighting model;
                            // material entries contribute their albedo and tint.
                            auto material=MaterialAsset::Load(resources.ResolveAssetPath(std::filesystem::u8path(path)));
                            path=material.albedo; tint=material.color;
                        }
                        if(!path.empty())
                        {
                            (*c.groundViews)[i]=texture(path)->GetShaderResourceView();
                            c.groundData.layers[i].w=(*c.groundViews)[i]?1.f:0.f;
                        }
                        c.groundData.colors[i]=tint;
                    }
                    catch(const std::exception& e){ c.error=e.what(); }
            }
            c.plantAssets.clear();
            c.placementIndex.clear(); c.foliageChunks.clear();
            c.placementRevision=0;
            c.revision=t.revision;
        }
        TerrainRenderCache::PlantAsset& LoadPlant(TerrainRenderCache& c,const TerrainComponent& t,int index,ResourceManager& resources)
        {
            auto [it,inserted]=c.plantAssets.try_emplace(index);
            auto& out=it->second;
            if(!inserted || index<0 || size_t(index)>=t.species.size()) return out;
            const auto& type=t.species[index];
            auto& renderer=resources.GetRenderer();
            auto texture=[&](const std::string& p){return resources.LoadTexture(resources.ResolveAssetPath(std::filesystem::u8path(p)).wstring());};
            try
            {
                auto material=std::make_shared<Material>(); material->Init(&renderer);
                material->settings.color={type.color[0],type.color[1],type.color[2],1};
                if(type.kind==1)
                {
                    material->SetTexture(texture(type.asset));
                    material->customShader=resources.LoadShader(AssetPath(L"Shaders/TerrainFoliageInstancedVS.hlsl"),
                        AssetPath(L"Shaders/TerrainFoliageInstancedPS.hlsl"));
                    out.model=BuildCards(renderer,type.crossPlanes);
                    material->settings.customParameters={type.alphaCutoff,type.groundBlend,0,0};
                    // Ground tint uses the same dedicated terrain SRVs as the surface.
                }
                else
                {
                    material->customShader=resources.LoadShader(AssetPath(L"Shaders/TerrainFoliageInstancedVS.hlsl"),
                        AssetPath(L"Shaders/Pixel.hlsl"));
                    if(!type.diffuse.empty()) material->SetTexture(texture(type.diffuse));
                    // A mesh with no diffuse override has no alpha texture on this path.
                    material->settings.alphaCutoff=type.diffuse.empty()?0.f:type.alphaCutoff;
                    out.model=resources.LoadModel(resources.ResolveAssetPath(std::filesystem::u8path(type.asset)).string());
                }
                if(!out.model) throw std::runtime_error("Missing foliage model");
                const auto bounds=out.model->GetBounds();
                const auto& center=bounds.Center; const auto& extent=bounds.Extents;
                out.modelRadius=std::hypot(std::abs(center.x)+extent.x,
                    std::abs(center.y)+extent.y,std::abs(center.z)+extent.z);
                out.material=std::move(material);
            }
            catch(const std::exception& e){c.error=e.what();}
            return out;
        }

        void UpdatePlacementIndex(TerrainRenderCache& c,const TerrainComponent& t)
        {
            if(c.placementRevision==t.placementRevision && c.placementCount==t.plants.size()) return;
            // Indices can shift after an erase, so rebuild the index, but cached
            // instances in untouched chunks remain valid. Direct untracked
            // placement changes conservatively invalidate all foliage.
            if(c.placementRevision==t.placementRevision) c.foliageChunks.clear();
            c.placementIndex.clear();
            const float size=t.ChunkSize();
            for(size_t i=0;i<t.plants.size();++i)
            {
                const auto& p=t.plants[i];
                if(!t.InBounds(p.x,p.z)) continue;
                int cx=(std::min)(t.chunksX-1,int(p.x/size)),cz=(std::min)(t.chunksZ-1,int(p.z/size));
                c.placementIndex[cz*TerrainMaxChunks+cx].push_back(i);
            }
            c.placementCount=t.plants.size();
            c.placementRevision=t.placementRevision;
        }

        void RefreshFoliageGround(FoliageInstance& instance,const TerrainPlantSpecies& type,
            TerrainFoliageSampler& sampler,bool geometry)
        {
            const float x=instance.rootYaw.x,z=instance.rootYaw.z;
            if(geometry)
            {
                const float groundHeight=sampler.Height(x,z);
                instance.rootYaw.y=groundHeight+type.yOffset;
                instance.groundNormalHeight.w=groundHeight;
                const float radius=instance.alignment0Radius.w;
                auto alignment=XMMatrixIdentity();
                if(type.kind==0 && type.alignToGround)
                {
                    // Same centered difference as the original mesh foliage alignment.
                    const float h=sampler.HeightSpacing();
                    auto normal=XMVector3Normalize(XMVectorSet(sampler.Height(x-h,z)-sampler.Height(x+h,z),2*h,
                        sampler.Height(x,z-h)-sampler.Height(x,z+h),0));
                    auto axis=XMVector3Cross(XMVectorSet(0,1,0,0),normal);
                    if(XMVectorGetX(XMVector3LengthSq(axis))>1e-8f)
                        alignment=XMMatrixRotationAxis(axis,std::acos(std::clamp(XMVectorGetY(normal),-1.f,1.f)));
                }
                XMStoreFloat4(&instance.alignment0Radius,alignment.r[0]);
                XMStoreFloat4(&instance.alignment1,alignment.r[1]);
                XMStoreFloat4(&instance.alignment2,alignment.r[2]);
                instance.alignment0Radius.w=radius;
                if(type.kind==1 && type.groundBlend>0)
                {
                    const auto n=sampler.GroundNormal(x,z);
                    instance.groundNormalHeight={n[0],n[1],n[2],groundHeight};
                }
            }
            if(type.kind==1 && type.groundBlend>0)
                instance.weights=sampler.SurfaceWeights(x,z);
        }

        void RebuildFoliageBounds(FoliageGroup& group)
        {
            if(group.instances.empty()) return;
            const float limit=(std::numeric_limits<float>::max)();
            XMFLOAT3 lo{limit,limit,limit},hi{-limit,-limit,-limit};
            for(const auto& instance:group.instances)
            {
                const auto& p=instance.rootYaw;
                const float r=instance.alignment0Radius.w;
                lo.x=(std::min)(lo.x,p.x-r); lo.y=(std::min)(lo.y,p.y-r); lo.z=(std::min)(lo.z,p.z-r);
                hi.x=(std::max)(hi.x,p.x+r); hi.y=(std::max)(hi.y,p.y+r); hi.z=(std::max)(hi.z,p.z+r);
            }
            group.bounds.Center={(lo.x+hi.x)*.5f,(lo.y+hi.y)*.5f,(lo.z+hi.z)*.5f};
            // Recompute extents from the center to avoid inward rounding.
            const auto& center=group.bounds.Center;
            group.bounds.Extents={(std::max)(hi.x-center.x,center.x-lo.x),
                (std::max)(hi.y-center.y,center.y-lo.y),(std::max)(hi.z-center.z,center.z-lo.z)};
        }

        FoliageChunk BuildFoliageChunk(TerrainRenderCache& c,const TerrainComponent& t,
            ResourceManager& resources,int cx,int cz,uint64_t stamp,const TerrainChunk& surfaceChunk,
            Profiler::Frame* profile)
        {
            FoliageChunk result; result.stamp=stamp;
            const auto found=c.placementIndex.find(cz*TerrainMaxChunks+cx);
            if(found==c.placementIndex.end()) return result;
            constexpr int subdivisions=8;
            const float chunkSize=t.ChunkSize(), groupSize=chunkSize/subdivisions;
            TerrainFoliageSampler sampler(t,cx,cz,&surfaceChunk.baseSlots);
            const size_t speciesCount=t.species.size();
            // The maps own the cached objects; use stable pointers to avoid
            // thousands of debug STL lookups when plants share a species/cell.
            std::vector<TerrainRenderCache::PlantAsset*> assets(speciesCount,nullptr);
            std::vector<FoliageGroup*> groups(subdivisions*subdivisions*speciesCount,nullptr);
            for(size_t index:found->second)
            {
                const auto& p=t.plants[index];
                if(p.species<0 || size_t(p.species)>=speciesCount) continue;
                auto*& plant=assets[p.species];
                if(!plant) plant=&LoadPlant(c,t,p.species,resources);
                if(!plant->model || !plant->material) continue;
                const auto& type=t.species[p.species];

                FoliageInstance instance{};
                instance.rootYaw={p.x,0.f,p.z,type.randomRotation?p.yaw:0.f};
                instance.scaleWindBillboard={p.scale*type.width,p.scale*type.height,
                    type.windInfluence,(type.kind==1 && type.billboard)?1.f:0.f};
                // Maximum possible wind, including all live slider settings.
                instance.alignment0Radius.w=plant->modelRadius*p.scale*(std::max)(type.width,type.height)*
                    (1.f+1.34f*type.windInfluence)+.01f;
                RefreshFoliageGround(instance,type,sampler,true);
                const int gx=std::clamp(int((p.x-cx*chunkSize)/groupSize),0,subdivisions-1);
                const int gz=std::clamp(int((p.z-cz*chunkSize)/groupSize),0,subdivisions-1);
                const int cell=gz*subdivisions+gx;
                auto*& group=groups[size_t(cell)*speciesCount+p.species];
                if(!group) group=&result.groups[{cell,p.species}];
                group->instances.push_back(instance);
                if(profile) ++profile->foliageInstancesResampled;
            }
            for(auto& [key,group]:result.groups) RebuildFoliageBounds(group);
            return result;
        }

        void RefreshFoliageChunk(FoliageChunk& cached,const TerrainComponent& t,int cx,int cz,
            const TerrainChunk& surfaceChunk,const TerrainFoliageRegion& dirty,uint64_t stamp,
            Profiler::Frame* profile)
        {
            TerrainFoliageSampler sampler(t,cx,cz,&surfaceChunk.baseSlots);
            for(auto& [key,group]:cached.groups)
            {
                const auto& type=t.species[key.second];
                if(!dirty.geometry && (type.kind!=1 || type.groundBlend<=0)) continue;
                const auto& center=group.bounds.Center;
                const auto& extent=group.bounds.Extents;
                if(center.x+extent.x<dirty.left || center.x-extent.x>dirty.right ||
                   center.z+extent.z<dirty.top || center.z-extent.z>dirty.bottom) continue;
                bool changed=false;
                for(auto& instance:group.instances)
                {
                    if(!dirty.Contains(instance.rootYaw.x,instance.rootYaw.z)) continue;
                    RefreshFoliageGround(instance,type,sampler,dirty.geometry);
                    changed=true;
                    if(profile) ++profile->foliageInstancesResampled;
                }
                if(changed && dirty.geometry) RebuildFoliageBounds(group);
            }
            cached.stamp=stamp;
            if(profile) ++profile->foliagePartialRefreshes;
        }

        // Test a spatial group once. Entirely accepted groups append contiguous
        // cached data in bulk. Only partially intersecting groups need the
        // cheaper per-instance sphere tests (no terrain sampling or transforms).
        void CullFoliageGroup(const FoliageGroup& group,TerrainRenderCache::PlantAsset& plant,
            FXMMATRIX worldView,float worldViewStretch,const BoundingFrustum& frustum,
            float range,bool shadow,Profiler::Frame* profile)
        {
            BoundingBox viewBounds;
            group.bounds.Transform(viewBounds,worldView);
            const auto count=group.instances.size();
            if(profile) ++profile->foliageGroupsTested;
            if(!FoliageWithinDistance(viewBounds,range))
            {
                if(profile) {profile->foliageDistanceCulled+=count; ++profile->foliageGroupsRejected;}
                return;
            }
            const bool distanceAll=FoliageCompletelyWithinDistance(viewBounds,range);
            const auto visibility=frustum.Contains(viewBounds);
            if(visibility==DISJOINT && !shadow)
            {
                if(profile) {profile->foliageFrustumCulled+=count; ++profile->foliageGroupsRejected;}
                return;
            }

            const auto shadowStart=plant.shadow.visible.size();
            if(shadow && distanceAll)
                plant.shadow.visible.insert(plant.shadow.visible.end(),group.instances.begin(),group.instances.end());

            if(distanceAll && visibility==CONTAINS)
            {
                plant.color.visible.insert(plant.color.visible.end(),group.instances.begin(),group.instances.end());
                if(profile) profile->foliageVisible+=count;
            }
            else if(distanceAll && visibility==DISJOINT)
            {
                if(profile) profile->foliageFrustumCulled+=count;
            }
            else for(const auto& instance:group.instances)
            {
                BoundingSphere sphere;
                XMStoreFloat3(&sphere.Center,XMVector3TransformCoord(
                    XMVectorSet(instance.rootYaw.x,instance.rootYaw.y,instance.rootYaw.z,1),worldView));
                sphere.Radius=instance.alignment0Radius.w*worldViewStretch;
                const float limit=range+sphere.Radius;
                if(!distanceAll && range>0 && XMVectorGetX(XMVector3LengthSq(XMLoadFloat3(&sphere.Center)))>limit*limit)
                { if(profile) ++profile->foliageDistanceCulled; continue; }

                if(shadow && !distanceAll) plant.shadow.visible.push_back(instance);
                const bool visible=visibility==CONTAINS || (visibility!=DISJOINT && frustum.Contains(sphere)!=DISJOINT);
                if(visible)
                {
                    plant.color.visible.push_back(instance);
                    if(profile) ++profile->foliageVisible;
                }
                else if(profile) ++profile->foliageFrustumCulled;
            }
            if(plant.shadow.visible.size()!=shadowStart) plant.shadowBounds.push_back(group.bounds);
        }
    }

    std::vector<TerrainDraw> TerrainSystem::Prepare(Registry& registry,ResourceManager& resources,const XMFLOAT3& eye,
        FXMMATRIX view,const BoundingFrustum& frustum)
    {
        Profiler::Scope timing(Profiler::Stage::TerrainPrepare);
        std::vector<TerrainDraw> draws;
        // One monotonic time sample for this frame; shadows use the same prepared transforms.
        using Clock=std::chrono::steady_clock;
        static const auto start=Clock::now();
        const double seconds=std::chrono::duration<double>(Clock::now()-start).count();
        auto* pool=registry.GetPool<TerrainComponent>(); if(!pool) return draws;
        auto& renderer=resources.GetRenderer();
        auto* profile=Profiler::GetFrame();
        for(auto& [id,t]:pool->data)
        {
            if(!t.enabled || !IsEntityActive(registry,id) || !registry.HasComponent<TransformComponent>(id)) continue;
            if(!t.runtime.cache) t.runtime.cache=std::make_shared<TerrainRenderCache>();
            auto& c=*t.runtime.cache;
            try
            {
                if(c.revision!=t.revision)
                {
                    Profiler::Scope scope(Profiler::Stage::TerrainAssets);
                    t.Validate(); LoadAssets(c,t,resources);
                }
                // Tile sizes are terrain-local and continuous across chunk boundaries.
                const auto& tileData=c.groundData;
                auto world=TransformSystem::GetWorldMatrix(registry,id);
                float det=XMVectorGetX(XMMatrixDeterminant(world));
                if(!std::isfinite(det)||std::abs(det)<1e-8f) continue;
                XMFLOAT3 local; XMStoreFloat3(&local,XMVector3TransformCoord(XMLoadFloat3(&eye),XMMatrixInverse(nullptr,world)));
                if(!std::isfinite(local.x)||!std::isfinite(local.z)) continue;
                const auto worldView=world*view;
                // Frobenius norm is a conservative upper bound on linear
                // stretch, including nonuniform scales and parent shear.
                const float worldViewStretch=std::sqrt(
                    XMVectorGetX(XMVector3LengthSq(worldView.r[0]))+
                    XMVectorGetX(XMVector3LengthSq(worldView.r[1]))+
                    XMVectorGetX(XMVector3LengthSq(worldView.r[2])));
                {
                    Profiler::Scope scope(Profiler::Stage::TerrainFoliageIndex);
                    UpdatePlacementIndex(c,t);
                }
                // GPU animation parameters are independent of cached placement
                // data. Wrap the common period of the three wave frequencies.
                constexpr double pi=3.14159265358979323846;
                const double angle=t.wind.direction*pi/180.;
                const double phase=std::fmod(seconds*t.wind.speed,2*pi/.06);
                FoliageFrameData frame{{local.x,local.y,local.z,float(phase)},
                    {float(std::cos(angle)),float(std::sin(angle)),t.wind.enabled?t.wind.strength:0.f,t.wind.gust}};
                {
                    Profiler::Scope scope(Profiler::Stage::TerrainFrameUpload);
                    renderer.GetContext()->UpdateSubresource(c.foliageConstants.Get(),0,nullptr,&frame,0,0);
                }
                for(auto it=c.chunks.begin();it!=c.chunks.end();)
                {
                    int cx=it->first%TerrainMaxChunks,cz=it->first/TerrainMaxChunks;
                    if(cx>=t.chunksX || cz>=t.chunksZ || !t.ShouldLoad(cx,cz,local.x,local.z,true))
                    {
                        c.foliageChunks.erase(it->first);
                        it=c.chunks.erase(it);
                    }
                    else ++it;
                }
                for(auto& [species,asset]:c.plantAssets)
                {
                    asset.color.visible.clear(); asset.shadow.visible.clear(); asset.shadowBounds.clear();
                }
                XMFLOAT4X4 matrix; XMStoreFloat4x4(&matrix,world);
                std::vector<int> wanted;
                for(int cz=0;cz<t.chunksZ;++cz) for(int cx=0;cx<t.chunksX;++cx)
                {
                    int key=cz*TerrainMaxChunks+cx;
                    if(c.chunks.contains(key)||t.ShouldLoad(cx,cz,local.x,local.z,false)) wanted.push_back(key);
                }
                float size=t.ChunkSize();
                auto dist=[&](int key){return std::hypot((key%TerrainMaxChunks+.5f)*size-local.x,(key/TerrainMaxChunks+.5f)*size-local.z);};
                std::sort(wanted.begin(),wanted.end(),[&](int a,int b){return dist(a)<dist(b);});
                int loads=0, lodChanges=0;
                std::unordered_set<int> activeSpecies;
                for(int key:wanted)
                {
                    int cx=key%TerrainMaxChunks,cz=key/TerrainMaxChunks;
                    if(!c.chunks.contains(key))
                    {
                        if(t.autoStreaming && loads>=4) continue;
                        ++loads;
                    }
                    auto& chunk=c.chunks[key]; int step=t.LodStep(cx,cz,local.x,local.z);
                    const auto meshStamp=t.ChunkVersion(cx,cz);
                    const auto surfaceStamp=t.SurfaceChunkVersion(cx,cz);
                    const auto foliageStamp=t.FoliageChunkVersion(cx,cz);
                    if(chunk.mesh && chunk.step!=step && t.lodEnabled && lodChanges>=4) step=chunk.step;
                    if(chunk.mesh && chunk.step!=step) ++lodChanges;
                    if(!chunk.mesh || chunk.step!=step || chunk.meshStamp!=meshStamp ||
                       chunk.meshRevision!=t.geometryRevision)
                    {
                        Profiler::Scope scope(Profiler::Stage::TerrainMeshBuild);
                        chunk.mesh=BuildMesh(renderer,t,cx,cz,step);
                        chunk.step=step; chunk.meshStamp=meshStamp; chunk.meshRevision=t.geometryRevision;
                    }
                    if(!chunk.splat || chunk.splatSize!=t.textureResolution+1 ||
                       chunk.surfaceStamp!=surfaceStamp || chunk.surfaceRevision!=t.surfaceRevision)
                        UpdateSplat(renderer,t,chunk,cx,cz,c.splatScratch,profile);
                    TerrainDraw surface{chunk.mesh,c.surface,matrix,chunk.splat,t.castShadows,c.terrainConstants,tileData,{}};
                    surface.groundViews=c.groundViews;
                    BoundingBox surfaceBounds;
                    chunk.mesh->GetBounds().Transform(surfaceBounds,worldView);
                    surface.mainPass=frustum.Contains(surfaceBounds)!=DISJOINT;
                    draws.push_back(std::move(surface)); // shadow coverage also examines resident terrain

                    auto cached=c.foliageChunks.find(key);
                    const bool missing=cached==c.foliageChunks.end();
                    if(missing || cached->second.stamp!=foliageStamp)
                    {
                        const auto dirty=t.FoliageDirtyRegion(cx,cz);
                        // Only texture ground tint may be deferred. Sculpting
                        // keeps affected plants grounded live; new placements
                        // must also become visible immediately.
                        const bool defer=!missing && t.runtime.deferFoliageTint &&
                            dirty.valid && !dirty.geometry && !dirty.placements;
                        if(defer)
                        {
                            if(profile) ++profile->foliageRefreshDeferred;
                        }
                        else
                        {
                            Profiler::Scope scope(Profiler::Stage::TerrainFoliageCache);
                            if(!missing && dirty.valid && !dirty.placements)
                                RefreshFoliageChunk(cached->second,t,cx,cz,chunk,dirty,foliageStamp,profile);
                            else
                            {
                                if(profile) ++profile->foliageCacheRebuilds;
                                auto rebuilt=BuildFoliageChunk(c,t,resources,cx,cz,foliageStamp,chunk,profile);
                                cached=c.foliageChunks.insert_or_assign(key,std::move(rebuilt)).first;
                            }
                            t.ClearFoliageDirtyRegion(cx,cz);
                        }
                    }
                    {
                        Profiler::Scope scope(Profiler::Stage::TerrainFoliageVisibility);
                        for(const auto& [groupKey,group]:cached->second.groups)
                        {
                            const int species=groupKey.second;
                            activeSpecies.insert(species);
                            auto asset=c.plantAssets.find(species);
                            if(asset==c.plantAssets.end()) continue;
                            const auto& type=t.species[species];
                            CullFoliageGroup(group,asset->second,worldView,worldViewStretch,frustum,
                                type.kind==2?t.treeDistance:t.foliageDistance,
                                t.castShadows&&type.kind!=1&&type.castShadows,profile);
                        }
                    }
                }
                for(auto it=c.plantAssets.begin();it!=c.plantAssets.end();)
                {
                    if(!activeSpecies.contains(it->first)) {it=c.plantAssets.erase(it); continue;}
                    auto& asset=it->second;
                    auto appendBatch=[&](FoliageStream& stream,bool isShadow)
                    {
                        if(stream.visible.empty()) return;
                        {
                            Profiler::Scope scope(Profiler::Stage::TerrainFoliageUpload);
                            UploadInstances(renderer,stream);
                        }
                        TerrainDraw batch{asset.model,asset.material,matrix,{},isShadow,c.terrainConstants,tileData,
                            t.species[it->first].kind==1?c.cardSampler:ComPtr<ID3D11SamplerState>{}};
                        if(t.species[it->first].kind==1) batch.groundViews=c.groundViews;
                        batch.instances=stream.view;
                        batch.instanceCount=static_cast<uint32_t>(stream.visible.size());
                        batch.mainPass=!isShadow;
                        batch.foliageConstants=c.foliageConstants;
                        if(isShadow) batch.shadowBounds=asset.shadowBounds;
                        draws.push_back(std::move(batch));
                        if(profile && !isShadow) ++profile->foliageBatches;
                    };
                    appendBatch(asset.color,false);
                    appendBatch(asset.shadow,true);
                    ++it;
                }
            }
            catch(const std::exception& e){ c.error=e.what(); }
        }
        return draws;
    }

    void TerrainSystem::ReloadWaterShader(TerrainComponent& t)
    {
        if(!t.runtime.cache)
        {
            return;
        }
        auto& c=*t.runtime.cache;
        c.waterShader.reset();
        c.waterLoadedCustomShader.clear();
        c.waterCustomFailed=false;
        c.error.clear();
    }

    namespace
    {
        std::vector<float> BuildWaterAxisCoords(float aTotalSpan, float anExtend, bool anExtended, int aCoreSteps, int aBorderSteps)
        {
            std::vector<float> coords;
            coords.reserve(static_cast<size_t>(aCoreSteps + 1 + (anExtended ? aBorderSteps * 2 : 0)));
            if(anExtended && anExtend > 0.01f)
            {
                for(int i = aBorderSteps; i >= 1; --i)
                {
                    const float t = static_cast<float>(i) / static_cast<float>(aBorderSteps);
                    // Denser rings near the shoreline border, wider toward the horizon.
                    coords.push_back(-anExtend * (t * t));
                }
            }
            for(int i = 0; i <= aCoreSteps; ++i)
            {
                const float t = static_cast<float>(i) / static_cast<float>(aCoreSteps);
                coords.push_back(aTotalSpan * t);
            }
            if(anExtended && anExtend > 0.01f)
            {
                for(int i = 1; i <= aBorderSteps; ++i)
                {
                    const float t = static_cast<float>(i) / static_cast<float>(aBorderSteps);
                    coords.push_back(aTotalSpan + anExtend * (t * t));
                }
            }
            return coords;
        }

        std::shared_ptr<Model> BuildWaterMesh(Renderer& renderer, const TerrainData& t)
        {
            const float width = static_cast<float>(t.Width()) * t.HeightCellSize();
            const float depth = static_cast<float>(t.Depth()) * t.HeightCellSize();
            const bool extend = t.water.extendWater && t.water.extendRange > 0.01f;
            const float ext = extend ? t.water.extendRange : 0.0f;

            const int coreX = std::clamp(t.chunksX * 16, 32, 96);
            const int coreZ = std::clamp(t.chunksZ * 16, 32, 96);
            const int borderSteps = extend ? 10 : 0;

            const auto xs = BuildWaterAxisCoords(width, ext, extend, coreX, borderSteps);
            const auto zs = BuildWaterAxisCoords(depth, ext, extend, coreZ, borderSteps);
            const int nx = static_cast<int>(xs.size());
            const int nz = static_cast<int>(zs.size());

            std::vector<Vertex> vertices;
            vertices.reserve(static_cast<size_t>(nx) * nz);
            for(int z = 0; z < nz; ++z)
            {
                for(int x = 0; x < nx; ++x)
                {
                    const float px = xs[static_cast<size_t>(x)];
                    const float pz = zs[static_cast<size_t>(z)];
                    vertices.push_back({ { px, 0.0f, pz }, { px / (std::max)(width, 1.0f), pz / (std::max)(depth, 1.0f) }, { 0.0f, 1.0f, 0.0f } });
                }
            }

            std::vector<uint32_t> indices;
            indices.reserve(static_cast<size_t>(nx - 1) * (nz - 1) * 6);
            for(int z = 0; z < nz - 1; ++z)
            {
                for(int x = 0; x < nx - 1; ++x)
                {
                    const uint32_t a = static_cast<uint32_t>(z * nx + x);
                    const uint32_t b = a + 1;
                    const uint32_t c = a + static_cast<uint32_t>(nx);
                    const uint32_t d = c + 1;
                    indices.push_back(a);
                    indices.push_back(c);
                    indices.push_back(b);
                    indices.push_back(b);
                    indices.push_back(c);
                    indices.push_back(d);
                }
            }
            return MakeModel(renderer, vertices, indices);
        }

        void UpdateWaterHeightmap(Renderer& renderer, TerrainRenderCache& cache, const TerrainData& t)
        {
            const int srcW = t.Width();
            const int srcD = t.Depth();
            const int texW = (std::min)(srcW + 1, 256);
            const int texH = (std::min)(srcD + 1, 256);
            std::vector<float> heights(static_cast<size_t>(texW) * texH, 0.0f);
            float minY = (std::numeric_limits<float>::max)();
            float maxY = -(std::numeric_limits<float>::max)();
            const float totalW = static_cast<float>(srcW) * t.HeightCellSize();
            const float totalD = static_cast<float>(srcD) * t.HeightCellSize();
            for(int y = 0; y < texH; ++y)
            {
                const float v = (texH > 1) ? static_cast<float>(y) / static_cast<float>(texH - 1) : 0.0f;
                const float lz = v * totalD;
                for(int x = 0; x < texW; ++x)
                {
                    const float u = (texW > 1) ? static_cast<float>(x) / static_cast<float>(texW - 1) : 0.0f;
                    const float lx = u * totalW;
                    const float h = t.Height(lx, lz);
                    heights[static_cast<size_t>(y) * texW + x] = h;
                    minY = (std::min)(minY, h);
                    maxY = (std::max)(maxY, h);
                }
            }
            D3D11_TEXTURE2D_DESC desc{};
            desc.Width = static_cast<UINT>(texW);
            desc.Height = static_cast<UINT>(texH);
            desc.MipLevels = 1;
            desc.ArraySize = 1;
            desc.Format = DXGI_FORMAT_R32_FLOAT;
            desc.SampleDesc.Count = 1;
            desc.Usage = D3D11_USAGE_DEFAULT;
            desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            D3D11_SUBRESOURCE_DATA initData{};
            initData.pSysMem = heights.data();
            initData.SysMemPitch = static_cast<UINT>(texW * sizeof(float));
            ComPtr<ID3D11Texture2D> tex;
            DX::Check(renderer.GetDevice()->CreateTexture2D(&desc, &initData, tex.GetAddressOf()));
            D3D11_SHADER_RESOURCE_VIEW_DESC srvDesc{};
            srvDesc.Format = desc.Format;
            srvDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
            srvDesc.Texture2D.MipLevels = 1;
            ComPtr<ID3D11ShaderResourceView> srv;
            DX::Check(renderer.GetDevice()->CreateShaderResourceView(tex.Get(), &srvDesc, srv.GetAddressOf()));
            cache.waterHeightmapTex = std::move(tex);
            cache.waterHeightmapSRV = std::move(srv);
            cache.waterHeightRevision = t.geometryRevision;
            cache.waterHeightChunksX = t.chunksX;
            cache.waterHeightChunksZ = t.chunksZ;
            cache.waterHeightCellSize = t.cellSize;
            cache.waterMinY = (minY <= maxY) ? minY : 0.0f;
            cache.waterMaxY = (minY <= maxY) ? maxY : 0.0f;
        }
    }

    std::vector<TerrainWaterDraw> TerrainSystem::PrepareWater(Registry& registry, ResourceManager& resources,
        const XMFLOAT3& eye, FXMMATRIX view, const BoundingFrustum& frustum)
    {
        std::vector<TerrainWaterDraw> waterDraws;
        auto* pool = registry.GetPool<TerrainComponent>();
        if(!pool)
        {
            return waterDraws;
        }
        using Clock = std::chrono::steady_clock;
        static const auto start = Clock::now();
        const float seconds = static_cast<float>(std::chrono::duration<double>(Clock::now() - start).count());
        auto& renderer = resources.GetRenderer();

        for(auto& [id, t] : pool->data)
        {
            if(!t.enabled || !t.water.enabled || !IsEntityActive(registry, id) || !registry.HasComponent<TransformComponent>(id))
            {
                continue;
            }
            if(!t.runtime.cache)
            {
                t.runtime.cache = std::make_shared<TerrainRenderCache>();
            }
            auto& c = *t.runtime.cache;
            try
            {
                auto world = TransformSystem::GetWorldMatrix(registry, id);
                const float det = XMVectorGetX(XMMatrixDeterminant(world));
                if(!std::isfinite(det) || std::abs(det) < 1e-8f)
                {
                    continue;
                }

                // Ensure water mesh matches terrain size & extension settings.
                if(!c.waterMesh ||
                   c.waterChunksX != t.chunksX ||
                   c.waterChunksZ != t.chunksZ ||
                   c.waterCellSize != t.cellSize ||
                   c.waterExtend != t.water.extendWater ||
                   c.waterExtendRange != t.water.extendRange)
                {
                    c.waterMesh = BuildWaterMesh(renderer, t);
                    c.waterChunksX = t.chunksX;
                    c.waterChunksZ = t.chunksZ;
                    c.waterCellSize = t.cellSize;
                    c.waterExtend = t.water.extendWater;
                    c.waterExtendRange = t.water.extendRange;
                }

                // Ensure heightmap texture stays synced for real shoreline depth & foam.
                if(!c.waterHeightmapSRV ||
                   c.waterHeightRevision != t.geometryRevision ||
                   c.waterHeightChunksX != t.chunksX ||
                   c.waterHeightChunksZ != t.chunksZ ||
                   c.waterHeightCellSize != t.cellSize)
                {
                    UpdateWaterHeightmap(renderer, c, t);
                }

                if(!c.waterConstants)
                {
                    D3D11_BUFFER_DESC desc{};
                    desc.ByteWidth = sizeof(TerrainWaterShaderData);
                    desc.Usage = D3D11_USAGE_DEFAULT;
                    desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
                    DX::Check(renderer.GetDevice()->CreateBuffer(&desc, nullptr, c.waterConstants.ReleaseAndGetAddressOf()));
                }
                if(!c.waterSampler)
                {
                    D3D11_SAMPLER_DESC sDesc{};
                    sDesc.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
                    sDesc.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
                    sDesc.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
                    sDesc.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
                    sDesc.MaxLOD = D3D11_FLOAT32_MAX;
                    DX::Check(renderer.GetDevice()->CreateSamplerState(&sDesc, c.waterSampler.ReleaseAndGetAddressOf()));
                }

                // Select built-in Water.hlsl or user-imported custom pixel shader.
                const std::string wantedCustom = (t.water.style == TerrainWaterStyle::Custom) ? t.water.customShader : std::string{};
                if(wantedCustom != c.waterLoadedCustomShader)
                {
                    c.waterShader.reset();
                    c.waterCustomFailed = false;
                }
                if(!c.waterShader)
                {
                    const auto vsPath = AssetPath(L"Shaders/WaterVS.hlsl");
                    const auto defaultPsPath = AssetPath(L"Shaders/Water.hlsl");
                    if(!wantedCustom.empty() && !c.waterCustomFailed)
                    {
                        try
                        {
                            const auto customPsPath = resources.ResolveAssetPath(std::filesystem::u8path(wantedCustom));
                            auto loaded = std::make_shared<Shader>();
                            loaded->Init(&renderer);
                            loaded->LoadVertexShader(vsPath);
                            loaded->LoadPixelShader(customPsPath);
                            loaded->CreateObjectConstantBuffer();
                            c.waterShader = std::move(loaded);
                            c.waterLoadedCustomShader = wantedCustom;
                            c.error.clear();
                        }
                        catch(const std::exception& ex)
                        {
                            c.waterCustomFailed = true;
                            c.waterLoadedCustomShader = wantedCustom;
                            c.error = std::string("Water shader error: ") + ex.what();
                            std::cerr << "[Water] " << c.error << '\n';
                            c.waterShader = resources.LoadShader(vsPath, defaultPsPath);
                        }
                    }
                    else
                    {
                        c.waterShader = resources.LoadShader(vsPath, defaultPsPath);
                        c.waterLoadedCustomShader = wantedCustom;
                    }
                }

                const float width = static_cast<float>(t.Width()) * t.HeightCellSize();
                const float depth = static_cast<float>(t.Depth()) * t.HeightCellSize();
                const float ext = t.water.extendWater ? t.water.extendRange : 0.0f;
                BoundingBox localBounds(
                    { width * 0.5f, t.water.level, depth * 0.5f },
                    { width * 0.5f + ext, (std::max)(1.0f, t.water.waveHeight * 2.0f), depth * 0.5f + ext });
                BoundingBox viewBounds;
                localBounds.Transform(viewBounds, world * view);
                if(frustum.Contains(viewBounds) == DISJOINT)
                {
                    continue;
                }

                TerrainWaterDraw draw;
                draw.model = c.waterMesh;
                draw.shader = c.waterShader;
                XMStoreFloat4x4(&draw.world, world);
                draw.constants = c.waterConstants;
                draw.heightmap = c.waterHeightmapSRV;
                draw.sampler = c.waterSampler;
                draw.data.timeLevel = { seconds, t.water.level, static_cast<float>(t.water.style), t.water.opacity };
                draw.data.waves = { t.water.waveHeight, t.water.waveSpeed, t.water.waveScale, t.water.foamWidth };
                draw.data.bounds = { width, depth, c.waterMinY, c.waterMaxY };
                draw.data.shallow = { t.water.shallowColor[0], t.water.shallowColor[1], t.water.shallowColor[2], c.waterHeightmapSRV ? 1.0f : 0.0f };
                draw.data.deep = { t.water.deepColor[0], t.water.deepColor[1], t.water.deepColor[2], t.water.extendWater ? 1.0f : 0.0f };
                draw.data.foam = { t.water.foamColor[0], t.water.foamColor[1], t.water.foamColor[2], t.water.extendRange };
                draw.data.eye = { eye.x, eye.y, eye.z, 0.0f };
                waterDraws.push_back(std::move(draw));
            }
            catch(const std::exception& e)
            {
                c.error = e.what();
            }
        }

        // Also prepare water meshes for River and Lake Circle splines with createWater enabled.
        auto* splinePool = registry.GetPool<TerrainSplineComponent>();
        if(splinePool && !splinePool->data.empty())
        {
            struct SplineWaterCacheEntry
            {
                std::shared_ptr<Model> mesh;
                std::shared_ptr<Shader> shader;
                std::string loadedCustom;
                bool customFailed = false;
                ComPtr<ID3D11Buffer> constants;
                ComPtr<ID3D11SamplerState> sampler;
                // Signature to detect when mesh needs rebuilding.
                int mode = -1;
                bool followTerrain = false;
                float width = 0.0f;
                float waterLevelOffset = 0.0f;
                uint64_t terrainGeoRev = 0;
                Entity terrainId = 0;
                std::vector<XMFLOAT3> points;
                XMFLOAT4X4 world{};
                float avgWaterY = 0.0f;
                bool flatUseHeightmap = false;
                BoundingBox localBounds{};
            };
            static std::map<Entity, SplineWaterCacheEntry> sSplineWaterCache;

            // Prune destroyed or disabled spline entries.
            for(auto it = sSplineWaterCache.begin(); it != sSplineWaterCache.end(); )
            {
                auto found = splinePool->data.find(it->first);
                if(found == splinePool->data.end() || !found->second.enabled || !found->second.createWater ||
                   (found->second.mode != TerrainSplineMode::River && found->second.mode != TerrainSplineMode::LakeCircle))
                {
                    it = sSplineWaterCache.erase(it);
                }
                else
                {
                    ++it;
                }
            }

            // Pick primary active terrain (if any) for real shoreline depth & foam heightmap.
            Entity primaryTerrainId = 0;
            TerrainComponent* primaryTerrain = nullptr;
            XMMATRIX terrainWorld = XMMatrixIdentity();
            XMMATRIX terrainInv = XMMatrixIdentity();
            if(pool)
            {
                for(auto& [tId, tComp] : pool->data)
                {
                    if(tComp.enabled && IsEntityActive(registry, tId) && registry.HasComponent<TransformComponent>(tId))
                    {
                        const XMMATRIX tw = TransformSystem::GetWorldMatrix(registry, tId);
                        const float det = XMVectorGetX(XMMatrixDeterminant(tw));
                        if(std::isfinite(det) && std::abs(det) >= 1e-8f)
                        {
                            primaryTerrainId = tId;
                            primaryTerrain = &tComp;
                            terrainWorld = tw;
                            terrainInv = XMMatrixInverse(nullptr, tw);
                            break;
                        }
                    }
                }
            }

            auto evalCatmull = [](const std::vector<XMFLOAT3>& pts, size_t seg, float u, bool closed) -> XMFLOAT3
            {
                const size_t n = pts.size();
                const auto& p0 = closed ? pts[(seg + n - 1) % n] : pts[seg == 0 ? 0 : seg - 1];
                const auto& p1 = pts[seg % n];
                const auto& p2 = closed ? pts[(seg + 1) % n] : pts[seg + 1];
                const auto& p3 = closed ? pts[(seg + 2) % n] : pts[(seg + 2 < n) ? (seg + 2) : (n - 1)];
                const float u2 = u * u;
                const float u3 = u2 * u;
                auto f = [&](float a, float b, float c, float d)
                {
                    return 0.5f * ((2.0f * b) + (-a + c) * u + (2.0f * a - 5.0f * b + 4.0f * c - d) * u2 + (-a + 3.0f * b - 3.0f * c + d) * u3);
                };
                return { f(p0.x, p1.x, p2.x, p3.x), f(p0.y, p1.y, p2.y, p3.y), f(p0.z, p1.z, p2.z, p3.z) };
            };

            for(const auto& [sId, sp] : splinePool->data)
            {
                if(!sp.enabled || !sp.createWater || !IsEntityActive(registry, sId) || !registry.HasComponent<TransformComponent>(sId))
                {
                    continue;
                }
                const bool isLake = (sp.mode == TerrainSplineMode::LakeCircle);
                const bool isRiver = (sp.mode == TerrainSplineMode::River);
                if(!isLake && !isRiver)
                {
                    continue;
                }
                if(sp.points.size() < (isLake ? 3u : 2u))
                {
                    continue;
                }

                const XMMATRIX spWorld = TransformSystem::GetWorldMatrix(registry, sId);
                const bool useTerrainSpace = (primaryTerrain != nullptr);
                const XMMATRIX toMeshSpace = useTerrainSpace ? (spWorld * terrainInv) : XMMatrixIdentity();
                const XMMATRIX drawWorld = useTerrainSpace ? terrainWorld : spWorld;
                XMFLOAT4X4 drawWorldF{};
                XMStoreFloat4x4(&drawWorldF, drawWorld);

                auto& entry = sSplineWaterCache[sId];
                const uint64_t geoRev = primaryTerrain ? primaryTerrain->geometryRevision : 0;
                const bool pointsMatch = (entry.points.size() == sp.points.size()) &&
                    (std::memcmp(entry.points.data(), sp.points.data(), sp.points.size() * sizeof(XMFLOAT3)) == 0);
                const bool worldMatch = (std::memcmp(&entry.world, &drawWorldF, sizeof(XMFLOAT4X4)) == 0);
                const bool needRebuild = !entry.mesh ||
                    entry.mode != static_cast<int>(sp.mode) ||
                    entry.followTerrain != sp.followTerrain ||
                    entry.width != sp.width ||
                    entry.waterLevelOffset != sp.waterLevelOffset ||
                    entry.terrainGeoRev != geoRev ||
                    entry.terrainId != primaryTerrainId ||
                    !pointsMatch ||
                    !worldMatch;

                if(needRebuild)
                {
                    std::vector<XMFLOAT3> line;
                    const size_t n = sp.points.size();
                    const size_t segCount = isLake ? n : (n - 1);
                    constexpr int kSubdiv = 14;
                    line.reserve(segCount * kSubdiv + 1);
                    for(size_t seg = 0; seg < segCount; ++seg)
                    {
                        const int steps = (seg + 1 == segCount && !isLake) ? (kSubdiv + 1) : kSubdiv;
                        for(int k = 0; k < steps; ++k)
                        {
                            const float u = static_cast<float>(k) / static_cast<float>(kSubdiv);
                            const XMFLOAT3 pLocal = evalCatmull(sp.points, seg, u, isLake);
                            XMFLOAT3 pMesh{};
                            XMStoreFloat3(&pMesh, XMVector3TransformCoord(XMLoadFloat3(&pLocal), toMeshSpace));
                            line.push_back(pMesh);
                        }
                    }

                    if(line.size() < 2)
                    {
                        continue;
                    }

                    // Determine elevation & whether water surface is flat enough for real heightmap depth.
                    float minY = (std::numeric_limits<float>::max)();
                    float maxY = -(std::numeric_limits<float>::max)();
                    double sumY = 0.0;
                    for(auto& pt : line)
                    {
                        if(primaryTerrain && sp.followTerrain)
                        {
                            pt.y = primaryTerrain->Height(pt.x, pt.z) + pt.y;
                        }
                        minY = (std::min)(minY, pt.y);
                        maxY = (std::max)(maxY, pt.y);
                        sumY += pt.y;
                    }
                    const float avgWaterY = static_cast<float>(sumY / static_cast<double>(line.size())) + sp.waterLevelOffset;
                    const bool flat = isLake || ((maxY - minY) < 0.30f);

                    std::vector<Vertex> verts;
                    std::vector<uint32_t> indices;
                    float bMinX = (std::numeric_limits<float>::max)(), bMaxX = -(std::numeric_limits<float>::max)();
                    float bMinY = (std::numeric_limits<float>::max)(), bMaxY = -(std::numeric_limits<float>::max)();
                    float bMinZ = (std::numeric_limits<float>::max)(), bMaxZ = -(std::numeric_limits<float>::max)();
                    auto expandBounds = [&](float x, float y, float z)
                    {
                        bMinX = (std::min)(bMinX, x); bMaxX = (std::max)(bMaxX, x);
                        bMinY = (std::min)(bMinY, y); bMaxY = (std::max)(bMaxY, y);
                        bMinZ = (std::min)(bMinZ, z); bMaxZ = (std::max)(bMaxZ, z);
                    };

                    if(isLake && line.size() >= 3)
                    {
                        double cx = 0.0, cz = 0.0;
                        for(const auto& pt : line)
                        {
                            cx += pt.x;
                            cz += pt.z;
                        }
                        const float centerX = static_cast<float>(cx / static_cast<double>(line.size()));
                        const float centerZ = static_cast<float>(cz / static_cast<double>(line.size()));
                        const uint32_t ringPts = static_cast<uint32_t>(line.size());
                        constexpr int kRings = 5;
                        constexpr float kExpand = 0.85f;

                        verts.reserve(1 + static_cast<size_t>(kRings) * ringPts);
                        verts.push_back({ { centerX, 0.0f, centerZ }, { 0.5f, 0.5f }, { 0.0f, 1.0f, 0.0f } });
                        expandBounds(centerX, avgWaterY, centerZ);
                        for(int r = 1; r <= kRings; ++r)
                        {
                            const float frac = static_cast<float>(r) / static_cast<float>(kRings);
                            for(uint32_t i = 0; i < ringPts; ++i)
                            {
                                const float dx = line[i].x - centerX;
                                const float dz = line[i].z - centerZ;
                                const float len = std::hypot(dx, dz);
                                const float extra = (r == kRings && len > 0.01f) ? (kExpand / len) : 0.0f;
                                const float px = centerX + dx * (frac + extra);
                                const float pz = centerZ + dz * (frac + extra);
                                verts.push_back({ { px, 0.0f, pz }, { px * 0.05f, pz * 0.05f }, { 0.0f, 1.0f, 0.0f } });
                                expandBounds(px, avgWaterY, pz);
                            }
                        }
                        // Inner fan.
                        for(uint32_t i = 0; i < ringPts; ++i)
                        {
                            const uint32_t next = (i + 1) % ringPts;
                            indices.push_back(0);
                            indices.push_back(1 + next);
                            indices.push_back(1 + i);
                        }
                        // Outer concentric rings.
                        for(int r = 1; r < kRings; ++r)
                        {
                            const uint32_t baseA = 1 + static_cast<uint32_t>(r - 1) * ringPts;
                            const uint32_t baseB = 1 + static_cast<uint32_t>(r) * ringPts;
                            for(uint32_t i = 0; i < ringPts; ++i)
                            {
                                const uint32_t next = (i + 1) % ringPts;
                                indices.push_back(baseA + i);
                                indices.push_back(baseA + next);
                                indices.push_back(baseB + i);
                                indices.push_back(baseA + next);
                                indices.push_back(baseB + next);
                                indices.push_back(baseB + i);
                            }
                        }
                    }
                    else
                    {
                        // River ribbon strip (slightly wider than riverbed to tuck cleanly under banks).
                        const float halfW = (std::max)(0.4f, sp.width * 0.5f) + 0.65f;
                        constexpr int kCols = 5;
                        const size_t rows = line.size();
                        verts.reserve(rows * kCols);
                        for(size_t i = 0; i < rows; ++i)
                        {
                            const auto& prev = line[i > 0 ? i - 1 : 0];
                            const auto& next = line[(i + 1 < rows) ? (i + 1) : (rows - 1)];
                            float tx = next.x - prev.x;
                            float tz = next.z - prev.z;
                            const float tLen = std::hypot(tx, tz);
                            if(tLen > 1e-5f)
                            {
                                tx /= tLen;
                                tz /= tLen;
                            }
                            else
                            {
                                tx = 1.0f;
                                tz = 0.0f;
                            }
                            const float sx = -tz;
                            const float sz = tx;
                            const float vy = flat ? 0.0f : (line[i].y + sp.waterLevelOffset);
                            const float worldY = flat ? avgWaterY : vy;
                            for(int cIdx = 0; cIdx < kCols; ++cIdx)
                            {
                                const float u = static_cast<float>(cIdx) / static_cast<float>(kCols - 1);
                                const float sideOff = (u * 2.0f - 1.0f) * halfW;
                                const float px = line[i].x + sx * sideOff;
                                const float pz = line[i].z + sz * sideOff;
                                verts.push_back({ { px, vy, pz }, { u, static_cast<float>(i) * 0.1f }, { 0.0f, 1.0f, 0.0f } });
                                expandBounds(px, worldY, pz);
                            }
                        }
                        for(size_t i = 0; i + 1 < rows; ++i)
                        {
                            for(int cIdx = 0; cIdx + 1 < kCols; ++cIdx)
                            {
                                const uint32_t a = static_cast<uint32_t>(i * kCols + cIdx);
                                const uint32_t b = a + 1;
                                const uint32_t c0 = a + kCols;
                                const uint32_t d = c0 + 1;
                                indices.push_back(a);
                                indices.push_back(c0);
                                indices.push_back(b);
                                indices.push_back(b);
                                indices.push_back(c0);
                                indices.push_back(d);
                            }
                        }
                    }

                    if(!verts.empty() && !indices.empty())
                    {
                        entry.mesh = MakeModel(renderer, verts, indices);
                        entry.mode = static_cast<int>(sp.mode);
                        entry.followTerrain = sp.followTerrain;
                        entry.width = sp.width;
                        entry.waterLevelOffset = sp.waterLevelOffset;
                        entry.terrainGeoRev = geoRev;
                        entry.terrainId = primaryTerrainId;
                        entry.points = sp.points;
                        entry.world = drawWorldF;
                        entry.avgWaterY = avgWaterY;
                        entry.flatUseHeightmap = flat && (primaryTerrain != nullptr);
                        entry.localBounds = BoundingBox(
                            { (bMinX + bMaxX) * 0.5f, (bMinY + bMaxY) * 0.5f, (bMinZ + bMaxZ) * 0.5f },
                            { (bMaxX - bMinX) * 0.5f + 0.5f, (bMaxY - bMinY) * 0.5f + (std::max)(1.0f, sp.waterWaveHeight * 2.0f), (bMaxZ - bMinZ) * 0.5f + 0.5f });
                    }
                }

                if(!entry.mesh)
                {
                    continue;
                }
                if(!entry.constants)
                {
                    D3D11_BUFFER_DESC desc{};
                    desc.ByteWidth = sizeof(TerrainWaterShaderData);
                    desc.Usage = D3D11_USAGE_DEFAULT;
                    desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
                    DX::Check(renderer.GetDevice()->CreateBuffer(&desc, nullptr, entry.constants.ReleaseAndGetAddressOf()));
                }
                if(!entry.sampler)
                {
                    D3D11_SAMPLER_DESC sDesc{};
                    sDesc.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
                    sDesc.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
                    sDesc.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
                    sDesc.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
                    sDesc.MaxLOD = D3D11_FLOAT32_MAX;
                    DX::Check(renderer.GetDevice()->CreateSamplerState(&sDesc, entry.sampler.ReleaseAndGetAddressOf()));
                }

                const std::string wantedCustom = (sp.waterStyle == TerrainWaterStyle::Custom) ? sp.waterCustomShader : std::string{};
                if(wantedCustom != entry.loadedCustom)
                {
                    entry.shader.reset();
                    entry.customFailed = false;
                }
                if(!entry.shader)
                {
                    const auto vsPath = AssetPath(L"Shaders/WaterVS.hlsl");
                    const auto defaultPsPath = AssetPath(L"Shaders/Water.hlsl");
                    if(!wantedCustom.empty() && !entry.customFailed)
                    {
                        try
                        {
                            const auto customPsPath = resources.ResolveAssetPath(std::filesystem::u8path(wantedCustom));
                            auto loaded = std::make_shared<Shader>();
                            loaded->Init(&renderer);
                            loaded->LoadVertexShader(vsPath);
                            loaded->LoadPixelShader(customPsPath);
                            loaded->CreateObjectConstantBuffer();
                            entry.shader = std::move(loaded);
                            entry.loadedCustom = wantedCustom;
                        }
                        catch(const std::exception& ex)
                        {
                            entry.customFailed = true;
                            entry.loadedCustom = wantedCustom;
                            std::cerr << "[Spline Water] " << ex.what() << '\n';
                            entry.shader = resources.LoadShader(vsPath, defaultPsPath);
                        }
                    }
                    else
                    {
                        entry.shader = resources.LoadShader(vsPath, defaultPsPath);
                        entry.loadedCustom = wantedCustom;
                    }
                }

                BoundingBox viewBounds;
                entry.localBounds.Transform(viewBounds, drawWorld * view);
                if(frustum.Contains(viewBounds) == DISJOINT)
                {
                    continue;
                }

                ComPtr<ID3D11ShaderResourceView> hSrv;
                float tWidth = 1.0f, tDepth = 1.0f, tMinY = 0.0f, tMaxY = 0.0f;
                if(entry.flatUseHeightmap && primaryTerrain)
                {
                    if(!primaryTerrain->runtime.cache)
                    {
                        primaryTerrain->runtime.cache = std::make_shared<TerrainRenderCache>();
                    }
                    auto& tc = *primaryTerrain->runtime.cache;
                    if(!tc.waterHeightmapSRV ||
                       tc.waterHeightRevision != primaryTerrain->geometryRevision ||
                       tc.waterHeightChunksX != primaryTerrain->chunksX ||
                       tc.waterHeightChunksZ != primaryTerrain->chunksZ ||
                       tc.waterHeightCellSize != primaryTerrain->cellSize)
                    {
                        UpdateWaterHeightmap(renderer, tc, *primaryTerrain);
                    }
                    hSrv = tc.waterHeightmapSRV;
                    tWidth = static_cast<float>(primaryTerrain->Width()) * primaryTerrain->HeightCellSize();
                    tDepth = static_cast<float>(primaryTerrain->Depth()) * primaryTerrain->HeightCellSize();
                    tMinY = tc.waterMinY;
                    tMaxY = tc.waterMaxY;
                }

                TerrainWaterDraw draw;
                draw.model = entry.mesh;
                draw.shader = entry.shader;
                draw.world = drawWorldF;
                draw.constants = entry.constants;
                draw.heightmap = hSrv;
                draw.sampler = entry.sampler;
                draw.data.timeLevel = { seconds, (isLake || entry.flatUseHeightmap) ? entry.avgWaterY : 0.0f, static_cast<float>(sp.waterStyle), sp.waterOpacity };
                draw.data.waves = { sp.waterWaveHeight, sp.waterWaveSpeed, sp.waterWaveScale, sp.waterFoamWidth };
                draw.data.bounds = { tWidth, tDepth, tMinY, tMaxY };
                draw.data.shallow = { sp.waterShallowColor[0], sp.waterShallowColor[1], sp.waterShallowColor[2], hSrv ? 1.0f : 0.0f };
                draw.data.deep = { sp.waterDeepColor[0], sp.waterDeepColor[1], sp.waterDeepColor[2], 0.0f };
                draw.data.foam = { sp.waterFoamColor[0], sp.waterFoamColor[1], sp.waterFoamColor[2], 0.0f };
                draw.data.eye = { eye.x, eye.y, eye.z, 0.0f };
                waterDraws.push_back(std::move(draw));
            }
        }
        return waterDraws;
    }

    void TerrainSystem::DrawWater(const std::vector<TerrainWaterDraw>& draws,
        ID3D11DeviceContext* context,
        FXMMATRIX viewProjection,
        ID3D11RasterizerState* doubleSidedRaster)
    {
        if(!context || draws.empty())
        {
            return;
        }
        if(doubleSidedRaster)
        {
            context->RSSetState(doubleSidedRaster);
        }
        for(const auto& d : draws)
        {
            if(!d.model || !d.shader || !d.constants)
            {
                continue;
            }
            const auto world = XMLoadFloat4x4(&d.world);
            d.shader->Use();
            d.shader->UpdateObjectBuffer(world, world * viewProjection);
            context->UpdateSubresource(d.constants.Get(), 0, nullptr, &d.data, 0, 0);
            context->VSSetConstantBuffers(4, 1, d.constants.GetAddressOf());
            context->PSSetConstantBuffers(4, 1, d.constants.GetAddressOf());
            if(d.heightmap)
            {
                ID3D11ShaderResourceView* srv = d.heightmap.Get();
                context->PSSetShaderResources(8, 1, &srv);
            }
            if(d.sampler)
            {
                ID3D11SamplerState* smp = d.sampler.Get();
                context->PSSetSamplers(0, 1, &smp);
            }
            d.model->Render();
            ID3D11ShaderResourceView* nullSrv = nullptr;
            context->PSSetShaderResources(8, 1, &nullSrv);
            ID3D11Buffer* nullBuf = nullptr;
            context->VSSetConstantBuffers(4, 1, &nullBuf);
            context->PSSetConstantBuffers(4, 1, &nullBuf);
        }
    }

    void TerrainSystem::Draw(const std::vector<TerrainDraw>& draws,Shader& standard,FXMMATRIX vp,const XMFLOAT3& eye,
        ID3D11RasterizerState* normalRaster,ID3D11RasterizerState* cutoutRaster)
    {
        auto* currentRaster=normalRaster;
        for(auto& d:draws)
        {
            if(!d.mainPass) continue;
            auto& shader=d.material->customShader?*d.material->customShader:standard;
            auto world=XMLoadFloat4x4(&d.world);
            shader.Use(); shader.UpdateObjectBuffer(world,world*vp);
            d.material->Use(eye);
            auto* srv=d.splat.Get(); auto* context=d.material->GetContext();
            auto* nextRaster=d.material->IsAlphaCutout()?cutoutRaster:normalRaster;
            if(nextRaster!=currentRaster)
            {
                context->RSSetState(nextRaster);
                currentRaster=nextRaster;
            }
            context->PSSetShaderResources(7,1,&srv);
            if(d.groundViews)
            {
                std::array<ID3D11ShaderResourceView*,TerrainGroundTextureCount> views{};
                for(int i=0;i<TerrainGroundTextureCount;++i) views[i]=(*d.groundViews)[i].Get();
                context->PSSetShaderResources(16,UINT(views.size()),views.data());
            }
            if(d.terrainConstants)
            {
                context->UpdateSubresource(d.terrainConstants.Get(),0,nullptr,&d.terrainData,0,0);
                context->PSSetConstantBuffers(4,1,d.terrainConstants.GetAddressOf());
            }
            if(d.cardSampler) context->PSSetSamplers(2,1,d.cardSampler.GetAddressOf());
            if(d.instanceCount)
            {
                // Shader evaluates wind and billboard yaw from stable local
                // placement data and shared animation constants.
                ID3D11ShaderResourceView* instances=d.instances.Get();
                context->VSSetShaderResources(8,1,&instances);
                context->VSSetConstantBuffers(5,1,d.foliageConstants.GetAddressOf());
                d.model->RenderInstanced(d.instanceCount);
                instances=nullptr;
                context->VSSetShaderResources(8,1,&instances);
                ID3D11Buffer* emptyFrame=nullptr;
                context->VSSetConstantBuffers(5,1,&emptyFrame);
            }
            else d.model->Render();
            if(d.cardSampler){ID3D11SamplerState* emptySampler=nullptr; context->PSSetSamplers(2,1,&emptySampler);}
            if(d.groundViews)
            {
                std::array<ID3D11ShaderResourceView*,TerrainGroundTextureCount> emptyViews{};
                context->PSSetShaderResources(16,UINT(emptyViews.size()),emptyViews.data());
            }
            srv=nullptr; context->PSSetShaderResources(7,1,&srv);
            ID3D11Buffer* empty=nullptr; context->PSSetConstantBuffers(4,1,&empty);
        }
    }

    bool TerrainSystem::Raycast(const TerrainComponent& t,FXMVECTOR origin,FXMVECTOR direction,float& distance)
    {
        distance=(std::numeric_limits<float>::max)(); bool hit=false;
        if(t.runtime.cache)
        {
            for(const auto& [key,chunk]:t.runtime.cache->chunks)
            {
                float q=0;
                if(chunk.mesh && chunk.mesh->Raycast(origin,direction,q) && q<distance){distance=q;hit=true;}
            }
            return hit;
        }
        for(int cz=0;cz<t.chunksZ;++cz) for(int cx=0;cx<t.chunksX;++cx)
        {
            float size=t.ChunkSize(), nearestDistance=0;
            BoundingBox box({(cx+.5f)*size,0,(cz+.5f)*size},{size*.5f,256.f,size*.5f});
            if(!box.Intersects(origin,direction,nearestDistance) || nearestDistance>distance) continue;
            auto v=[&](int x,int z){return XMVectorSet(x*t.HeightCellSize(),t.Get(x,z).height,z*t.HeightCellSize(),0);};
            for(int z=cz*t.heightResolution;z<(cz+1)*t.heightResolution;++z) for(int x=cx*t.heightResolution;x<(cx+1)*t.heightResolution;++x)
            {
                auto a=v(x,z),b=v(x+1,z),c=v(x,z+1),d=v(x+1,z+1);
                float q=0;
                if(TriangleTests::Intersects(origin,direction,a,c,b,q)&&q<distance){distance=q;hit=true;}
                if(TriangleTests::Intersects(origin,direction,b,c,d,q)&&q<distance){distance=q;hit=true;}
            }
        }
        return hit;
    }
    std::vector<TerrainObjectFootprint> TerrainSystem::BuildTerrainObjectFootprints(
        const Registry& registry, uint64_t terrainEntity)
    {
        std::vector<TerrainObjectFootprint> footprints;
        const auto* objPool = registry.GetPool<TerrainObjectComponent>();
        const Entity tEntity = static_cast<Entity>(terrainEntity);
        if(!objPool || !registry.HasComponent<TransformComponent>(tEntity))
        {
            return footprints;
        }
        const XMMATRIX terrainWorld = TransformSystem::GetWorldMatrix(const_cast<Registry&>(registry), tEntity);
        const float det = XMVectorGetX(XMMatrixDeterminant(terrainWorld));
        if(!std::isfinite(det) || std::abs(det) < 1e-8f)
        {
            return footprints;
        }
        const XMMATRIX terrainInv = XMMatrixInverse(nullptr, terrainWorld);

        for(const auto& [oEntity, obj] : objPool->data)
        {
            if(!obj.enabled || !obj.applied || !IsEntityActive(registry, oEntity) || !registry.HasComponent<TransformComponent>(oEntity))
            {
                continue;
            }
            const XMMATRIX objWorld = TransformSystem::GetWorldMatrix(const_cast<Registry&>(registry), oEntity);
            const XMMATRIX objInTerrain = objWorld * terrainInv;
            XMVECTOR scaleVec, rotVec, posVec;
            if(!XMMatrixDecompose(&scaleVec, &rotVec, &posVec, objInTerrain))
            {
                continue;
            }
            XMFLOAT3 scale{};
            XMStoreFloat3(&scale, scaleVec);
            const float hx = std::abs(obj.halfExtents.x * scale.x);
            const float hz = std::abs(obj.halfExtents.z * scale.z);
            if(hx <= 0.0f || hz <= 0.0f)
            {
                continue;
            }
            const XMVECTOR localBase = XMVectorSet(
                obj.localOffset.x,
                obj.localOffset.y - obj.halfExtents.y,
                obj.localOffset.z,
                1.0f);
            const XMVECTOR terrainBase = XMVector3TransformCoord(localBase, objInTerrain);
            const XMVECTOR rightVec = XMVector3TransformNormal(XMVectorSet(1.0f, 0.0f, 0.0f, 0.0f), objInTerrain);
            XMFLOAT3 basePos{};
            XMFLOAT3 right{};
            XMStoreFloat3(&basePos, terrainBase);
            XMStoreFloat3(&right, rightVec);

            TerrainObjectFootprint fp;
            fp.centerX = basePos.x;
            fp.centerZ = basePos.z;
            fp.targetHeight = basePos.y + obj.heightOffset;
            fp.halfWidth = hx;
            fp.halfDepth = hz;
            fp.rightX = right.x;
            fp.rightZ = right.z;
            fp.blendRadius = (std::max)(0.0f, obj.blendRadius);
            fp.clearFoliage = obj.clearFoliage;
            footprints.push_back(fp);
        }
        return footprints;
    }
    bool TerrainSystem::ApplyTerrainObjects(Registry& registry, uint64_t terrainEntity)
    {
        auto* terrainPool = registry.GetPool<TerrainComponent>();
        if(!terrainPool || terrainPool->data.empty())
        {
            return false;
        }
        bool anyChanged = false;
        for(auto& [tEntity, terrain] : terrainPool->data)
        {
            if(terrainEntity != 0 && static_cast<uint64_t>(tEntity) != terrainEntity)
            {
                continue;
            }
            if(!terrain.enabled || !IsEntityActive(registry, tEntity))
            {
                continue;
            }
            auto footprints = BuildTerrainObjectFootprints(registry, static_cast<uint64_t>(tEntity));
            if((!footprints.empty() || !terrain.objectBaseHeights.empty()) && terrain.ApplyFootprints(footprints))
            {
                anyChanged = true;
            }
        }
        return anyChanged;
    }
    std::vector<TerrainSplineData> TerrainSystem::BuildTerrainSplineData(
        const Registry& registry, uint64_t terrainEntity)
    {
        std::vector<TerrainSplineData> out;
        const auto* splinePool = registry.GetPool<TerrainSplineComponent>();
        const Entity tEntity = static_cast<Entity>(terrainEntity);
        if(!splinePool || !registry.HasComponent<TransformComponent>(tEntity))
        {
            return out;
        }
        const XMMATRIX terrainWorld = TransformSystem::GetWorldMatrix(const_cast<Registry&>(registry), tEntity);
        const float det = XMVectorGetX(XMMatrixDeterminant(terrainWorld));
        if(!std::isfinite(det) || std::abs(det) < 1e-8f)
        {
            return out;
        }
        const XMMATRIX terrainInv = XMMatrixInverse(nullptr, terrainWorld);

        for(const auto& [sEntity, sp] : splinePool->data)
        {
            if(!sp.enabled || !sp.applied || !IsEntityActive(registry, sEntity) || sp.points.size() < 2 || !registry.HasComponent<TransformComponent>(sEntity))
            {
                continue;
            }
            const XMMATRIX spWorld = TransformSystem::GetWorldMatrix(const_cast<Registry&>(registry), sEntity);
            const XMMATRIX spToTerrain = spWorld * terrainInv;
            TerrainSplineData data;
            data.mode = static_cast<int>(sp.mode);
            data.followTerrain = sp.followTerrain;
            data.width = sp.width;
            data.blendWidth = sp.blendWidth;
            data.clearFoliage = sp.clearFoliage;
            data.riverDepth = sp.riverDepth;
            data.riverBankSlope = sp.riverBankSlope;
            data.riverBedNoise = sp.riverBedNoise;
            data.riverPaintLayer = sp.riverPaintLayer;
            data.roadHeightOffset = sp.roadHeightOffset;
            data.roadFlatMargin = sp.roadFlatMargin;
            data.roadBlendSteepness = sp.roadBlendSteepness;
            data.roadPaintLayer = sp.roadPaintLayer;
            data.roadFoliageMinDistance = sp.roadFoliageMinDistance;
            data.roadFoliageEdgeNoise = sp.roadFoliageEdgeNoise;
            data.roadFoliageFalloffDistance = sp.roadFoliageFalloffDistance;
            data.mountainHeight = sp.mountainHeight;
            data.mountainRidgeSharpness = sp.mountainRidgeSharpness;
            data.mountainNoiseStrength = sp.mountainNoiseStrength;
            data.mountainNoiseFrequency = sp.mountainNoiseFrequency;
            data.mountainPaintLayer = sp.mountainPaintLayer;
            data.mountainSeed = sp.mountainSeed;
            data.lakeDepth = sp.lakeDepth;
            data.lakeBankSlope = sp.lakeBankSlope;
            data.lakeBedNoise = sp.lakeBedNoise;
            data.lakePaintLayer = sp.lakePaintLayer;
            data.points.reserve(sp.points.size());
            for(const auto& p : sp.points)
            {
                XMFLOAT3 localP{};
                XMStoreFloat3(&localP, XMVector3TransformCoord(XMLoadFloat3(&p), spToTerrain));
                data.points.push_back({ localP.x, localP.y, localP.z });
            }
            out.push_back(std::move(data));
        }
        return out;
    }
    bool TerrainSystem::ApplyTerrainSplines(Registry& registry, uint64_t terrainEntity, bool aRefreshFoliage)
    {
        auto* terrainPool = registry.GetPool<TerrainComponent>();
        if(!terrainPool || terrainPool->data.empty())
        {
            return false;
        }
        bool anyChanged = false;
        for(auto& [tEntity, terrain] : terrainPool->data)
        {
            if(terrainEntity != 0 && static_cast<uint64_t>(tEntity) != terrainEntity)
            {
                continue;
            }
            if(!terrain.enabled || !IsEntityActive(registry, tEntity))
            {
                continue;
            }
            auto splines = BuildTerrainSplineData(registry, static_cast<uint64_t>(tEntity));
            if((!splines.empty() || !terrain.splineBaseHeights.empty() || !terrain.splineBasePaint.empty()) &&
               terrain.ApplySplines(splines, aRefreshFoliage))
            {
                anyChanged = true;
            }
        }
        return anyChanged;
    }
    size_t TerrainSystem::LoadedChunks(const TerrainComponent& t){return t.runtime.cache?t.runtime.cache->chunks.size():0;}
    const std::string& TerrainSystem::Error(const TerrainComponent& t){static const std::string empty;return t.runtime.cache?t.runtime.cache->error:empty;}
}
