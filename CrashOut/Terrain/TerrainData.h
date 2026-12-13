#pragma once
#include <array>
#include <map>
#include <vector>
#include <string>
#include <cstdint>
#include <algorithm>
#include <cmath>

namespace CrashOut
{
    // One shared lattice prevents cracks and lost edits at chunk boundaries.
    constexpr int TerrainCells = 32;
    constexpr int TerrainMaxChunks = 16;
    constexpr int TerrainStride = TerrainCells * TerrainMaxChunks + 1;
    struct TerrainTopology
    {
        std::vector<std::array<int,2>> points;
        std::vector<uint32_t> indices;
    };
    TerrainTopology BuildTerrainTopology(int step);

    struct TerrainSample
    {
        float height = 0;
        std::array<float,4> weights{1,0,0,0};
    };
    struct TerrainPlantSpecies
    {
        int kind=0;
        std::string asset, diffuse;
        std::string name{};
        bool billboard=false, crossPlanes=true, randomRotation=true, castShadows=true, alignToGround=false;
        std::array<float,3> color{1,1,1};
        float groundBlend=0, alphaCutoff=.45f;
        float windInfluence=.5f; // 0 = rigid, 1 = full terrain wind
        float minScale=.8f, maxScale=1.2f, spacing=1, width=1, height=1, yOffset=0;
        bool operator==(const TerrainPlantSpecies&) const = default;
    };
    struct TerrainPlant
    {
        float x = 0, z = 0, yaw = 0, scale = 1;
        int kind = 0; // 0 mesh foliage, 1 texture cards, 2 tree mesh
        int species = -1;
    };
    struct TerrainBrushMask
    {
        unsigned width = 0, height = 0;
        std::vector<float> values;
        float Sample(float u, float v) const;
    };
    enum class TerrainTool { Raise, Lower, Smooth, Flatten, Texture, FoliageMesh, FoliageTexture, Tree, Erase };
    struct TerrainBrush
    {
        TerrainTool tool = TerrainTool::Raise;
        float radius = 4, strength = 3, flattenHeight = 0, spacing = 1;
        int layer = 1;
        int species = -1; // -1 retains the legacy programmatic brush API
        float minPlantScale = .8f, maxPlantScale = 1.2f;
        const TerrainBrushMask* mask = nullptr;
    };
    struct TerrainWind
    {
        bool enabled=true;
        float direction=45.f, strength=.18f, speed=1.f, gust=.35f;
        // Horizontal displacement per unit of plant height, in terrain-local X/Z.
        std::array<float,2> Sample(float x,float z,double seconds,float influence) const;
        bool IsValid() const;
        bool operator==(const TerrainWind&) const = default;
    };
    struct TerrainData
    {
        int chunksX = 4, chunksZ = 4;
        float cellSize = 1;
        bool autoStreaming = true, lodEnabled = true, castShadows = true;
        int loadRadius = 3;
        float lodDistance = 48, textureTiling = 8;
        // World-space distance limits, independent of terrain mesh LOD.
        // Zero disables the corresponding distance limit.
        float foliageDistance = 60, treeDistance = 150;
        TerrainWind wind;
        std::array<std::string,4> layers;
        // X/Y sizes in terrain-local units (Y maps to terrain Z).
        // Zero pairs inherit the original repeats-per-chunk setting.
        std::array<std::array<float,2>,4> layerTileSizes{};
        std::array<float,2> TileSize(int layer) const;
        int AddSpecies(const TerrainPlantSpecies& type);
        bool EditSpecies(int index,const TerrainPlantSpecies& type);
        bool RemoveSpecies(int index);
        void MigrateLegacySpecies();
        std::array<std::string,3> plantAssets;
        std::array<std::string,3> plantTextures; // optional diffuse for meshes; card uses plantAssets[1]
        std::string brushAsset;
        std::map<int,TerrainSample> samples;
        std::vector<TerrainPlantSpecies> species;
        std::vector<TerrainPlant> plants;
        uint64_t revision = 1;
        // Placement-index stamp, not serialized. Paint updates it independently
        // of mesh/surface revisions. Direct edits should call Touch().
        uint64_t placementRevision = 1;
        std::map<int,uint64_t> chunkVersions; // transient dirty stamps
        uint64_t ChunkVersion(int cx,int cz) const;

        int Width() const { return chunksX * TerrainCells; }
        int Depth() const { return chunksZ * TerrainCells; }
        TerrainSample Get(int x,int z) const;
        float Height(float x,float z) const;
        std::array<float,4> GroundWeights(float x,float z) const;
        bool InBounds(float x,float z) const;
        bool ShouldLoad(int cx,int cz,float eyeX,float eyeZ,bool alreadyLoaded) const;
        int LodStep(int cx,int cz,float eyeX,float eyeZ) const;
        float Influence(float x,float z,float centerX,float centerZ,const TerrainBrush& brush) const;
        bool Paint(float x,float z,const TerrainBrush& brush,float seconds,uint32_t seed);
        void Validate() const;
        void Touch() { ++revision; }
    };
}
