#pragma once
// Shared screen-space presentation used by the editor and the standalone player.
#include "UICanvas.h"
#include "UIObjectPreview.h"
#include "Ecs/Components.h"
#include "Ecs/Registry.h"
#include "Resources/ResourceManager.h"
#include "Renderer/Texture.h"
#include "imgui.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <exception>
#include <map>

namespace CrashOut::UI
{
    struct View
    {
        ImVec2 origin;
        float scale;
        ImVec2 Point(float x,float y) const { return {origin.x+x*scale,origin.y+y*scale}; }
    };
    inline View Fit(const UIAsset& asset, ImVec2 min, ImVec2 max)
    {
        const float scale=(std::min)((max.x-min.x)/asset.width,(max.y-min.y)/asset.height);
        return {{min.x+(max.x-min.x-asset.width*scale)*.5f,
                 min.y+(max.y-min.y-asset.height*scale)*.5f},scale};
    }
    inline ImU32 Color(const std::array<float,4>& c)
    { return ImGui::ColorConvertFloat4ToU32({c[0],c[1],c[2],c[3]}); }

    // ImGui 1.93's DX11 backend supports adding fonts and rasterizing glyphs
    // mid-frame. Failed loads use the current default font without crashing.
    inline auto& FontCache()
    {
        static std::map<ImFontAtlas*,std::map<std::string,ImFont*>> cache;
        return cache;
    }
    inline void ClearFontCache()
    {
        if(ImGui::GetCurrentContext()) FontCache().erase(ImGui::GetIO().Fonts);
    }
    inline ImFont* Font(const std::string& path,ResourceManager& resources)
    {
        if(path.empty())return nullptr;
        try
        {
            if(!IsUIFontPath(path))return nullptr;
            auto* atlas=ImGui::GetIO().Fonts;
            auto full=resources.ResolveAssetPath(std::filesystem::u8path(path));
            auto u8=full.generic_u8string();
            std::string key(u8.begin(),u8.end());
            auto& cache=FontCache()[atlas];
            if(auto it=cache.find(key);it!=cache.end())return it->second;
            if(atlas->Locked)return nullptr;
            ImFont* result=nullptr;
            std::error_code ec;
            const auto bytes=std::filesystem::file_size(full,ec);
            if(!ec&&bytes>100&&bytes<=64*1024*1024)
            {
                ImFontConfig cfg;
                cfg.Flags|=ImFontFlags_NoLoadError;
                result=atlas->AddFontFromFileTTF(key.c_str(),0.f,&cfg);
            }
            cache.emplace(key,result);
            return result;
        }
        catch(const std::exception&){return nullptr;}
    }
    inline bool Sprite(ImDrawList* draw,const std::string& path,ResourceManager& resources,
        ImVec2 a,ImVec2 b,ImU32 tint)
    {
        if(path.empty()||b.x<=a.x||b.y<=a.y)return false;
        try
        {
            if(!IsUIImagePath(path))return false;
            auto texture=resources.LoadTexture(resources.ResolveAssetPath(std::filesystem::u8path(path)).wstring());
            if(texture&&texture->GetShaderResourceView())
            {
                draw->AddImage((ImTextureID)(intptr_t)texture->GetShaderResourceView(),a,b,{0,0},{1,1},tint);
                return true;
            }
        }
        catch(const std::exception&){}
        return false;
    }
    inline void DrawText(ImDrawList* draw,ResourceManager& resources,const std::string& fontPath,
        const std::string& value,float font,ImVec2 a,ImVec2 b,ImU32 color,bool center,float padding=0)
    {
        if(value.empty())return;
        ImGui::PushFont(Font(fontPath,resources),(std::max)(1.f,font));
        const auto bounds=ImGui::CalcTextSize(value.c_str());
        draw->AddText(ImGui::GetFont(),ImGui::GetFontSize(),
            {center?a.x+(b.x-a.x-bounds.x)*.5f:a.x+padding,
             a.y+(b.y-a.y-bounds.y)*.5f},color,value.c_str());
        ImGui::PopFont();
    }

