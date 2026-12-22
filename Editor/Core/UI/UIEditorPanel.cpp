#include "UIEditorPanel.h"
#include "AssetDragDrop.h"
#include "EditorScenePath.h"
#include "UI/UIImGui.h"
#include "UI/UIObjectPreview.h"
#include <algorithm>
#include <cstring>

using namespace CrashOut;
namespace
{
    constexpr UIElementType Types[]={UIElementType::Button,UIElementType::Image,UIElementType::Slider,
        UIElementType::Dropdown,UIElementType::InputField,UIElementType::Text,UIElementType::Panel,
        UIElementType::Toggle,UIElementType::ProgressBar};
    bool EditText(const char* label,std::string& value,size_t capacity=256)
    {
        std::vector<char> buffer(capacity,0);
        std::memcpy(buffer.data(),value.data(),(std::min)(value.size(),capacity-1));
        if(!ImGui::InputText(label,buffer.data(),buffer.size())) return false;
        value=buffer.data(); return true;
    }
    bool AssetSlot(const char* label,std::string& path,bool font=false)
    {
        ImGui::PushID(label);
        ImGui::TextUnformatted(label);
        ImGui::TextWrapped("%s",path.empty()?"None":path.c_str());
        ImGui::Button(font?"Drop TTF / OTF here":"Drop texture here",{-1,0});
        auto drop=font?AcceptAsset({L".ttf",L".otf"}):
            AcceptAsset({L".png",L".jpg",L".jpeg",L".bmp",L".dds",L".tif",L".tiff",L".gif"});
        bool changed=false;
        if(drop&&*drop!=path){path=*drop;changed=true;}
        if(!path.empty()&&ImGui::SmallButton("Clear")){path.clear();changed=true;}
        ImGui::PopID();return changed;
    }
    bool DrawStyle(const char* label,UIButtonStyle& style)
    {
        ImGui::PushID(label);
        bool changed=false;
        if(ImGui::CollapsingHeader(label,ImGuiTreeNodeFlags_DefaultOpen))
        {
            if(ImGui::BeginCombo("Transition",UIButtonTransitionName(style.transition)))
            {
                for(int i=0;i<5;++i)
                {
                    auto mode=static_cast<UIButtonTransition>(i);
                    if(ImGui::Selectable(UIButtonTransitionName(mode),mode==style.transition))
                    {style.transition=mode;changed=true;}
                }
                ImGui::EndCombo();
            }
            if(style.transition==UIButtonTransition::Color||style.transition==UIButtonTransition::Animation)
                changed |= ImGui::ColorEdit4("Background tint",style.color.data());
            if(style.transition==UIButtonTransition::TextColor||style.transition==UIButtonTransition::Animation)
                changed |= ImGui::ColorEdit4("Text tint",style.textColor.data());
            if(style.transition==UIButtonTransition::Sprite||style.transition==UIButtonTransition::Animation)
                changed |= AssetSlot("State sprite",style.spritePath);
            if(style.transition==UIButtonTransition::Animation)
            {
                changed |= ImGui::DragFloat("Scale",&style.scale,.01f,.1f,3,"%.2f",ImGuiSliderFlags_AlwaysClamp);
                changed |= ImGui::DragFloat("Duration (s)",&style.duration,.01f,0,10,"%.2f",ImGuiSliderFlags_AlwaysClamp);
                ImGui::TextDisabled("Optional sprite animation frames");
                changed |= ImGui::DragFloat("Frames / second",&style.framesPerSecond,1,1,120,"%.0f",ImGuiSliderFlags_AlwaysClamp);
                changed |= ImGui::Checkbox("Loop frames",&style.loopFrames);
                int remove=-1;
                for(size_t i=0;i<style.frames.size();++i)
                {
                    ImGui::PushID(static_cast<int>(i));
                    changed |= AssetSlot(("Frame "+std::to_string(i+1)).c_str(),style.frames[i]);
                    if(ImGui::SmallButton("Remove frame"))remove=static_cast<int>(i);
                    ImGui::PopID();
                }
                if(remove>=0){style.frames.erase(style.frames.begin()+remove);changed=true;}
                if(ImGui::Button("+ Sprite frame")&&style.frames.size()<128)
                {style.frames.emplace_back();changed=true;}
            }
        }
        ImGui::PopID();return changed;
    }
    bool Inside(ImVec2 p,ImVec2 a,ImVec2 b)
    {return p.x>=a.x&&p.x<=b.x&&p.y>=a.y&&p.y<=b.y;}
}

