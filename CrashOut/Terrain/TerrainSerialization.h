#pragma once
#include "TerrainData.h"
#include <External/nlohmann/json.hpp>
#include <cstring>
#include <stdexcept>
#include <utility>

namespace CrashOut
{
    namespace TerrainCodec
    {
        inline std::string EncodeBase64(const uint8_t* someData, size_t aSize)
        {
            static constexpr char kAlphabet[] =
                "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
            std::string out;
            out.reserve(((aSize + 2) / 3) * 4);
            size_t i = 0;
            while (i + 3 <= aSize)
            {
                const uint32_t v = (uint32_t(someData[i]) << 16) |
                                   (uint32_t(someData[i + 1]) << 8) |
                                   uint32_t(someData[i + 2]);
                out.push_back(kAlphabet[(v >> 18) & 63]);
                out.push_back(kAlphabet[(v >> 12) & 63]);
                out.push_back(kAlphabet[(v >> 6) & 63]);
                out.push_back(kAlphabet[v & 63]);
                i += 3;
            }
            if (i < aSize)
            {
                const uint32_t v = (uint32_t(someData[i]) << 16) |
                                   ((i + 1 < aSize) ? (uint32_t(someData[i + 1]) << 8) : 0u);
                out.push_back(kAlphabet[(v >> 18) & 63]);
                out.push_back(kAlphabet[(v >> 12) & 63]);
                out.push_back((i + 1 < aSize) ? kAlphabet[(v >> 6) & 63] : '=');
                out.push_back('=');
            }
            return out;
        }

        inline std::vector<uint8_t> DecodeBase64(const std::string& aText)
        {
            auto valueOf = [](unsigned char c) -> int
            {
                if (c >= 'A' && c <= 'Z') return c - 'A';
                if (c >= 'a' && c <= 'z') return c - 'a' + 26;
                if (c >= '0' && c <= '9') return c - '0' + 52;
                if (c == '+') return 62;
                if (c == '/') return 63;
                return -1;
            };
            if (aText.empty())
            {
                return {};
            }
            if ((aText.size() % 4) != 0)
            {
                throw std::runtime_error("Invalid base64 terrain data length");
            }
            std::vector<uint8_t> out;
            out.reserve((aText.size() / 4) * 3);
            for (size_t i = 0; i < aText.size(); i += 4)
            {
                const char c0 = aText[i];
                const char c1 = aText[i + 1];
                const char c2 = aText[i + 2];
                const char c3 = aText[i + 3];
                const int v0 = valueOf(static_cast<unsigned char>(c0));
                const int v1 = valueOf(static_cast<unsigned char>(c1));
                const int v2 = (c2 == '=') ? 0 : valueOf(static_cast<unsigned char>(c2));
                const int v3 = (c3 == '=') ? 0 : valueOf(static_cast<unsigned char>(c3));
                if (v0 < 0 || v1 < 0 || (c2 != '=' && v2 < 0) || (c3 != '=' && v3 < 0))
                {
                    throw std::runtime_error("Invalid base64 terrain data character");
                }
                const uint32_t v = (uint32_t(v0) << 18) | (uint32_t(v1) << 12) | (uint32_t(v2) << 6) | uint32_t(v3);
                out.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
                if (c2 != '=') out.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
                if (c3 != '=') out.push_back(static_cast<uint8_t>(v & 0xFF));
            }
            return out;
        }

        inline std::string EncodeSamples(const std::map<int, TerrainSample>& aGrid, bool anIncludePaint)
        {
            const size_t stride = sizeof(int32_t) + sizeof(float) + sizeof(float) * 4 +
                (anIncludePaint ? sizeof(float) * TerrainMaxPaintTextures : 0);
            std::vector<uint8_t> raw;
            raw.resize(aGrid.size() * stride);
            uint8_t* ptr = raw.data();
            for (const auto& [key, s] : aGrid)
            {
                const int32_t k = static_cast<int32_t>(key);
                std::memcpy(ptr, &k, sizeof(k)); ptr += sizeof(k);
                std::memcpy(ptr, &s.height, sizeof(s.height)); ptr += sizeof(s.height);
                std::memcpy(ptr, s.weights.data(), sizeof(float) * 4); ptr += sizeof(float) * 4;
                if (anIncludePaint)
                {
                    std::memcpy(ptr, s.paintWeights.data(), sizeof(float) * TerrainMaxPaintTextures);
                    ptr += sizeof(float) * TerrainMaxPaintTextures;
                }
            }
            return EncodeBase64(raw.data(), raw.size());
        }

