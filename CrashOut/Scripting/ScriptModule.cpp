#include "ScriptModule.h"
#include "ScriptModuleAPI.h"

#include <windows.h>
#include <chrono>
#include <stdexcept>
#include <system_error>
#include <iostream>

namespace CrashOut
{
    struct ScriptModule::LoadedModule
    {
        HMODULE handle = nullptr;

        std::filesystem::path loadedPath;

        ScriptRegistry registry;

        ~LoadedModule()
        {
            // Destroy all callbacks and factories
            // before unloading their machine code.
            registry.Clear();

            if (handle)
            {
                FreeLibrary(handle);
                handle = nullptr;
            }

            if (!loadedPath.empty())
            {
                std::error_code error;

                std::filesystem::remove(
                    loadedPath,
                    error
                );
            }
        }
    };

    ScriptModule::ScriptModule() = default;

    ScriptModule::~ScriptModule()
    {
        Unload();
    }

    bool ScriptModule::IsLoaded() const
    {
        return myModule != nullptr;
    }

    const ScriptRegistry&
        ScriptModule::GetRegistry() const
    {
        if (!myModule)
            return myEmptyRegistry;

        return myModule->registry;
    }

    void ScriptModule::Unload() noexcept
    {
        myModule.reset();
    }

    void ScriptModule::Load(
        const std::filesystem::path& dllPath)
    {
        Reload(dllPath);
    }








    void ScriptModule::Reload(
        const std::filesystem::path& dllPath)
    {
        auto source =
            std::filesystem::absolute(dllPath);

        if (!std::filesystem::is_regular_file(source))
        {
            // Debug builds emit GameScriptsd.dll due to CMake's DEBUG_POSTFIX.
            if (source.filename() == L"GameScripts.dll")
            {
                const auto debugAlt = source.parent_path() / L"GameScriptsd.dll";
                if (std::filesystem::is_regular_file(debugAlt))
                {
                    source = debugAlt;
                }
            }
        }
        if (!std::filesystem::is_regular_file(source))
        {
            throw std::runtime_error(
                "GameScripts DLL not found: "
                + source.string()
            );
        }

        auto candidate =
            std::make_unique<LoadedModule>();

        static std::uint64_t counter = 0;

        auto timestamp =
            std::chrono::steady_clock::now()
            .time_since_epoch().count();

        std::wstring uniqueName =
            L"GameScripts_loaded_"
            + std::to_wstring(GetCurrentProcessId())
            + L"_"
            + std::to_wstring(timestamp)
            + L"_"
            + std::to_wstring(++counter)
            + L".dll";

        auto copyPath =
            source.parent_path() / uniqueName;

        std::filesystem::copy_file(
            source,
            copyPath
        );

        candidate->loadedPath = std::move(copyPath);

        candidate->handle = LoadLibraryExW(
            candidate->loadedPath.c_str(),
            nullptr,
            LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR |
            LOAD_LIBRARY_SEARCH_DEFAULT_DIRS
        );

        if (!candidate->handle)
        {
            throw std::system_error(
                static_cast<int>(GetLastError()),
                std::system_category(),
                "Failed to load GameScripts"
            );
        }

        auto getVersion =
            reinterpret_cast<GetScriptAPIVersionFn>(
                GetProcAddress(
                    candidate->handle,
                    "GetScriptAPIVersion"
                )
                );

        if (!getVersion)
        {
            throw std::runtime_error(
                "Missing GetScriptAPIVersion export"
            );
        }

        if (getVersion() != SCRIPT_API_VERSION)
        {
            throw std::runtime_error(
                "Incompatible script API version"
            );
        }

        auto registerScripts =
            reinterpret_cast<RegisterScriptsFn>(
                GetProcAddress(
                    candidate->handle,
                    "RegisterScripts"
                )
                );

        if (!registerScripts)
        {
            throw std::runtime_error(
                "Missing RegisterScripts export"
            );
        }

        if (!registerScripts(&candidate->registry))
        {
            throw std::runtime_error(
                "Failed to register game scripts"
            );
        }

        // Only replace the old module if everything
        // above completed successfully.
        myModule.swap(candidate);

        // candidate now owns the previous DLL.
        // Its destructor clears the old registry,
        // unloads the old DLL and removes its copy.

        std::cout
            << "[Scripts] Module loaded successfully\n";

        std::cout
            << "[Scripts] Registered "
            << myModule->registry.GetTypes().size()
            << " script types\n";
    }
}