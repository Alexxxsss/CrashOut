#include "AnimationGraphPanel.h"
#include "Animation/BlendSpace2D.h"
#include "../AssetDragDrop.h"
#include <imgui.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <vector>
#include <unordered_map>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace fs=std::filesystem;
using namespace GraphEditor;
namespace
{
    constexpr float NodeWidth=190,NodeHeight=76,PortRadius=7;
    constexpr int NoNode=-2,AnyNode=-1;
    ImU32 OpaqueStyleColor(ImGuiCol index)
    {
        auto color=ImGui::GetStyleColorVec4(index);
        color.w=1.f;
        return ImGui::GetColorU32(color);
    }
    ImVec2 Add(ImVec2 a,ImVec2 b) { return {a.x+b.x,a.y+b.y}; }
    ImVec2 Sub(ImVec2 a,ImVec2 b) { return {a.x-b.x,a.y-b.y}; }
    ImVec2 Mul(ImVec2 a,float s) {return {a.x*s,a.y*s};}
    float Dot(ImVec2 a,ImVec2 b) {return a.x*b.x+a.y*b.y;}
    float Length(ImVec2 a) {return std::sqrt(Dot(a,a));}
    bool Contains(ImVec2 p,ImVec2 min,ImVec2 max)
    {return p.x>=min.x && p.x<=max.x && p.y>=min.y && p.y<=max.y;}
    float SegmentDistance(ImVec2 p,ImVec2 a,ImVec2 b)
    {
        auto v=Sub(b,a);
        auto w=Sub(p,a);
        float denom=Dot(v,v);
        float t=denom>0?std::clamp(Dot(w,v)/denom,0.f,1.f):0;
        return Length(Sub(p,Add(a,Mul(v,t))));
    }
    struct Curve
    {
        ImVec2 a,b,c,d;
        ImVec2 At(float t) const
        {
            float u=1-t;
            return Add(Add(Mul(a,u*u*u),Mul(b,3*u*u*t)),Add(Mul(c,3*u*t*t),Mul(d,t*t*t)));
        }
        float Distance(ImVec2 point) const
        {
            float nearest=(std::numeric_limits<float>::max)();
            auto last=a;
            for(int i=1;i<=28;++i)
            {
                auto next=At(float(i)/28);
                nearest=(std::min)(nearest,SegmentDistance(point,last,next));
                last=next;
            }
            return nearest;
        }
    };
    Curve MakeCurve(ImVec2 start,ImVec2 end,float zoom,float offset=0)
    {
        const float reach=(std::max)(55.f*zoom,std::abs(end.x-start.x)*.48f);
        // Backwards connections arc away from forward connections.
        float bend=end.x<start.x ? 48.f*zoom : 0.f;
        return {start,{start.x+reach,start.y+bend+offset},
            {end.x-reach,end.y+bend+offset},end};
    }
    void DrawArrow(ImDrawList* draw,const Curve& curve,ImU32 color,float zoom)
    {
        auto tip=curve.At(.60f), tail=curve.At(.56f);
        auto direction=Sub(tip,tail);
        float length=Length(direction);
        if(length<.01f) return;
        direction=Mul(direction,1/length);
        auto base=Sub(tip,Mul(direction,11.f*zoom));
        auto side=Mul(ImVec2{-direction.y,direction.x},5.f*zoom);
        draw->AddTriangleFilled(tip,Add(base,side),Sub(base,side),color);
    }
    std::string Read(const fs::path& p)
    {
        std::ifstream stream(p,std::ios::binary);
        if(!stream) throw std::runtime_error("Cannot open graph file.");
        stream.seekg(0,std::ios::end);
        auto size=stream.tellg();
        if(size<0 || size>8*1024*1024) throw std::runtime_error("Graph exceeds 8 MiB editor limit.");
        stream.seekg(0);
        std::string text((std::istreambuf_iterator<char>(stream)),{});
        if(stream.bad()) throw std::runtime_error("Cannot read graph file.");
        return text;
    }
    bool EditString(const char* label,std::string& text,bool enter=false)
    {
        std::vector<char> buffer((std::max)(text.size()+1,size_t(2048)),0);
        std::copy(text.begin(),text.end(),buffer.begin());
        if(ImGui::InputText(label,buffer.data(),buffer.size(),enter?ImGuiInputTextFlags_EnterReturnsTrue:0))
        {
            text=buffer.data(); return true;
        }
        return false;
    }
    bool ParameterCombo(const Document& doc,const char* label,std::string& name)
    {
        bool changed=false;
        if(ImGui::BeginCombo(label,name.empty()?"Select parameter":name.c_str()))
        {
            for(const auto& p:doc.parameters)
            {
                if(ImGui::Selectable(p.name.c_str(),p.name==name))
                { name=p.name; changed=true; }
            }
            ImGui::EndCombo();
        }
        return changed;
    }
    bool StateCombo(const Document& doc,const char* label,std::string& name,bool allowAny)
    {
        bool changed=false;
        if(ImGui::BeginCombo(label,name=="*"?"Any State":name.c_str()))
        {
            if(allowAny && ImGui::Selectable("Any State",name=="*")) { name="*"; changed=true; }
            for(const auto& state:doc.states)
                if(ImGui::Selectable(state.name.c_str(),state.name==name)) {name=state.name; changed=true;}
            ImGui::EndCombo();
        }
        return changed;
    }
}