        inline void DecodeSamples(const std::string& aEncoded, bool anIncludePaint, size_t aMaxCount, std::map<int, TerrainSample>& outGrid)
        {
            const size_t stride = sizeof(int32_t) + sizeof(float) + sizeof(float) * 4 +
                (anIncludePaint ? sizeof(float) * TerrainMaxPaintTextures : 0);
            const auto raw = DecodeBase64(aEncoded);
            if ((raw.size() % stride) != 0)
            {
                throw std::runtime_error("Corrupt terrain samples binary block");
            }
            const size_t count = raw.size() / stride;
            if (count > aMaxCount)
            {
                throw std::runtime_error("Terrain samples exceed stride limit");
            }
            const uint8_t* ptr = raw.data();
            for (size_t i = 0; i < count; ++i)
            {
                int32_t k = 0;
                TerrainSample s;
                std::memcpy(&k, ptr, sizeof(k)); ptr += sizeof(k);
                std::memcpy(&s.height, ptr, sizeof(s.height)); ptr += sizeof(s.height);
                std::memcpy(s.weights.data(), ptr, sizeof(float) * 4); ptr += sizeof(float) * 4;
                if (anIncludePaint)
                {
                    std::memcpy(s.paintWeights.data(), ptr, sizeof(float) * TerrainMaxPaintTextures);
                    ptr += sizeof(float) * TerrainMaxPaintTextures;
                }
                if (!outGrid.emplace(static_cast<int>(k), s).second)
                {
                    throw std::runtime_error("Duplicate terrain sample");
                }
            }
        }

        inline std::string EncodePlants(const std::vector<TerrainPlant>& somePlants)
        {
            const size_t stride = sizeof(float) * 4 + sizeof(int32_t) * 2;
            std::vector<uint8_t> raw;
            raw.resize(somePlants.size() * stride);
            uint8_t* ptr = raw.data();
            for (const auto& p : somePlants)
            {
                std::memcpy(ptr, &p.x, sizeof(float)); ptr += sizeof(float);
                std::memcpy(ptr, &p.z, sizeof(float)); ptr += sizeof(float);
                std::memcpy(ptr, &p.yaw, sizeof(float)); ptr += sizeof(float);
                std::memcpy(ptr, &p.scale, sizeof(float)); ptr += sizeof(float);
                const int32_t k = static_cast<int32_t>(p.kind);
                const int32_t sp = static_cast<int32_t>(p.species);
                std::memcpy(ptr, &k, sizeof(int32_t)); ptr += sizeof(int32_t);
                std::memcpy(ptr, &sp, sizeof(int32_t)); ptr += sizeof(int32_t);
            }
            return EncodeBase64(raw.data(), raw.size());
        }

        inline void DecodePlants(const std::string& aEncoded, std::vector<TerrainPlant>& outPlants)
        {
            const size_t stride = sizeof(float) * 4 + sizeof(int32_t) * 2;
            const auto raw = DecodeBase64(aEncoded);
            if ((raw.size() % stride) != 0)
            {
                throw std::runtime_error("Corrupt terrain plants binary block");
            }
            const size_t count = raw.size() / stride;
            if (count > TerrainMaxPlants)
            {
                throw std::runtime_error("Terrain plants exceed limit");
            }
            outPlants.reserve(count);
            const uint8_t* ptr = raw.data();
            for (size_t i = 0; i < count; ++i)
            {
                TerrainPlant p;
                int32_t k = 0, sp = -1;
                std::memcpy(&p.x, ptr, sizeof(float)); ptr += sizeof(float);
                std::memcpy(&p.z, ptr, sizeof(float)); ptr += sizeof(float);
                std::memcpy(&p.yaw, ptr, sizeof(float)); ptr += sizeof(float);
                std::memcpy(&p.scale, ptr, sizeof(float)); ptr += sizeof(float);
                std::memcpy(&k, ptr, sizeof(int32_t)); ptr += sizeof(int32_t);
                std::memcpy(&sp, ptr, sizeof(int32_t)); ptr += sizeof(int32_t);
                p.kind = static_cast<int>(k);
                p.species = static_cast<int>(sp);
                outPlants.push_back(p);
            }
        }

        inline std::string EncodeHeightMap(const std::map<int, float>& aMap)
        {
            const size_t stride = sizeof(int32_t) + sizeof(float);
            std::vector<uint8_t> raw;
            raw.resize(aMap.size() * stride);
            uint8_t* ptr = raw.data();
            for (const auto& [k, v] : aMap)
            {
                const int32_t key = static_cast<int32_t>(k);
                std::memcpy(ptr, &key, sizeof(key)); ptr += sizeof(key);
                std::memcpy(ptr, &v, sizeof(v)); ptr += sizeof(v);
            }
            return EncodeBase64(raw.data(), raw.size());
        }

        inline void DecodeHeightMap(const std::string& aEncoded, std::map<int, float>& outMap)
        {
            const size_t stride = sizeof(int32_t) + sizeof(float);
            const auto raw = DecodeBase64(aEncoded);
            if ((raw.size() % stride) != 0)
            {
                throw std::runtime_error("Corrupt terrain backup height binary block");
            }
            const size_t count = raw.size() / stride;
            const uint8_t* ptr = raw.data();
            for (size_t i = 0; i < count; ++i)
            {
                int32_t key = 0;
                float v = 0.0f;
                std::memcpy(&key, ptr, sizeof(key)); ptr += sizeof(key);
                std::memcpy(&v, ptr, sizeof(v)); ptr += sizeof(v);
                outMap.emplace(static_cast<int>(key), v);
            }
        }