    inline void PaintCustom(const UIElement& e,View view,ResourceManager& resources)
    {
        if(e.type!=UIElementType::Custom)return;
        auto* draw=ImGui::GetWindowDrawList();
        const auto min=view.Point(e.x,e.y),max=view.Point(e.x+e.width,e.y+e.height);
        draw->PushClipRect(min,max,true);
        for(const auto& cmd:e.customDraw)
        {
            if(!std::isfinite(cmd.x)||!std::isfinite(cmd.y)||!std::isfinite(cmd.width)||!std::isfinite(cmd.height)
                ||cmd.width<=0||cmd.height<=0)continue;
            const auto a=view.Point(e.x+cmd.x,e.y+cmd.y), b=view.Point(e.x+cmd.x+cmd.width,e.y+cmd.y+cmd.height);
            const auto tint=Color(cmd.color);
            if(cmd.type==UIDrawType::Rectangle)draw->AddRectFilled(a,b,tint);
            if(cmd.type==UIDrawType::Image)Sprite(draw,cmd.imagePath,resources,a,b,tint);
            if(cmd.type==UIDrawType::Text&&std::isfinite(cmd.fontSize))
                DrawText(draw,resources,e.fontPath,cmd.text,std::clamp(cmd.fontSize,1.f,512.f)*view.scale,a,b,tint,true);
        }
        draw->PopClipRect();
    }

    inline void PaintElement(const UIElement& e, View view, ResourceManager& resources,
        UIButtonState state=UIButtonState::Normal, const UIVisual* current=nullptr)
    {
        if(!e.visible || view.scale<=0) return;
        // A custom type never paints any built-in widget, even if an old
        // asset used a base widget before the script-only migration.
        if(e.type==UIElementType::Custom)
        {
            PaintCustom(e,view,resources);
            return;
        }
        auto* draw=ImGui::GetWindowDrawList();
        const auto type=e.WidgetType();
        auto visual=type==UIElementType::Button?(current?*current:ButtonVisual(e,state)):
            UIVisual{e.color,e.textColor,e.imagePath,1};
        const float visualScale=std::clamp(visual.scale,.1f,3.f);
        const float scaledWidth=e.width*visualScale,scaledHeight=e.height*visualScale;
        const float x=e.x+(e.width-scaledWidth)*.5f,y=e.y+(e.height-scaledHeight)*.5f;
        const auto a=view.Point(x,y), b=view.Point(x+scaledWidth,y+scaledHeight);
        const float s=view.scale*visualScale, round=4*s;
        auto fg=Color(visual.textColor), bg=Color(visual.color);
        if(type!=UIElementType::Button&&state!=UIButtonState::Normal)
            bg=Color({(std::min)(1.f,e.color[0]+.12f),(std::min)(1.f,e.color[1]+.12f),
                (std::min)(1.f,e.color[2]+.12f),e.color[3]});
        draw->PushClipRect(a,b,true);
        auto text=[&](const std::string& value,bool center=true)
        {
            DrawText(draw,resources,e.fontPath,value,(std::min)(e.fontSize*s,(b.y-a.y)*.9f),a,b,fg,center,7*s);
        };
        auto background=[&]()
        {
            if(!Sprite(draw,visual.spritePath,resources,a,b,bg))draw->AddRectFilled(a,b,bg,round);
        };
        switch(type)
        {
        case UIElementType::Image:
        {
            if(!Sprite(draw,visual.spritePath,resources,a,b,bg))
            {
                draw->AddRectFilled(a,b,IM_COL32(57,65,78,255));
                draw->AddLine(a,b,IM_COL32(105,119,135,255));
                draw->AddLine({a.x,b.y},{b.x,a.y},IM_COL32(105,119,135,255));
                text("Image");
            }
            break;
        }
        case UIElementType::Panel:
        {
            background();
            break;
        }
        case UIElementType::Text:
        {
            if(!visual.spritePath.empty())
            {
                background();
            }
            text(e.text);
            break;
        }
        case UIElementType::Slider:
        case UIElementType::ProgressBar:
        {
            background();
            const float range=e.maximum-e.minimum;
            const float fraction=range>0?std::clamp((e.value-e.minimum)/range,0.f,1.f):0.f;
            const float cx=a.x+(b.x-a.x)*fraction;
            if(type==UIElementType::ProgressBar)
            {
                ImVec2 fillMax{cx,b.y};
                if(!Sprite(draw,e.fillTexturePath,resources,a,fillMax,fg))
                {
                    draw->AddRectFilled(a,fillMax,fg,round);
                }
            }
            else
            {
                const float cy=(a.y+b.y)*.5f;
                const float r=(std::min)(10*s,(b.y-a.y)*.45f);
                const ImVec2 left{a.x,cy-3*s},right{b.x,cy+3*s},fillMax{cx,cy+3*s};
                draw->AddRectFilled(left,right,IM_COL32(22,25,32,220),3*s);
                if(!Sprite(draw,e.fillTexturePath,resources,left,fillMax,fg))
                {
                    draw->AddRectFilled(left,fillMax,fg,3*s);
                }
                if(!Sprite(draw,e.handleTexturePath,resources,{cx-r,cy-r},{cx+r,cy+r},fg))
                {
                    draw->AddCircleFilled({cx,cy},r,fg);
                }
            }
            break;
        }
        case UIElementType::Toggle:
        {
            background();
            const ImVec2 ca{a.x+8*s,a.y+8*s},cb{a.x+32*s,a.y+32*s};
            if(!Sprite(draw,e.handleTexturePath,resources,ca,cb,fg))
            {
                draw->AddRect(ca,cb,fg,3*s);
            }
            if(e.checked&&!Sprite(draw,e.fillTexturePath,resources,ca,cb,fg))
            {
                draw->AddRectFilled({a.x+12*s,a.y+12*s},{a.x+28*s,a.y+28*s},fg,2*s);
            }
            text(e.text);
            break;
        }
        case UIElementType::Dropdown:
        {
            background();
            if(e.selected>=0 && static_cast<size_t>(e.selected)<e.options.size())
            {
                text(e.options[e.selected],false);
            }
            if(!Sprite(draw,e.handleTexturePath,resources,{b.x-24*s,(a.y+b.y)*.5f-9*s},
                {b.x-6*s,(a.y+b.y)*.5f+9*s},fg))
            {
                draw->AddTriangleFilled({b.x-20*s,(a.y+b.y)*.5f-3*s},{b.x-8*s,(a.y+b.y)*.5f-3*s},
                    {b.x-14*s,(a.y+b.y)*.5f+4*s},fg);
            }
            break;
        }
        case UIElementType::InputField:
        {
            background();
            text(e.text.empty()?"Enter text...":e.text,false);
            break;
        }
        case UIElementType::Button:
        {
            background();
            text(e.text);
            break;
        }
        default:
        {
            break;
        }
        }
        draw->PopClipRect();
        PaintCustom(e,view,resources);
    }

