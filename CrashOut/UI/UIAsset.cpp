#include "UIAsset.h"
#include "Core/AssetPack.h"
#include <External/nlohmann/json.hpp>
#include <algorithm>
#include <cmath>
#include <cwctype>
#include <fstream>
#include <limits>
#include <iterator>
#include <initializer_list>
#include <utility>
#include <stdexcept>
#include <unordered_set>
#ifdef _WIN32
#include <windows.h>
#endif

namespace CrashOut
{
    namespace
    {
        using Json = nlohmann::json;
        constexpr const char* Names[] = {"Button","Image","Slider","Dropdown","InputField",
            "Text","Panel","Toggle","ProgressBar","Custom"};
        constexpr const char* Transitions[]={"None","Color","Sprite","TextColor","Animation"};

        void Require(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
        bool IsPath(const std::string& value, std::initializer_list<const wchar_t*> extensions)
        {
            if (value.empty() || value.find('\0') != std::string::npos) return false;
            auto p = std::filesystem::u8path(value);
            if (p.has_root_path() || p.empty() || *p.begin() != L"Assets") return false;
            for (const auto& part : p) if (part == L".." || part == L".") return false;
            auto ext = p.extension().wstring();
            std::transform(ext.begin(), ext.end(), ext.begin(), [](wchar_t c){return std::towlower(c);});
            return std::find_if(extensions.begin(), extensions.end(),
                [&](const wchar_t* e){return ext == e;}) != extensions.end();
        }
        UIButtonTransition ParseTransition(const std::string& name)
        {
            for(size_t i=0;i<std::size(Transitions);++i)
                if(name==Transitions[i]) return static_cast<UIButtonTransition>(i);
            throw std::runtime_error("Unknown button transition: "+name);
        }
        Json EncodeStyle(const UIButtonStyle& s)
        {
            return {{"transition",UIButtonTransitionName(s.transition)},{"color",s.color},
                {"text_color",s.textColor},{"sprite_path",s.spritePath},{"scale",s.scale},{"duration",s.duration},
                {"frames",s.frames},{"frames_per_second",s.framesPerSecond},{"loop_frames",s.loopFrames}};
        }
        UIButtonStyle DecodeStyle(const Json& j,UIButtonStyle s)
        {
            s.transition=ParseTransition(j.value("transition",std::string(UIButtonTransitionName(s.transition))));
            s.color=j.value("color",s.color);s.textColor=j.value("text_color",s.textColor);
            s.spritePath=j.value("sprite_path",s.spritePath);
            s.scale=j.value("scale",s.scale);s.duration=j.value("duration",s.duration);
            s.frames=j.value("frames",s.frames);s.framesPerSecond=j.value("frames_per_second",s.framesPerSecond);
            s.loopFrames=j.value("loop_frames",s.loopFrames);
            return s;
        }
        void DefaultButtonStyles(UIElement& e)
        {
            e.normal.color=e.highlighted.color=e.pressed.color=e.color;
            for(int i=0;i<3;++i)
            {
                e.highlighted.color[i]=(std::min)(1.f,e.color[i]+.12f);
                e.pressed.color[i]=(std::max)(0.f,e.color[i]-.10f);
            }
            e.normal.textColor=e.highlighted.textColor=e.pressed.textColor=e.textColor;
        }
        UIElementType ParseType(const std::string& name)
        {
            for (size_t i=0; i<std::size(Names); ++i)
                if (name == Names[i]) return static_cast<UIElementType>(i);
            throw std::runtime_error("Unknown UI element type: " + name);
        }
    }

    bool IsUIAssetPath(const std::string& path) { return IsPath(path,{L".ui"}); }
    bool IsUIImagePath(const std::string& path)
    {
        return IsPath(path,{L".png",L".jpg",L".jpeg",L".bmp",L".dds",L".tif",L".tiff",L".gif"});
    }

    bool IsUIFontPath(const std::string& path) { return IsPath(path,{L".ttf",L".otf"}); }
    const char* UIButtonTransitionName(UIButtonTransition type)
    {
        auto i=static_cast<size_t>(type);
        return i<std::size(Transitions)?Transitions[i]:"Unknown";
    }

    const char* UIElementTypeName(UIElementType type)
    {
        auto i=static_cast<size_t>(type);
        return i<std::size(Names)?Names[i]:"Unknown";
    }