        inline std::string EncodePaintMap(const std::map<int, std::array<float, TerrainMaxPaintTextures>>& aMap)
        {
            const size_t stride = sizeof(int32_t) + sizeof(float) * TerrainMaxPaintTextures;
            std::vector<uint8_t> raw;
            raw.resize(aMap.size() * stride);
            uint8_t* ptr = raw.data();
            for (const auto& [k, pw] : aMap)
            {
                const int32_t key = static_cast<int32_t>(k);
                std::memcpy(ptr, &key, sizeof(key)); ptr += sizeof(key);
                std::memcpy(ptr, pw.data(), sizeof(float) * TerrainMaxPaintTextures);
                ptr += sizeof(float) * TerrainMaxPaintTextures;
            }
            return EncodeBase64(raw.data(), raw.size());
        }

        inline void DecodePaintMap(const std::string& aEncoded, std::map<int, std::array<float, TerrainMaxPaintTextures>>& outMap)
        {
            const size_t stride = sizeof(int32_t) + sizeof(float) * TerrainMaxPaintTextures;
            const auto raw = DecodeBase64(aEncoded);
            if ((raw.size() % stride) != 0)
            {
                throw std::runtime_error("Corrupt terrain backup paint binary block");
            }
            const size_t count = raw.size() / stride;
            const uint8_t* ptr = raw.data();
            for (size_t i = 0; i < count; ++i)
            {
                int32_t key = 0;
                std::array<float, TerrainMaxPaintTextures> pw{};
                std::memcpy(&key, ptr, sizeof(key)); ptr += sizeof(key);
                std::memcpy(pw.data(), ptr, sizeof(float) * TerrainMaxPaintTextures);
                ptr += sizeof(float) * TerrainMaxPaintTextures;
                outMap.emplace(static_cast<int>(key), pw);
            }
        }
    }