void AnimationGraphPanel::Open(const fs::path& request)
{
    auto next=request.lexically_normal();
    open=true; focusNext=true;
    if(next==path && loaded) return;
    if(dirty && next!=path) {pendingPath=next; return;}
    Load(next);
}
void AnimationGraphPanel::Load(const fs::path& next)
{
    try
    {
        auto bytes=Read(next);
        auto draft=Document::Parse(bytes);
        path=next; doc=std::move(draft); originalBytes=std::move(bytes);
        loaded=true; dirty=false; status.clear();
        selectedState=doc.FindState(doc.initial); selectedTransition=-1; anySelected=false;previewState=-1;
        draggingNode=NoNode; linkFrom.clear(); linkDrag=false; panning=false;
        zoom=1; pan={25,25}; frameRequested=true;
    }
    catch(const std::exception& e)
    {
        // Failed open doesn't destroy the previous graph or its unsaved draft.
        if(!loaded) path=next;
        status=std::string("Open failed: ")+e.what();
    }
}
bool AnimationGraphPanel::Save()
{
    if(!loaded) return false;
    fs::path temp;
    try
    {
        auto bytes=doc.Serialize();
        if(Read(path)!=originalBytes)
            throw std::runtime_error("File changed on disk. Reload before overwriting it.");
        temp=path; temp+=L".editor-tmp";
        if(fs::exists(temp))
        {
            temp.clear();
            throw std::runtime_error("A previous editor temporary file exists beside the graph.");
        }
        std::ofstream stream(temp,std::ios::binary|std::ios::trunc);
        stream<<bytes; stream.close();
        if(!stream) throw std::runtime_error("Cannot write graph.");
#ifdef _WIN32
        if(!MoveFileExW(temp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))
            throw std::runtime_error("Cannot replace graph file.");
#else
        fs::rename(temp,path);
#endif
        originalBytes=std::move(bytes); dirty=false;
        status="Saved. Start Play or reload the Animator to use the changes.";
        return true;
    }
    catch(const std::exception& e)
    {
        if(!temp.empty()) {std::error_code ec; fs::remove(temp,ec);}
        status=std::string("Save failed: ")+e.what();
        return false;
    }
}
void AnimationGraphPanel::SelectState(int index)
{
    if(selectedState!=index) previewState=-1;
    selectedState=index>=0?index:-1;
    anySelected=index==AnyNode; selectedTransition=-1;
}
void AnimationGraphPanel::SelectTransition(int index)
{
    selectedTransition=index; selectedState=-1; anySelected=false;
}
void AnimationGraphPanel::CreateState(Point p,int dimensions)
{
    try
    {
        // Toolbar creates at the view center; offset successive nodes so they
        // never land directly on top of each other.
        auto overlap=[&](Point q){return std::abs(p.x-q.x)<NodeWidth*.8f && std::abs(p.y-q.y)<NodeHeight*.8f;};
        for(int i=0;i<100 && (overlap(doc.anyPosition) ||
            std::any_of(doc.states.begin(),doc.states.end(),[&](const auto& s){return overlap(s.position);}));++i)
            p.y+=NodeHeight+35;
        SelectState(doc.AddState(p,dimensions)); Changed();
    }
    catch(const std::exception& e) {status=e.what();}
}
void AnimationGraphPanel::Connect(const std::string& to)
{
    try {SelectTransition(doc.AddTransition(linkFrom,to)); Changed();}
    catch(const std::exception& e) {status=e.what();}
    linkFrom.clear(); linkDrag=false;
}
void AnimationGraphPanel::FrameGraph()
{
    Point min=doc.anyPosition,max={min.x+NodeWidth,min.y+NodeHeight};
    for(const auto& s:doc.states)
    {
        min.x=(std::min)(min.x,s.position.x); min.y=(std::min)(min.y,s.position.y);
        max.x=(std::max)(max.x,s.position.x+NodeWidth); max.y=(std::max)(max.y,s.position.y+NodeHeight);
    }
    const float w=(std::max)(1.f,max.x-min.x),h=(std::max)(1.f,max.y-min.y);
    zoom=std::clamp((std::min)((canvasSize.x-55)/w,(canvasSize.y-55)/h),.25f,1.2f);
    pan={(canvasSize.x-w*zoom)/2-min.x*zoom,(canvasSize.y-h*zoom)/2-min.y*zoom};
}