    UIElement& UIAsset::Add(UIElementType type)
    {
        uint32_t next=1;
        for (const auto& e:elements)
        {
            if (e.id == (std::numeric_limits<uint32_t>::max)()) throw std::runtime_error("UI ID limit reached");
            next=(std::max)(next,e.id+1);
        }
        UIElement e;
        e.id=next; e.type=type;
        e.name=std::string(UIElementTypeName(type))+" "+std::to_string(next);
        e.text=UIElementTypeName(type);
        e.x=20.f+float((elements.size()%8)*16);
        e.y=20.f+float((elements.size()%8)*16);
        switch (type)
        {
        case UIElementType::Image:
        {
            e.width=160;
            e.height=120;
            e.color={1,1,1,1};
            break;
        }
        case UIElementType::Panel:
        {
            e.width=340;
            e.height=240;
            e.color={.10f,.13f,.19f,.90f};
            break;
        }
        case UIElementType::Text:
        {
            e.text="Text";
            e.color={0,0,0,0};
            break;
        }
        case UIElementType::InputField:
        {
            e.text="";
            break;
        }
        case UIElementType::Custom:
        {
            e.text.clear();
            e.color={0,0,0,0};
            break;
        }
        case UIElementType::Slider:
        case UIElementType::ProgressBar:
        {
            e.width=260;
            break;
        }
        default:
        {
            break;
        }
        }
        DefaultButtonStyles(e);
        elements.push_back(std::move(e));
        return elements.back();
    }

    UIElement* UIAsset::Find(const std::string& name)
    {
        for(auto& e:elements) if(e.name==name) return &e;
        return nullptr;
    }
    const UIElement* UIAsset::Find(const std::string& name) const
    {
        for(const auto& e:elements) if(e.name==name) return &e;
        return nullptr;
    }

    void UIAsset::Validate() const
    {
        Require(width>=16 && width<=16384 && height>=16 && height<=16384,"Invalid canvas resolution");
        Require(elements.size()<=10000,"Too many UI elements");
        std::unordered_set<uint32_t> ids;
        for(const auto& e:elements)
        {
            Require(e.id!=0 && ids.insert(e.id).second,"Invalid or duplicate UI element ID");
            Require(static_cast<size_t>(e.type)<std::size(Names),"Invalid UI element type");
            Require(!e.name.empty() && e.name.size()<=255 && e.text.size()<=4095,"Invalid UI name or text length");
            Require(std::isfinite(e.x)&&std::isfinite(e.y)&&std::abs(e.x)<=1000000&&std::abs(e.y)<=1000000,"Invalid UI position");
            Require(std::isfinite(e.width)&&std::isfinite(e.height)&&e.width>=1&&e.height>=1&&e.width<=16384&&e.height<=16384,"Invalid UI size");
            Require(std::isfinite(e.fontSize)&&e.fontSize>=1&&e.fontSize<=512,"Invalid UI font size");
            for(const auto& color:{e.color,e.textColor})
                for(float c:color) Require(std::isfinite(c)&&c>=0&&c<=1,"Invalid UI color");
            for(const auto* path:{&e.imagePath,&e.fillTexturePath,&e.handleTexturePath})
                Require(path->empty()||IsUIImagePath(*path),"Invalid UI image path");
            Require(e.fontPath.empty()||IsUIFontPath(e.fontPath),"Invalid UI font path");
            Require(e.customType.size()<=255&&e.customData.size()<=16384,"Invalid custom UI object settings");
            Require(e.customProperties.size()<=256,"Too many custom UI properties");
            for(const auto& [name,value]:e.customProperties)
            {
                Require(!name.empty()&&name.size()<=255,"Invalid custom UI property name");
                if(const auto* number=std::get_if<float>(&value))Require(std::isfinite(*number),"Invalid custom UI number");
                if(const auto* str=std::get_if<std::string>(&value))Require(str->size()<=16384,"Custom UI string too long");
            }
            Require(std::isfinite(e.normalReturnDuration)&&e.normalReturnDuration>=0&&e.normalReturnDuration<=10,"Invalid button return duration");
            for(const auto* style:{&e.normal,&e.highlighted,&e.pressed})
            {
                Require(static_cast<size_t>(style->transition)<std::size(Transitions),"Invalid button transition");
                for(const auto& color:{style->color,style->textColor})
                    for(float c:color) Require(std::isfinite(c)&&c>=0&&c<=1,"Invalid button color");
                Require(style->spritePath.empty()||IsUIImagePath(style->spritePath),"Invalid button sprite");
                Require(std::isfinite(style->scale)&&style->scale>=.1f&&style->scale<=3,"Invalid button scale");
                Require(std::isfinite(style->duration)&&style->duration>=0&&style->duration<=10,"Invalid button duration");
                Require(style->frames.size()<=128&&std::isfinite(style->framesPerSecond)&&style->framesPerSecond>=1&&style->framesPerSecond<=120,"Invalid button sprite animation");
                for(const auto& frame:style->frames)Require(frame.empty()||IsUIImagePath(frame),"Invalid button animation sprite");
            }
            Require(std::isfinite(e.minimum)&&std::isfinite(e.maximum)&&std::isfinite(e.value)&&
                e.maximum>e.minimum&&e.value>=e.minimum&&e.value<=e.maximum,"Invalid UI value range");
            Require(!e.options.empty()&&e.options.size()<=256&&e.selected>=0&&size_t(e.selected)<e.options.size(),"Invalid UI dropdown selection");
            for(const auto& option:e.options) Require(option.size()<=255,"UI option is too long");
        }
    }

