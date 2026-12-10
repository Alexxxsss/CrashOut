#include "TestSupport.h"
#include "Terrain/TerrainData.h"
#include "Terrain/TerrainSerialization.h"
#include <iostream>
#include <numeric>
#include <cmath>

using namespace CrashOut;
int main()
{
    try
    {
        // All boundary edges remain unit-length at every LOD; all internal
        // edges have two incident triangles and the winding is consistent.
        size_t lastTriangles=100000;
        for(int step:{1,2,4,8})
        {
            auto topology=BuildTerrainTopology(step);
            CHECK(topology.indices.size()%3==0);
            CHECK(topology.indices.size()/3<lastTriangles);
            lastTriangles=topology.indices.size()/3;
            std::map<std::pair<uint32_t,uint32_t>,int> edges;
            for(size_t i=0;i<topology.indices.size();i+=3)
            {
                auto a=topology.indices[i],b=topology.indices[i+1],c=topology.indices[i+2];
                auto p=topology.points[a],q=topology.points[b],r=topology.points[c];
                CHECK((q[1]-p[1])*(r[0]-p[0])-(q[0]-p[0])*(r[1]-p[1])>0);
                for(auto edge:{std::pair{a,b},std::pair{b,c},std::pair{c,a}})
                {
                    if(edge.first>edge.second) std::swap(edge.first,edge.second);
                    ++edges[edge];
                }
            }
            int boundary=0;
            for(auto& [edge,count]:edges)
                if(count==1)
                {
                    auto p=topology.points[edge.first],q=topology.points[edge.second];
                    CHECK(std::abs(p[0]-q[0])+std::abs(p[1]-q[1])==1);
                    CHECK((p[0]==q[0]&&(p[0]==0||p[0]==TerrainCells)) || (p[1]==q[1]&&(p[1]==0||p[1]==TerrainCells)));
                    ++boundary;
                }
                else CHECK(count==2);
            CHECK(boundary==4*TerrainCells);
        }
        TerrainData t;
        t.chunksX=8; t.chunksZ=8; t.loadRadius=0;
        CHECK(t.ShouldLoad(0,0,10,10,false));
        CHECK(!t.ShouldLoad(1,0,10,10,false));
        CHECK(t.ShouldLoad(1,0,20,10,true)); // unload hysteresis
        CHECK(!t.ShouldLoad(1,0,10,10,true));
        t.autoStreaming=false;
        CHECK(t.ShouldLoad(7,7,-500,-500,false));
        CHECK(t.LodStep(0,0,16,16)==1);
        CHECK(t.LodStep(7,7,0,0)==8);
        t.lodEnabled=false;
        CHECK(t.LodStep(7,7,0,0)==1);

        TerrainBrush b; b.radius=5; b.strength=10;
        CHECK(t.Paint(32,32,b,.5f,1));
        CHECK(std::abs(t.Get(32,32).height-5)<.001f);
        CHECK(t.Get(20,20).height==0);
        CHECK(t.ChunkVersion(0,0)>0 && t.ChunkVersion(1,0)>0);
        CHECK(t.ChunkVersion(0,1)>0 && t.ChunkVersion(1,1)>0);
        CHECK(t.ChunkVersion(3,3)==0);
        CHECK(std::abs(t.Height(32,32)-5)<.001f);
        b.tool=TerrainTool::Lower;
        CHECK(t.Paint(32,32,b,.1f,2));
        CHECK(std::abs(t.Get(32,32).height-4)<.001f);
        b.tool=TerrainTool::Smooth;
        CHECK(t.Paint(32,32,b,.1f,2));
        CHECK(t.Get(32,32).height<4);
        b.tool=TerrainTool::Flatten; b.flattenHeight=7;
        CHECK(t.Paint(32,32,b,.1f,3)); CHECK(t.Get(32,32).height==7);
        b.tool=TerrainTool::Texture; b.layer=2;
        CHECK(t.Paint(32,32,b,.05f,4));
        auto w=t.Get(32,32).weights;
        CHECK(std::abs(w[0]-.5f)<.001f && std::abs(w[2]-.5f)<.001f);
        CHECK(std::abs(std::accumulate(w.begin(),w.end(),0.f)-1)<.001f);
        TerrainBrushMask mask{2,2,{0,0,0,0}};
        CHECK(mask.Sample(.5f,.5f)==0);
        b.mask=&mask; b.tool=TerrainTool::Raise;
        CHECK(!t.Paint(32,32,b,.1f,5));
        mask.values={0,1,1,0}; CHECK(std::abs(mask.Sample(.5f,.5f)-.5f)<.001f);
        b.mask=nullptr;
        for(int i=0;i<3;++i)
        {
            t.plantAssets[i]=i==1?"Assets/Grass.png":"Assets/Tree.obj";
            b.tool=TerrainTool(int(TerrainTool::FoliageMesh)+i);
            b.radius=15; b.strength=30; b.spacing=.5f;
            CHECK(t.Paint(60,60,b,.5f,10+i));
        }
        CHECK(!t.plants.empty() && t.species.size()==3);
        t.plantAssets[2]="Assets/OtherTree.obj"; b.tool=TerrainTool::Tree;
        b.minPlantScale=2.5f; b.maxPlantScale=3.5f;
        CHECK(t.Paint(90,90,b,.5f,20));
        CHECK(t.species.size()==4 && t.species[2].asset=="Assets/Tree.obj");
        CHECK(t.species[3].asset=="Assets/OtherTree.obj");
        for(auto& p:t.plants)
        {
            CHECK(t.InBounds(p.x,p.z));
            if(p.species==3) CHECK(p.scale>=2.5f && p.scale<=3.5f);
            else CHECK(p.scale>=.8f && p.scale<=1.2f);
        }
        b.minPlantScale=4; b.maxPlantScale=3;
        CHECK(!t.Paint(90,90,b,.5f,20));
        t.textureTiling=3.75f;
        t.brushAsset="Assets/Brush.png";
        const auto encoded=EncodeTerrain(t);
        const auto restored=DecodeTerrain(nlohmann::json::parse(encoded.dump()));
        CHECK(restored.textureTiling==3.75f && restored.brushAsset==t.brushAsset);
        CHECK(restored.plants.size()==t.plants.size() && restored.species==t.species);
        CHECK(restored.Get(32,32).weights==t.Get(32,32).weights);
        CHECK(restored.Get(32,32).height==t.Get(32,32).height);
        CHECK(restored.chunkVersions.empty());
        CHECK(EncodeTerrain(restored)==encoded);
        CHECK(DecodeTerrain(nlohmann::json::object()).textureTiling==8);
        auto invalidJson=encoded; invalidJson["texture_tiling"]=0;
        bool invalidScale=false;
        try { DecodeTerrain(invalidJson); } catch(const std::exception&) {invalidScale=true;}
        CHECK(invalidScale);
        b.tool=TerrainTool::Erase; b.radius=50;
        CHECK(t.Paint(60,60,b,.1f,15));
        CHECK(t.Paint(90,90,b,.1f,16));
        CHECK(t.plants.empty());
        t.Validate();
        // Streaming never mutates the sparse authored data.
        auto count=t.samples.size(); t.autoStreaming=true;
        CHECK(!t.ShouldLoad(0,0,10000,10000,true));
        CHECK(t.samples.size()==count && t.Get(32,32).height==7);
        TerrainData invalid=t; invalid.layers[0]="../evil.png";
        bool rejected=false; try{invalid.Validate();}catch(const std::exception&){rejected=true;}
        CHECK(rejected);
        std::cout << "Terrain data tests passed\n";
        return 0;
    }
    catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
