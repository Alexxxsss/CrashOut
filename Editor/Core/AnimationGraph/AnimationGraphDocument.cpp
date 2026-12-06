#include "AnimationGraphDocument.h"
#include "External/nlohmann/json.hpp"
#include <algorithm>
#include <cmath>
#include <cctype>
#include <stdexcept>
#include <unordered_set>

namespace GraphEditor
{
    namespace
    {
        using Json=nlohmann::json;
        void Require(bool ok,const std::string& message) { if(!ok) throw std::runtime_error(message); }
        float Number(const Json& v)
        {
            Require(v.is_number(),"Expected a number");
            auto f=v.get<float>();
            Require(std::isfinite(f),"Numbers must be finite");
            return f;
        }
        float NumberOr(const Json& j,const char* key,float fallback)
        { return j.contains(key)?Number(j.at(key)):fallback; }
        Point ReadPoint(const Json& j,Point fallback)
        {
            if(!j.is_array() || j.size()!=2) return fallback;
            auto p=Point{Number(j[0]),Number(j[1])};
            return {std::clamp(p.x,-100000.f,100000.f),std::clamp(p.y,-100000.f,100000.f)};
        }
        Clip ReadClip(const Json& j)
        {
            Clip c;
            c.file=j.value("file",std::string{});
            c.index=j.value("clip",0);
            c.threshold=NumberOr(j,"threshold",0);
            return c;
        }
        Json WriteClip(const Clip& c,bool threshold)
        {
            Json j={{"clip",c.index}};
            if(!c.file.empty()) j["file"]=c.file;
            if(threshold) j["threshold"]=c.threshold;
            return j;
        }
        void ValidateClip(const Clip& c)
        {
            Require(c.index>=0,"Clip indexes must be zero or greater");
            Require(std::isfinite(c.threshold) && std::isfinite(c.thresholdY),"Invalid blend position");
            if(c.file.empty()) return;
            auto path=std::filesystem::u8path(c.file).lexically_normal();
            Require(!path.empty() && !path.has_root_path() && *path.begin()=="Assets","Clip path must begin with Assets/");
            for(const auto& part:path) Require(part!="..","Clip path escapes Assets");
            auto ext=path.extension().string();
            std::transform(ext.begin(),ext.end(),ext.begin(),[](unsigned char c){return char(std::tolower(c));});
            Require(ext==".fbx","Clip must refer to an FBX file");
        }
        bool ValidName(const std::string& name)
        {
            return !name.empty() && name!="*" && name.find("##")==std::string::npos &&
                std::none_of(name.begin(),name.end(),[](unsigned char c){return c<32;}) &&
                name.find_first_not_of(' ')!=std::string::npos;
        }
    }
    Document Document::Parse(const std::string& text)
    {
        auto j=Json::parse(text);
        Require(j.is_object() && j.at("version")==1,"Unsupported animation graph version");
        Document d;
        d.initial=j.at("initial").get<std::string>();
        auto editor=j.value("editor",Json::object());
        Require(editor.is_object(),"Invalid graph editor metadata");
        auto positions=editor.value("positions",Json::object());
        auto types=editor.value("parameter_types",Json::object());
        Require(positions.is_object() && types.is_object(),"Invalid graph editor metadata");
        if(editor.contains("any_position")) d.anyPosition=ReadPoint(editor.at("any_position"),d.anyPosition);
        auto params=j.value("parameters",Json::object());
        Require(params.is_object(),"Parameters must be an object");
        for(auto it=params.begin();it!=params.end();++it)
            d.parameters.push_back({it.key(),Number(it.value()),types.value(it.key(),std::string{})=="bool"});
        Require(j.at("states").is_array(),"States must be an array");
        for(const auto& v:j.at("states"))
        {
            State s;
            s.name=v.at("name").get<std::string>();
            auto index=d.states.size();
            s.position={260.f+float(index%3)*235.f,30.f+float(index/3)*150.f};
            if(positions.contains(s.name)) s.position=ReadPoint(positions.at(s.name),s.position);
            s.loop=v.value("loop",true);
            s.speed=NumberOr(v,"speed",1);
            s.clips.clear();
            if(v.contains("blend2d"))
            {
                Require(!v.contains("blend"),"State cannot have both 1D and 2D blend trees");
                s.blend=s.blend2D=true;
                const auto& b=v.at("blend2d");
                s.blendParameter=b.at("parameter_x").get<std::string>();
                s.blendParameterY=b.at("parameter_y").get<std::string>();
                Require(b.at("children").is_array(),"Blend children must be an array");
                for(const auto& c:b.at("children"))
                {
                    auto clip=ReadClip(c);
                    clip.threshold=Number(c.at("x"));
                    clip.thresholdY=Number(c.at("y"));
                    s.clips.push_back(std::move(clip));
                }
            }
            else if(v.contains("blend"))
            {
                s.blend=true;
                const auto& b=v.at("blend");
                s.blendParameter=b.at("parameter").get<std::string>();
                Require(b.at("children").is_array(),"Blend children must be an array");
                for(const auto& c:b.at("children")) s.clips.push_back(ReadClip(c));
            }
            else s.clips.push_back(ReadClip(v));
            d.states.push_back(std::move(s));
        }
        auto links=j.value("transitions",Json::array());
        Require(links.is_array(),"Transitions must be an array");
        for(const auto& v:links)
        {
            Transition t;
            t.from=v.at("from").get<std::string>(); t.to=v.at("to").get<std::string>();
            t.duration=NumberOr(v,"duration",.15f); t.exitTime=NumberOr(v,"exit_time",-1);
            auto conditions=v.value("conditions",Json::array());
            Require(conditions.is_array(),"Conditions must be an array");
            for(const auto& c:conditions)
                t.conditions.push_back({c.at("parameter").get<std::string>(),c.at("op").get<std::string>(),Number(c.at("value"))});
            d.transitions.push_back(std::move(t));
        }
        // Allow opening incomplete drafts to repair them. Only require a usable
        // structural representation; semantic validation is run on Save.
        Require(d.states.size()<=500 && d.transitions.size()<=5000 && d.parameters.size()<=500,"Graph exceeds editor limits");
        for(auto& s:d.states)
        {
            Require(s.clips.size()<=500,"Too many blend children");
            if(s.clips.empty()) s.clips.push_back({});
        }
        return d;
    }
    std::string Document::Serialize() const
    {
        Validate();
        Json j={{"version",1},{"initial",initial},{"parameters",Json::object()},
            {"states",Json::array()},{"transitions",Json::array()}};
        Json editor={{"positions",Json::object()},{"parameter_types",Json::object()},
            {"any_position",Json::array({anyPosition.x,anyPosition.y})}};
        for(const auto& p:parameters)
        {
            j["parameters"][p.name]=p.value;
            editor["parameter_types"][p.name]=p.boolean?"bool":"float";
        }
        for(const auto& s:states)
        {
            Json state={{"name",s.name},{"speed",s.speed},{"loop",s.loop}};
            if(s.blend2D)
            {
                Json children=Json::array();
                for(const auto& c:s.clips)
                {
                    auto item=WriteClip(c,false);
                    item["x"]=c.threshold;item["y"]=c.thresholdY;
                    children.push_back(std::move(item));
                }
                state["blend2d"]={{"parameter_x",s.blendParameter},{"parameter_y",s.blendParameterY},{"children",children}};
            }
            else if(s.blend)
            {
                Json children=Json::array();
                for(const auto& c:s.clips) children.push_back(WriteClip(c,true));
                state["blend"]={{"parameter",s.blendParameter},{"children",children}};
            }
            else state.update(WriteClip(s.clips.front(),false));
            j["states"].push_back(state);
            editor["positions"][s.name]=Json::array({s.position.x,s.position.y});
        }
        for(const auto& t:transitions)
        {
            Json conditions=Json::array();
            for(const auto& c:t.conditions)
                conditions.push_back({{"parameter",c.parameter},{"op",c.op},{"value",c.value}});
            Json item={{"from",t.from},{"to",t.to},{"duration",t.duration},{"conditions",conditions}};
            if(t.exitTime>=0) item["exit_time"]=t.exitTime;
            j["transitions"].push_back(item);
        }
        j["editor"]=std::move(editor);
        return j.dump(2)+'\n';
    }
    int Document::FindState(const std::string& name) const
    {
        for(size_t i=0;i<states.size();++i) if(states[i].name==name) return int(i);
        return -1;
    }
    int Document::FindParameter(const std::string& name) const
    {
        for(size_t i=0;i<parameters.size();++i) if(parameters[i].name==name) return int(i);
        return -1;
    }
    void Document::Validate() const
    {
        Require(!states.empty() && FindState(initial)>=0,"Choose a valid entry state");
        auto validPoint=[](Point p){return std::isfinite(p.x) && std::isfinite(p.y);};
        Require(validPoint(anyPosition),"Invalid Any State position");
        std::unordered_set<std::string> names;
        for(const auto& p:parameters)
        {
            Require(ValidName(p.name) && names.insert(p.name).second,"Invalid or duplicate parameter: "+p.name);
            Require(std::isfinite(p.value),"Invalid parameter default");
            if(p.boolean) Require(p.value==0 || p.value==1,"Boolean parameters must be 0 or 1");
        }
        names.clear();
        for(const auto& s:states)
        {
            Require(ValidName(s.name) && names.insert(s.name).second,"Invalid or duplicate state: "+s.name);
            Require(validPoint(s.position) && std::isfinite(s.speed) && s.speed>=0,"Invalid state speed/position: "+s.name);
            Require(!s.clips.empty() && (s.blend || s.clips.size()==1) && (!s.blend2D || s.blend),"Invalid clips: "+s.name);
            if(s.blend)
            {
                Require(FindParameter(s.blendParameter)>=0,"Select a blend parameter for "+s.name);
                if(s.blend2D)
                {
                    Require(s.blendParameter!=s.blendParameterY && FindParameter(s.blendParameterY)>=0,
                        "Select two distinct blend parameters for "+s.name);
                    for(size_t i=0;i<s.clips.size();++i)
                        for(size_t j=0;j<i;++j)
                            Require(s.clips[i].threshold!=s.clips[j].threshold || s.clips[i].thresholdY!=s.clips[j].thresholdY,
                                "Duplicate 2D motion coordinates: "+s.name);
                }
                else for(size_t i=1;i<s.clips.size();++i)
                    Require(s.clips[i-1].threshold<s.clips[i].threshold,"Blend thresholds must increase: "+s.name);
            }
            for(const auto& clip:s.clips) ValidateClip(clip);
        }
        for(const auto& t:transitions)
        {
            Require((t.from=="*" || FindState(t.from)>=0) && FindState(t.to)>=0 && t.from!=t.to,"Invalid transition endpoints");
            Require(std::isfinite(t.duration) && t.duration>=0 && std::isfinite(t.exitTime) && t.exitTime>=-1,"Invalid transition timing");
            for(const auto& c:t.conditions)
            {
                Require(FindParameter(c.parameter)>=0 && std::isfinite(c.value),"Invalid transition condition parameter");
                Require(c.op==">" || c.op=="<" || c.op==">=" || c.op=="<=" || c.op=="==" || c.op=="!=","Invalid comparison operator");
            }
        }
    }
    int Document::AddParameter(bool boolean)
    {
        Require(parameters.size()<500,"Parameter limit reached");
        std::string base=boolean?"Bool":"Float", name=base;
        for(int i=1;FindParameter(name)>=0;++i) name=base+" "+std::to_string(i);
        parameters.push_back({name,0,boolean});
        return int(parameters.size()-1);
    }
    int Document::AddState(Point position,int dimensions)
    {
        Require(states.size()<500,"State limit reached");
        State s; s.position=position;
        std::string base=dimensions==2?"2D Blend Tree":dimensions==1?"Blend Tree":"State"; s.name=base;
        for(int i=1;FindState(s.name)>=0;++i) s.name=base+" "+std::to_string(i);
        states.push_back(std::move(s));
        try {SetBlendDimensions(states.size()-1,dimensions);}
        catch(...) {states.pop_back();throw;}
        if(states.size()==1 || FindState(initial)<0) initial=states.back().name;
        return int(states.size()-1);
    }
    void Document::SetBlendDimensions(size_t index,int dimensions)
    {
        Require(dimensions>=0 && dimensions<=2,"Invalid blend tree dimension");
        auto& s=states.at(index);
        const int old=s.blend2D?2:s.blend?1:0;
        if(old==dimensions) return;
        if(dimensions==0)
        {
            s.blend=s.blend2D=false;s.blendParameter.clear();s.blendParameterY.clear();
            s.clips.resize(1);
            return;
        }
        // Reuse sensible float axes; create any missing ones.
        if(dimensions==2)
        {
            std::vector<std::string> axes;
            if(int i=FindParameter(s.blendParameter);i>=0 && !parameters[i].boolean)
                axes.push_back(s.blendParameter);
            if(int i=FindParameter(s.blendParameterY);i>=0 && !parameters[i].boolean &&
                s.blendParameterY!=s.blendParameter) axes.push_back(s.blendParameterY);
            for(const auto& p:parameters)
                if(axes.size()<2 && !p.boolean && std::find(axes.begin(),axes.end(),p.name)==axes.end())
                    axes.push_back(p.name);
            Require(parameters.size()+2-axes.size()<=500,"Parameter limit reached");
            while(axes.size()<2)
            {
                auto i=AddParameter(false);
                std::string base=axes.empty()?"Blend X":"Blend Y",name=base;
                for(int n=1;FindParameter(name)>=0;++n) name=base+" "+std::to_string(n);
                RenameParameter(i,name);
                axes.push_back(parameters[i].name);
            }
            s.blendParameter=axes[0];s.blendParameterY=axes[1];
            if(old==0)
            {
                // A five-point directional locomotion layout, initially using
                // the current clip. The user can assign a motion to each point.
                const auto motion=s.clips.front();
                s.clips={motion,motion,motion,motion,motion};
                s.clips[0].threshold=0;s.clips[0].thresholdY=0;
                s.clips[1].threshold=-1;s.clips[1].thresholdY=0;
                s.clips[2].threshold=1;s.clips[2].thresholdY=0;
                s.clips[3].threshold=0;s.clips[3].thresholdY=-1;
                s.clips[4].threshold=0;s.clips[4].thresholdY=1;
            }
            else
            {
                for(auto& c:s.clips) c.thresholdY=0;
                if(s.clips.size()<500)
                {
                    auto extra=s.clips.front();extra.thresholdY=1;
                    s.clips.push_back(std::move(extra));
                }
            }
        }
        else
        {
            if(parameters.empty()) AddParameter(false);
            if(FindParameter(s.blendParameter)<0) s.blendParameter=parameters.front().name;
            s.blendParameterY.clear();
            if(old==0)
            {
                s.clips.front().threshold=0;
                auto next=s.clips.front();next.threshold=1;
                s.clips.push_back(std::move(next));
            }
            else
               std::stable_sort(s.clips.begin(),s.clips.end(),[](const auto& a,const auto& b){return a.threshold<b.threshold;});
        }
        s.blend=true;s.blend2D=dimensions==2;
    }
    void Document::RenameState(size_t index,const std::string& name)
    {
        auto& s=states.at(index);
        if(s.name==name) return;
        Require(ValidName(name) && FindState(name)<0,"State name is empty, reserved or already used");
        for(auto& t:transitions)
        {
            if(t.from==s.name) t.from=name;
            if(t.to==s.name) t.to=name;
        }
        if(initial==s.name) initial=name;
        s.name=name;
    }
    void Document::RenameParameter(size_t index,const std::string& name)
    {
        auto& p=parameters.at(index);
        if(p.name==name) return;
        Require(ValidName(name) && FindParameter(name)<0,"Parameter name is empty, reserved or already used");
        for(auto& s:states)
        {
            if(s.blendParameter==p.name) s.blendParameter=name;
            if(s.blendParameterY==p.name) s.blendParameterY=name;
        }
        for(auto& t:transitions) for(auto& c:t.conditions) if(c.parameter==p.name) c.parameter=name;
        p.name=name;
    }
    void Document::DeleteState(size_t index)
    {
        Require(states.size()>1,"Keep at least one state");
        auto name=states.at(index).name;
        transitions.erase(std::remove_if(transitions.begin(),transitions.end(),[&](const auto& t){return t.from==name || t.to==name;}),transitions.end());
        states.erase(states.begin()+index);
        if(initial==name) initial=states.front().name;
    }
    void Document::DeleteParameter(size_t index)
    {
        const auto name=parameters.at(index).name;
        for(const auto& s:states) Require(!s.blend || (s.blendParameter!=name && (!s.blend2D || s.blendParameterY!=name)),"Parameter is used by blend tree "+s.name);
        for(const auto& t:transitions) for(const auto& c:t.conditions)
            Require(c.parameter!=name,"Parameter is used by a transition condition");
        parameters.erase(parameters.begin()+index);
    }
    int Document::AddTransition(const std::string& from,const std::string& to)
    {
        Require(transitions.size()<5000,"Transition limit reached");
        Require((from=="*" || FindState(from)>=0) && FindState(to)>=0 && from!=to,"Choose two different states");
        transitions.push_back({from,to,.15f,-1,{}});
        return int(transitions.size()-1);
    }
}