void AnimationGraphPanel::Draw(bool canEdit,const ClipValidator& validateClips)
{
    focused=false;
    if(!open) return;
    const auto work=ImGui::GetMainViewport()->WorkSize;
    ImGui::SetNextWindowSize(ImVec2(
        (std::max)(320.f,(std::min)(1200.f,work.x-40.f)),
        (std::max)(240.f,(std::min)(660.f,work.y-40.f))),ImGuiCond_FirstUseEver);
    if(focusNext) {ImGui::SetNextWindowFocus(); focusNext=false;}
    const auto flags=ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | (dirty?ImGuiWindowFlags_UnsavedDocument:0);
    bool visible=ImGui::Begin("Animation Graph",&open,flags);
    focused=ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
    if(visible)
    {
        ImGui::TextWrapped("%s%s",EditorPathText(path.filename()).c_str(),dirty?"  (unsaved)":"");
        if(!canEdit) ImGui::TextDisabled("Stop Play or wait for builds before editing.");
        if(!status.empty()) ImGui::TextWrapped("%s",status.c_str());
        ImGui::BeginDisabled(!canEdit || !loaded);
        if(ImGui::Button("Save Graph") || (focused &&
           ImGui::IsKeyChordPressed(ImGuiMod_Ctrl|ImGuiKey_S) && canEdit && loaded)) Save();
        ImGui::SameLine();
        if(ImGui::Button("+ State"))
            CreateState({(canvasSize.x*.4f-pan.x)/zoom,(canvasSize.y*.4f-pan.y)/zoom},false);
        ImGui::SameLine();
        if(ImGui::Button("+ 1D Tree"))
            CreateState({(canvasSize.x*.55f-pan.x)/zoom,(canvasSize.y*.55f-pan.y)/zoom},1);
        ImGui::SameLine();
        if(ImGui::Button("+ 2D Tree"))
            CreateState({(canvasSize.x*.55f-pan.x)/zoom,(canvasSize.y*.55f-pan.y)/zoom},2);
        ImGui::EndDisabled();
        ImGui::SameLine();
        if(ImGui::Button("Frame All")) frameRequested=true;
        ImGui::SameLine();
        if(ImGui::Button("Reload"))
        {
            if(dirty) reloadRequested=true;
            else Load(path);
        }
        ImGui::SameLine();
        ImGui::BeginDisabled(!canEdit || !loaded || dirty);
        if(ImGui::Button("Validate FBX clips"))
        {
            try {validateClips(path); status="Graph and external FBX clips are valid.";}
            catch(const std::exception& e) {status=std::string("Clip validation failed: ")+e.what();}
        }
        ImGui::EndDisabled();
        ImGui::TextDisabled("Drag nodes | Drag output port to another state | Middle mouse: pan | Wheel: zoom");
        if(loaded)
        {
            // Parameters and transition overview on the left, editable
            // selection details on the right. Keep the graph centered.
            const auto available=ImGui::GetContentRegionAvail();
            const bool wide=available.x>=720.f;
            if(wide!=wideLayout) {wideLayout=wide;frameRequested=true;}
            const float height=(std::max)(1.f,available.y-4.f);
            auto overview=[&](){
                DrawParameters();
                ImGui::Separator();
                DrawTransitionList();
            };
            if(ImGui::BeginTable(wide?"GraphLayoutWide":"GraphLayoutCompact",wide?3:2,
                ImGuiTableFlags_Resizable|ImGuiTableFlags_BordersInnerV))
            {
                const bool spacious=available.x>=1000.f;
                ImGui::TableSetupColumn("Parameters / Transitions",ImGuiTableColumnFlags_WidthFixed,spacious?245.f:185.f);
                ImGui::TableSetupColumn("Graph",ImGuiTableColumnFlags_WidthStretch,1.f);
                if(wide) ImGui::TableSetupColumn("Details",ImGuiTableColumnFlags_WidthFixed,spacious?285.f:215.f);
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                if(ImGui::BeginChild("GraphParameters",ImVec2(0,height)))
                {
                    ImGui::BeginDisabled(!canEdit);
                    if(wide) overview();
                    else if(ImGui::BeginTabBar("GraphSidebar"))
                    {
                        if(ImGui::BeginTabItem("Overview"))
                        {overview();ImGui::EndTabItem();}
                        if(ImGui::BeginTabItem("Details"))
                        {DrawDetails();ImGui::EndTabItem();}
                        ImGui::EndTabBar();
                    }
                    ImGui::EndDisabled();
                }
                ImGui::EndChild();
                ImGui::TableSetColumnIndex(1);
                if(ImGui::BeginChild("GraphCanvasArea",ImVec2(0,height),0,
                    ImGuiWindowFlags_NoScrollbar|ImGuiWindowFlags_NoScrollWithMouse))
                    DrawCanvas(canEdit);
                ImGui::EndChild();
                if(wide)
                {
                    ImGui::TableSetColumnIndex(2);
                    if(ImGui::BeginChild("GraphDetails",ImVec2(0,height)))
                    {
                        ImGui::BeginDisabled(!canEdit);
                        DrawDetails();
                        ImGui::EndDisabled();
                    }
                    ImGui::EndChild();
                }
                ImGui::EndTable();
            }
        }
        if(pendingPath || reloadRequested) ImGui::OpenPopup("Unsaved graph");
        if(ImGui::BeginPopupModal("Unsaved graph",nullptr,ImGuiWindowFlags_AlwaysAutoResize))
        {
            ImGui::TextWrapped("Save your changes to %s before continuing?",EditorPathText(path.filename()).c_str());
            auto proceed=[&](){
                auto target=pendingPath.value_or(path);
                pendingPath.reset(); reloadRequested=false;
                Load(target); ImGui::CloseCurrentPopup();
            };
            ImGui::BeginDisabled(!canEdit);
            if(ImGui::Button("Save & continue") && Save()) proceed();
            ImGui::EndDisabled();
            ImGui::SameLine();
            if(ImGui::Button("Discard & continue"))
            {
                // Only discard once the replacement file can actually be loaded.
                proceed();
            }
            ImGui::SameLine();
            if(ImGui::Button("Cancel"))
            {pendingPath.reset();reloadRequested=false;ImGui::CloseCurrentPopup();}
            ImGui::EndPopup();
        }
    }
    ImGui::End();
    if(!open) {draggingNode=NoNode; panning=false; linkFrom.clear();linkDrag=false;}
}

