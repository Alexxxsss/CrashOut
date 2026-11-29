#pragma once

#include <cstdint>

namespace CrashOut
{
    class ScriptRegistry;

    inline constexpr std::uint32_t
        SCRIPT_API_VERSION = 1;

    using GetScriptAPIVersionFn =
        std::uint32_t(*)();

    using RegisterScriptsFn =
        bool (*)(ScriptRegistry*);
}