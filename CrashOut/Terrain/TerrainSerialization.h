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
            species.push_back({{"kind",s.kind},{"asset",s.asset},{"diffuse",s.diffuse}});
        for(const auto& p:t.plants)
            plants.push_back({{"x",p.x},{"z",p.z},{"yaw",p.yaw},{"scale",p.scale},{"kind",p.kind},{"species",p.species}});
        return {{"chunks_x",t.chunksX},{"chunks_z",t.chunksZ},{"cell_size",t.cellSize},
            {"auto_streaming",t.autoStreaming},{"lod_enabled",t.lodEnabled},{"cast_shadows",t.castShadows},
            {"load_radius",t.loadRadius},{"lod_distance",t.lodDistance},{"texture_tiling",t.textureTiling},
            {"layers",t.layers},{"plant_assets",t.plantAssets},{"plant_textures",t.plantTextures},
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
        auto readArray=[&](const char* key,auto& out)
        {
            if(!j.contains(key)) return;
            const auto& a=j.at(key);
            if(!a.is_array()||a.size()!=out.size()) throw std::runtime_error("Invalid terrain asset array");
            for(size_t i=0;i<out.size();++i) a.at(i).get_to(out[i]);
        };
        readArray("layers",t.layers);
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
            t.species.push_back({s.at("kind").get<int>(),s.at("asset").get<std::string>(),s.value("diffuse",std::string{})});
        for(const auto& p:list("plants",100000))
            t.plants.push_back({p.at("x").get<float>(),p.at("z").get<float>(),p.at("yaw").get<float>(),
                p.at("scale").get<float>(),p.at("kind").get<int>(),p.at("species").get<int>()});
        t.Validate();
        return t;
    }
}
