#include "Animation.h"
#include "Core/AssetPack.h"
#include "BlendSpace2D.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <fstream>
#include <unordered_set>
#include <utility>
#include <External/nlohmann/json.hpp>

using namespace DirectX;
namespace CrashOut
{
    XMMATRIX BoneTransform::Matrix() const
    {
        return XMMatrixScalingFromVector(XMLoadFloat3(&scale)) *
            XMMatrixRotationQuaternion(XMLoadFloat4(&rotation)) *
            XMMatrixTranslationFromVector(XMLoadFloat3(&translation));
    }
    Pose Skeleton::RestPose() const
    {
        Pose result;
        result.reserve(nodes.size());
        for (const auto& n : nodes) result.push_back(n.rest);
        return result;
    }
    std::vector<XMFLOAT4X4> Skeleton::GlobalMatrices(const Pose& pose) const
    {
        if (pose.size() != nodes.size()) throw std::invalid_argument("Pose/skeleton mismatch");
        std::vector<XMFLOAT4X4> globals(nodes.size());
        for (size_t i=0; i<nodes.size(); ++i)
        {
            auto local = pose[i].Matrix();
            int parent = nodes[i].parent;
            if (parent >= 0)
            {
                if (static_cast<size_t>(parent) >= i) throw std::runtime_error("Invalid skeleton parent");
                local = local * XMLoadFloat4x4(&globals[parent]);
            }
            XMStoreFloat4x4(&globals[i],local);
        }
        return globals;
    }
    std::string AnimationBoneName(const std::string& name)
    {
        auto pos = name.find_last_of(':');
        return pos == std::string::npos ? name : name.substr(pos+1);
    }
    namespace
    {
        XMFLOAT3 Lerp(const XMFLOAT3& a,const XMFLOAT3& b,float t)
        {
            XMFLOAT3 r; XMStoreFloat3(&r,XMVectorLerp(XMLoadFloat3(&a),XMLoadFloat3(&b),t)); return r;
        }
        XMFLOAT4 Slerp(const XMFLOAT4& a,const XMFLOAT4& b,float t)
        {
            XMFLOAT4 r;
            XMStoreFloat4(&r,XMQuaternionNormalize(XMQuaternionSlerp(XMLoadFloat4(&a),XMLoadFloat4(&b),t)));
            return r;
        }
        template<class T,class Interpolate>
        T SampleKeys(const std::vector<Key<T>>& keys,double t,const T& fallback,Interpolate interpolate)
        {
            if (keys.empty()) return fallback;
            if (t <= keys.front().time) return keys.front().value;
            if (t >= keys.back().time) return keys.back().value;
            auto b = std::upper_bound(keys.begin(),keys.end(),t,[](double v,const Key<T>& k){return v<k.time;});
            auto a = b-1;
            return interpolate(a->value,b->value,static_cast<float>((t-a->time)/(b->time-a->time)));
        }
    }
    Pose AnimationClip::Sample(const Skeleton& skeleton,double seconds) const
    {
        auto pose = skeleton.RestPose();
        for (size_t i=0;i<pose.size();++i)
        {
            auto match=tracks.find(AnimationBoneName(skeleton.nodes[i].name));
            if (match==tracks.end()) continue;
            const auto& t=match->second;
            auto& p=pose[i];
            p.translation=SampleKeys(t.translations,seconds,p.translation,Lerp);
            p.scale=SampleKeys(t.scales,seconds,p.scale,Lerp);
            p.rotation=SampleKeys(t.rotations,seconds,p.rotation,Slerp);
        }
        return pose;
    }
    Pose BlendPoses(const Pose& a,const Pose& b,float alpha)
    {
        if(a.size()!=b.size()) throw std::invalid_argument("Cannot blend different skeletons");
        alpha=(std::clamp)(alpha,0.f,1.f);
        Pose out(a.size());
        for(size_t i=0;i<a.size();++i)
            out[i]={Lerp(a[i].translation,b[i].translation,alpha),
                Slerp(a[i].rotation,b[i].rotation,alpha),Lerp(a[i].scale,b[i].scale,alpha)};
        return out;
    }
    namespace
    {
        using Json=nlohmann::json;
        const AnimationState* Find(const AnimationGraph& g,const std::string& name)
        {
            for(const auto& s:g.states) if(s.name==name) return &s;
            return nullptr;
        }
        void Require(bool valid,const char* message)
        {
            if(!valid) throw std::runtime_error(message);
        }
        AnimationComparison Comparison(const std::string& op)
        {
            if(op==">") return AnimationComparison::Greater;
            if(op=="<") return AnimationComparison::Less;
            if(op==">=") return AnimationComparison::GreaterEqual;
            if(op=="<=") return AnimationComparison::LessEqual;
            if(op=="==") return AnimationComparison::Equal;
            if(op=="!=") return AnimationComparison::NotEqual;
            throw std::runtime_error("Unknown animation condition operator: "+op);
        }
        bool Compare(float a,AnimationComparison op,float b)
        {
            switch(op)
            {
            case AnimationComparison::Greater:
            {
                return a>b;
            }
            case AnimationComparison::Less:
            {
                return a<b;
            }
            case AnimationComparison::GreaterEqual:
            {
                return a>=b;
            }
            case AnimationComparison::LessEqual:
            {
                return a<=b;
            }
            case AnimationComparison::Equal:
            {
                return a==b;
            }
            case AnimationComparison::NotEqual:
            {
                return a!=b;
            }
            }
            return false;
        }
        const AnimationClip* Clip(const BlendChild& c,const std::vector<AnimationClip>& embedded)
        {
            return c.externalClip ? c.externalClip.get() :
                (c.clipIndex<embedded.size()? &embedded[c.clipIndex]:nullptr);
        }
        struct Motion
        {
            const AnimationClip* a=nullptr;
            const AnimationClip* b=nullptr;
            float alpha=0;
            std::vector<std::pair<const AnimationClip*,double>> weighted;
            double Duration() const
            {
                if(!weighted.empty())
                {
                    double duration=0;
                    for(const auto& [clip,weight]:weighted)
                        if(clip) duration+=clip->duration*weight;
                    return duration;
                }
                double x=a?a->duration:0, y=b?b->duration:x;
                return x+(y-x)*alpha;
            }
            Pose Sample(const Skeleton& s,double phase,bool loop) const
            {
                double p=loop?phase-std::floor(phase):(std::clamp)(phase,0.0,1.0);
                if(!weighted.empty())
                {
                    Pose result;
                    double total=0;
                    for(const auto& [clip,weight]:weighted)
                    {
                        if(weight<=0) continue;
                        auto next=clip?clip->Sample(s,p*clip->duration):s.RestPose();
                        if(total==0) result=std::move(next);
                        else result=BlendPoses(result,next,float(weight/(total+weight)));
                        total+=weight;
                    }
                    return total>0?result:s.RestPose();
                }
                auto first=a?a->Sample(s,p*a->duration):s.RestPose();
                if (!b || alpha<=0) return first;
                return BlendPoses(first,b->Sample(s,p*b->duration),alpha);
            }
        };
        Motion GetMotion(const AnimationState& s,const std::vector<AnimationClip>& clips,float value,float valueY)
        {
            const auto& children=s.children;
            if(children.empty()) return {};
            if(!s.blendParameterY.empty())
            {
                std::vector<BlendPoint2D> samples;
                samples.reserve(children.size());
                for(const auto& child:children) samples.push_back({child.threshold,child.thresholdY});
                auto weights=BlendWeights2D(samples,value,valueY);
                Motion result;
                for(size_t i=0;i<children.size();++i)
                    if(weights[i]>0) result.weighted.emplace_back(Clip(children[i],clips),weights[i]);
                return result;
            }
            auto it=std::upper_bound(children.begin(),children.end(),value,
                [](float a,const BlendChild& b){return a<b.threshold;});
            if(it==children.begin()) return {Clip(*it,clips)};
            if(it==children.end()) return {Clip(children.back(),clips)};
            auto a=it-1;
            return {Clip(*a,clips),Clip(*it,clips),
                (value-a->threshold)/(it->threshold-a->threshold)};
        }
    }
    void AnimationGraph::Validate() const
    {
        Require(!states.empty() && Find(*this,initialState),"Invalid animation initial state");
        for(const auto& [name,value]:parameters)
            Require(!name.empty() && std::isfinite(value),"Invalid animation parameter");
        std::unordered_set<std::string> names;
        for(const auto& s:states)
        {
            Require(!s.name.empty() && s.name!="*" && names.insert(s.name).second,"Duplicate/invalid animation state");
            Require(std::isfinite(s.speed) && s.speed>=0 && !s.children.empty(),"Invalid animation state speed/children");
            const bool twoD=!s.blendParameterY.empty();
            if(s.children.size()>1 || twoD) Require(parameters.count(s.blendParameter)!=0,"Unknown blend parameter");
            if(twoD)
                Require(s.blendParameter!=s.blendParameterY && parameters.count(s.blendParameterY)!=0,
                    "2D blend tree requires two distinct parameters");
            for(size_t i=0;i<s.children.size();++i)
            {
                const auto& c=s.children[i];
                Require(std::isfinite(c.threshold) && std::isfinite(c.thresholdY),"Non-finite blend position");
                if(twoD)
                {
                    for(size_t j=0;j<i;++j)
                        Require(c.threshold!=s.children[j].threshold || c.thresholdY!=s.children[j].thresholdY,
                            "2D blend sample positions must be unique");
                }
                else Require(!i || s.children[i-1].threshold<c.threshold,"Blend thresholds must be unique and increasing");
            }
        }
        for(const auto& t:transitions)
        {
            Require((t.from=="*" || Find(*this,t.from)) && Find(*this,t.to) && t.from!=t.to,"Invalid animation transition state");
            Require(std::isfinite(t.duration) && t.duration>=0 && std::isfinite(t.exitTime) && t.exitTime>=-1,"Invalid transition timing");
            for(const auto& c:t.conditions)
                Require(parameters.count(c.parameter)!=0 && std::isfinite(c.value),"Invalid animation condition");
        }
    }
    void AnimationGraph::ValidateForModel(const Skeleton& skeleton,const std::vector<AnimationClip>& embedded) const
    {
        std::unordered_set<std::string> names;
        for(const auto& node:skeleton.nodes) names.insert(AnimationBoneName(node.name));
        for(const auto& state:states)
            for(const auto& child:state.children)
            {
                auto clip=Clip(child,embedded);
                if(!clip) throw std::runtime_error("State '"+state.name+"' references a missing embedded clip");
                if(!std::any_of(clip->tracks.begin(),clip->tracks.end(),[&](const auto& pair){return names.count(pair.first)!=0;}))
                    throw std::runtime_error("State '"+state.name+"' has no animation tracks matching this FBX skeleton");
            }
    }
    std::shared_ptr<const AnimationGraph> AnimationGraph::Load(const std::filesystem::path& file,
        const std::function<std::filesystem::path(const std::string&)>& resolve)
    {
        Json j;
        if(auto packed=AssetPack::ReadText(file))
        {
            j=Json::parse(*packed);
        }
        else
        {
            std::ifstream input(file);
            if(!input) throw std::runtime_error("Cannot open animation graph: "+file.string());
            input>>j;
        }
        Require(j.at("version")==1,"Unsupported animation graph version");
        auto g=std::make_shared<AnimationGraph>();
        g->initialState=j.at("initial").get<std::string>();
        g->parameters=j.value("parameters",decltype(g->parameters){});
        std::unordered_map<std::string,std::vector<std::shared_ptr<const AnimationClip>>> cache;
        auto child=[&](const Json& v) {
            BlendChild c;
            c.threshold=v.value("threshold",0.f);
            int index=v.value("clip",0);
            Require(index>=0,"Negative clip index");
            c.clipIndex=static_cast<unsigned>(index);
            auto path=v.value("file",std::string{});
            if(!path.empty())
            {
                if(!cache.count(path))
                {
                    auto loaded=LoadFbxAnimations(resolve(path));
                    auto& list=cache[path];
                    for(auto& clip:loaded) list.push_back(std::make_shared<AnimationClip>(std::move(clip)));
                }
                Require(c.clipIndex<cache.at(path).size(),"External animation clip index out of range");
                c.externalClip=cache.at(path)[c.clipIndex];
            }
            return c;
        };
        for(const auto& v:j.at("states"))
        {
            AnimationState s;
            s.name=v.at("name").get<std::string>();
            s.loop=v.value("loop",true); s.speed=v.value("speed",1.f);
            if(v.contains("blend2d"))
            {
                Require(!v.contains("blend"),"State cannot have both 1D and 2D blend trees");
                const auto& b=v.at("blend2d");
                s.blendParameter=b.at("parameter_x").get<std::string>();
                s.blendParameterY=b.at("parameter_y").get<std::string>();
                Require(!s.blendParameterY.empty(),"Missing Y blend parameter");
                for(const auto& c:b.at("children"))
                {
                    auto motion=child(c);
                    motion.threshold=c.at("x").get<float>();
                    motion.thresholdY=c.at("y").get<float>();
                    s.children.push_back(std::move(motion));
                }
            }
            else if(v.contains("blend"))
            {
                auto& b=v.at("blend");
                s.blendParameter=b.at("parameter").get<std::string>();
                for(const auto& c:b.at("children")) s.children.push_back(child(c));
            }
            else s.children.push_back(child(v));
            g->states.push_back(std::move(s));
        }
        for(const auto& v:j.value("transitions",Json::array()))
        {
            AnimationTransition t;
            t.from=v.at("from").get<std::string>(); t.to=v.at("to").get<std::string>();
            t.duration=v.value("duration",0.15f); t.exitTime=v.value("exit_time",-1.f);
            for(const auto& c:v.value("conditions",Json::array()))
                t.conditions.push_back({c.at("parameter").get<std::string>(),
                    Comparison(c.at("op").get<std::string>()),c.at("value").get<float>()});
            g->transitions.push_back(std::move(t));
        }
        g->Validate();
        return g;
    }
    void AnimationPlayer::Reset() { *this=AnimationPlayer{}; }
    void AnimationPlayer::SetFloat(const std::string& name,float value)
    {
        if(std::isfinite(value)) values[name]=value;
    }
    float AnimationPlayer::GetFloat(const std::string& name,float fallback) const
    {
        auto it=values.find(name); return it==values.end()?fallback:it->second;
    }
    void AnimationPlayer::Update(const Skeleton& skeleton,const std::vector<AnimationClip>& embedded,
        const AnimationGraph* graph,float dt)
    {
        if(!std::isfinite(dt) || dt<0) dt=0;
        if(!graph)
        {
            Motion m{embedded.empty()?nullptr:&embedded.front()};
            if(m.Duration()>0) phase+=dt/m.Duration();
            pose=m.Sample(skeleton,phase,true);
            return;
        }
        const auto& g=*graph;
        if(!Find(g,current))
        {
            current=g.initialState; previous.clear(); phase=0; fadeDuration=0;
            for(const auto& [name,value]:g.parameters) values.try_emplace(name,value);
        }
        auto motion=[&](const AnimationState& s) {return GetMotion(s,embedded,GetFloat(s.blendParameter),GetFloat(s.blendParameterY));};
        auto advance=[&](const AnimationState& s,const Motion& m,double& p) {
            auto d=m.Duration();
            if(d>0) p+=dt*s.speed/d;
            if(!s.loop) p=(std::min)(p,1.0);
        };
        if(previous.empty())
        {
            for(const auto& t:g.transitions)
            {
                if((t.from!=current && t.from!="*") || t.to==current || (t.exitTime>=0 && phase<t.exitTime)) continue;
                if(!std::all_of(t.conditions.begin(),t.conditions.end(),[&](const AnimationCondition& c){
                    return Compare(GetFloat(c.parameter),c.comparison,c.value);
                })) continue;
                previous=current; previousPhase=phase; current=t.to; phase=0;
                fadeTime=0; fadeDuration=t.duration;
                if(fadeDuration<=0) previous.clear();
                break;
            }
        }
        const auto& target=*Find(g,current);
        auto targetMotion=motion(target);
        advance(target,targetMotion,phase);
        pose=targetMotion.Sample(skeleton,phase,target.loop);
        if(!previous.empty())
        {
            const auto& source=*Find(g,previous);
            auto sourceMotion=motion(source);
            advance(source,sourceMotion,previousPhase);
            fadeTime+=dt;
            pose=BlendPoses(sourceMotion.Sample(skeleton,previousPhase,source.loop),pose,fadeTime/fadeDuration);
            if(fadeTime>=fadeDuration) previous.clear();
        }
    }
}
