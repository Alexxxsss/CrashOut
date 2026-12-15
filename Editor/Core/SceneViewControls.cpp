#include "SceneViewControls.h"
#include "EditorDocument.h"
#include "TerrainEditor.h"
#include "Terrain/TerrainSystem.h"
#include <Scene/Scene.h>
#include <Renderer/Camera.h>
#include <Renderer/Model.h>
#include "Animation/AnimationSystem.h"
#include <Ecs/TransformSystem.h>
#include <algorithm>
#include <cmath>
#include <limits>
#include <array>

using namespace DirectX;
namespace
{
    struct Ray { XMVECTOR origin, direction; };
    struct Viewport
    {
        ImVec2 min, max;
        XMMATRIX view, projection;
        float Width() const { return max.x - min.x; }
        float Height() const { return max.y - min.y; }
        Ray MouseRay(ImVec2 p) const
        {
            auto nearPoint = XMVector3Unproject(XMVectorSet(p.x-min.x, p.y-min.y, 0, 1),
                0, 0, Width(), Height(), 0, 1, projection, view, XMMatrixIdentity());
            auto farPoint = XMVector3Unproject(XMVectorSet(p.x-min.x, p.y-min.y, 1, 1),
                0, 0, Width(), Height(), 0, 1, projection, view, XMMatrixIdentity());
            return {nearPoint, XMVector3Normalize(XMVectorSubtract(farPoint, nearPoint))};
        }
        bool Project(FXMVECTOR point, ImVec2& screen, float* depth = nullptr) const
        {
            XMFLOAT4 clip;
            XMStoreFloat4(&clip, XMVector3Transform(point, view * projection));
            if (!(clip.w > 0) || clip.z < 0 || clip.z > clip.w) return false;
            screen = {min.x + (clip.x/clip.w+1)*Width()*0.5f,
                min.y + (1-clip.y/clip.w)*Height()*0.5f};
            if (depth) *depth = clip.w;
            return std::isfinite(screen.x) && std::isfinite(screen.y);
        }
    };
    XMVECTOR Axis(int i)
    {
        return XMVectorSet(i == 0 ? 1.f : 0.f, i == 1 ? 1.f : 0.f, i == 2 ? 1.f : 0.f, 0);
    }
    bool InverseWorld(FXMMATRIX world, XMMATRIX& inverse)
    {
        const float det = XMVectorGetX(XMMatrixDeterminant(world));
        if (!std::isfinite(det) || std::abs(det) < 1e-8f) return false;
        inverse = XMMatrixInverse(nullptr, world);
        return true;
    }
    float Dot(FXMVECTOR a, FXMVECTOR b) { return XMVectorGetX(XMVector3Dot(a,b)); }
    bool AxisParameter(const Ray& ray, FXMVECTOR origin, FXMVECTOR axis, float& value)
    {
        const auto offset = XMVectorSubtract(ray.origin, origin);
        const float cosine = Dot(ray.direction, axis);
        const float denominator = 1.f - cosine*cosine;
        if (denominator < 0.0025f) return false;
        value = (Dot(offset, axis) - cosine * Dot(offset, ray.direction)) / denominator;
        return std::isfinite(value);
    }
    float Distance(ImVec2 a, ImVec2 b)
    {
        return std::hypot(a.x-b.x, a.y-b.y);
    }
    float SegmentDistance(ImVec2 p, ImVec2 a, ImVec2 b)
    {
        const float x=b.x-a.x, y=b.y-a.y;
        const float length=x*x+y*y;
        if (length < 1.f) return Distance(p,a);
        const float t=std::clamp(((p.x-a.x)*x+(p.y-a.y)*y)/length, 0.f, 1.f);
        return Distance(p, {a.x+x*t,a.y+y*t});
    }
    Entity Pick(CrashOut::Scene& scene, const Viewport& vp, ImVec2 mouse, size_t* materialPart=nullptr)
    {
        const auto ray = vp.MouseRay(mouse);
        auto& registry = scene.GetRegistry();
        Entity best = 0, marker = 0;
        if(materialPart) *materialPart=(std::numeric_limits<size_t>::max)();
        float markerDepth = (std::numeric_limits<float>::max)();
        float nearest = (std::numeric_limits<float>::max)();
        for (Entity id : scene.GetEntities())
        {
            if (!registry.HasComponent<TransformComponent>(id)) continue;
            const auto world = CrashOut::TransformSystem::GetWorldMatrix(registry,id);
            auto* terrain=registry.GetComponent<TerrainComponent>(id);
            if(terrain)
            {
                XMMATRIX inverse;
                if(InverseWorld(world,inverse))
                {
                    auto o=XMVector3TransformCoord(ray.origin,inverse);
                    auto d=XMVector3TransformNormal(ray.direction,inverse);
                    float l=XMVectorGetX(XMVector3Length(d)),hit=0;
                    if(l>1e-8f && CrashOut::TerrainSystem::Raycast(*terrain,o,XMVectorScale(d,1/l),hit) && hit/l<nearest)
                    {ImVec2 screen; if(vp.Project(XMVectorMultiplyAdd(ray.direction,XMVectorReplicate(hit/l),ray.origin),screen)){nearest=hit/l;best=id;if(materialPart) *materialPart=(std::numeric_limits<size_t>::max)();}}
                }
            }
            auto* mesh = registry.GetComponent<MeshComponent>(id);
            if (mesh && mesh->model)
            {
                XMMATRIX inverse;
                if (!InverseWorld(world,inverse)) continue;
                const auto localOrigin = XMVector3TransformCoord(ray.origin,inverse);
                const auto localDirection = XMVector3TransformNormal(ray.direction,inverse);
                const float length = XMVectorGetX(XMVector3Length(localDirection));
                if (!(length > 1e-8f) || !std::isfinite(length)) continue;
                float hit = 0;
                size_t part=0;
                const auto* pose=materialPart ? CrashOut::GetAnimationPose(registry,id,*mesh) : nullptr;
                if (mesh->model->Raycast(localOrigin, XMVectorScale(localDirection,1.f/length),hit,&part,pose))
                {
                    const float distance = hit/length;
                    ImVec2 screen;
                    if (distance < nearest && vp.Project(XMVectorMultiplyAdd(ray.direction,
                        XMVectorReplicate(distance),ray.origin),screen))
                    {
                        nearest=distance; best=id;
                        if(materialPart) *materialPart=part;
                    }
                }
            }
            else if (!terrain && !materialPart) // Non-mesh entities have selectable viewport markers at their pivots.
            {
                ImVec2 screen;
                if (vp.Project(world.r[3],screen) && Distance(screen,mouse) <= 8.f)
                {
                    const float distance=Dot(XMVectorSubtract(world.r[3],ray.origin),ray.direction);
                    if (distance >= 0 && distance < markerDepth) { markerDepth=distance; marker=id; }
                }
            }
        }
        // Markers are drawn as an overlay, so give their small hit targets priority.
        return marker ? marker : best;
    }
    void FrameSelection(CrashOut::Scene& scene, Entity selection, Camera& camera)
    {
        auto& registry = scene.GetRegistry();
        if (!registry.HasComponent<TransformComponent>(selection)) return;
        BoundingBox total;
        bool first=true;
        for (Entity id : scene.GetSubtree(selection))
        {
            if (!registry.HasComponent<TransformComponent>(id)) continue;
            const auto world=CrashOut::TransformSystem::GetWorldMatrix(registry,id);
            BoundingBox bounds({0,0,0},{0.25f,0.25f,0.25f});
            if (const auto* mesh=registry.GetComponent<MeshComponent>(id); mesh && mesh->model)
                bounds=mesh->model->GetBounds();
            if(const auto* terrain=registry.GetComponent<TerrainComponent>(id))
            {
                float low=0, high=0;
                for(auto& [key,s]:terrain->samples){low=(std::min)(low,s.height);high=(std::max)(high,s.height);}
                float w=terrain->LocalWidth()*.5f, d=terrain->LocalDepth()*.5f;
                float focus=terrain->autoStreaming?(std::max)(terrain->cellSize*8,terrain->cellSize*CrashOut::TerrainCells*(terrain->loadRadius+.5f)*.3f):(std::max)(w,d);
                bounds=BoundingBox({w,(low+high)*.5f,d},{(std::min)(w,focus),(std::max)(.25f,(high-low)*.5f),(std::min)(d,focus)});
            }
            BoundingBox transformed;
            bounds.Transform(transformed,world);
            if (first) {total=transformed; first=false;}
            else { BoundingBox merged; BoundingBox::CreateMerged(merged,total,transformed); total=merged; }
        }
        if (!first)
            camera.Frame(total.Center,(std::max)(0.25f,XMVectorGetX(XMVector3Length(XMLoadFloat3(&total.Extents)))));
    }
    constexpr float HandlePixels = 85.f;
    constexpr float RingPixels = 65.f;
    constexpr int RingSegments = 64;
    constexpr float Pi = 3.14159265358979323846f;
    struct Handle { ImVec2 tip{}; bool visible=false; };
    struct Ring
    {
        std::array<ImVec2,RingSegments+1> points{};
        std::array<bool,RingSegments+1> visible{};
    };