    inline void DrawElement(UIElement& e,View view,ResourceManager& resources,bool interactive)
    {
        const bool previouslyHeld=e.held;
        e.clicked=e.hovered=e.held=e.pointerPressed=e.pointerReleased=false;
        if(!e.visible||view.scale<=0)return;
        const auto type=e.WidgetType();
        const auto a=view.Point(e.x,e.y),b=view.Point(e.x+e.width,e.y+e.height);
        const ImVec2 size{b.x-a.x,b.y-a.y};
        if(type==UIElementType::Custom)
        {
            if(interactive&&e.customHitTarget&&size.x>0&&size.y>0)
            {
                ImGui::PushID(static_cast<int>(e.id));
                ImGui::SetCursorScreenPos(a);
                const auto mouse=ImGui::GetMousePos();
                if(ImGui::IsMousePosValid(&mouse))
                {
                    e.pointerX=(mouse.x-a.x)/view.scale;
                    e.pointerY=(mouse.y-a.y)/view.scale;
                }
                e.clicked=ImGui::InvisibleButton("##CustomHitTarget",size);
                e.hovered=ImGui::IsItemHovered();
                e.held=ImGui::IsItemActive();
                e.pointerPressed=ImGui::IsItemActivated();
                e.pointerReleased=previouslyHeld&&ImGui::IsMouseReleased(ImGuiMouseButton_Left);
                ImGui::PopID();
            }
            PaintCustom(e,view,resources);
            return;
        }
        const bool passive=type==UIElementType::Panel||type==UIElementType::Text||
            type==UIElementType::Image||type==UIElementType::ProgressBar;
        if(!interactive||passive)
        {
            PaintElement(e,view,resources);return;
        }
        ImGui::PushID(static_cast<int>(e.id));
        ImGui::SetCursorScreenPos(a);
        if(type==UIElementType::InputField)
        {
            char buffer[4096]{};
            std::memcpy(buffer,e.text.data(),(std::min)(e.text.size(),sizeof(buffer)-1));
            const float font=(std::max)(1.f,(std::min)(e.fontSize*view.scale,size.y*.85f));
            ImGui::PushFont(Font(e.fontPath,resources),font);
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,{7*view.scale,(std::max)(0.f,(size.y-ImGui::GetFontSize())*.5f)});
            ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding,4*view.scale);
            const bool textured=Sprite(ImGui::GetWindowDrawList(),e.imagePath,resources,a,b,Color(e.color));
            ImGui::PushStyleColor(ImGuiCol_FrameBg,textured?IM_COL32(0,0,0,0):Color(e.color));
            ImGui::PushStyleColor(ImGuiCol_FrameBgHovered,textured?IM_COL32(255,255,255,24):Color(e.color));
            ImGui::PushStyleColor(ImGuiCol_FrameBgActive,textured?IM_COL32(255,255,255,32):Color(e.color));
            ImGui::PushStyleColor(ImGuiCol_Text,Color(e.textColor));
            ImGui::SetNextItemWidth(size.x);
            if(ImGui::InputTextWithHint("##Input","Enter text...",buffer,sizeof(buffer)))e.text=buffer;
            e.clicked=ImGui::IsItemClicked();e.hovered=ImGui::IsItemHovered();e.held=ImGui::IsItemActive();
            ImGui::PopStyleColor(4);ImGui::PopStyleVar(2);ImGui::PopFont();
            PaintCustom(e,view,resources);
        }
        else
        {
            const bool pressed=ImGui::InvisibleButton("##Widget",size);
            e.hovered=ImGui::IsItemHovered();e.held=ImGui::IsItemActive();e.clicked=pressed;
            if(type==UIElementType::Toggle&&pressed)e.checked=!e.checked;
            if(type==UIElementType::Slider&&e.held)
            {
                const float f=std::clamp((ImGui::GetMousePos().x-a.x)/size.x,0.f,1.f);
                e.value=e.minimum+(e.maximum-e.minimum)*f;
            }
            if(type==UIElementType::Dropdown&&pressed)ImGui::OpenPopup("Options");
            const auto state=e.held?UIButtonState::Pressed:e.hovered?UIButtonState::Highlighted:UIButtonState::Normal;
            if(type==UIElementType::Button)
            {
                auto visual=UpdateButtonVisual(e,state,ImGui::GetIO().DeltaTime);
                PaintElement(e,view,resources,state,&visual);
            }
            else PaintElement(e,view,resources,state);
            if(type==UIElementType::Dropdown)
            {
                ImGui::SetNextWindowPos({a.x,b.y},ImGuiCond_Appearing);
                ImGui::SetNextWindowSizeConstraints({size.x,0},{(std::max)(size.x,500.f),400});
                if(ImGui::BeginPopup("Options"))
                {
                    ImGui::PushFont(Font(e.fontPath,resources),(std::max)(1.f,e.fontSize*view.scale));
                    for(int i=0;i<static_cast<int>(e.options.size());++i)
                    {
                        ImGui::PushID(i);
                        if(ImGui::Selectable(e.options[i].c_str(),i==e.selected))e.selected=i;
                        ImGui::PopID();
                    }
                    ImGui::PopFont();
                    ImGui::EndPopup();
                }
            }
        }
        ImGui::PopID();
    }

    inline void DrawCanvases(Registry& registry, ResourceManager& resources, ImVec2 min, ImVec2 max, bool interactive,
        const UIObjectRegistry* previewTypes=nullptr)
    {
        auto entities=registry.GetEntities();
        entities.erase(std::remove_if(entities.begin(),entities.end(),[&](Entity id)
        {return !registry.HasComponent<UICanvasComponent>(id);}),entities.end());
        std::stable_sort(entities.begin(),entities.end(),[&](Entity a,Entity b)
        {return registry.GetComponent<UICanvasComponent>(a)->sortOrder < registry.GetComponent<UICanvasComponent>(b)->sortOrder;});
        const auto cursor=ImGui::GetCursorScreenPos();
        for(auto id:entities)
        {
            auto& canvas=*registry.GetComponent<UICanvasComponent>(id);
            if(canvas.loadedPath!=canvas.assetPath)ReloadUICanvas(canvas,resources);
            if(!canvas.enabled||!IsEntityActive(registry,id)||canvas.assetPath.empty()||!canvas.loadError.empty())
            {
                for(auto& e:canvas.layout.elements)e.clicked=e.hovered=e.held=e.pointerPressed=e.pointerReleased=false;
                continue;
            }
            const View view=Fit(canvas.layout,min,max);
            if(view.scale<=0)continue;
            ImGui::PushID(static_cast<int>(id));
            ImGui::PushClipRect(view.origin,view.Point(float(canvas.layout.width),float(canvas.layout.height)),true);
            for(auto& e:canvas.layout.elements)
            {
                if(!interactive&&previewTypes&&e.type==UIElementType::Custom)
                {
                    // Edit-scene game-camera preview: draw a normal-state
                    // temporary script visual, without any gameplay events.
                    std::string error;
                    if(auto preview=BuildUIObjectPreview(e,previewTypes,UIButtonState::Normal,error))
                        PaintElement(*preview,view,resources);
                }
                else DrawElement(e,view,resources,interactive);
            }
            ImGui::PopClipRect();ImGui::PopID();
        }
        // Draw active In Game Stats FPS/frame-time UI overlay in the top-right corner.
        if (const auto* statsPool = registry.GetPool<InGameStatsComponent>())
        {
            const InGameStatsComponent* activeStats = nullptr;
            for (const auto& [sId, stats] : statsPool->data)
            {
                if (stats.enabled && IsEntityActive(registry, sId))
                {
                    activeStats = &stats;
                    break;
                }
            }
            if (activeStats && (activeStats->showFps || activeStats->showFrameTime))
            {
                static float sSmoothedDt = 1.0f / 60.0f;
                const float rawDt = ImGui::GetIO().DeltaTime;
                if (rawDt > 0.0001f && rawDt < 1.0f)
                {
                    sSmoothedDt += (rawDt - sSmoothedDt) * 0.12f;
                }
                const float fps = (sSmoothedDt > 0.0001f) ? (1.0f / sSmoothedDt) : 0.0f;
                const float ms = sSmoothedDt * 1000.0f;

                char fpsText[32] = {};
                char msText[32] = {};
                if (activeStats->showFps)
                {
                    std::snprintf(fpsText, sizeof(fpsText), "%.0f FPS", fps);
                }
                if (activeStats->showFrameTime)
                {
                    std::snprintf(msText, sizeof(msText), "%.1f ms", ms);
                }

                ImFont* font = ImGui::GetFont();
                const float scale = std::clamp(activeStats->fontScale, 0.6f, 2.5f);
                const float fontSize = ImGui::GetFontSize() * scale;
                const ImVec2 fpsSize = activeStats->showFps ? font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, fpsText) : ImVec2(0.0f, 0.0f);
                const float msFontSize = fontSize * 0.80f;
                const ImVec2 msSize = activeStats->showFrameTime ? font->CalcTextSizeA(msFontSize, FLT_MAX, 0.0f, msText) : ImVec2(0.0f, 0.0f);
                const float padX = 10.0f * scale;
                const float padY = 6.0f * scale;
                const float gapY = (activeStats->showFps && activeStats->showFrameTime) ? (2.0f * scale) : 0.0f;
                const float boxW = (std::max)(fpsSize.x, msSize.x) + padX * 2.0f;
                const float boxH = fpsSize.y + msSize.y + gapY + padY * 2.0f;

                const ImVec2 boxMax(max.x - activeStats->marginX, min.y + activeStats->marginY + boxH);
                const ImVec2 boxMin(boxMax.x - boxW, min.y + activeStats->marginY);

                ImDrawList* draw = ImGui::GetWindowDrawList();
                draw->PushClipRect(min, max, true);
                if (activeStats->showBackground)
                {
                    draw->AddRectFilled(boxMin, boxMax, IM_COL32(18, 18, 20, 195), 5.0f * scale);
                    draw->AddRect(boxMin, boxMax, IM_COL32(255, 255, 255, 38), 5.0f * scale, 0, 1.0f);
                }
                ImU32 fpsCol = ImGui::ColorConvertFloat4ToU32(ImVec4(
                    activeStats->textColor.x, activeStats->textColor.y,
                    activeStats->textColor.z, activeStats->textColor.w));
                if (activeStats->colorByPerformance)
                {
                    fpsCol = (fps >= 55.0f)
                        ? IM_COL32(96, 224, 128, 255)
                        : ((fps >= 30.0f) ? IM_COL32(245, 196, 72, 255) : IM_COL32(242, 92, 92, 255));
                }
                float textY = boxMin.y + padY;
                if (activeStats->showFps)
                {
                    draw->AddText(font, fontSize, ImVec2(boxMax.x - padX - fpsSize.x, textY), fpsCol, fpsText);
                    textY += fpsSize.y + gapY;
                }
                if (activeStats->showFrameTime)
                {
                    const ImU32 msCol = IM_COL32(205, 210, 218, 230);
                    draw->AddText(font, msFontSize, ImVec2(boxMax.x - padX - msSize.x, textY), msCol, msText);
                }
                draw->PopClipRect();
            }
        }
        ImGui::SetCursorScreenPos(cursor);
        ImGui::Dummy({0,0});
    }
}
