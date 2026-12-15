#include "UI/UIAsset.h"
#include "UI/UIEditorHistory.h"
#include <cmath>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

#define CHECK(condition) do { if(!(condition)) throw std::runtime_error("UI test failure: " #condition); } while(false)

int main()
{
    namespace fs=std::filesystem;
    using namespace CrashOut;
    const auto path=fs::temp_directory_path()/("CrashOutUI-"+std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count())+".ui");
    struct Cleanup
    {
        fs::path path;
        ~Cleanup(){std::error_code ec;fs::remove(path,ec);auto temp=path;temp+=L".tmp";fs::remove(temp,ec);}
    } cleanup{path};

    try
    {
        CHECK(IsUIAssetPath("Assets/Interface/HUD.ui"));
        CHECK(!IsUIAssetPath("Assets/../Outside.ui"));
        CHECK(!IsUIAssetPath("/Assets/HUD.ui"));
        CHECK(!IsUIAssetPath("Assets/HUD.json"));
        CHECK(IsUIImagePath("Assets/Textures/Icon.PNG"));
        UIAsset asset; asset.width=1920; asset.height=1080;
        for(int i=0;i<9;++i) asset.Add(static_cast<UIElementType>(i));
        CHECK(asset.elements.size()==9);
        asset.elements[0].name="StartGame";
        asset.elements[0].text="Play";
        asset.elements[0].clicked=true;
        asset.elements[0].fontPath="Assets/Fonts/Menu.otf";
        asset.elements[0].imagePath="Assets/Textures/Button.png";
        asset.elements[0].highlighted.transition=UIButtonTransition::Sprite;
        asset.elements[0].highlighted.spritePath="Assets/Textures/Hover.png";
        asset.elements[0].pressed.transition=UIButtonTransition::Animation;
        asset.elements[0].pressed.scale=.8f;
        asset.elements[0].pressed.duration=.2f;
        asset.elements[0].pressed.frames={"Assets/Textures/FrameA.png","Assets/Textures/FrameB.png"};
        asset.elements[0].pressed.framesPerSecond=5;
        asset.elements[2].fillTexturePath="Assets/Textures/Fill.png";
        asset.elements[2].handleTexturePath="Assets/Textures/Handle.png";
        asset.elements[1].imagePath="Assets/Textures/Icon.PNG";
        asset.elements[2].minimum=10; asset.elements[2].maximum=100; asset.elements[2].value=55;
        asset.elements[3].options={"Low","Medium","High"}; asset.elements[3].selected=2;
        asset.elements[4].text="Player";
        asset.elements[7].checked=true;
        asset.elements[8].visible=false;
        asset.elements[8].x=-20.25f;
        auto& custom=asset.Add(UIElementType::Custom);
        custom.customType="Click Counter";
        CHECK(custom.customProperties.empty()&&custom.text.empty()&&!custom.customHitTarget);
        custom.customProperties={{"Enabled",true},{"Count",12},{"Speed",.5f},{"Label",std::string("Hello")}};
        custom.customData="42";custom.customDraw.push_back({});custom.customHitTarget=true;
        asset.Save(path);
        auto loaded=UIAsset::Load(path);
        CHECK(loaded.width==1920 && loaded.height==1080 && loaded.elements.size()==10);
        CHECK(loaded.Find("StartGame")->text=="Play");
        CHECK(!loaded.Find("StartGame")->clicked);
        CHECK(loaded.elements[0].fontPath=="Assets/Fonts/Menu.otf");
        CHECK(loaded.elements[0].highlighted.spritePath=="Assets/Textures/Hover.png");
        CHECK(loaded.elements[2].fillTexturePath=="Assets/Textures/Fill.png");
        CHECK(loaded.elements.back().customType=="Click Counter"&&loaded.elements.back().customData=="42");
        CHECK(loaded.elements.back().WidgetType()==UIElementType::Custom&&loaded.elements.back().customDraw.empty());
        CHECK(!loaded.elements.back().customHitTarget&&loaded.elements.back().text.empty());
        CHECK(loaded.elements.back().customProperties==custom.customProperties);
        {
            std::ifstream saved(path);std::string json((std::istreambuf_iterator<char>(saved)),{});
            CHECK(json.find("custom_base")==std::string::npos);
            CHECK(json.find("custom_hit_target")==std::string::npos);
        }
        auto button=loaded.elements[0];
        CHECK(ButtonVisual(button,UIButtonState::Highlighted).spritePath=="Assets/Textures/Hover.png");
        CHECK(ButtonVisual(button,UIButtonState::Normal).spritePath=="Assets/Textures/Button.png");
        auto visual=UpdateButtonVisual(button,UIButtonState::Pressed,.1f);
        CHECK(std::abs(visual.scale-.9f)<.001f&&visual.spritePath=="Assets/Textures/FrameA.png");
        auto end=UpdateButtonVisual(button,UIButtonState::Pressed,.1f);
        CHECK(std::abs(end.scale-.8f)<.001f&&end.spritePath=="Assets/Textures/FrameB.png");
        CHECK(std::abs(UpdateButtonVisual(button,UIButtonState::Normal,.12f).scale-1.f)<.001f);
        button.highlighted.transition=UIButtonTransition::TextColor;
        button.highlighted.textColor={.2f,.3f,.4f,1};
        CHECK(ButtonVisual(button,UIButtonState::Highlighted).textColor==button.highlighted.textColor);

        UIAsset rects;
        auto& fixed=rects.Add(UIElementType::Panel);fixed.x=100;fixed.y=100;fixed.width=100;fixed.height=100;
        auto& moving=rects.Add(UIElementType::Button);const auto id=moving.id;
        auto snap=SnapUIRect(rects,id,102,97,30,30,5);
        CHECK(snap.snappedX&&snap.snappedY&&snap.x==100&&snap.y==100);
        auto resize=SnapUIRect(rects,id,20,20,77,82,5,true);
        CHECK(resize.width==80&&resize.height==80);
        UIEditorHistory history;uint32_t selection=id;
        history.Reset(rects,selection);
        const auto initial=rects;
        rects.elements[1].x=110;history.Observe(rects,selection,true);
        rects.elements[1].x=120;history.Observe(rects,selection,true);
        history.Observe(rects,selection,false);
        CHECK(history.Dirty(rects)&&history.Undo(rects,selection)&&rects==initial&&!history.Dirty(rects));
        CHECK(history.Redo(rects,selection)&&rects.elements[1].x==120);
        history.MarkSaved(rects);CHECK(!history.Dirty(rects));
        CHECK(history.Undo(rects,selection)&&history.Dirty(rects));
        CHECK(loaded.elements[1].imagePath=="Assets/Textures/Icon.PNG");
        CHECK(loaded.elements[2].value==55);
        CHECK(loaded.elements[3].selected==2 && loaded.elements[3].options[2]=="High");
        CHECK(loaded.elements[4].text=="Player" && loaded.elements[7].checked);
        CHECK(!loaded.elements[8].visible && loaded.elements[8].x==-20.25f);
        UICanvasComponent a,b;
        a.layout=loaded;b.layout=loaded;
        a.FindElement("StartGame")->text="Changed";
        CHECK(b.FindElement("StartGame")->text=="Play");
        loaded.elements[1].id=loaded.elements[0].id;
        bool rejected=false;
        try {loaded.Save(path);} catch(const std::exception&) {rejected=true;}
        CHECK(rejected && UIAsset::Load(path).elements.size()==10);
        std::ofstream(path)<<"{\"version\":99,\"width\":1280,\"height\":720,\"elements\":[]}";
        rejected=false;
        try {UIAsset::Load(path);} catch(const std::exception&) {rejected=true;}
        CHECK(rejected);
        std::ofstream(path)<<R"JSON({"version":1,"width":1280,"height":720,"elements":[
            {"id":1,"type":"Button","name":"Legacy","x":10,"y":20,"width":100,"height":40}]})JSON";
        auto legacy=UIAsset::Load(path);
        CHECK(legacy.elements.size()==1&&legacy.elements[0].fontPath.empty());
        CHECK(legacy.elements[0].highlighted.transition==UIButtonTransition::Color);
        std::ofstream(path)<<R"JSON({"version":2,"width":1280,"height":720,"elements":[
            {"id":1,"type":"Custom","name":"Legacy custom","x":10,"y":20,"width":100,"height":40,"custom_type":"Counter","custom_base":"Button","custom_hit_target":true,"text":"Old base","custom_data":"7"}]})JSON";
        legacy=UIAsset::Load(path);
        CHECK(legacy.elements[0].WidgetType()==UIElementType::Custom);
        CHECK(legacy.elements[0].text.empty()&&!legacy.elements[0].customHitTarget);
        CHECK(legacy.elements[0].customData=="7"&&legacy.elements[0].customProperties.empty());
        CHECK(IsUIFontPath("Assets/Fonts/Custom.TTF")&&!IsUIFontPath("Assets/../Custom.ttf"));
        std::cout<<"UI asset round-trip, validation and independent canvas state passed\n";
    }
    catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
}
