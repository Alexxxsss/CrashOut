#include "TestSupport.h"
#include "EditorDocument.h"
#include "Terrain/TerrainSerialization.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>

using namespace CrashOut;
using namespace EditorHistory;
namespace fs=std::filesystem;

int main()
{
    try
    {
        Scene scene("Command history");
        const auto terrainId=scene.CreateEntity("Terrain");
        auto& terrain=scene.GetRegistry().AddComponent<TerrainComponent>(terrainId);
        terrain.SetResolutions(32,64);
        const auto cameraA=scene.CreateEntity("Camera A"),cameraB=scene.CreateEntity("Camera B");
        scene.GetRegistry().AddComponent<CameraComponent>(cameraA);
        scene.GetRegistry().AddComponent<CameraComponent>(cameraB);
        scene.SetPrimaryCamera(cameraA);
        EditorDocument doc;
        doc.ResetHistory(scene);
        CHECK(!doc.IsDirty() && !doc.CanUndo() && !doc.CanRedo());

        // Creation and hierarchy undo preserve IDs, independent terrain state
        // and original component/resource identities.
        const auto parent=scene.CreateEntity("Parent"),child=scene.CreateEntity("Child");
        CHECK(scene.SetParent(child,parent,false));
        CHECK(doc.RecordStructure(scene) && doc.IsDirty());
        CHECK(doc.Undo(scene) && !doc.IsDirty());
        CHECK(!scene.GetRegistry().HasEntity(parent) && !scene.GetRegistry().HasEntity(child));
        CHECK(doc.Redo(scene) && scene.GetRegistry().HasEntity(parent));
        CHECK(scene.GetParent(child)==parent);
        CHECK(scene.GetRegistry().GetComponent<TerrainComponent>(terrainId)==&terrain);

        auto* transform=scene.GetRegistry().GetComponent<TransformComponent>(child);
        transform->position.x=5;
        CHECK(doc.RecordEntityEdit(scene,child));
        CHECK(doc.Undo(scene) && transform->position.x==0);
        CHECK(doc.Redo(scene) && transform->position.x==5);
        scene.SetPrimaryCamera(cameraB);
        CHECK(doc.RecordEntityEdit(scene,cameraB));
        CHECK(doc.Undo(scene) && scene.GetPrimaryCamera()==cameraA);
        CHECK(doc.Redo(scene) && scene.GetPrimaryCamera()==cameraB);

        scene.DestroyEntity(parent);
        CHECK(doc.RecordStructure(scene));
        CHECK(doc.Undo(scene) && scene.GetParent(child)==parent);
        CHECK(scene.GetRegistry().GetComponent<TransformComponent>(child)->position.x==5);
        CHECK(doc.Redo(scene) && !scene.GetRegistry().HasEntity(child));
        CHECK(doc.Undo(scene));
        scene.GetRegistry().GetComponent<NameComponent>(child)->name="New branch";
        CHECK(doc.RecordEntityEdit(scene,child) && !doc.CanRedo());
        scene.GetRegistry().AddComponent<PointLightComponent>(child).intensity=9;
        CHECK(doc.RecordEntityEdit(scene,child));
        CHECK(doc.Undo(scene) && !scene.GetRegistry().HasComponent<PointLightComponent>(child));
        CHECK(doc.Redo(scene) && scene.GetRegistry().GetComponent<PointLightComponent>(child)->intensity==9);

        const auto before=EncodeTerrain(terrain);
        TerrainBrush brush; brush.tool=TerrainTool::Texture; brush.radius=3; brush.strength=4; brush.layer=2;
        std::unordered_set<int> keys;
        const auto geom=terrain.geometryRevision;
        const auto stamp=terrain.ChunkVersion(0,0);
        const auto surface=terrain.SurfaceChunkVersion(0,0);
        CHECK(terrain.Paint(10,10,brush,.2f,1,&keys) && !keys.empty());
        CHECK(terrain.ChunkVersion(0,0)==stamp && terrain.geometryRevision==geom);
        CHECK(terrain.SurfaceChunkVersion(0,0)>surface && terrain.FoliageChunkVersion(0,0)>0);
        CHECK(doc.RecordTerrainEdit(scene,terrainId,TerrainEditScope::Textures,&keys));
        const auto after=EncodeTerrain(terrain);
        CHECK(after!=before);
        const auto paintedStamp=terrain.SurfaceChunkVersion(0,0);
        terrain.ClearSurfaceDirtyRegion(0,0); // renderer has uploaded the brush stroke
        terrain.ClearFoliageDirtyRegion(0,0);
        CHECK(doc.Undo(scene) && EncodeTerrain(terrain)==before);
        const auto undoTint=terrain.FoliageDirtyRegion(0,0);
        CHECK(undoTint.valid && !undoTint.geometry && !undoTint.placements);
        CHECK(terrain.SurfaceChunkVersion(0,0)>paintedStamp && terrain.ChunkVersion(0,0)==stamp);
        const auto undoRegion=terrain.SurfaceDirtyRegion(0,0);
        CHECK(!undoRegion.Empty() && undoRegion.Width()<terrain.textureResolution+1);
        for(int key:keys)
        {
            const int x=key%terrain.TextureStride(), z=key/terrain.TextureStride();
            CHECK(x>=undoRegion.left && x<undoRegion.right && z>=undoRegion.top && z<undoRegion.bottom);
        }
        terrain.ClearSurfaceDirtyRegion(0,0);
        CHECK(doc.Redo(scene) && EncodeTerrain(terrain)==after);
        CHECK(terrain.SurfaceDirtyRegion(0,0)==undoRegion);

        keys.clear();
        CHECK(terrain.Paint(20,20,brush,.2f,2,&keys));
        terrain.ClearSurfaceDirtyRegion(0,0);
        CHECK(doc.CancelTerrainEdit(scene,terrainId,TerrainEditScope::Textures,&keys));
        CHECK(EncodeTerrain(terrain)==after);
        CHECK(!terrain.SurfaceDirtyRegion(0,0).Empty());
        terrain.runtime.deferFoliageTint=true;
        TerrainComponent copy=terrain;
        CHECK(!copy.runtime.deferFoliageTint);
        copy.runtime.deferFoliageTint=true;
        copy=terrain;
        CHECK(!copy.runtime.deferFoliageTint);
        terrain.runtime.deferFoliageTint=false;
        brush.tool=TerrainTool::Raise; keys.clear();
        CHECK(terrain.Paint(10,10,brush,.2f,3,&keys));
        CHECK(doc.RecordTerrainEdit(scene,terrainId,TerrainEditScope::Heights,&keys));
        CHECK(terrain.ChunkVersion(0,0)>stamp && terrain.Height(10,10)>0);
        terrain.ClearFoliageDirtyRegion(0,0);
        CHECK(doc.Undo(scene) && terrain.Height(10,10)==0);
        CHECK(terrain.FoliageDirtyRegion(0,0).geometry && !terrain.FoliageDirtyRegion(0,0).placements);
        terrain.ClearFoliageDirtyRegion(0,0);
        CHECK(doc.Redo(scene) && terrain.Height(10,10)>0);
        CHECK(terrain.FoliageDirtyRegion(0,0).geometry);

        // A sparse foliage erase restores exact order and positions.
        terrain.plants={{1,1,0,1,0,0},{2,2,0,1,0,0},{3,3,0,1,0,0},{4,4,0,1,0,0}};
        TerrainPlantSpecies species; species.asset="Assets/Tree.obj"; terrain.species.push_back(species);
        terrain.TouchFoliage();
        CHECK(doc.RecordTerrainEdit(scene,terrainId));
        const auto originalPlants=terrain.plants;
        terrain.plants.erase(terrain.plants.begin()+2);
        terrain.plants.erase(terrain.plants.begin());
        ++terrain.placementRevision;
        CHECK(doc.RecordTerrainEdit(scene,terrainId,TerrainEditScope::Foliage));
        const auto remaining=terrain.plants;
        CHECK(doc.Undo(scene) && terrain.plants==originalPlants);
        CHECK(terrain.FoliageDirtyRegion(0,0).placements);
        terrain.ClearFoliageDirtyRegion(0,0);
        CHECK(doc.Redo(scene) && terrain.plants==remaining);
        CHECK(terrain.FoliageDirtyRegion(0,0).placements);

        // Settings, including resolution changes, retain original authored data.
        const auto beforeResolution=EncodeTerrain(terrain);
        CHECK(terrain.SetResolutions(16,32));
        CHECK(doc.RecordTerrainEdit(scene,terrainId));
        const auto afterResolution=EncodeTerrain(terrain);
        CHECK(doc.Undo(scene) && EncodeTerrain(terrain)==beforeResolution);
        CHECK(doc.Redo(scene) && EncodeTerrain(terrain)==afterResolution);
        scene.ambientIntensity=.8f;
        CHECK(doc.RecordSettings(scene));
        CHECK(doc.Undo(scene) && scene.ambientIntensity==.15f);
        CHECK(doc.Redo(scene) && scene.ambientIntensity==.8f);

        // Only explicit Save writes. Undo back to the saved revision is clean.
        const auto stampName=std::chrono::steady_clock::now().time_since_epoch().count();
        const auto path=fs::temp_directory_path()/("crashout-command-test-"+std::to_string(stampName)+".json");
        struct Cleanup {fs::path path;~Cleanup(){std::error_code e;fs::remove(path,e);}} cleanup{path};
        doc.path=path;
        CHECK(doc.Save(scene) && !doc.IsDirty());
        const auto read=[&]{std::ifstream f(path,std::ios::binary);return std::string(std::istreambuf_iterator<char>(f),{});};
        const auto saved=read();
        scene.GetRegistry().GetComponent<NameComponent>(child)->name="Unsaved";
        CHECK(doc.RecordEntityEdit(scene,child) && doc.IsDirty() && read()==saved);
        CHECK(doc.Undo(scene) && !doc.IsDirty() && read()==saved);
        CHECK(doc.Redo(scene) && doc.IsDirty() && read()==saved);

        // Removing the terrain stores only that entity/component and restores it
        // with its exact authored data and a fresh runtime cache.
        const auto terrainSaved=EncodeTerrain(terrain);
        CHECK(scene.GetRegistry().RemoveComponent<TerrainComponent>(terrainId));
        CHECK(doc.RecordEntityEdit(scene,terrainId));
        CHECK(doc.Undo(scene));
        const auto* restored=scene.GetRegistry().GetComponent<TerrainComponent>(terrainId);
        CHECK(restored && EncodeTerrain(*restored)==terrainSaved && !restored->runtime.cache);
        CHECK(doc.Redo(scene) && !scene.GetRegistry().HasComponent<TerrainComponent>(terrainId));
        std::cout<<"Editor command tests passed\n";
        return 0;
    }
    catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
