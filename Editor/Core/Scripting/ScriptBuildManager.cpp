#include "ScriptBuildManager.h"

#include <string>
#include <system_error>
#include <stdexcept>

ScriptBuildManager::~ScriptBuildManager()
{
    if (myProcess)
    {
        WaitForSingleObject(myProcess, INFINITE);

        CloseHandle(myProcess);
    }
}

std::filesystem::path
ScriptBuildManager::GetLogPath() const
{
    return std::filesystem::path(CRASHOUT_BUILD_DIR)
        / (myTarget == Target::Game ? "GameBuild.log" : "ScriptBuild.log");
}

void ScriptBuildManager::StartBuild()
{
    if (IsBuilding())
        return;

    auto buildScript =
        std::filesystem::path(CRASHOUT_BUILD_DIR) /
        (
            std::wstring(myTarget == Target::Game
                ? L"BuildGameRuntime-" : L"BuildGameScripts-") +
            CRASHOUT_BUILD_CONFIG +
            L".cmd"
            );

    buildScript.make_preferred();

    if (!std::filesystem::is_regular_file(buildScript))
    {
        throw std::runtime_error(
            "Script build command not found. "
            "Reconfigure CMake."
        );
    }

    std::wstring command =
        L"cmd.exe /D /S /C \"\"" +
        buildScript.wstring() +
        L"\"\"";

    SECURITY_ATTRIBUTES security{};
    security.nLength = sizeof(security);
    security.bInheritHandle = TRUE;

    HANDLE logFile = CreateFileW(
        GetLogPath().c_str(),
        GENERIC_WRITE,
        FILE_SHARE_READ,
        &security,
        CREATE_ALWAYS,
        FILE_ATTRIBUTE_NORMAL,
        nullptr
    );

    if (logFile == INVALID_HANDLE_VALUE)
    {
        throw std::system_error(
            GetLastError(),
            std::system_category(),
            "Cannot create script build log"
        );
    }

    HANDLE input = CreateFileW(
        L"NUL",
        GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE,
        &security,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL,
        nullptr
    );

    if (input == INVALID_HANDLE_VALUE)
    {
        DWORD error = GetLastError();

        CloseHandle(logFile);

        throw std::system_error(
            error,
            std::system_category(),
            "Cannot open build input"
        );
    }

    STARTUPINFOW startupInfo{};
    startupInfo.cb = sizeof(startupInfo);

    startupInfo.dwFlags = STARTF_USESTDHANDLES;

    startupInfo.hStdOutput = logFile;
    startupInfo.hStdError = logFile;
    startupInfo.hStdInput = input;

    PROCESS_INFORMATION processInfo{};

    BOOL success = CreateProcessW(
        nullptr,
        command.data(),
        nullptr,
        nullptr,
        TRUE,
        CREATE_NO_WINDOW,
        nullptr,
        CRASHOUT_BUILD_DIR,
        &startupInfo,
        &processInfo
    );

    DWORD error = success ? 0 : GetLastError();

    CloseHandle(logFile);
    CloseHandle(input);

    if (!success)
    {
        throw std::system_error(
            error,
            std::system_category(),
            "Failed to start script build"
        );
    }

    myProcess = processInfo.hProcess;

    CloseHandle(processInfo.hThread);
}


std::optional<bool> ScriptBuildManager::Update()
{
    if (!myProcess)
        return std::nullopt;

    DWORD result = WaitForSingleObject(
        myProcess,
        0
    );

    if (result == WAIT_TIMEOUT)
        return std::nullopt;

    DWORD exitCode = 1;

    bool succeeded =
        result == WAIT_OBJECT_0 &&
        GetExitCodeProcess(myProcess, &exitCode) &&
        exitCode == 0;

    CloseHandle(myProcess);

    myProcess = nullptr;

    return succeeded;
}