    void UIAsset::Save(const std::filesystem::path& path) const
    {
        Validate();
        Json root={{"version",3},{"width",width},{"height",height},{"elements",Json::array()}};
        for(const auto& e:elements)
        {
            if(e.type==UIElementType::Custom)
            {
                Json properties=Json::object();
                for(const auto& [name,value]:e.customProperties)
                    std::visit([&](const auto& v){properties[name]=v;},value);
                Json entry={{"id",e.id},{"type","Custom"},{"name",e.name},{"visible",e.visible},
                    {"x",e.x},{"y",e.y},{"width",e.width},{"height",e.height},{"custom_type",e.customType},
                    {"custom_properties",std::move(properties)}};
                if(!e.customData.empty())entry["custom_data"]=e.customData;
                root["elements"].push_back(std::move(entry));
                continue;
            }
            root["elements"].push_back({{"id",e.id},{"type",UIElementTypeName(e.type)},{"name",e.name},
                {"text",e.text},{"x",e.x},{"y",e.y},{"width",e.width},{"height",e.height},
                {"font_size",e.fontSize},{"color",e.color},{"text_color",e.textColor},{"visible",e.visible},
                {"image_path",e.imagePath},{"fill_texture",e.fillTexturePath},{"handle_texture",e.handleTexturePath},
                {"font_path",e.fontPath},
                {"normal",EncodeStyle(e.normal)},{"highlighted",EncodeStyle(e.highlighted)},{"pressed",EncodeStyle(e.pressed)},
                {"normal_return_duration",e.normalReturnDuration},{"minimum",e.minimum},{"maximum",e.maximum},{"value",e.value},
                {"options",e.options},{"selected",e.selected},{"checked",e.checked}});
        }
        auto temp=path; temp+=L".tmp";
        std::ofstream file(temp,std::ios::binary|std::ios::trunc);
        file << root.dump(2) << '\n'; file.close();
        if(!file) throw std::runtime_error("Cannot write UI asset");
#ifdef _WIN32
        if(!MoveFileExW(temp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))
            throw std::runtime_error("Cannot replace UI asset");
#else
        std::filesystem::rename(temp,path);
#endif
    }

