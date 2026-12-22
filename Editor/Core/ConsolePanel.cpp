#include "ConsolePanel.h"
#include "EditorTheme.h"
#include <imgui.h>
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <unordered_map>

namespace
{
    std::string ToLowerCopy(const std::string& aText)
    {
        std::string out = aText;
        std::transform(out.begin(), out.end(), out.begin(),
            [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return out;
    }

    std::string FirstLine(const std::string& aText)
    {
        const size_t pos = aText.find('\n');
        return pos == std::string::npos ? aText : aText.substr(0, pos);
    }

    ImVec4 LevelColor(CrashOut::Debug::LogLevel aLevel)
    {
        switch (aLevel)
        {
        case CrashOut::Debug::LogLevel::Warning:
        {
            return EditorTheme::Colors::WARNING_AMBER;
        }
        case CrashOut::Debug::LogLevel::Error:
        {
            return EditorTheme::Colors::STOP_RED;
        }
        default:
        {
            return EditorTheme::Colors::TEXT_PRIMARY;
        }
        }
    }

    EditorTheme::IconKind LevelIcon(CrashOut::Debug::LogLevel aLevel)
    {
        switch (aLevel)
        {
        case CrashOut::Debug::LogLevel::Warning:
        {
            return EditorTheme::IconKind::Warning;
        }
        case CrashOut::Debug::LogLevel::Error:
        {
            return EditorTheme::IconKind::Error;
        }
        default:
        {
            return EditorTheme::IconKind::Info;
        }
        }
    }

    ImU32 LevelIconColor(CrashOut::Debug::LogLevel aLevel)
    {
        switch (aLevel)
        {
        case CrashOut::Debug::LogLevel::Warning:
        {
            return IM_COL32(236, 168, 56, 255);
        }
        case CrashOut::Debug::LogLevel::Error:
        {
            return IM_COL32(232, 76, 76, 255);
        }
        default:
        {
            return IM_COL32(110, 178, 240, 255);
        }
        }
    }

    std::string ShortFileName(const std::string& aPath)
    {
        if (aPath.empty())
        {
            return {};
        }
        return std::filesystem::path(aPath).filename().string();
    }

    bool DrawLevelToggle(
        const char* anId,
        EditorTheme::IconKind anIcon,
        ImU32 anIconColor,
        size_t aCount,
        bool& inoutEnabled,
        const char* aTooltip)
    {
        char label[32] = {};
        std::snprintf(label, sizeof(label), "%zu", aCount);
        const ImVec4 activeBg = aCount > 0
            ? ImVec4(
                ((anIconColor >> 0) & 0xFF) / 255.0f * 0.28f,
                ((anIconColor >> 8) & 0xFF) / 255.0f * 0.28f,
                ((anIconColor >> 16) & 0xFF) / 255.0f * 0.28f,
                0.95f)
            : EditorTheme::Colors::PANEL_ELEVATED;
        const ImU32 tint = inoutEnabled ? anIconColor : EditorTheme::Colors::ICON_DISABLED;
        if (EditorTheme::IconButton(anId, anIcon, label, inoutEnabled, activeBg, tint, 22.0f, aTooltip))
        {
            inoutEnabled = !inoutEnabled;
            return true;
        }
        return false;
    }
}

void ConsolePanel::Toggle()
{
    myOpen = !myOpen;
    if (myOpen)
    {
        myFocus = true;
    }
}

void ConsolePanel::OpenAndFocus()
{
    myOpen = true;
    myFocus = true;
    myScrollToBottom = true;
}

bool ConsolePanel::MatchesFilter(const CrashOut::Debug::LogEntry& anEntry, const char* aFilter)
{
    if (!aFilter || aFilter[0] == '\0')
    {
        return true;
    }
    const std::string needle = ToLowerCopy(aFilter);
    return ToLowerCopy(anEntry.message).find(needle) != std::string::npos ||
        ToLowerCopy(anEntry.category).find(needle) != std::string::npos ||
        ToLowerCopy(anEntry.file).find(needle) != std::string::npos;
}

void ConsolePanel::RefreshCache()
{
    const uint64_t version = CrashOut::Debug::GetVersion();
    if (version != myCachedVersion)
    {
        const bool hadNew = version > myCachedVersion && myCachedVersion != 0;
        myEntries = CrashOut::Debug::GetEntries();
        myCachedVersion = version;
        if (hadNew && myAutoScroll)
        {
            myScrollToBottom = true;
        }
    }

    myDisplayEntries.clear();
    if (myCollapse)
    {
        std::unordered_map<std::string, size_t> lookup;
        for (const auto& entry : myEntries)
        {
            if ((entry.level == CrashOut::Debug::LogLevel::Info && !myShowInfo) ||
                (entry.level == CrashOut::Debug::LogLevel::Warning && !myShowWarnings) ||
                (entry.level == CrashOut::Debug::LogLevel::Error && !myShowErrors))
            {
                continue;
            }
            if (!MatchesFilter(entry, mySearch.data()))
            {
                continue;
            }
            std::string key;
            key.push_back(static_cast<char>('0' + static_cast<int>(entry.level)));
            key.push_back('\x1f');
            key += entry.category;
            key.push_back('\x1f');
            key += entry.message;

            if (auto it = lookup.find(key); it != lookup.end())
            {
                ++myDisplayEntries[it->second].count;
                myDisplayEntries[it->second].entry.timestamp = entry.timestamp;
                myDisplayEntries[it->second].entry.id = entry.id;
            }
            else
            {
                lookup.emplace(std::move(key), myDisplayEntries.size());
                myDisplayEntries.push_back({ entry, 1 });
            }
        }
    }
    else
    {
        for (const auto& entry : myEntries)
        {
            if ((entry.level == CrashOut::Debug::LogLevel::Info && !myShowInfo) ||
                (entry.level == CrashOut::Debug::LogLevel::Warning && !myShowWarnings) ||
                (entry.level == CrashOut::Debug::LogLevel::Error && !myShowErrors))
            {
                continue;
            }
            if (!MatchesFilter(entry, mySearch.data()))
            {
                continue;
            }
            myDisplayEntries.push_back({ entry, 1 });
        }
    }
}

void ConsolePanel::ExecuteCommand(const std::string& aCommand)
{
    if (aCommand.empty())
    {
        return;
    }
    if (aCommand == "clear" || aCommand == "cls")
    {
        CrashOut::Debug::Clear();
        mySelectedId = 0;
        mySelectedDetail.clear();
        mySelectedSource.clear();
        return;
    }
    if (aCommand == "help")
    {
        CrashOut::Debug::Log(
            "Commands: clear | help | warn <text> | error <text> | <any text to print>",
            "Console");
        return;
    }
    if (aCommand.rfind("warn ", 0) == 0)
    {
        CrashOut::Debug::LogWarning(aCommand.substr(5), "Console");
        return;
    }
    if (aCommand.rfind("error ", 0) == 0)
    {
        CrashOut::Debug::LogError(aCommand.substr(6), "Console");
        return;
    }
    CrashOut::Debug::Log(aCommand, "Console");
}

void ConsolePanel::Draw()
{
    if (!myOpen)
    {
        return;
    }
    if (myFocus)
    {
        ImGui::SetNextWindowFocus();
        ImGui::SetNextWindowCollapsed(false);
        myFocus = false;
    }

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(6.0f, 6.0f));
    const bool visible = ImGui::Begin("Console", &myOpen);
    ImGui::PopStyleVar();
    if (!visible)
    {
        ImGui::End();
        return;
    }

    size_t infoCount = 0;
    size_t warnCount = 0;
    size_t errorCount = 0;
    CrashOut::Debug::GetCounts(infoCount, warnCount, errorCount);
    RefreshCache();

    // Top Unity-style toolbar.
    {
        if (ImGui::Button("Clear", ImVec2(0.0f, 22.0f)))
        {
            CrashOut::Debug::Clear();
            mySelectedId = 0;
            mySelectedDetail.clear();
            mySelectedSource.clear();
        }
        ImGui::SameLine(0.0f, 4.0f);
        auto toggleBtn = [](const char* aLabel, bool& inoutState, const char* aTip)
        {
            const bool wasOn = inoutState;
            if (wasOn)
            {
                ImGui::PushStyleColor(ImGuiCol_Button, EditorTheme::Colors::ACCENT_SOFT);
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, EditorTheme::Colors::ACCENT);
            }
            if (ImGui::Button(aLabel, ImVec2(0.0f, 22.0f)))
            {
                inoutState = !inoutState;
            }
            if (wasOn)
            {
                ImGui::PopStyleColor(2);
            }
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip))
            {
                ImGui::SetTooltip("%s", aTip);
            }
        };

        toggleBtn("Collapse", myCollapse, "Group identical log messages and show a count badge.");
        ImGui::SameLine(0.0f, 4.0f);
        toggleBtn("Clear on Play", myClearOnPlay, "Automatically clear the console when entering Play Mode.");
        ImGui::SameLine(0.0f, 4.0f);
        toggleBtn("Auto-Scroll", myAutoScroll, "Scroll to the newest log entry automatically.");

        ImGui::SameLine(0.0f, 8.0f);
        const float togglesReserve = 195.0f;
        const float avail = ImGui::GetContentRegionAvail().x;
        const float searchWidth = std::clamp(avail - togglesReserve, 70.0f, 240.0f);
        ImGui::SetNextItemWidth(searchWidth);
        ImGui::InputTextWithHint("##ConsoleSearch", "Search...", mySearch.data(), mySearch.size());

        const float rightStart = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - togglesReserve;
        if (ImGui::GetContentRegionAvail().x > togglesReserve + 4.0f)
        {
            ImGui::SameLine();
            ImGui::SetCursorPosX((std::max)(ImGui::GetCursorPosX(), rightStart));
        }
        else
        {
            ImGui::SameLine(0.0f, 6.0f);
        }

        DrawLevelToggle("##ConsoleInfo", EditorTheme::IconKind::Info,
            LevelIconColor(CrashOut::Debug::LogLevel::Info), infoCount, myShowInfo, "Toggle Info messages");
        ImGui::SameLine(0.0f, 3.0f);
        DrawLevelToggle("##ConsoleWarn", EditorTheme::IconKind::Warning,
            LevelIconColor(CrashOut::Debug::LogLevel::Warning), warnCount, myShowWarnings, "Toggle Warning messages");
        ImGui::SameLine(0.0f, 3.0f);
        DrawLevelToggle("##ConsoleError", EditorTheme::IconKind::Error,
            LevelIconColor(CrashOut::Debug::LogLevel::Error), errorCount, myShowErrors, "Toggle Error messages");
    }

    ImGui::Separator();

    const bool hasSelection = !mySelectedDetail.empty();
    const float inputRowHeight = 28.0f;
    const float detailHeight = hasSelection ? 86.0f : 0.0f;
    const float listHeight = (std::max)(48.0f, ImGui::GetContentRegionAvail().y - detailHeight - inputRowHeight - (hasSelection ? 10.0f : 4.0f));

    // Scrollable message list.
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.105f, 0.105f, 0.105f, 1.0f));
    if (ImGui::BeginChild("##ConsoleList", ImVec2(0.0f, listHeight), true))
    {
        if (myDisplayEntries.empty())
        {
            ImGui::Spacing();
            ImGui::TextDisabled("  No console messages. Use Debug::Log(...) or type below to print.");
        }
        else
        {
            ImDrawList* draw = ImGui::GetWindowDrawList();
            for (size_t i = 0; i < myDisplayEntries.size(); ++i)
            {
                const auto& item = myDisplayEntries[i];
                const auto& entry = item.entry;
                const bool selected = entry.id == mySelectedId;

                ImGui::PushID(static_cast<int>(i));
                const float rowHeight = 22.0f;
                const float rowWidth = ImGui::GetContentRegionAvail().x;
                const ImVec2 rowPos = ImGui::GetCursorScreenPos();
                const ImVec2 rowMax(rowPos.x + rowWidth, rowPos.y + rowHeight);

                if (ImGui::Selectable("##Row", selected, ImGuiSelectableFlags_AllowDoubleClick, ImVec2(rowWidth, rowHeight)))
                {
                    mySelectedId = entry.id;
                    mySelectedDetail = entry.message;
                    if (!entry.file.empty())
                    {
                        mySelectedSource = ShortFileName(entry.file) + ":" + std::to_string(entry.line);
                    }
                    else
                    {
                        mySelectedSource.clear();
                    }
                    if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
                    {
                        ImGui::SetClipboardText(entry.message.c_str());
                    }
                }
                if (ImGui::BeginPopupContextItem("RowContext"))
                {
                    if (ImGui::MenuItem("Copy Message"))
                    {
                        ImGui::SetClipboardText(entry.message.c_str());
                    }
                    if (!entry.file.empty() && ImGui::MenuItem("Copy Source Path"))
                    {
                        const std::string src = entry.file + ":" + std::to_string(entry.line);
                        ImGui::SetClipboardText(src.c_str());
                    }
                    ImGui::EndPopup();
                }

                // Subtle alternating stripe & colored left accent.
                if (!selected && (i % 2 == 1))
                {
                    draw->AddRectFilled(rowPos, rowMax, IM_COL32(255, 255, 255, 6));
                }
                const ImU32 accentCol = LevelIconColor(entry.level);
                draw->AddRectFilled(rowPos, ImVec2(rowPos.x + 2.5f, rowMax.y),
                    entry.level == CrashOut::Debug::LogLevel::Info ? (accentCol & 0x00FFFFFF) | 0x66000000 : accentCol);

                const float iconSize = 13.0f;
                const ImVec2 iconMin(rowPos.x + 8.0f, rowPos.y + (rowHeight - iconSize) * 0.5f);
                EditorTheme::DrawIcon(draw, iconMin, ImVec2(iconMin.x + iconSize, iconMin.y + iconSize),
                    LevelIcon(entry.level), accentCol);

                float badgeReserve = 8.0f;
                if (item.count > 1)
                {
                    const std::string countText = std::to_string(item.count);
                    const ImVec2 countSize = ImGui::CalcTextSize(countText.c_str());
                    const float pillW = (std::max)(20.0f, countSize.x + 10.0f);
                    const ImVec2 pMin(rowMax.x - pillW - 6.0f, rowPos.y + 3.0f);
                    const ImVec2 pMax(rowMax.x - 6.0f, rowMax.y - 3.0f);
                    draw->AddRectFilled(pMin, pMax, IM_COL32(58, 62, 72, 235), 8.0f);
                    draw->AddText(ImVec2(pMin.x + (pillW - countSize.x) * 0.5f, pMin.y + (16.0f - countSize.y) * 0.5f),
                        IM_COL32(230, 234, 240, 255), countText.c_str());
                    badgeReserve = pillW + 14.0f;
                }

                const std::string lineText = "[" + entry.timestamp + "] [" + entry.category + "] " + FirstLine(entry.message);
                const ImVec2 textPos(iconMin.x + iconSize + 7.0f, rowPos.y + (rowHeight - ImGui::GetFontSize()) * 0.5f);
                draw->PushClipRect(rowPos, ImVec2(rowMax.x - badgeReserve, rowMax.y), true);
                draw->AddText(textPos, ImGui::GetColorU32(LevelColor(entry.level)), lineText.c_str());
                draw->PopClipRect();

                ImGui::PopID();
            }
            if (myScrollToBottom)
            {
                ImGui::SetScrollHereY(1.0f);
                myScrollToBottom = false;
            }
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();

    // Detail pane for selected entry (full multi-line error / stack / source).
    if (hasSelection)
    {
        ImGui::PushStyleColor(ImGuiCol_ChildBg, EditorTheme::Colors::PANEL_ELEVATED);
        if (ImGui::BeginChild("##ConsoleDetail", ImVec2(0.0f, detailHeight), true))
        {
            if (!mySelectedSource.empty())
            {
                ImGui::TextDisabled("Source: %s", mySelectedSource.c_str());
                ImGui::SameLine();
            }
            if (ImGui::SmallButton("Copy"))
            {
                ImGui::SetClipboardText(mySelectedDetail.c_str());
            }
            const float textH = (std::max)(24.0f, ImGui::GetContentRegionAvail().y);
            ImGui::InputTextMultiline("##ConsoleDetailText",
                const_cast<char*>(mySelectedDetail.c_str()),
                mySelectedDetail.size() + 1,
                ImVec2(-1.0f, textH),
                ImGuiInputTextFlags_ReadOnly);
        }
        ImGui::EndChild();
        ImGui::PopStyleColor();
    }

    // Bottom quick print / command bar.
    {
        const float sendWidth = 54.0f;
        ImGui::SetNextItemWidth((std::max)(80.0f, ImGui::GetContentRegionAvail().x - sendWidth - 6.0f));
        const bool enterPressed = ImGui::InputTextWithHint(
            "##ConsoleInput",
            "Print to console or type command (help, clear, warn ..., error ...)...",
            myCommandInput.data(),
            myCommandInput.size(),
            ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::SameLine(0.0f, 6.0f);
        const bool sendClicked = ImGui::Button("Print", ImVec2(sendWidth, 0.0f));
        if (enterPressed || sendClicked)
        {
            const std::string cmd(myCommandInput.data());
            if (!cmd.empty())
            {
                ExecuteCommand(cmd);
                myCommandInput[0] = '\0';
                if (enterPressed)
                {
                    ImGui::SetKeyboardFocusHere(-1);
                }
            }
        }
    }

    ImGui::End();
}
