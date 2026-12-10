#pragma once
#include "Terrain/TerrainData.h"
#include "Ecs/Registry.h"
#include <string>

class Inspector;
namespace CrashOut { class Scene; }
struct TerrainPaintSettings
{
    bool enabled=false;
    CrashOut::TerrainBrush brush;
    CrashOut::TerrainBrushMask mask;
    std::string loadedMask, error;
};
TerrainPaintSettings& GetTerrainPaintSettings();
void RefreshTerrainBrush(const std::string& path);
void DrawTerrainComponent(Entity entity,CrashOut::Scene& scene,Inspector& inspector);