    UIAsset UIAsset::Load(const std::filesystem::path& path)
    {
        Json root;
        if(auto packed=CrashOut::AssetPack::ReadText(path))
        {
            root=Json::parse(*packed);
        }
        else
        {
            std::ifstream file(path,std::ios::binary);
            if(!file) throw std::runtime_error("Cannot open UI asset");
            file>>root;
        }
        const int version=root.at("version").get<int>();
        Require(version==1||version==2||version==3,"Unsupported UI asset version");
        UIAsset asset;
        asset.width=root.at("width").get<int>(); asset.height=root.at("height").get<int>();
        const auto& elements=root.at("elements");
        Require(elements.is_array()&&elements.size()<=10000,"Invalid UI elements");
        for(const auto& j:elements)
        {
            UIElement e;
            e.id=j.at("id").get<uint32_t>(); e.type=ParseType(j.at("type").get<std::string>());
            e.name=j.at("name").get<std::string>(); e.text=j.value("text",e.text);
            e.x=j.at("x").get<float>(); e.y=j.at("y").get<float>();
            e.width=j.at("width").get<float>(); e.height=j.at("height").get<float>();
            e.fontSize=j.value("font_size",e.fontSize); e.color=j.value("color",e.color);
            e.textColor=j.value("text_color",e.textColor); e.visible=j.value("visible",e.visible);
            e.imagePath=j.value("image_path",e.imagePath);
            DefaultButtonStyles(e);
            e.fillTexturePath=j.value("fill_texture",e.fillTexturePath);
            e.handleTexturePath=j.value("handle_texture",e.handleTexturePath);
            e.fontPath=j.value("font_path",e.fontPath);
            e.customType=j.value("custom_type",e.customType);
            e.customData=j.value("custom_data",e.customData);
            // Older custom elements may have a base widget; intentionally
            // ignore it now. Their layout and legacy data remain intact.
            if(e.type==UIElementType::Custom)
            {
                e.text.clear();e.color={0,0,0,0};e.textColor={1,1,1,1};e.fontSize=24;
                e.imagePath.clear();e.fillTexturePath.clear();e.handleTexturePath.clear();e.fontPath.clear();
                e.customHitTarget=false;
                if(j.contains("custom_properties"))
                {
                    const auto& properties=j.at("custom_properties");
                    Require(properties.is_object()&&properties.size()<=256,"Invalid custom properties");
                    for(auto it=properties.begin();it!=properties.end();++it)
                    {
                        const auto& value=it.value();
                        if(value.is_boolean())e.customProperties.emplace(it.key(),value.get<bool>());
                        else if(value.is_number_unsigned())
                        {
                            const auto number=value.get<uint64_t>();
                            Require(number<=static_cast<uint64_t>((std::numeric_limits<int>::max)()),"Custom integer out of range");
                            e.customProperties.emplace(it.key(),static_cast<int>(number));
                        }
                        else if(value.is_number_integer())
                        {
                            const auto number=value.get<int64_t>();
                            Require(number>=(std::numeric_limits<int>::min)()&&number<=(std::numeric_limits<int>::max)(),"Custom integer out of range");
                            e.customProperties.emplace(it.key(),static_cast<int>(number));
                        }
                        else if(value.is_number_float())e.customProperties.emplace(it.key(),value.get<float>());
                        else if(value.is_string())e.customProperties.emplace(it.key(),value.get<std::string>());
                        else throw std::runtime_error("Unsupported custom UI property value");
                    }
                }
                // Do not load old built-in visual/default values into custom objects.
                asset.elements.push_back(std::move(e));
                continue;
            }
            if(j.contains("normal")) e.normal=DecodeStyle(j.at("normal"),e.normal);
            if(j.contains("highlighted")) e.highlighted=DecodeStyle(j.at("highlighted"),e.highlighted);
            if(j.contains("pressed")) e.pressed=DecodeStyle(j.at("pressed"),e.pressed);
            e.normalReturnDuration=j.value("normal_return_duration",e.normalReturnDuration);
            e.minimum=j.value("minimum",e.minimum); e.maximum=j.value("maximum",e.maximum);
            e.value=j.value("value",e.value); e.options=j.value("options",e.options);
            e.selected=j.value("selected",e.selected); e.checked=j.value("checked",e.checked);
            asset.elements.push_back(std::move(e));
        }
        asset.Validate();
        return asset;
    }
    UIVisual ButtonVisual(const UIElement& e,UIButtonState state)
    {
        UIVisual out{e.color,e.textColor,e.imagePath,1};
        const auto& style=state==UIButtonState::Normal?e.normal:state==UIButtonState::Highlighted?e.highlighted:e.pressed;
        switch(style.transition)
        {
        case UIButtonTransition::Color:
        {
            out.color=style.color;
            break;
        }
        case UIButtonTransition::Sprite:
        {
            if(!style.spritePath.empty())
            {
                out.spritePath=style.spritePath;
            }
            break;
        }
        case UIButtonTransition::TextColor:
        {
            out.textColor=style.textColor;
            break;
        }
        case UIButtonTransition::Animation:
        {
            out.color=style.color;
            out.textColor=style.textColor;
            out.scale=style.scale;
            if(!style.spritePath.empty())
            {
                out.spritePath=style.spritePath;
            }
            if(!style.frames.empty()&&!style.frames.front().empty())
            {
                out.spritePath=style.frames.front();
            }
            break;
        }
        default:
        {
            break;
        }
        }
        return out;
    }