    // Scene, prefab and clipboard all share this codec. GPU caches, revisions
    // and brush session state are deliberately absent from the saved data.
    // Pass aCompactBinary = true for fast scene/prefab saves (10-30x faster).
    inline nlohmann::json EncodeTerrain(const TerrainData& t, bool aCompactBinary = false)
    {
        t.Validate();
        using Json=nlohmann::json;
        Json species=Json::array();
        auto encodeGrid=[&](const std::map<int,TerrainSample>& grid)
        {
            Json samples=Json::array();
            for(const auto& [key,s]:grid)
            {
                Json sample={{"key",key},{"height",s.height},{"weights",s.weights}};
                if(t.textureListsEnabled) sample["paint_weights"]=s.paintWeights;
                samples.push_back(std::move(sample));
            }
            return samples;
        };
        for(const auto& s:t.species)
            species.push_back({{"kind",s.kind},{"asset",s.asset},{"diffuse",s.diffuse},{"name",s.name},
                {"billboard",s.billboard},{"cross_planes",s.crossPlanes},{"random_rotation",s.randomRotation},
                {"cast_shadows",s.castShadows},{"align_to_ground",s.alignToGround},{"color",s.color},{"ground_blend",s.groundBlend},
                {"alpha_cutoff",s.alphaCutoff},{"wind_influence",s.windInfluence},{"min_scale",s.minScale},{"max_scale",s.maxScale},
                {"spacing",s.spacing},{"width",s.width},{"height",s.height},{"y_offset",s.yOffset},
                {"auto_place",s.autoPlace},{"auto_place_mode",static_cast<int>(s.autoPlaceMode)},
                {"auto_min_height",s.autoMinHeight},{"auto_max_height",s.autoMaxHeight},
                {"auto_min_steepness",s.autoMinSteepness},{"auto_max_steepness",s.autoMaxSteepness},
                {"auto_density",s.autoDensity},{"auto_seed",s.autoSeed}});
        Json result={{"chunks_x",t.chunksX},{"chunks_z",t.chunksZ},{"cell_size",t.cellSize},
            {"height_resolution",t.heightResolution},{"texture_resolution",t.textureResolution},
            {"auto_streaming",t.autoStreaming},{"lod_enabled",t.lodEnabled},{"cast_shadows",t.castShadows},
            {"wind",{{"enabled",t.wind.enabled},{"direction",t.wind.direction},{"strength",t.wind.strength},{"speed",t.wind.speed},{"gust",t.wind.gust}}},
            {"load_radius",t.loadRadius},{"lod_distance",t.lodDistance},{"texture_tiling",t.textureTiling},
            {"foliage_distance",t.foliageDistance},{"tree_distance",t.treeDistance},
            {"layers",t.layers},{"layer_tile_sizes",t.layerTileSizes},{"plant_assets",t.plantAssets},{"plant_textures",t.plantTextures},
            {"brush_asset",t.brushAsset},{"auto_generate",t.autoGenerate},{"enabled",t.enabled},
            {"species",std::move(species)}};
        if(aCompactBinary)
        {
            result["samples_bin"] = TerrainCodec::EncodeSamples(t.samples, t.textureListsEnabled);
            result["plants_bin"] = TerrainCodec::EncodePlants(t.plants);
        }
        else
        {
            Json plants=Json::array();
            for(const auto& p:t.plants)
                plants.push_back({{"x",p.x},{"z",p.z},{"yaw",p.yaw},{"scale",p.scale},{"kind",p.kind},{"species",p.species}});
            result["samples"] = encodeGrid(t.samples);
            result["plants"] = std::move(plants);
        }
        if(t.water != TerrainWaterSettings{})
        {
            result["water"] = {
                {"enabled", t.water.enabled},
                {"level", t.water.level},
                {"extend_water", t.water.extendWater},
                {"extend_range", t.water.extendRange},
                {"style", static_cast<int>(t.water.style)},
                {"custom_shader", t.water.customShader},
                {"wave_height", t.water.waveHeight},
                {"wave_speed", t.water.waveSpeed},
                {"wave_scale", t.water.waveScale},
                {"opacity", t.water.opacity},
                {"foam_width", t.water.foamWidth},
                {"shallow_color", t.water.shallowColor},
                {"deep_color", t.water.deepColor},
                {"foam_color", t.water.foamColor}
            };
        }
        if(t.fog != TerrainFogSettings{})
        {
            result["fog"] = {
                {"enabled", t.fog.enabled},
                {"min_height", t.fog.minHeight},
                {"max_height", t.fog.maxHeight},
                {"edge_softness", t.fog.edgeSoftness},
                {"density", t.fog.density},
                {"start_distance", t.fog.startDistance},
                {"max_opacity", t.fog.maxOpacity},
                {"color", t.fog.color}
            };
        }
        if(t.autoGenerate || !t.generator.modifiers.empty() || t.generator.baseHeight!=0.f ||
            t.generator.heightScale!=1.f || t.generator.seed!=1337u)
        {
            Json modifiers=Json::array();
            for(const auto& mod:t.generator.modifiers)
            {
                modifiers.push_back({
                    {"enabled",mod.enabled},{"name",mod.name},
                    {"type",static_cast<int>(mod.type)},{"blend",static_cast<int>(mod.blend)},
                    {"strength",mod.strength},{"frequency",mod.frequency},{"octaves",mod.octaves},
                    {"lacunarity",mod.lacunarity},{"gain",mod.gain},
                    {"parameter_a",mod.parameterA},{"parameter_b",mod.parameterB},{"seed",mod.seed}
                });
            }
            result["generator"]={
                {"base_height",t.generator.baseHeight},{"height_scale",t.generator.heightScale},
                {"seed",t.generator.seed},{"modifiers",std::move(modifiers)}
            };
        }
        if(t.roads.enabled || t.roads.paintLayer>=0)
        {
            result["roads"]={
                {"enabled",t.roads.enabled},{"count",t.roads.count},
                {"width",t.roads.width},{"blend_width",t.roads.blendWidth},
                {"curviness",t.roads.curviness},{"height_offset",t.roads.heightOffset},
                {"paint_layer",t.roads.paintLayer},{"clear_foliage",t.roads.clearFoliage},
                {"foliage_min_distance",t.roads.foliageMinDistance},
                {"foliage_edge_noise",t.roads.foliageEdgeNoise},
                {"foliage_falloff_distance",t.roads.foliageFalloffDistance},
                {"seed",t.roads.seed}
            };
        }
        if(!t.roadSystems.empty())
        {
            Json roadList=Json::array();
            for(const auto& sys:t.roadSystems)
            {
                roadList.push_back({
                    {"name",sys.name},{"count",sys.count},{"width",sys.width},
                    {"blend_width",sys.blendWidth},{"curviness",sys.curviness},
                    {"height_offset",sys.heightOffset},{"paint_layer",sys.paintLayer},
                    {"clear_foliage",sys.clearFoliage},
                    {"foliage_min_distance",sys.foliageMinDistance},
                    {"foliage_edge_noise",sys.foliageEdgeNoise},
                    {"foliage_falloff_distance",sys.foliageFalloffDistance},
                    {"seed",sys.seed}
                });
            }
            result["road_systems"]=std::move(roadList);
            if(!t.roadBaseHeights.empty())
            {
                if(aCompactBinary)
                {
                    result["road_base_heights_bin"] = TerrainCodec::EncodeHeightMap(t.roadBaseHeights);
                }
                else
                {
                    Json baseH=Json::array();
                    for(const auto& [k,v]:t.roadBaseHeights)
                    {
                        baseH.push_back({k,v});
                    }
                    result["road_base_heights"]=std::move(baseH);
                }
            }
            if(!t.roadBasePaint.empty())
            {
                if(aCompactBinary)
                {
                    result["road_base_paint_bin"] = TerrainCodec::EncodePaintMap(t.roadBasePaint);
                }
                else
                {
                    Json baseP=Json::array();
                    for(const auto& [k,v]:t.roadBasePaint)
                    {
                        baseP.push_back({{"key",k},{"weights",v}});
                    }
                    result["road_base_paint"]=std::move(baseP);
                }
            }
        }
        if(!t.objectBaseHeights.empty())
        {
            if(aCompactBinary)
            {
                result["object_base_heights_bin"] = TerrainCodec::EncodeHeightMap(t.objectBaseHeights);
            }
            else
            {
                Json objBaseH=Json::array();
                for(const auto& [k,v]:t.objectBaseHeights)
                {
                    objBaseH.push_back({k,v});
                }
                result["object_base_heights"]=std::move(objBaseH);
            }
        }
        if(!t.splineBaseHeights.empty())
        {
            if(aCompactBinary)
            {
                result["spline_base_heights_bin"] = TerrainCodec::EncodeHeightMap(t.splineBaseHeights);
            }
            else
            {
                Json splBaseH=Json::array();
                for(const auto& [k,v]:t.splineBaseHeights)
                {
                    splBaseH.push_back({k,v});
                }
                result["spline_base_heights"]=std::move(splBaseH);
            }
        }
        if(!t.splineBasePaint.empty())
        {
            if(aCompactBinary)
            {
                result["spline_base_paint_bin"] = TerrainCodec::EncodePaintMap(t.splineBasePaint);
            }
            else
            {
                Json splBaseP=Json::array();
                for(const auto& [k,v]:t.splineBasePaint)
                {
                    splBaseP.push_back({{"key",k},{"weights",v}});
                }
                result["spline_base_paint"]=std::move(splBaseP);
            }
        }
        if(t.SeparateTextureMap())
        {
            if(aCompactBinary)
            {
                result["texture_samples_bin"] = TerrainCodec::EncodeSamples(t.textureSamples, t.textureListsEnabled);
            }
            else
            {
                result["texture_samples"]=encodeGrid(t.textureSamples);
            }
        }
        if(t.textureListsEnabled)
        {
            auto encodeTexture=[](const TerrainTexture& texture)->Json
            {
                return {{"asset",texture.asset},{"name",texture.name},{"tile_size",texture.tileSize},
                    {"fallback_color",texture.fallbackColor}};
            };
            Json rules=Json::array(), paint=Json::array();
            for(const auto& r:t.baseTexture.rules)
                rules.push_back({{"texture",encodeTexture(r.texture)},{"min_height",r.minHeight},
                    {"max_height",r.maxHeight},{"min_steepness",r.minSteepness},{"max_steepness",r.maxSteepness}});
            for(const auto& texture:t.paintTextures) paint.push_back(encodeTexture(texture));
            result["base_texture"]={{"mode",int(t.baseTexture.mode)},{"single",encodeTexture(t.baseTexture.single)},
                {"rules",std::move(rules)}};
            result["paint_textures"]=std::move(paint);
        }
        return result;
    }

