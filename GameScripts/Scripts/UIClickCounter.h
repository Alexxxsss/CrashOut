#pragma once
#include "Scripting/ScriptRegistry.h"
#include <utility>

// A script-only object: it implements its drawing and interaction itself.
class UIClickCounter : public CrashOut::UIObject
{
public:
    void OnStart(CrashOut::UIElement& e,const CrashOut::UIObjectContext&) override
    {
        //count=0;
        e.customHitTarget=true;
        Draw(e);
    }
    void OnClick(CrashOut::UIElement& e,const CrashOut::UIObjectContext&) override
    {
        ++count;
        Draw(e);
    }
    void OnUpdate(CrashOut::UIElement& e,const CrashOut::UIObjectContext&,float) override
    {
        Draw(e);
    }
    // Draw the same appearance on a temporary editor-only instance.
    void OnPreview(CrashOut::UIElement& e) override
    {
        Draw(e);
    }

    
    int count=0;


private:
    void Draw(CrashOut::UIElement& e)
    {
        using namespace CrashOut;
        e.customDraw.clear();
        UIDrawCommand background;
        background.width=e.width;background.height=e.height;
        background.color=e.held?std::array<float,4>{.08f,.23f,.40f,1}
            :e.hovered?std::array<float,4>{.18f,.54f,.80f,1}
            :std::array<float,4>{.12f,.38f,.62f,1};
        e.customDraw.push_back(background);
        UIDrawCommand label;
        label.type=UIDrawType::Text;label.width=e.width;label.height=e.height;
        label.fontSize=24;label.text="Clicks: "+std::to_string(count);
        e.customDraw.push_back(std::move(label));
    }
};

inline void Register_UIClickCounter(CrashOut::ScriptRegistry& registry)
{
    registry.RegisterUIObject<UIClickCounter>("Click Counter", {
        CrashOut::ExposeUI("Start count", &UIClickCounter::count, 0)
    });
}
