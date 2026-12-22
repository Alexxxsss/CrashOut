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
    const char* TerrainWaterStyleName(TerrainWaterStyle aStyle)
    {
        switch(aStyle)
        {
        case TerrainWaterStyle::Stylized:
        {
            return "Stylized / Cartoon";
        }
        case TerrainWaterStyle::Realistic:
        {
            return "Realistic";
        }
        case TerrainWaterStyle::CelShaded:
        {
            return "Cel-Shaded";
        }
        case TerrainWaterStyle::Custom:
        {
            return "Custom Shader";
        }
        default:
        {
            return "Stylized / Cartoon";
        }
        }
    }
    bool TerrainWaterSettings::IsValid() const
    {
        auto range=[](float v,float lo,float hi){return std::isfinite(v)&&v>=lo&&v<=hi;};
        auto color=[&](const std::array<float,3>& c){return range(c[0],0.f,1.f)&&range(c[1],0.f,1.f)&&range(c[2],0.f,1.f);};
        const int s = static_cast<int>(style);
        const bool shaderOk = customShader.empty() ||
            (customShader.rfind("Assets/", 0) == 0 &&
             customShader.find("..") == std::string::npos &&
             customShader.find('\\') == std::string::npos &&
             customShader.find(':') == std::string::npos);
        return range(level, -512.f, 512.f) &&
               range(extendRange, 0.f, 10000.f) &&
               s >= 0 && s <= 3 &&
               shaderOk &&
               range(waveHeight, 0.f, 20.f) &&
               range(waveSpeed, 0.f, 10.f) &&
               range(waveScale, 0.01f, 10.f) &&
               range(opacity, 0.f, 1.f) &&
               range(foamWidth, 0.f, 20.f) &&
               color(shallowColor) &&
               color(deepColor) &&
               color(foamColor);
    }
    bool TerrainFogSettings::IsValid() const
    {
        auto range=[](float v,float lo,float hi){return std::isfinite(v)&&v>=lo&&v<=hi;};
        return range(minHeight, -512.f, 512.f) &&
               range(maxHeight, -512.f, 512.f) &&
               range(edgeSoftness, 0.f, 256.f) &&
               range(density, 0.f, 2.f) &&
               range(startDistance, 0.f, 2000.f) &&
               range(maxOpacity, 0.f, 1.f) &&
               range(color[0], 0.f, 1.f) &&
               range(color[1], 0.f, 1.f) &&
               range(color[2], 0.f, 1.f);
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
                range(s.spacing,.1f,64)&&range(s.width,.01f,100)&&range(s.height,.01f,100)&&range(s.yOffset,-100,100)&&
                (s.autoPlaceMode==TerrainFoliagePlaceMode::Height || s.autoPlaceMode==TerrainFoliagePlaceMode::HeightAndSteepness)&&
                range(s.autoMinHeight,-256.f,256.f)&&range(s.autoMaxHeight,s.autoMinHeight,256.f)&&
                range(s.autoMinSteepness,0.f,90.f)&&range(s.autoMaxSteepness,s.autoMinSteepness,90.f)&&
                range(s.autoDensity,0.f,10.f);
        }
        bool ValidModifier(const TerrainModifier& aMod)
        {
            auto range = [](float v, float lo, float hi) { return std::isfinite(v) && v >= lo && v <= hi; };
            return static_cast<int>(aMod.type) >= 0 && aMod.type < TerrainModifierType::Count &&
                static_cast<int>(aMod.blend) >= 0 && aMod.blend < TerrainModifierBlend::Count &&
                range(aMod.strength, -256.0f, 256.0f) &&
                range(aMod.frequency, 0.0005f, 1.0f) &&
                aMod.octaves >= 1 && aMod.octaves <= 8 &&
                range(aMod.lacunarity, 1.1f, 4.0f) &&
                range(aMod.gain, 0.05f, 0.95f) &&
                std::isfinite(aMod.parameterA) && aMod.parameterA >= -256.0f && aMod.parameterA <= 256.0f &&
                std::isfinite(aMod.parameterB) && aMod.parameterB >= -256.0f && aMod.parameterB <= 256.0f;
        }
        bool ValidGenerator(const TerrainGeneratorSettings& aGen)
        {
            if(!std::isfinite(aGen.baseHeight) || aGen.baseHeight < -256.0f || aGen.baseHeight > 256.0f ||
                !std::isfinite(aGen.heightScale) || aGen.heightScale < 0.0f || aGen.heightScale > 4.0f ||
                aGen.modifiers.size() > static_cast<size_t>(TerrainMaxModifiers))
            {
                return false;
            }
            return std::all_of(aGen.modifiers.begin(), aGen.modifiers.end(), ValidModifier);
        }
        bool ValidRoadParams(
            int aCount,
            float aWidth,
            float aBlendWidth,
            float aCurviness,
            float aHeightOffset,
            int aPaintLayer,
            float aFoliageMinDistance,
            float aFoliageEdgeNoise,
            float aFoliageFalloffDistance)
        {
            auto range = [](float v, float lo, float hi) { return std::isfinite(v) && v >= lo && v <= hi; };
            return aCount >= 1 && aCount <= 8 &&
                range(aWidth, 0.5f, 32.0f) &&
                range(aBlendWidth, 0.0f, 32.0f) &&
                range(aCurviness, 0.0f, 1.0f) &&
                range(aHeightOffset, -8.0f, 8.0f) &&
                aPaintLayer >= -1 && aPaintLayer < TerrainMaxPaintTextures &&
                range(aFoliageMinDistance, 0.0f, 64.0f) &&
                range(aFoliageEdgeNoise, 0.0f, 64.0f) &&
                range(aFoliageFalloffDistance, 0.0f, 64.0f);
        }
        bool ValidRoads(const TerrainRoadSettings& aRoads)
        {
            return ValidRoadParams(
                aRoads.count, aRoads.width, aRoads.blendWidth, aRoads.curviness, aRoads.heightOffset, aRoads.paintLayer,
                aRoads.foliageMinDistance, aRoads.foliageEdgeNoise, aRoads.foliageFalloffDistance);
        }
        bool ValidRoadSystem(const TerrainRoadSystem& aSys)
        {
            return ValidRoadParams(
                aSys.count, aSys.width, aSys.blendWidth, aSys.curviness, aSys.heightOffset, aSys.paintLayer,
                aSys.foliageMinDistance, aSys.foliageEdgeNoise, aSys.foliageFalloffDistance);
        }
        float ValueNoise2D(float aX, float aZ, uint32_t aSeed)
        {
            const int x0 = static_cast<int>(std::floor(aX));
            const int z0 = static_cast<int>(std::floor(aZ));
            const float fx = aX - static_cast<float>(x0);
            const float fz = aZ - static_cast<float>(z0);
            const float u = fx * fx * fx * (fx * (fx * 6.0f - 15.0f) + 10.0f);
            const float v = fz * fz * fz * (fz * (fz * 6.0f - 15.0f) + 10.0f);

            auto corner = [&](int aCx, int aCz) -> float
            {
                uint32_t h = aSeed ^ (static_cast<uint32_t>(aCx) * 0x27D4EB2Du) ^ (static_cast<uint32_t>(aCz) * 0x165667B1u);
                h ^= h >> 15;
                h *= 0x85EBCA6Bu;
                h ^= h >> 13;
                h *= 0xC2B2AE35u;
                h ^= h >> 16;
                return (static_cast<float>(h & 0x00FFFFFFu) / static_cast<float>(0x01000000u)) * 2.0f - 1.0f;
            };

            const float n00 = corner(x0, z0);
            const float n10 = corner(x0 + 1, z0);
            const float n01 = corner(x0, z0 + 1);
            const float n11 = corner(x0 + 1, z0 + 1);
            return std::lerp(std::lerp(n00, n10, u), std::lerp(n01, n11, u), v);
        }
        float SampleFractalNoise(float aX, float aZ, const TerrainModifier& aMod, uint32_t aSeed, int aMode)
        {
            float sum = 0.0f;
            float norm = 0.0f;
            float amplitude = 1.0f;
            float frequency = aMod.frequency;
            float rx = aX;
            float rz = aZ;
            float ridgeWeight = 1.0f;
            constexpr float kSoftRidgeEps = 0.010f;
            const float kSoftRidgeBase = std::sqrt(kSoftRidgeEps);
            const float kSoftRidgeInv = 1.0f / (std::sqrt(1.0f + kSoftRidgeEps) - kSoftRidgeBase);
            constexpr float kSoftBillowEps = 0.025f;
            const float kSoftBillowBase = std::sqrt(kSoftBillowEps);
            const float kSoftBillowInv = 1.0f / (std::sqrt(1.0f + kSoftBillowEps) - kSoftBillowBase);
            for(int octave = 0; octave < aMod.octaves; ++octave)
            {
                const float n = ValueNoise2D(rx * frequency, rz * frequency, aSeed + static_cast<uint32_t>(octave) * 1013u);
                float contribution = n;
                if(aMode == 1)
                {
                    // Crisp-yet-natural ridged multifractal: slight rounding prevents 1-vertex needles while keeping mountain spines sharp.
                    const float softAbs = (std::sqrt(n * n + kSoftRidgeEps) - kSoftRidgeBase) * kSoftRidgeInv;
                    float ridge = std::clamp(1.0f - softAbs, 0.0f, 1.0f);
                    ridge = ridge * ridge;
                    contribution = ridge * ridgeWeight;
                    ridgeWeight = std::clamp(contribution * 1.9f, 0.12f, 1.0f);
                }
                else if(aMode == 2)
                {
                    // Smooth billow noise without sharp V-creases at zero crossings.
                    contribution = (std::sqrt(n * n + kSoftBillowEps) - kSoftBillowBase) * kSoftBillowInv;
                }
                sum += contribution * amplitude;
                norm += amplitude;
                // Rotate and offset each octave to avoid grid-aligned bumps.
                const float nextRx = rx * 0.8f - rz * 0.6f + 19.3f;
                const float nextRz = rx * 0.6f + rz * 0.8f - 11.7f;
                rx = nextRx;
                rz = nextRz;
                frequency *= aMod.lacunarity;
                amplitude *= aMod.gain;
            }
            return norm > 0.0f ? (sum / norm) : 0.0f;
        }
        void ApplySmoothPass(std::vector<float>& aGrid, int aWidth, int aDepth, const TerrainModifier& aMod)
        {
            const int strideX = aWidth + 1;
            const int radius = std::clamp(static_cast<int>(std::round(aMod.parameterA)), 1, 6);
            const int passes = std::clamp(static_cast<int>(std::round(aMod.parameterB)), 1, 8);
            const float mix = std::clamp(aMod.gain, 0.0f, 1.0f);
            if(mix <= 0.0001f || aWidth <= 0 || aDepth <= 0)
            {
                return;
            }
            std::vector<float> original = aGrid;
            std::vector<float> temp(aGrid.size(), 0.0f);
            for(int p = 0; p < passes; ++p)
            {
                // Horizontal separable pass.
                for(int z = 0; z <= aDepth; ++z)
                {
                    const int row = z * strideX;
                    for(int x = 0; x <= aWidth; ++x)
                    {
                        const int x0 = (std::max)(0, x - radius);
                        const int x1 = (std::min)(aWidth, x + radius);
                        float acc = 0.0f;
                        for(int sx = x0; sx <= x1; ++sx)
                        {
                            acc += aGrid[static_cast<size_t>(row + sx)];
                        }
                        temp[static_cast<size_t>(row + x)] = acc / static_cast<float>(x1 - x0 + 1);
                    }
                }
                // Vertical separable pass.
                for(int z = 0; z <= aDepth; ++z)
                {
                    const int z0 = (std::max)(0, z - radius);
                    const int z1 = (std::min)(aDepth, z + radius);
                    const float invCount = 1.0f / static_cast<float>(z1 - z0 + 1);
                    for(int x = 0; x <= aWidth; ++x)
                    {
                        float acc = 0.0f;
                        for(int sz = z0; sz <= z1; ++sz)
                        {
                            acc += temp[static_cast<size_t>(sz * strideX + x)];
                        }
                        aGrid[static_cast<size_t>(z * strideX + x)] = acc * invCount;
                    }
                }
            }
            for(size_t i = 0; i < aGrid.size(); ++i)
            {
                aGrid[i] = std::lerp(original[i], aGrid[i], mix);
            }
        }
        float EvaluateModifier(float aCurrent, float aX, float aZ, float aWidth, float aDepth, const TerrainModifier& aMod, uint32_t aGlobalSeed)
        {
            const uint32_t seed = aGlobalSeed ^ aMod.seed;
            const float u = aWidth > 0.0f ? (aX / aWidth) : 0.5f;
            const float v = aDepth > 0.0f ? (aZ / aDepth) : 0.5f;
            const float nx = u * 2.0f - 1.0f;
            const float nz = v * 2.0f - 1.0f;
            const float dist = std::hypot(nx, nz);

            if(aMod.type == TerrainModifierType::Terrace)
            {
                const float steps = (std::max)(2.0f, aMod.parameterA);
                const float sharpness = std::clamp(aMod.parameterB, 0.0f, 1.0f);
                const float range = (std::max)(1.0f, std::abs(aMod.strength));
                const float scaled = aCurrent / range * steps;
                const float baseStep = std::floor(scaled);
                const float frac = scaled - baseStep;
                const float smooth = frac * frac * (3.0f - 2.0f * frac);
                const float stepped = baseStep + std::lerp(smooth, frac < 0.5f ? 0.0f : 1.0f, sharpness);
                return std::lerp(aCurrent, stepped / steps * range, std::clamp(std::abs(aMod.gain), 0.0f, 1.0f));
            }
            if(aMod.type == TerrainModifierType::Plateau)
            {
                const float target = aMod.parameterA;
                const float softness = (std::max)(0.01f, aMod.parameterB);
                const float blendFactor = std::clamp((aCurrent - target) / softness, 0.0f, 1.0f);
                return std::lerp(aCurrent, target, blendFactor * std::clamp(aMod.gain, 0.0f, 1.0f));
            }
            if(aMod.type == TerrainModifierType::FlattenLowlands)
            {
                const float target = aMod.parameterA;
                const float softness = (std::max)(0.01f, aMod.parameterB);
                const float t = std::clamp((target + softness - aCurrent) / (softness * 2.0f), 0.0f, 1.0f);
                const float smooth = t * t * (3.0f - 2.0f * t);
                return std::lerp(aCurrent, target, smooth * std::clamp(aMod.gain, 0.0f, 1.0f));
            }

            float value = 0.0f;
            switch(aMod.type)
            {
            case TerrainModifierType::FbmNoise:
            {
                value = SampleFractalNoise(aX, aZ, aMod, seed, 0) * aMod.strength;
                break;
            }
            case TerrainModifierType::RidgedMountains:
            {
                value = SampleFractalNoise(aX, aZ, aMod, seed, 1) * aMod.strength;
                break;
            }
            case TerrainModifierType::BillowHills:
            {
                value = SampleFractalNoise(aX, aZ, aMod, seed, 2) * aMod.strength;
                break;
            }
            case TerrainModifierType::IslandFalloff:
            {
                const float radius = (std::max)(0.1f, aMod.parameterA);
                const float power = (std::max)(0.25f, aMod.parameterB);
                const float t = std::clamp(dist / radius, 0.0f, 1.5f);
                value = std::pow(t, power) * aMod.strength;
                break;
            }
            case TerrainModifierType::Valley:
            {
                const float halfWidth = (std::max)(0.02f, aMod.parameterA);
                const float radians = aMod.parameterB * 0.0174532925f;
                const float across = std::abs(-nx * std::sin(radians) + nz * std::cos(radians));
                const float t = std::clamp(across / halfWidth, 0.0f, 1.0f);
                value = (t * t * (3.0f - 2.0f * t)) * aMod.strength;
                break;
            }
            case TerrainModifierType::Caldera:
            {
                const float rimRadius = (std::max)(0.08f, aMod.parameterA);
                const float craterDepth = std::clamp(aMod.parameterB, 0.0f, 1.5f);
                const float normalized = dist / rimRadius;
                const float outerSlope = std::exp(-std::pow((std::max)(0.0f, normalized - 0.85f), 2.0f) * 2.1f);
                const float innerBowl = normalized < 1.0f ? (1.0f - normalized * normalized) * craterDepth : 0.0f;
                value = (outerSlope - innerBowl) * aMod.strength;
                break;
            }
            case TerrainModifierType::ConstantOffset:
            {
                value = aMod.strength;
                break;
            }
            default:
            {
                break;
            }
            }

            switch(aMod.blend)
            {
            case TerrainModifierBlend::Add:
            {
                return aCurrent + value;
            }
            case TerrainModifierBlend::Subtract:
            {
                return aCurrent - value;
            }
            case TerrainModifierBlend::Multiply:
            {
                return aCurrent * value;
            }
            case TerrainModifierBlend::Max:
            {
                return (std::max)(aCurrent, value);
            }
            case TerrainModifierBlend::Min:
            {
                return (std::min)(aCurrent, value);
            }
            case TerrainModifierBlend::Replace:
            {
                return value;
            }
            default:
            {
                return aCurrent;
            }
            }
        }
        uint32_t HashAutoCell(uint32_t aSeed,uint32_t aSpecies,uint32_t aCellX,uint32_t aCellZ,uint32_t aChannel)
        {
            uint32_t hash = aSeed ^ (aSpecies * 0x9E3779B9u) ^ (aCellX * 0x85EBCA6Bu) ^ (aCellZ * 0xC2B2AE35u) ^ (aChannel * 0x27D4EB2Fu);
            hash ^= hash >> 16;
            hash *= 0x7FEB352Du;
            hash ^= hash >> 15;
            hash *= 0x846CA68Bu;
            hash ^= hash >> 16;
            return hash;
        }
        float HashToUnit(uint32_t aHash)
        {
            return static_cast<float>(aHash & 0x00FFFFFFu) / static_cast<float>(0x01000000u);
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
        if(species.size()>=1024 || !ValidSpecies(type))
        {
            return -1;
        }
        species.push_back(type);
        const int newIndex = static_cast<int>(species.size() - 1);
        if(type.autoPlace)
        {
            RebuildAutoFoliage(newIndex);
        }
        else
        {
            TouchFoliage();
        }
        return newIndex;
    }
    bool TerrainData::EditSpecies(int index,const TerrainPlantSpecies& type)
    {
        if(index<0 || size_t(index)>=species.size() || type.kind!=species[index].kind || !ValidSpecies(type))
        {
            return false;
        }
        const auto old=species[index];
        if(!type.autoPlace && !old.autoPlace && (old.minScale!=type.minScale || old.maxScale!=type.maxScale))
        {
            for(auto& p:plants)
            {
                if(p.species==index)
                {
                    float fraction=old.maxScale>old.minScale?std::clamp((p.scale-old.minScale)/(old.maxScale-old.minScale),0.f,1.f):.5f;
                    p.scale=std::lerp(type.minScale,type.maxScale,fraction);
                }
            }
        }
        species[index]=type;
        if(type.autoPlace || old.autoPlace)
        {
            RebuildAutoFoliage(index);
        }
        else
        {
            TouchFoliage();
        }
        return true;
    }
    void TerrainData::RebuildAutoFoliage(int speciesIndex)
    {
        auto shouldRebuild = [&](int aIndex) -> bool
        {
            if(aIndex < 0 || static_cast<size_t>(aIndex) >= species.size())
            {
                return false;
            }
            if(speciesIndex >= 0)
            {
                return aIndex == speciesIndex;
            }
            return species[aIndex].autoPlace;
        };

        plants.erase(std::remove_if(plants.begin(), plants.end(), [&](const TerrainPlant& aPlant)
        {
            return shouldRebuild(aPlant.species);
        }), plants.end());

        const float width = LocalWidth();
        const float depth = LocalDepth();
        constexpr size_t MAX_PLANTS = TerrainMaxPlants;
        constexpr double MAX_CANDIDATES_PER_SPECIES = 400000.0;

        for(int index = 0; index < static_cast<int>(species.size()); ++index)
        {
            if(!shouldRebuild(index))
            {
                continue;
            }
            const TerrainPlantSpecies& type = species[index];
            if(!type.autoPlace || type.autoDensity <= 0.0f || !ValidSpecies(type))
            {
                continue;
            }

            float step = (std::max)(0.1f, type.spacing);
            const double estimatedCells = (static_cast<double>(width) / step) * (static_cast<double>(depth) / step);
            if(estimatedCells > MAX_CANDIDATES_PER_SPECIES)
            {
                step *= static_cast<float>(std::sqrt(estimatedCells / MAX_CANDIDATES_PER_SPECIES));
            }

            const int cols = (std::max)(1, static_cast<int>(std::ceil(width / step)));
            const int rows = (std::max)(1, static_cast<int>(std::ceil(depth / step)));
            const float jitterSpan = step * 0.85f;
            const float jitterMargin = (step - jitterSpan) * 0.5f;
            const int guaranteedCount = static_cast<int>(std::floor(type.autoDensity));
            const float extraChance = type.autoDensity - static_cast<float>(guaranteedCount);

            for(int cellZ = 0; cellZ < rows && plants.size() < MAX_PLANTS; ++cellZ)
            {
                for(int cellX = 0; cellX < cols && plants.size() < MAX_PLANTS; ++cellX)
                {
                    const uint32_t ux = static_cast<uint32_t>(cellX);
                    const uint32_t uz = static_cast<uint32_t>(cellZ);
                    const uint32_t us = static_cast<uint32_t>(index);
                    const int spawnCount = guaranteedCount +
                        (HashToUnit(HashAutoCell(type.autoSeed, us, ux, uz, 0u)) <= extraChance ? 1 : 0);
                    for(int copy = 0; copy < spawnCount && plants.size() < MAX_PLANTS; ++copy)
                    {
                        const uint32_t salt = static_cast<uint32_t>(copy) * 31u;
                        const float px = static_cast<float>(cellX) * step + jitterMargin +
                            HashToUnit(HashAutoCell(type.autoSeed, us, ux, uz, 1u + salt)) * jitterSpan;
                        const float pz = static_cast<float>(cellZ) * step + jitterMargin +
                            HashToUnit(HashAutoCell(type.autoSeed, us, ux, uz, 2u + salt)) * jitterSpan;
                        if(!InBounds(px, pz))
                        {
                            continue;
                        }
                        const float sampleHeight = Height(px, pz);
                        if(sampleHeight < type.autoMinHeight || sampleHeight > type.autoMaxHeight)
                        {
                            continue;
                        }
                        if(type.autoPlaceMode == TerrainFoliagePlaceMode::HeightAndSteepness)
                        {
                            const auto normal = GroundNormal(px, pz);
                            const float steepness = std::atan2(std::hypot(normal[0], normal[2]), normal[1]) * 57.29577951308232f;
                            if(steepness < type.autoMinSteepness || steepness > type.autoMaxSteepness)
                            {
                                continue;
                            }
                        }
                        const float yaw = type.randomRotation
                            ? HashToUnit(HashAutoCell(type.autoSeed, us, ux, uz, 3u + salt)) * 6.2831853f
                            : 0.0f;
                        const float scale = std::lerp(type.minScale, type.maxScale,
                            HashToUnit(HashAutoCell(type.autoSeed, us, ux, uz, 4u + salt)));
                        plants.push_back({ px, pz, yaw, scale, type.kind, index });
                    }
                }
            }
        }
        TouchFoliage();
    }
    const char* TerrainModifierTypeName(TerrainModifierType aType)
    {
        switch(aType)
        {
        case TerrainModifierType::FbmNoise:
        {
            return "Fractal Noise (Hills)";
        }
        case TerrainModifierType::RidgedMountains:
        {
            return "Ridged Mountains";
        }
        case TerrainModifierType::BillowHills:
        {
            return "Billow Hills / Dunes";
        }
        case TerrainModifierType::Terrace:
        {
            return "Terrace (Steps)";
        }
        case TerrainModifierType::IslandFalloff:
        {
            return "Island Falloff";
        }
        case TerrainModifierType::Valley:
        {
            return "Valley / Canyon";
        }
        case TerrainModifierType::Plateau:
        {
            return "Plateau Clamp";
        }
        case TerrainModifierType::Caldera:
        {
            return "Volcanic Caldera";
        }
        case TerrainModifierType::ConstantOffset:
        {
            return "Height Offset";
        }
        case TerrainModifierType::Smooth:
        {
            return "Smooth (Soften Peaks)";
        }
        case TerrainModifierType::FlattenLowlands:
        {
            return "Flatten Lowlands (Plains)";
        }
        default:
        {
            return "Modifier";
        }
        }
    }
    const char* TerrainModifierBlendName(TerrainModifierBlend aBlend)
    {
        switch(aBlend)
        {
        case TerrainModifierBlend::Add:
        {
            return "Add";
        }
        case TerrainModifierBlend::Subtract:
        {
            return "Subtract";
        }
        case TerrainModifierBlend::Multiply:
        {
            return "Multiply";
        }
        case TerrainModifierBlend::Max:
        {
            return "Max";
        }
        case TerrainModifierBlend::Min:
        {
            return "Min";
        }
        case TerrainModifierBlend::Replace:
        {
            return "Replace";
        }
        default:
        {
            return "Add";
        }
        }
    }
    const char* TerrainTemplateName(TerrainTemplate aTemplate)
    {
        switch(aTemplate)
        {
        case TerrainTemplate::Islands:
        {
            return "Islands";
        }
        case TerrainTemplate::Continents:
        {
            return "Continents";
        }
        case TerrainTemplate::Valley:
        {
            return "Valley";
        }
        case TerrainTemplate::AlpineMountains:
        {
            return "Alpine Mountains";
        }
        case TerrainTemplate::RollingHills:
        {
            return "Rolling Hills";
        }
        case TerrainTemplate::CanyonMesas:
        {
            return "Canyon & Mesas";
        }
        case TerrainTemplate::VolcanicCaldera:
        {
            return "Volcanic Caldera";
        }
        case TerrainTemplate::SandDunes:
        {
            return "Sand Dunes";
        }
        case TerrainTemplate::FlatPlains:
        {
            return "Flat Plains";
        }
        default:
        {
            return "Template";
        }
        }
    }
    const char* TerrainTemplateDescription(TerrainTemplate aTemplate)
    {
        switch(aTemplate)
        {
        case TerrainTemplate::Islands:
        {
            return "Rolling islands surrounded by a smooth shoreline drop-off.";
        }
        case TerrainTemplate::Continents:
        {
            return "Broad landmasses with inland hills and mountain spines.";
        }
        case TerrainTemplate::Valley:
        {
            return "Sheltered central valley framed by tall rising slopes.";
        }
        case TerrainTemplate::AlpineMountains:
        {
            return "Sharp ridged mountain peaks and rocky foothills.";
        }
        case TerrainTemplate::RollingHills:
        {
            return "Gentle grassy hills ideal for towns, roads, and exploration.";
        }
        case TerrainTemplate::CanyonMesas:
        {
            return "Stepped desert plateaus carved by a deep central canyon.";
        }
        case TerrainTemplate::VolcanicCaldera:
        {
            return "Tall circular volcanic rim sloping down into a sunken crater.";
        }
        case TerrainTemplate::SandDunes:
        {
            return "Wind-sculpted sweeping desert dunes and smooth sandy basins.";
        }
        case TerrainTemplate::FlatPlains:
        {
            return "Calm open plains with subtle natural ground variation.";
        }
        default:
        {
            return "";
        }
        }
    }
    TerrainGeneratorSettings BuildTerrainTemplate(TerrainTemplate aTemplate, uint32_t aSeed)
    {
        TerrainGeneratorSettings settings;
        settings.seed = aSeed;
        settings.heightScale = 1.0f;

        auto makeMod = [](const char* aName, TerrainModifierType aType, TerrainModifierBlend aBlend,
            float aStrength, float aFreq, int aOctaves, float aParamA, float aParamB, float aGain, uint32_t aModSeed)
        {
            TerrainModifier mod;
            mod.name = aName;
            mod.type = aType;
            mod.blend = aBlend;
            mod.strength = aStrength;
            mod.frequency = aFreq;
            mod.octaves = aOctaves;
            mod.parameterA = aParamA;
            mod.parameterB = aParamB;
            mod.gain = aGain;
            mod.seed = aModSeed;
            return mod;
        };

        switch(aTemplate)
        {
        case TerrainTemplate::Islands:
        {
            settings.baseHeight = 3.0f;
            settings.modifiers = {
                makeMod("Island Shape", TerrainModifierType::FbmNoise, TerrainModifierBlend::Add, 24.0f, 0.011f, 5, 0.5f, 0.35f, 0.45f, 101u),
                makeMod("Soft Hills", TerrainModifierType::BillowHills, TerrainModifierBlend::Add, 6.5f, 0.019f, 4, 0.5f, 0.35f, 0.44f, 202u),
                makeMod("Coastal Plains", TerrainModifierType::FlattenLowlands, TerrainModifierBlend::Replace, 1.0f, 0.02f, 1, 2.5f, 6.0f, 0.48f, 205u),
                makeMod("Ocean Falloff", TerrainModifierType::IslandFalloff, TerrainModifierBlend::Subtract, 26.0f, 0.02f, 1, 0.84f, 2.4f, 0.5f, 303u),
                makeMod("Light Smooth", TerrainModifierType::Smooth, TerrainModifierBlend::Replace, 1.0f, 0.02f, 1, 1.0f, 1.0f, 0.35f, 304u)
            };
            break;
        }
        case TerrainTemplate::Continents:
        {
            settings.baseHeight = 4.0f;
            settings.modifiers = {
                makeMod("Continent Base", TerrainModifierType::FbmNoise, TerrainModifierBlend::Add, 26.0f, 0.0085f, 5, 0.5f, 0.35f, 0.45f, 111u),
                makeMod("Mountain Ranges", TerrainModifierType::RidgedMountains, TerrainModifierBlend::Add, 21.0f, 0.011f, 5, 0.5f, 0.35f, 0.46f, 222u),
                makeMod("Lowland Plains", TerrainModifierType::FlattenLowlands, TerrainModifierBlend::Replace, 1.0f, 0.02f, 1, 6.5f, 8.5f, 0.60f, 225u),
                makeMod("Rolling Detail", TerrainModifierType::BillowHills, TerrainModifierBlend::Add, 4.0f, 0.018f, 3, 0.5f, 0.35f, 0.42f, 226u),
                makeMod("Coastal Drop", TerrainModifierType::IslandFalloff, TerrainModifierBlend::Subtract, 16.0f, 0.02f, 1, 1.08f, 2.8f, 0.5f, 333u),
                makeMod("Light Smooth", TerrainModifierType::Smooth, TerrainModifierBlend::Replace, 1.0f, 0.02f, 1, 1.0f, 1.0f, 0.34f, 334u)
            };
            break;
        }
        case TerrainTemplate::Valley:
        {
            settings.baseHeight = 0.0f;
            settings.modifiers = {
                makeMod("Valley Walls", TerrainModifierType::Valley, TerrainModifierBlend::Add, 34.0f, 0.02f, 1, 0.52f, 18.0f, 0.5f, 121u),
                makeMod("Side Ridges", TerrainModifierType::RidgedMountains, TerrainModifierBlend::Add, 13.0f, 0.013f, 4, 0.5f, 0.35f, 0.45f, 231u),
                makeMod("Flat Valley Floor", TerrainModifierType::FlattenLowlands, TerrainModifierBlend::Replace, 1.0f, 0.02f, 1, 2.0f, 6.0f, 0.68f, 340u),
                makeMod("Floor Detail", TerrainModifierType::FbmNoise, TerrainModifierBlend::Add, 3.0f, 0.019f, 3, 0.5f, 0.35f, 0.42f, 341u),
                makeMod("Light Smooth", TerrainModifierType::Smooth, TerrainModifierBlend::Replace, 1.0f, 0.02f, 1, 1.0f, 1.0f, 0.34f, 342u)
            };
            break;
        }
        case TerrainTemplate::AlpineMountains:
        {
            settings.baseHeight = 0.0f;
            settings.modifiers = {
                makeMod("Alpine Peaks", TerrainModifierType::RidgedMountains, TerrainModifierBlend::Add, 42.0f, 0.011f, 5, 0.5f, 0.35f, 0.48f, 401u),
                makeMod("Foothills", TerrainModifierType::FbmNoise, TerrainModifierBlend::Add, 16.0f, 0.009f, 4, 0.5f, 0.35f, 0.45f, 402u),
                makeMod("Valley Meadows", TerrainModifierType::FlattenLowlands, TerrainModifierBlend::Replace, 1.0f, 0.02f, 1, 8.0f, 9.0f, 0.42f, 403u),
                makeMod("Light Smooth", TerrainModifierType::Smooth, TerrainModifierBlend::Replace, 1.0f, 0.02f, 1, 1.0f, 1.0f, 0.25f, 404u)
            };
            break;
        }
        case TerrainTemplate::RollingHills:
        {
            settings.baseHeight = 2.0f;
            settings.modifiers = {
                makeMod("Gentle Hills", TerrainModifierType::BillowHills, TerrainModifierBlend::Add, 11.0f, 0.012f, 4, 0.5f, 0.35f, 0.43f, 501u),
                makeMod("Ground Undulation", TerrainModifierType::FbmNoise, TerrainModifierBlend::Add, 6.0f, 0.018f, 3, 0.5f, 0.35f, 0.42f, 502u),
                makeMod("Meadow Flats", TerrainModifierType::FlattenLowlands, TerrainModifierBlend::Replace, 1.0f, 0.02f, 1, 2.5f, 6.0f, 0.35f, 503u),
                makeMod("Light Smooth", TerrainModifierType::Smooth, TerrainModifierBlend::Replace, 1.0f, 0.02f, 1, 1.0f, 2.0f, 0.44f, 504u)
            };
            break;
        }
        case TerrainTemplate::CanyonMesas:
        {
            settings.baseHeight = 12.0f;
            settings.modifiers = {
                makeMod("Mesa Mass", TerrainModifierType::FbmNoise, TerrainModifierBlend::Add, 24.0f, 0.011f, 4, 0.5f, 0.35f, 0.45f, 601u),
                makeMod("Rock Strata", TerrainModifierType::Terrace, TerrainModifierBlend::Replace, 28.0f, 0.02f, 1, 5.0f, 0.78f, 0.80f, 602u),
                makeMod("Central Canyon", TerrainModifierType::Valley, TerrainModifierBlend::Subtract, 24.0f, 0.02f, 1, 0.26f, 32.0f, 0.5f, 603u),
                makeMod("Cap Plateau", TerrainModifierType::Plateau, TerrainModifierBlend::Replace, 1.0f, 0.02f, 1, 20.0f, 2.5f, 0.85f, 604u),
                makeMod("Light Smooth", TerrainModifierType::Smooth, TerrainModifierBlend::Replace, 1.0f, 0.02f, 1, 1.0f, 1.0f, 0.22f, 605u)
            };
            break;
        }
        case TerrainTemplate::VolcanicCaldera:
        {
            settings.baseHeight = 0.0f;
            settings.modifiers = {
                makeMod("Volcano Cone", TerrainModifierType::Caldera, TerrainModifierBlend::Add, 44.0f, 0.02f, 1, 0.46f, 0.78f, 0.5f, 701u),
                makeMod("Lava Ridges", TerrainModifierType::RidgedMountains, TerrainModifierBlend::Add, 11.0f, 0.017f, 4, 0.5f, 0.35f, 0.44f, 702u),
                makeMod("Ash Detail", TerrainModifierType::FbmNoise, TerrainModifierBlend::Add, 3.8f, 0.030f, 3, 0.5f, 0.35f, 0.42f, 703u),
                makeMod("Base Falloff", TerrainModifierType::IslandFalloff, TerrainModifierBlend::Subtract, 14.0f, 0.02f, 1, 1.04f, 2.2f, 0.5f, 704u),
                makeMod("Light Smooth", TerrainModifierType::Smooth, TerrainModifierBlend::Replace, 1.0f, 0.02f, 1, 1.0f, 1.0f, 0.32f, 705u)
            };
            break;
        }
        case TerrainTemplate::SandDunes:
        {
            settings.baseHeight = 1.0f;
            settings.modifiers = {
                makeMod("Soft Drifts", TerrainModifierType::BillowHills, TerrainModifierBlend::Add, 12.0f, 0.010f, 3, 0.5f, 0.35f, 0.40f, 902u),
                makeMod("Dune Sweeps", TerrainModifierType::RidgedMountains, TerrainModifierBlend::Add, 10.5f, 0.012f, 3, 0.5f, 0.35f, 0.40f, 901u),
                makeMod("Wind Ripples", TerrainModifierType::FbmNoise, TerrainModifierBlend::Add, 1.6f, 0.032f, 3, 0.5f, 0.35f, 0.38f, 903u),
                makeMod("Light Smooth", TerrainModifierType::Smooth, TerrainModifierBlend::Replace, 1.0f, 0.02f, 1, 2.0f, 1.0f, 0.50f, 904u)
            };
            break;
        }
        case TerrainTemplate::FlatPlains:
        default:
        {
            settings.baseHeight = 0.0f;
            settings.modifiers = {
                makeMod("Subtle Rolling", TerrainModifierType::FbmNoise, TerrainModifierBlend::Add, 2.8f, 0.010f, 3, 0.5f, 0.35f, 0.41f, 801u),
                makeMod("Meadow Detail", TerrainModifierType::BillowHills, TerrainModifierBlend::Add, 1.4f, 0.020f, 2, 0.5f, 0.35f, 0.38f, 802u),
                makeMod("Light Smooth", TerrainModifierType::Smooth, TerrainModifierBlend::Replace, 1.0f, 0.02f, 1, 1.0f, 1.0f, 0.45f, 803u)
            };
            break;
        }
        }
        return settings;
    }
    void TerrainData::GenerateTerrain()
    {
        if(!ValidGenerator(generator))
        {
            return;
        }
        const int w = Width();
        const int d = Depth();
        const int stride = HeightStride();
        const float cell = HeightCellSize();
        const float localWidth = LocalWidth();
        const float localDepth = LocalDepth();
        const bool separate = SeparateTextureMap();

        const int gridStride = w + 1;
        std::vector<float> heightGrid(static_cast<size_t>(gridStride) * static_cast<size_t>(d + 1), generator.baseHeight);
        for(const auto& mod : generator.modifiers)
        {
            if(!mod.enabled)
            {
                continue;
            }
            if(mod.type == TerrainModifierType::Smooth)
            {
                ApplySmoothPass(heightGrid, w, d, mod);
                continue;
            }
            for(int z = 0; z <= d; ++z)
            {
                const float pz = static_cast<float>(z) * cell;
                const size_t row = static_cast<size_t>(z * gridStride);
                for(int x = 0; x <= w; ++x)
                {
                    const float px = static_cast<float>(x) * cell;
                    heightGrid[row + static_cast<size_t>(x)] = EvaluateModifier(
                        heightGrid[row + static_cast<size_t>(x)], px, pz, localWidth, localDepth, mod, generator.seed);
                }
            }
        }

        std::map<int, TerrainSample> nextSamples;
        for(int z = 0; z <= d; ++z)
        {
            const size_t row = static_cast<size_t>(z * gridStride);
            for(int x = 0; x <= w; ++x)
            {
                const float height = std::clamp(heightGrid[row + static_cast<size_t>(x)] * generator.heightScale, -256.0f, 256.0f);

                const int key = z * stride + x;
                TerrainSample sample;
                if(!separate)
                {
                    const auto existing = samples.find(key);
                    if(existing != samples.end())
                    {
                        sample.weights = existing->second.weights;
                        sample.paintWeights = existing->second.paintWeights;
                    }
                }
                sample.height = height;
                if(sample != TerrainSample{})
                {
                    nextSamples.emplace(key, sample);
                }
            }
        }
        samples.swap(nextSamples);
        objectBaseHeights.clear();
        roadBaseHeights.clear();
        RestoreRoadBase();
        if(!roadSystems.empty())
        {
            for(const auto& sys : roadSystems)
            {
                ApplySingleRoadSystem(sys, true);
            }
        }
        else if(roads.enabled)
        {
            GenerateRoads();
        }
        Touch();
        if(std::any_of(species.begin(), species.end(), [](const auto& s) { return s.autoPlace; }))
        {
            RebuildAutoFoliage();
            if(!roadSystems.empty())
            {
                for(const auto& sys : roadSystems)
                {
                    if(sys.clearFoliage)
                    {
                        ApplySingleRoadSystem(sys, false);
                    }
                }
            }
        }
    }
    void TerrainData::RestoreRoadBase()
    {
        const int hStride = HeightStride();
        const int hMax = hStride * hStride;
        for(const auto& [key, h] : roadBaseHeights)
        {
            if(key < 0 || key >= hMax)
            {
                continue;
            }
            auto it = samples.find(key);
            if(it != samples.end())
            {
                it->second.height = h;
                if(it->second == TerrainSample{})
                {
                    samples.erase(it);
                }
            }
            else if(h != 0.0f)
            {
                TerrainSample s;
                s.height = h;
                samples.emplace(key, s);
            }
        }
        roadBaseHeights.clear();

        auto& paintGrid = PaintSamples();
        const int tStride = TextureStride();
        const int tMax = tStride * tStride;
        for(const auto& [key, pw] : roadBasePaint)
        {
            if(key < 0 || key >= tMax)
            {
                continue;
            }
            auto it = paintGrid.find(key);
            if(it != paintGrid.end())
            {
                it->second.paintWeights = pw;
                if(it->second == TerrainSample{})
                {
                    paintGrid.erase(it);
                }
            }
            else if(pw != TerrainSample{}.paintWeights)
            {
                TerrainSample s;
                s.paintWeights = pw;
                paintGrid.emplace(key, s);
            }
        }
        roadBasePaint.clear();
    }
    void TerrainData::ApplySingleRoadSystem(const TerrainRoadSystem& aSys, bool aRecordBase)
    {
        if(!ValidRoadSystem(aSys))
        {
            return;
        }
        const float localWidth = LocalWidth();
        const float localDepth = LocalDepth();
        if(localWidth <= 0.0f || localDepth <= 0.0f)
        {
            return;
        }

        const float halfWidth = aSys.width * 0.5f;
        const float outerWidth = halfWidth + aSys.blendWidth;
        const int sampleCount = 64;

        struct RoadPath
        {
            std::vector<std::array<float, 3>> points;
        };
        std::vector<RoadPath> paths;
        paths.reserve(static_cast<size_t>(aSys.count));

        for(int roadIdx = 0; roadIdx < aSys.count; ++roadIdx)
        {
            const uint32_t rs = aSys.seed + static_cast<uint32_t>(roadIdx) * 197u;
            const bool alongX = (roadIdx % 2) == 0;
            const float basePos = 0.25f + 0.50f * HashToUnit(HashAutoCell(rs, 1u, static_cast<uint32_t>(roadIdx), 0u, 0u));
            const float phase1 = HashToUnit(HashAutoCell(rs, 2u, static_cast<uint32_t>(roadIdx), 0u, 0u)) * 6.2831853f;
            const float phase2 = HashToUnit(HashAutoCell(rs, 3u, static_cast<uint32_t>(roadIdx), 0u, 0u)) * 6.2831853f;
            const float freq1 = 1.0f + HashToUnit(HashAutoCell(rs, 4u, static_cast<uint32_t>(roadIdx), 0u, 0u)) * 1.4f;
            const float freq2 = 2.2f + HashToUnit(HashAutoCell(rs, 5u, static_cast<uint32_t>(roadIdx), 0u, 0u)) * 1.8f;

            RoadPath path;
            path.points.resize(static_cast<size_t>(sampleCount));
            for(int s = 0; s < sampleCount; ++s)
            {
                const float t = static_cast<float>(s) / static_cast<float>(sampleCount - 1);
                const float meander = (std::sin(t * 6.2831853f * freq1 + phase1) * 0.65f +
                    std::sin(t * 6.2831853f * freq2 + phase2) * 0.35f) * aSys.curviness * 0.38f;
                const float across = std::clamp(basePos + meander, 0.05f, 0.95f);
                const float px = alongX ? (t * localWidth) : (across * localWidth);
                const float pz = alongX ? (across * localDepth) : (t * localDepth);
                path.points[static_cast<size_t>(s)] = { px, Height(px, pz) + aSys.heightOffset, pz };
            }

            std::vector<float> smoothed(static_cast<size_t>(sampleCount));
            for(int pass = 0; pass < 3; ++pass)
            {
                for(int s = 0; s < sampleCount; ++s)
                {
                    float sum = 0.0f;
                    int cnt = 0;
                    for(int k = -2; k <= 2; ++k)
                    {
                        const int idx = std::clamp(s + k, 0, sampleCount - 1);
                        sum += path.points[static_cast<size_t>(idx)][1];
                        ++cnt;
                    }
                    smoothed[static_cast<size_t>(s)] = sum / static_cast<float>(cnt);
                }
                for(int s = 0; s < sampleCount; ++s)
                {
                    path.points[static_cast<size_t>(s)][1] = smoothed[static_cast<size_t>(s)];
                }
            }
            paths.push_back(std::move(path));
        }

        auto distanceToRoads = [&](float aX, float aZ, float& outTargetY) -> float
        {
            float bestDist = outerWidth + 1.0f;
            float bestY = 0.0f;
            for(const auto& path : paths)
            {
                for(size_t i = 0; i + 1 < path.points.size(); ++i)
                {
                    const auto& a = path.points[i];
                    const auto& b = path.points[i + 1];
                    const float segX = b[0] - a[0];
                    const float segZ = b[2] - a[2];
                    const float lenSq = segX * segX + segZ * segZ;
                    const float t = lenSq > 1e-6f
                        ? std::clamp(((aX - a[0]) * segX + (aZ - a[2]) * segZ) / lenSq, 0.0f, 1.0f)
                        : 0.0f;
                    const float cx = a[0] + segX * t;
                    const float cz = a[2] + segZ * t;
                    const float d = std::hypot(aX - cx, aZ - cz);
                    if(d < bestDist)
                    {
                        bestDist = d;
                        bestY = std::lerp(a[1], b[1], t);
                    }
                }
            }
            outTargetY = bestY;
            return bestDist;
        };

        auto blendFactor = [&](float aDist) -> float
        {
            if(aDist <= halfWidth)
            {
                return 1.0f;
            }
            if(aSys.blendWidth <= 0.001f || aDist >= outerWidth)
            {
                return 0.0f;
            }
            const float t = 1.0f - (aDist - halfWidth) / aSys.blendWidth;
            return t * t * (3.0f - 2.0f * t);
        };

        const float hCell = HeightCellSize();
        const int hStride = HeightStride();
        const int hW = Width();
        const int hD = Depth();
        for(int z = 0; z <= hD; ++z)
        {
            const float pz = static_cast<float>(z) * hCell;
            for(int x = 0; x <= hW; ++x)
            {
                const float px = static_cast<float>(x) * hCell;
                float targetY = 0.0f;
                const float d = distanceToRoads(px, pz, targetY);
                const float f = blendFactor(d);
                if(f <= 0.0f)
                {
                    continue;
                }
                const int key = z * hStride + x;
                TerrainSample s = Get(x, z);
                if(aRecordBase && roadBaseHeights.find(key) == roadBaseHeights.end())
                {
                    roadBaseHeights.emplace(key, s.height);
                }
                s.height = std::clamp(std::lerp(s.height, targetY, f), -256.0f, 256.0f);
                if(s == TerrainSample{})
                {
                    samples.erase(key);
                }
                else
                {
                    samples[key] = s;
                }
            }
        }

        if(textureListsEnabled && aSys.paintLayer >= 0 && static_cast<size_t>(aSys.paintLayer) < paintTextures.size())
        {
            const float tCell = TextureCellSize();
            const int tStride = TextureStride();
            const int tW = TextureWidth();
            const int tD = TextureDepth();
            auto& paintGrid = PaintSamples();
            for(int z = 0; z <= tD; ++z)
            {
                const float pz = static_cast<float>(z) * tCell;
                for(int x = 0; x <= tW; ++x)
                {
                    const float px = static_cast<float>(x) * tCell;
                    float unusedY = 0.0f;
                    const float d = distanceToRoads(px, pz, unusedY);
                    const float f = blendFactor(d);
                    if(f <= 0.0f)
                    {
                        continue;
                    }
                    const int key = z * tStride + x;
                    TerrainSample s = GetTexture(x, z);
                    if(aRecordBase && roadBasePaint.find(key) == roadBasePaint.end())
                    {
                        roadBasePaint.emplace(key, s.paintWeights);
                    }
                    for(size_t k = 0; k < paintTextures.size(); ++k)
                    {
                        const float targetW = (static_cast<int>(k) == aSys.paintLayer) ? 1.0f : 0.0f;
                        s.paintWeights[k] = std::lerp(s.paintWeights[k], targetW, f);
                    }
                    paintGrid[key] = s;
                }
            }
        }

        if(aSys.clearFoliage)
        {
            plants.erase(std::remove_if(plants.begin(), plants.end(), [&](const TerrainPlant& aPlant)
            {
                if(aPlant.species < 0 || static_cast<size_t>(aPlant.species) >= species.size() || !species[aPlant.species].autoPlace)
                {
                    return false;
                }
                float unusedY = 0.0f;
                const float dist = distanceToRoads(aPlant.x, aPlant.z, unusedY);
                const float noise = (aSys.foliageEdgeNoise > 0.0f)
                    ? ValueNoise2D(aPlant.x * 0.14f, aPlant.z * 0.14f, aSys.seed ^ 0x9E3779B9u) * aSys.foliageEdgeNoise
                    : 0.0f;
                const float edgeDist = (std::max)(halfWidth, halfWidth + aSys.foliageMinDistance + noise);
                if(dist < edgeDist)
                {
                    return true;
                }
                if(aSys.foliageFalloffDistance > 0.0f && dist < edgeDist + aSys.foliageFalloffDistance)
                {
                    float keepT = (dist - edgeDist) / aSys.foliageFalloffDistance;
                    keepT = keepT * keepT * (3.0f - 2.0f * keepT);
                    uint32_t h = aSys.seed ^ 0x85EBCA6Bu;
                    h ^= static_cast<uint32_t>(std::lround(aPlant.x * 100.0f)) * 0x27D4EB2Du;
                    h ^= static_cast<uint32_t>(std::lround(aPlant.z * 100.0f)) * 0x165667B1u;
                    h ^= h >> 15;
                    h *= 0x85EBCA6Bu;
                    h ^= h >> 13;
                    h *= 0xC2B2AE35u;
                    h ^= h >> 16;
                    const float roll = static_cast<float>(h & 0x00FFFFFFu) / static_cast<float>(0x01000000u);
                    return roll > keepT;
                }
                return false;
            }), plants.end());
        }
    }
    void TerrainData::GenerateRoads()
    {
        if(!roads.enabled || !ValidRoads(roads))
        {
            return;
        }
        TerrainRoadSystem temp;
        temp.count = roads.count;
        temp.width = roads.width;
        temp.blendWidth = roads.blendWidth;
        temp.curviness = roads.curviness;
        temp.heightOffset = roads.heightOffset;
        temp.paintLayer = roads.paintLayer;
        temp.clearFoliage = roads.clearFoliage;
        temp.foliageMinDistance = roads.foliageMinDistance;
        temp.foliageEdgeNoise = roads.foliageEdgeNoise;
        temp.foliageFalloffDistance = roads.foliageFalloffDistance;
        temp.seed = roads.seed;
        ApplySingleRoadSystem(temp, false);
        Touch();
    }
    int TerrainData::AddRoadSystem(const TerrainRoadSystem& aSystem)
    {
        if(roadSystems.size() >= static_cast<size_t>(TerrainMaxRoadSystems) || !ValidRoadSystem(aSystem))
        {
            return -1;
        }
        roadSystems.push_back(aSystem);
        ApplySingleRoadSystem(roadSystems.back(), true);
        Touch();
        return static_cast<int>(roadSystems.size() - 1);
    }
    bool TerrainData::RemoveRoadSystem(int aIndex)
    {
        if(aIndex < 0 || static_cast<size_t>(aIndex) >= roadSystems.size())
        {
            return false;
        }
        roadSystems.erase(roadSystems.begin() + aIndex);
        RebuildRoadSystems();
        return true;
    }
    void TerrainData::ClearRoadSystems()
    {
        if(roadSystems.empty() && roadBaseHeights.empty() && roadBasePaint.empty())
        {
            return;
        }
        roadSystems.clear();
        RestoreRoadBase();
        Touch();
        if(std::any_of(species.begin(), species.end(), [](const auto& s) { return s.autoPlace; }))
        {
            RebuildAutoFoliage();
        }
    }
    void TerrainData::RebuildRoadSystems()
    {
        RestoreRoadBase();
        for(const auto& sys : roadSystems)
        {
            ApplySingleRoadSystem(sys, true);
        }
        Touch();
        if(std::any_of(species.begin(), species.end(), [](const auto& s) { return s.autoPlace; }))
        {
            RebuildAutoFoliage();
            for(const auto& sys : roadSystems)
            {
                if(sys.clearFoliage)
                {
                    ApplySingleRoadSystem(sys, false);
                }
            }
        }
    }
    void TerrainData::RestoreObjectBase()
    {
        const int hStride = HeightStride();
        const int hMax = hStride * hStride;
        for(const auto& [key, h] : objectBaseHeights)
        {
            if(key < 0 || key >= hMax)
            {
                continue;
            }
            auto it = samples.find(key);
            if(it != samples.end())
            {
                it->second.height = h;
                if(it->second == TerrainSample{})
                {
                    samples.erase(it);
                }
            }
            else if(h != 0.0f)
            {
                TerrainSample s;
                s.height = h;
                samples.emplace(key, s);
            }
        }
        objectBaseHeights.clear();
    }
    bool TerrainData::ApplyFootprints(const std::vector<TerrainObjectFootprint>& aFootprints)
    {
        const bool hadBackup = !objectBaseHeights.empty();
        if(hadBackup)
        {
            RestoreObjectBase();
        }
        if(aFootprints.empty())
        {
            if(hadBackup)
            {
                Touch();
                if(std::any_of(species.begin(), species.end(), [](const auto& s) { return s.autoPlace; }))
                {
                    RebuildAutoFoliage();
                    for(const auto& sys : roadSystems)
                    {
                        if(sys.clearFoliage)
                        {
                            ApplySingleRoadSystem(sys, false);
                        }
                    }
                }
            }
            return hadBackup;
        }
        const float hCell = HeightCellSize();
        const int hStride = HeightStride();
        const int hW = Width();
        const int hD = Depth();
        bool changed = hadBackup;

        for(const auto& fp : aFootprints)
        {
            const float rightLen = std::hypot(fp.rightX, fp.rightZ);
            const float rx = rightLen > 1e-5f ? (fp.rightX / rightLen) : 1.0f;
            const float rz = rightLen > 1e-5f ? (fp.rightZ / rightLen) : 0.0f;
            const float fx = -rz;
            const float fz = rx;
            const float blend = (std::max)(0.0f, fp.blendRadius);
            const float boundRadius = std::hypot(fp.halfWidth, fp.halfDepth) + blend + hCell;

            const int minX = (std::max)(0, static_cast<int>(std::floor((fp.centerX - boundRadius) / hCell)));
            const int maxX = (std::min)(hW, static_cast<int>(std::ceil((fp.centerX + boundRadius) / hCell)));
            const int minZ = (std::max)(0, static_cast<int>(std::floor((fp.centerZ - boundRadius) / hCell)));
            const int maxZ = (std::min)(hD, static_cast<int>(std::ceil((fp.centerZ + boundRadius) / hCell)));

            for(int z = minZ; z <= maxZ; ++z)
            {
                const float pz = static_cast<float>(z) * hCell;
                for(int x = minX; x <= maxX; ++x)
                {
                    const float px = static_cast<float>(x) * hCell;
                    const float offX = px - fp.centerX;
                    const float offZ = pz - fp.centerZ;
                    const float localU = offX * rx + offZ * rz;
                    const float localV = offX * fx + offZ * fz;
                    const float dx = (std::max)(std::abs(localU) - fp.halfWidth, 0.0f);
                    const float dz = (std::max)(std::abs(localV) - fp.halfDepth, 0.0f);
                    const float dist = std::hypot(dx, dz);

                    float factor = 0.0f;
                    if(dist <= 0.0f)
                    {
                        factor = 1.0f;
                    }
                    else if(blend > 0.001f && dist < blend)
                    {
                        const float t = 1.0f - dist / blend;
                        factor = t * t * (3.0f - 2.0f * t);
                    }
                    if(factor <= 0.0f)
                    {
                        continue;
                    }

                    const int key = z * hStride + x;
                    TerrainSample s = Get(x, z);
                    const float nextH = std::clamp(std::lerp(s.height, fp.targetHeight, factor), -256.0f, 256.0f);
                    if(std::abs(nextH - s.height) > 0.0001f)
                    {
                        objectBaseHeights.emplace(key, s.height);
                        s.height = nextH;
                        if(s == TerrainSample{})
                        {
                            samples.erase(key);
                        }
                        else
                        {
                            samples[key] = s;
                        }
                        changed = true;
                    }
                }
            }
        }

        if(changed)
        {
            Touch();
            if(std::any_of(species.begin(), species.end(), [](const auto& s) { return s.autoPlace; }))
            {
                RebuildAutoFoliage();
                for(const auto& sys : roadSystems)
                {
                    if(sys.clearFoliage)
                    {
                        ApplySingleRoadSystem(sys, false);
                    }
                }
            }
            for(const auto& fp : aFootprints)
            {
                if(!fp.clearFoliage)
                {
                    continue;
                }
                const float rightLen = std::hypot(fp.rightX, fp.rightZ);
                const float rx = rightLen > 1e-5f ? (fp.rightX / rightLen) : 1.0f;
                const float rz = rightLen > 1e-5f ? (fp.rightZ / rightLen) : 0.0f;
                const float fx = -rz;
                const float fz = rx;
                plants.erase(std::remove_if(plants.begin(), plants.end(), [&](const TerrainPlant& aPlant)
                {
                    if(aPlant.species < 0 || static_cast<size_t>(aPlant.species) >= species.size() || !species[aPlant.species].autoPlace)
                    {
                        return false;
                    }
                    const float offX = aPlant.x - fp.centerX;
                    const float offZ = aPlant.z - fp.centerZ;
                    const float localU = offX * rx + offZ * rz;
                    const float localV = offX * fx + offZ * fz;
                    const float dx = (std::max)(std::abs(localU) - fp.halfWidth, 0.0f);
                    const float dz = (std::max)(std::abs(localV) - fp.halfDepth, 0.0f);
                    return std::hypot(dx, dz) < 0.25f;
                }), plants.end());
            }
        }
        return changed;
    }
    namespace
    {
        TerrainSplinePoint EvalCatmullRom(
            const TerrainSplinePoint& p0,
            const TerrainSplinePoint& p1,
            const TerrainSplinePoint& p2,
            const TerrainSplinePoint& p3,
            float t)
        {
            const float t2 = t * t;
            const float t3 = t2 * t;
            auto interp = [&](float a, float b, float c, float d)
            {
                return 0.5f * ((2.0f * b) +
                    (-a + c) * t +
                    (2.0f * a - 5.0f * b + 4.0f * c - d) * t2 +
                    (-a + 3.0f * b - 3.0f * c + d) * t3);
            };
            return {
                interp(p0.x, p1.x, p2.x, p3.x),
                interp(p0.y, p1.y, p2.y, p3.y),
                interp(p0.z, p1.z, p2.z, p3.z)
            };
        }

        float SplineHash2D(int x, int z, uint32_t seed)
        {
            uint32_t h = static_cast<uint32_t>(x) * 374761393u + static_cast<uint32_t>(z) * 668265263u + seed * 1442695041u;
            h = (h ^ (h >> 13)) * 1274126177u;
            h ^= (h >> 16);
            return static_cast<float>(h & 0xFFFFu) / 65535.0f;
        }

        float SplineValueNoise(float x, float z, uint32_t seed)
        {
            const int xi = static_cast<int>(std::floor(x));
            const int zi = static_cast<int>(std::floor(z));
            const float xf = x - static_cast<float>(xi);
            const float zf = z - static_cast<float>(zi);
            const float u = xf * xf * (3.0f - 2.0f * xf);
            const float v = zf * zf * (3.0f - 2.0f * zf);
            const float a = SplineHash2D(xi, zi, seed);
            const float b = SplineHash2D(xi + 1, zi, seed);
            const float c = SplineHash2D(xi, zi + 1, seed);
            const float d = SplineHash2D(xi + 1, zi + 1, seed);
            return std::lerp(std::lerp(a, b, u), std::lerp(c, d, u), v);
        }

        float SplineRidgedFbm(float x, float z, uint32_t seed)
        {
            float sum = 0.0f;
            float amp = 0.55f;
            float freq = 1.0f;
            float weightSum = 0.0f;
            for(int o = 0; o < 4; ++o)
            {
                const float n = SplineValueNoise(x * freq, z * freq, seed + static_cast<uint32_t>(o) * 97u);
                const float ridge = 1.0f - std::abs(n * 2.0f - 1.0f);
                sum += ridge * ridge * amp;
                weightSum += amp;
                freq *= 2.07f;
                amp *= 0.48f;
            }
            return weightSum > 0.0f ? (sum / weightSum) : 0.0f;
        }

        std::vector<TerrainSplinePoint> BuildSplinePolyline(const std::vector<TerrainSplinePoint>& control, int subdivisions = 16, bool closed = false)
        {
            std::vector<TerrainSplinePoint> out;
            if(control.size() < (closed ? 3u : 2u))
            {
                return out;
            }
            const size_t n = control.size();
            const size_t segCount = closed ? n : (n - 1);
            out.reserve(segCount * static_cast<size_t>(subdivisions) + 1);
            for(size_t i = 0; i < segCount; ++i)
            {
                const auto& p0 = closed ? control[(i + n - 1) % n] : control[i == 0 ? 0 : i - 1];
                const auto& p1 = control[i];
                const auto& p2 = closed ? control[(i + 1) % n] : control[i + 1];
                const auto& p3 = closed ? control[(i + 2) % n] : control[(i + 2 < n) ? (i + 2) : (n - 1)];
                const int steps = (i + 1 == segCount) ? subdivisions + 1 : subdivisions;
                for(int s = 0; s < steps; ++s)
                {
                    const float t = static_cast<float>(s) / static_cast<float>(subdivisions);
                    out.push_back(EvalCatmullRom(p0, p1, p2, p3, t));
                }
            }
            if(closed && !out.empty())
            {
                out.back() = out.front();
            }
            return out;
        }

        bool PointInPolygon2D(const std::vector<TerrainSplinePoint>& poly, float px, float pz)
        {
            bool inside = false;
            const size_t n = poly.size();
            if(n < 3)
            {
                return false;
            }
            for(size_t i = 0, j = n - 1; i < n; j = i++)
            {
                const float xi = poly[i].x, zi = poly[i].z;
                const float xj = poly[j].x, zj = poly[j].z;
                const bool intersect = ((zi > pz) != (zj > pz)) &&
                    (px < (xj - xi) * (pz - zi) / ((zj - zi) + 1e-12f) + xi);
                if(intersect)
                {
                    inside = !inside;
                }
            }
            return inside;
        }

        void ClosestPointOnPolyline(
            const std::vector<TerrainSplinePoint>& line,
            float px,
            float pz,
            float& outDist,
            float& outY,
            float& outArcT)
        {
            float bestDistSq = (std::numeric_limits<float>::max)();
            float bestY = 0.0f;
            float bestArc = 0.0f;
            const size_t segs = line.size() - 1;
            for(size_t i = 0; i < segs; ++i)
            {
                const auto& a = line[i];
                const auto& b = line[i + 1];
                const float dx = b.x - a.x;
                const float dz = b.z - a.z;
                const float lenSq = dx * dx + dz * dz;
                float t = 0.0f;
                if(lenSq > 1e-8f)
                {
                    t = std::clamp(((px - a.x) * dx + (pz - a.z) * dz) / lenSq, 0.0f, 1.0f);
                }
                const float cx = a.x + dx * t;
                const float cz = a.z + dz * t;
                const float dSq = (px - cx) * (px - cx) + (pz - cz) * (pz - cz);
                if(dSq < bestDistSq)
                {
                    bestDistSq = dSq;
                    bestY = std::lerp(a.y, b.y, t);
                    bestArc = (static_cast<float>(i) + t) / static_cast<float>(segs);
                }
            }
            outDist = std::sqrt(bestDistSq);
            outY = bestY;
            outArcT = bestArc;
        }
    }
    bool TerrainData::ApplySplines(const std::vector<TerrainSplineData>& aSplines, bool aRefreshFoliage)
    {
        const bool hadBackup = !splineBaseHeights.empty() || !splineBasePaint.empty();
        // 1. Restore previous spline edits first (non-destructive).
        if(!splineBaseHeights.empty())
        {
            for(const auto& [key, oldH] : splineBaseHeights)
            {
                auto it = samples.find(key);
                if(it != samples.end())
                {
                    it->second.height = oldH;
                    if(it->second == TerrainSample{})
                    {
                        samples.erase(it);
                    }
                }
                else if(std::abs(oldH) > 1e-6f)
                {
                    TerrainSample s{};
                    s.height = oldH;
                    samples.emplace(key, s);
                }
            }
            splineBaseHeights.clear();
        }
        if(!splineBasePaint.empty())
        {
            auto& paintMap = PaintSamples();
            for(const auto& [key, oldP] : splineBasePaint)
            {
                auto it = paintMap.find(key);
                if(it != paintMap.end())
                {
                    it->second.paintWeights = oldP;
                    if(it->second == TerrainSample{})
                    {
                        paintMap.erase(it);
                    }
                }
                else if(oldP != std::array<float, TerrainMaxPaintTextures>{})
                {
                    TerrainSample s{};
                    s.paintWeights = oldP;
                    paintMap.emplace(key, s);
                }
            }
            splineBasePaint.clear();
        }

        if(aSplines.empty())
        {
            if(hadBackup)
            {
                Touch();
                if(aRefreshFoliage && std::any_of(species.begin(), species.end(), [](const auto& s) { return s.autoPlace; }))
                {
                    RebuildAutoFoliage();
                }
            }
            return hadBackup;
        }

        const float hCell = HeightCellSize();
        const int hStride = HeightStride();
        const int hW = Width();
        const int hD = Depth();
        const float tCell = TextureCellSize();
        const int tStride = TextureStride();
        const int tW = TextureWidth();
        const int tD = TextureDepth();

        bool changed = hadBackup;
        struct SplineRuntime
        {
            const TerrainSplineData* def = nullptr;
            std::vector<TerrainSplinePoint> line;
            float minX = 0, maxX = 0, minZ = 0, maxZ = 0;
        };
        std::vector<SplineRuntime> built;
        built.reserve(aSplines.size());

        for(const auto& sp : aSplines)
        {
            const bool isClosed = (sp.mode == 3);
            if(sp.points.size() < (isClosed ? 3u : 2u))
            {
                continue;
            }
            SplineRuntime rt;
            rt.def = &sp;
            rt.line = BuildSplinePolyline(sp.points, 16, isClosed);
            if(rt.line.size() < 2)
            {
                continue;
            }
            // If following terrain, sample & lightly smooth ground height along the curve
            // and add the spline's Y coordinate as an elevation offset so dragging points
            // upward still terraforms ramps and elevated roads smoothly.
            if(sp.followTerrain)
            {
                std::vector<float> rawY(rt.line.size(), 0.0f);
                for(size_t i = 0; i < rt.line.size(); ++i)
                {
                    rawY[i] = Height(rt.line[i].x, rt.line[i].z);
                }
                for(size_t i = 0; i < rt.line.size(); ++i)
                {
                    const size_t lo = i > 2 ? i - 2 : 0;
                    const size_t hi = (std::min)(rt.line.size() - 1, i + 2);
                    float sum = 0.0f;
                    int cnt = 0;
                    for(size_t k = lo; k <= hi; ++k)
                    {
                        sum += rawY[k];
                        ++cnt;
                    }
                    rt.line[i].y = (sum / static_cast<float>(cnt)) + rt.line[i].y;
                }
            }
            const float pad = (std::max)(0.5f, sp.width * 0.5f) +
                (sp.mode == 1 ? (std::max)(0.0f, sp.roadFlatMargin) : 0.0f) +
                (std::max)(0.0f, sp.blendWidth);
            rt.minX = rt.maxX = rt.line[0].x;
            rt.minZ = rt.maxZ = rt.line[0].z;
            for(const auto& pt : rt.line)
            {
                rt.minX = (std::min)(rt.minX, pt.x);
                rt.maxX = (std::max)(rt.maxX, pt.x);
                rt.minZ = (std::min)(rt.minZ, pt.z);
                rt.maxZ = (std::max)(rt.maxZ, pt.z);
            }
            rt.minX -= pad;
            rt.maxX += pad;
            rt.minZ -= pad;
            rt.maxZ += pad;
            built.push_back(std::move(rt));
        }

        auto stampHeight = [&](int x, int z, float nextH)
        {
            const int key = z * hStride + x;
            TerrainSample s = Get(x, z);
            const float clamped = std::clamp(nextH, -256.0f, 256.0f);
            if(std::abs(clamped - s.height) > 0.0001f)
            {
                splineBaseHeights.emplace(key, s.height);
                s.height = clamped;
                if(s == TerrainSample{})
                {
                    samples.erase(key);
                }
                else
                {
                    samples[key] = s;
                }
                changed = true;
            }
        };

        auto stampPaint = [&](int tx, int tz, int paintLayer, float alpha)
        {
            if(!textureListsEnabled || paintLayer < 0 || paintLayer >= static_cast<int>(paintTextures.size()) || alpha <= 0.001f)
            {
                return;
            }
            auto& paintMap = PaintSamples();
            const int key = tz * tStride + tx;
            TerrainSample s{};
            auto it = paintMap.find(key);
            if(it != paintMap.end())
            {
                s = it->second;
            }
            splineBasePaint.emplace(key, s.paintWeights);
            float sumOthers = 0.0f;
            for(int k = 0; k < TerrainMaxPaintTextures; ++k)
            {
                if(k == paintLayer)
                {
                    s.paintWeights[k] = std::lerp(s.paintWeights[k], 1.0f, alpha);
                }
                else
                {
                    s.paintWeights[k] = std::lerp(s.paintWeights[k], 0.0f, alpha);
                    sumOthers += s.paintWeights[k];
                }
            }
            const float total = s.paintWeights[paintLayer] + sumOthers;
            if(total > 1.0f)
            {
                for(int k = 0; k < TerrainMaxPaintTextures; ++k)
                {
                    s.paintWeights[k] /= total;
                }
            }
            if(s == TerrainSample{})
            {
                paintMap.erase(key);
            }
            else
            {
                paintMap[key] = s;
            }
            changed = true;
        };

        // 2. Deform heightfield & stamp optional paint layers.
        for(const auto& rt : built)
        {
            const auto& sp = *rt.def;
            const float halfW = (std::max)(0.25f, sp.width * 0.5f);
            const float flatMargin = (sp.mode == 1) ? (std::max)(0.0f, sp.roadFlatMargin) : 0.0f;
            const float flatOuter = halfW + flatMargin;
            const float blendW = (std::max)(0.0f, sp.blendWidth);
            const float outerR = flatOuter + blendW;

            const int x0 = (std::max)(0, static_cast<int>(std::floor(rt.minX / hCell)));
            const int x1 = (std::min)(hW, static_cast<int>(std::ceil(rt.maxX / hCell)));
            const int z0 = (std::max)(0, static_cast<int>(std::floor(rt.minZ / hCell)));
            const int z1 = (std::min)(hD, static_cast<int>(std::ceil(rt.maxZ / hCell)));

            for(int z = z0; z <= z1; ++z)
            {
                const float wz = static_cast<float>(z) * hCell;
                for(int x = x0; x <= x1; ++x)
                {
                    const float wx = static_cast<float>(x) * hCell;
                    float dist = 0.0f, splineY = 0.0f, arcT = 0.0f;
                    ClosestPointOnPolyline(rt.line, wx, wz, dist, splineY, arcT);
                    const bool isLake = (sp.mode == 3);
                    const bool inLake = isLake && PointInPolygon2D(rt.line, wx, wz);
                    if(!inLake && dist >= outerR)
                    {
                        continue;
                    }
                    const float curH = Get(x, z).height;
                    if(isLake)
                    {
                        // Lake Circle: carve smooth basin everywhere inside the closed spline loop.
                        const float bankW = (std::max)(0.5f, sp.width);
                        const float depth = (std::max)(0.1f, sp.lakeDepth);
                        const float slope = (std::max)(0.25f, sp.lakeBankSlope);
                        if(inLake)
                        {
                            const float u = std::clamp(dist / bankW, 0.0f, 1.0f);
                            const float smoothU = u * u * (3.0f - 2.0f * u);
                            const float factor = std::pow(smoothU, slope);
                            const float bedNoise = (SplineValueNoise(wx * 0.25f, wz * 0.25f, 919u) - 0.5f) * 2.0f * sp.lakeBedNoise;
                            const float targetY = (splineY - depth * factor) + bedNoise * factor;
                            if(targetY < curH)
                            {
                                stampHeight(x, z, targetY);
                            }
                        }
                        else if(blendW > 0.001f && dist < blendW)
                        {
                            const float t = 1.0f - dist / blendW;
                            const float rim = t * t * (3.0f - 2.0f * t);
                            if(splineY < curH)
                            {
                                stampHeight(x, z, std::lerp(curH, splineY, rim * 0.55f));
                            }
                        }
                    }
                    else if(sp.mode == 0)
                    {
                        // River: carve smooth channel below ground/spline height.
                        const float slope = (std::max)(0.3f, sp.riverBankSlope);
                        const float depth = (std::max)(0.1f, sp.riverDepth);
                        float factor = 0.0f;
                        if(dist <= halfW)
                        {
                            const float u = dist / halfW;
                            factor = std::pow((std::max)(0.0f, 1.0f - u * u), slope);
                        }
                        else if(blendW > 0.001f)
                        {
                            const float t = 1.0f - (dist - halfW) / blendW;
                            factor = t * t * (3.0f - 2.0f * t) * 0.15f;
                        }
                        const float bedNoise = (SplineValueNoise(wx * 0.35f, wz * 0.35f, 777u) - 0.5f) * 2.0f * sp.riverBedNoise;
                        const float carvedTarget = (splineY - depth * factor) + bedNoise * factor;
                        if(carvedTarget < curH)
                        {
                            stampHeight(x, z, carvedTarget);
                        }
                    }
                    else if(sp.mode == 1)
                    {
                        // Road: keep roadbed + flat side grass margin at road height,
                        // then blend smoothly over blendW with adjustable steepness curve.
                        float factor = 1.0f;
                        if(dist > flatOuter)
                        {
                            if(blendW > 0.001f)
                            {
                                float t = std::clamp(1.0f - (dist - flatOuter) / blendW, 0.0f, 1.0f);
                                t = std::pow(t, (std::max)(0.25f, sp.roadBlendSteepness));
                                factor = t * t * (3.0f - 2.0f * t);
                            }
                            else
                            {
                                factor = 0.0f;
                            }
                        }
                        if(factor > 0.0f)
                        {
                            const float targetY = splineY + sp.roadHeightOffset;
                            stampHeight(x, z, std::lerp(curH, targetY, factor));
                        }
                    }
                    else
                    {
                        // Generated Mountain Range: ridged FBM peaks tapering smoothly at ends & flanks.
                        const float u = std::clamp(dist / (std::max)(outerR, 0.01f), 0.0f, 1.0f);
                        const float sharpness = (std::max)(0.4f, sp.mountainRidgeSharpness);
                        const float flank = std::pow((std::max)(0.0f, 1.0f - u), sharpness);
                        const float endFade = std::clamp(std::min(arcT, 1.0f - arcT) * 7.0f, 0.0f, 1.0f);
                        const float endSmooth = endFade * endFade * (3.0f - 2.0f * endFade);
                        const float ridgeNoise = SplineRidgedFbm(wx * sp.mountainNoiseFrequency, wz * sp.mountainNoiseFrequency, sp.mountainSeed);
                        const float mod = std::lerp(1.0f, 0.30f + ridgeNoise * 1.15f, std::clamp(sp.mountainNoiseStrength, 0.0f, 1.0f));
                        const float deltaH = sp.mountainHeight * flank * endSmooth * mod;
                        if(deltaH > 0.001f)
                        {
                            stampHeight(x, z, curH + deltaH);
                        }
                    }
                }
            }

            // Optional texture paint pass on texture lattice.
            const int paintLayer = (sp.mode == 0) ? sp.riverPaintLayer
                : ((sp.mode == 1) ? sp.roadPaintLayer
                : ((sp.mode == 3) ? sp.lakePaintLayer : sp.mountainPaintLayer));
            if(textureListsEnabled && paintLayer >= 0 && paintLayer < static_cast<int>(paintTextures.size()))
            {
                const int tx0 = (std::max)(0, static_cast<int>(std::floor(rt.minX / tCell)));
                const int tx1 = (std::min)(tW, static_cast<int>(std::ceil(rt.maxX / tCell)));
                const int tz0 = (std::max)(0, static_cast<int>(std::floor(rt.minZ / tCell)));
                const int tz1 = (std::min)(tD, static_cast<int>(std::ceil(rt.maxZ / tCell)));
                for(int tz = tz0; tz <= tz1; ++tz)
                {
                    const float wz = static_cast<float>(tz) * tCell;
                    for(int tx = tx0; tx <= tx1; ++tx)
                    {
                        const float wx = static_cast<float>(tx) * tCell;
                        float dist = 0.0f, splineY = 0.0f, arcT = 0.0f;
                        ClosestPointOnPolyline(rt.line, wx, wz, dist, splineY, arcT);
                        const bool inLake = (sp.mode == 3) && PointInPolygon2D(rt.line, wx, wz);
                        if(!inLake && dist >= outerR)
                        {
                            continue;
                        }
                        float alpha = 0.0f;
                        if(sp.mode == 3)
                        {
                            if(inLake)
                            {
                                alpha = 1.0f;
                            }
                            else if(blendW > 0.001f && dist < blendW)
                            {
                                const float t = 1.0f - dist / (blendW * 0.65f);
                                alpha = std::clamp(t, 0.0f, 1.0f);
                                alpha = alpha * alpha * (3.0f - 2.0f * alpha);
                            }
                        }
                        else if(sp.mode == 2)
                        {
                            const float u = std::clamp(dist / (std::max)(outerR, 0.01f), 0.0f, 1.0f);
                            const float n = SplineValueNoise(wx * 0.25f, wz * 0.25f, sp.mountainSeed + 17u);
                            alpha = std::clamp((1.0f - u) * (0.65f + 0.55f * n), 0.0f, 1.0f);
                        }
                        else if(dist <= halfW)
                        {
                            alpha = 1.0f;
                        }
                        else if(sp.mode == 1)
                        {
                            // Keep paint confined to the roadbed so the flat side margin stays grass.
                            const float edgeFeather = (std::max)(0.25f, tCell * 0.75f);
                            const float t = 1.0f - (dist - halfW) / edgeFeather;
                            alpha = std::clamp(t, 0.0f, 1.0f);
                            alpha = alpha * alpha * (3.0f - 2.0f * alpha);
                        }
                        else if(blendW > 0.001f)
                        {
                            const float t = 1.0f - (dist - halfW) / (blendW * 0.65f);
                            alpha = std::clamp(t, 0.0f, 1.0f);
                            alpha = alpha * alpha * (3.0f - 2.0f * alpha);
                        }
                        stampPaint(tx, tz, paintLayer, alpha);
                    }
                }
            }
        }

        // 3. Refresh auto-placed foliage & clear foliage along splines.
        if(changed)
        {
            Touch();
            if(aRefreshFoliage && std::any_of(species.begin(), species.end(), [](const auto& s) { return s.autoPlace; }))
            {
                RebuildAutoFoliage();
            }
            if(aRefreshFoliage) for(const auto& rt : built)
            {
                const auto& sp = *rt.def;
                if(!sp.clearFoliage)
                {
                    continue;
                }
                const float halfW = (std::max)(0.25f, sp.width * 0.5f);
                const float minDist = (sp.mode == 1) ? (std::max)(0.0f, sp.roadFoliageMinDistance) : 0.25f;
                const float edgeNoise = (sp.mode == 1) ? (std::max)(0.0f, sp.roadFoliageEdgeNoise) : 0.0f;
                const float falloff = (sp.mode == 1) ? (std::max)(0.0f, sp.roadFoliageFalloffDistance) : 0.5f;
                const float maxClear = halfW + minDist + edgeNoise + falloff;

                plants.erase(std::remove_if(plants.begin(), plants.end(), [&](const TerrainPlant& aPlant)
                {
                    if(aPlant.species < 0 || static_cast<size_t>(aPlant.species) >= species.size() || !species[aPlant.species].autoPlace)
                    {
                        return false;
                    }
                    if(aPlant.x < rt.minX - maxClear || aPlant.x > rt.maxX + maxClear ||
                       aPlant.z < rt.minZ - maxClear || aPlant.z > rt.maxZ + maxClear)
                    {
                        return false;
                    }
                    float dist = 0.0f, splineY = 0.0f, arcT = 0.0f;
                    ClosestPointOnPolyline(rt.line, aPlant.x, aPlant.z, dist, splineY, arcT);
                    if(sp.mode == 3 && PointInPolygon2D(rt.line, aPlant.x, aPlant.z))
                    {
                        return true;
                    }
                    const float jitter = edgeNoise * (SplineValueNoise(aPlant.x * 0.35f, aPlant.z * 0.35f, 313u) - 0.5f) * 2.0f;
                    const float edge = (sp.mode == 3) ? 0.5f : (halfW + minDist + jitter);
                    if(dist <= edge)
                    {
                        return true;
                    }
                    if(falloff > 0.01f && dist < edge + falloff)
                    {
                        const float prob = (dist - edge) / falloff;
                        const float keepHash = SplineHash2D(
                            static_cast<int>(std::floor(aPlant.x * 13.0f)),
                            static_cast<int>(std::floor(aPlant.z * 13.0f)),
                            991u);
                        return keepHash > prob;
                    }
                    return false;
                }), plants.end());
            }
        }
        return changed;
    }
    void TerrainData::BakeGeneratedTerrain()
    {
        autoGenerate = false;
        Touch();
    }
    bool TerrainData::ApplyTerrainTemplate(TerrainTemplate aTemplate)
    {
        if(static_cast<int>(aTemplate) < 0 || aTemplate >= TerrainTemplate::Count)
        {
            return false;
        }
        generator = BuildTerrainTemplate(aTemplate, generator.seed);
        const float maxSpan = (std::max)(LocalWidth(), LocalDepth());
        const float sizeRatio = (std::max)(1.0f, maxSpan / 128.0f);
        // Sublinear frequency scaling so larger terrains gain more landforms & mountain ranges instead of stretching a small map.
        const float macroFreqScale = std::clamp(std::pow(sizeRatio, -0.45f), 0.12f, 1.0f);
        const float detailFreqScale = std::clamp(std::pow(sizeRatio, -0.18f), 0.35f, 1.0f);
        const int extraOctaves = std::clamp(static_cast<int>(std::floor(std::log2(sizeRatio) + 0.25f)), 0, 3);
        const float heightBoost = std::clamp(std::pow(sizeRatio, 0.28f), 1.0f, 2.6f);
        const float maxUsefulFreq = 0.28f / (std::max)(0.1f, HeightCellSize());

        generator.baseHeight = std::clamp(generator.baseHeight * heightBoost, -256.0f, 256.0f);
        for(auto& mod : generator.modifiers)
        {
            if(mod.type == TerrainModifierType::FbmNoise ||
               mod.type == TerrainModifierType::RidgedMountains ||
               mod.type == TerrainModifierType::BillowHills)
            {
                const float fScale = (mod.type == TerrainModifierType::FbmNoise) ? macroFreqScale : detailFreqScale;
                mod.frequency = std::clamp(mod.frequency * fScale, 0.0005f, 0.5f);
                mod.strength = std::clamp(mod.strength * heightBoost, -256.0f, 256.0f);
                int oct = std::clamp(mod.octaves + extraOctaves, 1, 8);
                // Cap octaves just below grid Nyquist so coarse large maps never alias into jagged spikes.
                while(oct > 2 && mod.frequency * std::pow(mod.lacunarity, static_cast<float>(oct - 1)) > maxUsefulFreq)
                {
                    --oct;
                }
                mod.octaves = oct;
            }
            else if(mod.type == TerrainModifierType::IslandFalloff ||
                    mod.type == TerrainModifierType::Valley ||
                    mod.type == TerrainModifierType::Caldera ||
                    mod.type == TerrainModifierType::Terrace)
            {
                mod.strength = std::clamp(mod.strength * heightBoost, -256.0f, 256.0f);
            }
            else if(mod.type == TerrainModifierType::FlattenLowlands ||
                    mod.type == TerrainModifierType::Plateau)
            {
                mod.parameterA = std::clamp(mod.parameterA * heightBoost, -256.0f, 256.0f);
                mod.parameterB = std::clamp(mod.parameterB * heightBoost, 0.1f, 64.0f);
            }
        }
        autoGenerate = true;
        GenerateTerrain();
        return true;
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
        if(autoGenerate && b.tool < TerrainTool::Texture)
        {
            return false;
        }
        bool changed=false;
        if (b.tool==TerrainTool::Erase)
        {
            auto n=plants.size();
            plants.erase(std::remove_if(plants.begin(),plants.end(),[&](const auto& p)
            {
                if(p.species>=0 && static_cast<size_t>(p.species)<species.size() && species[p.species].autoPlace)
                {
                    return false;
                }
                return Influence(p.x,p.z,x,z,b)>0.05f;
            }),plants.end());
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
                if(!ValidSpecies(type) || type.autoPlace) return false;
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
            for (int i=0;i<attempts && plants.size()<TerrainMaxPlants;++i)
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
                case TerrainTool::Raise:
                {
                    s.height+=f*b.strength*seconds;
                    break;
                }
                case TerrainTool::Lower:
                {
                    s.height-=f*b.strength*seconds;
                    break;
                }
                case TerrainTool::Flatten:
                {
                    s.height=std::lerp(s.height,b.flattenHeight,a);
                    break;
                }
                case TerrainTool::Smooth:
                {
                    s.height=std::lerp(s.height,(Get(i-1,j).height+Get(i+1,j).height+Get(i,j-1).height+Get(i,j+1).height)*.25f,a);
                    break;
                }
                case TerrainTool::Texture:
                {
                    if(textureListsEnabled)
                    {
                        for(size_t k=0;k<paintTextures.size();++k)
                        {
                            s.paintWeights[k]=std::lerp(s.paintWeights[k],static_cast<int>(k)==b.layer?1.f:0.f,a);
                        }
                    }
                    else
                    {
                        for (int k=0;k<4;++k)
                        {
                            s.weights[k]=std::lerp(s.weights[k],k==std::clamp(b.layer,0,3)?1.f:0.f,a);
                        }
                    }
                    break;
                }
                default:
                {
                    break;
                }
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
        check(water.IsValid());
        check(fog.IsValid());
        auto path=[&](const std::string& p){check(p.empty() || (p.rfind("Assets/",0)==0 && p.find("..")==std::string::npos && p.find('\\')==std::string::npos && p.find(':')==std::string::npos));};
        for(auto& p:layers) path(p);
        for(auto size:layerTileSizes) check(ValidTile(size));
        check(ValidBaseSettings(baseTexture)&&paintTextures.size()<=TerrainMaxPaintTextures);
        for(const auto& texture:paintTextures) check(ValidTexture(texture));
        if(!textureListsEnabled) check(paintTextures.empty()&&baseTexture==TerrainBaseSettings{});
        for(auto& p:plantAssets) path(p);
        for(auto& p:plantTextures) path(p);
        path(brushAsset);
        check(ValidGenerator(generator));
        check(ValidRoads(roads));
        check(roadSystems.size() <= static_cast<size_t>(TerrainMaxRoadSystems));
        for(const auto& sys : roadSystems)
        {
            check(ValidRoadSystem(sys));
        }
        check(plants.size()<=TerrainMaxPlants);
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

    std::vector<float> TerrainData::BuildEarthHeightmap(uint32_t aWidth, uint32_t aHeight)
    {
        const uint32_t w = (std::max)(16u, (std::min)(aWidth, 2048u));
        const uint32_t h = (std::max)(16u, (std::min)(aHeight, 2048u));
        std::vector<float> out(static_cast<size_t>(w) * h, 0.08f);

        struct GeoBlob
        {
            float lon;   // degrees -180..180
            float lat;   // degrees -90..90
            float radX;  // degrees
            float radY;  // degrees
            float angle; // radians
            float amp;   // positive = land/mountain, negative = basin
        };

        // Stylized equirectangular Earth continents + major mountain ranges.
        static constexpr GeoBlob kBlobs[] = {
            // North America
            { -104.0f,  46.0f, 28.0f, 18.0f, -0.25f, 0.42f },
            { -142.0f,  63.0f, 18.0f,  8.0f,  0.10f, 0.36f },
            {  -98.0f,  23.0f, 11.0f,  9.0f, -0.55f, 0.34f },
            { -116.0f,  44.0f,  6.0f, 19.0f, -0.18f, 0.34f }, // Rockies
            {  -82.0f,  37.0f,  6.0f,  8.0f,  0.40f, 0.16f }, // Appalachians
            {  -42.0f,  72.0f, 15.0f, 10.0f,  0.15f, 0.48f }, // Greenland
            // South America
            {  -60.0f, -14.0f, 18.0f, 17.0f,  0.22f, 0.44f },
            {  -66.0f, -38.0f,  9.0f, 17.0f,  0.15f, 0.34f },
            {  -71.0f, -22.0f,  4.5f, 26.0f,  0.08f, 0.42f }, // Andes
            // Europe
            {   14.0f,  50.0f, 18.0f, 10.0f,  0.10f, 0.36f },
            {   -4.0f,  40.0f,  7.5f,  5.5f,  0.00f, 0.30f }, // Iberia
            {   16.0f,  63.0f, 10.0f,  9.0f,  0.45f, 0.32f }, // Scandinavia
            {   -2.5f,  54.0f,  4.5f,  5.0f,  0.15f, 0.24f }, // British Isles
            {   10.5f,  46.5f,  7.5f,  3.2f,  0.08f, 0.28f }, // Alps
            // Africa
            {   14.0f,  17.0f, 26.0f, 16.0f, -0.05f, 0.42f }, // Sahara / North Africa
            {   24.0f,  -6.0f, 15.0f, 18.0f,  0.05f, 0.42f }, // Central & South Africa
            {   38.0f,   8.0f,  7.0f,  8.5f,  0.10f, 0.26f }, // Ethiopian Highlands
            {   46.5f, -19.0f,  4.0f,  7.0f,  0.22f, 0.30f }, // Madagascar
            // Asia
            {   92.0f,  56.0f, 52.0f, 16.0f,  0.04f, 0.42f }, // Siberia / Steppe
            {  102.0f,  34.0f, 28.0f, 16.0f, -0.08f, 0.44f }, // China / East Asia
            {   48.0f,  25.0f, 13.0f, 10.0f, -0.25f, 0.38f }, // Arabia / Middle East
            {   78.0f,  20.0f, 10.0f, 13.0f,  0.02f, 0.38f }, // India
            {   86.0f,  33.0f, 14.0f,  7.0f, -0.10f, 0.56f }, // Himalayas / Tibet
            {  102.0f,  14.0f,  8.0f, 11.0f,  0.15f, 0.28f }, // SE Asia
            {  139.0f,  36.0f,  4.5f,  8.5f,  0.45f, 0.26f }, // Japan
            {  118.0f,  -2.0f, 14.0f,  4.5f, -0.05f, 0.20f }, // Indonesia
            // Australia & New Zealand
            {  134.0f, -25.0f, 19.0f, 12.0f, -0.08f, 0.38f },
            {  172.0f, -41.0f,  4.0f,  6.5f,  0.42f, 0.26f },
            // Antarctica
            {    0.0f, -82.0f, 180.0f, 12.0f, 0.0f, 0.52f },
            // Carve Mediterranean & Gulf of Mexico basins for crisp coastlines
            {   18.0f,  36.0f, 18.0f,  4.8f, -0.05f, -0.34f },
            {  -90.0f,  25.0f,  9.0f,  5.5f,  0.00f, -0.32f },
            {  -84.0f,  59.0f, 10.0f,  7.0f,  0.00f, -0.28f }, // Hudson Bay
        };

        for (uint32_t y = 0; y < h; ++y)
        {
            const float v = (static_cast<float>(y) + 0.5f) / static_cast<float>(h);
            const float lat = 90.0f - v * 180.0f;
            for (uint32_t x = 0; x < w; ++x)
            {
                const float u = (static_cast<float>(x) + 0.5f) / static_cast<float>(w);
                const float lon = u * 360.0f - 180.0f;

                float heightVal = 0.08f;
                for (const auto& b : kBlobs)
                {
                    float dx = lon - b.lon;
                    if (dx > 180.0f) dx -= 360.0f;
                    if (dx < -180.0f) dx += 360.0f;
                    const float dy = lat - b.lat;
                    const float cs = std::cos(b.angle);
                    const float sn = std::sin(b.angle);
                    const float rx = (dx * cs - dy * sn) / b.radX;
                    const float ry = (dx * sn + dy * cs) / b.radY;
                    const float dist2 = rx * rx + ry * ry;
                    if (dist2 < 1.0f)
                    {
                        const float fall = 1.0f - dist2;
                        heightVal += b.amp * fall * fall;
                    }
                }

                // Organic coastline & ridge detail via multi-octave value noise.
                TerrainModifier mod;
                mod.octaves = 5;
                mod.frequency = 0.032f;
                mod.lacunarity = 2.05f;
                mod.gain = 0.48f;
                const float detail = SampleFractalNoise(u * 200.0f, v * 100.0f, mod, 4099u, 0);
                const float landMask = std::clamp((heightVal - 0.16f) * 3.0f, 0.0f, 1.0f);
                heightVal += detail * (0.04f + 0.16f * landMask);
                out[static_cast<size_t>(y) * w + x] = std::clamp(heightVal, 0.0f, 1.0f);
            }
        }
        return out;
    }

    void TerrainData::ComputeAutoChunking(
        float aSizeX,
        uint32_t aSrcWidth,
        uint32_t aSrcHeight,
        int& outChunksX,
        int& outChunksZ,
        float& outCellSize)
    {
        const float safeW = static_cast<float>((std::max)(1u, aSrcWidth));
        const float safeH = static_cast<float>((std::max)(1u, aSrcHeight));
        const float sizeX = std::clamp(aSizeX, 8.0f, 8192.0f);
        const float sizeZ = std::clamp(sizeX * (safeH / safeW), 8.0f, 8192.0f);

        // Aim for ~8 chunks along X, fitting cleanly inside [1..TerrainMaxChunks] and cellSize [0.25..16].
        float cell = std::clamp(sizeX / (static_cast<float>(TerrainCells) * 8.0f), 0.25f, 16.0f);
        int cx = std::clamp(static_cast<int>(std::round(sizeX / (static_cast<float>(TerrainCells) * cell))), 1, TerrainMaxChunks);
        cell = std::clamp(sizeX / (static_cast<float>(TerrainCells) * static_cast<float>(cx)), 0.25f, 16.0f);
        int cz = std::clamp(static_cast<int>(std::round(sizeZ / (static_cast<float>(TerrainCells) * cell))), 1, TerrainMaxChunks);

        outChunksX = cx;
        outChunksZ = cz;
        outCellSize = cell;
    }

    void TerrainData::ImportHeightmap(const TerrainHeightmapImport& anImport)
    {
        if (anImport.width == 0 || anImport.height == 0 ||
            anImport.values.size() < static_cast<size_t>(anImport.width) * anImport.height)
        {
            throw std::runtime_error("Invalid heightmap dimensions or buffer");
        }

        const uint32_t srcW = anImport.width;
        const uint32_t srcH = anImport.height;
        std::vector<float> filtered(anImport.values.begin(),
            anImport.values.begin() + static_cast<ptrdiff_t>(static_cast<size_t>(srcW) * srcH));

        // Optional separable 5-tap Gaussian blur removes 8-bit stair-stepping on low-quality maps.
        if (anImport.autoSmooth)
        {
            const int passes = std::clamp(anImport.smoothPasses, 1, 6);
            static constexpr float kKernel[5] = { 1.0f / 16.0f, 4.0f / 16.0f, 6.0f / 16.0f, 4.0f / 16.0f, 1.0f / 16.0f };
            std::vector<float> temp(filtered.size());
            for (int pass = 0; pass < passes; ++pass)
            {
                for (uint32_t y = 0; y < srcH; ++y)
                {
                    for (uint32_t x = 0; x < srcW; ++x)
                    {
                        float sum = 0.0f;
                        for (int k = -2; k <= 2; ++k)
                        {
                            const int sx = std::clamp(static_cast<int>(x) + k, 0, static_cast<int>(srcW) - 1);
                            sum += filtered[static_cast<size_t>(y) * srcW + sx] * kKernel[k + 2];
                        }
                        temp[static_cast<size_t>(y) * srcW + x] = sum;
                    }
                }
                for (uint32_t y = 0; y < srcH; ++y)
                {
                    for (uint32_t x = 0; x < srcW; ++x)
                    {
                        float sum = 0.0f;
                        for (int k = -2; k <= 2; ++k)
                        {
                            const int sy = std::clamp(static_cast<int>(y) + k, 0, static_cast<int>(srcH) - 1);
                            sum += temp[static_cast<size_t>(sy) * srcW + x] * kKernel[k + 2];
                        }
                        filtered[static_cast<size_t>(y) * srcW + x] = sum;
                    }
                }
            }
        }

        if (anImport.autoChunk)
        {
            ComputeAutoChunking(anImport.sizeX, srcW, srcH, chunksX, chunksZ, cellSize);
        }

        const float minH = std::clamp(anImport.minHeight, -256.0f, 256.0f);
        const float maxH = std::clamp(anImport.maxHeight, -256.0f, 256.0f);
        const float loH = (std::min)(minH, maxH);
        const float hiH = (std::max)(minH, maxH);

        auto sampleSmooth = [&](float u, float v) -> float
        {
            const float fx = std::clamp(u, 0.0f, 1.0f) * static_cast<float>(srcW - 1);
            const float fy = std::clamp(v, 0.0f, 1.0f) * static_cast<float>(srcH - 1);
            const int x0 = static_cast<int>(std::floor(fx));
            const int y0 = static_cast<int>(std::floor(fy));
            const int x1 = (std::min)(x0 + 1, static_cast<int>(srcW) - 1);
            const int y1 = (std::min)(y0 + 1, static_cast<int>(srcH) - 1);
            float tx = fx - static_cast<float>(x0);
            float ty = fy - static_cast<float>(y0);
            if (anImport.autoSmooth)
            {
                // Hermite smoothstep interpolation avoids sharp linear creases when upscaling.
                tx = tx * tx * (3.0f - 2.0f * tx);
                ty = ty * ty * (3.0f - 2.0f * ty);
            }
            const float v00 = filtered[static_cast<size_t>(y0) * srcW + x0];
            const float v10 = filtered[static_cast<size_t>(y0) * srcW + x1];
            const float v01 = filtered[static_cast<size_t>(y1) * srcW + x0];
            const float v11 = filtered[static_cast<size_t>(y1) * srcW + x1];
            return std::lerp(std::lerp(v00, v10, tx), std::lerp(v01, v11, tx), ty);
        };

        autoGenerate = false;
        roadBaseHeights.clear();
        roadBasePaint.clear();
        objectBaseHeights.clear();
        samples.clear();

        const int hW = Width();
        const int hD = Depth();
        const int hStride = HeightStride();
        for (int z = 0; z <= hD; ++z)
        {
            const float rawV = (hD > 0) ? (static_cast<float>(z) / static_cast<float>(hD)) : 0.0f;
            const float v = anImport.flipY ? (1.0f - rawV) : rawV;
            for (int x = 0; x <= hW; ++x)
            {
                const float rawU = (hW > 0) ? (static_cast<float>(x) / static_cast<float>(hW)) : 0.0f;
                const float u = anImport.flipX ? (1.0f - rawU) : rawU;
                const float norm = std::clamp(sampleSmooth(u, v), 0.0f, 1.0f);
                const float hVal = std::clamp(std::lerp(loH, hiH, norm), -256.0f, 256.0f);
                if (std::abs(hVal) > 1e-4f)
                {
                    TerrainSample s;
                    s.height = hVal;
                    samples.emplace(z * hStride + x, s);
                }
            }
        }

        // Rebuild auto-placed foliage on the imported terrain.
        if (std::any_of(species.begin(), species.end(), [](const auto& s) { return s.autoPlace; }))
        {
            RebuildAutoFoliage();
            for (const auto& sys : roadSystems)
            {
                if (sys.clearFoliage)
                {
                    ApplySingleRoadSystem(sys, false);
                }
            }
        }
        Touch();
    }
}
