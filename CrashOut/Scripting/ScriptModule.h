#pragma once

#include "Core/EngineAPI.h"
#include "ScriptRegistry.h"

#include <filesystem>
#include <memory>

namespace CrashOut
{
    class CRASHOUT_API ScriptModule
    {
    public:

        ScriptModule();
        ~ScriptModule();

        ScriptModule(const ScriptModule&) = delete;

        ScriptModule& operator=(
            const ScriptModule&) = delete;

        void Load(
            const std::filesystem::path& dllPath
        );

        void Reload(
            const std::filesystem::path& dllPath
        );

        void Unload() noexcept;

        bool IsLoaded() const;

        const ScriptRegistry& GetRegistry() const;

    private:

        struct LoadedModule;

        std::unique_ptr<LoadedModule> myModule;

        ScriptRegistry myEmptyRegistry;
    };
}