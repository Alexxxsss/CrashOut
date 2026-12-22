#pragma once

#include "CrashOut/Core/Debug.h"
#include <array>
#include <cstdint>
#include <string>
#include <vector>

class ConsolePanel
{
public:
    void Toggle();
    void OpenAndFocus();
    bool IsOpen() const { return myOpen; }
    bool ClearOnPlay() const { return myClearOnPlay; }
    void Draw();

private:
    struct DisplayEntry
    {
        CrashOut::Debug::LogEntry entry;
        uint32_t count = 1;
    };

    void RefreshCache();
    void ExecuteCommand(const std::string& aCommand);
    static bool MatchesFilter(const CrashOut::Debug::LogEntry& anEntry, const char* aFilter);

    bool myOpen = true;
    bool myFocus = false;
    bool myCollapse = true;
    bool myClearOnPlay = false;
    bool myAutoScroll = true;
    bool myShowInfo = true;
    bool myShowWarnings = true;
    bool myShowErrors = true;
    bool myScrollToBottom = false;

    uint64_t myCachedVersion = 0;
    uint64_t mySelectedId = 0;
    std::vector<CrashOut::Debug::LogEntry> myEntries;
    std::vector<DisplayEntry> myDisplayEntries;
    std::string mySelectedDetail;
    std::string mySelectedSource;
    std::array<char, 256> mySearch{};
    std::array<char, 512> myCommandInput{};
};
