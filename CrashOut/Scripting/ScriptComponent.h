#pragma once

#include <string>
#include <vector>
#include <External/nlohmann/json.hpp>

namespace CrashOut
{
    struct ScriptEntry
    {
        std::string type;
        bool enabled = true;

        nlohmann::json properties =
            nlohmann::json::object();
    };

    struct ScriptComponent
    {
        std::vector<ScriptEntry> scripts;
    };
}