    float GizmoUnits(const Viewport& vp, FXMVECTOR center, float pixels, ImVec2& origin)
    {
        float depth;
        if (!vp.Project(center,origin,&depth)) return 0;
        const float denominator=vp.Height()*std::abs(XMVectorGetY(vp.projection.r[1]));
        if (denominator <= 1e-6f) return 0;
        const float units=pixels*2.f*depth/denominator;
        return std::isfinite(units) && units>0 ? units : 0;
    }

    // Move is world-aligned. Rotation and scale use the object's local axes.
    // For scale, preserve the direction of its own positive local axes even
    // when a parent has non-uniform scale.
    XMVECTOR GizmoAxis(const CrashOut::Scene& scene, Entity entity, int axis, bool local, bool scale)
    {
        if (!local) return Axis(axis);
        const auto& registry=scene.GetRegistry();
        if (scale)
        {
            const auto* transform=registry.GetComponent<TransformComponent>(entity);
            const Entity parent=scene.GetParent(entity);
            const auto basis=XMMatrixRotationQuaternion(XMLoadFloat4(&transform->rotation)) *
                (parent?CrashOut::TransformSystem::GetWorldMatrix(registry,parent):XMMatrixIdentity());
            const auto direction=XMVectorSetW(basis.r[axis],0);
            if (XMVectorGetX(XMVector3Length(direction))>1e-6f)
                return XMVector3Normalize(direction);
        }
        const auto rotation=CrashOut::TransformSystem::GetWorldRotation(registry,entity);
        return XMVector3Rotate(Axis(axis),XMLoadFloat4(&rotation));
    }

