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
        Json samples=Json::array(), species=Json::array(), plants=Json::array();
        for(const auto& [key,s]:t.samples)
            samples.push_back({{"key",key},{"height",s.height},{"weights",s.weights}});
        for(const auto& s:t.species)
            species.push_back({{"kind",s.kind},{"asset",s.asset},{"diffuse",s.diffuse},{"name",s.name},
                {"billboard",s.billboard},{"cross_planes",s.crossPlanes},{"random_rotation",s.randomRotation},
                {"cast_shadows",s.castShadows},{"align_to_ground",s.alignToGround},{"color",s.color},{"ground_blend",s.groundBlend},
                {"alpha_cutoff",s.alphaCutoff},{"wind_influence",s.windInfluence},{"min_scale",s.minScale},{"max_scale",s.maxScale},
                {"spacing",s.spacing},{"width",s.width},{"height",s.height},{"y_offset",s.yOffset}});
        for(const auto& p:t.plants)
            plants.push_back({{"x",p.x},{"z",p.z},{"yaw",p.yaw},{"scale",p.scale},{"kind",p.kind},{"species",p.species}});
        return {{"chunks_x",t.chunksX},{"chunks_z",t.chunksZ},{"cell_size",t.cellSize},
            {"auto_streaming",t.autoStreaming},{"lod_enabled",t.lodEnabled},{"cast_shadows",t.castShadows},
            {"wind",{{"enabled",t.wind.enabled},{"direction",t.wind.direction},{"strength",t.wind.strength},{"speed",t.wind.speed},{"gust",t.wind.gust}}},
            {"load_radius",t.loadRadius},{"lod_distance",t.lodDistance},{"texture_tiling",t.textureTiling},
            {"foliage_distance",t.foliageDistance},{"tree_distance",t.treeDistance},
            {"layers",t.layers},{"layer_tile_sizes",t.layerTileSizes},{"plant_assets",t.plantAssets},{"plant_textures",t.plantTextures},
            {"brush_asset",t.brushAsset},{"samples",std::move(samples)},
            {"species",std::move(species)},{"plants",std::move(plants)}};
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
        for(const auto& s:list("samples",size_t(TerrainStride)*TerrainStride))
        {
            TerrainSample sample;
            sample.height=s.at("height").get<float>();
            const auto& weights=s.at("weights");
            if(!weights.is_array()||weights.size()!=sample.weights.size()) throw std::runtime_error("Invalid terrain weights");
            for(size_t i=0;i<sample.weights.size();++i) sample.weights[i]=weights.at(i).get<float>();
            if(!t.samples.emplace(s.at("key").get<int>(),sample).second)
                throw std::runtime_error("Duplicate terrain sample");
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
