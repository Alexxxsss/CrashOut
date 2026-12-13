#include "TerrainData.h"
#include <random>
#include <stdexcept>

namespace CrashOut
{
    TerrainTopology BuildTerrainTopology(int step)
    {
        if(step!=1 && step!=2 && step!=4 && step!=8) throw std::invalid_argument("Invalid terrain LOD step");
        TerrainTopology topology;
        std::map<std::pair<int,int>,uint32_t> lookup;
        auto add=[&](int x,int z)
        {
            auto key=std::make_pair(x,z);
            auto it=lookup.find(key); if(it!=lookup.end()) return it->second;
            auto i=uint32_t(topology.points.size()); lookup.emplace(key,i);
            topology.points.push_back({x,z}); return i;
        };
        auto& indices=topology.indices;
        // Full-resolution edge vertices guarantee matching boundary positions
        // and topology across chunks even when their LOD differs.
        for(int z=0;z<TerrainCells;z+=step) for(int x=0;x<TerrainCells;x+=step)
        {
            int b=x+step,d=z+step;
            if(step==1 || (x>0 && z>0 && b<TerrainCells && d<TerrainCells))
            {
                auto a=add(x,z), c=add(x,d), e=add(b,z), f=add(b,d);
                indices.insert(indices.end(),{a,c,e,e,c,f});
            }
            else
            {
                std::vector<uint32_t> ring;
                for(int j=z;j<d;j+=x==0?1:step) ring.push_back(add(x,j));
                for(int i=x;i<b;i+=d==TerrainCells?1:step) ring.push_back(add(i,d));
                for(int j=d;j>z;j-=b==TerrainCells?1:step) ring.push_back(add(b,j));
                for(int i=b;i>x;i-=z==0?1:step) ring.push_back(add(i,z));
                auto center=add(x+step/2,z+step/2);
                for(size_t i=0;i<ring.size();++i) indices.insert(indices.end(),{center,ring[i],ring[(i+1)%ring.size()]});
            }
        }
        return topology;
    }

    bool TerrainWind::IsValid() const
    {
        auto range=[](float v,float lo,float hi){return std::isfinite(v)&&v>=lo&&v<=hi;};
        return range(direction,0,360)&&range(strength,0,1)&&range(speed,0,10)&&range(gust,0,1);
    }
    std::array<float,2> TerrainWind::Sample(float x,float z,double seconds,float influence) const
    {
        if(!enabled || strength<=0 || influence<=0 || !IsValid() ||
            !std::isfinite(x)||!std::isfinite(z)||!std::isfinite(seconds)||!std::isfinite(influence)) return {};
        constexpr double pi=3.14159265358979323846;
        double angle=direction*pi/180, dx=std::cos(angle), dz=std::sin(angle);
        // Shared travelling waves: nearby plants move together, with small crosswind variation.
        double along=x*dx+z*dz, across=-x*dz+z*dx;
        double t=seconds*speed;
        double wave=std::sin(t*2.1-along*.23+across*.065);
        double pulse=.5+.5*std::sin(t*.72-along*.075);
        double bend=strength*influence*(.40+.35*wave+gust*.45*pulse);
        double side=strength*influence*.14*std::sin(t*1.5-along*.13-across*.19);
        return {float(dx*bend-dz*side),float(dz*bend+dx*side)};
    }