    void MakeHandles(const Viewport& vp, FXMVECTOR center, const XMVECTOR (&axes)[3],
        ImVec2& origin, Handle (&handles)[3], float& units)
    {
        units=GizmoUnits(vp,center,HandlePixels,origin);
        if (units<=0) return;
        for (int i=0;i<3;++i)
        {
            auto end=XMVectorMultiplyAdd(axes[i],XMVectorReplicate(units),center);
            handles[i].visible=vp.Project(end,handles[i].tip) && Distance(origin,handles[i].tip)>12.f;
        }
    }

    void MakeRings(const Viewport& vp, FXMVECTOR center, const XMVECTOR (&axes)[3],
        ImVec2& origin, Ring (&rings)[3])
    {
        const float radius=GizmoUnits(vp,center,RingPixels,origin);
        if (radius<=0) return;
        for (int axis=0;axis<3;++axis)
        {
            const auto a=axes[(axis+1)%3], b=axes[(axis+2)%3];
            for (int i=0;i<=RingSegments;++i)
            {
                const float angle=2.f*Pi*i/RingSegments;
                auto offset=XMVectorAdd(XMVectorScale(a,std::cos(angle)*radius),
                    XMVectorScale(b,std::sin(angle)*radius));
                rings[axis].visible[i]=vp.Project(XMVectorAdd(center,offset),rings[axis].points[i]);
            }
        }
    }

    bool PlaneDirection(const Ray& ray, FXMVECTOR center, FXMVECTOR normal, XMFLOAT3& result)
    {
        const float denominator=Dot(ray.direction,normal);
        if (std::abs(denominator)<0.06f) return false;
        const float distance=Dot(XMVectorSubtract(center,ray.origin),normal)/denominator;
        if (!std::isfinite(distance) || distance<0) return false;
        auto relative=XMVectorSubtract(XMVectorMultiplyAdd(ray.direction,XMVectorReplicate(distance),ray.origin),center);
        const float length=XMVectorGetX(XMVector3Length(relative));
        if (!std::isfinite(length) || length<1e-5f) return false;
        XMStoreFloat3(&result,XMVectorScale(relative,1.f/length));
        return true;
    }

    float ScaledValue(float initial, float factor)
    {
        // Keep negative scales mirrored and avoid creating singular transforms.
        // A zero scale can be recovered by dragging outward.
        if (initial==0.f)
            return (std::max)(factor-1.f,0.001f);
        const float magnitude=std::abs(initial)*factor;
        return std::isfinite(magnitude) ? std::copysign((std::max)(magnitude,0.001f),initial) : initial;
    }

    bool CanDelete(const CrashOut::Scene& scene, const EditorDocument& document, Entity entity)
    {
        return scene.GetRegistry().HasEntity(entity) &&
            (!document.IsPrefab() || entity!=document.prefabRoot);
    }
}

std::optional<std::pair<Entity,size_t>> SceneViewControls::PickMaterialTarget(CrashOut::Scene& scene,
    Camera& camera,ImVec2 min,ImVec2 max,ImVec2 mouse) const
{
    if(max.x<=min.x || max.y<=min.y || mouse.x<min.x || mouse.x>=max.x || mouse.y<min.y || mouse.y>=max.y)
        return std::nullopt;
    Viewport vp{min,max,camera.GetView(),camera.GetProjection()};
    size_t part=0;
    Entity entity=Pick(scene,vp,mouse,&part);
    if(!entity || part==(std::numeric_limits<size_t>::max)()) return std::nullopt;
    return std::pair{entity,part};
}

