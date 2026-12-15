#pragma once
#include "TerrainData.h"

namespace CrashOut
{
    // One temporary, dense sampling lattice per affected resident chunk.
    // Thousands of plants can share its samples instead of issuing dozens of
    // sparse-map lookups each. The two-cell height halo also supports mesh
    // alignment, shared-edge normals and interpolation across chunk borders.
    class TerrainFoliageSampler
    {
    public:
        TerrainFoliageSampler(const TerrainData& terrain,int cx,int cz,
                              const std::vector<uint8_t>* baseSlots=nullptr)
            : t(terrain),cx(cx),cz(cz),baseSlots(baseSlots),
              hOriginX(cx*t.heightResolution-2),hOriginZ(cz*t.heightResolution-2),
              hSide(t.heightResolution+5),nSide(t.heightResolution+3),
              texSide(t.textureResolution+1) {}

        float HeightSpacing() const { return t.HeightCellSize(); }

        float Height(float x,float z)
        {
            const float ox=x,oz=z;
            x=std::clamp(x/t.HeightCellSize(),0.f,float(t.Width()));
            z=std::clamp(z/t.HeightCellSize(),0.f,float(t.Depth()));
            const int a=int(x),b=int(z); const float u=x-a,v=z-b;
            if(a<hOriginX || b<hOriginZ || a+1>=hOriginX+hSide || b+1>=hOriginZ+hSide)
                return t.Height(ox,oz);
            EnsureHeights();
            const float h=HeightAt(a,b),h1=HeightAt(a+1,b),h2=HeightAt(a,b+1),h3=HeightAt(a+1,b+1);
            return u+v<=1 ? h+u*(h1-h)+v*(h2-h) : h3+(1-u)*(h2-h3)+(1-v)*(h1-h3);
        }

        std::array<float,3> GroundNormal(float x,float z)
        {
            const float ox=x,oz=z;
            x=std::clamp(x/t.HeightCellSize(),0.f,float(t.Width()));
            z=std::clamp(z/t.HeightCellSize(),0.f,float(t.Depth()));
            const int a=int(x),b=int(z); const float u=x-a,v=z-b;
            const int ax=a-hOriginX-1,bz=b-hOriginZ-1;
            if(ax<0 || bz<0 || ax+1>=nSide || bz+1>=nSide) return t.GroundNormal(ox,oz);
            EnsureNormals();
            const auto* src=normals.data();
            const auto& n00=src[size_t(bz)*nSide+ax];
            const auto& n10=src[size_t(bz)*nSide+ax+1];
            const auto& n01=src[size_t(bz+1)*nSide+ax];
            const auto& n11=src[size_t(bz+1)*nSide+ax+1];
            std::array<float,3> normal{};
            for(int i=0;i<3;++i)
                normal[i]=u+v<=1 ? n00[i]*(1-u-v)+n10[i]*u+n01[i]*v :
                    n11[i]*(u+v-1)+n01[i]*(1-u)+n10[i]*(1-v);
            const float length=std::hypot(normal[0],normal[1],normal[2]);
            for(auto& component:normal) component/=length;
            return normal;
        }

        TerrainGroundWeights SurfaceWeights(float x,float z)
        {
            const float ox=x,oz=z;
            x=std::clamp(x/t.TextureCellSize(),0.f,float(t.TextureWidth()));
            z=std::clamp(z/t.TextureCellSize(),0.f,float(t.TextureDepth()));
            const int a=int(x),b=int(z); const float u=x-a,v=z-b;
            const int ax=a-cx*t.textureResolution,bz=b-cz*t.textureResolution;
            if(ax<0 || bz<0 || ax>=texSide || bz>=texSide ||
                (ax==texSide-1 && u>0 && a<t.TextureWidth()) ||
                (bz==texSide-1 && v>0 && b<t.TextureDepth()))
                return t.SurfaceWeights(ox,oz);
            if(surface.empty())
                t.BuildSurfaceRegion(cx,cz,{0,0,texSide,texSide},surface,baseSlots);
            const int nextX=(std::min)(ax+1,texSide-1),nextZ=(std::min)(bz+1,texSide-1);
            const size_t a00=size_t(bz)*texSide+ax,a10=size_t(bz)*texSide+nextX;
            const size_t a01=size_t(nextZ)*texSide+ax,a11=size_t(nextZ)*texSide+nextX;
            const size_t area=size_t(texSide)*texSide;
            TerrainGroundWeights out{};
            auto* dst=out.data();
            const auto* src=surface.data();
            for(int group=0;group<TerrainGroundWeightGroups;++group)
            {
                const auto* layer=src+size_t(group)*area;
                const auto* w00=layer[a00].data(); const auto* w10=layer[a10].data();
                const auto* w01=layer[a01].data(); const auto* w11=layer[a11].data();
                for(int i=0;i<4;++i)
                    dst[group*4+i]=std::lerp(std::lerp(w00[i],w10[i],u),std::lerp(w01[i],w11[i],u),v);
            }
            return out;
        }

    private:
        const TerrainData& t;
        int cx,cz;
        const std::vector<uint8_t>* baseSlots;
        int hOriginX,hOriginZ,hSide,nSide,texSide;
        std::vector<float> heights;
        std::vector<std::array<float,3>> normals;
        std::vector<std::array<float,4>> surface;

        float HeightAt(int x,int z) const
        { return heights.data()[size_t(z-hOriginZ)*hSide+(x-hOriginX)]; }

        void EnsureHeights()
        {
            if(!heights.empty()) return;
            heights.resize(size_t(hSide)*hSide);
            auto* dst=heights.data();
            for(int z=0;z<hSide;++z) for(int x=0;x<hSide;++x)
                dst[size_t(z)*hSide+x]=t.Get(hOriginX+x,hOriginZ+z).height;
        }

        void EnsureNormals()
        {
            if(!normals.empty()) return;
            EnsureHeights();
            normals.resize(size_t(nSide)*nSide);
            auto* dst=normals.data();
            const float ny=2*t.HeightCellSize();
            for(int z=0;z<nSide;++z) for(int x=0;x<nSide;++x)
            {
                // GroundNormalAt clamps the vertex before taking differences.
                const int gx=std::clamp(hOriginX+1+x,0,t.Width());
                const int gz=std::clamp(hOriginZ+1+z,0,t.Depth());
                const float nx=HeightAt(gx-1,gz)-HeightAt(gx+1,gz);
                const float nz=HeightAt(gx,gz-1)-HeightAt(gx,gz+1);
                const float length=std::hypot(nx,ny,nz);
                dst[size_t(z)*nSide+x]={nx/length,ny/length,nz/length};
            }
        }
    };
}
