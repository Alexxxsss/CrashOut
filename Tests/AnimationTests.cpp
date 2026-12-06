#include "TestSupport.h"
#include "Animation/Animation.h"
#include "Scene/SceneSerializer.h"
#include "Scene/SceneRuntime.h"
#include "Resources/ResourceManager.h"
#include "Renderer/Renderer.h"
#include <cmath>
#include <iostream>
#include <fstream>

using namespace CrashOut;
using namespace DirectX;
namespace
{
    bool Near(float a,float b) { return std::abs(a-b)<0.001f; }
    AnimationClip MakeClip(float x,double duration=1.0)
    {
        AnimationClip c; c.name="Test"; c.duration=duration;
        c.tracks["Hips"].translations={{0,{x,0,0}},{duration,{x+2,0,0}}};
        return c;
    }
}
int main()
{
    try
    {
        Skeleton skeleton;
        skeleton.nodes={{"Root",-1,{{0,4,0},{0,0,0,1},{1,1,1}}},
            {"mixamorig:Hips",0,{}},{"Knee",1,{{0,-1,0},{0,0,0,1},{1,1,1}}}};
        std::vector<AnimationClip> clips={MakeClip(0),MakeClip(10),MakeClip(20)};
        auto sampled=clips[0].Sample(skeleton,.5);
        CHECK(Near(sampled[1].translation.x,1));
        auto globals=skeleton.GlobalMatrices(sampled);
        CHECK(Near(globals[2]._41,1) && Near(globals[2]._42,3));
        auto mid=BlendPoses(sampled,clips[1].Sample(skeleton,.5),.5f);
        CHECK(Near(mid[1].translation.x,6));
        CHECK(Near(mid[2].translation.y,-1));
        // 1D blend, parameter defaults, synchronized phase, independent instances.
        AnimationGraph g;
        g.initialState="Move"; g.parameters={{"Speed",0},{"Jump",0}};
        g.states={{"Move","Speed",{{0,0,{}},{2,1,{}}},true,1},
            {"Jump","",{{0,2,{}}},false,1}};
        g.transitions={{"Move","Jump",.2f,-1,{{"Jump",AnimationComparison::Greater,0}}},
            {"Jump","Move",0,1,{}}};
        g.Validate();
        g.ValidateForModel(skeleton,clips);
        AnimationPlayer a,b;
        a.SetFloat("Speed",1);
        a.Update(skeleton,clips,&g,.5f);
        b.Update(skeleton,clips,&g,.5f);
        CHECK(Near(a.GetPose()[1].translation.x,6));
        CHECK(Near(b.GetPose()[1].translation.x,1));
        a.SetBool("Jump",true);
        a.Update(skeleton,clips,&g,.1f);
        CHECK(a.CurrentState()=="Jump");
        CHECK(Near(a.GetPose()[1].translation.x,13.2f)); // source 6.2, target 20.2, fade 50%
        a.SetBool("Jump",false);
        a.Update(skeleton,clips,&g,.1f);
        CHECK(Near(a.GetPose()[1].translation.x,20.4f));
        a.Update(skeleton,clips,&g,1.f);
        CHECK(Near(a.GetPose()[1].translation.x,22));
        a.Update(skeleton,clips,&g,0.f);
        CHECK(a.CurrentState()=="Move");
        AnimationPlayer embedded; embedded.Update(skeleton,clips,nullptr,1.25f);
        CHECK(Near(embedded.GetPose()[1].translation.x,.5f));
        auto bad=g; bad.states.front().children[1].threshold=0;
        bool rejected=false;
        try { bad.Validate(); } catch(const std::exception&) { rejected=true; }
        CHECK(rejected);
        bad=g; bad.states.front().children[1].clipIndex=100;
        rejected=false;
        try { bad.ValidateForModel(skeleton,clips); } catch(const std::exception&) { rejected=true; }
        CHECK(rejected);
        // Freeform 2D blend: three contributing clips with phase synchronization.
        AnimationGraph two;
        two.initialState="Locomotion";
        two.parameters={{"X",0},{"Y",0}};
        AnimationState twoState;
        twoState.name="Locomotion";twoState.blendParameter="X";twoState.blendParameterY="Y";
        twoState.children={{0,0,{},0},{1,1,{},0},{0,2,{},1}};
        two.states.push_back(twoState);
        two.Validate();two.ValidateForModel(skeleton,clips);
        AnimationPlayer p2;
        p2.SetFloat("X",.5f);p2.SetFloat("Y",.5f);
        p2.Update(skeleton,clips,&two,.5f);
        CHECK(Near(p2.GetPose()[1].translation.x,11));
        p2.SetFloat("X",0);p2.SetFloat("Y",1);
        p2.Update(skeleton,clips,&two,0);
        CHECK(Near(p2.GetPose()[1].translation.x,21));
        auto variableDuration=clips;
        variableDuration[2]=MakeClip(20,3);
        AnimationPlayer synced; synced.SetFloat("X",.5f); synced.SetFloat("Y",.5f);
        synced.Update(skeleton,variableDuration,&two,0.5f);
        CHECK(Near(float(synced.NormalizedTime()),.3f)); // avg duration 5/3 s
        CHECK(Near(synced.GetPose()[1].translation.x,10.6f));
        auto badTwo=two;badTwo.states[0].children[1].threshold=0;
        rejected=false;try {badTwo.Validate();} catch(const std::exception&) {rejected=true;}
        CHECK(rejected);
        // Graph JSON is loadable without renderer/GPU when clips are embedded.
        auto path=std::filesystem::current_path()/"CrashOutAnimationTest.animgraph";
        {
            std::ofstream out(path);
            out<<R"({"version":1,"initial":"A","parameters":{"Speed":0},"states":[{"name":"A","blend":{"parameter":"Speed","children":[{"threshold":0,"clip":0},{"threshold":1,"clip":1}]}}],"transitions":[]})";
        }
        auto loaded=AnimationGraph::Load(path,[](const std::string& p){return std::filesystem::u8path(p);});
        std::filesystem::remove(path);
        CHECK(loaded->states.front().children.size()==2);
        {
            std::ofstream out(path);
            out<<R"({"version":1,"initial":"A","parameters":{"X":0,"Y":0},"states":[{"name":"A","blend2d":{"parameter_x":"X","parameter_y":"Y","children":[{"x":0,"y":0,"clip":0},{"x":1,"y":0,"clip":1},{"x":0,"y":1,"clip":2}]}}],"transitions":[]})";
        }
        auto loaded2D=AnimationGraph::Load(path,[](const std::string& p){return std::filesystem::u8path(p);});
        std::filesystem::remove(path);
        CHECK(loaded2D->states.front().blendParameterY=="Y");
        CHECK(loaded2D->states.front().children[2].thresholdY==1);
        // Scene cloning copies settings but not live animation parameters or clock.
        Renderer renderer;
        ResourceManager resources(renderer);
        Scene edit;
        auto entity=edit.CreateEntity("Animator");
        auto& animator=edit.GetRegistry().AddComponent<AnimatorComponent>(entity);
        animator.speed=.5f; animator.enabled=false; animator.SetFloat("Speed",9);
        auto clone=SceneSerializer::Clone(edit,resources);
        auto* restored=clone->GetRegistry().GetComponent<AnimatorComponent>(entity);
        CHECK(restored && !restored->enabled && Near(restored->speed,.5f));
        CHECK(restored->player.GetFloat("Speed")==0);

        // Play clones the scene by serializing it; graph path and playback
        // settings must survive that clone, undo snapshots and prefab paste.
        const auto root=std::filesystem::current_path()/"CrashOutAnimatorSceneTest";
        const std::string graphPath="Assets/Test.animgraph";
        std::filesystem::create_directories(root/"Assets");
        {
            std::ofstream out(root/graphPath);
            out<<R"({"version":1,"initial":"Idle","parameters":{},"states":[{"name":"Idle","clip":0,"loop":true}],"transitions":[]})";
        }
        resources.SetAssetRoot(root);
        animator.graphPath=graphPath;
        animator.graph=resources.LoadAnimationGraph(graphPath);
        animator.enabled=true;
        auto snapshot=SceneSerializer::Snapshot(edit);
        CHECK(snapshot.find(graphPath)!=std::string::npos);
        auto pasted=SceneSerializer::PasteSubtree(edit,SceneSerializer::CopySubtree(edit,entity),resources);
        auto* pastedAnimator=edit.GetRegistry().GetComponent<AnimatorComponent>(pasted);
        CHECK(pastedAnimator && pastedAnimator->graphPath==graphPath && pastedAnimator->graph);
        CHECK(pastedAnimator->player.GetFloat("Speed")==0);

        SceneRuntime runtime;
        ScriptRegistry scripts;
        runtime.Start(edit,resources,scripts,nullptr);
        auto* playing=runtime.GetScene().GetRegistry().GetComponent<AnimatorComponent>(entity);
        CHECK(playing && playing->enabled && Near(playing->speed,.5f));
        CHECK(playing->graphPath==graphPath && playing->graph);
        CHECK(playing->graph->initialState=="Idle");
        CHECK(playing->player.GetFloat("Speed")==0);
        runtime.Tick(1.f/60.f);
        runtime.Stop();
        std::filesystem::remove(root/graphPath);
        std::filesystem::remove(root/"Assets");
        std::filesystem::remove(root);
        std::cout<<"Animation tests passed\n";
        return 0;
    }
    catch(const std::exception& e)
    {
        std::cerr<<e.what()<<'\n'; return 1;
    }
}