void UIEditorPanel::Open(const std::filesystem::path& next)
{
    open=focusNext=true;
    if(path==next && loaded) return;
    if(dirty)
    {
        status="Save or right-click the asset name to revert before opening another asset.";
        return;
    }
    path=next; selection=contextObject=0; zoom=1; pan={}; loaded=false; dragging=resizing=false;
    try
    {
        asset=UIAsset::Load(path);
        loaded=true; history.Reset(asset); dirty=false; previewId=0;previewState=UIButtonState::Normal; status.clear();
    }
    catch(const std::exception& e){status=e.what();}
}

void UIEditorPanel::Save(const std::function<void(const std::filesystem::path&)>& onSaved)
{
    if(!loaded) return;
    try
    {
        asset.Save(path); history.MarkSaved(asset); dirty=false; status="Saved";
        if(onSaved) onSaved(path);
    }
    catch(const std::exception& e){status=e.what();}
}

UIElement* UIEditorPanel::Selected()
{
    for(auto& e:asset.elements) if(e.id==selection) return &e;
    return nullptr;
}

void UIEditorPanel::Add(UIElementType type,const std::string& customName)
{
    try
    {
        if(asset.elements.size()>=10000)throw std::runtime_error("UI object limit reached");
        auto& e=asset.Add(type);
        if(type==UIElementType::Custom)
        {
            e.customType=customName;
            e.name=customName.substr(0,244)+" "+std::to_string(e.id);
            e.text.clear();
        }
        selection=e.id;dirty=true;previewState=UIButtonState::Normal;
    }
    catch(const std::exception& e){status=e.what();}
}

UIEditorPanel::ObjectAction UIEditorPanel::DrawObjectActions(uint32_t id,bool canEdit)
{
    const auto it=std::find_if(asset.elements.begin(),asset.elements.end(),
        [&](const UIElement& e){return e.id==id;});
    if(it==asset.elements.end())return ObjectAction::None;
    const auto i=static_cast<size_t>(it-asset.elements.begin());
    ObjectAction action=ObjectAction::None;
    if(ImGui::MenuItem("Move up",nullptr,false,canEdit&&i+1<asset.elements.size()))action=ObjectAction::MoveUp;
    if(ImGui::MenuItem("Move down",nullptr,false,canEdit&&i>0))action=ObjectAction::MoveDown;
    ImGui::Separator();
    if(ImGui::MenuItem("Duplicate",nullptr,false,canEdit&&asset.elements.size()<10000))action=ObjectAction::Duplicate;
    if(ImGui::MenuItem("Delete",nullptr,false,canEdit))action=ObjectAction::Delete;
    return action;
}

void UIEditorPanel::ApplyObjectAction(uint32_t id,ObjectAction action)
{
    if(action==ObjectAction::None)return;
    const auto it=std::find_if(asset.elements.begin(),asset.elements.end(),
        [&](const UIElement& e){return e.id==id;});
    if(it==asset.elements.end())return;
    const auto i=static_cast<size_t>(it-asset.elements.begin());
    dragging=resizing=false;
    selection=id;
    switch(action)
    {
    case ObjectAction::MoveUp:
    {
        if(i+1<asset.elements.size())
        {
            std::swap(asset.elements[i],asset.elements[i+1]);
        }
        break;
    }
    case ObjectAction::MoveDown:
    {
        if(i>0)
        {
            std::swap(asset.elements[i],asset.elements[i-1]);
        }
        break;
    }
    case ObjectAction::Duplicate:
    {
        try
        {
            auto copy=asset.elements[i];
            auto& e=asset.Add(copy.type);
            const auto nextId=e.id;
            e=std::move(copy);
            e.id=nextId;
            e.name=e.name.substr(0,250)+" Copy";
            e.x+=16;
            e.y+=16;
            selection=nextId;
        }
        catch(const std::exception& e)
        {
            status=e.what();
            return;
        }
        break;
    }
    case ObjectAction::Delete:
    {
        asset.elements.erase(asset.elements.begin()+i);
        selection=contextObject=0;
        break;
    }
    default:
    {
        return;
    }
    }
    dirty=true;previewId=0;previewState=UIButtonState::Normal;
}

