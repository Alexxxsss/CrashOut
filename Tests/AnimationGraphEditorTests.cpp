#include "TestSupport.h"
#include "AnimationGraph/AnimationGraphDocument.h"
#include "AnimationGraph/AnimationGraphPanel.h"
#include "Animation/BlendSpace2D.h"
#include <numeric>
#include <imgui.h>
#include <imgui_internal.h>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <cmath>
#include <chrono>
#include <cstring>
#include <stdexcept>

using namespace GraphEditor;
namespace
{
    const char* OldGraph=R"({
      "version":1,"initial":"Idle","parameters":{"Speed":0,"Jump":0},
      "states":[{"name":"Idle","file":"Assets/Animations/Idle.fbx"},
        {"name":"Move","blend":{"parameter":"Speed","children":[{"threshold":0,"clip":0},{"threshold":2,"file":"Assets/Animations/Run.fbx","clip":0}]}}],
      "transitions":[{"from":"Idle","to":"Move","conditions":[{"parameter":"Speed","op":">","value":0.1}]}]
    })";
    template<class F> void Throws(F function)
    {
        bool threw=false;try {function();} catch(const std::exception&) {threw=true;}
        CHECK(threw);
    }
    void TestDocument()
    {
        auto doc=Document::Parse(OldGraph);
        doc.Validate();
        CHECK(doc.states.size()==2 && doc.transitions.size()==1);
        CHECK(doc.states[0].clips[0].file=="Assets/Animations/Idle.fbx");
        CHECK(doc.states[1].blend && doc.states[1].clips.size()==2);
        int speed=doc.FindParameter("Speed");
        doc.RenameParameter(speed,"Velocity");
        CHECK(doc.states[1].blendParameter=="Velocity");
        CHECK(doc.transitions[0].conditions[0].parameter=="Velocity");
        Throws([&]{doc.DeleteParameter(speed);});
        doc.RenameState(0,"Stand");
        CHECK(doc.initial=="Stand" && doc.transitions.front().from=="Stand");
        Throws([&]{doc.RenameState(1,"Stand");});
        int jump=doc.AddState({123,456});
        doc.RenameState(jump,"Jump");
        doc.states[jump].loop=false;
        int boolIndex=doc.AddParameter(true);
        doc.RenameParameter(boolIndex,"JumpPressed");
        doc.parameters[boolIndex].value=1;
        int transition=doc.AddTransition("*","Jump");
        doc.transitions[transition].duration=.25f;
        doc.transitions[transition].exitTime=.5f;
        doc.transitions[transition].conditions={{"JumpPressed","==",1}};
        Throws([&]{doc.AddTransition("Jump","Jump");});
        auto roundTrip=Document::Parse(doc.Serialize());
        roundTrip.Validate();
        CHECK(roundTrip.states[jump].position.x==123 && roundTrip.states[jump].position.y==456);
        CHECK(roundTrip.parameters[roundTrip.FindParameter("JumpPressed")].boolean);
        CHECK(roundTrip.transitions[transition].from=="*" && roundTrip.transitions[transition].duration==.25f);
        CHECK(roundTrip.transitions[transition].conditions.front().op=="==");
        CHECK(roundTrip.transitions[transition].exitTime==.5f);
        CHECK(roundTrip.states[1].clips[1].threshold==2);
        roundTrip.DeleteState(jump);
        CHECK(roundTrip.transitions.size()==1);
        roundTrip.DeleteParameter(roundTrip.FindParameter("JumpPressed"));
        roundTrip.DeleteState(0);
        CHECK(roundTrip.initial=="Move" && roundTrip.transitions.empty());
        Throws([&]{roundTrip.DeleteState(0);});
        auto invalid=doc;
        invalid.states[1].clips[1].threshold=0;
        Throws([&]{invalid.Serialize();});
        invalid=doc;
        invalid.states[0].clips[0].file="Assets/../Outside.fbx";
        Throws([&]{invalid.Serialize();});
        invalid=doc;
        invalid.transitions[0].to="Nonexistent";
        Throws([&]{invalid.Serialize();});
        // Newly created blend trees have a parameter and two editable children.
        Document fresh;
        fresh.AddState({0,0},true);
        fresh.Validate();
        CHECK(fresh.parameters.size()==1 && fresh.states.front().clips.size()==2);

        Document two;
        two.AddParameter(true);
        int tree=two.AddState({25,60},2);
        two.Validate();
        auto& state=two.states[tree];
        CHECK(state.blend && state.blend2D && state.clips.size()==5);
        CHECK(state.blendParameter!=state.blendParameterY);
        const auto yName=state.blendParameterY;
        CHECK(!two.parameters[two.FindParameter(yName)].boolean);
        two.RenameParameter(two.FindParameter(yName),"Forward");
        CHECK(state.blendParameterY=="Forward");
        Throws([&]{two.DeleteParameter(two.FindParameter("Forward"));});
        state.clips[2].file="Assets/Animations/Right.fbx";
        state.clips[2].index=2;
        auto saved2D=Document::Parse(two.Serialize());
        CHECK(saved2D.states[tree].blend2D && saved2D.states[tree].blendParameterY=="Forward");
        CHECK(saved2D.states[tree].clips[2].threshold==1 && saved2D.states[tree].clips[2].thresholdY==0);
        CHECK(saved2D.states[tree].clips[2].file=="Assets/Animations/Right.fbx");
        CHECK(saved2D.states[tree].clips[2].index==2);
        auto invalid2D=saved2D;
        invalid2D.states[tree].clips[2].threshold=0;
        Throws([&]{invalid2D.Serialize();});
        invalid2D=saved2D;
        invalid2D.states[tree].blendParameterY=invalid2D.states[tree].blendParameter;
        Throws([&]{invalid2D.Serialize();});
        fresh.SetBlendDimensions(0,2);
        fresh.Validate();
        CHECK(fresh.states[0].blend2D && fresh.states[0].clips.size()==3);

        // The same weight evaluator is used by the preview and runtime.
        std::vector<CrashOut::BlendPoint2D> points={{0,0},{1,0},{0,1},{-1,0},{0,-1}};
        auto exact=CrashOut::BlendWeights2D(points,0,1);
        CHECK(exact[2]==1 && exact[0]==0 && exact[1]==0);
        auto diagonal=CrashOut::BlendWeights2D(points,.5f,.5f);
        CHECK(std::abs(diagonal[0]-1./3)<1e-6 && std::abs(diagonal[1]-1./3)<1e-6 && std::abs(diagonal[2]-1./3)<1e-6);
        CHECK(diagonal[3]==0 && diagonal[4]==0);
        for(float x=-3;x<=3;x+=.25f) for(float y=-3;y<=3;y+=.25f)
        {
            auto w=CrashOut::BlendWeights2D(points,x,y);
            CHECK(std::abs(std::accumulate(w.begin(),w.end(),0.)-1.)<1e-8);
            CHECK(std::all_of(w.begin(),w.end(),[](double v){return v>=0 && v<=1;}));
        }
        auto line=CrashOut::BlendWeights2D({{0,0},{2,0}},.5f,0);
        CHECK(std::abs(line[0]-.75)<1e-8 && std::abs(line[1]-.25)<1e-8);
    }

    void TestPanel()
    {
        // Render a few real ImGui frames without a graphics device. This catches
        // invalid ImGui stack/flag combinations and exercises the document open.
        auto file=std::filesystem::temp_directory_path()/("CrashOutGraphEditorTest-"+
            std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".animgraph");
        struct Cleanup
        {
            std::filesystem::path path;
            ~Cleanup() {std::error_code ec;std::filesystem::remove(path,ec);}
        } cleanup{file};
        {
            std::ofstream out(file);out<<OldGraph;
        }
        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        auto& io=ImGui::GetIO();
        io.IniFilename=nullptr;
        io.DisplaySize={1280,800};
        io.DeltaTime=1.f/60;
        unsigned char* pixels=nullptr; int width=0,height=0;
        io.Fonts->GetTexDataAsRGBA32(&pixels,&width,&height);
        AnimationGraphPanel panel;
        panel.Open(file);
        auto frame=[&](bool enabled){
            ImGui::NewFrame();
            panel.Draw(enabled,[](const std::filesystem::path&){});
            ImGui::Render();
            CHECK(ImGui::GetDrawData()!=nullptr);
        };
        frame(true); frame(true); frame(false);
        panel.Open(file);
        frame(true);
        auto child=[](const char* suffix)->ImGuiWindow* {
            for(auto* w:ImGui::GetCurrentContext()->Windows)
                if(w->Active && std::strstr(w->Name,suffix)) return w;
            return nullptr;
        };
        auto* graph=child("GraphCanvasArea");
        auto* parameters=child("GraphParameters");
        auto* details=child("GraphDetails");
        CHECK(graph && parameters && details);
        CHECK(parameters->Pos.x<graph->Pos.x && graph->Pos.x<details->Pos.x);

        // Find the three actual node card rectangles from their draw-list
        // vertices. This uses real ImGui mouse input, not direct graph mutation.
        struct Rect {float left,top,right,bottom;};
        auto cards=[](){
            std::vector<Rect> result;
            auto* data=ImGui::GetDrawData();
            for(int k=0;k<data->CmdListsCount;++k)
            {
                auto* list=data->CmdLists[k];
                if(!list->_OwnerName || !std::strstr(list->_OwnerName,"GraphCanvasArea")) continue;
                const auto& vertices=list->VtxBuffer;
                const ImU32 rgb=ImGui::GetColorU32(ImGuiCol_TableHeaderBg)&0x00ffffff;
                for(int i=0;i<vertices.Size;)
                {
                    if((vertices[i].col&0x00ffffff)!=rgb) {++i;continue;}
                    Rect r{vertices[i].pos.x,vertices[i].pos.y,vertices[i].pos.x,vertices[i].pos.y};
                    while(i<vertices.Size && (vertices[i].col&0x00ffffff)==rgb)
                    {
                        const auto p=vertices[i++].pos;
                        r.left=(std::min)(r.left,p.x);r.right=(std::max)(r.right,p.x);
                        r.top=(std::min)(r.top,p.y);r.bottom=(std::max)(r.bottom,p.y);
                    }
                    if(r.right-r.left>30 && r.bottom-r.top>20) result.push_back(r);
                }
            }
            std::sort(result.begin(),result.end(),[](auto& a,auto& b){return a.left<b.left;});
            return result;
        };
        auto nodes=cards();
        CHECK(nodes.size()==3);
        // Drag Move away from its initial position, then draw Any State -> Idle.
        auto move=nodes[2];
        float x=(move.left+move.right)*.5f,y=(move.top+move.bottom)*.5f;
        auto mouse=[&](float mx,float my){
            io.AddMousePosEvent(mx,my);frame(true);
        };
        mouse(x,y);
        io.AddMouseButtonEvent(0,true);frame(true);
        mouse(x,y+65);
        io.AddMouseButtonEvent(0,false);frame(true);
        nodes=cards();
        CHECK(nodes.size()==3 && nodes[2].top>move.top+30);
        auto source=nodes[0], destination=nodes[1];
        mouse(source.right,(source.top+source.bottom)*.5f);
        io.AddMouseButtonEvent(0,true);frame(true);
        mouse((destination.left+destination.right)*.5f,(destination.top+destination.bottom)*.5f);
        io.AddMouseButtonEvent(0,false);frame(true);
        // Save through the actual panel shortcut.
        io.AddKeyEvent(ImGuiMod_Ctrl,true);
        io.AddKeyEvent(ImGuiKey_S,true);
        frame(true);
        io.AddKeyEvent(ImGuiKey_S,false);
        io.AddKeyEvent(ImGuiMod_Ctrl,false);
        frame(true);
        std::ifstream saved(file);
        auto parsed=Document::Parse(std::string((std::istreambuf_iterator<char>(saved)),{}));
        saved.close();
        CHECK(parsed.transitions.size()==2);
        CHECK(parsed.transitions.back().from=="*" && parsed.transitions.back().to=="Idle");
        CHECK(parsed.states[1].position.y>Document::Parse(OldGraph).states[1].position.y+30);
        // Narrow docks switch to a right-hand tabbed sidebar; the canvas
        // keeps using the live ImGui theme, including a theme change.
        ImGui::SetWindowSize("Animation Graph",ImVec2(650,610));
        ImGui::StyleColorsLight();
        frame(true);frame(true);
        graph=child("GraphCanvasArea");parameters=child("GraphParameters");
        CHECK(graph && parameters && parameters->Pos.x<graph->Pos.x);
        CHECK(child("GraphDetails")==nullptr);
        CHECK(cards().size()==3);
        // Open a real 2D tree and draw its preview and motion fields.
        Document twoD;
        twoD.AddState({260,30},2);
        {
            std::ofstream out(file,std::ios::trunc);out<<twoD.Serialize();
        }
        AnimationGraphPanel twoDPanel;
        twoDPanel.Open(file);
        ImGui::SetWindowSize("Animation Graph",ImVec2(1200,660));
        ImGui::StyleColorsDark();
        for(int i=0;i<3;++i)
        {
            ImGui::NewFrame();
            twoDPanel.Draw(true,[](const std::filesystem::path&){});
            ImGui::Render();
        }
        CHECK(child("GraphDetails")!=nullptr);
        ImGui::DestroyContext();
    }
}

int main()
{
    try
    {
        TestDocument();
        TestPanel();
        std::cout<<"Animation graph editor tests passed\n";
        return 0;
    }
    catch(const std::exception& e)
    {
        std::cerr<<e.what()<<'\n';
        return 1;
    }
}
