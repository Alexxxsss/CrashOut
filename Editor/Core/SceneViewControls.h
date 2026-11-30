#pragma once
#include <DirectXMath.h>
#include <Ecs/Registry.h>
#include "imgui.h"

class Camera;
class EditorDocument;
namespace CrashOut { class Scene; }

// Editor-only interaction for the rendered Scene image, independent of game input.
class SceneViewControls
{
public:
    void Update(CrashOut::Scene& scene, Camera& camera, EditorDocument& document,
        Entity& selection, ImVec2 min, ImVec2 max, bool hovered);
    void Finish(CrashOut::Scene& scene, EditorDocument& document, bool cancel = false);
private:
    bool looking = false;
    bool panning = false;
    Entity dragEntity = 0;
    int dragAxis = -1;
    DirectX::XMFLOAT3 startLocal{};
    DirectX::XMFLOAT3 startWorld{};
    float startParameter = 0;
    bool changed = false;
};
