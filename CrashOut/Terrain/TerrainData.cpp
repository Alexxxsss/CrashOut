#include "TerrainData.h"
#include <random>
#include <stdexcept>

namespace CrashOut
{
    TerrainTopology BuildTerrainTopology(int step,int cells)
    {
        if(!ValidTerrainResolution(cells)||(step!=1 && step!=2 && step!=4 && step!=8)) throw std::invalid_argument("Invalid terrain LOD step");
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
        for(int z=0;z<cells;z+=step) for(int x=0;x<cells;x+=step)
        {
            int b=x+step,d=z+step;
            if(step==1 || (x>0 && z>0 && b<cells && d<cells))
            {
                auto a=add(x,z), c=add(x,d), e=add(b,z), f=add(b,d);
                indices.insert(indices.end(),{a,c,e,e,c,f});
            }
            else
            {
                std::vector<uint32_t> ring;
                for(int j=z;j<d;j+=x==0?1:step) ring.push_back(add(x,j));
                for(int i=x;i<b;i+=d==cells?1:step) ring.push_back(add(i,d));
                for(int j=d;j>z;j-=b==cells?1:step) ring.push_back(add(b,j));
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
        auto it=samples.find(z*HeightStride()+x);
        return it==samples.end()?TerrainSample{}:it->second;
    }
    TerrainSample TerrainData::GetTexture(int x,int z) const
    {
        x=std::clamp(x,0,TextureWidth()); z=std::clamp(z,0,TextureDepth());
        const auto& paint=PaintSamples();
        auto it=paint.find(z*TextureStride()+x);
        return it==paint.end()?TerrainSample{}:it->second;
    }
    bool TerrainData::InBounds(float x,float z) const
    { return x>=0 && z>=0 && x<=LocalWidth() && z<=LocalDepth(); }
    float TerrainData::Height(float x,float z) const
    {
        x=std::clamp(x/HeightCellSize(),0.f,float(Width())); z=std::clamp(z/HeightCellSize(),0.f,float(Depth()));
        int a=int(x), b=int(z);
        float u=x-a,v=z-b;
        float h=Get(a,b).height, h1=Get(a+1,b).height, h2=Get(a,b+1).height,h3=Get(a+1,b+1).height;
        // Match the diagonal used by the full-resolution mesh.
        return u+v<=1 ? h+u*(h1-h)+v*(h2-h) : h3+(1-u)*(h2-h3)+(1-v)*(h1-h3);
    }
    std::array<float,3> TerrainData::GroundNormalAt(int x,int z) const
    {
        x=std::clamp(x,0,Width()); z=std::clamp(z,0,Depth());
        const float nx=Get(x-1,z).height-Get(x+1,z).height;
        const float ny=2*HeightCellSize();
        const float nz=Get(x,z-1).height-Get(x,z+1).height;
        const float length=std::hypot(nx,ny,nz);
        return {nx/length,ny/length,nz/length};
    }
    std::array<float,3> TerrainData::GroundNormal(float x,float z) const
    {
        x=std::clamp(x/HeightCellSize(),0.f,float(Width()));
        z=std::clamp(z/HeightCellSize(),0.f,float(Depth()));
        const int a=int(x),b=int(z);
        const float u=x-a,v=z-b;
        const auto n00=GroundNormalAt(a,b),n10=GroundNormalAt(a+1,b);
        const auto n01=GroundNormalAt(a,b+1),n11=GroundNormalAt(a+1,b+1);
        std::array<float,3> normal{};
        // Match the full-resolution mesh's diagonal and interpolated vertex normal.
        for(int i=0;i<3;++i)
            normal[i]=u+v<=1 ? n00[i]*(1-u-v)+n10[i]*u+n01[i]*v :
                n11[i]*(u+v-1)+n01[i]*(1-u)+n10[i]*(1-v);
        const float length=std::hypot(normal[0],normal[1],normal[2]);
        for(auto& component:normal) component/=length;
        return normal;
    }
    std::array<float,2> TerrainData::TileSize(int layer) const
    {
        auto size=layerTileSizes.at(layer);
        float legacy=TerrainCells*cellSize/textureTiling;
        return size[0]>0 && size[1]>0?size:std::array<float,2>{legacy,legacy};
    }
    std::array<float,4> TerrainData::GroundWeights(float x,float z) const
    {
        x=std::clamp(x/TextureCellSize(),0.f,float(TextureWidth())); z=std::clamp(z/TextureCellSize(),0.f,float(TextureDepth()));
        int a=int(x),b=int(z); float u=x-a,v=z-b;
        auto w00=GetTexture(a,b).weights,w10=GetTexture(a+1,b).weights,w01=GetTexture(a,b+1).weights,w11=GetTexture(a+1,b+1).weights;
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
        bool ValidTile(std::array<float,2> size)
        {
            return (size[0]==0&&size[1]==0)||(std::isfinite(size[0])&&std::isfinite(size[1])&&
                size[0]>=.01f&&size[1]>=.01f&&size[0]<=8192&&size[1]<=8192);
        }
        bool ValidTexture(const TerrainTexture& texture)
        {
            return ValidAssetPath(texture.asset)&&ValidTile(texture.tileSize)&&
                texture.fallbackColor>=0&&texture.fallbackColor<4;
        }
        bool ValidBaseSettings(const TerrainBaseSettings& settings)
        {
            if(int(settings.mode)<0 || int(settings.mode)>2 || !ValidTexture(settings.single) ||
                settings.rules.size()>TerrainMaxBaseRules) return false;
            for(const auto& rule:settings.rules)
            {
                if(!ValidTexture(rule.texture)||rule.texture.asset.empty()||
                    !std::isfinite(rule.minHeight)||!std::isfinite(rule.maxHeight)||
                    rule.minHeight < -256 || rule.maxHeight > 256 || rule.minHeight > rule.maxHeight ||
                    !std::isfinite(rule.minSteepness)||!std::isfinite(rule.maxSteepness)||
                    rule.minSteepness<0||rule.maxSteepness>90||rule.minSteepness>rule.maxSteepness) return false;
            }
            return true;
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
    namespace
    {
        TerrainSample Channel(const TerrainSample& source,bool height)
        {
            TerrainSample out;
            if(height) out.height=source.height;
            else {out.weights=source.weights; out.paintWeights=source.paintWeights;}
            return out;
        }
        // Resample the complete stored lattice, not just currently visible
        // chunks. Row spans bound work to regions affected by sparse edits.
        std::map<int,TerrainSample> ResampleGrid(const std::map<int,TerrainSample>& source,
            int oldCells,int newCells,bool height)
        {
            std::map<int,TerrainSample> result;
            const int oldStride=oldCells*TerrainMaxChunks+1,newStride=newCells*TerrainMaxChunks+1;
            if(oldCells==newCells)
            {
                for(const auto& [key,s]:source)
                {
                    auto value=Channel(s,height);
                    if(value!=TerrainSample{}) result.emplace(key,value);
                }
                return result;
            }
            std::vector<std::array<int,2>> spans(newStride,{newStride,-1});
            for(const auto& [key,s]:source)
            {
                if(Channel(s,height)==TerrainSample{}) continue;
                int x=key%oldStride,z=key/oldStride;
                // Include one old cell of interpolation support on both sides.
                auto lo=[&](int a){return (std::max)(0,a-1)*newCells/oldCells;};
                auto hi=[&](int a){return (std::min)(newStride-1,((a+1)*newCells+oldCells-1)/oldCells);};
                for(int j=lo(z);j<=hi(z);++j)
                {
                    spans[j][0]=(std::min)(spans[j][0],lo(x));
                    spans[j][1]=(std::max)(spans[j][1],hi(x));
                }
            }
            auto at=[&](int x,int z)
            {
                x=std::clamp(x,0,oldStride-1); z=std::clamp(z,0,oldStride-1);
                auto it=source.find(z*oldStride+x);
                return it==source.end()?TerrainSample{}:it->second;
            };
            for(int z=0;z<newStride;++z) for(int x=spans[z][0];x<=spans[z][1];++x)
            {
                int a=x*oldCells/newCells,b=z*oldCells/newCells;
                float u=float((x*oldCells)%newCells)/newCells,v=float((z*oldCells)%newCells)/newCells;
                const auto p=at(a,b),q=at(a+1,b),r=at(a,b+1),s=at(a+1,b+1);
                TerrainSample value;
                if(height)
                {
                    // Same triangle interpolation used by Height() and the terrain mesh.
                    value.height=u+v<=1?p.height+u*(q.height-p.height)+v*(r.height-p.height):
                        s.height+(1-u)*(r.height-s.height)+(1-v)*(q.height-s.height);
                    value.height=std::clamp(value.height,-256.f,256.f);
                }
                else
                {
                    auto blend=[&](float a,float b,float c,float d){return std::lerp(std::lerp(a,b,u),std::lerp(c,d,u),v);};
                    for(size_t i=0;i<value.weights.size();++i)
                        value.weights[i]=blend(p.weights[i],q.weights[i],r.weights[i],s.weights[i]);
                    for(size_t i=0;i<value.paintWeights.size();++i)
                        value.paintWeights[i]=blend(p.paintWeights[i],q.paintWeights[i],r.paintWeights[i],s.paintWeights[i]);
                }
                if(value!=TerrainSample{}) result.emplace(z*newStride+x,value);
            }
            return result;
        }
    }
    bool TerrainData::SetResolutions(int heightCells,int textureCells)
    {
        if(!ValidTerrainResolution(heightCells)||!ValidTerrainResolution(textureCells)) return false;
        if(heightResolution==heightCells&&textureResolution==textureCells) return true;
        Validate();
        auto nextHeight=ResampleGrid(samples,heightResolution,heightCells,true);
        auto nextPaint=ResampleGrid(PaintSamples(),textureResolution,textureCells,false);
        if(heightCells==textureCells)
        {
            for(const auto& [key,s]:nextPaint)
            {
                auto& combined=nextHeight[key];
                combined.weights=s.weights; combined.paintWeights=s.paintWeights;
            }
            nextPaint.clear();
        }
        samples.swap(nextHeight); textureSamples.swap(nextPaint);
        const bool heightChanged=heightResolution!=heightCells;
        heightResolution=heightCells; textureResolution=textureCells;
        if(heightChanged) Touch(); else TouchSurface();
        return true;
    }
    void TerrainData::EnableTextureLists()
    {
        if(textureListsEnabled) return;
        baseTexture.single={layers[0],{},layerTileSizes[0],0};
        std::array<bool,4> used{};
        for(int i=1;i<4;++i) used[i]=!layers[i].empty();
        for(const auto& [key,s]:PaintSamples())
            for(int i=1;i<4;++i) if(s.weights[i]>0) used[i]=true;
        std::array<int,4> remap{};
        for(int i=1;i<4;++i)
            if(used[i])
            {
                remap[i]=int(paintTextures.size());
                paintTextures.push_back({layers[i],layers[i].empty()?"Legacy layer "+std::to_string(i+1):"",layerTileSizes[i],i});
            }
        for(auto& [key,s]:PaintSamples())
        {
            for(int i=1;i<4;++i) if(used[i]) s.paintWeights[remap[i]]=s.weights[i];
            s.weights=TerrainSample{}.weights;
        }
        layers={}; layerTileSizes={};
        textureListsEnabled=true;
        TouchSurface();
    }
    bool TerrainData::SetBaseTexture(const TerrainBaseSettings& settings)
    {
        if(!ValidBaseSettings(settings)) return false;
        EnableTextureLists();
        baseTexture=settings; TouchSurface(); return true;
    }
    int TerrainData::AddPaintTexture(const TerrainTexture& texture)
    {
        if(!ValidTexture(texture)||texture.asset.empty()) return -1;
        EnableTextureLists();
        if(paintTextures.size()>=TerrainMaxPaintTextures) return -1;
        paintTextures.push_back(texture); TouchSurface(); return int(paintTextures.size()-1);
    }
    bool TerrainData::EditPaintTexture(int index,const TerrainTexture& texture)
    {
        if(!textureListsEnabled||index<0||size_t(index)>=paintTextures.size()||
            !ValidTexture(texture)||texture.asset.empty()) return false;
        paintTextures[index]=texture; TouchSurface(); return true;
    }
    bool TerrainData::RemovePaintTexture(int index)
    {
        if(!textureListsEnabled||index<0||size_t(index)>=paintTextures.size()) return false;
        auto& paint=PaintSamples();
        for(auto it=paint.begin();it!=paint.end();)
        {
            auto& w=it->second.paintWeights;
            for(int i=index;i<TerrainMaxPaintTextures-1;++i) w[i]=w[i+1];
            w.back()=0; // removed coverage becomes automatic base, not another paint texture
            if(it->second==TerrainSample{}) it=paint.erase(it); else ++it;
        }
        paintTextures.erase(paintTextures.begin()+index);
        TouchSurface(); return true;
    }
    TerrainTexture TerrainData::GroundTexture(int slot) const
    {
        TerrainTexture out;
        if(!textureListsEnabled)
        {
            if(slot>=0 && slot<4) out={layers[slot],{},layerTileSizes[slot],slot};
        }
        else if(slot==0 && baseTexture.mode==TerrainBaseMode::Single) out=baseTexture.single;
        else if(slot>0 && slot<TerrainPaintSlot && baseTexture.mode!=TerrainBaseMode::Single &&
            size_t(slot-1)<baseTexture.rules.size()) out=baseTexture.rules[slot-1].texture;
        else if(slot>=TerrainPaintSlot && size_t(slot-TerrainPaintSlot)<paintTextures.size())
            out=paintTextures[slot-TerrainPaintSlot];
        if(out.tileSize[0]==0 || out.tileSize[1]==0)
        {
            float legacy=TerrainCells*cellSize/textureTiling;
            out.tileSize={legacy,legacy};
        }
        return out;
    }
    int TerrainData::AutomaticBaseSlotAt(int x,int z,float sampleHeight) const
    {
        if(!HasAutomaticBaseRules()) return 0;
        const float px=x*TextureCellSize(),pz=z*TextureCellSize();
        const float height=SeparateTextureMap()?Height(px,pz):sampleHeight;
        float steepness=0;
        if(baseTexture.mode==TerrainBaseMode::HeightAndSteepness)
        {
            const auto normal=SeparateTextureMap()?GroundNormal(px,pz):GroundNormalAt(x,z);
            steepness=std::atan2(std::hypot(normal[0],normal[2]),normal[1])*57.29577951308232f;
        }
        // First matching rule wins; no match uses the untextured base color.
        for(size_t i=0;i<baseTexture.rules.size();++i)
        {
            const auto& rule=baseTexture.rules[i];
            if(height>=rule.minHeight && height<=rule.maxHeight &&
                (baseTexture.mode!=TerrainBaseMode::HeightAndSteepness ||
                (steepness>=rule.minSteepness && steepness<=rule.maxSteepness)))
                return int(i)+1;
        }
        return 0;
    }
    TerrainGroundWeights TerrainData::SurfaceWeightsForSample(const TerrainSample& sample,int x,int z,int baseSlot) const
    {
        TerrainGroundWeights weights{};
        if(!textureListsEnabled)
        {
            const float* legacy=sample.weights.data();
            float* dst=weights.data();
            dst[0]=legacy[0]; dst[1]=legacy[1]; dst[2]=legacy[2]; dst[3]=legacy[3];
            return weights;
        }
        float painted=0;
        const size_t count=paintTextures.size();
        const float* paint=sample.paintWeights.data();
        float* dst=weights.data();
        for(size_t i=0;i<count;++i)
        {
            dst[TerrainPaintSlot+i]=paint[i];
            painted+=paint[i];
        }
        // Normalize tiny floating-point overshoots, preserving the paint/base split.
        if(painted>1)
            for(size_t i=0;i<count;++i) dst[TerrainPaintSlot+i]/=painted;
        if(painted<1)
        {
            const int base=baseSlot>=0?baseSlot:AutomaticBaseSlotAt(x,z,sample.height);
            dst[base]=std::clamp(1-painted,0.f,1.f);
        }
        return weights;
    }
    TerrainGroundWeights TerrainData::SurfaceWeightsAt(int x,int z) const
    {
        x=std::clamp(x,0,TextureWidth()); z=std::clamp(z,0,TextureDepth());
        return SurfaceWeightsForSample(GetTexture(x,z),x,z,-1);
    }
    TerrainGroundWeights TerrainData::SurfaceWeights(float x,float z) const
    {
        x=std::clamp(x/TextureCellSize(),0.f,float(TextureWidth())); z=std::clamp(z/TextureCellSize(),0.f,float(TextureDepth()));
        int a=int(x),b=int(z); float u=x-a,v=z-b;
        auto w00=SurfaceWeightsAt(a,b),w10=SurfaceWeightsAt(a+1,b),w01=SurfaceWeightsAt(a,b+1),w11=SurfaceWeightsAt(a+1,b+1);
        TerrainGroundWeights out{};
        for(size_t i=0;i<out.size();++i) out[i]=std::lerp(std::lerp(w00[i],w10[i],u),std::lerp(w01[i],w11[i],u),v);
        return out;
    }
    int TerrainData::AddSpecies(const TerrainPlantSpecies& type)
    {
        if(species.size()>=1024 || !ValidSpecies(type)) return -1;
        species.push_back(type); TouchFoliage(); return int(species.size()-1);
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
        species[index]=type; TouchFoliage(); return true;
    }
    bool TerrainData::RemoveSpecies(int index)
    {
        if(index<0 || size_t(index)>=species.size()) return false;
        plants.erase(std::remove_if(plants.begin(),plants.end(),[&](const auto& p){return p.species==index;}),plants.end());
        for(auto& p:plants) if(p.species>index) --p.species;
        species.erase(species.begin()+index);
        TouchFoliage(); return true;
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
    namespace
    {
        uint64_t DirtyVersion(const std::map<int,uint64_t>& versions,int cx,int cz)
        {
            auto it=versions.find(cz*TerrainMaxChunks+cx);
            return it==versions.end()?0:it->second;
        }
    }
    uint64_t TerrainData::ChunkVersion(int cx,int cz) const
    { return DirtyVersion(chunkVersions,cx,cz); }
    uint64_t TerrainData::SurfaceChunkVersion(int cx,int cz) const
    { return DirtyVersion(surfaceChunkVersions,cx,cz); }
    uint64_t TerrainData::FoliageChunkVersion(int cx,int cz) const
    { return DirtyVersion(foliageChunkVersions,cx,cz); }

    TerrainFoliageRegion TerrainData::FoliageDirtyRegion(int cx,int cz) const
    {
        auto it=foliageDirtyRegions.find(cz*TerrainMaxChunks+cx);
        return it==foliageDirtyRegions.end()?TerrainFoliageRegion{}:it->second;
    }
    void TerrainData::ClearFoliageDirtyRegion(int cx,int cz)
    {
        foliageDirtyRegions.erase(cz*TerrainMaxChunks+cx);
    }

    TerrainSurfaceRegion TerrainData::SurfaceDirtyRegion(int cx,int cz) const
    {
        auto it=surfaceDirtyRegions.find(cz*TerrainMaxChunks+cx);
        return it==surfaceDirtyRegions.end()?TerrainSurfaceRegion{}:it->second;
    }
    void TerrainData::ClearSurfaceDirtyRegion(int cx,int cz)
    {
        surfaceDirtyRegions.erase(cz*TerrainMaxChunks+cx);
    }
    void TerrainData::MarkSurfaceSamples(int left,int top,int right,int bottom)
    {
        left=(std::max)(0,left); top=(std::max)(0,top);
        right=(std::min)(TextureWidth(),right); bottom=(std::min)(TextureDepth(),bottom);
        if(left>right || top>bottom) return;
        const int n=textureResolution;
        // A sample exactly on the first edge also belongs to the previous chunk.
        const int firstX=(std::max)(0,(left-1)/n), firstZ=(std::max)(0,(top-1)/n);
        const int lastX=(std::min)(chunksX-1,right/n), lastZ=(std::min)(chunksZ-1,bottom/n);
        for(int cz=firstZ;cz<=lastZ;++cz) for(int cx=firstX;cx<=lastX;++cx)
        {
            TerrainSurfaceRegion region{
                (std::max)(0,left-cx*n),(std::max)(0,top-cz*n),
                (std::min)(n+1,right-cx*n+1),(std::min)(n+1,bottom-cz*n+1)};
            if(region.Empty()) continue;
            const int key=cz*TerrainMaxChunks+cx;
            surfaceDirtyRegions[key].Include(region);
            ++surfaceChunkVersions[key];
        }
    }
    void TerrainData::BuildSurfaceBaseSlots(int cx,int cz,const TerrainSurfaceRegion& region,
        std::vector<uint8_t>& slots) const
    {
        if(!HasAutomaticBaseRules()) {slots.clear(); return;}
        const int n=textureResolution+1;
        const size_t area=size_t(n)*n;
        auto rect=region;
        // A newly allocated cache must have valid base slots over the whole chunk.
        if(slots.size()!=area) {slots.resize(area); rect={0,0,n,n};}
        auto* dst=slots.data();
        const int offsetX=cx*textureResolution,offsetZ=cz*textureResolution;
        const bool separate=SeparateTextureMap();
        for(int z=rect.top;z<rect.bottom;++z) for(int x=rect.left;x<rect.right;++x)
        {
            const int gx=offsetX+x,gz=offsetZ+z;
            const float height=separate?0.f:Get(gx,gz).height;
            dst[size_t(z)*n+x]=uint8_t(AutomaticBaseSlotAt(gx,gz,height));
        }
    }

    void TerrainData::BuildSurfaceRegion(int cx,int cz,const TerrainSurfaceRegion& region,
        std::vector<std::array<float,4>>& weights,const std::vector<uint8_t>* baseSlots) const
    {
        if(region.Empty()) {weights.clear(); return;}
        // Tightly packed rows, with one complete rectangle per RGBA array slice.
        const size_t width=region.Width(), area=width*region.Height();
        weights.resize(area*TerrainGroundWeightGroups);
        auto* dst=weights.data();
        const int n=textureResolution+1;
        const auto* slots=HasAutomaticBaseRules() && baseSlots && baseSlots->size()==size_t(n)*n?
            baseSlots->data():nullptr;
        const int offsetX=cx*textureResolution,offsetZ=cz*textureResolution,stride=TextureStride();
        const auto& grid=PaintSamples();
        const auto end=grid.end();
        const TerrainSample empty{};
        // Ordered sparse rows: one tree search per row, rather than one per texel.
        // Never iterate over missing samples or recalculate height/slope for a
        // texture-only change when the renderer has a valid base slot cache.
        for(int z=region.top;z<region.bottom;++z)
        {
            const int gz=offsetZ+z,row=gz*stride;
            int key=row+offsetX+region.left;
            auto sample=grid.lower_bound(key);
            const size_t pixelRow=size_t(z-region.top)*width;
            for(int x=region.left;x<region.right;++x,++key)
            {
                const TerrainSample* current=&empty;
                if(sample!=end && sample->first==key) {current=&sample->second; ++sample;}
                const int base=slots?slots[size_t(z)*n+x]:-1;
                const auto w=SurfaceWeightsForSample(*current,offsetX+x,gz,base);
                const auto* src=w.data();
                const size_t pixel=pixelRow+(x-region.left);
                for(int group=0;group<TerrainGroundWeightGroups;++group)
                {
                    const float* v=src+group*4;
                    dst[size_t(group)*area+pixel]={v[0],v[1],v[2],v[3]};
                }
            }
        }
    }

    void TerrainData::MarkDirtyRegion(float x,float z,float radius,TerrainDirty flags)
    {
        const float size=ChunkSize();
        // Keep shared border samples, smooth normals and interpolated foliage
        // weights valid in neighboring chunks.
        const float halo=HasDirty(flags,TerrainDirty::Geometry)?
            2*HeightCellSize()+TextureCellSize():
            (HasDirty(flags,TerrainDirty::Surface)?2*TextureCellSize():0.f);
        const float reach=radius+halo;
        if(HasDirty(flags,TerrainDirty::Surface))
        {
            const float spacing=TextureCellSize();
            MarkSurfaceSamples(int(std::floor((x-reach)/spacing)),int(std::floor((z-reach)/spacing)),
                int(std::ceil((x+reach)/spacing)),int(std::ceil((z+reach)/spacing)));
        }
        const int left=(std::max)(0,int(std::ceil((x-reach)/size))-1);
        const int right=(std::min)(chunksX-1,int(std::floor((x+reach)/size)));
        const int top=(std::max)(0,int(std::ceil((z-reach)/size))-1);
        const int bottom=(std::min)(chunksZ-1,int(std::floor((z+reach)/size)));
        for(int cz=top;cz<=bottom;++cz) for(int cx=left;cx<=right;++cx)
        {
            const int key=cz*TerrainMaxChunks+cx;
            if(HasDirty(flags,TerrainDirty::Geometry)) ++chunkVersions[key];
            if(HasDirty(flags,TerrainDirty::Foliage))
            {
                ++foliageChunkVersions[key];
                foliageDirtyRegions[key].Include({x-reach,z-reach,x+reach,z+reach,true,
                    HasDirty(flags,TerrainDirty::Geometry),HasDirty(flags,TerrainDirty::Placement)});
            }
        }
    }
    bool TerrainData::Paint(float x,float z,const TerrainBrush& b,float seconds,uint32_t seed,std::unordered_set<int>* changedSamples)
    {
        if (!InBounds(x,z) || !std::isfinite(b.radius) || b.radius<=0 || b.radius>4096 || !std::isfinite(b.strength) || b.strength<=0 || b.strength>1000 || !std::isfinite(seconds) || seconds<=0 || seconds>1 || !std::isfinite(b.flattenHeight) || !std::isfinite(b.spacing)) return false;
        if(b.tool==TerrainTool::Texture && textureListsEnabled &&
            (b.layer < -1 || b.layer >= int(paintTextures.size()))) return false;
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
            const bool painting=b.tool==TerrainTool::Texture;
            const float spacing=painting?TextureCellSize():HeightCellSize();
            const int width=painting?TextureWidth():Width(),depth=painting?TextureDepth():Depth();
            const int stride=painting?TextureStride():HeightStride();
            auto& target=painting?PaintSamples():samples;
            auto get=[&](int i,int j){return painting?GetTexture(i,j):Get(i,j);};
            int left=(std::max)(0,int(std::floor((x-b.radius)/spacing))), right=(std::min)(width,int(std::ceil((x+b.radius)/spacing)));
            int top=(std::max)(0,int(std::floor((z-b.radius)/spacing))), bottom=(std::min)(depth,int(std::ceil((z+b.radius)/spacing)));
            std::vector<std::pair<int,TerrainSample>> updates;
            int changedLeft=width, changedTop=depth, changedRight=-1, changedBottom=-1;
            for (int j=top;j<=bottom;++j) for (int i=left;i<=right;++i)
            {
                float f=Influence(i*spacing,j*spacing,x,z,b);
                if (f<=0) continue;
                const auto before=get(i,j);
                auto s=before; float a=std::clamp(f*b.strength*seconds,0.f,1.f);
                switch(b.tool)
                {
                case TerrainTool::Raise: s.height+=f*b.strength*seconds; break;
                case TerrainTool::Lower: s.height-=f*b.strength*seconds; break;
                case TerrainTool::Flatten: s.height=std::lerp(s.height,b.flattenHeight,a); break;
                case TerrainTool::Smooth: s.height=std::lerp(s.height,(Get(i-1,j).height+Get(i+1,j).height+Get(i,j-1).height+Get(i,j+1).height)*.25f,a); break;
                case TerrainTool::Texture:
                    if(textureListsEnabled)
                    {
                        for(size_t k=0;k<paintTextures.size();++k)
                            s.paintWeights[k]=std::lerp(s.paintWeights[k],int(k)==b.layer?1.f:0.f,a);
                    }
                    else for (int k=0;k<4;++k) s.weights[k]=std::lerp(s.weights[k],k==std::clamp(b.layer,0,3)?1.f:0.f,a);
                    break;
                default: break;
                }
                s.height=std::clamp(s.height,-256.f,256.f);
                if(before!=s)
                {
                    updates.emplace_back(j*stride+i,s);
                    if(painting)
                    {
                        changedLeft=(std::min)(changedLeft,i); changedTop=(std::min)(changedTop,j);
                        changedRight=(std::max)(changedRight,i); changedBottom=(std::max)(changedBottom,j);
                    }
                }
            }
            for (auto& [key,value]:updates)
            {
                if(changedSamples) changedSamples->insert(key);
                if (value==TerrainSample{}) target.erase(key); else target[key]=value;
            }
            changed=!updates.empty();
            if(changed && painting) MarkSurfaceSamples(changedLeft,changedTop,changedRight,changedBottom);
        }
        if(changed)
        {
            if(b.tool>=TerrainTool::FoliageMesh)
            {
                ++placementRevision;
                MarkDirtyRegion(x,z,b.radius,TerrainDirty::Foliage|TerrainDirty::Placement);
            }
            else if(b.tool==TerrainTool::Texture)
                // Surface rectangles track only samples that actually changed.
                // Foliage uses interpolation, so keep its conservative halo.
                MarkDirtyRegion(x,z,b.radius+2*TextureCellSize(),TerrainDirty::Foliage);
            else
                MarkDirtyRegion(x,z,b.radius,TerrainDirty::Geometry|TerrainDirty::Surface|TerrainDirty::Foliage);
        }
        return changed;
    }
    void TerrainData::Validate() const
    {
        auto check=[](bool ok){if(!ok) throw std::runtime_error("Invalid terrain data");};
        check(ValidTerrainResolution(heightResolution)&&ValidTerrainResolution(textureResolution));
        check(chunksX>=1 && chunksZ>=1 && chunksX<=TerrainMaxChunks && chunksZ<=TerrainMaxChunks);
        check(std::isfinite(cellSize)&&cellSize>=.25f&&cellSize<=16 && loadRadius>=0&&loadRadius<=16);
        check(std::isfinite(lodDistance)&&lodDistance>=1&&std::isfinite(textureTiling)&&textureTiling>0);
        check(std::isfinite(foliageDistance)&&foliageDistance>=0&&foliageDistance<=100000 &&
            std::isfinite(treeDistance)&&treeDistance>=0&&treeDistance<=100000);
        check(wind.IsValid());
        auto path=[&](const std::string& p){check(p.empty() || (p.rfind("Assets/",0)==0 && p.find("..")==std::string::npos && p.find('\\')==std::string::npos && p.find(':')==std::string::npos));};
        for(auto& p:layers) path(p);
        for(auto size:layerTileSizes) check(ValidTile(size));
        check(ValidBaseSettings(baseTexture)&&paintTextures.size()<=TerrainMaxPaintTextures);
        for(const auto& texture:paintTextures) check(ValidTexture(texture));
        if(!textureListsEnabled) check(paintTextures.empty()&&baseTexture==TerrainBaseSettings{});
        for(auto& p:plantAssets) path(p);
        for(auto& p:plantTextures) path(p);
        path(brushAsset);
        check(plants.size()<=100000);
        if(!SeparateTextureMap()) check(textureSamples.empty());
        auto checkGrid=[&](const std::map<int,TerrainSample>& grid,int stride,bool heightOnly,bool paintOnly)
        {
            check(grid.size()<=size_t(stride)*stride);
            for(const auto& [key,s]:grid)
            {
                check(key>=0 && key<stride*stride);
                check(std::isfinite(s.height)&&std::abs(s.height)<=256);
                if(paintOnly) check(s.height==0);
                if(heightOnly) check(s.weights==TerrainSample{}.weights && s.paintWeights==TerrainSample{}.paintWeights);
                float sum=0;
                for(float w:s.weights){check(std::isfinite(w)&&w>=0&&w<=1);sum+=w;}
                check(std::abs(sum-1)<.001f);
                float paintSum=0;
                for(size_t i=0;i<s.paintWeights.size();++i)
                {
                    float w=s.paintWeights[i]; check(std::isfinite(w)&&w>=0&&w<=1);
                    if(!textureListsEnabled||i>=paintTextures.size()) check(w==0);
                    paintSum+=w;
                }
                check(paintSum<=1.001f);
            }
        };
        checkGrid(samples,HeightStride(),SeparateTextureMap(),false);
        if(SeparateTextureMap()) checkGrid(textureSamples,TextureStride(),false,true);
        check(species.size()<=1024);
        for(auto& s:species) check(ValidSpecies(s));
        for(auto& p:plants)
            check(p.kind>=0&&p.kind<3&&p.species>=0&&size_t(p.species)<species.size()&&species[p.species].kind==p.kind&&
                std::isfinite(p.x)&&std::isfinite(p.z)&&p.x>=0&&p.z>=0&&std::isfinite(p.yaw)&&std::isfinite(p.scale)&&p.scale>0&&p.scale<=100);
    }
}
