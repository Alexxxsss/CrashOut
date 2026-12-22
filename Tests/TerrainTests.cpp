#include "TestSupport.h"
#include "Terrain/TerrainData.h"
#include "Terrain/TerrainFoliageSampling.h"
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
        for(int cells:TerrainResolutionOptions)
        {
            size_t lastTriangles=100000;
            for(int step:{1,2,4,8})
            {
                auto topology=BuildTerrainTopology(step,cells);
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
                        CHECK((p[0]==q[0]&&(p[0]==0||p[0]==cells)) || (p[1]==q[1]&&(p[1]==0||p[1]==cells)));
                        ++boundary;
                    }
                    else CHECK(count==2);
                CHECK(boundary==4*cells);
            }
        }
        // Triplanar terrain and foliage use the same smooth, terrain-local
        // normal on the heightfield, including chunk boundaries.
        TerrainData projection;
        auto flat=projection.GroundNormal(15.25f,22.75f);
        CHECK(flat[0]==0 && flat[1]==1 && flat[2]==0);
        projection.cellSize=2;
        for(int z=29;z<=35;++z) for(int x=29;x<=35;++x)
            projection.samples[z*TerrainStride+x].height=6.f*(x-32)+2.f*(z-32);
        const auto vertexNormal=projection.GroundNormalAt(32,32);
        const auto groundNormal=projection.GroundNormal(64.5f,65.5f);
        // dx=3 and dz=1 in terrain units: dominant horizontal normal
        // component selects a side projection on this steep hillside.
        const float length=std::sqrt(11.f);
        CHECK(std::abs(vertexNormal[0]+3/length)<1e-5f);
        CHECK(std::abs(vertexNormal[1]-1/length)<1e-5f);
        CHECK(std::abs(vertexNormal[2]+1/length)<1e-5f);
        for(int i=0;i<3;++i) CHECK(std::abs(groundNormal[i]-vertexNormal[i])<1e-5f);
        const auto sharedEdge=projection.GroundNormal(64,64);
        for(int i=0;i<3;++i) CHECK(std::abs(sharedEdge[i]-vertexNormal[i])<1e-5f);
        auto boundary=projection.GroundNormal(projection.LocalWidth(),projection.LocalDepth());
        CHECK(std::abs(std::hypot(boundary[0],boundary[1],boundary[2])-1)<1e-5f);
        // Independent editable lattices retain their world-space footprint
        // and preserve old, even temporarily hidden, chunk edits.
        TerrainData resolution;
        resolution.chunksX=resolution.chunksZ=1;
        resolution.layers[0]="Assets/Base.png";
        resolution.layers[1]="Assets/Paint.png";
        auto& sample=resolution.samples[4*TerrainStride+4];
        sample.height=8;
        sample.weights={.25f,.75f,0,0};
        auto& hidden=resolution.samples[40*TerrainStride+40];
        hidden.height=3;
        hidden.weights={0,1,0,0};
        CHECK(resolution.SetResolutions(64,128));
        CHECK(resolution.Width()==64 && resolution.TextureWidth()==128);
        CHECK(resolution.HeightCellSize()==.5f && resolution.TextureCellSize()==.25f);
        CHECK(resolution.LocalWidth()==32 && resolution.LocalDepth()==32);
        CHECK(resolution.Height(4,4)==8 && resolution.Height(4.5f,4)==4);
        CHECK(resolution.GetTexture(16,16).weights[1]==.75f);
        CHECK(resolution.Get(8,8).weights==TerrainSample{}.weights);
        CHECK(resolution.InBounds(32,32) && !resolution.InBounds(32.01f,32));
        CHECK(resolution.samples.at(80*resolution.HeightStride()+80).height==3);
        CHECK(resolution.textureSamples.at(160*resolution.TextureStride()+160).weights[1]==1);
        CHECK(!resolution.SetResolutions(63,128));
        CHECK(resolution.heightResolution==64 && resolution.textureResolution==128);

        resolution.EnableTextureLists();
        CHECK(resolution.GetTexture(16,16).paintWeights[0]==.75f);
        TerrainBaseSettings rangeBase;
        rangeBase.mode=TerrainBaseMode::Height;
        TerrainBaseRule highRule;
        highRule.texture.asset="Assets/High.png"; highRule.minHeight=6;
        rangeBase.rules.push_back(highRule);
        CHECK(resolution.SetBaseTexture(rangeBase));
        auto surface=resolution.SurfaceWeightsAt(16,16);
        CHECK(surface[1]==.25f && surface[TerrainPaintSlot]==.75f);
        const auto heightsBefore=resolution.samples;
        TerrainBrush detail;
        detail.tool=TerrainTool::Texture; detail.layer=0; detail.radius=.1f; detail.strength=2;
        CHECK(resolution.Paint(4.25f,4.25f,detail,.5f,1));
        CHECK(resolution.samples==heightsBefore);
        CHECK(resolution.GetTexture(17,17).paintWeights[0]==1);
        auto paintBefore=resolution.textureSamples;
        detail.tool=TerrainTool::Raise; detail.radius=.1f;
        CHECK(resolution.Paint(4.5f,4,detail,.5f,2));
        CHECK(resolution.Height(4.5f,4)==5);
        CHECK(resolution.textureSamples==paintBefore);
        auto encodedResolution=EncodeTerrain(resolution);
        auto readResolution=DecodeTerrain(nlohmann::json::parse(encodedResolution.dump()));
        CHECK(readResolution.heightResolution==64 && readResolution.textureResolution==128);
        CHECK(readResolution.samples==resolution.samples && readResolution.textureSamples==resolution.textureSamples);
        CHECK(EncodeTerrain(readResolution)==encodedResolution);
        auto badResolution=encodedResolution; badResolution["height_resolution"]=512;
        bool rejectedResolution=false;
        try{DecodeTerrain(badResolution);}catch(const std::exception&){rejectedResolution=true;}
        CHECK(rejectedResolution);

        // Switching to matching resolutions merges the grids without mixing up
        // the height and paint channels; low-resolution conversion retains samples
        // at coincident vertices, but sub-cell details can be discarded.
        CHECK(readResolution.SetResolutions(64,64));
        CHECK(readResolution.textureSamples.empty());
        CHECK(readResolution.Get(8,8).height==8 && readResolution.Get(8,8).paintWeights[0]==.75f);
        CHECK(readResolution.SetResolutions(32,32));
        CHECK(readResolution.Get(4,4).height==8 && readResolution.Get(4,4).paintWeights[0]==.75f);
        readResolution.chunksX=readResolution.chunksZ=2;
        CHECK(readResolution.Get(40,40).height==3 && readResolution.Get(40,40).paintWeights[0]==1);
        CHECK(readResolution.SetResolutions(128,32));
        CHECK(readResolution.RemovePaintTexture(0));
        CHECK(readResolution.textureSamples.empty());
        CHECK(readResolution.Height(4,4)==8);
        const auto legacyResolution=DecodeTerrain(nlohmann::json::object());
        CHECK(legacyResolution.heightResolution==32&&legacyResolution.textureResolution==32);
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
        CHECK(restored.chunkVersions.empty() && restored.surfaceChunkVersions.empty() && restored.foliageChunkVersions.empty());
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
        TerrainData dirtyTerrain;
        CHECK(dirtyTerrain.SetResolutions(32,64));
        TerrainBrush dirtyBrush; dirtyBrush.tool=TerrainTool::Texture; dirtyBrush.radius=1; dirtyBrush.layer=2;
        std::unordered_set<int> changedKeys;
        const auto geometryRevision=dirtyTerrain.geometryRevision;
        CHECK(dirtyTerrain.Paint(32,8,dirtyBrush,.5f,1,&changedKeys));
        CHECK(!changedKeys.empty());
        CHECK(dirtyTerrain.geometryRevision==geometryRevision && dirtyTerrain.chunkVersions.empty());
        CHECK(dirtyTerrain.SurfaceChunkVersion(0,0)>0 && dirtyTerrain.SurfaceChunkVersion(1,0)>0);
        CHECK(dirtyTerrain.FoliageChunkVersion(0,0)>0 && dirtyTerrain.FoliageChunkVersion(1,0)>0);
        CHECK(dirtyTerrain.SurfaceChunkVersion(3,3)==0);
        const auto surfaceRevision=dirtyTerrain.surfaceRevision;
        CHECK(dirtyTerrain.SetResolutions(32,128));
        CHECK(dirtyTerrain.geometryRevision==geometryRevision && dirtyTerrain.surfaceRevision>surfaceRevision);
        dirtyBrush.tool=TerrainTool::Raise;
        CHECK(dirtyTerrain.Paint(10,10,dirtyBrush,.5f,2));
        CHECK(dirtyTerrain.ChunkVersion(0,0)>0);
        // A single changed sample on a shared corner dirties exactly one
        // texel in each of the four adjacent persistent texture arrays.
        TerrainData regions;
        CHECK(regions.SetResolutions(32,128));
        TerrainBrush regionBrush; regionBrush.tool=TerrainTool::Texture;
        regionBrush.layer=2; regionBrush.radius=.125f;
        CHECK(regions.Paint(32,32,regionBrush,.5f,1));
        CHECK((regions.SurfaceDirtyRegion(0,0)==TerrainSurfaceRegion{128,128,129,129}));
        CHECK((regions.SurfaceDirtyRegion(1,0)==TerrainSurfaceRegion{0,128,1,129}));
        CHECK((regions.SurfaceDirtyRegion(0,1)==TerrainSurfaceRegion{128,0,129,1}));
        CHECK((regions.SurfaceDirtyRegion(1,1)==TerrainSurfaceRegion{0,0,1,1}));
        CHECK(regions.SurfaceDirtyRegion(2,2).Empty());
        CHECK(regions.chunkVersions.empty());
        const auto cornerStamp=regions.SurfaceChunkVersion(1,1);
        regions.ClearSurfaceDirtyRegion(1,1);
        CHECK(regions.SurfaceDirtyRegion(1,1).Empty());
        CHECK(regions.SurfaceChunkVersion(1,1)==cornerStamp);
        CHECK(!regions.SurfaceDirtyRegion(0,0).Empty());
        CHECK(DecodeTerrain(EncodeTerrain(regions)).SurfaceDirtyRegion(0,0).Empty());

        // Simulate incremental GPU uploads over several stamps with a
        // different height/texture resolution and automatic slope rules.
        TerrainData partial;
        CHECK(partial.SetResolutions(16,128));
        partial.EnableTextureLists();
        CHECK(partial.AddPaintTexture({"Assets/paint.png","Paint"})==0);
        TerrainBaseSettings rules;
        rules.mode=TerrainBaseMode::HeightAndSteepness;
        TerrainBaseRule rule;
        rule.minSteepness=0; rule.maxSteepness=6; rule.minHeight=-1; rule.maxHeight=1;
        rule.texture.asset="Assets/flat.png";
        rules.rules.push_back(rule);
        CHECK(partial.SetBaseTexture(rules));
        constexpr int side=129;
        constexpr size_t fullArea=size_t(side)*side;
        const TerrainSurfaceRegion full{0,0,side,side};
        std::vector<std::array<float,4>> simulated, packed, expected;
        std::vector<uint8_t> baseSlots;
        partial.BuildSurfaceBaseSlots(0,0,full,baseSlots);
        CHECK(baseSlots.size()==fullArea);
        const auto initialBaseSlots=baseSlots;
        partial.BuildSurfaceRegion(0,0,full,simulated,&baseSlots);
        partial.BuildSurfaceRegion(0,0,full,expected);
        CHECK(simulated==expected);
        const auto checkExactPixels=[&]()
        {
            // Compare against direct per-sample evaluation, not only the bulk path.
            for(int z=0;z<side;++z) for(int x=0;x<side;++x)
            {
                const auto weights=partial.SurfaceWeightsAt(x,z);
                for(int group=0;group<TerrainGroundWeightGroups;++group)
                    for(int i=0;i<4;++i)
                        CHECK(simulated[size_t(group)*fullArea+z*side+x][i]==weights[group*4+i]);
            }
        };
        checkExactPixels();
        auto upload=[&](bool rebuildBase=false)
        {
            const auto rect=partial.SurfaceDirtyRegion(0,0);
            CHECK(!rect.Empty());
            CHECK(rect.left>=0 && rect.top>=0 && rect.right<=side && rect.bottom<=side);
            CHECK(rect.Width()*rect.Height()<int(fullArea));
            if(rebuildBase) partial.BuildSurfaceBaseSlots(0,0,rect,baseSlots);
            partial.BuildSurfaceRegion(0,0,rect,packed,&baseSlots);
            const size_t area=size_t(rect.Width())*rect.Height();
            CHECK(packed.size()==area*TerrainGroundWeightGroups);
            for(int group=0;group<TerrainGroundWeightGroups;++group)
                for(int y=0;y<rect.Height();++y)
                    std::copy_n(packed.begin()+size_t(group)*area+y*rect.Width(),rect.Width(),
                        simulated.begin()+size_t(group)*fullArea+(rect.top+y)*side+rect.left);
            partial.ClearSurfaceDirtyRegion(0,0);
            partial.BuildSurfaceRegion(0,0,full,expected);
            CHECK(simulated==expected);
            checkExactPixels();
        };
        regionBrush.layer=0; regionBrush.radius=.6f;
        CHECK(partial.Paint(5,5,regionBrush,.5f,2));
        const auto first=partial.SurfaceDirtyRegion(0,0);
        CHECK(first.Width()<8 && first.Height()<8);
        CHECK(partial.Paint(8,7,regionBrush,.5f,3));
        const auto combined=partial.SurfaceDirtyRegion(0,0);
        CHECK(combined.left==first.left && combined.top==first.top);
        CHECK(combined.right>first.right && combined.bottom>first.bottom);
        upload();
        CHECK(baseSlots==initialBaseSlots);
        CHECK(partial.Paint(8,7,regionBrush,.5f,4));
        CHECK(partial.SurfaceDirtyRegion(0,0).Width()<8);
        upload();
        regionBrush.tool=TerrainTool::Raise; regionBrush.radius=3;
        regionBrush.strength=10;
        CHECK(partial.Paint(8,8,regionBrush,.5f,5));
        upload(true); // height changes refresh cached automatic surface rules, including their halo
        CHECK(baseSlots!=initialBaseSlots);
        regionBrush.tool=TerrainTool::Texture; regionBrush.radius=.5f;
        CHECK(partial.Paint(12,12,regionBrush,.5f,6));
        CHECK(!partial.SurfaceDirtyRegion(0,0).Empty());
        const auto global=partial.surfaceRevision;
        partial.TouchSurface();
        CHECK(partial.surfaceRevision>global && partial.SurfaceDirtyRegion(0,0).Empty());
        // A sculpt stroke changes only the local foliage cache region. Its
        // halo covers interpolated heights, normals and automatic texture tint.
        TerrainData foliageTerrain;
        foliageTerrain.chunksX=2; foliageTerrain.chunksZ=2; foliageTerrain.cellSize=1.3f;
        CHECK(foliageTerrain.SetResolutions(16,64));
        foliageTerrain.EnableTextureLists();
        CHECK(foliageTerrain.AddPaintTexture({"Assets/paint.png","Paint"})==0);
        CHECK(foliageTerrain.SetBaseTexture(rules));
        const int hStride=foliageTerrain.HeightStride();
        for(int z=0;z<=foliageTerrain.Depth();++z) for(int x=0;x<=foliageTerrain.Width();++x)
            if((x+z)%3==0) foliageTerrain.samples[z*hStride+x].height=float((x*z)%9)*.3f;
        const float chunkSize=foliageTerrain.ChunkSize();
        TerrainBrush localBrush; localBrush.tool=TerrainTool::Texture;
        localBrush.radius=2; localBrush.layer=0;
        CHECK(foliageTerrain.Paint(chunkSize,chunkSize*.5f,localBrush,.5f,1));
        const auto textureDirty=foliageTerrain.FoliageDirtyRegion(0,0);
        CHECK(textureDirty.valid && !textureDirty.geometry && !textureDirty.placements);
        CHECK(textureDirty.Contains(chunkSize,chunkSize*.5f));
        CHECK(foliageTerrain.FoliageDirtyRegion(1,0).valid);
        CHECK(!foliageTerrain.FoliageDirtyRegion(0,1).valid);
        foliageTerrain.ClearFoliageDirtyRegion(0,0);
        CHECK(!foliageTerrain.FoliageDirtyRegion(0,0).valid);
        CHECK(!DecodeTerrain(EncodeTerrain(foliageTerrain)).FoliageDirtyRegion(1,0).valid);
        auto checkFoliageSamples=[&]()
        {
            for(int cz=0;cz<foliageTerrain.chunksZ;++cz) for(int cx=0;cx<foliageTerrain.chunksX;++cx)
            {
                const int side=foliageTerrain.textureResolution+1;
                std::vector<uint8_t> slots;
                foliageTerrain.BuildSurfaceBaseSlots(cx,cz,{0,0,side,side},slots);
                TerrainFoliageSampler sampler(foliageTerrain,cx,cz,&slots);
                for(int j=0;j<=16;++j) for(int i=0;i<=16;++i)
                {
                    const float x=chunkSize*(cx+i/16.f),z=chunkSize*(cz+j/16.f);
                    CHECK(std::abs(sampler.Height(x,z)-foliageTerrain.Height(x,z))<1e-5f);
                    const auto h=foliageTerrain.HeightCellSize();
                    CHECK(std::abs(sampler.Height(x+h,z)-foliageTerrain.Height(x+h,z))<1e-5f);
                    CHECK(std::abs(sampler.Height(x-h,z)-foliageTerrain.Height(x-h,z))<1e-5f);
                    const auto actualNormal=sampler.GroundNormal(x,z),expectedNormal=foliageTerrain.GroundNormal(x,z);
                    for(int k=0;k<3;++k) CHECK(std::abs(actualNormal[k]-expectedNormal[k])<1e-5f);
                    const auto actualWeights=sampler.SurfaceWeights(x,z),expectedWeights=foliageTerrain.SurfaceWeights(x,z);
                    for(size_t k=0;k<actualWeights.size();++k) CHECK(std::abs(actualWeights[k]-expectedWeights[k])<1e-5f);
                }
            }
        };
        checkFoliageSamples();
        // Compare all samples outside the dirty bounds to their prior values.
        const auto beforeSculpt=foliageTerrain;
        localBrush.tool=TerrainTool::Raise; localBrush.radius=3;
        CHECK(foliageTerrain.Paint(chunkSize-1,chunkSize*.5f,localBrush,.5f,2));
        CHECK(foliageTerrain.FoliageDirtyRegion(0,0).geometry);
        CHECK(foliageTerrain.FoliageDirtyRegion(1,0).geometry);
        for(int z=0;z<80;++z) for(int x=0;x<80;++x)
        {
            const float px=x*chunkSize/40,pz=z*chunkSize/40;
            const auto dirty=foliageTerrain.FoliageDirtyRegion(int(px/chunkSize),int(pz/chunkSize));
            if(dirty.Contains(px,pz)) continue;
            CHECK(foliageTerrain.Height(px,pz)==beforeSculpt.Height(px,pz));
            CHECK(foliageTerrain.GroundNormal(px,pz)==beforeSculpt.GroundNormal(px,pz));
            CHECK(foliageTerrain.SurfaceWeights(px,pz)==beforeSculpt.SurfaceWeights(px,pz));
        }
        checkFoliageSamples();
        // Placement edits need a layout rebuild, not just ground resampling.
        foliageTerrain.plants.push_back({2,2,0,1,0,-1});
        localBrush.tool=TerrainTool::Erase; localBrush.radius=2;
        CHECK(foliageTerrain.Paint(2,2,localBrush,.5f,3));
        CHECK(foliageTerrain.FoliageDirtyRegion(0,0).placements);
        CHECK(foliageTerrain.FoliageDirtyRegion(0,0).geometry); // two pending edits coalesce
        foliageTerrain.Touch();
        CHECK(!foliageTerrain.FoliageDirtyRegion(0,0).valid);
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
        // Automatic base coverage and manually painted coverage are independent.
        TerrainData textures;
        textures.layers[0]="Assets/OldBase.png";
        textures.layers[2]="Assets/OldPaint.png";
        textures.layerTileSizes[2]={2,3};
        textures.samples[0].weights={.25f,0,.5f,.25f};
        auto oldGround=textures.SurfaceWeightsAt(0,0);
        CHECK(oldGround[0]==.25f && oldGround[2]==.5f && oldGround[3]==.25f);
        textures.EnableTextureLists();
        CHECK(textures.textureListsEnabled && textures.paintTextures.size()==2);
        CHECK(textures.baseTexture.single.asset=="Assets/OldBase.png");
        CHECK(textures.paintTextures[0].asset=="Assets/OldPaint.png");
        CHECK(textures.paintTextures[1].fallbackColor==3);
        CHECK(textures.GroundTexture(TerrainPaintSlot).tileSize[0]==2);
        auto migratedGround=textures.SurfaceWeightsAt(0,0);
        CHECK(migratedGround[0]==.25f && migratedGround[TerrainPaintSlot]==.5f && migratedGround[TerrainPaintSlot+1]==.25f);
        textures.EnableTextureLists();
        CHECK(textures.paintTextures.size()==2); // migration is idempotent

        TerrainData automatic;
        TerrainBaseSettings base;
        base.single.asset="Assets/Grass.png";
        CHECK(automatic.SetBaseTexture(base));
        CHECK(automatic.SurfaceWeightsAt(0,0)[0]==1);
        CHECK(automatic.GroundTexture(0).asset=="Assets/Grass.png");
        TerrainBaseRule low, high, steep;
        low.texture.asset="Assets/Low.png"; low.maxHeight=4; low.maxSteepness=20;
        high.texture.asset="Assets/High.material"; high.minHeight=4;
        steep.texture.asset="Assets/Rock.png"; steep.minSteepness=30;
        base.rules={low,high,steep};
        base.mode=TerrainBaseMode::Height;
        CHECK(automatic.SetBaseTexture(base));
        automatic.samples[10*TerrainStride+10].height=5;
        CHECK(automatic.SurfaceWeightsAt(0,0)[1]==1);
        CHECK(automatic.SurfaceWeightsAt(10,10)[2]==1);
        // Height-only ignores steepness, while height+steepness requires both.
        automatic.samples[10*TerrainStride+11].height=10;
        CHECK(automatic.SurfaceWeightsAt(10,10)[2]==1);
        base.mode=TerrainBaseMode::HeightAndSteepness;
        base.rules={steep,low,high};
        CHECK(automatic.SetBaseTexture(base));
        CHECK(automatic.SurfaceWeightsAt(10,10)[1]==1);
        CHECK(automatic.SurfaceWeightsAt(0,0)[2]==1);
        CHECK(automatic.GroundTexture(0).asset.empty()); // unmatched uses fallback
        base.rules[1].minHeight=1;
        CHECK(automatic.SetBaseTexture(base));
        CHECK(automatic.SurfaceWeightsAt(0,0)[0]==1);
        base.rules[1].minHeight=-256;
        CHECK(automatic.SetBaseTexture(base));

        for(int i=0;i<TerrainMaxPaintTextures;++i)
        {
            TerrainTexture paintTexture;
            paintTexture.asset="Assets/Paint"+std::to_string(i)+".png";
            CHECK(automatic.AddPaintTexture(paintTexture)==i);
        }
        CHECK(automatic.AddPaintTexture(automatic.paintTextures[0])==-1);
        TerrainBrush paintLayer;
        paintLayer.tool=TerrainTool::Texture; paintLayer.radius=.5f; paintLayer.strength=1;
        paintLayer.layer=7;
        CHECK(automatic.Paint(10,10,paintLayer,.5f,1));
        auto layered=automatic.SurfaceWeightsAt(10,10);
        CHECK(layered[1]==.5f && layered[TerrainPaintSlot+7]==.5f);
        CHECK(std::abs(std::accumulate(layered.begin(),layered.end(),0.f)-1)<.001f);
        paintLayer.layer=1;
        CHECK(automatic.Paint(10,10,paintLayer,.5f,2));
        layered=automatic.SurfaceWeightsAt(10,10);
        CHECK(layered[1]==.25f && layered[TerrainPaintSlot+7]==.25f && layered[TerrainPaintSlot+1]==.5f);

        // A base-mode switch does not rewrite the authored paint weights.
        base.mode=TerrainBaseMode::Single;
        CHECK(automatic.SetBaseTexture(base));
        layered=automatic.SurfaceWeightsAt(10,10);
        CHECK(layered[0]==.25f && layered[TerrainPaintSlot+1]==.5f && layered[TerrainPaintSlot+7]==.25f);
        auto loadedTextures=DecodeTerrain(nlohmann::json::parse(EncodeTerrain(automatic).dump()));
        CHECK(loadedTextures.baseTexture==base && loadedTextures.paintTextures==automatic.paintTextures);
        CHECK(loadedTextures.samples==automatic.samples);
        CHECK(loadedTextures.SurfaceWeightsAt(10,10)==layered);
        CHECK(loadedTextures.RemovePaintTexture(1));
        auto afterRemove=loadedTextures.SurfaceWeightsAt(10,10);
        CHECK(afterRemove[0]==.75f && afterRemove[TerrainPaintSlot+6]==.25f);
        CHECK(afterRemove[TerrainPaintSlot+1]==0 && afterRemove[TerrainPaintSlot+7]==0);
        paintLayer.layer=-1; paintLayer.strength=2;
        CHECK(loadedTextures.Paint(10,10,paintLayer,.5f,3)); // erase to base
        CHECK(loadedTextures.SurfaceWeightsAt(10,10)[0]==1);
        CHECK(loadedTextures.Get(10,10).height==5);
        paintLayer.layer=7;
        CHECK(!loadedTextures.Paint(10,10,paintLayer,.5f,4)); // invalid paint index
        CHECK(loadedTextures.SurfaceWeights(10.5f,10.5f)[0]==1);

        auto badBase=EncodeTerrain(automatic); badBase["base_texture"]["mode"]=9;
        bool rejectedMode=false; try{DecodeTerrain(badBase);}catch(const std::exception&){rejectedMode=true;}
        CHECK(rejectedMode);
        auto badRule=EncodeTerrain(automatic); badRule["base_texture"]["rules"][0]["max_steepness"]=91;
        bool rejectedRule=false; try{DecodeTerrain(badRule);}catch(const std::exception&){rejectedRule=true;}
        CHECK(rejectedRule);
        auto invalidPaint=EncodeTerrain(automatic);
        invalidPaint["samples"][0]["paint_weights"]={1,1,0,0,0,0,0,0};
        bool rejectedPaint=false; try{DecodeTerrain(invalidPaint);}catch(const std::exception&){rejectedPaint=true;}
        CHECK(rejectedPaint);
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

        // Auto-place foliage respects height/steepness rules, blocks manual painting,
        // resists erasing, survives JSON round-trip, and clears when disabled.
        {
            TerrainData autoTerrain;
            autoTerrain.chunksX = 1;
            autoTerrain.chunksZ = 1;
            autoTerrain.cellSize = 1.0f;
            autoTerrain.heightResolution = 32;
            autoTerrain.textureResolution = 32;
            // Build a gentle ramp along X so height goes from 0 to 20.
            for(int z = 0; z <= autoTerrain.Depth(); ++z)
            {
                for(int x = 0; x <= autoTerrain.Width(); ++x)
                {
                    TerrainSample sample;
                    sample.height = (static_cast<float>(x) / static_cast<float>(autoTerrain.Width())) * 20.0f;
                    autoTerrain.samples[z * autoTerrain.HeightStride() + x] = sample;
                }
            }
            TerrainPlantSpecies autoSpecies;
            autoSpecies.kind = 0;
            autoSpecies.asset = "Assets/Models/Tree.obj";
            autoSpecies.name = "SlopeTree";
            autoSpecies.spacing = 2.0f;
            autoSpecies.autoPlace = true;
            autoSpecies.autoPlaceMode = TerrainFoliagePlaceMode::HeightAndSteepness;
            autoSpecies.autoMinHeight = 8.0f;
            autoSpecies.autoMaxHeight = 14.0f;
            autoSpecies.autoMinSteepness = 0.0f;
            autoSpecies.autoMaxSteepness = 60.0f;
            autoSpecies.autoDensity = 1.0f;
            autoSpecies.autoSeed = 42u;
            const int autoIndex = autoTerrain.AddSpecies(autoSpecies);
            CHECK(autoIndex == 0);
            CHECK(!autoTerrain.plants.empty());
            for(const auto& plant : autoTerrain.plants)
            {
                const float h = autoTerrain.Height(plant.x, plant.z);
                CHECK(h >= 8.0f && h <= 14.0f);
            }
            const size_t autoCount = autoTerrain.plants.size();

            // Manual brush placement must be rejected when autoPlace is enabled.
            TerrainBrush manualBrush;
            manualBrush.tool = TerrainTool::FoliageMesh;
            manualBrush.species = autoIndex;
            manualBrush.radius = 8.0f;
            manualBrush.strength = 10.0f;
            CHECK(!autoTerrain.Paint(16.0f, 16.0f, manualBrush, 0.5f, 1u));
            CHECK(autoTerrain.plants.size() == autoCount);

            // Erase brush must not remove auto-placed plants.
            TerrainBrush eraseBrush;
            eraseBrush.tool = TerrainTool::Erase;
            eraseBrush.radius = 32.0f;
            eraseBrush.strength = 10.0f;
            CHECK(!autoTerrain.Paint(16.0f, 16.0f, eraseBrush, 0.5f, 1u));
            CHECK(autoTerrain.plants.size() == autoCount);

            // Serialization round-trip preserves all auto-place settings.
            const auto encoded = EncodeTerrain(autoTerrain);
            const auto decoded = DecodeTerrain(encoded);
            CHECK(decoded.species[0] == autoTerrain.species[0]);
            CHECK(decoded.plants.size() == autoCount);

            // Toggling autoPlace off clears auto-placed plants and re-enables manual paint.
            auto manualSpecies = autoTerrain.species[0];
            manualSpecies.autoPlace = false;
            CHECK(autoTerrain.EditSpecies(autoIndex, manualSpecies));
            CHECK(autoTerrain.plants.empty());
            CHECK(autoTerrain.Paint(16.0f, 16.0f, manualBrush, 0.5f, 1u));
            CHECK(!autoTerrain.plants.empty());

            // High density (> 1.0) spawns multiple plants per spacing cell.
            TerrainData denseTerrain;
            denseTerrain.chunksX = 1;
            denseTerrain.chunksZ = 1;
            TerrainPlantSpecies denseSpecies;
            denseSpecies.kind = 1;
            denseSpecies.asset = "Assets/Textures/Grass.png";
            denseSpecies.spacing = 4.0f;
            denseSpecies.autoPlace = true;
            denseSpecies.autoDensity = 3.0f;
            denseTerrain.AddSpecies(denseSpecies);
            CHECK(denseTerrain.plants.size() > 120);
        }

        // Procedural terrain generator templates, manual-sculpt lock, bake, and JSON round-trip.
        {
            TerrainData genTerrain;
            genTerrain.chunksX = 1;
            genTerrain.chunksZ = 1;
            genTerrain.heightResolution = 16;
            genTerrain.textureResolution = 16;

            for(int tplIdx = 0; tplIdx < static_cast<int>(TerrainTemplate::Count); ++tplIdx)
            {
                const auto tpl = static_cast<TerrainTemplate>(tplIdx);
                CHECK(genTerrain.ApplyTerrainTemplate(tpl));
                CHECK(genTerrain.autoGenerate);
                CHECK(!genTerrain.samples.empty());
                float minH = 999.0f;
                float maxH = -999.0f;
                for(const auto& [key, sample] : genTerrain.samples)
                {
                    CHECK(std::isfinite(sample.height) && std::abs(sample.height) <= 256.0f);
                    minH = (std::min)(minH, sample.height);
                    maxH = (std::max)(maxH, sample.height);
                }
                CHECK(maxH > minH);
            }

            // Manual sculpting is blocked while autoGenerate is enabled.
            TerrainBrush sculptBrush;
            sculptBrush.tool = TerrainTool::Raise;
            sculptBrush.radius = 8.0f;
            sculptBrush.strength = 5.0f;
            const auto beforeSamples = genTerrain.samples;
            CHECK(!genTerrain.Paint(16.0f, 16.0f, sculptBrush, 0.5f, 1u));
            CHECK(genTerrain.samples == beforeSamples);

            // JSON round-trip preserves auto_generate and generator settings.
            const auto genJson = EncodeTerrain(genTerrain);
            const auto genLoaded = DecodeTerrain(genJson);
            CHECK(genLoaded.autoGenerate == genTerrain.autoGenerate);
            CHECK(genLoaded.generator == genTerrain.generator);

            // Baking keeps the generated heightmap and re-enables manual sculpting.
            genTerrain.BakeGeneratedTerrain();
            CHECK(!genTerrain.autoGenerate);
            CHECK(genTerrain.samples == beforeSamples);
            CHECK(genTerrain.Paint(16.0f, 16.0f, sculptBrush, 0.5f, 1u));
            CHECK(genTerrain.samples != beforeSamples);

            // Sand Dunes template generates valid heights.
            CHECK(genTerrain.ApplyTerrainTemplate(TerrainTemplate::SandDunes));
            CHECK(!genTerrain.samples.empty());

            // Auto-generated roads deform heights and survive JSON round-trip.
            TerrainData roadTerrain;
            roadTerrain.chunksX = 1;
            roadTerrain.chunksZ = 1;
            roadTerrain.heightResolution = 16;
            roadTerrain.textureResolution = 16;
            roadTerrain.ApplyTerrainTemplate(TerrainTemplate::RollingHills);
            roadTerrain.roads.enabled = true;
            roadTerrain.roads.count = 2;
            roadTerrain.roads.width = 4.0f;
            roadTerrain.roads.blendWidth = 2.0f;
            roadTerrain.roads.heightOffset = 1.5f;
            const auto beforeRoads = roadTerrain.samples;
            roadTerrain.GenerateRoads();
            CHECK(roadTerrain.samples != beforeRoads);
            const auto roadRoundTrip = DecodeTerrain(EncodeTerrain(roadTerrain));
            CHECK(roadRoundTrip.roads == roadTerrain.roads);

            // Road systems list can add, serialize, remove, and restore exact heights.
            TerrainData sysRoadTerrain;
            sysRoadTerrain.chunksX = 1;
            sysRoadTerrain.chunksZ = 1;
            sysRoadTerrain.heightResolution = 16;
            sysRoadTerrain.textureResolution = 16;
            sysRoadTerrain.ApplyTerrainTemplate(TerrainTemplate::RollingHills);
            const auto baseBeforeRoadSystems = sysRoadTerrain.samples;
            TerrainRoadSystem roadSys;
            roadSys.name = "Main Road";
            roadSys.count = 2;
            roadSys.width = 4.0f;
            roadSys.blendWidth = 2.0f;
            roadSys.heightOffset = 1.5f;
            roadSys.seed = 77u;
            CHECK(sysRoadTerrain.AddRoadSystem(roadSys) == 0);
            CHECK(sysRoadTerrain.roadSystems.size() == 1);
            CHECK(sysRoadTerrain.samples != baseBeforeRoadSystems);
            const auto sysRoadJson = EncodeTerrain(sysRoadTerrain);
            const auto sysRoadLoaded = DecodeTerrain(sysRoadJson);
            CHECK(sysRoadLoaded.roadSystems == sysRoadTerrain.roadSystems);
            CHECK(sysRoadTerrain.RemoveRoadSystem(0));
            CHECK(sysRoadTerrain.roadSystems.empty());
            CHECK(sysRoadTerrain.samples == baseBeforeRoadSystems);
            CHECK(sysRoadTerrain.roadBaseHeights.empty());

            // TerrainObject footprints flatten the pad and smoothly lift surrounding ground.
            TerrainData padTerrain;
            padTerrain.chunksX = 1;
            padTerrain.chunksZ = 1;
            padTerrain.heightResolution = 32;
            padTerrain.textureResolution = 32;
            TerrainObjectFootprint housePad;
            housePad.centerX = 16.0f;
            housePad.centerZ = 16.0f;
            housePad.targetHeight = 6.0f;
            housePad.halfWidth = 3.0f;
            housePad.halfDepth = 2.0f;
            housePad.blendRadius = 4.0f;
            CHECK(padTerrain.ApplyFootprints({ housePad }));
            CHECK(std::abs(padTerrain.Height(16.0f, 16.0f) - 6.0f) < 0.01f);
            CHECK(padTerrain.Height(21.0f, 16.0f) > 0.1f && padTerrain.Height(21.0f, 16.0f) < 5.9f);
            CHECK(std::abs(padTerrain.Height(30.0f, 30.0f)) < 0.01f);

            // Moving the house pad restores the old ground back to its original height.
            housePad.centerX = 8.0f;
            housePad.centerZ = 8.0f;
            CHECK(padTerrain.ApplyFootprints({ housePad }));
            CHECK(std::abs(padTerrain.Height(8.0f, 8.0f) - 6.0f) < 0.01f);
            CHECK(std::abs(padTerrain.Height(16.0f, 16.0f)) < 0.01f);
            CHECK(std::abs(padTerrain.Height(21.0f, 16.0f)) < 0.01f);

            // Clearing all footprints restores the entire terrain cleanly.
            CHECK(padTerrain.ApplyFootprints({}));
            CHECK(std::abs(padTerrain.Height(8.0f, 8.0f)) < 0.01f);
            CHECK(padTerrain.objectBaseHeights.empty());
        }
        std::cout << "Terrain data tests passed\n";
        return 0;
    }
    catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