void UIEditorPanel::DrawObjects(bool canEdit,const UIObjectRegistry* customTypes,
    const std::function<void(const std::string&)>& createCustom)
{
    ImGui::SeparatorText("Objects");
    bool askCreate=false;
    ImGui::BeginDisabled(!canEdit);
    if(ImGui::Button("+ Add Object",{-1,0}))ImGui::OpenPopup("AddUIObject");
    if(ImGui::BeginPopup("AddUIObject"))
    {
        for(auto type:Types)
            if(ImGui::MenuItem(UIElementTypeName(type)))Add(type);
        ImGui::SeparatorText("Custom objects");
        if(ImGui::MenuItem("New custom object...",nullptr,false,bool(createCustom)))askCreate=true;
        if(customTypes)
            for(const auto& [name,type]:customTypes->GetTypes())
                if(ImGui::MenuItem(name.c_str()))Add(UIElementType::Custom,name);
        ImGui::EndPopup();
    }
    ImGui::EndDisabled();
    if(askCreate)
    {
        newCustomName.fill(0);createError.clear();
        ImGui::OpenPopup("Create custom UI object");
    }
    if(ImGui::BeginPopupModal("Create custom UI object",nullptr,ImGuiWindowFlags_AlwaysAutoResize))
    {
        ImGui::TextUnformatted("Name your C++ UI object");
        if(ImGui::IsWindowAppearing())ImGui::SetKeyboardFocusHere();
        const bool enter=ImGui::InputText("Type name",newCustomName.data(),newCustomName.size(),
            ImGuiInputTextFlags_EnterReturnsTrue);
        if(!createError.empty())ImGui::TextWrapped("%s",createError.c_str());
        ImGui::BeginDisabled(!canEdit||!createCustom||newCustomName[0]==0);
        const bool createPressed=ImGui::Button("Create");
        ImGui::EndDisabled();
        if((createPressed||enter)&&canEdit&&createCustom&&newCustomName[0]!=0)
        {
            try
            {
                const std::string name(newCustomName.data());
                if(asset.elements.size()>=10000)throw std::runtime_error("UI object limit reached");
                if(customTypes&&customTypes->Find(name))throw std::runtime_error("A UI type with that name already exists");
                // Creation is atomic from the editor's perspective: add the
                // object only after its C++ header was successfully created.
                createCustom(name);
                Add(UIElementType::Custom,name);
                status="C++ object created. Build and reload GameScripts.";
                ImGui::CloseCurrentPopup();
            }
            catch(const std::exception& e){createError=e.what();}
        }
        ImGui::SameLine();
        if(ImGui::Button("Cancel"))ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    ObjectAction action=ObjectAction::None;
    uint32_t actionId=0;
    for(auto it=asset.elements.rbegin();it!=asset.elements.rend();++it)
    {
        ImGui::PushID(static_cast<int>(it->id));
        if(!it->visible)ImGui::PushStyleColor(ImGuiCol_Text,ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        const auto label=it->name+"###object";
        if(ImGui::Selectable(label.c_str(),selection==it->id)||ImGui::IsItemClicked(ImGuiMouseButton_Right))
        {selection=it->id;previewState=UIButtonState::Normal;}
        if(!it->visible)ImGui::PopStyleColor();
        if(ImGui::BeginPopupContextItem("UIObjectActions"))
        {
            selection=it->id;
            const auto chosen=DrawObjectActions(it->id,canEdit);
            if(chosen!=ObjectAction::None){action=chosen;actionId=it->id;}
            ImGui::EndPopup();
        }
        ImGui::PopID();
    }
    // Delay vector mutation until the hierarchy traversal has completed.
    ApplyObjectAction(actionId,action);
}

void UIEditorPanel::DrawScene(bool canEdit,ResourceManager& resources,const UIObjectRegistry* customTypes)
{
    selectedPreviewError.clear();
    ImGui::TextUnformatted("2D Canvas"); ImGui::SameLine();
    if(ImGui::SmallButton("Fit")) {zoom=1.f;pan={};}
    ImGui::SameLine(); ImGui::TextDisabled("%.0f%%",zoom*100.f);
    ImGui::SameLine();ImGui::Checkbox("Snap",&snapping);
    ImGui::TextDisabled("Drag: move | Corner: resize | Wheel: zoom | Middle: pan | Alt: no snap");
    auto size=ImGui::GetContentRegionAvail();
    if(size.x<8 || size.y<8) return;
    ImGui::InvisibleButton("##UIViewport",size,ImGuiButtonFlags_MouseButtonLeft|ImGuiButtonFlags_MouseButtonMiddle);
    auto min=ImGui::GetItemRectMin(), max=ImGui::GetItemRectMax();
    const bool hovered=ImGui::IsItemHovered();
    const auto mouse=ImGui::GetMousePos();
    if(hovered && !dragging && !resizing && ImGui::GetIO().MouseWheel!=0)
        zoom=std::clamp(zoom*std::pow(1.15f,ImGui::GetIO().MouseWheel),.1f,12.f);
    if(ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Middle))
    {pan.x+=ImGui::GetIO().MouseDelta.x;pan.y+=ImGui::GetIO().MouseDelta.y;}
    auto view=UI::Fit(asset,min,max);
    const auto center=ImVec2{(min.x+max.x)*.5f,(min.y+max.y)*.5f};
    view.scale*=zoom;
    view.origin={center.x-asset.width*view.scale*.5f+pan.x,center.y-asset.height*view.scale*.5f+pan.y};
    auto end=view.Point(float(asset.width),float(asset.height));
    auto* draw=ImGui::GetWindowDrawList();
    draw->PushClipRect(min,max,true);
    draw->AddRectFilled(min,max,IM_COL32(19,22,28,255));
    draw->AddRectFilled(view.origin,end,IM_COL32(45,50,59,255));
    const float step=64.f;
    if(step*view.scale>=8.f)
    {
        for(float x=0;x<asset.width;x+=step)
            draw->AddLine(view.Point(x,0),view.Point(x,float(asset.height)),IM_COL32(60,66,76,255));
        for(float y=0;y<asset.height;y+=step)
            draw->AddLine(view.Point(0,y),view.Point(float(asset.width),y),IM_COL32(60,66,76,255));
    }
    draw->AddRect(view.origin,end,IM_COL32(124,138,159,255));

    UISnapResult snap{};
    const auto pick=[&](){
        for(auto it=asset.elements.rbegin();it!=asset.elements.rend();++it)
            if(it->visible && Inside(mouse,view.Point(it->x,it->y),view.Point(it->x+it->width,it->y+it->height)))
                return it->id;
        return uint32_t(0);
    };
    bool openObjectMenu=false;
    if(hovered&&ImGui::IsMouseReleased(ImGuiMouseButton_Right)&&!dragging&&!resizing)
    {
        contextObject=pick();
        if(contextObject){selection=contextObject;previewState=UIButtonState::Normal;openObjectMenu=true;}
    }
    if(hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
    {
        auto* current=Selected();
        bool hitResize=false;
        if(current&&canEdit&&current->visible)
        {
            auto corner=view.Point(current->x+current->width,current->y+current->height);
            hitResize=Inside(mouse,{corner.x-8,corner.y-8},{corner.x+8,corner.y+8});
        }
        if(!hitResize)
        {
            selection=pick();previewState=UIButtonState::Normal;
        }
        if(auto* e=Selected();e&&canEdit)
        {
            dragging=!hitResize; resizing=hitResize; dragStart=mouse;
            startX=e->x; startY=e->y; startW=e->width; startH=e->height;
        }
    }
    if(!ImGui::IsMouseDown(ImGuiMouseButton_Left)||!canEdit) dragging=resizing=false;
    if(auto* e=Selected();e&&(dragging||resizing))
    {
        const float dx=(mouse.x-dragStart.x)/view.scale, dy=(mouse.y-dragStart.y)/view.scale;
        if(ImGui::IsMouseDragging(ImGuiMouseButton_Left))
        {
            if(dragging){e->x=std::clamp(startX+dx,-1000000.f,1000000.f);e->y=std::clamp(startY+dy,-1000000.f,1000000.f);}
            else {e->width=std::clamp(startW+dx,1.f,16384.f);e->height=std::clamp(startH+dy,1.f,16384.f);}
            if(snapping&&!ImGui::GetIO().KeyAlt)
            {
                snap=SnapUIRect(asset,e->id,e->x,e->y,e->width,e->height,6.f/view.scale,resizing);
                e->x=std::clamp(snap.x,-1000000.f,1000000.f);e->y=std::clamp(snap.y,-1000000.f,1000000.f);
                e->width=std::clamp(snap.width,1.f,16384.f);e->height=std::clamp(snap.height,1.f,16384.f);
            }
            dirty=true;
        }
    }

    draw->PushClipRect(view.origin,end,true);
    for(const auto& e:asset.elements)
    {
        if(e.type==UIElementType::Custom)
        {
            if(e.visible)
            {
                std::string error;
                const auto state=e.id==selection?previewState:UIButtonState::Normal;
                auto preview=BuildUIObjectPreview(e,customTypes,state,error);
                if(e.id==selection)selectedPreviewError=std::move(error);
                if(preview&&preview->visible&&!preview->customDraw.empty())
                {
                    // Same renderer as the live game; selection and dragging
                    // are still editor operations, not script input events.
                    UI::PaintElement(*preview,view,resources);
                }
                else
                {
                    // Unregistered, empty or failed previews retain a
                    // selectable wireframe until the script supplies visuals.
                    auto a=view.Point(e.x,e.y),b=view.Point(e.x+e.width,e.y+e.height);
                    draw->AddRect(a,b,IM_COL32(133,145,163,210),0.0f,1.0f);
                    draw->PushClipRect(a,b,true);
                    draw->AddText({a.x+5,a.y+4},IM_COL32(187,197,213,255),e.name.c_str());
                    draw->PopClipRect();
                }
            }
        }
        else if(e.id==selection&&e.WidgetType()==UIElementType::Button)
        {
            if(previewId!=e.id){previewId=e.id;previewRuntime={};}
            auto preview=e;
            preview.buttonRuntime=previewRuntime;
            auto visual=UpdateButtonVisual(preview,previewState,ImGui::GetIO().DeltaTime);
            previewRuntime=std::move(preview.buttonRuntime);
            UI::PaintElement(e,view,resources,previewState,&visual);
        }
        else UI::PaintElement(e,view,resources);
    }
    if(snap.snappedX)draw->AddLine(view.Point(snap.guideX,0),view.Point(snap.guideX,float(asset.height)),IM_COL32(72,235,204,255),1.5f);
    if(snap.snappedY)draw->AddLine(view.Point(0,snap.guideY),view.Point(float(asset.width),snap.guideY),IM_COL32(72,235,204,255),1.5f);
    draw->PopClipRect();
    if(auto* e=Selected())
    {
        auto a=view.Point(e->x,e->y), b=view.Point(e->x+e->width,e->y+e->height);
        draw->AddRect(a,b,IM_COL32(92,184,255,255),0.0f,2.0f);
        draw->AddRectFilled({b.x-5,b.y-5},{b.x+5,b.y+5},IM_COL32(92,184,255,255));
    }
    draw->PopClipRect();

    if(openObjectMenu)ImGui::OpenPopup("UICanvasObjectActions");
    if(ImGui::BeginPopup("UICanvasObjectActions"))
    {
        const auto action=DrawObjectActions(contextObject,canEdit);
        ImGui::EndPopup();
        ApplyObjectAction(contextObject,action);
    }

    // A texture dropped onto the viewport creates an Image at the drop point.
    if(canEdit)
        if(auto dropped=AcceptAsset({L".png",L".jpg",L".jpeg",L".bmp",L".dds",L".tif",L".tiff",L".gif"}))
        {
            Add(UIElementType::Image);
            if(auto* e=Selected())
            {e->imagePath=*dropped;e->x=(mouse.x-view.origin.x)/view.scale;e->y=(mouse.y-view.origin.y)/view.scale;}
        }
}

void UIEditorPanel::DrawInspector(bool canEdit,const UIObjectRegistry* customTypes)
{
    ImGui::SeparatorText("Canvas");
    ImGui::BeginDisabled(!canEdit);
    int resolution[]={asset.width,asset.height};
    if(ImGui::InputInt2("Resolution",resolution))
    {
        asset.width=std::clamp(resolution[0],16,16384);
        asset.height=std::clamp(resolution[1],16,16384); dirty=true;
    }
    auto* e=Selected();
    if(e)
    {
        ImGui::SeparatorText(UIElementTypeName(e->type));
        if(e->type==UIElementType::Custom)
        {
            // Name is object identity, not a script variable. Positions and
            // sizes are still manipulated with the canvas handles.
            dirty |= EditText("Name",e->name);
            ImGui::TextWrapped("Script: %s",e->customType.c_str());
            const auto* registered=customTypes?customTypes->Find(e->customType):nullptr;
            if(!registered)
                ImGui::TextDisabled("Build and reload scripts");
            else if(registered->fields.empty())
                ImGui::TextDisabled("No exposed script variables");
            else
            {
                ImGui::SeparatorText("Script variables");
                for(const auto& field:registered->fields)
                {
                    ImGui::PushID(field.name.c_str());
                    const auto it=e->customProperties.find(field.name);
                    UIPropertyValue value=it!=e->customProperties.end()&&it->second.index()==field.defaultValue.index()
                        ?it->second:field.defaultValue;
                    const bool changed=std::visit([&](auto& v){
                        using V=std::decay_t<decltype(v)>;
                        if constexpr(std::is_same_v<V,bool>)return ImGui::Checkbox(field.name.c_str(),&v);
                        else if constexpr(std::is_same_v<V,int>)return ImGui::DragInt(field.name.c_str(),&v);
                        else if constexpr(std::is_same_v<V,float>)return ImGui::DragFloat(field.name.c_str(),&v,.01f);
                        else return EditText(field.name.c_str(),v,16385);
                    },value);
                    if(changed){e->customProperties[field.name]=std::move(value);dirty=true;}
                    if(ImGui::BeginPopupContextItem("ScriptFieldActions"))
                    {
                        if(ImGui::MenuItem("Reset to script default",nullptr,false,canEdit))
                        {e->customProperties.erase(field.name);dirty=true;}
                        ImGui::EndPopup();
                    }
                    ImGui::PopID();
                }
            }
            if(registered)
            {
                if(registered->hasPreview)
                {
                    // Display-only; never expose or save this as a script field.
                    int state=static_cast<int>(previewState);
                    if(ImGui::Combo("Preview state",&state,"Normal\0Highlighted\0Pressed\0"))
                        previewState=static_cast<UIButtonState>(state);
                    if(!selectedPreviewError.empty())
                        ImGui::TextWrapped("Preview error: %s",selectedPreviewError.c_str());
                }
                else ImGui::TextDisabled("Implement OnPreview to see the script in the editor");
            }
            ImGui::EndDisabled();
            return;
        }
        const auto type=e->WidgetType();
        dirty |= EditText("Name",e->name);
        dirty |= ImGui::Checkbox("Visible",&e->visible);
        float pos[]={e->x,e->y},size[]={e->width,e->height};
        if(ImGui::DragFloat2("Position",pos,1,-1000000,1000000,"%.1f",ImGuiSliderFlags_AlwaysClamp))
        {e->x=pos[0];e->y=pos[1];dirty=true;}
        if(ImGui::DragFloat2("Size",size,1,1,16384,"%.1f",ImGuiSliderFlags_AlwaysClamp))
        {e->width=size[0];e->height=size[1];dirty=true;}
        dirty |= ImGui::ColorEdit4("Color",e->color.data());
        if((type!=UIElementType::Image&&type!=UIElementType::Panel)||e->type==UIElementType::Custom)
        {
            dirty |= ImGui::ColorEdit4("Text / fill color",e->textColor.data());
            dirty |= ImGui::DragFloat("Font size",&e->fontSize,1,1,512,"%.0f",ImGuiSliderFlags_AlwaysClamp);
            dirty |= AssetSlot("Custom font",e->fontPath,true);
        }
        if(type==UIElementType::Button||type==UIElementType::Text||type==UIElementType::InputField||type==UIElementType::Toggle)
            dirty |= EditText("Text",e->text,4096);
        if(AssetSlot(type==UIElementType::Image?"Image texture":"Background texture",e->imagePath))
        {
            if(!e->imagePath.empty())e->color={1,1,1,1};
            dirty=true;
        }
        if(type==UIElementType::Slider||type==UIElementType::ProgressBar||type==UIElementType::Toggle)
            dirty |= AssetSlot("Fill texture",e->fillTexturePath);
        if(type==UIElementType::Slider||type==UIElementType::Toggle||type==UIElementType::Dropdown)
            dirty |= AssetSlot("Handle / indicator texture",e->handleTexturePath);
        if(type==UIElementType::Button)
        {
            ImGui::SeparatorText("Button states");
            ImGui::TextDisabled("None uses the base color, text and texture.");
            int state=static_cast<int>(previewState);
            if(ImGui::Combo("Preview state",&state,"Normal\0Highlighted\0Pressed\0"))
                previewState=static_cast<UIButtonState>(state);
            dirty |= DrawStyle("Normal",e->normal);
            dirty |= DrawStyle("Highlighted",e->highlighted);
            dirty |= DrawStyle("Pressed",e->pressed);
            dirty |= ImGui::DragFloat("Return duration (s)",&e->normalReturnDuration,.01f,0,10,"%.2f",ImGuiSliderFlags_AlwaysClamp);
        }
        if(type==UIElementType::Slider||type==UIElementType::ProgressBar)
        {
            float low=e->minimum,high=e->maximum;
            if(ImGui::DragFloat("Minimum",&low,.01f,-100000,100000,"%.2f",ImGuiSliderFlags_AlwaysClamp))
            {e->minimum=(std::min)(low,e->maximum-.01f);dirty=true;}
            if(ImGui::DragFloat("Maximum",&high,.01f,-100000,100000,"%.2f",ImGuiSliderFlags_AlwaysClamp))
            {e->maximum=(std::max)(high,e->minimum+.01f);dirty=true;}
            e->value=std::clamp(e->value,e->minimum,e->maximum);
            dirty |= ImGui::SliderFloat("Value",&e->value,e->minimum,e->maximum);
        }
        if(type==UIElementType::Dropdown)
        {
            ImGui::SeparatorText("Options");
            int remove=-1;
            for(int i=0;i<static_cast<int>(e->options.size());++i)
            {
                ImGui::PushID(i);
                ImGui::SetNextItemWidth((std::max)(20.f,ImGui::GetContentRegionAvail().x-42.f));
                dirty |= EditText("##Option",e->options[i]);
                ImGui::SameLine();
                if(ImGui::SmallButton("X")&&e->options.size()>1) remove=i;
                ImGui::PopID();
            }
            if(remove>=0)
            {
                e->options.erase(e->options.begin()+remove);
                if(e->selected>remove) --e->selected;
                e->selected=std::clamp(e->selected,0,static_cast<int>(e->options.size())-1);dirty=true;
            }
            if(ImGui::SmallButton("+ Option")&&e->options.size()<256)
            {e->options.push_back("Option");dirty=true;}
            if(ImGui::BeginCombo("Selected",e->options[e->selected].c_str()))
            {
                for(int i=0;i<static_cast<int>(e->options.size());++i)
                {
                    ImGui::PushID(i);
                    if(ImGui::Selectable(e->options[i].c_str(),i==e->selected)){e->selected=i;dirty=true;}
                    ImGui::PopID();
                }
                ImGui::EndCombo();
            }
        }
        if(type==UIElementType::Toggle) dirty |= ImGui::Checkbox("Checked",&e->checked);
    }
    ImGui::EndDisabled();
}

void UIEditorPanel::Draw(bool canEdit,ResourceManager& resources,
    const std::function<void(const std::filesystem::path&)>& onSaved,const UIObjectRegistry* customTypes,
    const std::function<void(const std::string&)>& createCustom)
{
    focused=false;
    if(!open) return;
    if(focusNext){ImGui::SetNextWindowFocus();focusNext=false;}
    ImGui::SetNextWindowSize({1050,650},ImGuiCond_FirstUseEver);
    if(ImGui::Begin("UI Editor",&open,dirty?ImGuiWindowFlags_UnsavedDocument:0))
    {
        focused=ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
        ImGui::TextUnformatted(EditorPathText(path.filename()).c_str());
        const bool keyboard=canEdit&&loaded&&focused&&!ImGui::GetIO().WantTextInput&&!dragging&&!resizing;
        bool undo=keyboard&&!ImGui::GetIO().KeyShift&&ImGui::IsKeyChordPressed(ImGuiMod_Ctrl|ImGuiKey_Z);
        bool redo=keyboard&&(ImGui::IsKeyChordPressed(ImGuiMod_Ctrl|ImGuiKey_Y)||
            ImGui::IsKeyChordPressed(ImGuiMod_Ctrl|ImGuiMod_Shift|ImGuiKey_Z));
        bool revert=false;
        if(ImGui::BeginPopupContextItem("UIAssetActions"))
        {
            undo |= ImGui::MenuItem("Undo","Ctrl+Z",false,canEdit&&loaded&&history.CanUndo());
            redo |= ImGui::MenuItem("Redo","Ctrl+Y",false,canEdit&&loaded&&history.CanRedo());
            revert=ImGui::MenuItem("Revert...",nullptr,false,canEdit&&!path.empty());
            ImGui::EndPopup();
        }
        if(undo&&canEdit&&loaded)
        {
            if(history.Undo(asset,selection)){dirty=history.Dirty(asset);previewId=0;status="Undo";}
        }
        else if(redo&&canEdit&&loaded)
        {
            if(history.Redo(asset,selection)){dirty=history.Dirty(asset);previewId=0;status="Redo";}
        }
        ImGui::SameLine();
        ImGui::BeginDisabled(!canEdit||!loaded);
        if(ImGui::Button("Save")||(canEdit&&loaded&&focused&&ImGui::IsKeyChordPressed(ImGuiMod_Ctrl|ImGuiKey_S)))Save(onSaved);
        ImGui::EndDisabled();
        if(revert)ImGui::OpenPopup("Revert UI?");
        if(ImGui::BeginPopupModal("Revert UI?",nullptr,ImGuiWindowFlags_AlwaysAutoResize))
        {
            ImGui::TextUnformatted("Discard unsaved UI edits and reload the asset?");
            ImGui::BeginDisabled(!canEdit);
            if(ImGui::Button("Discard edits"))
            {
                try{asset=UIAsset::Load(path);loaded=true;dirty=false;selection=contextObject=0;
                    history.Reset(asset);previewId=0;status="Reloaded";}
                catch(const std::exception& e){status=e.what();}
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndDisabled();
            ImGui::SameLine();
            if(ImGui::Button("Cancel"))ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
        if(!status.empty()){ImGui::SameLine();ImGui::TextWrapped("%s",status.c_str());}
        if(loaded && ImGui::BeginTable("UILayout",3,ImGuiTableFlags_BordersInnerV|ImGuiTableFlags_Resizable))
        {
            ImGui::TableSetupColumn("Objects",ImGuiTableColumnFlags_WidthFixed,160);
            ImGui::TableSetupColumn("Canvas",ImGuiTableColumnFlags_WidthStretch,1);
            ImGui::TableSetupColumn("Properties",ImGuiTableColumnFlags_WidthFixed,260);
            const float available=(std::max)(100.f,ImGui::GetContentRegionAvail().y-4);
            ImGui::TableNextColumn();
            if(ImGui::BeginChild("UIObjects",{0,available})) DrawObjects(canEdit,customTypes,createCustom);
            ImGui::EndChild();
            ImGui::TableNextColumn();
            if(ImGui::BeginChild("UIScene",{0,available},0,ImGuiWindowFlags_NoScrollbar|ImGuiWindowFlags_NoScrollWithMouse))
                DrawScene(canEdit,resources,customTypes);
            ImGui::EndChild();
            ImGui::TableNextColumn();
            if(ImGui::BeginChild("UIInspector",{0,available})) DrawInspector(canEdit,customTypes);
            ImGui::EndChild();
            ImGui::EndTable();
        }
    }
    if(loaded){history.Observe(asset,selection,dragging||resizing||ImGui::IsAnyItemActive());dirty=history.Dirty(asset);}
    ImGui::End();
    // Closing retains unsaved edits; reopening the same asset restores them.
}
