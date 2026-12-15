#pragma once

#include <cstdint>

namespace CrashOut
{
    class ScriptRegistry;

    inline constexpr std::uint32_t
        SCRIPT_API_VERSION = 4;

    using GetScriptAPIVersionFn =
        std::uint32_t(*)();

    using RegisterScriptsFn =
        bool (*)(ScriptRegistry*);
}