void AnimationGraphPanel::DrawCanvas(bool canEdit)
{
    auto available=ImGui::GetContentRegionAvail();
    canvasSize={(std::max)(1.f,available.x),(std::max)(1.f,available.y)};
    if(frameRequested) {FrameGraph();frameRequested=false;}
    auto origin=ImGui::GetCursorScreenPos();
    auto end=Add(origin,{canvasSize.x,canvasSize.y});
    ImGui::InvisibleButton("GraphCanvas",ImVec2(canvasSize.x,canvasSize.y),
        ImGuiButtonFlags_MouseButtonLeft|ImGuiButtonFlags_MouseButtonRight|ImGuiButtonFlags_MouseButtonMiddle);
    bool hovered=ImGui::IsItemHovered();
    auto mouse=ImGui::GetIO().MousePos;
    auto world=[&](ImVec2 p) {return Point{(p.x-origin.x-pan.x)/zoom,(p.y-origin.y-pan.y)/zoom};};
    auto screen=[&](Point p) {return ImVec2{origin.x+pan.x+p.x*zoom,origin.y+pan.y+p.y*zoom};};
    auto nodePosition=[&](int i)->Point& {return i==AnyNode?doc.anyPosition:doc.states[i].position;};
    auto nodeName=[&](int i)->std::string {return i==AnyNode?"*":doc.states[i].name;};
    auto output=[&](int i) {return Add(screen(nodePosition(i)),{NodeWidth*zoom,NodeHeight*.5f*zoom});};
    auto input=[&](int i) {return Add(screen(nodePosition(i)),{0,NodeHeight*.5f*zoom});};
    if(hovered && ImGui::GetIO().MouseWheel!=0 && draggingNode==NoNode && linkFrom.empty())
    {
        auto fixed=world(mouse);
        zoom=std::clamp(zoom*std::pow(1.15f,ImGui::GetIO().MouseWheel),.25f,2.0f);
        pan={mouse.x-origin.x-fixed.x*zoom,mouse.y-origin.y-fixed.y*zoom};
    }
    if(hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Middle)) panning=true;
    if(panning)
    {
        if(ImGui::IsMouseDown(ImGuiMouseButton_Middle))
        {
            pan.x+=ImGui::GetIO().MouseDelta.x; pan.y+=ImGui::GetIO().MouseDelta.y;
        }
        else panning=false;
    }
    int hit=NoNode,port=NoNode;
    for(int i=int(doc.states.size())-1;i>=AnyNode;--i)
    {
        auto min=screen(nodePosition(i));
        if(hit==NoNode && Contains(mouse,min,Add(min,{NodeWidth*zoom,NodeHeight*zoom}))) hit=i;
        if(port==NoNode && Length(Sub(mouse,output(i)))< (std::max)(10.f,PortRadius*zoom+3)) port=i;
    }
    struct Edge {int index,from,to;float offset;Curve curve;};
    std::vector<Edge> edges;
    std::unordered_map<std::string,int> duplicatesByPair;
    for(int i=0;i<int(doc.transitions.size());++i)
    {
        auto& t=doc.transitions[i];
        int a=t.from=="*"?AnyNode:doc.FindState(t.from),b=doc.FindState(t.to);
        if((a<0 && t.from!="*") || b<0 || a==b) continue;
        const float offset=float(duplicatesByPair[std::to_string(a)+":"+std::to_string(b)]++)*24*zoom;
        edges.push_back({i,a,b,offset,MakeCurve(output(a),input(b),zoom,offset)});
    }
    int edgeHit=-1;
    if(hovered && hit==NoNode && port==NoNode)
    {
        float nearest=10;
        for(auto& edge:edges)
        {
            float d=edge.curve.Distance(mouse);
            if(d<nearest) {nearest=d;edgeHit=edge.index;}
        }
    }
    if(!canEdit)
    {draggingNode=NoNode;linkFrom.clear();linkDrag=false;}
    if(hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
    {
        if(canEdit && !linkFrom.empty() && !linkDrag)
        {
            if(hit>=0 && nodeName(hit)!=linkFrom) Connect(nodeName(hit));
            else linkFrom.clear();
        }
        else if(canEdit && port!=NoNode)
        {
            linkFrom=nodeName(port);linkDrag=true;
            SelectState(port);
        }
        else if(hit!=NoNode)
        {
            SelectState(hit);
            if(canEdit) draggingNode=hit;
        }
        else if(edgeHit>=0) SelectTransition(edgeHit);
        else {selectedState=selectedTransition=-1;anySelected=false;}
    }
    if(draggingNode!=NoNode)
    {
        if(ImGui::IsMouseDown(ImGuiMouseButton_Left))
        {
            auto delta=ImGui::GetIO().MouseDelta;
            if((delta.x!=0 || delta.y!=0) && ImGui::IsMouseDragging(ImGuiMouseButton_Left))
            {
                auto& p=nodePosition(draggingNode);
                p.x=std::clamp(p.x+delta.x/zoom,-100000.f,100000.f);
                p.y=std::clamp(p.y+delta.y/zoom,-100000.f,100000.f);
                Changed();
            }
        }
        else draggingNode=NoNode;
    }
    if(linkDrag && ImGui::IsMouseReleased(ImGuiMouseButton_Left))
    {
        if(hovered && hit>=0 && nodeName(hit)!=linkFrom) Connect(nodeName(hit));
        else {linkFrom.clear();linkDrag=false;}
    }
    if(focused && ImGui::IsKeyPressed(ImGuiKey_Escape)) {linkFrom.clear();linkDrag=false;}
    if(hovered && canEdit && ImGui::IsMouseClicked(ImGuiMouseButton_Right))
    {
        contextPosition=world(mouse); contextNode=hit; contextTransition=edgeHit;
        if(port!=NoNode) contextNode=port;
        if(contextNode!=NoNode) SelectState(contextNode);
        else if(edgeHit>=0) SelectTransition(edgeHit);
        ImGui::OpenPopup("GraphContext");
    }
    auto* draw=ImGui::GetWindowDrawList();
    draw->PushClipRect(origin,end,true);
    const ImU32 background=OpaqueStyleColor(ImGuiCol_WindowBg);
    const ImU32 nodeFill=OpaqueStyleColor(ImGuiCol_TableHeaderBg);
    const ImU32 border=ImGui::GetColorU32(ImGuiCol_Border);
    const ImU32 grid=ImGui::GetColorU32(ImGuiCol_Border,.35f);
    const ImU32 line=ImGui::GetColorU32(ImGuiCol_TextDisabled);
    const ImU32 accent=ImGui::GetColorU32(ImGuiCol_HeaderActive);
    const ImU32 text=ImGui::GetColorU32(ImGuiCol_Text);
    const float rounding=ImGui::GetStyle().FrameRounding*zoom;
    draw->AddRectFilled(origin,end,background);
    float spacing=48*zoom;
    auto x0=std::fmod(pan.x,spacing),y0=std::fmod(pan.y,spacing);
    if(x0<0) x0+=spacing;
    if(y0<0) y0+=spacing;
    for(float x=origin.x+x0;x<end.x;x+=spacing) draw->AddLine({x,origin.y},{x,end.y},grid);
    for(float y=origin.y+y0;y<end.y;y+=spacing) draw->AddLine({origin.x,y},{end.x,y},grid);
    // Recompute endpoints after a node drag so connections move with the cards.
    for(auto& edge:edges)
    {
        auto c=MakeCurve(output(edge.from),input(edge.to),zoom,edge.offset);
        auto color=edge.index==selectedTransition?accent:edge.index==edgeHit?text:line;
        draw->AddBezierCubic(c.a,c.b,c.c,c.d,color,edge.index==selectedTransition?2.5f:1.5f,28);
        DrawArrow(draw,c,color,zoom);
    }
    if(!linkFrom.empty())
    {
        int source=linkFrom=="*"?AnyNode:doc.FindState(linkFrom);
        if(source>=0 || linkFrom=="*")
        {
            auto c=MakeCurve(output(source),mouse,zoom);
            draw->AddBezierCubic(c.a,c.b,c.c,c.d,accent,2.f,28);
        }
    }
    for(int i=AnyNode;i<int(doc.states.size());++i)
    {
        auto p=screen(nodePosition(i)),q=Add(p,{NodeWidth*zoom,NodeHeight*zoom});
        bool initial=i>=0 && doc.states[i].name==doc.initial;
        bool selection=i==AnyNode?anySelected:i==selectedState;
        bool blend=i>=0 && doc.states[i].blend;
        draw->AddRectFilled(p,q,nodeFill,rounding);
        draw->AddRect(p,q,selection?accent:hit==i?line:border,rounding,selection?2.f:1.f);
        float font=ImGui::GetFontSize()*std::clamp(zoom,.6f,1.8f);
        auto name=i==AnyNode?std::string("Any State"):doc.states[i].name;
        draw->PushClipRect(Add(p,{8*zoom,8*zoom}),Sub(q,{8*zoom,5*zoom}),true);
        draw->AddText(ImGui::GetFont(),font,Add(p,{12*zoom,15*zoom}),text,name.c_str());
        auto subtitle=i==AnyNode?std::string("Any-state transitions"):std::string(initial?"Entry | ":"")+(blend?(doc.states[i].blend2D?"2D Blend Tree":"1D Blend Tree"):"Clip");
        draw->AddText(ImGui::GetFont(),font*.85f,Add(p,{12*zoom,43*zoom}),line,subtitle.c_str());
        draw->PopClipRect();
        if(i>=0) draw->AddCircleFilled(input(i),PortRadius*zoom,line);
        draw->AddCircleFilled(output(i),PortRadius*zoom,port==i?accent:line);
        draw->AddCircle(output(i),PortRadius*zoom,border,0,1);
    }
    draw->AddRect(origin,end,border);
    draw->PopClipRect();
    if(ImGui::BeginPopup("GraphContext"))
    {
        ImGui::BeginDisabled(!canEdit);
        if(contextNode==NoNode && contextTransition<0)
        {
            if(ImGui::MenuItem("Create State")) CreateState(contextPosition,false);
            if(ImGui::MenuItem("Create 1D Blend Tree")) CreateState(contextPosition,1);
            if(ImGui::MenuItem("Create 2D Blend Tree")) CreateState(contextPosition,2);
        }
        else if(contextNode!=NoNode)
        {
            if(ImGui::MenuItem("Make Transition"))
            {linkFrom=nodeName(contextNode);linkDrag=false;}
            if(contextNode>=0 && ImGui::MenuItem("Set as Entry State"))
            {doc.initial=doc.states[contextNode].name;Changed();}
        }
        else if(contextTransition>=0)
            ImGui::TextDisabled("Edit or delete the selected transition in Details.");
        ImGui::EndDisabled();
        ImGui::EndPopup();
    }
}

