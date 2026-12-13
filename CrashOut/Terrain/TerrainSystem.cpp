#include "TerrainSystem.h"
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
    struct TerrainRenderCache
    {
        uint64_t revision=0;
        std::map<int,TerrainChunk> chunks;
        std::shared_ptr<Material> surface;
        ComPtr<ID3D11Buffer> terrainConstants;
        ComPtr<ID3D11SamplerState> cardSampler;
        struct PlantAsset {std::shared_ptr<Model> model; std::shared_ptr<Material> material;};
        std::map<int,PlantAsset> plantAssets;
        std::string error;
    };

    namespace
    {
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
                    material->customShader=resources.LoadShader(AssetPath(L"Shaders/Vertex.hlsl"),AssetPath(L"Shaders/TerrainFoliage.hlsl"));
                    out.model=BuildCards(renderer,type.crossPlanes);
                    material->settings.customParameters={type.alphaCutoff,type.groundBlend,0,0};
                    // Slots 1..4 carry the actual painted terrain textures for card tinting.
                    for(int i=0;i<4;++i) material->textures[i+1]=c.surface->textures[i];
                }
                else
                {
                    if(!type.diffuse.empty()) material->SetTexture(texture(type.diffuse));
                    out.model=resources.LoadModel(resources.ResolveAssetPath(std::filesystem::u8path(type.asset)).string());
                }
                out.material=std::move(material);
            }
            catch(const std::exception& e){c.error=e.what();}
            return out;
        }
    }

    std::vector<TerrainDraw> TerrainSystem::Prepare(Registry& registry,ResourceManager& resources,const XMFLOAT3& eye)
    {
        std::vector<TerrainDraw> draws;
        // One monotonic time sample for this frame; shadows use the same prepared transforms.
        using Clock=std::chrono::steady_clock;
        static const auto start=Clock::now();
        const double seconds=std::chrono::duration<double>(Clock::now()-start).count();
        auto* pool=registry.GetPool<TerrainComponent>(); if(!pool) return draws;
        auto& renderer=resources.GetRenderer();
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
                for(auto it=c.chunks.begin();it!=c.chunks.end();)
                {
                    int cx=it->first%TerrainMaxChunks,cz=it->first/TerrainMaxChunks;
                    if(cx>=t.chunksX || cz>=t.chunksZ || !t.ShouldLoad(cx,cz,local.x,local.z,true)) it=c.chunks.erase(it);
                    else ++it;
                }
                // Index placements once by owning chunk, rather than scanning every plant for each chunk.
                std::map<int,std::vector<TerrainPlant>> plants;
                for(const auto& p:t.plants) if(t.InBounds(p.x,p.z))
                {
                    float size=TerrainCells*t.cellSize;
                    int cx=(std::min)(t.chunksX-1,int(p.x/size)), cz=(std::min)(t.chunksZ-1,int(p.z/size));
                    int key=cz*TerrainMaxChunks+cx;
                    if(c.chunks.contains(key)||t.ShouldLoad(cx,cz,local.x,local.z,false)) plants[key].push_back(p);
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
                    draws.push_back({chunk.mesh,c.surface,matrix,chunk.splat,t.castShadows,c.terrainConstants,tileData,{}});
                    for(const auto& p:plants[key])
                    {
                        // Grass cards are culled at the farthest LOD; trees remain visible.
                        if(step>=8 && p.kind!=2) continue;
                        activeSpecies.insert(p.species);
                        auto& plant=LoadPlant(c,t,p.species,resources);
                        if(!plant.model || !plant.material) continue;
                        const auto& type=t.species[p.species];
                        float yaw=type.randomRotation?p.yaw:0.f;
                        if(type.kind==1 && type.billboard)
                        {
                            // Upright camera-facing card. Random yaw is ignored in billboard mode,
                            // since rotating away from the viewer would defeat billboarding.
                            yaw=std::atan2(local.x-p.x,local.z-p.z);
                        }
                        auto alignment=XMMatrixIdentity();
                        if(type.kind==0 && type.alignToGround)
                        {
                            float h=t.cellSize;
                            auto normal=XMVector3Normalize(XMVectorSet(t.Height(p.x-h,p.z)-t.Height(p.x+h,p.z),2*h,
                                t.Height(p.x,p.z-h)-t.Height(p.x,p.z+h),0));
                            auto axis=XMVector3Cross(XMVectorSet(0,1,0,0),normal);
                            if(XMVectorGetX(XMVector3LengthSq(axis))>1e-8f)
                                alignment=XMMatrixRotationAxis(axis,std::acos(std::clamp(XMVectorGetY(normal),-1.f,1.f)));
                        }
                        // A height-proportional shear leaves the root fixed and leans the tips.
                        // Terrain-local wind is shared by cards, mesh foliage and tree shadows.
                        auto bend=t.wind.Sample(p.x,p.z,seconds,type.windInfluence);
                        auto sway=XMMatrixSet(1,0,0,0, bend[0],1,bend[1],0, 0,0,1,0, 0,0,0,1);
                        auto transform=XMMatrixScaling(p.scale*type.width,p.scale*type.height,p.scale*type.width)*XMMatrixRotationY(yaw)*alignment*sway*
                            XMMatrixTranslation(p.x,t.Height(p.x,p.z)+type.yOffset,p.z)*world;
                        XMFLOAT4X4 pm; XMStoreFloat4x4(&pm,transform);
                        auto data=tileData;
                        if(type.kind==1 && type.groundBlend>0)
                        {
                            auto w=t.GroundWeights(p.x,p.z);
                            data.weights={w[0],w[1],w[2],w[3]}; data.anchor={p.x,p.z,0,0};
                        }
                        draws.push_back({plant.model,plant.material,pm,{},t.castShadows&&p.kind!=1&&type.castShadows,c.terrainConstants,data,type.kind==1?c.cardSampler:ComPtr<ID3D11SamplerState>{}});
                    }
                }
                for(auto it=c.plantAssets.begin();it!=c.plantAssets.end();)
                    if(!activeSpecies.contains(it->first)) it=c.plantAssets.erase(it); else ++it;
            }
            catch(const std::exception& e){ c.error=e.what(); }
        }
        return draws;
    }

    void TerrainSystem::Draw(const std::vector<TerrainDraw>& draws,Shader& standard,FXMMATRIX vp,const XMFLOAT3& eye)
    {
        for(auto& d:draws)
        {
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
            d.model->Render();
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
