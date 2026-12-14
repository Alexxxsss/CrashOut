#pragma once
#include "TerrainData.h"
#include <External/nlohmann/json.hpp>
#include <stdexcept>
#include <utility>

namespace CrashOut
{
    // Scene, prefab and clipboard all share this codec. GPU caches, revisions
    // and brush session state are deliberately absent from the saved data.
    inline nlohmann::json EncodeTerrain(const TerrainData& t)
    {
        t.Validate();
        using Json=nlohmann::json;
        Json species=Json::array(), plants=Json::array();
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
                {"spacing",s.spacing},{"width",s.width},{"height",s.height},{"y_offset",s.yOffset}});
        for(const auto& p:t.plants)
            plants.push_back({{"x",p.x},{"z",p.z},{"yaw",p.yaw},{"scale",p.scale},{"kind",p.kind},{"species",p.species}});
        Json result={{"chunks_x",t.chunksX},{"chunks_z",t.chunksZ},{"cell_size",t.cellSize},
            {"height_resolution",t.heightResolution},{"texture_resolution",t.textureResolution},
            {"auto_streaming",t.autoStreaming},{"lod_enabled",t.lodEnabled},{"cast_shadows",t.castShadows},
            {"wind",{{"enabled",t.wind.enabled},{"direction",t.wind.direction},{"strength",t.wind.strength},{"speed",t.wind.speed},{"gust",t.wind.gust}}},
            {"load_radius",t.loadRadius},{"lod_distance",t.lodDistance},{"texture_tiling",t.textureTiling},
            {"foliage_distance",t.foliageDistance},{"tree_distance",t.treeDistance},
            {"layers",t.layers},{"layer_tile_sizes",t.layerTileSizes},{"plant_assets",t.plantAssets},{"plant_textures",t.plantTextures},
            {"brush_asset",t.brushAsset},{"samples",encodeGrid(t.samples)},
            {"species",std::move(species)},{"plants",std::move(plants)}};
        if(t.SeparateTextureMap()) result["texture_samples"]=encodeGrid(t.textureSamples);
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
        decodeGrid("samples",t.samples,t.HeightStride());
        if(t.SeparateTextureMap()) decodeGrid("texture_samples",t.textureSamples,t.TextureStride());
        else if(j.contains("texture_samples"))
            throw std::runtime_error("Unexpected separate terrain texture map");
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
            t.species.push_back(std::move(type));
        }
        for(const auto& p:list("plants",100000))
            t.plants.push_back({p.at("x").get<float>(),p.at("z").get<float>(),p.at("yaw").get<float>(),
                p.at("scale").get<float>(),p.at("kind").get<int>(),p.at("species").get<int>()});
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
