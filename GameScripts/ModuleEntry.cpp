#include "RegisterScripts.h"
#include "Scripting/ScriptModuleAPI.h"

#include <iostream>
#include <exception>

extern "C" __declspec(dllexport)
std::uint32_t GetScriptAPIVersion() noexcept
{
    return CrashOut::SCRIPT_API_VERSION;
}

extern "C" __declspec(dllexport)
bool RegisterScripts(
    CrashOut::ScriptRegistry* registry) noexcept
{
    if (!registry)
        return false;

    try
    {
        RegisterGameScripts(*registry);

        return true;
    }
    catch (const std::exception& e)
    {
        std::cerr
            << "[Scripts] Registration failed: "
            << e.what() << '\n';

        return false;
    }
    catch (...)
    {
        return false;
    }
}