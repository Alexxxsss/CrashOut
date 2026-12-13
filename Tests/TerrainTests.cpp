#include "TestSupport.h"
#include "Terrain/TerrainData.h"
#include "Terrain/TerrainSerialization.h"
#include "Renderer/ShadowCoverage.h"
#include <limits>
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
        const auto initialPlacementRevision=t.placementRevision;
        for(int i=0;i<3;++i)
        {
            t.plantAssets[i]=i==1?"Assets/Grass.png":"Assets/Tree.obj";
            b.tool=TerrainTool(int(TerrainTool::FoliageMesh)+i);
            b.radius=15; b.strength=30; b.spacing=.5f;
            CHECK(t.Paint(60,60,b,.5f,10+i));
        }
        CHECK(!t.plants.empty() && t.species.size()==3);
        CHECK(t.placementRevision==initialPlacementRevision+3);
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
        t.foliageDistance=75; t.treeDistance=0;
        t.brushAsset="Assets/Brush.png";
        const auto encoded=EncodeTerrain(t);
        const auto restored=DecodeTerrain(nlohmann::json::parse(encoded.dump()));
        CHECK(restored.textureTiling==3.75f && restored.brushAsset==t.brushAsset);
        CHECK(restored.foliageDistance==75 && restored.treeDistance==0);
        auto defaults=encoded; defaults.erase("foliage_distance"); defaults.erase("tree_distance");
        const auto oldTerrain=DecodeTerrain(defaults);
        CHECK(oldTerrain.foliageDistance==60 && oldTerrain.treeDistance==150);
        auto invalidDistance=encoded; invalidDistance["foliage_distance"]=-1;
        bool rejectedDistance=false;
        try { DecodeTerrain(invalidDistance); } catch(const std::exception&) {rejectedDistance=true;}
        CHECK(rejectedDistance);
        CHECK(restored.plants.size()==t.plants.size() && restored.species==t.species);
        CHECK(restored.Get(32,32).weights==t.Get(32,32).weights);
        CHECK(restored.Get(32,32).height==t.Get(32,32).height);
        CHECK(restored.chunkVersions.empty());
        CHECK(restored.placementRevision==1); // cache stamps are transient
        CHECK(EncodeTerrain(restored)==encoded);
        CHECK(DecodeTerrain(nlohmann::json::object()).textureTiling==8);
        auto invalidJson=encoded; invalidJson["texture_tiling"]=0;
        bool invalidScale=false;
        try { DecodeTerrain(invalidJson); } catch(const std::exception&) {invalidScale=true;}
        CHECK(invalidScale);
        b.tool=TerrainTool::Erase; b.radius=50;
        const auto beforeErase=t.placementRevision;
        CHECK(t.Paint(60,60,b,.1f,15));
        CHECK(t.placementRevision==beforeErase+1);
        CHECK(t.Paint(90,90,b,.1f,16));
        CHECK(t.plants.empty());
        t.Validate();
        // Slope-aligned foliage samples height a cell away, whose bilinear
        // neighbor can cross the boundary. Dirty the wider two-cell halo.
        TerrainData haloTerrain;
        TerrainBrush edgeBrush; edgeBrush.radius=.4f; edgeBrush.strength=5;
        auto edgeStamp=haloTerrain.ChunkVersion(1,0);
        const auto edgePlacement=haloTerrain.placementRevision;
        CHECK(haloTerrain.Paint(30,8,edgeBrush,.5f,1));
        CHECK(haloTerrain.ChunkVersion(1,0)>edgeStamp);
        CHECK(haloTerrain.placementRevision==edgePlacement);
        // Streaming never mutates the sparse authored data.
        auto count=t.samples.size(); t.autoStreaming=true;
        CHECK(!t.ShouldLoad(0,0,10000,10000,true));
        CHECK(t.samples.size()==count && t.Get(32,32).height==7);
        TerrainData invalid=t; invalid.layers[0]="../evil.png";
        bool rejected=false; try{invalid.Validate();}catch(const std::exception&){rejected=true;}
        CHECK(rejected);
        // Independent terrain-local tile sizes, including legacy repeats migration.
        TerrainData lists;
        lists.cellSize=2; lists.textureTiling=4;
        CHECK(lists.TileSize(0)[0]==16 && lists.TileSize(0)[1]==16);
        lists.layerTileSizes[1]={3.5f,7.f};
        CHECK(lists.TileSize(1)[0]==3.5f && lists.TileSize(1)[1]==7.f);
        CHECK(lists.TileSize(0)[0]==16);
        TerrainPlantSpecies card{1,"Assets/Grass.png",{}};
        card.name="Grass"; card.billboard=true; card.crossPlanes=false;
        card.randomRotation=false; card.color={.2f,.7f,.4f}; card.groundBlend=.6f;
        card.alphaCutoff=.3f; card.minScale=2; card.maxScale=3; card.spacing=.1f;
        int grass=lists.AddSpecies(card);
        int fern=lists.AddSpecies(card); // same asset is allowed in multiple independently editable entries
        TerrainPlantSpecies tree{2,"Assets/Tree.obj",{}};
        tree.castShadows=false; tree.width=2; tree.height=3;
        int oak=lists.AddSpecies(tree);
        TerrainPlantSpecies mesh{0,"Assets/Fern.obj",{}};
        mesh.alignToGround=true;
        int meshIndex=lists.AddSpecies(mesh);
        CHECK(grass==0 && fern==1 && oak==2 && meshIndex==3);
        TerrainBrush scatter; scatter.radius=12; scatter.strength=30;
        scatter.tool=TerrainTool::FoliageTexture; scatter.species=grass;
        CHECK(lists.Paint(24,24,scatter,.5f,42));
        scatter.species=fern; CHECK(lists.Paint(24,24,scatter,.5f,43));
        scatter.species=oak; CHECK(!lists.Paint(24,24,scatter,.5f,44)); // type mismatch
        scatter.tool=TerrainTool::Tree; CHECK(lists.Paint(40,40,scatter,.5f,45));
        auto beforeEdit=lists.plants.size();
        auto changedCard=card; changedCard.name="Edited grass"; changedCard.minScale=4; changedCard.maxScale=5;
        CHECK(lists.EditSpecies(grass,changedCard));
        CHECK(lists.plants.size()==beforeEdit);
        for(auto& plant:lists.plants)
        {
            if(plant.species==grass) CHECK(plant.scale>=4 && plant.scale<=5);
            if(plant.species==fern) CHECK(plant.scale>=2 && plant.scale<=3);
        }
        auto restoredLists=DecodeTerrain(EncodeTerrain(lists));
        CHECK(restoredLists.species==lists.species && restoredLists.layerTileSizes==lists.layerTileSizes);
        CHECK(restoredLists.plants.size()==beforeEdit);
        auto countGrass=std::count_if(lists.plants.begin(),lists.plants.end(),[&](const auto& p){return p.species==grass;});
        CHECK(restoredLists.RemoveSpecies(grass));
        CHECK(restoredLists.plants.size()==beforeEdit-countGrass && restoredLists.species.size()==3);
        CHECK(restoredLists.species[0]==card && restoredLists.species[1]==tree && restoredLists.species[2]==mesh);
        for(auto& plant:restoredLists.plants) CHECK(plant.kind==restoredLists.species[plant.species].kind);
        CHECK(DecodeTerrain(EncodeTerrain(restoredLists)).species.size()==3);
        CHECK(restoredLists.RemoveSpecies(2)); // unpainted entry
        CHECK(restoredLists.plants.size()==beforeEdit-countGrass);
        auto legacy=EncodeTerrain(lists);
        legacy.erase("layer_tile_sizes");
        legacy["plant_assets"][0]="Assets/OldMesh.obj";
        auto migrated=DecodeTerrain(legacy);
        CHECK(migrated.species.size()==5 && migrated.plantAssets[0].empty());
        CHECK(migrated.TileSize(1)[0]==16 && migrated.TileSize(1)[1]==16);
        CHECK(migrated.RemoveSpecies(4));
        CHECK(DecodeTerrain(EncodeTerrain(migrated)).species.size()==4);
        auto badTile=EncodeTerrain(lists); badTile["layer_tile_sizes"][1]={-1,2};
        bool rejectedTile=false; try{DecodeTerrain(badTile);}catch(const std::exception&){rejectedTile=true;}
        CHECK(rejectedTile);
        lists.samples[0].weights={0,1,0,0};
        auto ground=lists.GroundWeights(1,1);
        CHECK(std::abs(ground[1]-.25f)<.001f);
        // A terrain-local wind field is deterministic at a given time, coherent
        // across nearby plants, and independent of placement/streaming order.
        TerrainWind wind;
        wind.direction=73; wind.strength=.32f; wind.speed=1.6f; wind.gust=.8f;
        const auto v=wind.Sample(31,35,3.5,1);
        const auto again=wind.Sample(31,35,3.5,1);
        CHECK(v==again);
        CHECK(std::hypot(v[0],v[1])>0);
        const auto twice=wind.Sample(31,35,3.5,2);
        CHECK(std::abs(twice[0]-2*v[0])<.00001f && std::abs(twice[1]-2*v[1])<.00001f);
        const auto zero=wind.Sample(31,35,3.5,0);
        CHECK(zero[0]==0 && zero[1]==0);
        const auto later=wind.Sample(31,35,4.5,1);
        CHECK(v!=later);
        auto neighbor=wind.Sample(31.1f,35,3.5,1);
        CHECK(std::hypot(neighbor[0]-v[0],neighbor[1]-v[1])<.02f);
        wind.enabled=false;
        auto stopped=wind.Sample(31,35,3.5,1);
        CHECK(stopped[0]==0 && stopped[1]==0);
        wind.enabled=true;
        wind.speed=0;
        CHECK(wind.Sample(31,35,3.5,1)==wind.Sample(31,35,8,1));
        wind.speed=1.6f;
        lists.wind=wind;
        lists.species[0].windInfluence=1.7f;
        lists.species[2].windInfluence=.1f;
        const auto windSave=EncodeTerrain(lists);
        const auto windLoad=DecodeTerrain(windSave);
        CHECK(windLoad.wind==wind && windLoad.species==lists.species);
        auto oldWindSave=windSave; oldWindSave.erase("wind");
        for(auto& sp:oldWindSave["species"]) sp.erase("wind_influence");
        CHECK(DecodeTerrain(oldWindSave).wind==TerrainWind{});
        CHECK(DecodeTerrain(oldWindSave).species[0].windInfluence==.5f);
        auto badWind=windSave; badWind["wind"]["strength"]=-1;
        bool rejectedWind=false; try{DecodeTerrain(badWind);}catch(const std::exception&){rejectedWind=true;}
        CHECK(rejectedWind);
        auto invalidSpecies=lists.species[0]; invalidSpecies.windInfluence=3;
        CHECK(!lists.EditSpecies(0,invalidSpecies));
        // A translated light-space camera slice fits equally far from origin.
        const auto axis=FitShadowAxis(-70,100,90,4096);
        const auto moved=FitShadowAxis(9930,10100,90,4096);
        CHECK(axis.span==moved.span);
        CHECK(std::abs((moved.center-axis.center)-10000)<axis.span/4096);
        CHECK(moved.Overlaps(10090,0));
        CHECK(moved.Overlaps(moved.center+moved.span*.5f+2,3));
        CHECK(!moved.Overlaps(moved.center+moved.span*.5f+5,3));
        CHECK((moved.center-moved.span*.5f)<9930 && (moved.center+moved.span*.5f)>10100);
        const float noTerrain=std::numeric_limits<float>::infinity();
        CHECK(ShadowViewDistance(256,.1f,50000,noTerrain)==256);
        CHECK(ShadowViewDistance(256,.1f,100,noTerrain)==100);
        CHECK(ShadowViewDistance(256,.1f,50000,500)==628);
        CHECK(ShadowViewDistance(256,.1f,600,500)==600);
        std::cout << "Terrain data tests passed\n";
        return 0;
    }
    catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