void AnimationGraphPanel::DrawDetails()
{
    ImGui::SeparatorText("Details");
    if(selectedState>=0 && selectedState<int(doc.states.size())) DrawStateDetails();
    else if(selectedTransition>=0 && selectedTransition<int(doc.transitions.size())) DrawTransition();
    else if(anySelected)
        ImGui::TextWrapped("Any State can transition from any active state except the destination. Drag its output to a state.");
    else
        ImGui::TextWrapped("Select a state or transition line to edit it. Right-click the canvas to create states.");
}
void AnimationGraphPanel::DrawClip(Clip& clip,int dimensions)
{
    ImGui::TextUnformatted("Motion (.fbx)");
    const auto label=clip.file.empty()?std::string("Embedded clip / drop FBX"):clip.file;
    ImGui::Button((label+"###Motion").c_str(),ImVec2(-1,0));
    if(auto dropped=AcceptAsset({L".fbx"}))
    {clip.file=*dropped;clip.index=0;Changed();}
    ImGui::SetNextItemWidth(-1);
    if(EditString("##FBXPath",clip.file)) Changed();
    if(ImGui::IsItemHovered()) ImGui::SetTooltip("Project-relative path, e.g. Assets/Animations/Walk.fbx");
    if(!clip.file.empty() && ImGui::SmallButton("Use embedded clip"))
    {clip.file.clear();clip.index=0;Changed();}
    ImGui::SetNextItemWidth(100);
    if(ImGui::DragInt("Clip index",&clip.index,1,0,100000,"%d",ImGuiSliderFlags_AlwaysClamp)) Changed();
    if(dimensions==1)
    {
        ImGui::SetNextItemWidth(100);
        if(ImGui::DragFloat("Threshold",&clip.threshold,.02f)) Changed();
    }
    else if(dimensions==2)
    {
        ImGui::SetNextItemWidth(100);
        if(ImGui::DragFloat("X",&clip.threshold,.02f)) Changed();
        ImGui::SetNextItemWidth(100);
        if(ImGui::DragFloat("Y",&clip.thresholdY,.02f)) Changed();
    }
}
void AnimationGraphPanel::DrawBlendSpace2D(const State& state)
{
    if(state.clips.empty()) return;
    if(previewState!=selectedState)
    {
        previewState=selectedState;
        auto x=doc.FindParameter(state.blendParameter),y=doc.FindParameter(state.blendParameterY);
        previewX=x>=0?doc.parameters[x].value:0;
        previewY=y>=0?doc.parameters[y].value:0;
    }
    ImGui::SeparatorText("2D Blend Preview");
    ImGui::SetNextItemWidth(100);
    ImGui::DragFloat("Preview X",&previewX,.02f);
    ImGui::SetNextItemWidth(100);
    ImGui::DragFloat("Preview Y",&previewY,.02f);
    if(!std::isfinite(previewX)) previewX=0;
    if(!std::isfinite(previewY)) previewY=0;
    std::vector<CrashOut::BlendPoint2D> points;
    double minX=0,maxX=0,minY=0,maxY=0;
    for(const auto& c:state.clips)
    {
        if(!std::isfinite(c.threshold) || !std::isfinite(c.thresholdY))
        {ImGui::TextDisabled("Invalid blend coordinates.");return;}
        points.push_back({c.threshold,c.thresholdY});
        minX=(std::min)(minX,double(c.threshold));maxX=(std::max)(maxX,double(c.threshold));
        minY=(std::min)(minY,double(c.thresholdY));maxY=(std::max)(maxY,double(c.thresholdY));
    }
    auto padX=(std::max)(.25,(maxX-minX)*.12),padY=(std::max)(.25,(maxY-minY)*.12);
    minX-=padX;maxX+=padX;minY-=padY;maxY+=padY;
    const auto size=ImVec2((std::max)(1.f,ImGui::GetContentRegionAvail().x),145);
    const auto p=ImGui::GetCursorScreenPos(),q=Add(p,size);
    auto screen=[&](double x,double y){
        return ImVec2{p.x+float((x-minX)/(maxX-minX))*size.x,
            q.y-float((y-minY)/(maxY-minY))*size.y};
    };
    ImGui::InvisibleButton("BlendPreviewCanvas",size);
    if(ImGui::IsItemActive() && ImGui::IsMouseDown(ImGuiMouseButton_Left))
    {
        const auto m=ImGui::GetIO().MousePos;
        const double fx=std::clamp(double(m.x-p.x)/size.x,0.,1.);
        const double fy=std::clamp(double(q.y-m.y)/size.y,0.,1.);
        previewX=float(std::clamp(minX+fx*(maxX-minX),-double((std::numeric_limits<float>::max)()),double((std::numeric_limits<float>::max)())));
        previewY=float(std::clamp(minY+fy*(maxY-minY),-double((std::numeric_limits<float>::max)()),double((std::numeric_limits<float>::max)())));
    }
    auto weights=CrashOut::BlendWeights2D(points,previewX,previewY);
    auto* draw=ImGui::GetWindowDrawList();
    const auto text=ImGui::GetColorU32(ImGuiCol_Text);
    const auto edge=ImGui::GetColorU32(ImGuiCol_Border);
    const auto accent=ImGui::GetColorU32(ImGuiCol_HeaderActive);
    draw->PushClipRect(p,q,true);
    draw->AddRectFilled(p,q,OpaqueStyleColor(ImGuiCol_WindowBg));
    draw->AddRect(p,q,edge);
    auto zero=screen(0,0);
    draw->AddLine({p.x,zero.y},{q.x,zero.y},edge);
    draw->AddLine({zero.x,p.y},{zero.x,q.y},edge);
    for(size_t i=0;i<points.size();++i)
    {
        auto pos=screen(points[i].x,points[i].y);
        draw->AddCircleFilled(pos,4.f+float(weights[i])*4.f,weights[i]>.001?accent:text);
        auto label=std::to_string(i+1);
        draw->AddText(Add(pos,{6,-8}),text,label.c_str());
    }
    auto cursor=screen(std::clamp(double(previewX),minX,maxX),std::clamp(double(previewY),minY,maxY));
    draw->AddCircle(cursor,8,accent,0,2);
    draw->AddLine(Add(cursor,{-11,0}),Add(cursor,{11,0}),accent,1);
    draw->AddLine(Add(cursor,{0,-11}),Add(cursor,{0,11}),accent,1);
    draw->PopClipRect();
    ImGui::TextDisabled("Click or drag to preview weights.");
    for(size_t i=0;i<weights.size();++i)
        if(weights[i]>.0001)
        {
            ImGui::Text("Motion %zu",i+1);
            ImGui::SameLine();
            char label[32];std::snprintf(label,sizeof(label),"%.1f%%",weights[i]*100);
            ImGui::ProgressBar(float(weights[i]),ImVec2(-1,0),label);
        }
    ImGui::TextDisabled("Preview only; defaults are on the left.");
}