    float TerrainBrushMask::Sample(float u,float v) const
    {
        if (!width || !height || values.size()!=size_t(width)*height) return 1;
        if (u<0 || u>1 || v<0 || v>1) return 0;
        float x=u*(width-1), y=v*(height-1);
        unsigned a=unsigned(x), b=unsigned(y), c=(std::min)(a+1,width-1), d=(std::min)(b+1,height-1);
        auto at=[&](unsigned i,unsigned j){ return values[size_t(j)*width+i]; };
        return std::lerp(std::lerp(at(a,b),at(c,b),x-a),std::lerp(at(a,d),at(c,d),x-a),y-b);
    }
    TerrainSample TerrainData::Get(int x,int z) const
    {
        x=std::clamp(x,0,Width()); z=std::clamp(z,0,Depth());
        auto it=samples.find(z*TerrainStride+x);
        return it==samples.end()?TerrainSample{}:it->second;
    }
    bool TerrainData::InBounds(float x,float z) const
    { return x>=0 && z>=0 && x<=Width()*cellSize && z<=Depth()*cellSize; }
    float TerrainData::Height(float x,float z) const
    {
        x=std::clamp(x/cellSize,0.f,float(Width())); z=std::clamp(z/cellSize,0.f,float(Depth()));
        int a=int(x), b=int(z);
        float u=x-a,v=z-b;
        float h=Get(a,b).height, h1=Get(a+1,b).height, h2=Get(a,b+1).height,h3=Get(a+1,b+1).height;
        // Match the diagonal used by the full-resolution mesh.
        return u+v<=1 ? h+u*(h1-h)+v*(h2-h) : h3+(1-u)*(h2-h3)+(1-v)*(h1-h3);
    }
    std::array<float,2> TerrainData::TileSize(int layer) const
    {
        auto size=layerTileSizes.at(layer);
        float legacy=TerrainCells*cellSize/textureTiling;
        return size[0]>0 && size[1]>0?size:std::array<float,2>{legacy,legacy};
    }
    std::array<float,4> TerrainData::GroundWeights(float x,float z) const
    {
        x=std::clamp(x/cellSize,0.f,float(Width())); z=std::clamp(z/cellSize,0.f,float(Depth()));
        int a=int(x),b=int(z); float u=x-a,v=z-b;
        auto w00=Get(a,b).weights,w10=Get(a+1,b).weights,w01=Get(a,b+1).weights,w11=Get(a+1,b+1).weights;
        std::array<float,4> out{};
        for(int i=0;i<4;++i) out[i]=std::lerp(std::lerp(w00[i],w10[i],u),std::lerp(w01[i],w11[i],u),v);
        return out;
    }
    namespace
    {
        bool ValidAssetPath(const std::string& p)
        {
            return p.empty() || (p.rfind("Assets/",0)==0 && p.find("..")==std::string::npos &&
                p.find('\\')==std::string::npos && p.find(':')==std::string::npos);
        }
        bool ValidSpecies(const TerrainPlantSpecies& s)
        {
            auto range=[](float v,float lo,float hi){return std::isfinite(v)&&v>=lo&&v<=hi;};
            return s.kind>=0&&s.kind<3&&!s.asset.empty()&&ValidAssetPath(s.asset)&&ValidAssetPath(s.diffuse)&&
                std::all_of(s.color.begin(),s.color.end(),[&](float c){return range(c,0,1);})&&
                range(s.groundBlend,0,1)&&range(s.alphaCutoff,0,1)&&range(s.windInfluence,0,2)&&
                range(s.minScale,.01f,100)&&range(s.maxScale,s.minScale,100)&&
                range(s.spacing,.1f,64)&&range(s.width,.01f,100)&&range(s.height,.01f,100)&&range(s.yOffset,-100,100);
        }
    }
    int TerrainData::AddSpecies(const TerrainPlantSpecies& type)
    {
        if(species.size()>=1024 || !ValidSpecies(type)) return -1;
        species.push_back(type); Touch(); return int(species.size()-1);
    }
    bool TerrainData::EditSpecies(int index,const TerrainPlantSpecies& type)
    {
        if(index<0 || size_t(index)>=species.size() || type.kind!=species[index].kind || !ValidSpecies(type)) return false;
        const auto old=species[index];
        if(old.minScale!=type.minScale || old.maxScale!=type.maxScale)
            for(auto& p:plants) if(p.species==index)
            {
                float fraction=old.maxScale>old.minScale?std::clamp((p.scale-old.minScale)/(old.maxScale-old.minScale),0.f,1.f):.5f;
                p.scale=std::lerp(type.minScale,type.maxScale,fraction);
            }
        species[index]=type; Touch(); return true;
    }
    bool TerrainData::RemoveSpecies(int index)
    {
        if(index<0 || size_t(index)>=species.size()) return false;
        plants.erase(std::remove_if(plants.begin(),plants.end(),[&](const auto& p){return p.species==index;}),plants.end());
        for(auto& p:plants) if(p.species>index) --p.species;
        species.erase(species.begin()+index);
        Touch(); return true;
    }
    void TerrainData::MigrateLegacySpecies()
    {
        for(int kind=0;kind<3;++kind)
        {
            if(plantAssets[kind].empty()) continue;
            auto diffuse=kind==1?std::string{}:plantTextures[kind];
            auto found=std::find_if(species.begin(),species.end(),[&](const auto& s){return s.kind==kind&&s.asset==plantAssets[kind]&&s.diffuse==diffuse;});
            if(found==species.end() && species.size()<1024) species.push_back({kind,plantAssets[kind],diffuse});
        }
        plantAssets={}; plantTextures={};
    }
    bool TerrainData::ShouldLoad(int cx,int cz,float x,float z,bool loaded) const
    {
        if (!autoStreaming) return true;
        float size=TerrainCells*cellSize;
        float dx=(std::max)({cx*size-x,0.f,x-(cx+1)*size});
        float dz=(std::max)({cz*size-z,0.f,z-(cz+1)*size});
        return (std::max)(dx,dz)<=size*(loadRadius+(loaded?0.5f:0.f));
    }
    int TerrainData::LodStep(int cx,int cz,float x,float z) const
    {
        if (!lodEnabled) return 1;
        float size=TerrainCells*cellSize;
        float d=std::hypot((cx+0.5f)*size-x,(cz+0.5f)*size-z);
        return d<lodDistance?1:d<lodDistance*2?2:d<lodDistance*4?4:8;
    }
    float TerrainData::Influence(float x,float z,float cx,float cz,const TerrainBrush& b) const
    {
        if (!(b.radius>0)) return 0;
        float u=(x-cx)/b.radius,v=(z-cz)/b.radius;
        float f=std::clamp(1-std::hypot(u,v),0.f,1.f);
        return f*f*(3-2*f)*(b.mask?b.mask->Sample(u*.5f+.5f,v*.5f+.5f):1.f);
    }
    uint64_t TerrainData::ChunkVersion(int cx,int cz) const
    {
        auto it=chunkVersions.find(cz*TerrainMaxChunks+cx);
        return it==chunkVersions.end()?0:it->second;
    }
    bool TerrainData::Paint(float x,float z,const TerrainBrush& b,float seconds,uint32_t seed)
    {
        if (!InBounds(x,z) || !std::isfinite(b.radius) || b.radius<=0 || b.radius>4096 || !std::isfinite(b.strength) || b.strength<=0 || b.strength>1000 || !std::isfinite(seconds) || seconds<=0 || seconds>1 || !std::isfinite(b.flattenHeight) || !std::isfinite(b.spacing)) return false;
        bool changed=false;
        if (b.tool==TerrainTool::Erase)
        {
            auto n=plants.size();
            plants.erase(std::remove_if(plants.begin(),plants.end(),[&](const auto& p){return Influence(p.x,p.z,x,z,b)>0.05f;}),plants.end());
            changed=n!=plants.size();
        }
        else if (b.tool>=TerrainTool::FoliageMesh && b.tool<=TerrainTool::Tree)
        {
            if(!std::isfinite(b.minPlantScale)||!std::isfinite(b.maxPlantScale)||
                b.minPlantScale<=0||b.maxPlantScale>100||b.minPlantScale>b.maxPlantScale) return false;
            int kind=int(b.tool)-int(TerrainTool::FoliageMesh);
            int speciesIndex=b.species;
            TerrainPlantSpecies type;
            if(speciesIndex>=0)
            {
                if(size_t(speciesIndex)>=species.size() || species[speciesIndex].kind!=kind) return false;
                type=species[speciesIndex];
                if(!ValidSpecies(type)) return false;
            }
            else
            {
                if(plantAssets[kind].empty()) return false;
                type={kind,plantAssets[kind],kind==1?std::string{}:plantTextures[kind]};
                auto found=std::find_if(species.begin(),species.end(),[&](const auto& s){return s.kind==kind&&s.asset==type.asset&&s.diffuse==type.diffuse;});
                speciesIndex=found==species.end()?-1:int(found-species.begin());
            }
            float minScale=b.species>=0?type.minScale:b.minPlantScale;
            float maxScale=b.species>=0?type.maxScale:b.maxPlantScale;
            std::mt19937 rng(seed); std::uniform_real_distribution<float> unit(0,1);
            int attempts=std::clamp(int(b.strength*seconds*20+1),1,64);
            float spacing=(std::max)(0.1f,b.species>=0?type.spacing:b.spacing);
            std::vector<TerrainPlant> nearby;
            for(const auto& p:plants)
                if((b.species>=0?p.species==speciesIndex:p.kind==kind) && std::abs(p.x-x)<=b.radius+spacing && std::abs(p.z-z)<=b.radius+spacing)
                    nearby.push_back(p);
            for (int i=0;i<attempts && plants.size()<100000;++i)
            {
                float px=x+(unit(rng)*2-1)*b.radius, pz=z+(unit(rng)*2-1)*b.radius;
                if (!InBounds(px,pz) || unit(rng)>Influence(px,pz,x,z,b)) continue;
                if (std::any_of(nearby.begin(),nearby.end(),[&](auto& p){return p.kind==kind && std::hypot(px-p.x,pz-p.z)<spacing;})) continue;
                if(speciesIndex<0)
                {
                    if(species.size()>=1024) break;
                    speciesIndex=int(species.size()); species.push_back(type);
                }
                plants.push_back({px,pz,unit(rng)*6.2831853f,std::lerp(minScale,maxScale,unit(rng)),kind,speciesIndex}); nearby.push_back(plants.back()); changed=true;
            }
        }
        else
        {
            int left=(std::max)(0,int(std::floor((x-b.radius)/cellSize))), right=(std::min)(Width(),int(std::ceil((x+b.radius)/cellSize)));
            int top=(std::max)(0,int(std::floor((z-b.radius)/cellSize))), bottom=(std::min)(Depth(),int(std::ceil((z+b.radius)/cellSize)));
            std::vector<std::pair<int,TerrainSample>> updates;
            for (int j=top;j<=bottom;++j) for (int i=left;i<=right;++i)
            {
                float f=Influence(i*cellSize,j*cellSize,x,z,b);
                if (f<=0) continue;
                auto s=Get(i,j); float a=std::clamp(f*b.strength*seconds,0.f,1.f);
                switch(b.tool)
                {
                case TerrainTool::Raise: s.height+=f*b.strength*seconds; break;
                case TerrainTool::Lower: s.height-=f*b.strength*seconds; break;
                case TerrainTool::Flatten: s.height=std::lerp(s.height,b.flattenHeight,a); break;
                case TerrainTool::Smooth: s.height=std::lerp(s.height,(Get(i-1,j).height+Get(i+1,j).height+Get(i,j-1).height+Get(i,j+1).height)*.25f,a); break;
                case TerrainTool::Texture:
                    for (int k=0;k<4;++k) s.weights[k]=std::lerp(s.weights[k],k==std::clamp(b.layer,0,3)?1.f:0.f,a);
                    break;
                default: break;
                }
                s.height=std::clamp(s.height,-256.f,256.f);
                auto before=Get(i,j);
                if (before.height!=s.height || before.weights!=s.weights) updates.emplace_back(j*TerrainStride+i,s);
            }
            for (auto& [key,value]:updates)
                if (value.height==0 && value.weights==TerrainSample{}.weights) samples.erase(key); else samples[key]=value;
            changed=!updates.empty();
        }
        if (changed && b.tool>=TerrainTool::FoliageMesh) ++placementRevision;
        if (changed && b.tool<TerrainTool::FoliageMesh)
        {
            // Cached ground-aligned plants sample +/- one cell, including
            // that sample's bilinear neighbors across chunk boundaries.
            float size=TerrainCells*cellSize, halo=2*cellSize;
            for(int cz=0;cz<chunksZ;++cz) for(int cx=0;cx<chunksX;++cx)
                if(x+b.radius+halo>=cx*size && x-b.radius-halo<=(cx+1)*size &&
                   z+b.radius+halo>=cz*size && z-b.radius-halo<=(cz+1)*size)
                    ++chunkVersions[cz*TerrainMaxChunks+cx];
        }
        return changed;
    }
    void TerrainData::Validate() const
    {
        auto check=[](bool ok){if(!ok) throw std::runtime_error("Invalid terrain data");};
        check(chunksX>=1 && chunksZ>=1 && chunksX<=TerrainMaxChunks && chunksZ<=TerrainMaxChunks);
        check(std::isfinite(cellSize)&&cellSize>=.25f&&cellSize<=16 && loadRadius>=0&&loadRadius<=16);
        check(std::isfinite(lodDistance)&&lodDistance>=1&&std::isfinite(textureTiling)&&textureTiling>0);
        check(std::isfinite(foliageDistance)&&foliageDistance>=0&&foliageDistance<=100000 &&
            std::isfinite(treeDistance)&&treeDistance>=0&&treeDistance<=100000);
        check(wind.IsValid());
        auto path=[&](const std::string& p){check(p.empty() || (p.rfind("Assets/",0)==0 && p.find("..")==std::string::npos && p.find('\\')==std::string::npos && p.find(':')==std::string::npos));};
        for(auto& p:layers) path(p);
        for(auto size:layerTileSizes)
            check((size[0]==0&&size[1]==0)||(std::isfinite(size[0])&&std::isfinite(size[1])&&size[0]>=.01f&&size[1]>=.01f&&size[0]<=8192&&size[1]<=8192));
        for(auto& p:plantAssets) path(p);
        for(auto& p:plantTextures) path(p);
        path(brushAsset);
        check(samples.size()<=size_t(TerrainStride)*TerrainStride && plants.size()<=100000);
        for(auto& [key,s]:samples)
        {
            check(key>=0 && key%TerrainStride<=TerrainCells*TerrainMaxChunks && key/TerrainStride<=TerrainCells*TerrainMaxChunks);
            check(std::isfinite(s.height)&&std::abs(s.height)<=256);
            float sum=0; for(float w:s.weights){check(std::isfinite(w)&&w>=0&&w<=1);sum+=w;} check(std::abs(sum-1)<.001f);
        }
        check(species.size()<=1024);
        for(auto& s:species) check(ValidSpecies(s));
        for(auto& p:plants)
            check(p.kind>=0&&p.kind<3&&p.species>=0&&size_t(p.species)<species.size()&&species[p.species].kind==p.kind&&
                std::isfinite(p.x)&&std::isfinite(p.z)&&p.x>=0&&p.z>=0&&std::isfinite(p.yaw)&&std::isfinite(p.scale)&&p.scale>0&&p.scale<=100);
    }
}
