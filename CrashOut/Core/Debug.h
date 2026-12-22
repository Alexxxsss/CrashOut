#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace CrashOut::Debug
{
    enum class LogLevel
    {
        Info,
        Warning,
        Error
    };

    struct LogEntry
    {
        uint64_t id = 0;
        LogLevel level = LogLevel::Info;
        std::string message;
        std::string category;
        std::string timestamp;
        std::string file;
        int line = 0;
    };

    void LogMessage(
        LogLevel aLevel,
        const std::string& aMessage,
        const std::string& aCategory = "Game",
        const char* aFile = nullptr,
        int aLine = 0);

    void Log(
        const std::string& aMessage,
        const std::string& aCategory = "Game",
        const char* aFile = nullptr,
        int aLine = 0);

    void LogWarning(
        const std::string& aMessage,
        const std::string& aCategory = "Game",
        const char* aFile = nullptr,
        int aLine = 0);

    void LogError(
        const std::string& aMessage,
        const std::string& aCategory = "Game",
        const char* aFile = nullptr,
        int aLine = 0);

    void Clear();

    std::vector<LogEntry> GetEntries();
    uint64_t GetVersion();
    void GetCounts(size_t& outInfoCount, size_t& outWarningCount, size_t& outErrorCount);

    // Captures std::cout (Info) and std::cerr (Error) into the Debug log while
    // still forwarding output to the original console stream buffers.
    void InstallStreamRedirectors();
    void UninstallStreamRedirectors();
}

#define CRASHOUT_LOG(aMessage) ::CrashOut::Debug::Log((aMessage), "Game", __FILE__, __LINE__)
#define CRASHOUT_WARN(aMessage) ::CrashOut::Debug::LogWarning((aMessage), "Game", __FILE__, __LINE__)
#define CRASHOUT_ERROR(aMessage) ::CrashOut::Debug::LogError((aMessage), "Game", __FILE__, __LINE__)
