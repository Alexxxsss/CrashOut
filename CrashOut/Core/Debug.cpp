#include "Debug.h"

#include <chrono>
#include <cstdio>
#include <ctime>
#include <deque>
#include <iostream>
#include <mutex>
#include <streambuf>

namespace CrashOut::Debug
{
    namespace
    {
        constexpr size_t MaxEntries = 2000;

        std::string MakeTimestamp()
        {
            const auto now = std::chrono::system_clock::now();
            const std::time_t timeValue = std::chrono::system_clock::to_time_t(now);
            std::tm localTime{};
            localtime_s(&localTime, &timeValue);
            char buffer[16] = {};
            std::snprintf(buffer, sizeof(buffer), "%02d:%02d:%02d",
                localTime.tm_hour, localTime.tm_min, localTime.tm_sec);
            return buffer;
        }

        std::string TrimTrailingNewlines(std::string aText)
        {
            while (!aText.empty() && (aText.back() == '\n' || aText.back() == '\r'))
            {
                aText.pop_back();
            }
            return aText;
        }

        struct LogStorage
        {
            std::mutex mutex;
            std::deque<LogEntry> entries;
            uint64_t nextId = 1;
            uint64_t version = 1;
            size_t infoCount = 0;
            size_t warningCount = 0;
            size_t errorCount = 0;
            bool inRedirect = false;

            void AddCount(LogLevel aLevel, int aDelta)
            {
                switch (aLevel)
                {
                case LogLevel::Info:
                {
                    infoCount = static_cast<size_t>(static_cast<std::ptrdiff_t>(infoCount) + aDelta);
                    break;
                }
                case LogLevel::Warning:
                {
                    warningCount = static_cast<size_t>(static_cast<std::ptrdiff_t>(warningCount) + aDelta);
                    break;
                }
                case LogLevel::Error:
                {
                    errorCount = static_cast<size_t>(static_cast<std::ptrdiff_t>(errorCount) + aDelta);
                    break;
                }
                }
            }
        };

        LogStorage& Storage()
        {
            static LogStorage locStorage;
            return locStorage;
        }

        std::string ExtractCategory(std::string& inoutMessage, const std::string& aDefaultCategory)
        {
            if (inoutMessage.size() >= 3 && inoutMessage.front() == '[')
            {
                const size_t closePos = inoutMessage.find(']');
                if (closePos != std::string::npos && closePos > 1 && closePos < 28)
                {
                    std::string tag = inoutMessage.substr(1, closePos - 1);
                    size_t start = closePos + 1;
                    while (start < inoutMessage.size() && inoutMessage[start] == ' ')
                    {
                        ++start;
                    }
                    inoutMessage = inoutMessage.substr(start);
                    return tag;
                }
            }
            return aDefaultCategory;
        }

        class StreamRedirector final : public std::streambuf
        {
        public:
            StreamRedirector(std::streambuf* anOriginal, LogLevel aLevel, const char* aDefaultCategory)
                : myOriginal(anOriginal)
                , myLevel(aLevel)
                , myDefaultCategory(aDefaultCategory)
            {
            }

            std::streambuf* Original() const { return myOriginal; }

        protected:
            int overflow(int aChar) override
            {
                if (aChar == traits_type::eof())
                {
                    return traits_type::not_eof(aChar);
                }
                const char ch = traits_type::to_char_type(aChar);
                if (myOriginal)
                {
                    myOriginal->sputc(ch);
                }
                std::string completed;
                {
                    std::lock_guard<std::mutex> lock(myMutex);
                    if (ch == '\n')
                    {
                        completed = TrimTrailingNewlines(std::move(myLine));
                        myLine.clear();
                    }
                    else if (ch != '\r')
                    {
                        myLine.push_back(ch);
                    }
                }
                if (!completed.empty())
                {
                    Emit(completed);
                }
                return aChar;
            }

            std::streamsize xsputn(const char* someChars, std::streamsize aCount) override
            {
                if (myOriginal)
                {
                    myOriginal->sputn(someChars, aCount);
                }
                std::vector<std::string> completed;
                {
                    std::lock_guard<std::mutex> lock(myMutex);
                    for (std::streamsize i = 0; i < aCount; ++i)
                    {
                        const char ch = someChars[i];
                        if (ch == '\n')
                        {
                            std::string line = TrimTrailingNewlines(std::move(myLine));
                            myLine.clear();
                            if (!line.empty())
                            {
                                completed.push_back(std::move(line));
                            }
                        }
                        else if (ch != '\r')
                        {
                            myLine.push_back(ch);
                        }
                    }
                }
                for (const auto& line : completed)
                {
                    Emit(line);
                }
                return aCount;
            }

            int sync() override
            {
                // std::cerr is unbuffered (unitbuf) so every << operator invokes sync().
                // Wait for '\n' in overflow/xsputn instead of splitting a single message
                // into multiple Console entries.
                return myOriginal ? myOriginal->pubsync() : 0;
            }

