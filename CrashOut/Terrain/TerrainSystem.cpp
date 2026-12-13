#include "TerrainSystem.h"
#include "FoliageVisibility.h"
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
#include <utility>

using namespace DirectX;
using Microsoft::WRL::ComPtr;
namespace CrashOut
{
    struct TerrainChunk
    {
        int step=0;
        uint64_t stamp=0, revision=0;
        std::shared_ptr<Model> mesh;
        ComPtr<ID3D11ShaderResourceView> splat;
    };
    // Six float4 rows, shared with TerrainFoliageInstancedVS.hlsl.
    // Positions, ground heights, alignment and weights are resolved on cache
    // rebuild. GPU evaluates animation from the frame constants.
    struct FoliageInstance
    {
        XMFLOAT4 rootYaw, scaleWindBillboard;
        XMFLOAT4 alignment0Radius, alignment1, alignment2;
        XMFLOAT4 weights;
    };
    static_assert(sizeof(FoliageInstance)==96);

    struct FoliageFrameData
    {
        XMFLOAT4 eyeTime, wind;
    };
    static_assert(sizeof(FoliageFrameData)==32);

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
        std::map<int,std::vector<size_t>> placementIndex;
        std::map<int,FoliageChunk> foliageChunks;
        std::shared_ptr<Material> surface;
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
            auto topology=BuildTerrainTopology(step);
            std::vector<Vertex> vertices; vertices.reserve(topology.points.size());
            for(auto point:topology.points)
            {
                int x=point[0],z=point[1];
                int gx=cx*TerrainCells+x,gz=cz*TerrainCells+z;
                auto h=[&](int a,int b){return t.Get(a,b).height;};
                XMFLOAT3 n; XMStoreFloat3(&n,XMVector3Normalize(XMVectorSet(
                    h(gx-1,gz)-h(gx+1,gz),2*t.cellSize,h(gx,gz-1)-h(gx,gz+1),0)));
                vertices.push_back({{gx*t.cellSize,h(gx,gz),gz*t.cellSize},{float(x)/TerrainCells,float(z)/TerrainCells},{n.x,n.y,n.z}});
            }
            return MakeModel(r,vertices,topology.indices);
        }
        ComPtr<ID3D11ShaderResourceView> BuildSplat(Renderer& r,const TerrainData& t,int cx,int cz)
        {
            constexpr int N=TerrainCells+1;
            std::vector<std::array<float,4>> weights; weights.reserve(N*N);
            for(int z=0;z<N;++z) for(int x=0;x<N;++x) weights.push_back(t.Get(cx*TerrainCells+x,cz*TerrainCells+z).weights);
            D3D11_TEXTURE2D_DESC desc{};
            desc.Width=N; desc.Height=N; desc.MipLevels=1; desc.ArraySize=1; desc.Format=DXGI_FORMAT_R32G32B32A32_FLOAT;
            desc.SampleDesc.Count=1; desc.Usage=D3D11_USAGE_IMMUTABLE; desc.BindFlags=D3D11_BIND_SHADER_RESOURCE;
            D3D11_SUBRESOURCE_DATA data{weights.data(),N*sizeof(weights[0]),0};
            ComPtr<ID3D11Texture2D> texture; ComPtr<ID3D11ShaderResourceView> srv;
            DX::Check(r.GetDevice()->CreateTexture2D(&desc,&data,texture.GetAddressOf()));
            DX::Check(r.GetDevice()->CreateShaderResourceView(texture.Get(),nullptr,srv.GetAddressOf()));
            return srv;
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
            auto shader=[&](const wchar_t* name){ return resources.LoadShader(AssetPath(L"Shaders/Vertex.hlsl"),AssetPath(name)); };
            c.error.clear(); c.surface=std::make_shared<Material>(); c.surface->Init(&renderer);
            c.surface->customShader=shader(L"Shaders/Terrain.hlsl");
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
            for(int i=0;i<4;++i) if(!t.layers[i].empty())
                try { c.surface->textures[i]=texture(t.layers[i]); }
                catch(const std::exception& e){ c.error=e.what(); }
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
                    // Slots 1..4 carry the actual painted terrain textures for card tinting.
                    for(int i=0;i<4;++i) material->textures[i+1]=c.surface->textures[i];
                }
                else
                {
                    material->customShader=resources.LoadShader(AssetPath(L"Shaders/TerrainFoliageInstancedVS.hlsl"),
                        AssetPath(L"Shaders/Pixel.hlsl"));
                    if(!type.diffuse.empty()) material->SetTexture(texture(type.diffuse));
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
            c.placementIndex.clear();
            c.foliageChunks.clear();
            const float size=TerrainCells*t.cellSize;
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

        FoliageChunk BuildFoliageChunk(TerrainRenderCache& c,const TerrainComponent& t,
            ResourceManager& resources,int cx,int cz,uint64_t stamp)
        {
            FoliageChunk result; result.stamp=stamp;
            const auto found=c.placementIndex.find(cz*TerrainMaxChunks+cx);
            if(found==c.placementIndex.end()) return result;
            constexpr int subdivisions=8;
            const float chunkSize=TerrainCells*t.cellSize, groupSize=chunkSize/subdivisions;
            for(size_t index:found->second)
            {
                const auto& p=t.plants[index];
                if(p.species<0 || size_t(p.species)>=t.species.size()) continue;
                auto& plant=LoadPlant(c,t,p.species,resources);
                if(!plant.model || !plant.material) continue;
                const auto& type=t.species[p.species];

                FoliageInstance instance{};
                instance.rootYaw={p.x,t.Height(p.x,p.z)+type.yOffset,p.z,type.randomRotation?p.yaw:0.f};
                instance.scaleWindBillboard={p.scale*type.width,p.scale*type.height,
                    type.windInfluence,(type.kind==1 && type.billboard)?1.f:0.f};
                auto alignment=XMMatrixIdentity();
                if(type.kind==0 && type.alignToGround)
                {
                    const float h=t.cellSize;
                    auto normal=XMVector3Normalize(XMVectorSet(t.Height(p.x-h,p.z)-t.Height(p.x+h,p.z),2*h,
                        t.Height(p.x,p.z-h)-t.Height(p.x,p.z+h),0));
                    auto axis=XMVector3Cross(XMVectorSet(0,1,0,0),normal);
                    if(XMVectorGetX(XMVector3LengthSq(axis))>1e-8f)
                        alignment=XMMatrixRotationAxis(axis,std::acos(std::clamp(XMVectorGetY(normal),-1.f,1.f)));
                }
                XMStoreFloat4(&instance.alignment0Radius,alignment.r[0]);
                XMStoreFloat4(&instance.alignment1,alignment.r[1]);
                XMStoreFloat4(&instance.alignment2,alignment.r[2]);
                // Maximum possible wind, including all live slider settings.
                // Rotation/alignment preserve radius and wind shear stretches
                // by at most 1 + |bend|. This avoids animated-edge popping.
                const float radius=plant.modelRadius*p.scale*(std::max)(type.width,type.height)*
                    (1.f+1.34f*type.windInfluence)+.01f;
                instance.alignment0Radius.w=radius;
                if(type.kind==1 && type.groundBlend>0)
                {
                    auto w=t.GroundWeights(p.x,p.z);
                    instance.weights={w[0],w[1],w[2],w[3]};
                }
                const int gx=std::clamp(int((p.x-cx*chunkSize)/groupSize),0,subdivisions-1);
                const int gz=std::clamp(int((p.z-cz*chunkSize)/groupSize),0,subdivisions-1);
                auto& group=result.groups[{gz*subdivisions+gx,p.species}];
                const BoundingBox bound({instance.rootYaw.x,instance.rootYaw.y,instance.rootYaw.z},
                    {radius,radius,radius});
                if(group.instances.empty()) group.bounds=bound;
                else
                {
                    BoundingBox merged;
                    BoundingBox::CreateMerged(merged,group.bounds,bound);
                    group.bounds=merged;
                }
                group.instances.push_back(instance);
            }
            return result;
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
            if(!registry.HasComponent<TransformComponent>(id)) continue;
            if(!t.runtime.cache) t.runtime.cache=std::make_shared<TerrainRenderCache>();
            auto& c=*t.runtime.cache;
            try
            {
                if(c.revision!=t.revision)
                {
                    t.Validate(); c.chunks.clear(); LoadAssets(c,t,resources);
                }
                // Tile sizes are terrain-local and continuous across chunk boundaries.
                const auto a=t.TileSize(0),b=t.TileSize(1),d=t.TileSize(2),e=t.TileSize(3);
                TerrainShaderData tileData;
                tileData.tileX={a[0],b[0],d[0],e[0]}; tileData.tileY={a[1],b[1],d[1],e[1]};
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
                UpdatePlacementIndex(c,t);
                // GPU animation parameters are independent of cached placement
                // data. Wrap the common period of the three wave frequencies.
                constexpr double pi=3.14159265358979323846;
                const double angle=t.wind.direction*pi/180.;
                const double phase=std::fmod(seconds*t.wind.speed,2*pi/.06);
                FoliageFrameData frame{{local.x,local.y,local.z,float(phase)},
                    {float(std::cos(angle)),float(std::sin(angle)),t.wind.enabled?t.wind.strength:0.f,t.wind.gust}};
                renderer.GetContext()->UpdateSubresource(c.foliageConstants.Get(),0,nullptr,&frame,0,0);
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
                float size=TerrainCells*t.cellSize;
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
                    auto stamp=t.ChunkVersion(cx,cz);
                    if(chunk.mesh && chunk.step!=step && t.lodEnabled && lodChanges>=4) step=chunk.step;
                    if(chunk.mesh && chunk.step!=step) ++lodChanges;
                    if(!chunk.mesh || chunk.step!=step || chunk.stamp!=stamp || chunk.revision!=t.revision)
                    {
                        auto mesh=BuildMesh(renderer,t,cx,cz,step);
                        if(!chunk.splat || chunk.stamp!=stamp || chunk.revision!=t.revision) chunk.splat=BuildSplat(renderer,t,cx,cz);
                        chunk.mesh=std::move(mesh);
                        chunk.step=step; chunk.stamp=stamp; chunk.revision=t.revision;
                    }
                    TerrainDraw surface{chunk.mesh,c.surface,matrix,chunk.splat,t.castShadows,c.terrainConstants,tileData,{}};
                    BoundingBox surfaceBounds;
                    chunk.mesh->GetBounds().Transform(surfaceBounds,worldView);
                    surface.mainPass=frustum.Contains(surfaceBounds)!=DISJOINT;
                    draws.push_back(std::move(surface)); // shadow coverage also examines resident terrain

                    auto cached=c.foliageChunks.find(key);
                    if(cached==c.foliageChunks.end() || cached->second.stamp!=stamp)
                    {
                        if(profile) ++profile->foliageCacheRebuilds;
                        auto rebuilt=BuildFoliageChunk(c,t,resources,cx,cz,stamp);
                        cached=c.foliageChunks.insert_or_assign(key,std::move(rebuilt)).first;
                    }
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
                for(auto it=c.plantAssets.begin();it!=c.plantAssets.end();)
                {
                    if(!activeSpecies.contains(it->first)) {it=c.plantAssets.erase(it); continue;}
                    auto& asset=it->second;
                    auto appendBatch=[&](FoliageStream& stream,bool isShadow)
                    {
                        if(stream.visible.empty()) return;
                        UploadInstances(renderer,stream);
                        TerrainDraw batch{asset.model,asset.material,matrix,{},isShadow,c.terrainConstants,tileData,
                            t.species[it->first].kind==1?c.cardSampler:ComPtr<ID3D11SamplerState>{}};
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

    void TerrainSystem::Draw(const std::vector<TerrainDraw>& draws,Shader& standard,FXMMATRIX vp,const XMFLOAT3& eye)
    {
        for(auto& d:draws)
        {
            if(!d.mainPass) continue;
            auto& shader=d.material->customShader?*d.material->customShader:standard;
            auto world=XMLoadFloat4x4(&d.world);
            shader.Use(); shader.UpdateObjectBuffer(world,world*vp);
            d.material->Use(eye);
            auto* srv=d.splat.Get(); auto* context=d.material->GetContext();
            context->PSSetShaderResources(7,1,&srv);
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
            float size=TerrainCells*t.cellSize, nearestDistance=0;
            BoundingBox box({(cx+.5f)*size,0,(cz+.5f)*size},{size*.5f,256.f,size*.5f});
            if(!box.Intersects(origin,direction,nearestDistance) || nearestDistance>distance) continue;
            auto v=[&](int x,int z){return XMVectorSet(x*t.cellSize,t.Get(x,z).height,z*t.cellSize,0);};
            for(int z=cz*TerrainCells;z<(cz+1)*TerrainCells;++z) for(int x=cx*TerrainCells;x<(cx+1)*TerrainCells;++x)
            {
                auto a=v(x,z),b=v(x+1,z),c=v(x,z+1),d=v(x+1,z+1);
                float q=0;
                if(TriangleTests::Intersects(origin,direction,a,c,b,q)&&q<distance){distance=q;hit=true;}
                if(TriangleTests::Intersects(origin,direction,b,c,d,q)&&q<distance){distance=q;hit=true;}
            }
        }
        return hit;
    }
    size_t TerrainSystem::LoadedChunks(const TerrainComponent& t){return t.runtime.cache?t.runtime.cache->chunks.size():0;}
    const std::string& TerrainSystem::Error(const TerrainComponent& t){static const std::string empty;return t.runtime.cache?t.runtime.cache->error:empty;}
}
