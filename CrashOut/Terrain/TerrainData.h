#pragma once
#include <array>
#include <map>
#include <vector>
#include <unordered_set>
#include <string>
#include <cstdint>
#include <algorithm>
#include <cmath>

namespace CrashOut
{
    // One shared lattice prevents cracks and lost edits at chunk boundaries.
    constexpr int TerrainCells = 32;
    constexpr int TerrainMaxChunks = 16;
    constexpr int TerrainStride = TerrainCells * TerrainMaxChunks + 1; // legacy/default lattice
    constexpr std::array<int,4> TerrainResolutionOptions{16,32,64,128};
    constexpr bool ValidTerrainResolution(int cells)
    {
        return cells==16||cells==32||cells==64||cells==128;
    }
    struct TerrainTopology
    {
        std::vector<std::array<int,2>> points;
        std::vector<uint32_t> indices;
    };
    TerrainTopology BuildTerrainTopology(int step,int cells=TerrainCells);

    // Separate automatic coverage from authored paint. Slot zero is the
    // single base/fallback, 1..8 are rules, and 9..16 are paint textures.
    constexpr int TerrainMaxBaseRules = 8;
    constexpr int TerrainMaxPaintTextures = 8;
    constexpr int TerrainPaintSlot = 1 + TerrainMaxBaseRules;
    constexpr int TerrainGroundTextureCount = TerrainPaintSlot + TerrainMaxPaintTextures;
    constexpr int TerrainGroundWeightGroups = (TerrainGroundTextureCount + 3) / 4;
    using TerrainGroundWeights = std::array<float, TerrainGroundWeightGroups * 4>;

    enum class TerrainBaseMode { Single, Height, HeightAndSteepness };
    struct TerrainTexture
    {
        std::string asset, name;
        std::array<float,2> tileSize{}; // zero pair inherits legacy repeat size
        int fallbackColor = 0; // preserves unassigned legacy-layer colors
        bool operator==(const TerrainTexture&) const = default;
    };
    struct TerrainBaseRule
    {
        TerrainTexture texture;
        float minHeight = -256, maxHeight = 256;
        float minSteepness = 0, maxSteepness = 90; // degrees from horizontal
        bool operator==(const TerrainBaseRule&) const = default;
    };
    struct TerrainBaseSettings
    {
        TerrainBaseMode mode = TerrainBaseMode::Single;
        TerrainTexture single;
        std::vector<TerrainBaseRule> rules;
        bool operator==(const TerrainBaseSettings&) const = default;
    };

    struct TerrainSample
    {
        float height = 0;
        std::array<float,4> weights{1,0,0,0}; // legacy splat data
        std::array<float,TerrainMaxPaintTextures> paintWeights{}; // remainder is automatic base
        bool operator==(const TerrainSample&) const = default;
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
        bool operator==(const TerrainPlant&) const = default;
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
        int layer = 1; // paint entry index with texture lists enabled (-1 erases to base)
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
    struct TerrainSettings
    {
        int chunksX = 4, chunksZ = 4;
        float cellSize = 1;
        int heightResolution = TerrainCells, textureResolution = TerrainCells;
        bool autoStreaming = true, lodEnabled = true, castShadows = true;
        int loadRadius = 3;
        float lodDistance = 48, textureTiling = 8;
        float foliageDistance = 60, treeDistance = 150;
        TerrainWind wind;
        std::array<std::string,4> layers;
        std::array<std::array<float,2>,4> layerTileSizes{};
        bool textureListsEnabled = false;
        TerrainBaseSettings baseTexture;
        std::vector<TerrainTexture> paintTextures;
        std::vector<TerrainPlantSpecies> species;
        std::array<std::string,3> plantAssets;
        std::array<std::string,3> plantTextures;
        std::string brushAsset;
        bool operator==(const TerrainSettings&) const = default;
    };