        private:
            void Emit(std::string aLine) const
            {
                const std::string category = ExtractCategory(aLine, myDefaultCategory);
                LogLevel level = myLevel;
                if (myLevel == LogLevel::Info)
                {
                    if (aLine.find("ERROR") != std::string::npos || aLine.find("Error:") != std::string::npos)
                    {
                        level = LogLevel::Error;
                    }
                    else if (aLine.find("WARNING") != std::string::npos || aLine.find("Warning:") != std::string::npos)
                    {
                        level = LogLevel::Warning;
                    }
                }
                else if (myLevel == LogLevel::Error)
                {
                    if (aLine.find("warning ") != std::string::npos && aLine.find("error ") == std::string::npos)
                    {
                        level = LogLevel::Warning;
                    }
                }
                LogMessage(level, aLine, category);
            }

            std::streambuf* myOriginal = nullptr;
            LogLevel myLevel = LogLevel::Info;
            const char* myDefaultCategory = "Output";
            std::mutex myMutex;
            std::string myLine;
        };

        struct RedirectState
        {
            std::mutex mutex;
            std::streambuf* originalCout = nullptr;
            std::streambuf* originalCerr = nullptr;
            StreamRedirector* coutRedirect = nullptr;
            StreamRedirector* cerrRedirect = nullptr;
            bool installed = false;
        };

        RedirectState& Redirects()
        {
            static RedirectState locRedirects;
            return locRedirects;
        }
    }

    void LogMessage(
        LogLevel aLevel,
        const std::string& aMessage,
        const std::string& aCategory,
        const char* aFile,
        int aLine)
    {
        auto& storage = Storage();
        std::lock_guard<std::mutex> lock(storage.mutex);
        if (storage.inRedirect)
        {
            return;
        }
        storage.inRedirect = true;
        if (storage.entries.size() >= MaxEntries)
        {
            storage.AddCount(storage.entries.front().level, -1);
            storage.entries.pop_front();
        }
        LogEntry entry;
        entry.id = storage.nextId++;
        entry.level = aLevel;
        entry.message = TrimTrailingNewlines(aMessage);
        entry.category = aCategory.empty() ? "Game" : aCategory;
        entry.timestamp = MakeTimestamp();
        if (aFile && aFile[0] != '\0')
        {
            entry.file = aFile;
        }
        entry.line = aLine;
        storage.entries.push_back(std::move(entry));
        storage.AddCount(aLevel, 1);
        ++storage.version;
        storage.inRedirect = false;
    }

    void Log(const std::string& aMessage, const std::string& aCategory, const char* aFile, int aLine)
    {
        LogMessage(LogLevel::Info, aMessage, aCategory, aFile, aLine);
    }

    void LogWarning(const std::string& aMessage, const std::string& aCategory, const char* aFile, int aLine)
    {
        LogMessage(LogLevel::Warning, aMessage, aCategory, aFile, aLine);
    }

    void LogError(const std::string& aMessage, const std::string& aCategory, const char* aFile, int aLine)
    {
        LogMessage(LogLevel::Error, aMessage, aCategory, aFile, aLine);
    }

    void Clear()
    {
        auto& storage = Storage();
        std::lock_guard<std::mutex> lock(storage.mutex);
        storage.entries.clear();
        storage.infoCount = 0;
        storage.warningCount = 0;
        storage.errorCount = 0;
        ++storage.version;
    }

    std::vector<LogEntry> GetEntries()
    {
        auto& storage = Storage();
        std::lock_guard<std::mutex> lock(storage.mutex);
        return { storage.entries.begin(), storage.entries.end() };
    }

    uint64_t GetVersion()
    {
        auto& storage = Storage();
        std::lock_guard<std::mutex> lock(storage.mutex);
        return storage.version;
    }

    void GetCounts(size_t& outInfoCount, size_t& outWarningCount, size_t& outErrorCount)
    {
        auto& storage = Storage();
        std::lock_guard<std::mutex> lock(storage.mutex);
        outInfoCount = storage.infoCount;
        outWarningCount = storage.warningCount;
        outErrorCount = storage.errorCount;
    }

    void InstallStreamRedirectors()
    {
        auto& redirects = Redirects();
        std::lock_guard<std::mutex> lock(redirects.mutex);
        if (redirects.installed)
        {
            return;
        }
        redirects.originalCout = std::cout.rdbuf();
        redirects.originalCerr = std::cerr.rdbuf();
        redirects.coutRedirect = new StreamRedirector(redirects.originalCout, LogLevel::Info, "Output");
        redirects.cerrRedirect = new StreamRedirector(redirects.originalCerr, LogLevel::Error, "Error");
        std::cout.rdbuf(redirects.coutRedirect);
        std::cerr.rdbuf(redirects.cerrRedirect);
        redirects.installed = true;
    }

    void UninstallStreamRedirectors()
    {
        auto& redirects = Redirects();
        std::lock_guard<std::mutex> lock(redirects.mutex);
        if (!redirects.installed)
        {
            return;
        }
        std::cout.rdbuf(redirects.originalCout);
        std::cerr.rdbuf(redirects.originalCerr);
        delete redirects.coutRedirect;
        delete redirects.cerrRedirect;
        redirects.coutRedirect = nullptr;
        redirects.cerrRedirect = nullptr;
        redirects.originalCout = nullptr;
        redirects.originalCerr = nullptr;
        redirects.installed = false;
    }
}