    inline TerrainData DecodeTerrain(const nlohmann::json& j)
    {
        using Json=nlohmann::json;
        if(!j.is_object()) throw std::runtime_error("Expected terrain object");
        TerrainData t;
        // Defaults are retained for omitted optional fields.
        t.chunksX=j.value("chunks_x",t.chunksX);
        t.chunksZ=j.value("chunks_z",t.chunksZ);
        t.cellSize=j.value("cell_size",t.cellSize);
        t.heightResolution=j.value("height_resolution",t.heightResolution);
        t.textureResolution=j.value("texture_resolution",t.textureResolution);
        if(!ValidTerrainResolution(t.heightResolution)||!ValidTerrainResolution(t.textureResolution))
            throw std::runtime_error("Invalid terrain resolution");
        t.autoStreaming=j.value("auto_streaming",t.autoStreaming);
        t.lodEnabled=j.value("lod_enabled",t.lodEnabled);
        t.castShadows=j.value("cast_shadows",t.castShadows);
        t.loadRadius=j.value("load_radius",t.loadRadius);
        t.lodDistance=j.value("lod_distance",t.lodDistance);
        t.textureTiling=j.value("texture_tiling",t.textureTiling);
        t.foliageDistance=j.value("foliage_distance",t.foliageDistance);
        t.treeDistance=j.value("tree_distance",t.treeDistance);
        if(j.contains("wind"))
        {
            const auto& w=j.at("wind");
            t.wind.enabled=w.value("enabled",t.wind.enabled);
            t.wind.direction=w.value("direction",t.wind.direction);
            t.wind.strength=w.value("strength",t.wind.strength);
            t.wind.speed=w.value("speed",t.wind.speed);
            t.wind.gust=w.value("gust",t.wind.gust);
        }
        if(j.contains("water"))
        {
            const auto& w=j.at("water");
            t.water.enabled=w.value("enabled",t.water.enabled);
            t.water.level=w.value("level",t.water.level);
            t.water.extendWater=w.value("extend_water",t.water.extendWater);
            t.water.extendRange=w.value("extend_range",t.water.extendRange);
            t.water.style=static_cast<TerrainWaterStyle>(w.value("style",static_cast<int>(t.water.style)));
            t.water.customShader=w.value("custom_shader",t.water.customShader);
            t.water.waveHeight=w.value("wave_height",t.water.waveHeight);
            t.water.waveSpeed=w.value("wave_speed",t.water.waveSpeed);
            t.water.waveScale=w.value("wave_scale",t.water.waveScale);
            t.water.opacity=w.value("opacity",t.water.opacity);
            t.water.foamWidth=w.value("foam_width",t.water.foamWidth);
            if(w.contains("shallow_color")) t.water.shallowColor=w.at("shallow_color").get<std::array<float,3>>();
            if(w.contains("deep_color")) t.water.deepColor=w.at("deep_color").get<std::array<float,3>>();
            if(w.contains("foam_color")) t.water.foamColor=w.at("foam_color").get<std::array<float,3>>();
        }
        if(j.contains("fog"))
        {
            const auto& f=j.at("fog");
            t.fog.enabled=f.value("enabled",t.fog.enabled);
            t.fog.minHeight=f.value("min_height",t.fog.minHeight);
            t.fog.maxHeight=f.value("max_height",t.fog.maxHeight);
            t.fog.edgeSoftness=f.value("edge_softness",t.fog.edgeSoftness);
            t.fog.density=f.value("density",t.fog.density);
            t.fog.startDistance=f.value("start_distance",t.fog.startDistance);
            t.fog.maxOpacity=f.value("max_opacity",t.fog.maxOpacity);
            if(f.contains("color")) t.fog.color=f.at("color").get<std::array<float,3>>();
        }
        auto readArray=[&](const char* key,auto& out)
        {
            if(!j.contains(key)) return;
            const auto& a=j.at(key);
            if(!a.is_array()||a.size()!=out.size()) throw std::runtime_error("Invalid terrain asset array");
            for(size_t i=0;i<out.size();++i) a.at(i).get_to(out[i]);
        };
        readArray("layers",t.layers);
        readArray("layer_tile_sizes",t.layerTileSizes);
        readArray("plant_assets",t.plantAssets);
        readArray("plant_textures",t.plantTextures);
        t.brushAsset=j.value("brush_asset",t.brushAsset);
        t.autoGenerate=j.value("auto_generate",t.autoGenerate);
        t.enabled=j.value("enabled",true);
        if(j.contains("generator"))
        {
            const auto& gen=j.at("generator");
            t.generator.baseHeight=gen.value("base_height",t.generator.baseHeight);
            t.generator.heightScale=gen.value("height_scale",t.generator.heightScale);
            t.generator.seed=gen.value("seed",t.generator.seed);
            t.generator.modifiers.clear();
            if(gen.contains("modifiers"))
            {
                const auto& mods=gen.at("modifiers");
                if(!mods.is_array() || mods.size()>static_cast<size_t>(TerrainMaxModifiers))
                {
                    throw std::runtime_error("Invalid terrain generator modifiers");
                }
                for(const auto& m:mods)
                {
                    TerrainModifier mod;
                    mod.enabled=m.value("enabled",mod.enabled);
                    mod.name=m.value("name",mod.name);
                    mod.type=static_cast<TerrainModifierType>(m.value("type",static_cast<int>(mod.type)));
                    mod.blend=static_cast<TerrainModifierBlend>(m.value("blend",static_cast<int>(mod.blend)));
                    mod.strength=m.value("strength",mod.strength);
                    mod.frequency=m.value("frequency",mod.frequency);
                    mod.octaves=m.value("octaves",mod.octaves);
                    mod.lacunarity=m.value("lacunarity",mod.lacunarity);
                    mod.gain=m.value("gain",mod.gain);
                    mod.parameterA=m.value("parameter_a",mod.parameterA);
                    mod.parameterB=m.value("parameter_b",mod.parameterB);
                    mod.seed=m.value("seed",mod.seed);
                    t.generator.modifiers.push_back(std::move(mod));
                }
            }
        }
        if(j.contains("roads"))
        {
            const auto& r=j.at("roads");
            t.roads.enabled=r.value("enabled",t.roads.enabled);
            t.roads.count=r.value("count",t.roads.count);
            t.roads.width=r.value("width",t.roads.width);
            t.roads.blendWidth=r.value("blend_width",t.roads.blendWidth);
            t.roads.curviness=r.value("curviness",t.roads.curviness);
            t.roads.heightOffset=r.value("height_offset",t.roads.heightOffset);
            t.roads.paintLayer=r.value("paint_layer",t.roads.paintLayer);
            t.roads.clearFoliage=r.value("clear_foliage",t.roads.clearFoliage);
            t.roads.foliageMinDistance=r.value("foliage_min_distance",t.roads.foliageMinDistance);
            t.roads.foliageEdgeNoise=r.value("foliage_edge_noise",t.roads.foliageEdgeNoise);
            t.roads.foliageFalloffDistance=r.value("foliage_falloff_distance",t.roads.foliageFalloffDistance);
            t.roads.seed=r.value("seed",t.roads.seed);
        }
        if(j.contains("road_systems"))
        {
            const auto& roadList=j.at("road_systems");
            if(!roadList.is_array() || roadList.size()>static_cast<size_t>(TerrainMaxRoadSystems))
            {
                throw std::runtime_error("Invalid terrain road systems");
            }
            for(const auto& r:roadList)
            {
                TerrainRoadSystem sys;
                sys.name=r.value("name",sys.name);
                sys.count=r.value("count",sys.count);
                sys.width=r.value("width",sys.width);
                sys.blendWidth=r.value("blend_width",sys.blendWidth);
                sys.curviness=r.value("curviness",sys.curviness);
                sys.heightOffset=r.value("height_offset",sys.heightOffset);
                sys.paintLayer=r.value("paint_layer",sys.paintLayer);
                sys.clearFoliage=r.value("clear_foliage",sys.clearFoliage);
                sys.foliageMinDistance=r.value("foliage_min_distance",sys.foliageMinDistance);
                sys.foliageEdgeNoise=r.value("foliage_edge_noise",sys.foliageEdgeNoise);
                sys.foliageFalloffDistance=r.value("foliage_falloff_distance",sys.foliageFalloffDistance);
                sys.seed=r.value("seed",sys.seed);
                t.roadSystems.push_back(std::move(sys));
            }
            if(j.contains("road_base_heights_bin"))
            {
                TerrainCodec::DecodeHeightMap(j.at("road_base_heights_bin").get<std::string>(), t.roadBaseHeights);
            }
            else if(j.contains("road_base_heights"))
            {
                for(const auto& pair:j.at("road_base_heights"))
                {
                    if(pair.is_array() && pair.size()==2)
                    {
                        t.roadBaseHeights.emplace(pair.at(0).get<int>(),pair.at(1).get<float>());
                    }
                }
            }
            if(j.contains("road_base_paint_bin"))
            {
                TerrainCodec::DecodePaintMap(j.at("road_base_paint_bin").get<std::string>(), t.roadBasePaint);
            }
            else if(j.contains("road_base_paint"))
            {
                for(const auto& entry:j.at("road_base_paint"))
                {
                    std::array<float,TerrainMaxPaintTextures> pw{};
                    entry.at("weights").get_to(pw);
                    t.roadBasePaint.emplace(entry.at("key").get<int>(),pw);
                }
            }
        }
        if(j.contains("object_base_heights_bin"))
        {
            TerrainCodec::DecodeHeightMap(j.at("object_base_heights_bin").get<std::string>(), t.objectBaseHeights);
        }
        else if(j.contains("object_base_heights"))
        {
            for(const auto& pair:j.at("object_base_heights"))
            {
                if(pair.is_array() && pair.size()==2)
                {
                    t.objectBaseHeights.emplace(pair.at(0).get<int>(),pair.at(1).get<float>());
                }
            }
        }
        if(j.contains("spline_base_heights_bin"))
        {
            TerrainCodec::DecodeHeightMap(j.at("spline_base_heights_bin").get<std::string>(), t.splineBaseHeights);
        }
        else if(j.contains("spline_base_heights"))
        {
            for(const auto& pair:j.at("spline_base_heights"))
            {
                if(pair.is_array() && pair.size()==2)
                {
                    t.splineBaseHeights.emplace(pair.at(0).get<int>(),pair.at(1).get<float>());
                }
            }
        }
        if(j.contains("spline_base_paint_bin"))
        {
            TerrainCodec::DecodePaintMap(j.at("spline_base_paint_bin").get<std::string>(), t.splineBasePaint);
        }
        else if(j.contains("spline_base_paint"))
        {
            for(const auto& entry:j.at("spline_base_paint"))
            {
                std::array<float,TerrainMaxPaintTextures> pw{};
                entry.at("weights").get_to(pw);
                t.splineBasePaint.emplace(entry.at("key").get<int>(),pw);
            }
        }
        const Json empty=Json::array();
        auto list=[&](const char* key,size_t limit)->const Json&
        {
            const auto& a=j.contains(key)?j.at(key):empty;
            if(!a.is_array()||a.size()>limit) throw std::runtime_error("Invalid terrain list");
            return a;
        };
        if(j.contains("base_texture"))
        {
            t.textureListsEnabled=true;
            auto decodeTexture=[](const Json& value)
            {
                TerrainTexture texture;
                texture.asset=value.at("asset").get<std::string>();
                texture.name=value.value("name",texture.name);
                texture.fallbackColor=value.value("fallback_color",texture.fallbackColor);
                if(value.contains("tile_size"))
                {
                    const auto& size=value.at("tile_size");
                    if(!size.is_array()||size.size()!=2) throw std::runtime_error("Invalid terrain texture tile size");
                    size.get_to(texture.tileSize);
                }
                return texture;
            };
            const auto& base=j.at("base_texture");
            t.baseTexture.mode=TerrainBaseMode(base.at("mode").get<int>());
            t.baseTexture.single=decodeTexture(base.at("single"));
            const auto& rules=base.at("rules");
            if(!rules.is_array()||rules.size()>TerrainMaxBaseRules) throw std::runtime_error("Invalid base texture rules");
            for(const auto& r:rules)
                t.baseTexture.rules.push_back({decodeTexture(r.at("texture")),r.at("min_height").get<float>(),
                    r.at("max_height").get<float>(),r.at("min_steepness").get<float>(),r.at("max_steepness").get<float>()});
            for(const auto& texture:list("paint_textures",TerrainMaxPaintTextures))
                t.paintTextures.push_back(decodeTexture(texture));
        }
        auto decodeGrid=[&](const char* key,std::map<int,TerrainSample>& grid,int stride)
        {
            for(const auto& s:list(key,size_t(stride)*stride))
            {
                TerrainSample sample;
                sample.height=s.at("height").get<float>();
                const auto& weights=s.at("weights");
                if(!weights.is_array()||weights.size()!=sample.weights.size()) throw std::runtime_error("Invalid terrain weights");
                for(size_t i=0;i<sample.weights.size();++i) sample.weights[i]=weights.at(i).get<float>();
                if(s.contains("paint_weights"))
                {
                    const auto& paint=s.at("paint_weights");
                    if(!paint.is_array()||paint.size()!=sample.paintWeights.size()) throw std::runtime_error("Invalid paint weights");
                    paint.get_to(sample.paintWeights);
                }
                if(!grid.emplace(s.at("key").get<int>(),sample).second)
                    throw std::runtime_error("Duplicate terrain sample");
            }
        };
        if(j.contains("samples_bin"))
        {
            TerrainCodec::DecodeSamples(j.at("samples_bin").get<std::string>(), t.textureListsEnabled,
                size_t(t.HeightStride()) * t.HeightStride(), t.samples);
        }
        else
        {
            decodeGrid("samples",t.samples,t.HeightStride());
        }
        if(t.SeparateTextureMap())
        {
            if(j.contains("texture_samples_bin"))
            {
                TerrainCodec::DecodeSamples(j.at("texture_samples_bin").get<std::string>(), t.textureListsEnabled,
                    size_t(t.TextureStride()) * t.TextureStride(), t.textureSamples);
            }
            else
            {
                decodeGrid("texture_samples",t.textureSamples,t.TextureStride());
            }
        }
        else if(j.contains("texture_samples") || j.contains("texture_samples_bin"))
        {
            throw std::runtime_error("Unexpected separate terrain texture map");
        }
        for(const auto& s:list("species",1024))
        {
            TerrainPlantSpecies type{s.at("kind").get<int>(),s.at("asset").get<std::string>(),s.value("diffuse",std::string{})};
            type.name=s.value("name",type.name);
            type.billboard=s.value("billboard",type.billboard);
            type.crossPlanes=s.value("cross_planes",type.crossPlanes);
            type.randomRotation=s.value("random_rotation",type.randomRotation);
            type.castShadows=s.value("cast_shadows",type.castShadows);
            type.alignToGround=s.value("align_to_ground",type.alignToGround);
            type.color=s.value("color",type.color);
            type.groundBlend=s.value("ground_blend",type.groundBlend);
            type.alphaCutoff=s.value("alpha_cutoff",type.alphaCutoff);
            type.windInfluence=s.value("wind_influence",type.windInfluence);
            type.minScale=s.value("min_scale",type.minScale); type.maxScale=s.value("max_scale",type.maxScale);
            type.spacing=s.value("spacing",type.spacing);
            type.width=s.value("width",type.width); type.height=s.value("height",type.height); type.yOffset=s.value("y_offset",type.yOffset);
            type.autoPlace=s.value("auto_place",type.autoPlace);
            type.autoPlaceMode=static_cast<TerrainFoliagePlaceMode>(s.value("auto_place_mode",static_cast<int>(type.autoPlaceMode)));
            type.autoMinHeight=s.value("auto_min_height",type.autoMinHeight);
            type.autoMaxHeight=s.value("auto_max_height",type.autoMaxHeight);
            type.autoMinSteepness=s.value("auto_min_steepness",type.autoMinSteepness);
            type.autoMaxSteepness=s.value("auto_max_steepness",type.autoMaxSteepness);
            type.autoDensity=s.value("auto_density",type.autoDensity);
            type.autoSeed=s.value("auto_seed",type.autoSeed);
            t.species.push_back(std::move(type));
        }
        if(j.contains("plants_bin"))
        {
            TerrainCodec::DecodePlants(j.at("plants_bin").get<std::string>(), t.plants);
        }
        else
        {
            for(const auto& p:list("plants",TerrainMaxPlants))
                t.plants.push_back({p.at("x").get<float>(),p.at("z").get<float>(),p.at("yaw").get<float>(),
                    p.at("scale").get<float>(),p.at("kind").get<int>(),p.at("species").get<int>()});
        }
        t.Validate();
        if(!j.contains("layer_tile_sizes"))
        {
            // Old scenes stored the active asset slots separately from painted species.
            // Promote unpainted selections so they are not lost on upgrade.
            t.MigrateLegacySpecies();
        }
        return t;
    }
}
