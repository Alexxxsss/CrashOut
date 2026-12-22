#pragma once
#include <DirectXMath.h>
#include "Ecs/Registry.h"
#include "imgui.h"
#include "Terrain/TerrainData.h"
#include <optional>
#include <utility>

class Camera;
class EditorDocument;
namespace CrashOut { class Scene; }

// Editor-only interaction for the rendered Scene image, independent of game input.
class SceneViewControls
{
public:
    void DrawToolbar();
    bool HasPendingChanges() const { return changed || paintChanged || splinePointChanged; }
    std::optional<std::pair<Entity,size_t>> PickMaterialTarget(CrashOut::Scene& scene, Camera& camera,
        ImVec2 min, ImVec2 max, ImVec2 mouse) const;
    void Update(CrashOut::Scene& scene, Camera& camera, EditorDocument& document,
        Entity& selection, ImVec2 min, ImVec2 max, bool hovered);
    void DrawObjectMenus(CrashOut::Scene& scene, EditorDocument& document,
        Entity& selection, bool canEdit);
    void Finish(CrashOut::Scene& scene, EditorDocument& document, bool cancel = false);
private:
    enum class Mode { Move, Rotate, Scale };
    Mode mode = Mode::Move;

    bool rightPending = false;
    bool looking = false;
    bool panning = false;
    Entity contextEntity = 0;
    Entity deleteEntity = 0;

    Entity dragEntity = 0;
    int dragAxis = -1; // 0-2 axis, 3 uniform scale
    DirectX::XMFLOAT3 startLocal{};
    DirectX::XMFLOAT4 startRotation{};
    DirectX::XMFLOAT3 startScale{};
    DirectX::XMFLOAT3 startWorld{};
    DirectX::XMFLOAT3 startWorldAxis{};
    float startParameter = 0;
    float handleUnits = 1;
    ImVec2 startMouse{};
    ImVec2 rotationTangent{};
    bool rotationPlaneValid = false;
    DirectX::XMFLOAT3 lastPlaneVector{};
    float accumulatedAngle = 0;
    bool changed = false;
    Entity paintEntity=0;
    bool paintChanged=false;
    CrashOut::TerrainTool paintTool=CrashOut::TerrainTool::Raise;
    std::unordered_set<int> paintSampleKeys;
    uint32_t paintSeed=1;
    std::optional<DirectX::XMFLOAT2> lastPaintPoint;

    // Interactive Scene View editing for TerrainSplineComponent control points.
    Entity selectedSplineEntity = 0;
    int selectedSplinePoint = -1;
    bool draggingSplinePoint = false;
    bool splinePointChanged = false;
    bool splinePointPlaneDrag = false;
    DirectX::XMFLOAT3 startSplinePointLocal{};
    double lastSplineAutoUpdate = 0.0;
};
