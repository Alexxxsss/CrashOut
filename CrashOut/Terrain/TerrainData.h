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
    constexpr int TerrainMaxModifiers = 32;
    constexpr size_t TerrainMaxPlants = 250000;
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
    enum class TerrainFoliagePlaceMode
    {
        Height,
        HeightAndSteepness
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
        bool autoPlace=false;
        TerrainFoliagePlaceMode autoPlaceMode=TerrainFoliagePlaceMode::HeightAndSteepness;
        float autoMinHeight=-256.f, autoMaxHeight=256.f;
        float autoMinSteepness=0.f, autoMaxSteepness=90.f; // degrees from horizontal
        float autoDensity=.5f; // 0..1 probability per candidate grid cell
        uint32_t autoSeed=1337u;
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
    enum class TerrainModifierType
    {
        FbmNoise,
        RidgedMountains,
        BillowHills,
        Terrace,
        IslandFalloff,
        Valley,
        Plateau,
        Caldera,
        ConstantOffset,
        Smooth,
        FlattenLowlands,
        Count
    };
    enum class TerrainModifierBlend
    {
        Add,
        Subtract,
        Multiply,
        Max,
        Min,
        Replace,
        Count
    };
    enum class TerrainTemplate
    {
        Islands,
        Continents,
        Valley,
        AlpineMountains,
        RollingHills,
        CanyonMesas,
        VolcanicCaldera,
        SandDunes,
        FlatPlains,
        Count
    };
    struct TerrainRoadSettings
    {
        bool enabled = false;
        int count = 2;              // 1..8 meandering paths
        float width = 3.5f;         // flat roadbed width (local units)
        float blendWidth = 2.5f;    // smooth shoulder ramp width
        float curviness = 0.28f;    // 0..1 lateral meander strength
        float heightOffset = 0.05f; // offset relative to smoothed centerline
        int paintLayer = -1;        // paint texture index (-1 = height only)
        bool clearFoliage = true;       // clear auto-placed foliage on roads
        float foliageMinDistance = 0.8f;// min distance from road edge before foliage starts
        float foliageEdgeNoise = 1.5f;  // organic noise variation on the clearance edge
        float foliageFalloffDistance = 3.0f; // distance over which foliage density fades in
        uint32_t seed = 2026u;
        bool operator==(const TerrainRoadSettings&) const = default;
    };
    struct TerrainRoadSystem
    {
        std::string name{};
        int count = 2;
        float width = 3.5f;
        float blendWidth = 2.5f;
        float curviness = 0.28f;
        float heightOffset = 0.05f;
        int paintLayer = -1;
        bool clearFoliage = true;
        float foliageMinDistance = 0.8f;
        float foliageEdgeNoise = 1.5f;
        float foliageFalloffDistance = 3.0f;
        uint32_t seed = 2026u;
        bool operator==(const TerrainRoadSystem&) const = default;
    };
    constexpr int TerrainMaxRoadSystems = 32;
    struct TerrainObjectFootprint
    {
        float centerX = 0.0f, centerZ = 0.0f;
        float targetHeight = 0.0f;
        float halfWidth = 2.0f, halfDepth = 2.0f;
        float rightX = 1.0f, rightZ = 0.0f;
        float blendRadius = 4.0f;
        bool clearFoliage = true;
    };
    struct TerrainSplinePoint
    {
        float x = 0.0f, y = 0.0f, z = 0.0f;
    };
    struct TerrainSplineData
    {
        int mode = 1; // 0 = River, 1 = Road, 2 = MountainRange, 3 = LakeCircle
        bool followTerrain = true;
        std::vector<TerrainSplinePoint> points;
        float width = 4.0f;
        float blendWidth = 4.0f;
        bool clearFoliage = true;
        // River
        float riverDepth = 3.0f;
        float riverBankSlope = 1.6f;
        float riverBedNoise = 0.25f;
        int riverPaintLayer = -1;
        // Road
        float roadHeightOffset = 0.05f;
        float roadFlatMargin = 1.5f;
        float roadBlendSteepness = 1.0f;
        int roadPaintLayer = -1;
        float roadFoliageMinDistance = 0.8f;
        float roadFoliageEdgeNoise = 1.5f;
        float roadFoliageFalloffDistance = 3.0f;
        // Mountain range
        float mountainHeight = 18.0f;
        float mountainRidgeSharpness = 1.4f;
        float mountainNoiseStrength = 0.45f;
        float mountainNoiseFrequency = 0.08f;
        int mountainPaintLayer = -1;
        uint32_t mountainSeed = 1337u;
        // Lake Circle (closed loop)
        float lakeDepth = 5.0f;
        float lakeBankSlope = 1.35f;
        float lakeBedNoise = 0.35f;
        int lakePaintLayer = -1;
    };
    struct TerrainModifier
    {
        bool enabled = true;
        std::string name{};
        TerrainModifierType type = TerrainModifierType::FbmNoise;
        TerrainModifierBlend blend = TerrainModifierBlend::Add;
        float strength = 12.0f;
        float frequency = 0.02f;
        int octaves = 5;
        float lacunarity = 2.0f;
        float gain = 0.5f;
        float parameterA = 0.5f;
        float parameterB = 0.35f;
        uint32_t seed = 1337u;
        bool operator==(const TerrainModifier&) const = default;
    };
    struct TerrainGeneratorSettings
    {
        float baseHeight = 0.0f;
        float heightScale = 1.0f;
        uint32_t seed = 1337u;
        std::vector<TerrainModifier> modifiers;
        bool operator==(const TerrainGeneratorSettings&) const = default;
    };
    const char* TerrainModifierTypeName(TerrainModifierType aType);
    const char* TerrainModifierBlendName(TerrainModifierBlend aBlend);
    const char* TerrainTemplateName(TerrainTemplate aTemplate);
    const char* TerrainTemplateDescription(TerrainTemplate aTemplate);
    TerrainGeneratorSettings BuildTerrainTemplate(TerrainTemplate aTemplate, uint32_t aSeed = 1337u);

    struct TerrainWind
    {
        bool enabled=true;
        float direction=45.f, strength=.18f, speed=1.f, gust=.35f;
        // Horizontal displacement per unit of plant height, in terrain-local X/Z.
        std::array<float,2> Sample(float x,float z,double seconds,float influence) const;
        bool IsValid() const;
        bool operator==(const TerrainWind&) const = default;
    };
    enum class TerrainWaterStyle : int
    {
        Stylized = 0,
        Realistic = 1,
        CelShaded = 2,
        Custom = 3
    };
    struct TerrainWaterSettings
    {
        bool enabled = false;
        float level = 0.0f;
        bool extendWater = false;
        float extendRange = 200.0f;
        TerrainWaterStyle style = TerrainWaterStyle::Stylized;
        std::string customShader;
        float waveHeight = 0.18f;
        float waveSpeed = 1.0f;
        float waveScale = 0.25f;
        float opacity = 0.86f;
        float foamWidth = 1.35f;
        std::array<float, 3> shallowColor{ 0.18f, 0.72f, 0.78f };
        std::array<float, 3> deepColor{ 0.04f, 0.22f, 0.42f };
        std::array<float, 3> foamColor{ 0.94f, 0.97f, 1.0f };
        bool IsValid() const;
        bool operator==(const TerrainWaterSettings&) const = default;
    };
    struct TerrainFogSettings
    {
        bool enabled = false;
        float minHeight = -5.0f;
        float maxHeight = 14.0f;
        float edgeSoftness = 4.0f;
        float density = 0.04f;
        float startDistance = 4.0f;
        float maxOpacity = 0.90f;
        std::array<float, 3> color{ 0.82f, 0.88f, 0.94f };
        bool IsValid() const;
        bool operator==(const TerrainFogSettings&) const = default;
    };
    const char* TerrainWaterStyleName(TerrainWaterStyle aStyle);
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
        TerrainWaterSettings water;
        TerrainFogSettings fog;
        std::array<std::string,4> layers;
        std::array<std::array<float,2>,4> layerTileSizes{};
        bool textureListsEnabled = false;
        TerrainBaseSettings baseTexture;
        std::vector<TerrainTexture> paintTextures;
        std::vector<TerrainPlantSpecies> species;
        std::array<std::string,3> plantAssets;
        std::array<std::string,3> plantTextures;
        std::string brushAsset;
        bool autoGenerate = false;
        bool enabled = true;
        TerrainGeneratorSettings generator;
        TerrainRoadSettings roads;
        std::vector<TerrainRoadSystem> roadSystems;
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

    struct TerrainHeightmapImport
    {
        uint32_t width = 0;
        uint32_t height = 0;
        std::vector<float> values; // row-major normalized [0..1] elevations
        float sizeX = 256.0f;      // target local X size (Z preserves aspect ratio)
        float minHeight = -4.0f;   // height mapped to 0.0
        float maxHeight = 36.0f;   // height mapped to 1.0
        bool autoSmooth = true;    // smooths low-quality / 8-bit stepped heightmaps
        int smoothPasses = 2;      // 1..6 separable Gaussian passes
        bool autoChunk = true;     // auto-picks chunksX, chunksZ, and cellSize
        bool flipX = false;        // mirror heightmap horizontally (X axis)
        bool flipY = true;         // mirror heightmap vertically (image top -> +Z)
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
        void RebuildAutoFoliage(int speciesIndex=-1);
        void GenerateTerrain();
        void GenerateRoads();
        int AddRoadSystem(const TerrainRoadSystem& aSystem);
        bool RemoveRoadSystem(int aIndex);
        void ClearRoadSystems();
        void RebuildRoadSystems();
        bool ApplyFootprints(const std::vector<TerrainObjectFootprint>& aFootprints);
        bool ApplySplines(const std::vector<TerrainSplineData>& aSplines, bool aRefreshFoliage = true);
        void BakeGeneratedTerrain();
        bool ApplyTerrainTemplate(TerrainTemplate aTemplate);
        void ImportHeightmap(const TerrainHeightmapImport& anImport);
        static std::vector<float> BuildEarthHeightmap(uint32_t aWidth = 512, uint32_t aHeight = 256);
        static void ComputeAutoChunking(
            float aSizeX,
            uint32_t aSrcWidth,
            uint32_t aSrcHeight,
            int& outChunksX,
            int& outChunksZ,
            float& outCellSize);
        void MigrateLegacySpecies();
        // Combined when both resolutions match; otherwise samples stores only
        // height and textureSamples stores paint on its independent lattice.
        std::map<int,TerrainSample> samples, textureSamples;
        // Sparse backups taken before applying generated road systems so removing
        // or clearing road systems restores the exact underlying terrain.
        std::map<int,float> roadBaseHeights;
        std::map<int,std::array<float,TerrainMaxPaintTextures>> roadBasePaint;
        // Sparse backup taken before applying TerrainObject footprints so moving,
        // resizing, disabling, or deleting a house restores its old ground.
        std::map<int,float> objectBaseHeights;
        // Sparse backup taken before applying TerrainSpline components so editing,
        // moving, disabling, or deleting a spline restores its old ground & paint.
        std::map<int,float> splineBaseHeights;
        std::map<int,std::array<float,TerrainMaxPaintTextures>> splineBasePaint;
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
        void ApplySingleRoadSystem(const TerrainRoadSystem& aSystem,bool aRecordBase);
        void RestoreRoadBase();
        void RestoreObjectBase();
        int AutomaticBaseSlotAt(int x,int z,float sampleHeight) const;
        TerrainGroundWeights SurfaceWeightsForSample(const TerrainSample& sample,int x,int z,int baseSlot) const;
        std::map<int,TerrainSurfaceRegion> surfaceDirtyRegions;
        std::map<int,TerrainFoliageRegion> foliageDirtyRegions;
    };
}
