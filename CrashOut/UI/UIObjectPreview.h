#pragma once
#include "UIObject.h"
#include <optional>

namespace CrashOut
{
    // Build a disposable visual preview without invoking gameplay lifecycle
    // methods or keeping an instance alive across GameScripts DLL reloads.
    // The returned copy is never written to the UI asset or undo history.
    inline std::optional<UIElement> BuildUIObjectPreview(const UIElement& source,
        const UIObjectRegistry* registry,UIButtonState state,std::string& error)
    {
        error.clear();
        if(source.type!=UIElementType::Custom||!source.visible||!registry)return std::nullopt;
        const auto* type=registry->Find(source.customType);
        if(!type||!type->hasPreview)return std::nullopt;
        try
        {
            auto object=type->create();
            if(!object)throw std::runtime_error("Custom UI preview has no instance");
            ApplyUIObjectFields(*object,*type,source);

            auto preview=source;
            preview.customDraw.clear();
            preview.customError.clear();
            preview.customHitTarget=false;
            preview.clicked=preview.pointerPressed=preview.pointerReleased=false;
            preview.hovered=state!=UIButtonState::Normal;
            preview.held=state==UIButtonState::Pressed;
            preview.pointerX=preview.width*.5f;
            preview.pointerY=preview.height*.5f;
            preview.buttonRuntime={};
            object->OnPreview(preview);

            // The editor always lays out and selects objects using the authored
            // rectangle, not tentative geometry changes made by a preview hook.
            preview.type=UIElementType::Custom;
            preview.x=source.x;preview.y=source.y;
            preview.width=source.width;preview.height=source.height;
            return preview;
        }
        catch(const std::exception& e){error=e.what();}
        catch(...){error="Unknown custom UI preview error";}
        return std::nullopt;
    }
}
