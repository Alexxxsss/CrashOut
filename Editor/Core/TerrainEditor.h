#pragma once
#include "Terrain/TerrainData.h"
#include "Ecs/Registry.h"
#include <string>

class Inspector;
namespace CrashOut { class Scene; }
struct TerrainPaintSettings
{
    bool enabled=false;
    Entity targetEntity=0;
    const CrashOut::Scene* targetScene=nullptr;
    CrashOut::TerrainBrush brush;
    CrashOut::TerrainTool sculptTool=CrashOut::TerrainTool::Raise, foliageTool=CrashOut::TerrainTool::FoliageMesh;
    CrashOut::TerrainBrushMask mask;
    std::string loadedMask, error;
};
TerrainPaintSettings& GetTerrainPaintSettings();
void RefreshTerrainBrush(const std::string& path);
void DrawTerrainComponent(Entity entity,CrashOut::Scene& scene,Inspector& inspector);
