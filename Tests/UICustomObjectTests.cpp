#include "UI/UIObjectSystem.h"
#include "UI/UIObjectPreview.h"
#include "Scene/Scene.h"
#include "Resources/ResourceManager.h"
#include "Renderer/Renderer.h"
#include "TestSupport.h"
#include <iostream>

class CounterObject:public CrashOut::UIObject
{
public:
    int initial=0;
    inline static int starts=0,clicks=0,updates=0;
    void OnStart(CrashOut::UIElement& e,const CrashOut::UIObjectContext&)override
    {
        ++starts;
        count=initial;
        e.text=std::to_string(count);
        e.customHitTarget=true;
    }
    void OnClick(CrashOut::UIElement& e,const CrashOut::UIObjectContext&)override
    {
        ++clicks;
        e.text=std::to_string(++count);
        e.customDraw.push_back({});
    }
    void OnUpdate(CrashOut::UIElement&,const CrashOut::UIObjectContext&,float)override
    {
        ++updates;
    }
    void OnPreview(CrashOut::UIElement& e)override
    {
        CrashOut::UIDrawCommand label;
        label.type=CrashOut::UIDrawType::Text;
        label.text=std::to_string(initial);
        label.color=e.held?std::array<float,4>{.1f,0,0,1}:std::array<float,4>{1,1,1,1};
        e.customDraw.push_back(label);
        // Changes to preview instance/data must not reach the authored asset.
        ++initial;
        e.x=999;
        e.customProperties["Initial"]=99;
    }
private:
    int count=0;
};

class NoPreviewObject:public CrashOut::UIObject
{
public:
    inline static int constructed=0;
    NoPreviewObject(){++constructed;}
};

class BadPreviewObject:public CrashOut::UIObject
{
public:
    void OnPreview(CrashOut::UIElement&)override{throw std::runtime_error("Preview test error");}
};

int main()
{
    using namespace CrashOut;
    try
    {
        Scene scene("Custom UI");
        Registry& registry=scene.GetRegistry();
        Renderer renderer;ResourceManager resources(renderer);
        UIObjectRegistry types;
        types.Register<CounterObject>("Counter",{ExposeUI("Initial",&CounterObject::initial,3)});
        types.Register<UIObject>("Blank");
        CHECK(types.Find("Counter")&&types.Find("Counter")->fields.size()==1);
        CHECK(types.Find("Blank")&&types.Find("Blank")->fields.empty());
        types.Register<NoPreviewObject>("NoPreview");
        types.Register<BadPreviewObject>("BadPreview");
        CHECK(types.Find("Counter")->hasPreview&&!types.Find("Blank")->hasPreview);
        UIAsset authored;
        auto& e=authored.Add(UIElementType::Custom);
        e.customType="Counter";
        e.customProperties["Initial"]=7;
        const auto original=e;
        std::string error;
        auto normal=BuildUIObjectPreview(e,&types,UIButtonState::Normal,error);
        CHECK(normal&&error.empty()&&normal->customDraw.size()==1);
        CHECK(normal->customDraw[0].text=="7"&&!normal->held);
        CHECK(normal->x==original.x&&normal->width==original.width);
        auto pressed=BuildUIObjectPreview(e,&types,UIButtonState::Pressed,error);
        CHECK(pressed&&pressed->held&&pressed->hovered&&!pressed->clicked);
        CHECK(pressed->customDraw[0].text=="7"&&pressed->customDraw[0].color[0]==.1f);
        CHECK(e==original&&CounterObject::starts==0&&CounterObject::clicks==0&&CounterObject::updates==0);
        auto defaults=e;defaults.customProperties.clear();
        auto defaultPreview=BuildUIObjectPreview(defaults,&types,UIButtonState::Normal,error);
        CHECK(defaultPreview&&defaultPreview->customDraw[0].text=="3");
        defaults.customProperties["Initial"]=std::string("wrong type");
        defaultPreview=BuildUIObjectPreview(defaults,&types,UIButtonState::Normal,error);
        CHECK(defaultPreview&&defaultPreview->customDraw[0].text=="3");
        auto blankPreview=e;blankPreview.customType="NoPreview";
        CHECK(!BuildUIObjectPreview(blankPreview,&types,UIButtonState::Normal,error)&&error.empty());
        CHECK(NoPreviewObject::constructed==0);
        blankPreview.customType="BadPreview";
        CHECK(!BuildUIObjectPreview(blankPreview,&types,UIButtonState::Normal,error)&&error=="Preview test error");
        blankPreview.customType="Missing";
        CHECK(!BuildUIObjectPreview(blankPreview,&types,UIButtonState::Normal,error)&&error.empty());
        UIObjectSystem system;
        auto create=[&](){
            auto id=registry.CreateEntity();
            auto& canvas=registry.AddComponent<UICanvasComponent>(id);
            canvas.assetPath=canvas.loadedPath="Assets/Counter.ui";
            auto& e=canvas.layout.Add(UIElementType::Custom);
            e.customType="Counter";
            return id;
        };
        auto a=create(),b=create(),c=create();
        registry.GetComponent<UICanvasComponent>(a)->layout.elements[0].customProperties["Initial"]=5;
        registry.GetComponent<UICanvasComponent>(c)->layout.elements[0].customType="Blank";
        system.Update(scene,registry,resources,types,0);
        auto* left=registry.GetComponent<UICanvasComponent>(a);
        auto* right=registry.GetComponent<UICanvasComponent>(b);
        CHECK(left->layout.elements[0].text=="5"&&right->layout.elements[0].text=="3");
        const auto& blank=registry.GetComponent<UICanvasComponent>(c)->layout.elements[0];
        CHECK(blank.customDraw.empty()&&blank.customProperties.empty()&&!blank.customHitTarget);
        CHECK(left->layout.elements[0].customHitTarget);
        left->layout.elements[0].clicked=true;
        system.Update(scene,registry,resources,types,.016f);
        CHECK(left->layout.elements[0].text=="6"&&left->layout.elements[0].customDraw.size()==1);
        CHECK(right->layout.elements[0].text=="3");
        left->layout.elements[0].clicked=false;
        left->layout.elements[0].customType="Missing";
        system.Update(scene,registry,resources,types,.016f);
        CHECK(!left->layout.elements[0].customError.empty()&&left->layout.elements[0].customDraw.empty());
        system.Stop();
        std::cout<<"Custom UI preview, registration and instance lifecycle passed\n";
    }
    catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
