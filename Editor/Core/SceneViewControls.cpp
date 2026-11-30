#include "SceneViewControls.h"
#include "EditorDocument.h"
#include <Scene/Scene.h>
#include <Renderer/Camera.h>
#include <Renderer/Model.h>
#include <Ecs/TransformSystem.h>
#include <algorithm>
#include <cmath>
#include <limits>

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
    Entity Pick(CrashOut::Scene& scene, const Viewport& vp, ImVec2 mouse)
    {
        const auto ray = vp.MouseRay(mouse);
        auto& registry = scene.GetRegistry();
        Entity best = 0, marker = 0;
        float markerDepth = (std::numeric_limits<float>::max)();
        float nearest = (std::numeric_limits<float>::max)();
        for (Entity id : scene.GetEntities())
        {
            if (!registry.HasComponent<TransformComponent>(id)) continue;
            const auto world = CrashOut::TransformSystem::GetWorldMatrix(registry,id);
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
                if (mesh->model->Raycast(localOrigin, XMVectorScale(localDirection,1.f/length),hit))
                {
                    const float distance = hit/length;
                    ImVec2 screen;
                    if (distance < nearest && vp.Project(XMVectorMultiplyAdd(ray.direction,
                        XMVectorReplicate(distance),ray.origin),screen))
                    {
                        nearest=distance; best=id;
                    }
                }
            }
            else // Non-mesh entities have selectable viewport markers at their pivots.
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
            BoundingBox transformed;
            bounds.Transform(transformed,world);
            if (first) {total=transformed; first=false;}
            else { BoundingBox merged; BoundingBox::CreateMerged(merged,total,transformed); total=merged; }
        }
        if (!first)
            camera.Frame(total.Center,(std::max)(0.25f,XMVectorGetX(XMVector3Length(XMLoadFloat3(&total.Extents)))));
    }
    struct Handle { ImVec2 tip{}; bool visible=false; };
    void MakeHandles(const Viewport& vp, FXMVECTOR center, ImVec2& origin, Handle (&handles)[3])
    {
        float depth;
        if (!vp.Project(center,origin,&depth)) return;
        const float units = 85.f * 2.f * depth / (vp.Height()*XMVectorGetY(vp.projection.r[1]));
        for (int i=0;i<3;++i)
        {
            auto end=XMVectorMultiplyAdd(Axis(i),XMVectorReplicate(units),center);
            handles[i].visible=vp.Project(end,handles[i].tip) && Distance(origin,handles[i].tip)>12.f;
        }
    }
}

void SceneViewControls::Finish(CrashOut::Scene& scene, EditorDocument& document, bool cancel)
{
    if (dragEntity)
    {
        if (auto* t=scene.GetRegistry().GetComponent<TransformComponent>(dragEntity))
        {
            if (cancel) t->position=startLocal;
            else if (changed) document.Save(scene);
        }
    }
    dragEntity=0; dragAxis=-1; changed=false; looking=false; panning=false;
}

