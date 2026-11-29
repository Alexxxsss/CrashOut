#pragma once

#include "Script.h"
#include <External/nlohmann/json.hpp>

#include <functional>
#include <memory>
#include <map>
#include <string>
#include <vector>
#include <type_traits>
#include <stdexcept>
#include <utility>
#include <initializer_list>

namespace CrashOut
{
    using ScriptValue = nlohmann::json;

    struct ScriptField
    {
        std::string name;
        ScriptValue defaultValue;

        std::function<void(Script&, const ScriptValue&)>
            apply;
    };

    template<typename T, typename V>
    ScriptField Expose(
        std::string name,
        V T::* member,
        V defaultValue)
    {
        static_assert(std::is_base_of_v<Script, T>);

        static_assert(
            std::is_same_v<V, float> ||
            std::is_same_v<V, int> ||
            std::is_same_v<V, bool> ||
            std::is_same_v<V, std::string>
            );

        return {
            std::move(name),
            defaultValue,

            [member](Script& script, const ScriptValue& value)
            {
                dynamic_cast<T&>(script).*member =
                    value.get<V>();
            }
        };
    }

    struct ScriptType
    {
        std::function<std::unique_ptr<Script>()> create;

        std::vector<ScriptField> fields;
    };

    class ScriptRegistry
    {
    public:

        template<typename T>
        void Register(
            const std::string& name,
            std::initializer_list<ScriptField> fields = {})
        {
            static_assert(std::is_base_of_v<Script, T>);

            ScriptType type;

            type.create = []() -> std::unique_ptr<Script>
                {
                    return std::make_unique<T>();
                };

            type.fields.assign(fields.begin(), fields.end());

            if (!myTypes.emplace(name, std::move(type)).second)
            {
                throw std::runtime_error(
                    "Duplicate script type: " + name
                );
            }
        }

        const ScriptType* Find(const std::string& name) const
        {
            auto it = myTypes.find(name);

            if (it == myTypes.end())
                return nullptr;

            return &it->second;
        }

        const auto& GetTypes() const
        {
            return myTypes;
        }

        void Clear()
        {
            myTypes.clear();
        }

    private:

        std::map<std::string, ScriptType> myTypes;
    };
}