void AnimationGraphPanel::DrawStateDetails()
{
    const int index=selectedState;
    auto& s=doc.states[index];
    ImGui::PushID("StateDetails");
    ImGui::TextUnformatted("State");
    auto name=s.name;
    if(EditString("Name",name,true))
    {
        try
        {
            auto old=s.name;
            doc.RenameState(index,name);
            if(linkFrom==old) linkFrom=name;
            Changed();
        }
        catch(const std::exception& e) {status=e.what();}
    }
    if(ImGui::IsItemHovered()) ImGui::SetTooltip("Press Enter to rename. Transition references update automatically.");
    if(doc.initial==s.name)
        ImGui::TextDisabled("Entry state");
    else if(ImGui::Button("Set as Entry State")) {doc.initial=s.name;Changed();}
    if(ImGui::Checkbox("Loop",&s.loop)) Changed();
    if(ImGui::DragFloat("Speed",&s.speed,.02f,0,100,"%.2f",ImGuiSliderFlags_AlwaysClamp)) Changed();

    int kind=s.blend2D?2:s.blend?1:0;
    if(ImGui::Combo("Motion type",&kind,"Animation Clip\0" "1D Blend Tree\0" "2D Blend Tree\0"))
    {
        if(kind==0) ImGui::OpenPopup("Convert to clip?");
        else
        {
            try {doc.SetBlendDimensions(index,kind);Changed();previewState=-1;}
            catch(const std::exception& e){status=e.what();}
        }
    }
    if(ImGui::BeginPopupModal("Convert to clip?",nullptr,ImGuiWindowFlags_AlwaysAutoResize))
    {
        ImGui::TextWrapped("Keep only the first motion and remove the other blend children?");
        if(ImGui::Button("Convert"))
        {
            doc.SetBlendDimensions(index,0);Changed();previewState=-1;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if(ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    if(s.clips.empty()) {s.clips.push_back({});Changed();}
    if(s.blend)
    {
        if(s.blend2D)
        {
            if(ParameterCombo(doc,"X parameter",s.blendParameter)) Changed();
            if(ParameterCombo(doc,"Y parameter",s.blendParameterY)) Changed();
            if(s.blendParameter==s.blendParameterY) ImGui::TextWrapped("Choose two different parameters.");
            DrawBlendSpace2D(s);
        }
        else if(ParameterCombo(doc,"Blend parameter",s.blendParameter)) Changed();
        if(ImGui::Button("+ Motion") && s.clips.size()<500)
        {
            float threshold=s.clips.back().threshold+1;
            if(s.blend2D)
            {
                // Choose an unused coordinate, not just the last sample's X.
                float x=0;
                while(std::any_of(s.clips.begin(),s.clips.end(),[&](const Clip& c){return c.threshold==x && c.thresholdY==0;})) x+=1;
                s.clips.push_back({"",0,x,0});
            }
            else s.clips.push_back({"",0,threshold});
            Changed();
        }
        if(!s.blend2D)
        {
            ImGui::SameLine();
            if(ImGui::Button("Sort thresholds"))
            {
                std::stable_sort(s.clips.begin(),s.clips.end(),[](const auto& a,const auto& b){return a.threshold<b.threshold;});
                Changed();
            }
            ImGui::TextDisabled("Thresholds must increase.");
        }
        else ImGui::TextWrapped("Each motion needs a unique X/Y position.");
        for(int i=0;i<int(s.clips.size());++i)
        {
            ImGui::PushID(i);
            if(ImGui::CollapsingHeader(("Motion "+std::to_string(i+1)).c_str(),ImGuiTreeNodeFlags_DefaultOpen))
            {
                DrawClip(s.clips[i],s.blend2D?2:1);
                ImGui::BeginDisabled(s.clips.size()==1);
                if(ImGui::SmallButton("Remove motion"))
                {
                    s.clips.erase(s.clips.begin()+i);Changed();
                    ImGui::EndDisabled();ImGui::PopID();break;
                }
                ImGui::EndDisabled();
            }
            ImGui::PopID();
        }
    }
    else DrawClip(s.clips.front(),0);
    ImGui::Separator();
    if(ImGui::Button("Make Transition")) {linkFrom=s.name;linkDrag=false;}
    ImGui::TextDisabled("Then click the destination on the canvas.");
    ImGui::BeginDisabled(doc.states.size()<=1);
    if(ImGui::Button("Delete State...")) ImGui::OpenPopup("Delete state?");
    ImGui::EndDisabled();
    if(ImGui::BeginPopupModal("Delete state?",nullptr,ImGuiWindowFlags_AlwaysAutoResize))
    {
        ImGui::TextWrapped("Delete %s and all its incoming/outgoing transitions?",s.name.c_str());
        if(ImGui::Button("Delete"))
        {
            try
            {
                doc.DeleteState(index);
                selectedState=selectedTransition=-1;linkFrom.clear();linkDrag=false;draggingNode=NoNode;
                Changed(); ImGui::CloseCurrentPopup();
            }
            catch(const std::exception& e){status=e.what();}
        }
        ImGui::SameLine();
        if(ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    ImGui::PopID();
}
void AnimationGraphPanel::DrawTransition()
{
    auto& t=doc.transitions[selectedTransition];
    ImGui::PushID("TransitionDetails");
    ImGui::TextUnformatted("Transition");
    if(StateCombo(doc,"From",t.from,true)) Changed();
    if(StateCombo(doc,"To",t.to,false)) Changed();
    if(ImGui::DragFloat("Crossfade (s)",&t.duration,.01f,0,60,"%.3f",ImGuiSliderFlags_AlwaysClamp)) Changed();
    bool exit=t.exitTime>=0;
    if(ImGui::Checkbox("Has exit time",&exit)) {t.exitTime=exit?1.f:-1.f;Changed();}
    if(exit && ImGui::DragFloat("Exit time",&t.exitTime,.01f,0,100,"%.2f",ImGuiSliderFlags_AlwaysClamp)) Changed();
    ImGui::TextDisabled("Exit time is normalized (1 = one cycle).");
    ImGui::SeparatorText("Conditions (all must pass)");
    if(t.conditions.empty()) ImGui::TextDisabled("No conditions: unconditional transition.");
    ImGui::BeginDisabled(doc.parameters.empty());
    if(ImGui::Button("+ Condition"))
    {
        const auto& p=doc.parameters.front();
        t.conditions.push_back({p.name,p.boolean?"==":">",p.boolean?1.f:0.f});Changed();
    }
    ImGui::EndDisabled();
    static const char* ops[]={">","<",">=","<=","==","!="};
    for(int i=0;i<int(t.conditions.size());++i)
    {
        ImGui::PushID(i);
        auto& c=t.conditions[i];
        if(ParameterCombo(doc,"Parameter",c.parameter)) Changed();
        int op=0;
        for(int j=0;j<6;++j) if(c.op==ops[j]) op=j;
        if(ImGui::Combo("Compare",&op,ops,6)) {c.op=ops[op];Changed();}
        int param=doc.FindParameter(c.parameter);
        if(param>=0 && doc.parameters[param].boolean && (c.op=="==" || c.op=="!=") && (c.value==0 || c.value==1))
        {
            bool value=c.value!=0;
            if(ImGui::Checkbox("Value",&value)) {c.value=value?1.f:0.f;Changed();}
        }
        else if(ImGui::DragFloat("Value",&c.value,.02f)) Changed();
        if(ImGui::SmallButton("Remove condition"))
        {
            t.conditions.erase(t.conditions.begin()+i);Changed();ImGui::PopID();break;
        }
        ImGui::Separator();
        ImGui::PopID();
    }
    ImGui::TextDisabled("Transition order determines priority.");
    bool moveUp=false,moveDown=false;
    ImGui::BeginDisabled(selectedTransition==0);
    moveUp=ImGui::Button("Move Up");
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(selectedTransition+1>=int(doc.transitions.size()));
    moveDown=ImGui::Button("Move Down");
    ImGui::EndDisabled();
    if(moveUp) {std::swap(doc.transitions[selectedTransition],doc.transitions[selectedTransition-1]);--selectedTransition;Changed();}
    if(moveDown) {std::swap(doc.transitions[selectedTransition],doc.transitions[selectedTransition+1]);++selectedTransition;Changed();}
    if(ImGui::Button("Delete Transition"))
    {
        doc.transitions.erase(doc.transitions.begin()+selectedTransition);selectedTransition=-1;Changed();
    }
    ImGui::PopID();
}
void AnimationGraphPanel::DrawParameters()
{
    ImGui::SeparatorText("Parameters");
    ImGui::PushID("Parameters");
    int added=-1;
    if(ImGui::Button("+ Float"))
    {
        try {added=doc.AddParameter(false);Changed();} catch(const std::exception& e){status=e.what();}
    }
    ImGui::SameLine();
    if(ImGui::Button("+ Bool"))
    {
        try {added=doc.AddParameter(true);Changed();} catch(const std::exception& e){status=e.what();}
    }
    if(doc.parameters.empty()) ImGui::TextDisabled("No parameters");
    for(int i=0;i<int(doc.parameters.size());++i)
    {
        ImGui::PushID(i);
        auto& p=doc.parameters[i];
        char valueText[48];
        std::snprintf(valueText,sizeof(valueText),"%.4g",double(p.value));
        auto title=p.name+"  ("+(p.boolean?"bool":"float")+")  "+(p.boolean?(p.value!=0?"true":"false"):valueText)+"###Parameter";
        if(i==added) ImGui::SetNextItemOpen(true,ImGuiCond_Always);
        if(ImGui::CollapsingHeader(title.c_str()))
        {
            auto name=p.name;
            if(EditString("Name",name,true))
            {
                try {doc.RenameParameter(i,name);Changed();}
                catch(const std::exception& e){status=e.what();}
            }
            if(ImGui::IsItemHovered()) ImGui::SetTooltip("Press Enter to rename and update every reference.");
            int type=p.boolean?1:0;
            if(ImGui::Combo("Type",&type,"Float\0Bool\0"))
            {
                p.boolean=type==1;
                if(p.boolean) p.value=p.value!=0?1.f:0.f;
                Changed();
            }
            if(p.boolean)
            {
                bool value=p.value!=0;
                if(ImGui::Checkbox("Default",&value)) {p.value=value?1.f:0.f;Changed();}
            }
            else if(ImGui::DragFloat("Default",&p.value,.02f)) Changed();
            if(ImGui::SmallButton("Remove Parameter"))
            {
                try {doc.DeleteParameter(i);Changed();ImGui::PopID();break;}
                catch(const std::exception& e){status=e.what();}
            }
        }
        ImGui::PopID();
    }
    ImGui::PopID();
}
void AnimationGraphPanel::DrawTransitionList()
{
    if(!ImGui::CollapsingHeader("Transitions",ImGuiTreeNodeFlags_DefaultOpen)) return;
    ImGui::PushID("Transitions");
    for(int i=0;i<int(doc.transitions.size());++i)
    {
        const auto& t=doc.transitions[i];
        auto label=std::to_string(i+1)+". "+(t.from=="*"?"Any State":t.from)+" -> "+t.to;
        ImGui::PushID(i);
        if(ImGui::Selectable(label.c_str(),selectedTransition==i)) SelectTransition(i);
        ImGui::TextDisabled("%.2fs | %zu condition(s)",t.duration,t.conditions.size());
        if(t.exitTime>=0) ImGui::TextDisabled("Exit time: %.2f",t.exitTime);
        ImGui::PopID();
    }
    ImGui::PopID();
}
