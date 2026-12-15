#pragma once
#include "UIAsset.h"
#include "Ecs/Registry.h"
#include <functional>
#include <map>
#include <memory>
#include <stdexcept>
#include <type_traits>
#include <initializer_list>
#include <set>
#include <utility>
#include <cmath>

namespace CommonUtilities { class InputHandler; }

namespace CrashOut
{
    class Scene;
    struct UIObjectContext
    {
        Scene& scene;
        Entity canvasEntity;
        CommonUtilities::InputHandler* input=nullptr;
    };
    // One instance per custom element in each playing canvas. A new custom
    // object displays nothing and exposes no properties until its script
    // explicitly adds draw commands or declares fields.
    class UIObject
    {
    public:
        virtual ~UIObject()=default;
        virtual void OnStart(UIElement&,const UIObjectContext&) {}
        virtual void OnUpdate(UIElement&,const UIObjectContext&,float) {}
        virtual void OnClick(UIElement&,const UIObjectContext&) {}

        // Opt-in editor-only drawing. This receives a temporary element with
        // authored settings and simulated hover/press state, never a scene.
        // Do not run gameplay logic or rely on state from the Play instance.
        virtual void OnPreview(UIElement&) {}
    };

    struct UIObjectField
    {
        std::string name;
        UIPropertyValue defaultValue;
        std::function<void(UIObject&,const UIPropertyValue&)> apply;
    };

    template<class T,class V>
    UIObjectField ExposeUI(std::string name,V T::* member,V defaultValue)
    {
        static_assert(std::is_base_of_v<UIObject,T>);
        static_assert(std::is_same_v<V,bool>||std::is_same_v<V,int>||
            std::is_same_v<V,float>||std::is_same_v<V,std::string>,
            "Custom UI fields support bool, int, float and std::string");
        return {std::move(name),UIPropertyValue{defaultValue},
            [member](UIObject& object,const UIPropertyValue& value)
            { dynamic_cast<T&>(object).*member=std::get<V>(value); }};
    }

    struct UIObjectType
    {
        std::function<std::unique_ptr<UIObject>()> create;
        std::vector<UIObjectField> fields;
        bool hasPreview=false;
    };

    // Apply the same defaults and authored overrides to runtime and preview
    // instances. Unknown fields and mismatched types keep the script default.
    inline void ApplyUIObjectFields(UIObject& object,const UIObjectType& type,const UIElement& element)
    {
        for(const auto& field:type.fields)
        {
            const auto it=element.customProperties.find(field.name);
            const auto& value=it!=element.customProperties.end()&&it->second.index()==field.defaultValue.index()
                ?it->second:field.defaultValue;
            field.apply(object,value);
        }
    }

    class UIObjectRegistry
    {
    public:
        template<class T> void Register(const std::string& name,std::initializer_list<UIObjectField> fields={})
        {
            static_assert(std::is_base_of_v<UIObject,T>);
            if(name.empty()||name.size()>255||fields.size()>256)
                throw std::runtime_error("Invalid custom UI object registration");
            std::set<std::string> names;
            for(const auto& field:fields)
            {
                if(field.name.empty()||field.name.size()>255||!field.apply||!names.insert(field.name).second)
                    throw std::runtime_error("Invalid or duplicate custom UI field: "+field.name);
                if(const auto* f=std::get_if<float>(&field.defaultValue);f&&!std::isfinite(*f))
                    throw std::runtime_error("Non-finite custom UI field default");
                if(const auto* s=std::get_if<std::string>(&field.defaultValue);s&&s->size()>16384)
                    throw std::runtime_error("Custom UI field default too long");
            }
            UIObjectType type;
            type.create=[](){return std::make_unique<T>();};
            type.fields.assign(fields.begin(),fields.end());
            // Only construct an editor preview instance for a script which
            // explicitly provides the public OnPreview override.
            if constexpr(requires { &T::OnPreview; })
                type.hasPreview=!std::is_same_v<decltype(&T::OnPreview),decltype(&UIObject::OnPreview)>;
            if(!types.emplace(name,std::move(type)).second)
                throw std::runtime_error("Duplicate custom UI object: "+name);
        }
        // Older scripts can still compile, but there is no inherited widget.
        template<class T,class Legacy> requires std::is_same_v<Legacy,UIElementType>
        void Register(const std::string& name,Legacy)
        { Register<T>(name); }

        const UIObjectType* Find(const std::string& name) const
        {
            auto it=types.find(name);
            return it==types.end()?nullptr:&it->second;
        }
        const auto& GetTypes() const { return types; }
        void Clear() { types.clear(); }
    private:
        std::map<std::string,UIObjectType> types;
    };
}