    UIVisual UpdateButtonVisual(UIElement& e,UIButtonState state,float dt)
    {
        auto target=ButtonVisual(e,state);
        auto& r=e.buttonRuntime;
        const auto& style=state==UIButtonState::Normal?e.normal:state==UIButtonState::Highlighted?e.highlighted:e.pressed;
        if(!r.initialized)
        {
            r.current=r.from=r.target=UIVisual{e.color,e.textColor,e.imagePath,1};
            r.initialized=true;r.state=UIButtonState::Normal;
        }
        if(state!=r.state || target!=r.target)
        {
            const bool previousAnimated=(r.state==UIButtonState::Normal&&e.normal.transition==UIButtonTransition::Animation)||
                (r.state==UIButtonState::Highlighted&&e.highlighted.transition==UIButtonTransition::Animation)||
                (r.state==UIButtonState::Pressed&&e.pressed.transition==UIButtonTransition::Animation);
            r.duration=style.transition==UIButtonTransition::Animation?style.duration:
                previousAnimated&&state==UIButtonState::Normal?e.normalReturnDuration:0.f;
            r.from=r.current;r.target=target;r.elapsed=0;r.stateElapsed=0;r.state=state;
        }
        dt=std::isfinite(dt)?(std::max)(0.f,dt):0.f;
        r.elapsed=(std::min)(r.duration,r.elapsed+dt);
        r.stateElapsed+=dt;
        if(style.transition==UIButtonTransition::Animation&&!style.frames.empty()&&style.framesPerSecond>0)
        {
            const float length=float(style.frames.size())/style.framesPerSecond;
            r.stateElapsed=style.loopFrames?std::fmod(r.stateElapsed,length):(std::min)(r.stateElapsed,length);
        }
        const float k=r.duration>0?std::clamp(r.elapsed/r.duration,0.f,1.f):1.f;
        const float t=k*k*(3.f-2.f*k);
        r.current=r.target;
        for(int i=0;i<4;++i)
        {
            r.current.color[i]=r.from.color[i]+(r.target.color[i]-r.from.color[i])*t;
            r.current.textColor[i]=r.from.textColor[i]+(r.target.textColor[i]-r.from.textColor[i])*t;
        }
        r.current.scale=r.from.scale+(r.target.scale-r.from.scale)*t;
        if(style.transition==UIButtonTransition::Animation&&!style.frames.empty()&&style.framesPerSecond>0)
        {
            const size_t frame=(std::min)(style.frames.size()-1,static_cast<size_t>(r.stateElapsed*style.framesPerSecond));
            if(!style.frames[frame].empty())r.current.spritePath=style.frames[frame];
        }
        return r.current;
    }

    UISnapResult SnapUIRect(const UIAsset& asset,uint32_t id,float x,float y,
        float width,float height,float tolerance,bool resize)
    {
        UISnapResult result{x,y,width,height};
        if(!(tolerance>0)) return result;
        float bestX=tolerance,bestY=tolerance,deltaX=0,deltaY=0;
        const float movingX[]={x,x+width*.5f,x+width};
        const float movingY[]={y,y+height*.5f,y+height};
        for(const auto& other:asset.elements)
        {
            if(other.id==id||!other.visible)continue;
            const float targetsX[]={other.x,other.x+other.width*.5f,other.x+other.width};
            const float targetsY[]={other.y,other.y+other.height*.5f,other.y+other.height};
            for(int i=resize?2:0;i<3;++i)
            {
                for(float target:targetsX)
                {
                    float d=target-movingX[i];
                    if(std::abs(d)<=bestX&&(!resize||width+d>=1.f))
                    {bestX=std::abs(d);deltaX=d;result.snappedX=true;result.guideX=target;}
                }
                for(float target:targetsY)
                {
                    float d=target-movingY[i];
                    if(std::abs(d)<=bestY&&(!resize||height+d>=1.f))
                    {bestY=std::abs(d);deltaY=d;result.snappedY=true;result.guideY=target;}
                }
            }
        }
        if(resize){result.width+=deltaX;result.height+=deltaY;}
        else{result.x+=deltaX;result.y+=deltaY;}
        return result;
    }

}
