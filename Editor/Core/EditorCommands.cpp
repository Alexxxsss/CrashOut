#include "EditorCommands.h"
#include <algorithm>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace EditorHistory
{
    namespace
    {
        using namespace CrashOut;
        auto V3(const DirectX::XMFLOAT3& a) { return std::tuple(a.x,a.y,a.z); }
        auto V4(const DirectX::XMFLOAT4& a) { return std::tuple(a.x,a.y,a.z,a.w); }
        // Compare persisted fields, not runtime handles or object padding.
        auto Fields(const NameComponent& a) { return std::tie(a.name); }
        auto Fields(const TransformComponent& a) { return std::tuple(V3(a.position),V4(a.rotation),V3(a.scale)); }
        auto Fields(const RelationshipComponent& a) { return std::tie(a.parent); }
        auto Fields(const MeshComponent& a) { return std::tie(a.assetPath,a.castShadows); }
        auto Fields(const UICanvasComponent& a) { return std::tie(a.assetPath,a.enabled,a.sortOrder); }
        auto Fields(const AnimatorComponent& a) { return std::tie(a.graphPath,a.enabled,a.speed); }
        auto Fields(const CameraComponent& a)
        { return std::tuple(a.fov,a.nearPlane,a.farPlane,a.primary,a.backgroundMode,V3(a.backgroundColor),a.postFx); }
        auto Fields(const PostProcessComponent& a)
        {
            return std::tie(a.enabled,a.fxaa,a.autoExposure,a.exposure,a.contrast,a.saturation,a.temperature,
                a.bloom,a.bloomThreshold,a.ambientOcclusion,a.aoRadius,a.volumetricLight,a.volumetricDistance,
                a.depthOfField,a.focusDistance,a.focusRange,a.motionBlur,a.vignette,a.sharpening,
                a.colorGradingEnabled,a.bloomEnabled,a.ambientOcclusionEnabled,a.volumetricLightEnabled,
                a.depthOfFieldEnabled,a.motionBlurEnabled,a.vignetteEnabled,a.sharpeningEnabled);
        }
        auto Fields(const BoxColliderComponent& a)
        { return std::tuple(V3(a.halfExtents),V3(a.localOffset),a.isStatic,a.friction,a.restitution,a.density,a.isSensor); }
        auto Fields(const StandaloneBoxColliderComponent& a)
        { return std::tuple(V3(a.halfExtents),V3(a.localOffset),a.isSensor); }
        auto Fields(const SphereColliderComponent& a)
        { return std::tuple(a.radius,V3(a.localOffset),a.isStatic,a.friction,a.restitution,a.density,a.isSensor); }
        auto Fields(const MeshColliderComponent& a) { return std::tie(a.detail,a.friction,a.restitution); }
        auto Fields(const TerrainColliderComponent& a) { return std::tie(a.friction,a.restitution); }
        auto Fields(const DirectionalLightComponent& a)
        { return std::tuple(V3(a.direction),V3(a.color),a.intensity,a.enabled,a.castsShadows,a.shadowDistance); }
        auto Fields(const PointLightComponent& a) { return std::tuple(V3(a.color),a.intensity,a.range,a.enabled); }
        auto Fields(const SpotLightComponent& a)
        { return std::tuple(V3(a.direction),V3(a.color),a.intensity,a.range,a.innerAngleDegrees,a.outerAngleDegrees,a.enabled); }
        auto Fields(const AudioSourceComponent& a)
        { return std::tie(a.assetPath,a.playOnAwake,a.loop,a.spatial3D,a.volume,a.pitch,a.pan,a.maxDistance); }
        const ParticleSettings& Fields(const ParticleSystemComponent& a) { return a; }
        template<class T> bool Same(const T& a,const T& b) { return Fields(a)==Fields(b); }
        bool Same(const MaterialComponent& a,const MaterialComponent& b)
        {
            if(a.texturePath!=b.texturePath || a.assetPath!=b.assetPath || a.parts.size()!=b.parts.size()) return false;
            auto ia=a.parts.begin(),ib=b.parts.begin();
            for(;ia!=a.parts.end();++ia,++ib)
                if(ia->first!=ib->first || ia->second.assetPath!=ib->second.assetPath) return false;
            return true;
        }
        bool Same(const ScriptComponent& a,const ScriptComponent& b)
        {
            if(a.scripts.size()!=b.scripts.size()) return false;
            for(size_t i=0;i<a.scripts.size();++i)
            {
                const auto& x=a.scripts[i]; const auto& y=b.scripts[i];
                if(x.type!=y.type || x.enabled!=y.enabled || x.properties!=y.properties) return false;
            }
            return true;
        }
        template<class T> bool SameOptional(const std::optional<T>& a,const std::optional<T>& b)
        { return bool(a)==bool(b) && (!a || Same(*a,*b)); }

        template<class T> T AuthoringCopy(const T& value) { return value; }
        UICanvasComponent AuthoringCopy(const UICanvasComponent& a)
        {
            UICanvasComponent out; out.assetPath=a.assetPath; out.enabled=a.enabled; out.sortOrder=a.sortOrder; return out;
        }
        AnimatorComponent AuthoringCopy(const AnimatorComponent& value)
        {
            AnimatorComponent out;
            out.graphPath=value.graphPath; out.graph=value.graph; out.enabled=value.enabled; out.speed=value.speed;
            return out;
        }
        BoxColliderComponent AuthoringCopy(const BoxColliderComponent& value)
        {
            auto out=value;
            out.bodyId=b3_nullBodyId; out.shapeId=b3_nullShapeId; out.isInitialized=false;
            return out;
        }
        AudioSourceComponent AuthoringCopy(const AudioSourceComponent& a)
        {
            AudioSourceComponent out;
            out.assetPath=a.assetPath; out.playOnAwake=a.playOnAwake; out.loop=a.loop;
            out.spatial3D=a.spatial3D; out.volume=a.volume; out.pitch=a.pitch;
            out.pan=a.pan; out.maxDistance=a.maxDistance;
            return out;
        }
        template<class T> std::optional<T> CaptureComponent(const Registry& registry, Entity id)
        {
            if(auto* value=registry.GetComponent<T>(id)) return AuthoringCopy(*value);
            return std::nullopt;
        }
        template<class T> void ApplyComponent(Registry& registry, Entity id,const std::optional<T>& target)
        {
            // Parents are restored after all entities have been created.
            if constexpr(std::is_same_v<T,RelationshipComponent>) return;
            auto* old=registry.GetComponent<T>(id);
            if(!target)
            {
                if(old) registry.RemoveComponent<T>(id);
            }
            else if(!old) registry.AddComponent<T>(id,AuthoringCopy(*target));
            else if(!Same(*old,*target))
            {
                if constexpr(std::is_same_v<T,BoxColliderComponent>)
                {
                    registry.RemoveComponent<T>(id); // release any existing physics handles
                    registry.AddComponent<T>(id,AuthoringCopy(*target));
                }
                else if constexpr(std::is_same_v<T,ParticleSystemComponent>)
                {
                    const bool preview = old->IsPreviewEnabled();
                    *old=AuthoringCopy(*target);
                    old->SetPreviewEnabled(preview);
                }
                else *old=AuthoringCopy(*target);
            }
        }

        void GridDiff(const std::map<int,TerrainSample>& a,const std::map<int,TerrainSample>& b,
            std::vector<SampleChange>& out)
        {
            auto x=a.begin(),y=b.begin();
            while(x!=a.end() || y!=b.end())
            {
                if(y==b.end() || (x!=a.end() && x->first<y->first))
                { out.push_back({x->first,x->second,{}}); ++x; }
                else if(x==a.end() || y->first<x->first)
                { out.push_back({y->first,{},y->second}); ++y; }
                else
                {
                    if(x->second!=y->second) out.push_back({x->first,x->second,y->second});
                    ++x; ++y;
                }
            }
        }
        void GridDiffKeys(const std::map<int,TerrainSample>& a,const std::map<int,TerrainSample>& b,
            const std::unordered_set<int>& keys,std::vector<SampleChange>& out)
        {
            for(int key:keys)
            {
                const auto x=a.find(key),y=b.find(key);
                if(x==a.end() && y==b.end()) continue;
                if(x!=a.end() && y!=b.end() && x->second==y->second) continue;
                SampleChange change; change.key=key;
                if(x!=a.end()) change.before=x->second;
                if(y!=b.end()) change.after=y->second;
                out.push_back(std::move(change));
            }
        }
        // Brush edits are append-only or erase-only. Detect subsequences so
        // an erase stores exactly the removed placements, regardless of spacing.
        bool RemovedOnly(const std::vector<TerrainPlant>& a,const std::vector<TerrainPlant>& b,
            std::vector<IndexedPlant>& removed)
        {
            if(a.size()<b.size()) return false;
            size_t j=0;
            for(size_t i=0;i<a.size();++i)
                if(j<b.size() && a[i]==b[j]) ++j;
                else removed.push_back({i,a[i]});
            if(j==b.size()) return true;
            removed.clear(); return false;
        }
        void PlantDiff(const std::vector<TerrainPlant>& a,const std::vector<TerrainPlant>& b,
            std::vector<IndexedPlant>& removed,std::vector<IndexedPlant>& added)
        {
            if(RemovedOnly(a,b,removed) || RemovedOnly(b,a,added)) return;
            size_t first=0, oldEnd=a.size(),newEnd=b.size();
            while(first<oldEnd && first<newEnd && a[first]==b[first]) ++first;
            while(oldEnd>first && newEnd>first && a[oldEnd-1]==b[newEnd-1]) {--oldEnd;--newEnd;}
            for(size_t i=first;i<oldEnd;++i) removed.push_back({i,a[i]});
            for(size_t i=first;i<newEnd;++i) added.push_back({i,b[i]});
        }
        void ApplyPlants(std::vector<TerrainPlant>& plants,const std::vector<IndexedPlant>& remove,
                         const std::vector<IndexedPlant>& insert)
        {
            if(remove.empty() && insert.empty()) return;
            if(remove.size()>plants.size()) throw std::logic_error("Invalid foliage history");
            std::vector<TerrainPlant> result;
            const size_t count=plants.size()-remove.size()+insert.size();
            result.reserve(count);
            size_t source=0, r=0, i=0;
            while(result.size()<count)
            {
                if(i<insert.size() && insert[i].index==result.size()) result.push_back(insert[i++].plant);
                else
                {
                    while(r<remove.size() && remove[r].index==source) {++r;++source;}
                    if(source>=plants.size()) throw std::logic_error("Invalid foliage history");
                    result.push_back(plants[source++]);
                }
            }
            plants.swap(result);
        }
        bool LayoutChanged(const TerrainSettings& a,const TerrainSettings& b)
        { return a.chunksX!=b.chunksX || a.chunksZ!=b.chunksZ || a.cellSize!=b.cellSize || a.heightResolution!=b.heightResolution; }
        bool SurfaceChanged(const TerrainSettings& a,const TerrainSettings& b)
        {
            return a.textureResolution!=b.textureResolution || a.textureTiling!=b.textureTiling ||
                a.layers!=b.layers || a.layerTileSizes!=b.layerTileSizes || a.textureListsEnabled!=b.textureListsEnabled ||
                a.baseTexture!=b.baseTexture || a.paintTextures!=b.paintTextures;
        }
        bool FoliageChanged(const TerrainSettings& a,const TerrainSettings& b)
        { return a.species!=b.species || a.plantAssets!=b.plantAssets || a.plantTextures!=b.plantTextures; }
        size_t TerrainBytes(const TerrainData& t)
        {
            return sizeof(t)+(t.samples.size()+t.textureSamples.size())*(sizeof(TerrainSample)+sizeof(int)+4*sizeof(void*))
                +t.plants.size()*sizeof(TerrainPlant)+t.species.size()*sizeof(TerrainPlantSpecies);
        }
        size_t SettingsBytes(const TerrainSettings& t)
        {
            size_t bytes=sizeof(t)+t.species.size()*sizeof(TerrainPlantSpecies)+t.paintTextures.size()*sizeof(TerrainTexture)
                +t.baseTexture.rules.size()*sizeof(TerrainBaseRule)+t.brushAsset.size();
            for(const auto& x:t.layers) bytes+=x.size();
            for(const auto& x:t.plantAssets) bytes+=x.size();
            for(const auto& x:t.plantTextures) bytes+=x.size();
            for(const auto& x:t.species) bytes+=x.asset.size()+x.diffuse.size()+x.name.size();
            for(const auto& x:t.paintTextures) bytes+=x.asset.size()+x.name.size();
            for(const auto& x:t.baseTexture.rules) bytes+=x.texture.asset.size()+x.texture.name.size();
            return bytes+t.baseTexture.single.asset.size()+t.baseTexture.single.name.size();
        }
    }

    EntityState EntityState::Capture(const CrashOut::Scene& scene,Entity entity)
    {
        const auto& registry=scene.GetRegistry();
        EntityState out;
        std::apply([&](auto&... component)
        {
            ((component=CaptureComponent<typename std::decay_t<decltype(component)>::value_type>(registry,entity)),...);
        },out.components);
        out.hasTerrain=registry.HasComponent<TerrainComponent>(entity);
        return out;
    }
    bool EntityState::operator==(const EntityState& other) const
    {
        return hasTerrain==other.hasTerrain &&
            [&]<size_t... I>(std::index_sequence<I...>)
            { return (SameOptional(std::get<I>(components),std::get<I>(other.components)) && ...); }
            (std::make_index_sequence<std::tuple_size_v<Components>>{});
    }
    void EntityState::Apply(CrashOut::Scene& scene,Entity entity) const
    {
        auto& registry=scene.GetRegistry();
        std::apply([&](const auto&... component) { (ApplyComponent(registry,entity,component),...); },components);
    }

    SceneSettings SceneSettings::Capture(const CrashOut::Scene& s)
    { return {s.GetName(),s.skyboxPath,s.previewSkybox,s.ambientColor,s.ambientIntensity,s.fog}; }
    bool SceneSettings::operator==(const SceneSettings& o) const
    {
        return name==o.name && skybox==o.skybox && previewSkybox==o.previewSkybox &&
            V3(ambientColor)==V3(o.ambientColor) && ambientIntensity==o.ambientIntensity &&
            fog.enabled==o.fog.enabled && fog.mode==o.fog.mode &&
            V3(fog.color)==V3(o.fog.color) && fog.density==o.fog.density &&
            fog.startDistance==o.fog.startDistance && fog.endDistance==o.fog.endDistance &&
            fog.maxOpacity==o.fog.maxOpacity && fog.affectSkybox==o.fog.affectSkybox;
    }
    void SceneSettings::Apply(CrashOut::Scene& s) const
    { s.SetName(name); s.skyboxPath=skybox; s.previewSkybox=previewSkybox; s.ambientColor=ambientColor; s.ambientIntensity=ambientIntensity; s.fog=fog; }

    TerrainPatch TerrainPatch::Between(const TerrainData& a,const TerrainData& b,TerrainEditScope scope,
        const std::unordered_set<int>* changedSamples)
    {
        TerrainPatch out;
        const auto& sa=static_cast<const TerrainSettings&>(a); const auto& sb=static_cast<const TerrainSettings&>(b);
        if(sa!=sb) { out.settings.emplace(sa,sb); scope=TerrainEditScope::All; }
        if(scope==TerrainEditScope::All || scope==TerrainEditScope::Heights ||
            (scope==TerrainEditScope::Textures && !b.SeparateTextureMap()))
        {
            if(changedSamples && scope!=TerrainEditScope::All) GridDiffKeys(a.samples,b.samples,*changedSamples,out.heights);
            else GridDiff(a.samples,b.samples,out.heights);
        }
        if(scope==TerrainEditScope::All || (scope==TerrainEditScope::Textures && b.SeparateTextureMap()))
        {
            if(changedSamples && scope!=TerrainEditScope::All) GridDiffKeys(a.textureSamples,b.textureSamples,*changedSamples,out.textures);
            else GridDiff(a.textureSamples,b.textureSamples,out.textures);
        }
        if(scope==TerrainEditScope::All || scope==TerrainEditScope::Foliage)
            PlantDiff(a.plants,b.plants,out.removed,out.added);
        return out;
    }
    bool TerrainPatch::Empty() const
    { return !settings && heights.empty() && textures.empty() && removed.empty() && added.empty(); }
    void TerrainPatch::Apply(TerrainData& t,bool forward,bool invalidate) const
    {
        bool layout=false;
        if(settings)
        {
            const auto& from=forward?settings->first:settings->second;
            const auto& to=forward?settings->second:settings->first;
            layout=LayoutChanged(from,to);
            static_cast<TerrainSettings&>(t)=to;
            if(invalidate)
            {
                if(layout) t.Touch();
                else
                {
                    if(SurfaceChanged(from,to)) t.TouchSurface();
                    if(FoliageChanged(from,to)) t.TouchFoliage();
                }
            }
        }
        // Dirty just the affected chunks. Accumulate per chunk cell rather
        // than calling invalidation for each changed sample in a large stroke.
        struct Region {float minX,minZ,maxX,maxZ;TerrainDirty flags;};
        std::map<int,Region> dirty;
        auto mark=[&](float x,float z,TerrainDirty flags)
        {
            const float size=t.ChunkSize();
            const int cx=int(std::clamp(x/size,0.f,float(t.chunksX-1)));
            const int cz=int(std::clamp(z/size,0.f,float(t.chunksZ-1)));
            const int key=cz*TerrainMaxChunks+cx;
            auto [it,inserted]=dirty.emplace(key,Region{x,z,x,z,flags});
            if(!inserted)
            {
                auto& r=it->second;
                r.minX=(std::min)(r.minX,x); r.minZ=(std::min)(r.minZ,z);
                r.maxX=(std::max)(r.maxX,x); r.maxZ=(std::max)(r.maxZ,z);
                r.flags=r.flags|flags;
            }
        };
        auto applyGrid=[&](auto& grid,const auto& changes,bool textureGrid)
        {
            const int stride=textureGrid?t.TextureStride():t.HeightStride();
            const float cell=textureGrid?t.TextureCellSize():t.HeightCellSize();
            for(const auto& change:changes)
            {
                const auto& target=forward?change.after:change.before;
                if(target) grid[change.key]=*target; else grid.erase(change.key);
                if(invalidate && !layout)
                {
                    auto flags=TerrainDirty::Surface|TerrainDirty::Foliage;
                    const float before=change.before?change.before->height:0.f;
                    const float after=change.after?change.after->height:0.f;
                    if(!textureGrid && before!=after) flags=flags|TerrainDirty::Geometry;
                    mark(float(change.key%stride)*cell,float(change.key/stride)*cell,flags);
                }
            }
        };
        applyGrid(t.samples,heights,false);
        applyGrid(t.textureSamples,textures,true);
        const auto& remove=forward?removed:added;
        const auto& insert=forward?added:removed;
        ApplyPlants(t.plants,remove,insert);
        if(invalidate && (!remove.empty() || !insert.empty()))
        {
            ++t.placementRevision;
            for(const auto& p:remove) mark(p.plant.x,p.plant.z,TerrainDirty::Foliage|TerrainDirty::Placement);
            for(const auto& p:insert) mark(p.plant.x,p.plant.z,TerrainDirty::Foliage|TerrainDirty::Placement);
        }
        if(invalidate && !layout)
            for(const auto& entry:dirty)
            {
                const auto& r=entry.second;
                t.MarkDirtyRegion((r.minX+r.maxX)*.5f,(r.minZ+r.maxZ)*.5f,
                    (std::max)(r.maxX-r.minX,r.maxZ-r.minZ)*.5f,r.flags);
            }
    }
    size_t TerrainPatch::Bytes() const
    {
        return sizeof(*this)+(heights.size()+textures.size())*sizeof(SampleChange)
            +(removed.size()+added.size())*sizeof(IndexedPlant)
            +(settings?SettingsBytes(settings->first)+SettingsBytes(settings->second):0);
    }

    void EditorCommand::Apply(CrashOut::Scene& scene,bool forward) const
    {
        auto& registry=scene.GetRegistry();
        // Recreate only entities needed by this command, preserving their IDs.
        for(const auto& change:entities)
        {
            const auto& target=forward?change.after:change.before;
            if(target && !registry.HasEntity(change.id))
                scene.RestoreEntity(change.id,std::get<std::optional<NameComponent>>(target->components)->name);
        }
        for(const auto& change:entities)
        {
            const auto& target=forward?change.after:change.before;
            if(!target) continue;
            const auto& terrainData=forward?change.terrainAfter:change.terrainBefore;
            if(!target->hasTerrain) registry.RemoveComponent<TerrainComponent>(change.id);
            else if(terrainData)
            {
                auto* component=registry.GetComponent<TerrainComponent>(change.id);
                if(!component) component=&registry.AddComponent<TerrainComponent>(change.id);
                static_cast<TerrainData&>(*component)=*terrainData;
                component->runtime.cache.reset();
            }
            target->Apply(scene,change.id);
        }
        // Restore relationships only once all required parents exist. Commands
        // were captured from a valid scene, keeping the recorded local transform.
        for(const auto& change:entities)
        {
            const auto& target=forward?change.after:change.before;
            if(target)
                registry.GetComponent<RelationshipComponent>(change.id)->parent=
                    std::get<std::optional<RelationshipComponent>>(target->components)->parent;
        }
        // Registry deletion is intentional: the command enumerates the exact
        // removed subtree, so don't recursively delete a surviving/reparented child.
        // Match normal Scene destruction order (children before parents) even
        // when an entity was reparented under a newer/higher-ID parent.
        std::vector<std::pair<size_t,Entity>> deleting;
        for(const auto& change:entities)
            if(!(forward?change.after:change.before))
            {
                size_t depth=0;
                for(Entity parent=scene.GetParent(change.id);parent;parent=scene.GetParent(parent))
                    if(++depth>registry.GetEntityCount()) throw std::logic_error("Invalid history hierarchy");
                deleting.emplace_back(depth,change.id);
            }
        std::sort(deleting.rbegin(),deleting.rend());
        for(const auto& entry:deleting) registry.DestroyEntity(entry.second);
        for(const auto& change:terrain)
        {
            auto* component=registry.GetComponent<TerrainComponent>(change.id);
            if(!component) throw std::logic_error("Terrain history target is missing");
            change.patch.Apply(*component,forward);
        }
        if(settings) (forward?settings->second:settings->first).Apply(scene);
    }
    size_t EditorCommand::Bytes() const
    {
        size_t bytes=sizeof(*this)+entities.size()*sizeof(EntityChange);
        for(const auto& change:entities)
        {
            if(change.terrainBefore) bytes+=TerrainBytes(*change.terrainBefore);
            if(change.terrainAfter) bytes+=TerrainBytes(*change.terrainAfter);
        }
        for(const auto& change:terrain) bytes+=change.patch.Bytes();
        return bytes;
    }
}