    // Independent authoring/cache revisions. Height affects the mesh, automatic
    // surface coverage, grounded foliage and physics. Texture paint only affects
    // the blend map and foliage ground tint. Placement edits only affect foliage.
    enum class TerrainDirty : uint8_t { Geometry=1, Surface=2, Foliage=4, Placement=8 };
    constexpr TerrainDirty operator|(TerrainDirty a,TerrainDirty b)
    { return TerrainDirty(uint8_t(a)|uint8_t(b)); }
    constexpr bool HasDirty(TerrainDirty flags,TerrainDirty flag)
    { return (uint8_t(flags)&uint8_t(flag))!=0; }

    // Chunk-local texture coordinates, with exclusive right/bottom edges.
    // The shared terrain lattice can dirty the same border texel in two chunks.
    struct TerrainSurfaceRegion
    {
        int left=0, top=0, right=0, bottom=0;
        bool Empty() const { return left>=right || top>=bottom; }
        int Width() const { return right-left; }
        int Height() const { return bottom-top; }
        void Include(const TerrainSurfaceRegion& region)
        {
            if(region.Empty()) return;
            if(Empty()) { *this=region; return; }
            left=(std::min)(left,region.left); top=(std::min)(top,region.top);
            right=(std::max)(right,region.right); bottom=(std::max)(bottom,region.bottom);
        }
        bool operator==(const TerrainSurfaceRegion&) const = default;
    };

    // World-local bounds of foliage changes since its last cache refresh.
    // Sculpt/paint edits only require resampling plants inside these bounds.
    struct TerrainFoliageRegion
    {
        float left=0,top=0,right=0,bottom=0;
        bool valid=false,geometry=false,placements=false;
        bool Contains(float x,float z) const
        { return valid && x>=left && x<=right && z>=top && z<=bottom; }
        void Include(const TerrainFoliageRegion& other)
        {
            if(!other.valid) return;
            if(!valid) { *this=other; return; }
            left=(std::min)(left,other.left); top=(std::min)(top,other.top);
            right=(std::max)(right,other.right); bottom=(std::max)(bottom,other.bottom);
            geometry|=other.geometry; placements|=other.placements;
        }
    };

    struct TerrainData : TerrainSettings
    {
        // Resolution changes resample authored maps while retaining physical dimensions.
        bool SetResolutions(int heightCells,int textureCells);
        bool SeparateTextureMap() const { return heightResolution!=textureResolution; }
        float ChunkSize() const { return TerrainCells*cellSize; }
        float HeightCellSize() const { return ChunkSize()/heightResolution; }
        float TextureCellSize() const { return ChunkSize()/textureResolution; }
        int HeightStride() const { return heightResolution*TerrainMaxChunks+1; }
        int TextureStride() const { return textureResolution*TerrainMaxChunks+1; }
        int TextureWidth() const { return chunksX*textureResolution; }
        int TextureDepth() const { return chunksZ*textureResolution; }
        std::array<float,2> TileSize(int layer) const;
        void EnableTextureLists();
        bool SetBaseTexture(const TerrainBaseSettings& settings);
        int AddPaintTexture(const TerrainTexture& texture);
        bool EditPaintTexture(int index,const TerrainTexture& texture);
        bool RemovePaintTexture(int index);
        TerrainTexture GroundTexture(int slot) const;
        TerrainGroundWeights SurfaceWeightsAt(int x,int z) const;
        TerrainGroundWeights SurfaceWeights(float x,float z) const;
        int AddSpecies(const TerrainPlantSpecies& type);
        bool EditSpecies(int index,const TerrainPlantSpecies& type);
        bool RemoveSpecies(int index);
        void MigrateLegacySpecies();
        // Combined when both resolutions match; otherwise samples stores only
        // height and textureSamples stores paint on its independent lattice.
        std::map<int,TerrainSample> samples, textureSamples;
        std::map<int,TerrainSample>& PaintSamples() { return SeparateTextureMap()?textureSamples:samples; }
        const std::map<int,TerrainSample>& PaintSamples() const { return SeparateTextureMap()?textureSamples:samples; }
        std::vector<TerrainPlant> plants;
        uint64_t revision = 1; // asset configuration / broad changes
        uint64_t geometryRevision = 1, surfaceRevision = 1;
        // Placement-index stamp, not serialized. Paint updates it independently
        // of mesh/surface revisions. Direct edits should call Touch().
        uint64_t placementRevision = 1;
        std::map<int,uint64_t> chunkVersions; // geometry, also used by physics
        std::map<int,uint64_t> surfaceChunkVersions, foliageChunkVersions;
        uint64_t ChunkVersion(int cx,int cz) const;
        uint64_t SurfaceChunkVersion(int cx,int cz) const;
        uint64_t FoliageChunkVersion(int cx,int cz) const;
        void MarkDirtyRegion(float x,float z,float radius,TerrainDirty flags);
        // Accumulated, not serialized. Clear only when the resident GPU texture
        // has been brought up to date (new/streamed chunks upload in full).
        TerrainFoliageRegion FoliageDirtyRegion(int cx,int cz) const;
        void ClearFoliageDirtyRegion(int cx,int cz);
        TerrainSurfaceRegion SurfaceDirtyRegion(int cx,int cz) const;
        void ClearSurfaceDirtyRegion(int cx,int cz);
        // Base coverage depends on height and rules, not authored paint.
        bool HasAutomaticBaseRules() const
        { return textureListsEnabled && baseTexture.mode!=TerrainBaseMode::Single && !baseTexture.rules.empty(); }
        void BuildSurfaceBaseSlots(int cx,int cz,const TerrainSurfaceRegion& region,
            std::vector<uint8_t>& slots) const;
        void BuildSurfaceRegion(int cx,int cz,const TerrainSurfaceRegion& region,
            std::vector<std::array<float,4>>& weights,const std::vector<uint8_t>* baseSlots=nullptr) const;
        void TouchSurface() { ++revision; ++surfaceRevision; surfaceDirtyRegions.clear(); foliageDirtyRegions.clear(); }
        void TouchFoliage() { ++revision; ++placementRevision; foliageDirtyRegions.clear(); }