void SceneViewControls::Update(CrashOut::Scene& scene, Camera& camera, EditorDocument& document,
    Entity& selection, ImVec2 min, ImVec2 max, bool hovered)
{
    auto& io=ImGui::GetIO();
    auto& registry=scene.GetRegistry();
    const bool focused=ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
    const bool blocked=ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopupId|ImGuiPopupFlags_AnyPopupLevel);
    if (io.AppFocusLost || blocked || ((dragEntity || looking || panning) && !focused))
        Finish(scene,document,true);
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Right)) looking=false;
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Middle)) panning=false;
    if (dragEntity && (selection!=dragEntity || !registry.HasEntity(dragEntity))) Finish(scene,document,true);
    if (dragEntity && ImGui::IsKeyPressed(ImGuiKey_Escape,false)) Finish(scene,document,true);
    if (blocked || io.AppFocusLost) return;
    if (hovered && !dragEntity)
    {
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Right) && !panning)
        { ImGui::SetWindowFocus(); looking=true; }
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Middle) && !looking)
        { ImGui::SetWindowFocus(); panning=true; }
    }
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
    if (hovered && !dragEntity && !looking && !panning && io.MouseWheel != 0.f)
        camera.MoveLocal(0,0,io.MouseWheel*(io.KeyShift?4.f:1.f));
    if (focused && !looking && !panning && !dragEntity && !io.WantTextInput && !ImGui::IsAnyItemActive() &&
        ImGui::IsKeyChordPressed(ImGuiKey_F)) FrameSelection(scene,selection,camera);

    Viewport vp{min,max,camera.GetView(),camera.GetProjection()};
    if (dragEntity && ImGui::IsMousePosValid())
    {
        float parameter;
        const auto origin=XMLoadFloat3(&startWorld);
        const auto axis=Axis(dragAxis);
        if (AxisParameter(vp.MouseRay(io.MousePos),origin,axis,parameter))
        {
            float delta=parameter-startParameter;
            if (io.KeyCtrl) delta=std::round(delta*2.f)*0.5f;
            XMMATRIX inverse;
            auto parent=scene.GetParent(dragEntity);
            if (InverseWorld(parent?CrashOut::TransformSystem::GetWorldMatrix(registry,parent):XMMatrixIdentity(),inverse))
            {
                auto* t=registry.GetComponent<TransformComponent>(dragEntity);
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
    if (dragEntity && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) Finish(scene,document);
    int hot=-1;
    ImVec2 origin{};
    Handle handles[3]{};
    if (registry.HasComponent<TransformComponent>(selection))
    {
        auto center=CrashOut::TransformSystem::GetWorldMatrix(registry,selection).r[3];
        MakeHandles(vp,center,origin,handles);
        if (hovered && !looking && !panning && !dragEntity)
        {
            float nearest=8.f;
            for (int i=0;i<3;++i) if (handles[i].visible)
            {
                ImVec2 start{origin.x+(handles[i].tip.x-origin.x)*0.18f,origin.y+(handles[i].tip.y-origin.y)*0.18f};
                float distance=SegmentDistance(io.MousePos,start,handles[i].tip);
                if (distance<nearest) {nearest=distance; hot=i;}
            }
            if (hot>=0 && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
            {
                XMMATRIX inverse;
                Entity parent=scene.GetParent(selection);
                if (InverseWorld(parent?CrashOut::TransformSystem::GetWorldMatrix(registry,parent):XMMatrixIdentity(),inverse) &&
                    AxisParameter(vp.MouseRay(io.MousePos),center,Axis(hot),startParameter))
                {
                    ImGui::SetWindowFocus(); dragEntity=selection; dragAxis=hot;
                    startLocal=registry.GetComponent<TransformComponent>(selection)->position;
                    XMStoreFloat3(&startWorld,center); changed=false;
                }
            }
        }
    }
    if (hovered && !looking && !panning && !dragEntity && hot<0 && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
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
        for (auto& h:handles) h={};
        MakeHandles(vp,CrashOut::TransformSystem::GetWorldMatrix(registry,selection).r[3],origin,handles);
        const ImU32 colors[]={IM_COL32(239,75,75,255),IM_COL32(75,220,110,255),IM_COL32(75,145,255,255)};
        const char* labels[]={"X","Y","Z"};
        for (int i=0;i<3;++i) if (handles[i].visible)
        {
            ImVec2 tip=handles[i].tip;
            const float length=Distance(origin,tip), dx=(tip.x-origin.x)/length, dy=(tip.y-origin.y)/length;
            ImU32 color=(hot==i || dragAxis==i)?IM_COL32(255,220,80,255):colors[i];
            ImVec2 base{tip.x-dx*13.f,tip.y-dy*13.f};
            draw->AddLine(origin,base,color,3.f);
            draw->AddTriangleFilled(tip,{base.x-dy*5.f,base.y+dx*5.f},{base.x+dy*5.f,base.y-dx*5.f},color);
            draw->AddText({tip.x+5.f,tip.y+3.f},color,labels[i]);
        }
        if (handles[0].visible || handles[1].visible || handles[2].visible)
            draw->AddCircleFilled(origin,4.f,IM_COL32(250,230,160,255));
    }
    draw->PopClipRect();
}
