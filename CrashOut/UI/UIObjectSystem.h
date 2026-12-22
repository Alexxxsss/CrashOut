#pragma once
#include "UIObject.h"
#include "UICanvas.h"
#include <set>
#include <utility>
#include <exception>
#include <iostream>

namespace CrashOut
{
    class UIObjectSystem
    {
    public:
        void Stop() noexcept { instances.clear(); }

        void Update(Scene& scene,Registry& registry,ResourceManager& resources,
            const UIObjectRegistry& types,float dt,CommonUtilities::InputHandler* input=nullptr)
        {
            std::set<std::pair<Entity,uint32_t>> seen;
            for(Entity entity:registry.GetEntities())
            {
                auto* canvas=registry.GetComponent<UICanvasComponent>(entity);
                if(!canvas) continue;
                if(canvas->loadedPath!=canvas->assetPath) ReloadUICanvas(*canvas,resources);
                if(canvas->assetPath.empty()||!canvas->loadError.empty()) continue;
                for(auto& e:canvas->layout.elements)
                {
                    if(e.type!=UIElementType::Custom||e.customType.empty())
                    {
                        if(e.type==UIElementType::Custom){e.customDraw.clear();e.customHitTarget=false;}
                        continue;
                    }
                    auto key=std::make_pair(entity,e.id);
                    seen.insert(key);
                    auto& slot=instances[key];
                    if(slot.type!=e.customType||slot.path!=canvas->assetPath)
                    {
                        slot=Instance{};
                        slot.type=e.customType;slot.path=canvas->assetPath;
                        e.customDraw.clear();e.customError.clear();e.customHitTarget=false;
                    }
                    if(!canvas->enabled||!IsEntityActive(registry,entity)||!e.visible)continue;
                    if(slot.failed)continue;
                    try
                    {
                        const UIObjectContext context{scene,entity,input};
                        if(!slot.object)
                        {
                            const auto* type=types.Find(e.customType);
                            if(!type)
                            {
                                e.customError="Unregistered UI object: "+e.customType;
                                std::cerr<<"[UI] "<<e.customError<<'\n';slot.failed=true;
                                continue;
                            }
                            slot.object=type->create();
                            if(!slot.object)throw std::runtime_error("Custom UI object factory returned no object");
                            ApplyUIObjectFields(*slot.object,*type,e);
                            e.customError.clear();
                            slot.object->OnStart(e,context);
                        }
                        if(e.clicked)slot.object->OnClick(e,context);
                        slot.object->OnUpdate(e,context,dt);
                    }
                    catch(const std::exception& ex)
                    {
                        e.customError=ex.what();std::cerr<<"[UI] "<<e.customType<<": "<<e.customError<<'\n';slot.failed=true;slot.object.reset();e.customDraw.clear();e.customHitTarget=false;
                    }
                    catch(...)
                    {
                        e.customError="Custom UI object failed";std::cerr<<"[UI] "<<e.customType<<": "<<e.customError<<'\n';slot.failed=true;slot.object.reset();e.customDraw.clear();e.customHitTarget=false;
                    }
                }
            }
            for(auto it=instances.begin();it!=instances.end();)
                if(!seen.count(it->first))it=instances.erase(it);else ++it;
        }
    private:
        struct Instance
        {
            std::string type,path;
            std::unique_ptr<UIObject> object;
            bool failed=false;
        };
        std::map<std::pair<Entity,uint32_t>,Instance> instances;
    };
}