void SceneViewControls::DrawToolbar()
{
    ImGui::BeginDisabled(dragEntity!=0 || looking || rightPending || panning);
    if (ImGui::RadioButton("Move (W)",mode==Mode::Move)) mode=Mode::Move;
    ImGui::SameLine();
    if (ImGui::RadioButton("Rotate (E)",mode==Mode::Rotate)) mode=Mode::Rotate;
    ImGui::SameLine();
    if (ImGui::RadioButton("Scale (R)",mode==Mode::Scale)) mode=Mode::Scale;
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Drag an axis or the center square for uniform scale.");
}

void SceneViewControls::Finish(CrashOut::Scene& scene, EditorDocument& document, bool cancel)
{
    if(paintEntity)
    {
        if(auto* terrain=scene.GetRegistry().GetComponent<TerrainComponent>(paintEntity))
            terrain->runtime.deferFoliageTint=false;
        if(scene.GetRegistry().HasComponent<TerrainComponent>(paintEntity) && paintChanged)
        {
            using EditorHistory::TerrainEditScope;
            const auto scope=paintTool==CrashOut::TerrainTool::Texture?TerrainEditScope::Textures:
                paintTool>=CrashOut::TerrainTool::FoliageMesh?TerrainEditScope::Foliage:TerrainEditScope::Heights;
            if(cancel) document.CancelTerrainEdit(scene,paintEntity,scope,&paintSampleKeys);
            else document.RecordTerrainEdit(scene,paintEntity,scope,&paintSampleKeys);
        }
        paintEntity=0; paintChanged=false; paintSampleKeys.clear(); lastPaintPoint.reset();
    }
    if (dragEntity)
    {
        if (auto* t=scene.GetRegistry().GetComponent<TransformComponent>(dragEntity))
        {
            if (cancel)
            {
                t->position=startLocal;
                t->rotation=startRotation;
                t->scale=startScale;
            }
            else if (changed) document.RecordEntityEdit(scene,dragEntity);
        }
    }
    dragEntity=0; dragAxis=-1; changed=false;
    rightPending=looking=panning=false;
    rotationPlaneValid=false; accumulatedAngle=0;
}

void SceneViewControls::DrawObjectMenus(CrashOut::Scene& scene, EditorDocument& document,
    Entity& selection, bool canEdit)
{
    bool requestDelete=false;
    if (ImGui::BeginPopup("SceneObjectActions"))
    {
        auto* name=scene.GetRegistry().GetComponent<NameComponent>(contextEntity);
        if (name)
        {
            ImGui::TextUnformatted(name->name.c_str());
            ImGui::Separator();
            if (ImGui::MenuItem("Delete...", "Del", false, canEdit && CanDelete(scene,document,contextEntity)))
            {
                deleteEntity=contextEntity;
                requestDelete=true;
            }
        }
        else ImGui::TextDisabled("No object selected.");
        ImGui::EndPopup();
    }
    // Open the confirmation in the Scene window, not as a child of the menu
    // that just closed. The Delete key uses the same confirmation.
    if (requestDelete) ImGui::OpenPopup("Delete Scene Object");
    if (ImGui::BeginPopupModal("Delete Scene Object",nullptr,ImGuiWindowFlags_AlwaysAutoResize))
    {
        const auto* name=scene.GetRegistry().GetComponent<NameComponent>(deleteEntity);
        const bool allowed=canEdit && name && CanDelete(scene,document,deleteEntity);
        ImGui::Text("Delete %s and its children?",name?name->name.c_str():"this entity");
        if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape,false))
            ImGui::CloseCurrentPopup();
        ImGui::SetItemDefaultFocus();
        ImGui::SameLine();
        ImGui::BeginDisabled(!allowed);
        if (ImGui::Button("Delete") && allowed && document.PrepareDelete(scene,deleteEntity))
        {
            scene.DestroyEntity(deleteEntity);
            if (!scene.GetRegistry().HasEntity(selection)) selection=0;
            document.RecordStructure(scene);
            deleteEntity=0;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndDisabled();
        ImGui::EndPopup();
    }
}