        int Width() const { return chunksX * heightResolution; }
        int Depth() const { return chunksZ * heightResolution; }
        float LocalWidth() const { return chunksX*ChunkSize(); }
        float LocalDepth() const { return chunksZ*ChunkSize(); }
        TerrainSample Get(int x,int z) const; // height lattice (paint too when resolutions are equal)
        TerrainSample GetTexture(int x,int z) const; // texture lattice
        float Height(float x,float z) const;
        // Smooth terrain-local normals shared by terrain vertices and ground tint.
        std::array<float,3> GroundNormalAt(int x,int z) const;
        std::array<float,3> GroundNormal(float x,float z) const;
        std::array<float,4> GroundWeights(float x,float z) const; // legacy four-slot API; use SurfaceWeights for rendering
        bool InBounds(float x,float z) const;
        bool ShouldLoad(int cx,int cz,float eyeX,float eyeZ,bool alreadyLoaded) const;
        int LodStep(int cx,int cz,float eyeX,float eyeZ) const;
        float Influence(float x,float z,float centerX,float centerZ,const TerrainBrush& brush) const;
        // An editor stroke may collect changed sparse-grid keys, avoiding a
        // full terrain scan when it commits a height/texture command.
        bool Paint(float x,float z,const TerrainBrush& brush,float seconds,uint32_t seed,
                   std::unordered_set<int>* changedSamples=nullptr);
        void Validate() const;
        void Touch() { ++revision; ++geometryRevision; ++surfaceRevision; ++placementRevision; surfaceDirtyRegions.clear(); foliageDirtyRegions.clear(); }
    private:
        // Inclusive global sample bounds, split into resident chunk-local boxes.
        void MarkSurfaceSamples(int left,int top,int right,int bottom);
        int AutomaticBaseSlotAt(int x,int z,float sampleHeight) const;
        TerrainGroundWeights SurfaceWeightsForSample(const TerrainSample& sample,int x,int z,int baseSlot) const;
        std::map<int,TerrainSurfaceRegion> surfaceDirtyRegions;
        std::map<int,TerrainFoliageRegion> foliageDirtyRegions;
    };
}