void SceneViewControls::Update(CrashOut::Scene& scene, Camera& camera, EditorDocument& document,
    Entity& selection, ImVec2 min, ImVec2 max, bool hovered)
{
    auto& io=ImGui::GetIO();
    auto& registry=scene.GetRegistry();
    const bool focused=ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
    const bool blocked=ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopupId|ImGuiPopupFlags_AnyPopupLevel);
    if (io.AppFocusLost || blocked || ((dragEntity || rightPending || looking || panning) && !focused))
        Finish(scene,document,true);
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Middle)) panning=false;
    if (dragEntity && (selection!=dragEntity || !registry.HasComponent<TransformComponent>(dragEntity)))
        Finish(scene,document,true);
    if (dragEntity && ImGui::IsKeyPressed(ImGuiKey_Escape,false)) Finish(scene,document,true);
    if (blocked || io.AppFocusLost) return;
    auto& paint=GetTerrainPaintSettings();
    auto* selectedTerrain=registry.GetComponent<TerrainComponent>(selection);
    if(paintEntity && (!paint.enabled || selection!=paintEntity || !selectedTerrain || paint.brush.tool!=paintTool || !ImGui::IsMouseDown(ImGuiMouseButton_Left))) Finish(scene,document);
    if(paintEntity && ImGui::IsKeyPressed(ImGuiKey_Escape,false)) { Finish(scene,document,true); return; }

    if (hovered && !dragEntity)
    {
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Right) && !panning)
        { ImGui::SetWindowFocus(); rightPending=true; }
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Middle) && !looking && !rightPending)
        { ImGui::SetWindowFocus(); panning=true; }
    }
    // A short right click selects the clicked object and opens a menu. Moving
    // the mouse or pressing a fly-navigation key while RMB is held starts look.
    if (rightPending && ImGui::IsMouseDown(ImGuiMouseButton_Right))
    {
        const bool flying=!io.WantTextInput && !io.KeyCtrl && !io.KeyAlt &&
            (ImGui::IsKeyDown(ImGuiKey_W)||ImGui::IsKeyDown(ImGuiKey_A)||ImGui::IsKeyDown(ImGuiKey_S)||
             ImGui::IsKeyDown(ImGuiKey_D)||ImGui::IsKeyDown(ImGuiKey_Q)||ImGui::IsKeyDown(ImGuiKey_E));
        if (ImGui::IsMouseDragging(ImGuiMouseButton_Right,4.f) || flying)
        { looking=true; rightPending=false; }
    }
    if (rightPending && ImGui::IsMouseReleased(ImGuiMouseButton_Right))
    {
        rightPending=false;
        if (hovered && Distance(ImGui::GetMouseDragDelta(ImGuiMouseButton_Right,4.f),ImVec2{})<4.f)
        {
            Viewport vp{min,max,camera.GetView(),camera.GetProjection()};
            contextEntity=Pick(scene,vp,io.MousePos);
            if (contextEntity)
            {
                selection=contextEntity;
                ImGui::OpenPopup("SceneObjectActions");
                return;
            }
        }
    }
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Right)) { looking=false; rightPending=false; }

    const float speed=5.f*(io.KeyShift?4.f:1.f)*(std::min)(io.DeltaTime,0.1f);
    if (looking)
    {
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
        if (ImGui::IsMousePosValid() && !ImGui::IsMouseClicked(ImGuiMouseButton_Right)) camera.FlyLook(io.MouseDelta.y*0.003f,io.MouseDelta.x*0.003f);
        if (!io.WantTextInput && !io.KeyCtrl && !io.KeyAlt)
        {
            auto key=[](ImGuiKey k){return ImGui::IsKeyDown(k)?1.f:0.f;};
            camera.MoveLocal((key(ImGuiKey_D)-key(ImGuiKey_A))*speed,
                (key(ImGuiKey_E)-key(ImGuiKey_Q))*speed,(key(ImGuiKey_W)-key(ImGuiKey_S))*speed);
        }
    }
    else if (panning)
    {
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
        if (ImGui::IsMousePosValid() && !ImGui::IsMouseClicked(ImGuiMouseButton_Middle)) camera.MoveLocal(-io.MouseDelta.x*0.015f,io.MouseDelta.y*0.015f,0);
    }
    if (hovered && !dragEntity && !looking && !rightPending && !panning && io.MouseWheel != 0.f)
        camera.MoveLocal(0,0,io.MouseWheel*(io.KeyShift?4.f:1.f));
    if (focused && !looking && !rightPending && !panning && !dragEntity && !io.WantTextInput &&
        !ImGui::IsAnyItemActive() && !io.KeyCtrl && !io.KeyAlt && !io.KeyShift && !io.KeySuper)
    {
        if (ImGui::IsKeyPressed(ImGuiKey_W,false)) mode=Mode::Move;
        else if (ImGui::IsKeyPressed(ImGuiKey_E,false)) mode=Mode::Rotate;
        else if (ImGui::IsKeyPressed(ImGuiKey_R,false)) mode=Mode::Scale;
        else if (ImGui::IsKeyPressed(ImGuiKey_F,false)) FrameSelection(scene,selection,camera);
        else if (ImGui::IsKeyPressed(ImGuiKey_Delete,false) && CanDelete(scene,document,selection))
        {
            deleteEntity=selection;
            ImGui::OpenPopup("Delete Scene Object");
            return;
        }
    }

    Viewport vp{min,max,camera.GetView(),camera.GetProjection()};
    if(paint.enabled && selectedTerrain && paint.targetScene==&scene && paint.targetEntity==selection && !dragEntity)
    {
        bool stamped=false;
        if(!looking && !panning && !rightPending && hovered && ImGui::IsMousePosValid())
        {
            const auto world=CrashOut::TransformSystem::GetWorldMatrix(registry,selection);
            XMMATRIX inv;
            if(InverseWorld(world,inv))
            {
                auto ray=vp.MouseRay(io.MousePos);
                auto origin=XMVector3TransformCoord(ray.origin,inv);
                auto direction=XMVector3Normalize(XMVector3TransformNormal(ray.direction,inv));
                float distance=0;
                if(CrashOut::TerrainSystem::Raycast(*selectedTerrain,origin,direction,distance))
                {
                    XMFLOAT3 point; XMStoreFloat3(&point,XMVectorMultiplyAdd(direction,XMVectorReplicate(distance),origin));
                    if(ImGui::IsMouseClicked(ImGuiMouseButton_Left))
                    {
                        ImGui::SetWindowFocus(); paintEntity=selection; paintTool=paint.brush.tool; paintSampleKeys.clear();
                        selectedTerrain->runtime.deferFoliageTint=paintTool==CrashOut::TerrainTool::Texture;
                    }
                    // Synchronize the shared mask to the active component (e.g. after changing selection).
                    RefreshTerrainBrush(selectedTerrain->brushAsset);
                    if(paintEntity==selection && ImGui::IsMouseDown(ImGuiMouseButton_Left) && paint.error.empty())
                    {
                        XMFLOAT2 current{point.x,point.z}, start=lastPaintPoint.value_or(current);
                        float dist=std::hypot(current.x-start.x,current.y-start.y);
                        int stamps=std::clamp(int(std::ceil(dist/(std::max)(paint.brush.radius*.3f,.1f))),1,32);
                        for(int i=1;i<=stamps;++i)
                        {
                            float a=float(i)/stamps;
                            paintChanged|=selectedTerrain->Paint(std::lerp(start.x,current.x,a),std::lerp(start.y,current.y,a),
                                paint.brush,(std::min)(io.DeltaTime,.05f)/stamps,paintSeed++,&paintSampleKeys);
                        }
                        lastPaintPoint=current; stamped=true;
                    }
                    auto* draw=ImGui::GetWindowDrawList();
                    draw->PushClipRect(min,max,true);
                    ImVec2 previous{}; bool wasVisible=false;
                    for(int i=0;i<=64;++i)
                    {
                        float a=float(i)*6.2831853f/64, x=point.x+std::cos(a)*paint.brush.radius,z=point.z+std::sin(a)*paint.brush.radius;
                        ImVec2 pixel{}; bool visible=selectedTerrain->InBounds(x,z) &&
                            vp.Project(XMVector3TransformCoord(XMVectorSet(x,selectedTerrain->Height(x,z)+.08f,z,1),world),pixel);
                        if(visible && wasVisible) draw->AddLine(previous,pixel,IM_COL32(255,215,100,255),2);
                        previous=pixel;wasVisible=visible;
                    }
                    draw->PopClipRect();
                }
            }
        }
        if(!stamped) lastPaintPoint.reset();
        return; // Paint mode consumes left mouse and suppresses transform gizmos.
    }
    if (dragEntity && ImGui::IsMousePosValid())
    {
        auto* t=registry.GetComponent<TransformComponent>(dragEntity);
        const auto center=XMLoadFloat3(&startWorld);
        const auto axis=XMLoadFloat3(&startWorldAxis);
        if (mode==Mode::Rotate)
        {
            float angle=accumulatedAngle;
            if (rotationPlaneValid)
            {
                XMFLOAT3 direction;
                if (PlaneDirection(vp.MouseRay(io.MousePos),center,axis,direction))
                {
                    auto last=XMLoadFloat3(&lastPlaneVector), next=XMLoadFloat3(&direction);
                    accumulatedAngle+=std::atan2(Dot(axis,XMVector3Cross(last,next)),Dot(last,next));
                    lastPlaneVector=direction;
                    angle=accumulatedAngle;
                }
            }
            else
            {
                // Near edge-on rings cannot be intersected reliably. Drag along
                // the projected ring tangent instead.
                angle=((io.MousePos.x-startMouse.x)*rotationTangent.x+
                    (io.MousePos.y-startMouse.y)*rotationTangent.y)/RingPixels;
            }
            if (io.KeyCtrl) angle=std::round(angle/(Pi/12.f))*(Pi/12.f);
            if (std::isfinite(angle) && std::abs(angle)>1e-6f)
            {
                const auto delta=XMQuaternionRotationAxis(Axis(dragAxis),angle);
                XMStoreFloat4(&t->rotation,XMQuaternionNormalize(
                    XMQuaternionMultiply(delta,XMLoadFloat4(&startRotation))));
            }
            else t->rotation=startRotation;
            changed=std::isfinite(angle) && std::abs(angle)>1e-6f;
        }
        else if (mode==Mode::Scale)
        {
            float factor=1.f, parameter;
            bool valid=dragAxis==3;
            if (dragAxis==3)
                factor+=(io.MousePos.x-startMouse.x-(io.MousePos.y-startMouse.y))/(HandlePixels*1.41421356f);
            else if (AxisParameter(vp.MouseRay(io.MousePos),center,axis,parameter))
            {
                factor+=(parameter-startParameter)/handleUnits;
                valid=true;
            }
            if (valid && std::isfinite(factor))
            {
                if (io.KeyCtrl) factor=std::round(factor*10.f)*0.1f;
                factor=std::clamp(factor,0.001f,10000.f);
                auto result=startScale;
                if (std::abs(factor-1.f)>1e-6f)
                {
                    if (dragAxis==0 || dragAxis==3) result.x=ScaledValue(startScale.x,factor);
                    if (dragAxis==1 || dragAxis==3) result.y=ScaledValue(startScale.y,factor);
                    if (dragAxis==2 || dragAxis==3) result.z=ScaledValue(startScale.z,factor);
                }
                t->scale=result;
                changed=result.x!=startScale.x || result.y!=startScale.y || result.z!=startScale.z;
            }
        }
        else
        {
            float parameter;
            if (AxisParameter(vp.MouseRay(io.MousePos),center,axis,parameter))
            {
                float delta=parameter-startParameter;
                if (io.KeyCtrl) delta=std::round(delta*2.f)*0.5f;
                XMMATRIX inverse;
                auto parent=scene.GetParent(dragEntity);
                if (InverseWorld(parent?CrashOut::TransformSystem::GetWorldMatrix(registry,parent):XMMatrixIdentity(),inverse))
                {
                    auto localDelta=XMVector3TransformNormal(XMVectorScale(axis,delta),inverse);
                    XMFLOAT3 result;
                    XMStoreFloat3(&result,XMVectorAdd(XMLoadFloat3(&startLocal),localDelta));
                    if (std::isfinite(result.x) && std::isfinite(result.y) && std::isfinite(result.z))
                    {
                        t->position=result;
                        changed=result.x!=startLocal.x || result.y!=startLocal.y || result.z!=startLocal.z;
                    }
                }
            }
        }
    }
    if (dragEntity && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) Finish(scene,document);

    int hot=-1;
    ImVec2 origin{};
    if (registry.HasComponent<TransformComponent>(selection))
    {
        auto center=CrashOut::TransformSystem::GetWorldMatrix(registry,selection).r[3];
        XMVECTOR axes[3];
        for (int i=0;i<3;++i) axes[i]=GizmoAxis(scene,selection,i,mode!=Mode::Move,mode==Mode::Scale);
        Handle handles[3]{};
        Ring rings[3]{};
        float units=0;
        if (mode==Mode::Rotate) MakeRings(vp,center,axes,origin,rings);
        else MakeHandles(vp,center,axes,origin,handles,units);

        if (hovered && !looking && !rightPending && !panning && !dragEntity)
        {
            float nearest=8.f;
            ImVec2 tangent{};
            if (mode==Mode::Rotate)
            {
                for (int i=0;i<3;++i) for (int j=0;j<RingSegments;++j)
                    if (rings[i].visible[j] && rings[i].visible[j+1])
                    {
                        const auto a=rings[i].points[j], b=rings[i].points[j+1];
                        const float length=Distance(a,b);
                        if (length<0.5f) continue;
                        const float distance=SegmentDistance(io.MousePos,a,b);
                        if (distance<nearest)
                        {
                            nearest=distance; hot=i;
                            tangent={(b.x-a.x)/length,(b.y-a.y)/length};
                        }
                    }
            }
            else
            {
                if (mode==Mode::Scale && units>0 && std::abs(io.MousePos.x-origin.x)<=8.f &&
                    std::abs(io.MousePos.y-origin.y)<=8.f) hot=3;
                if (hot!=3)
                    for (int i=0;i<3;++i) if (handles[i].visible)
                    {
                        ImVec2 start{origin.x+(handles[i].tip.x-origin.x)*0.18f,origin.y+(handles[i].tip.y-origin.y)*0.18f};
                        float distance=SegmentDistance(io.MousePos,start,handles[i].tip);
                        if (distance<nearest) {nearest=distance; hot=i;}
                    }
            }
            if (hot>=0 && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
            {
                bool valid=false;
                if (mode==Mode::Rotate)
                {
                    rotationPlaneValid=PlaneDirection(vp.MouseRay(io.MousePos),center,axes[hot],lastPlaneVector);
                    rotationTangent=tangent;
                    accumulatedAngle=0;
                    valid=true;
                }
                else if (mode==Mode::Scale && hot==3) valid=true;
                else
                {
                    XMMATRIX inverse;
                    Entity parent=scene.GetParent(selection);
                    valid=AxisParameter(vp.MouseRay(io.MousePos),center,axes[hot],startParameter) &&
                        (mode==Mode::Scale || InverseWorld(parent?CrashOut::TransformSystem::GetWorldMatrix(registry,parent):XMMatrixIdentity(),inverse));
                }
                if (valid)
                {
                    ImGui::SetWindowFocus(); dragEntity=selection; dragAxis=hot;
                    const auto* t=registry.GetComponent<TransformComponent>(selection);
                    startLocal=t->position; startRotation=t->rotation; startScale=t->scale;
                    XMStoreFloat3(&startWorld,center);
                    XMStoreFloat3(&startWorldAxis,hot<3?axes[hot]:Axis(0));
                    handleUnits=units>0?units:1.f; startMouse=io.MousePos; changed=false;
                }
            }
        }
    }
    if (hovered && !looking && !rightPending && !panning && !dragEntity && hot<0 &&
        ImGui::IsMouseClicked(ImGuiMouseButton_Left))
    {
        ImGui::SetWindowFocus(); selection=Pick(scene,vp,io.MousePos);
    }
    auto* draw=ImGui::GetWindowDrawList();
    draw->PushClipRect(min,max,true);
    for (Entity id : scene.GetEntities())
    {
        if (!registry.HasComponent<TransformComponent>(id)) continue;
        const auto* mesh=registry.GetComponent<MeshComponent>(id);
        if (mesh && mesh->model) continue;
        ImVec2 p;
        if (vp.Project(CrashOut::TransformSystem::GetWorldMatrix(registry,id).r[3],p))
        {
            draw->AddCircleFilled(p,5.f,IM_COL32(25,28,34,220));
            draw->AddCircle(p,5.f,id==selection?IM_COL32(255,215,75,255):IM_COL32(210,210,220,220),12,2.f);
        }
    }
    if (registry.HasComponent<TransformComponent>(selection))
    {
        const auto center=CrashOut::TransformSystem::GetWorldMatrix(registry,selection).r[3];
        XMVECTOR axes[3];
        for (int i=0;i<3;++i) axes[i]=GizmoAxis(scene,selection,i,mode!=Mode::Move,mode==Mode::Scale);

        const ImU32 colors[]={IM_COL32(239,75,75,255),IM_COL32(75,220,110,255),IM_COL32(75,145,255,255)};
        const char* labels[]={"X","Y","Z"};
        if (mode==Mode::Rotate)
        {
            Ring rings[3]{};
            MakeRings(vp,center,axes,origin,rings);
            for (int i=0;i<3;++i)
            {
                const ImU32 color=(hot==i || dragAxis==i)?IM_COL32(255,220,80,255):colors[i];
                for (int j=0;j<RingSegments;++j)
                    if (rings[i].visible[j] && rings[i].visible[j+1])
                        draw->AddLine(rings[i].points[j],rings[i].points[j+1],color,2.f);
                const int labelIndex=RingSegments/8;
                if (rings[i].visible[labelIndex])
                    draw->AddText({rings[i].points[labelIndex].x+4,rings[i].points[labelIndex].y+3},color,labels[i]);
            }
        }
        else
        {
            Handle handles[3]{};
            float units=0;
            MakeHandles(vp,center,axes,origin,handles,units);
            for (int i=0;i<3;++i) if (handles[i].visible)
            {
                ImVec2 tip=handles[i].tip;
                const float length=Distance(origin,tip), dx=(tip.x-origin.x)/length, dy=(tip.y-origin.y)/length;
                ImU32 color=(hot==i || dragAxis==i)?IM_COL32(255,220,80,255):colors[i];
                ImVec2 base{tip.x-dx*13.f,tip.y-dy*13.f};
                if (mode==Mode::Move)
                {
                    draw->AddLine(origin,base,color,3.f);
                    draw->AddTriangleFilled(tip,{base.x-dy*5.f,base.y+dx*5.f},{base.x+dy*5.f,base.y-dx*5.f},color);
                }
                else
                {
                    draw->AddLine(origin,tip,color,3.f);
                    draw->AddRectFilled({tip.x-6.f,tip.y-6.f},{tip.x+6.f,tip.y+6.f},color);
                }
                draw->AddText({tip.x+8.f,tip.y+4.f},color,labels[i]);
            }
            if (units>0)
            {
                if (mode==Mode::Scale)
                    draw->AddRectFilled({origin.x-6.f,origin.y-6.f},{origin.x+6.f,origin.y+6.f},
                        (hot==3 || dragAxis==3)?IM_COL32(255,220,80,255):IM_COL32(235,235,235,255));
                else draw->AddCircleFilled(origin,4.f,IM_COL32(250,230,160,255));
            }
        }
    }
    draw->PopClipRect();
}
