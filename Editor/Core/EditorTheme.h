#pragma once

#include <imgui.h>
#include <imgui_internal.h>
#include <algorithm>
#include <iostream>
#include <cctype>
#include <cmath>
#include <chrono>
#include <exception>
#include <filesystem>
#include <functional>
#include <future>
#include <string>
#include <string_view>
#include <typeindex>
#include "Ecs/Components.h"
#include "Scripting/ScriptComponent.h"

namespace EditorTheme
{
    // Monochrome dark-gray theme with semantic active/deactive state colors only.
    struct Colors
    {
        static inline constexpr ImVec4 CANVAS = { 0.086f, 0.086f, 0.086f, 1.0f };
        static inline constexpr ImVec4 PANEL_BG = { 0.145f, 0.145f, 0.145f, 1.0f };
        static inline constexpr ImVec4 PANEL_ELEVATED = { 0.188f, 0.188f, 0.188f, 1.0f };
        static inline constexpr ImVec4 CARD_HEADER = { 0.196f, 0.196f, 0.196f, 1.0f };
        static inline constexpr ImVec4 CARD_HEADER_HOVER = { 0.242f, 0.242f, 0.242f, 1.0f };
        static inline constexpr ImVec4 CARD_BODY = { 0.160f, 0.160f, 0.160f, 1.0f };
        static inline constexpr ImVec4 INPUT_BG = { 0.105f, 0.105f, 0.105f, 1.0f };
        static inline constexpr ImVec4 INPUT_BG_HOVER = { 0.135f, 0.135f, 0.135f, 1.0f };
        static inline constexpr ImVec4 BORDER = { 0.075f, 0.075f, 0.075f, 1.0f };
        static inline constexpr ImVec4 BORDER_SUBTLE = { 0.265f, 0.265f, 0.265f, 1.0f };
        static inline constexpr ImVec4 TEXT_PRIMARY = { 0.875f, 0.875f, 0.875f, 1.0f };
        static inline constexpr ImVec4 TEXT_MUTED = { 0.545f, 0.545f, 0.545f, 1.0f };
        static inline constexpr ImVec4 ACCENT = { 0.340f, 0.340f, 0.340f, 1.0f };
        static inline constexpr ImVec4 ACCENT_HOVER = { 0.425f, 0.425f, 0.425f, 1.0f };
        static inline constexpr ImVec4 ACCENT_SOFT = { 0.285f, 0.285f, 0.285f, 1.0f };
        static inline constexpr ImVec4 PLAY_GREEN = { 0.247f, 0.643f, 0.388f, 1.0f };
        static inline constexpr ImVec4 PLAY_GREEN_HOVER = { 0.298f, 0.725f, 0.451f, 1.0f };
        static inline constexpr ImVec4 STOP_RED = { 0.831f, 0.286f, 0.286f, 1.0f };
        static inline constexpr ImVec4 STOP_RED_HOVER = { 0.902f, 0.361f, 0.361f, 1.0f };
        static inline constexpr ImVec4 WARNING_AMBER = { 0.925f, 0.635f, 0.216f, 1.0f };
        static inline constexpr ImVec4 PREFAB_BLUE = { 0.620f, 0.620f, 0.620f, 1.0f };

        static inline constexpr ImU32 ICON = IM_COL32(158, 158, 158, 255);
        static inline constexpr ImU32 ICON_ACTIVE = IM_COL32(232, 232, 232, 255);
        static inline constexpr ImU32 ICON_DISABLED = IM_COL32(96, 96, 96, 180);

        static inline constexpr ImU32 AXIS_X = IM_COL32(204, 65, 65, 255);
        static inline constexpr ImU32 AXIS_Y = IM_COL32(78, 168, 84, 255);
        static inline constexpr ImU32 AXIS_Z = IM_COL32(62, 132, 219, 255);
        static inline constexpr ImU32 AXIS_W = IM_COL32(142, 142, 142, 255);
    };

    inline ImFont*& BoldFontSlot()
    {
        static ImFont* locBoldFont = nullptr;
        return locBoldFont;
    }

    inline ImFont* GetBoldFont()
    {
        return BoldFontSlot() ? BoldFontSlot() : ImGui::GetFont();
    }

    inline void LoadFonts()
    {
        ImGuiIO& io = ImGui::GetIO();
        const std::filesystem::path regularPath = L"C:\\Windows\\Fonts\\segoeui.ttf";
        const std::filesystem::path boldPath = L"C:\\Windows\\Fonts\\seguisb.ttf";
        if (std::filesystem::exists(regularPath))
        {
            ImFontConfig config;
            config.OversampleH = 2;
            config.OversampleV = 2;
            io.Fonts->AddFontFromFileTTF(regularPath.string().c_str(), 15.0f, &config);
        }
        if (std::filesystem::exists(boldPath))
        {
            ImFontConfig config;
            config.OversampleH = 2;
            config.OversampleV = 2;
            BoldFontSlot() = io.Fonts->AddFontFromFileTTF(boldPath.string().c_str(), 15.0f, &config);
        }
    }

    inline void ApplyCrashOutTheme()
    {
        ImGuiStyle& style = ImGui::GetStyle();
        style.WindowPadding = ImVec2(8.0f, 7.0f);
        style.FramePadding = ImVec2(6.0f, 4.0f);
        style.CellPadding = ImVec2(5.0f, 3.0f);
        style.ItemSpacing = ImVec2(6.0f, 4.0f);
        style.ItemInnerSpacing = ImVec2(5.0f, 4.0f);
        style.IndentSpacing = 14.0f;
        style.ScrollbarSize = 12.0f;
        style.GrabMinSize = 10.0f;

        style.WindowRounding = 0.0f;
        style.ChildRounding = 3.0f;
        style.FrameRounding = 3.0f;
        style.PopupRounding = 4.0f;
        style.ScrollbarRounding = 6.0f;
        style.GrabRounding = 2.0f;
        style.TabRounding = 3.0f;

        style.WindowBorderSize = 1.0f;
        style.ChildBorderSize = 1.0f;
        style.PopupBorderSize = 1.0f;
        style.FrameBorderSize = 1.0f;
        style.TabBorderSize = 0.0f;
        style.TabBarBorderSize = 1.0f;
        style.SeparatorTextBorderSize = 1.0f;
        style.SeparatorTextAlign = ImVec2(0.0f, 0.5f);
        style.SeparatorTextPadding = ImVec2(8.0f, 3.0f);
        style.WindowTitleAlign = ImVec2(0.02f, 0.5f);
        style.ButtonTextAlign = ImVec2(0.5f, 0.5f);

        ImVec4* colors = style.Colors;
        colors[ImGuiCol_Text] = Colors::TEXT_PRIMARY;
        colors[ImGuiCol_TextDisabled] = Colors::TEXT_MUTED;
        colors[ImGuiCol_WindowBg] = Colors::PANEL_BG;
        colors[ImGuiCol_ChildBg] = Colors::CARD_BODY;
        colors[ImGuiCol_PopupBg] = ImVec4(0.130f, 0.130f, 0.130f, 0.98f);
        colors[ImGuiCol_Border] = Colors::BORDER;
        colors[ImGuiCol_BorderShadow] = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);

        colors[ImGuiCol_FrameBg] = Colors::INPUT_BG;
        colors[ImGuiCol_FrameBgHovered] = Colors::INPUT_BG_HOVER;
        colors[ImGuiCol_FrameBgActive] = ImVec4(0.185f, 0.185f, 0.185f, 1.0f);

        colors[ImGuiCol_TitleBg] = Colors::CANVAS;
        colors[ImGuiCol_TitleBgActive] = ImVec4(0.120f, 0.120f, 0.120f, 1.0f);
        colors[ImGuiCol_TitleBgCollapsed] = Colors::CANVAS;
        colors[ImGuiCol_MenuBarBg] = Colors::CANVAS;

        colors[ImGuiCol_ScrollbarBg] = ImVec4(0.110f, 0.110f, 0.110f, 0.70f);
        colors[ImGuiCol_ScrollbarGrab] = ImVec4(0.300f, 0.300f, 0.300f, 1.0f);
        colors[ImGuiCol_ScrollbarGrabHovered] = ImVec4(0.390f, 0.390f, 0.390f, 1.0f);
        colors[ImGuiCol_ScrollbarGrabActive] = ImVec4(0.480f, 0.480f, 0.480f, 1.0f);

        colors[ImGuiCol_CheckMark] = ImVec4(0.860f, 0.860f, 0.860f, 1.0f);
        colors[ImGuiCol_SliderGrab] = ImVec4(0.430f, 0.430f, 0.430f, 1.0f);
        colors[ImGuiCol_SliderGrabActive] = ImVec4(0.600f, 0.600f, 0.600f, 1.0f);

        colors[ImGuiCol_Button] = ImVec4(0.245f, 0.245f, 0.245f, 1.0f);
        colors[ImGuiCol_ButtonHovered] = ImVec4(0.305f, 0.305f, 0.305f, 1.0f);
        colors[ImGuiCol_ButtonActive] = Colors::ACCENT;

        colors[ImGuiCol_Header] = Colors::ACCENT_SOFT;
        colors[ImGuiCol_HeaderHovered] = ImVec4(0.320f, 0.320f, 0.320f, 0.90f);
        colors[ImGuiCol_HeaderActive] = Colors::ACCENT;

        colors[ImGuiCol_Separator] = ImVec4(0.095f, 0.095f, 0.095f, 1.0f);
        colors[ImGuiCol_SeparatorHovered] = Colors::ACCENT;
        colors[ImGuiCol_SeparatorActive] = Colors::ACCENT_HOVER;

        colors[ImGuiCol_ResizeGrip] = ImVec4(0.28f, 0.28f, 0.28f, 0.35f);
        colors[ImGuiCol_ResizeGripHovered] = Colors::ACCENT;
        colors[ImGuiCol_ResizeGripActive] = Colors::ACCENT_HOVER;

        colors[ImGuiCol_Tab] = ImVec4(0.115f, 0.115f, 0.115f, 1.0f);
        colors[ImGuiCol_TabHovered] = ImVec4(0.225f, 0.225f, 0.225f, 1.0f);
        colors[ImGuiCol_TabSelected] = Colors::PANEL_BG;
        colors[ImGuiCol_TabSelectedOverline] = ImVec4(0.50f, 0.50f, 0.50f, 1.0f);
        colors[ImGuiCol_TabDimmed] = ImVec4(0.105f, 0.105f, 0.105f, 1.0f);
        colors[ImGuiCol_TabDimmedSelected] = ImVec4(0.165f, 0.165f, 0.165f, 1.0f);
        colors[ImGuiCol_TabDimmedSelectedOverline] = ImVec4(0.32f, 0.32f, 0.32f, 1.0f);

        colors[ImGuiCol_DockingPreview] = ImVec4(0.450f, 0.450f, 0.450f, 0.40f);
        colors[ImGuiCol_DockingEmptyBg] = Colors::CANVAS;

        colors[ImGuiCol_PlotLines] = ImVec4(0.720f, 0.720f, 0.720f, 1.0f);
        colors[ImGuiCol_PlotHistogram] = Colors::WARNING_AMBER;
        colors[ImGuiCol_TableHeaderBg] = Colors::CARD_HEADER;
        colors[ImGuiCol_TableBorderStrong] = Colors::BORDER;
        colors[ImGuiCol_TableBorderLight] = ImVec4(0.21f, 0.21f, 0.21f, 1.0f);
        colors[ImGuiCol_TextSelectedBg] = ImVec4(0.380f, 0.380f, 0.380f, 0.45f);
        colors[ImGuiCol_DragDropTarget] = ImVec4(0.750f, 0.750f, 0.750f, 0.90f);
        colors[ImGuiCol_NavCursor] = Colors::ACCENT_HOVER;
    }

    // Turns camelCase component field names into readable Unity-style labels.
    inline std::string HumanizeLabel(std::string_view aName)
    {
        if (aName == "fov")
        {
            return "FOV";
        }
        if (aName == "ui")
        {
            return "UI";
        }
        if (aName == "spatial3D")
        {
            return "Spatial 3D";
        }
        if (aName == "postFx")
        {
            return "Post FX";
        }
        if (aName == "autoExposure")
        {
            return "Auto Exposure";
        }
        std::string result;
        result.reserve(aName.size() + 4);
        for (size_t index = 0; index < aName.size(); ++index)
        {
            const char current = aName[index];
            if (current == '_')
            {
                if (!result.empty() && result.back() != ' ')
                {
                    result.push_back(' ');
                }
                continue;
            }
            const bool isUpper = std::isupper(static_cast<unsigned char>(current)) != 0;
            const bool prevLower = index > 0 && std::islower(static_cast<unsigned char>(aName[index - 1])) != 0;
            const bool nextLower = index + 1 < aName.size() && std::islower(static_cast<unsigned char>(aName[index + 1])) != 0;
            if (index > 0 && isUpper && (prevLower || (std::isupper(static_cast<unsigned char>(aName[index - 1])) != 0 && nextLower)))
            {
                result.push_back(' ');
            }
            if (index == 0)
            {
                result.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(current))));
            }
            else
            {
                result.push_back(current);
            }
        }
        return result;
    }

    enum class IconKind
    {
        Move,
        Rotate,
        Scale,
        Play,
        Stop,
        Cancel,
        Camera,
        Gizmos,
        Build,
        Fullscreen,
        Stats,
        Scene,
        Prefab,
        Gear,
        MoreDots,
        Plus,
        Refresh,
        Cube,
        Transform,
        Material,
        LightDir,
        LightPoint,
        LightSpot,
        BoxCollider,
        SphereCollider,
        MeshCollider,
        TerrainCollider,
        Audio,
        Particles,
        Terrain,
        Animator,
        UICanvas,
        PostFX,
        Script,
        Tag,
        Console,
        Info,
        Warning,
        Error,
        Count
    };

    inline void DrawIcon(ImDrawList* aDrawList, ImVec2 aMin, ImVec2 aMax, IconKind aKind, ImU32 aColor)
    {
        const float size = (std::min)(aMax.x - aMin.x, aMax.y - aMin.y);
        const ImVec2 c((aMin.x + aMax.x) * 0.5f, (aMin.y + aMax.y) * 0.5f);
        const float r = size * 0.42f;
        const float thick = (std::max)(1.3f, size * 0.095f);

        auto pt = [&](float aX, float aY)
        {
            return ImVec2(c.x + aX * r, c.y + aY * r);
        };

        switch (aKind)
        {
        case IconKind::Move:
        {
            // 4-way crosshair arrows.
            aDrawList->AddLine(pt(-0.92f, 0.0f), pt(0.92f, 0.0f), aColor, thick);
            aDrawList->AddLine(pt(0.0f, -0.92f), pt(0.0f, 0.92f), aColor, thick);
            aDrawList->AddTriangleFilled(pt(0.0f, -1.08f), pt(-0.34f, -0.58f), pt(0.34f, -0.58f), aColor);
            aDrawList->AddTriangleFilled(pt(0.0f, 1.08f), pt(-0.34f, 0.58f), pt(0.34f, 0.58f), aColor);
            aDrawList->AddTriangleFilled(pt(-1.08f, 0.0f), pt(-0.58f, -0.34f), pt(-0.58f, 0.34f), aColor);
            aDrawList->AddTriangleFilled(pt(1.08f, 0.0f), pt(0.58f, -0.34f), pt(0.58f, 0.34f), aColor);
            break;
        }
        case IconKind::Rotate:
        {
            aDrawList->PathArcTo(c, r * 0.78f, 0.55f, 5.45f, 20);
            aDrawList->PathStroke(aColor, 0, thick);
            aDrawList->AddTriangleFilled(pt(0.68f, -0.82f), pt(0.98f, -0.28f), pt(0.28f, -0.45f), aColor);
            break;
        }
        case IconKind::Scale:
        {
            // Small cube anchored bottom-left with diagonal resize arrow top-right.
            aDrawList->AddRectFilled(pt(-0.92f, 0.16f), pt(-0.16f, 0.92f), aColor, 1.5f);
            aDrawList->AddLine(pt(-0.10f, 0.10f), pt(0.76f, -0.76f), aColor, thick);
            aDrawList->AddTriangleFilled(pt(0.98f, -0.98f), pt(0.28f, -0.84f), pt(0.84f, -0.28f), aColor);
            aDrawList->AddRect(pt(-0.92f, -0.92f), pt(0.92f, 0.92f), (aColor & 0x00FFFFFF) | 0x55000000, 1.5f, 0, 1.0f);
            break;
        }
        case IconKind::Play:
        {
            aDrawList->AddTriangleFilled(pt(-0.48f, -0.78f), pt(-0.48f, 0.78f), pt(0.84f, 0.0f), aColor);
            break;
        }
        case IconKind::Stop:
        {
            aDrawList->AddRectFilled(pt(-0.66f, -0.66f), pt(0.66f, 0.66f), aColor, 2.0f);
            break;
        }
        case IconKind::Cancel:
        {
            aDrawList->AddCircle(c, r * 0.90f, aColor, 20, thick);
            aDrawList->AddLine(pt(-0.40f, -0.40f), pt(0.40f, 0.40f), aColor, thick);
            aDrawList->AddLine(pt(-0.40f, 0.40f), pt(0.40f, -0.40f), aColor, thick);
            break;
        }
        case IconKind::Camera:
        {
            aDrawList->AddRectFilled(pt(-0.92f, -0.48f), pt(0.32f, 0.50f), aColor, 2.0f);
            aDrawList->AddTriangleFilled(pt(0.26f, 0.0f), pt(0.96f, -0.48f), pt(0.96f, 0.50f), aColor);
            break;
        }
        case IconKind::Gizmos:
        case IconKind::BoxCollider:
        {
            // Wireframe isometric cube.
            const ImVec2 top = pt(0.0f, -0.92f);
            const ImVec2 topRight = pt(0.84f, -0.44f);
            const ImVec2 topLeft = pt(-0.84f, -0.44f);
            const ImVec2 mid = pt(0.0f, 0.04f);
            const ImVec2 botRight = pt(0.84f, 0.48f);
            const ImVec2 botLeft = pt(-0.84f, 0.48f);
            const ImVec2 bot = pt(0.0f, 0.94f);
            aDrawList->AddLine(top, topRight, aColor, thick);
            aDrawList->AddLine(topRight, botRight, aColor, thick);
            aDrawList->AddLine(botRight, bot, aColor, thick);
            aDrawList->AddLine(bot, botLeft, aColor, thick);
            aDrawList->AddLine(botLeft, topLeft, aColor, thick);
            aDrawList->AddLine(topLeft, top, aColor, thick);
            aDrawList->AddLine(topLeft, mid, aColor, thick * 0.85f);
            aDrawList->AddLine(topRight, mid, aColor, thick * 0.85f);
            aDrawList->AddLine(bot, mid, aColor, thick * 0.85f);
            break;
        }
        case IconKind::Build:
        {
            // Stylized wrench/bolt combo.
            aDrawList->AddLine(pt(-0.72f, 0.72f), pt(0.45f, -0.45f), aColor, thick * 1.45f);
            aDrawList->AddCircleFilled(pt(0.46f, -0.46f), r * 0.42f, aColor, 14);
            aDrawList->AddCircleFilled(pt(0.58f, -0.58f), r * 0.19f, IM_COL32(34, 34, 34, 255), 10);
            break;
        }
        case IconKind::Fullscreen:
        {
            const float d = 0.86f;
            const float s = 0.36f;
            aDrawList->AddLine(pt(-d, -d), pt(-d + s, -d), aColor, thick);
            aDrawList->AddLine(pt(-d, -d), pt(-d, -d + s), aColor, thick);
            aDrawList->AddLine(pt(d, -d), pt(d - s, -d), aColor, thick);
            aDrawList->AddLine(pt(d, -d), pt(d, -d + s), aColor, thick);
            aDrawList->AddLine(pt(-d, d), pt(-d + s, d), aColor, thick);
            aDrawList->AddLine(pt(-d, d), pt(-d, d - s), aColor, thick);
            aDrawList->AddLine(pt(d, d), pt(d - s, d), aColor, thick);
            aDrawList->AddLine(pt(d, d), pt(d, d - s), aColor, thick);
            break;
        }
        case IconKind::Stats:
        {
            aDrawList->AddRectFilled(pt(-0.82f, 0.08f), pt(-0.36f, 0.86f), aColor, 1.0f);
            aDrawList->AddRectFilled(pt(-0.22f, -0.48f), pt(0.24f, 0.86f), aColor, 1.0f);
            aDrawList->AddRectFilled(pt(0.38f, -0.84f), pt(0.84f, 0.86f), aColor, 1.0f);
            break;
        }
        case IconKind::Scene:
        {
            aDrawList->AddRect(pt(-0.92f, -0.72f), pt(0.92f, 0.72f), aColor, 1.5f, 0, thick);
            aDrawList->AddTriangleFilled(pt(-0.74f, 0.56f), pt(-0.18f, -0.18f), pt(0.26f, 0.56f), aColor);
            aDrawList->AddTriangleFilled(pt(0.02f, 0.56f), pt(0.42f, 0.02f), pt(0.76f, 0.56f), aColor);
            break;
        }
        case IconKind::Prefab:
        case IconKind::Cube:
        {
            // Filled isometric Unity-style cube.
            const ImVec2 top = pt(0.0f, -0.92f);
            const ImVec2 right = pt(0.84f, -0.44f);
            const ImVec2 left = pt(-0.84f, -0.44f);
            const ImVec2 mid = pt(0.0f, 0.04f);
            const ImVec2 botRight = pt(0.84f, 0.48f);
            const ImVec2 botLeft = pt(-0.84f, 0.48f);
            const ImVec2 bot = pt(0.0f, 0.94f);
            const ImU32 red = (aColor & 0xFF);
            const ImU32 grn = (aColor >> 8) & 0xFF;
            const ImU32 blu = (aColor >> 16) & 0xFF;
            const ImU32 alp = (aColor >> 24) & 0xFF;
            const ImU32 shadeLeft = IM_COL32(static_cast<int>(red * 0.72f), static_cast<int>(grn * 0.72f), static_cast<int>(blu * 0.72f), alp);
            const ImU32 shadeRight = IM_COL32(static_cast<int>(red * 0.52f), static_cast<int>(grn * 0.52f), static_cast<int>(blu * 0.52f), alp);
            aDrawList->AddQuadFilled(top, right, mid, left, aColor);
            aDrawList->AddQuadFilled(left, mid, bot, botLeft, shadeLeft);
            aDrawList->AddQuadFilled(mid, right, botRight, bot, shadeRight);
            break;
        }
        case IconKind::Gear:
        {
            aDrawList->AddCircle(c, r * 0.52f, aColor, 16, thick * 1.15f);
            for (int tooth = 0; tooth < 8; ++tooth)
            {
                const float angle = tooth * (3.14159265f * 0.25f);
                const float cs = std::cos(angle);
                const float sn = std::sin(angle);
                aDrawList->AddLine(pt(cs * 0.62f, sn * 0.62f), pt(cs * 0.96f, sn * 0.96f), aColor, thick * 1.25f);
            }
            break;
        }
        case IconKind::MoreDots:
        {
            const float dotR = (std::max)(1.35f, r * 0.20f);
            aDrawList->AddCircleFilled(pt(0.0f, -0.58f), dotR, aColor, 10);
            aDrawList->AddCircleFilled(pt(0.0f, 0.0f), dotR, aColor, 10);
            aDrawList->AddCircleFilled(pt(0.0f, 0.58f), dotR, aColor, 10);
            break;
        }
        case IconKind::Plus:
        {
            aDrawList->AddLine(pt(-0.74f, 0.0f), pt(0.74f, 0.0f), aColor, thick * 1.2f);
            aDrawList->AddLine(pt(0.0f, -0.74f), pt(0.0f, 0.74f), aColor, thick * 1.2f);
            break;
        }
        case IconKind::Refresh:
        {
            aDrawList->PathArcTo(c, r * 0.76f, 0.35f, 5.25f, 18);
            aDrawList->PathStroke(aColor, 0, thick);
            aDrawList->AddTriangleFilled(pt(0.68f, -0.78f), pt(0.96f, -0.22f), pt(0.28f, -0.44f), aColor);
            break;
        }
        case IconKind::Transform:
        {
            aDrawList->AddLine(pt(-0.55f, 0.55f), pt(-0.55f, -0.72f), aColor, thick);
            aDrawList->AddLine(pt(-0.55f, 0.55f), pt(0.76f, 0.55f), aColor, thick);
            aDrawList->AddLine(pt(-0.55f, 0.55f), pt(0.18f, -0.05f), aColor, thick);
            aDrawList->AddCircleFilled(pt(-0.55f, 0.55f), r * 0.22f, aColor, 10);
            break;
        }
        case IconKind::Material:
        {
            aDrawList->AddCircleFilled(c, r * 0.85f, aColor, 20);
            aDrawList->AddCircleFilled(pt(-0.28f, -0.30f), r * 0.26f, IM_COL32(235, 235, 235, 110), 12);
            break;
        }
        case IconKind::LightDir:
        {
            aDrawList->AddCircleFilled(c, r * 0.42f, aColor, 16);
            for (int ray = 0; ray < 8; ++ray)
            {
                const float angle = ray * (3.14159265f * 0.25f);
                const float cs = std::cos(angle);
                const float sn = std::sin(angle);
                aDrawList->AddLine(pt(cs * 0.62f, sn * 0.62f), pt(cs * 0.96f, sn * 0.96f), aColor, thick);
            }
            break;
        }
        case IconKind::LightPoint:
        {
            aDrawList->AddCircle(c, r * 0.88f, (aColor & 0x00FFFFFF) | 0x80000000, 18, thick * 0.85f);
            aDrawList->AddCircleFilled(c, r * 0.42f, aColor, 14);
            break;
        }
        case IconKind::LightSpot:
        {
            aDrawList->AddTriangle(pt(-0.78f, -0.58f), pt(0.86f, 0.12f), pt(-0.12f, 0.86f), aColor, thick);
            aDrawList->AddCircleFilled(pt(-0.52f, -0.36f), r * 0.24f, aColor, 10);
            break;
        }
        case IconKind::SphereCollider:
        {
            aDrawList->AddCircle(c, r * 0.85f, aColor, 20, thick);
            aDrawList->AddEllipse(c, ImVec2(r * 0.85f, r * 0.34f), aColor, 0.0f, 16, thick * 0.8f);
            break;
        }
        case IconKind::MeshCollider:
        {
            aDrawList->AddTriangle(pt(0.0f, -0.88f), pt(0.88f, 0.72f), pt(-0.88f, 0.72f), aColor, thick);
            aDrawList->AddLine(pt(0.0f, -0.88f), pt(0.0f, 0.72f), aColor, thick * 0.8f);
            break;
        }
        case IconKind::TerrainCollider:
        case IconKind::Terrain:
        {
            aDrawList->AddTriangleFilled(pt(-0.92f, 0.74f), pt(-0.24f, -0.52f), pt(0.36f, 0.74f), aColor);
            aDrawList->AddTriangleFilled(pt(-0.08f, 0.74f), pt(0.42f, -0.14f), pt(0.92f, 0.74f), aColor);
            break;
        }
        case IconKind::Audio:
        {
            aDrawList->AddRectFilled(pt(-0.88f, -0.30f), pt(-0.40f, 0.30f), aColor, 1.0f);
            aDrawList->AddTriangleFilled(pt(-0.48f, -0.26f), pt(0.18f, -0.78f), pt(0.18f, 0.78f), aColor);
            aDrawList->PathArcTo(pt(0.12f, 0.0f), r * 0.45f, -0.85f, 0.85f, 10);
            aDrawList->PathStroke(aColor, 0, thick);
            aDrawList->PathArcTo(pt(0.12f, 0.0f), r * 0.78f, -0.85f, 0.85f, 12);
            aDrawList->PathStroke(aColor, 0, thick * 0.9f);
            break;
        }
        case IconKind::Particles:
        {
            aDrawList->AddCircleFilled(pt(-0.48f, 0.42f), r * 0.24f, aColor, 10);
            aDrawList->AddCircleFilled(pt(0.16f, 0.06f), r * 0.28f, aColor, 10);
            aDrawList->AddCircleFilled(pt(0.56f, -0.50f), r * 0.22f, aColor, 10);
            aDrawList->AddCircleFilled(pt(-0.24f, -0.44f), r * 0.16f, aColor, 8);
            break;
        }
        case IconKind::Animator:
        {
            aDrawList->AddRect(pt(-0.88f, -0.68f), pt(0.88f, 0.68f), aColor, 2.0f, 0, thick);
            aDrawList->AddTriangleFilled(pt(-0.24f, -0.38f), pt(-0.24f, 0.38f), pt(0.42f, 0.0f), aColor);
            break;
        }
        case IconKind::UICanvas:
        {
            aDrawList->AddRect(pt(-0.88f, -0.72f), pt(0.88f, 0.72f), aColor, 2.0f, 0, thick);
            aDrawList->AddRectFilled(pt(-0.62f, -0.42f), pt(0.62f, -0.14f), aColor, 1.0f);
            aDrawList->AddRectFilled(pt(-0.62f, 0.08f), pt(0.06f, 0.44f), aColor, 1.0f);
            break;
        }
        case IconKind::PostFX:
        {
            aDrawList->AddLine(pt(-0.82f, -0.48f), pt(0.82f, -0.48f), aColor, thick * 0.85f);
            aDrawList->AddLine(pt(-0.82f, 0.0f), pt(0.82f, 0.0f), aColor, thick * 0.85f);
            aDrawList->AddLine(pt(-0.82f, 0.48f), pt(0.82f, 0.48f), aColor, thick * 0.85f);
            aDrawList->AddCircleFilled(pt(-0.26f, -0.48f), r * 0.24f, aColor, 10);
            aDrawList->AddCircleFilled(pt(0.36f, 0.0f), r * 0.24f, aColor, 10);
            aDrawList->AddCircleFilled(pt(-0.10f, 0.48f), r * 0.24f, aColor, 10);
            break;
        }
        case IconKind::Script:
        {
            aDrawList->AddLine(pt(-0.26f, -0.58f), pt(-0.84f, 0.0f), aColor, thick);
            aDrawList->AddLine(pt(-0.84f, 0.0f), pt(-0.26f, 0.58f), aColor, thick);
            aDrawList->AddLine(pt(0.26f, -0.58f), pt(0.84f, 0.0f), aColor, thick);
            aDrawList->AddLine(pt(0.84f, 0.0f), pt(0.26f, 0.58f), aColor, thick);
            break;
        }
        case IconKind::Tag:
        {
            aDrawList->AddRect(pt(-0.82f, -0.58f), pt(0.82f, 0.58f), aColor, 2.0f, 0, thick);
            break;
        }
        case IconKind::Console:
        {
            aDrawList->AddRect(pt(-0.90f, -0.70f), pt(0.90f, 0.70f), aColor, 2.0f, 0, thick);
            aDrawList->AddLine(pt(-0.56f, -0.26f), pt(-0.20f, 0.04f), aColor, thick);
            aDrawList->AddLine(pt(-0.20f, 0.04f), pt(-0.56f, 0.34f), aColor, thick);
            aDrawList->AddLine(pt(0.02f, 0.34f), pt(0.56f, 0.34f), aColor, thick);
            break;
        }
        case IconKind::Info:
        {
            aDrawList->AddCircle(c, r * 0.86f, aColor, 18, thick);
            aDrawList->AddCircleFilled(pt(0.0f, -0.40f), (std::max)(1.2f, r * 0.16f), aColor, 10);
            aDrawList->AddLine(pt(0.0f, -0.05f), pt(0.0f, 0.50f), aColor, thick);
            break;
        }
        case IconKind::Warning:
        {
            aDrawList->AddTriangleFilled(pt(0.0f, -0.88f), pt(0.92f, 0.76f), pt(-0.92f, 0.76f), aColor);
            const ImU32 dark = IM_COL32(24, 24, 28, 255);
            aDrawList->AddLine(pt(0.0f, -0.34f), pt(0.0f, 0.22f), dark, thick * 1.1f);
            aDrawList->AddCircleFilled(pt(0.0f, 0.50f), (std::max)(1.2f, r * 0.15f), dark, 10);
            break;
        }
        case IconKind::Error:
        {
            aDrawList->AddCircleFilled(c, r * 0.86f, aColor, 18);
            const ImU32 light = IM_COL32(250, 245, 245, 255);
            aDrawList->AddLine(pt(-0.36f, -0.36f), pt(0.36f, 0.36f), light, thick * 1.1f);
            aDrawList->AddLine(pt(0.36f, -0.36f), pt(-0.36f, 0.36f), light, thick * 1.1f);
            break;
        }
        default:
        {
            break;
        }
        }
    }

    inline void GetComponentIconInfo(std::type_index aType, IconKind& outKind, ImU32& outColor)
    {
        outColor = Colors::ICON;
        if (aType == typeid(TransformComponent))
        {
            outKind = IconKind::Transform;
        }
        else if (aType == typeid(MeshComponent))
        {
            outKind = IconKind::Cube;
        }
        else if (aType == typeid(MaterialComponent))
        {
            outKind = IconKind::Material;
        }
        else if (aType == typeid(CameraComponent))
        {
            outKind = IconKind::Camera;
        }
        else if (aType == typeid(PostProcessComponent))
        {
            outKind = IconKind::PostFX;
        }
        else if (aType == typeid(DirectionalLightComponent))
        {
            outKind = IconKind::LightDir;
        }
        else if (aType == typeid(PointLightComponent))
        {
            outKind = IconKind::LightPoint;
        }
        else if (aType == typeid(SpotLightComponent))
        {
            outKind = IconKind::LightSpot;
        }
        else if (aType == typeid(BoxColliderComponent) || aType == typeid(StandaloneBoxColliderComponent))
        {
            outKind = IconKind::BoxCollider;
        }
        else if (aType == typeid(SphereColliderComponent))
        {
            outKind = IconKind::SphereCollider;
        }
        else if (aType == typeid(MeshColliderComponent))
        {
            outKind = IconKind::MeshCollider;
        }
        else if (aType == typeid(TerrainColliderComponent))
        {
            outKind = IconKind::TerrainCollider;
        }
        else if (aType == typeid(TerrainComponent))
        {
            outKind = IconKind::Terrain;
        }
        else if (aType == typeid(TerrainObjectComponent))
        {
            outKind = IconKind::BoxCollider;
        }
        else if (aType == typeid(TerrainSplineComponent))
        {
            outKind = IconKind::Terrain;
        }
        else if (aType == typeid(InGameStatsComponent))
        {
            outKind = IconKind::Stats;
        }
        else if (aType == typeid(AudioSourceComponent))
        {
            outKind = IconKind::Audio;
        }
        else if (aType == typeid(ParticleSystemComponent))
        {
            outKind = IconKind::Particles;
        }
        else if (aType == typeid(AnimatorComponent))
        {
            outKind = IconKind::Animator;
        }
        else if (aType == typeid(UICanvasComponent))
        {
            outKind = IconKind::UICanvas;
        }
        else if (aType == typeid(CrashOut::ScriptComponent))
        {
            outKind = IconKind::Script;
        }
        else
        {
            outKind = IconKind::Cube;
        }
    }

    inline void VerticalDivider(float aHeight = 22.0f)
    {
        ImGui::SameLine(0.0f, 8.0f);
        const ImVec2 start = ImGui::GetCursorScreenPos();
        ImGui::Dummy(ImVec2(1.0f, aHeight));
        ImGui::GetWindowDrawList()->AddLine(
            ImVec2(start.x, start.y + 3.0f),
            ImVec2(start.x, start.y + aHeight - 3.0f),
            ImGui::GetColorU32(Colors::BORDER_SUBTLE));
        ImGui::SameLine(0.0f, 8.0f);
    }

    inline bool IconButton(
        const char* anId,
        IconKind anIcon,
        const char* aLabel,
        bool anIsActive = false,
        ImVec4 anActiveColor = Colors::ACCENT,
        ImU32 anIconColorOverride = 0,
        float aHeight = 26.0f,
        const char* aTooltip = nullptr)
    {
        const bool hasLabel = aLabel != nullptr && aLabel[0] != '\0';
        const float iconSize = 14.0f;
        const float padX = hasLabel ? 9.0f : 7.0f;
        const float gap = hasLabel ? 6.0f : 0.0f;
        const ImVec2 textSize = hasLabel ? ImGui::CalcTextSize(aLabel) : ImVec2(0.0f, 0.0f);
        const float width = padX * 2.0f + iconSize + gap + textSize.x;

        const ImVec2 pos = ImGui::GetCursorScreenPos();
        const bool pressed = ImGui::InvisibleButton(anId, ImVec2(width, aHeight));
        const bool hovered = ImGui::IsItemHovered();
        const bool held = ImGui::IsItemActive();

        ImDrawList* draw = ImGui::GetWindowDrawList();
        const ImVec2 maxPos(pos.x + width, pos.y + aHeight);

        ImVec4 bg = Colors::PANEL_ELEVATED;
        ImU32 borderCol = ImGui::GetColorU32(Colors::BORDER_SUBTLE);
        if (anIsActive)
        {
            bg = anActiveColor;
            if (held)
            {
                bg.x *= 0.85f;
                bg.y *= 0.85f;
                bg.z *= 0.85f;
            }
            else if (hovered)
            {
                bg.x = (std::min)(1.0f, bg.x * 1.12f);
                bg.y = (std::min)(1.0f, bg.y * 1.12f);
                bg.z = (std::min)(1.0f, bg.z * 1.12f);
            }
            borderCol = IM_COL32(255, 255, 255, 48);
        }
        else if (held)
        {
            bg = ImVec4(0.125f, 0.125f, 0.125f, 1.0f);
        }
        else if (hovered)
        {
            bg = ImVec4(0.255f, 0.255f, 0.255f, 1.0f);
            borderCol = IM_COL32(132, 132, 132, 110);
        }

        draw->AddRectFilled(pos, maxPos, ImGui::GetColorU32(bg), 3.0f);
        draw->AddRect(pos, maxPos, borderCol, 3.0f);

        const ImU32 iconColor = anIconColorOverride != 0
            ? anIconColorOverride
            : (anIsActive ? Colors::ICON_ACTIVE : Colors::ICON);
        const ImVec2 iconMin(pos.x + padX, pos.y + (aHeight - iconSize) * 0.5f);
        DrawIcon(draw, iconMin, ImVec2(iconMin.x + iconSize, iconMin.y + iconSize), anIcon, iconColor);

        if (hasLabel)
        {
            const ImU32 textColor = anIsActive ? IM_COL32(255, 255, 255, 255) : ImGui::GetColorU32(Colors::TEXT_PRIMARY);
            draw->AddText(ImVec2(iconMin.x + iconSize + gap, pos.y + (aHeight - textSize.y) * 0.5f), textColor, aLabel);
        }

        if (aTooltip && hovered && ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip))
        {
            ImGui::SetTooltip("%s", aTooltip);
        }
        return pressed;
    }

    inline bool IconToggleButton(
        const char* anId,
        IconKind anIcon,
        const char* aLabel,
        bool& inoutValue,
        const char* aTooltip = nullptr,
        float aHeight = 26.0f)
    {
        if (IconButton(anId, anIcon, aLabel, inoutValue, Colors::ACCENT_SOFT, 0, aHeight, aTooltip))
        {
            inoutValue = !inoutValue;
            return true;
        }
        return false;
    }

    inline bool BeginComponentCard(
        const char* aTitle,
        std::type_index aComponentType,
        bool anIsDefaultOpen,
        bool& outSettingsClicked,
        bool& outRightClicked,
        ImU32 anIconTintOverride = 0,
        IconKind anIconOverride = IconKind::Count,
        bool* inoutEnabled = nullptr,
        bool* outEnabledChanged = nullptr)
    {
        outSettingsClicked = false;
        outRightClicked = false;
        if (outEnabledChanged)
        {
            *outEnabledChanged = false;
        }

        ImGuiWindow* window = ImGui::GetCurrentWindow();
        if (window->SkipItems)
        {
            return false;
        }

        const ImGuiID id = window->GetID(aTitle);
        ImGuiStorage* storage = ImGui::GetStateStorage();
        bool isOpen = storage->GetBool(id, anIsDefaultOpen);

        const float width = ImGui::GetContentRegionAvail().x;
        const float headerHeight = 26.0f;
        const float menuWidth = 22.0f;
        const ImVec2 pos = ImGui::GetCursorScreenPos();
        const ImVec2 maxPos(pos.x + width, pos.y + headerHeight);

        ImDrawList* draw = ImGui::GetWindowDrawList();

        // Main clickable header area (leaving space on the right for settings button).
        const bool headerClicked = ImGui::InvisibleButton("##CardHeader", ImVec2((std::max)(1.0f, width - menuWidth), headerHeight));
        const bool headerHovered = ImGui::IsItemHovered();
        const ImVec2 mousePos = ImGui::GetMousePos();
        const float iconSize = 15.0f;
        const ImVec2 iconMin(pos.x + 22.0f, pos.y + (headerHeight - iconSize) * 0.5f);
        const float checkSize = 13.0f;
        const ImVec2 checkMin(iconMin.x + iconSize + 6.0f, pos.y + (headerHeight - checkSize) * 0.5f);
        const ImVec2 checkMax(checkMin.x + checkSize, checkMin.y + checkSize);
        const bool overCheckbox = inoutEnabled != nullptr &&
            mousePos.x >= checkMin.x - 2.0f && mousePos.x <= checkMax.x + 2.0f &&
            mousePos.y >= checkMin.y - 2.0f && mousePos.y <= checkMax.y + 2.0f;

        if (headerClicked)
        {
            if (overCheckbox)
            {
                *inoutEnabled = !*inoutEnabled;
                if (outEnabledChanged)
                {
                    *outEnabledChanged = true;
                }
            }
            else
            {
                isOpen = !isOpen;
                storage->SetBool(id, isOpen);
            }
        }
        if (ImGui::IsItemClicked(ImGuiMouseButton_Right))
        {
            outRightClicked = true;
        }

        ImGui::SameLine(0.0f, 0.0f);
        outSettingsClicked = ImGui::InvisibleButton("##CardMenu", ImVec2(menuWidth, headerHeight));
        const bool menuHovered = ImGui::IsItemHovered();

        const bool isEnabled = inoutEnabled == nullptr || *inoutEnabled;
        const ImVec4 bg = (headerHovered && !overCheckbox) ? Colors::CARD_HEADER_HOVER : Colors::CARD_HEADER;
        draw->AddRectFilled(pos, maxPos, ImGui::GetColorU32(bg), 2.0f, isOpen ? ImDrawFlags_RoundCornersTop : ImDrawFlags_RoundCornersAll);
        draw->AddRect(pos, maxPos, ImGui::GetColorU32(Colors::BORDER), 2.0f, isOpen ? ImDrawFlags_RoundCornersTop : ImDrawFlags_RoundCornersAll);

        // Subtle left accent line when expanded for crisp visual hierarchy.
        IconKind kind = IconKind::Cube;
        ImU32 iconColor = Colors::ICON;
        GetComponentIconInfo(aComponentType, kind, iconColor);
        if (anIconOverride != IconKind::Count)
        {
            kind = anIconOverride;
        }
        if (anIconTintOverride != 0)
        {
            iconColor = anIconTintOverride;
        }
        if (!isEnabled)
        {
            iconColor = Colors::ICON_DISABLED;
        }

        if (isOpen)
        {
            draw->AddRectFilled(ImVec2(pos.x, pos.y + 3.0f), ImVec2(pos.x + 2.5f, maxPos.y - 3.0f), iconColor, 1.0f);
        }

        // Foldout chevron triangle.
        const ImVec2 chevronCenter(pos.x + 12.0f, pos.y + headerHeight * 0.5f);
        const ImU32 chevronColor = Colors::ICON;
        if (isOpen)
        {
            draw->AddTriangleFilled(
                ImVec2(chevronCenter.x - 4.0f, chevronCenter.y - 2.0f),
                ImVec2(chevronCenter.x + 4.0f, chevronCenter.y - 2.0f),
                ImVec2(chevronCenter.x, chevronCenter.y + 3.0f),
                chevronColor);
        }
        else
        {
            draw->AddTriangleFilled(
                ImVec2(chevronCenter.x - 2.0f, chevronCenter.y - 4.0f),
                ImVec2(chevronCenter.x - 2.0f, chevronCenter.y + 4.0f),
                ImVec2(chevronCenter.x + 3.0f, chevronCenter.y),
                chevronColor);
        }

        // Component vector icon.
        DrawIcon(draw, iconMin, ImVec2(iconMin.x + iconSize, iconMin.y + iconSize), kind, iconColor);

        // Unity-style inline Enable/Disable checkbox on the header bar.
        float titleStartX = iconMin.x + iconSize + 7.0f;
        if (inoutEnabled != nullptr)
        {
            const ImU32 cbBg = overCheckbox ? IM_COL32(54, 54, 54, 255) : IM_COL32(28, 28, 28, 255);
            const ImU32 cbBorder = overCheckbox ? Colors::ICON_ACTIVE : IM_COL32(96, 96, 96, 220);
            draw->AddRectFilled(checkMin, checkMax, cbBg, 2.5f);
            draw->AddRect(checkMin, checkMax, cbBorder, 2.5f);
            if (*inoutEnabled)
            {
                const ImU32 checkCol = Colors::ICON_ACTIVE;
                draw->AddLine(
                    ImVec2(checkMin.x + 2.8f, checkMin.y + checkSize * 0.52f),
                    ImVec2(checkMin.x + checkSize * 0.42f, checkMax.y - 2.8f),
                    checkCol, 1.8f);
                draw->AddLine(
                    ImVec2(checkMin.x + checkSize * 0.42f, checkMax.y - 2.8f),
                    ImVec2(checkMax.x - 2.6f, checkMin.y + 3.0f),
                    checkCol, 1.8f);
            }
            titleStartX = checkMax.x + 7.0f;
        }

        // Bold title.
        ImFont* boldFont = GetBoldFont();
        const float fontSize = ImGui::GetFontSize();
        const ImVec2 textSize = boldFont->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, aTitle);
        const ImU32 titleColor = isEnabled
            ? ImGui::GetColorU32(Colors::TEXT_PRIMARY)
            : IM_COL32(128, 128, 128, 255);
        draw->AddText(
            boldFont,
            fontSize,
            ImVec2(titleStartX, pos.y + (headerHeight - textSize.y) * 0.5f),
            titleColor,
            aTitle);

        // Right-aligned dots menu icon.
        if (menuHovered)
        {
            draw->AddRectFilled(
                ImVec2(maxPos.x - menuWidth + 2.0f, pos.y + 3.0f),
                ImVec2(maxPos.x - 2.0f, maxPos.y - 3.0f),
                IM_COL32(255, 255, 255, 24),
                2.0f);
        }
        const ImVec2 dotsMin(maxPos.x - menuWidth + 4.0f, pos.y + (headerHeight - 14.0f) * 0.5f);
        DrawIcon(draw, dotsMin, ImVec2(dotsMin.x + 14.0f, dotsMin.y + 14.0f), IconKind::MoreDots,
            menuHovered ? Colors::ICON_ACTIVE : Colors::ICON);

        if (isOpen)
        {
            ImGui::Indent(6.0f);
            ImGui::Dummy(ImVec2(0.0f, 3.0f));
        }
        else
        {
            ImGui::Dummy(ImVec2(0.0f, 2.0f));
        }
        return isOpen;
    }

    inline void EndComponentCard()
    {
        ImGui::Dummy(ImVec2(0.0f, 4.0f));
        ImGui::Unindent(6.0f);
        const ImVec2 start = ImGui::GetCursorScreenPos();
        const float width = ImGui::GetContentRegionAvail().x;
        ImGui::GetWindowDrawList()->AddLine(
            start,
            ImVec2(start.x + width, start.y),
            ImGui::GetColorU32(Colors::BORDER));
        ImGui::Dummy(ImVec2(0.0f, 3.0f));
    }

    // Unity-style color-coded axis chip + drag float.
    inline bool DrawAxisDragFloat(
        const char* anId,
        const char* anAxisLabel,
        ImU32 anAxisColor,
        float& inoutValue,
        float aSpeed,
        float aMin,
        float aMax,
        float aTotalWidth)
    {
        const float chipWidth = 16.0f;
        const float height = ImGui::GetFrameHeight();
        const ImVec2 pos = ImGui::GetCursorScreenPos();
        ImDrawList* draw = ImGui::GetWindowDrawList();

        draw->AddRectFilled(pos, ImVec2(pos.x + chipWidth, pos.y + height), anAxisColor, 2.0f, ImDrawFlags_RoundCornersLeft);
        const ImVec2 labelSize = ImGui::CalcTextSize(anAxisLabel);
        draw->AddText(
            ImVec2(pos.x + (chipWidth - labelSize.x) * 0.5f, pos.y + (height - labelSize.y) * 0.5f),
            IM_COL32(255, 255, 255, 255),
            anAxisLabel);

        ImGui::SetCursorScreenPos(ImVec2(pos.x + chipWidth, pos.y));
        ImGui::SetNextItemWidth((std::max)(24.0f, aTotalWidth - chipWidth));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 0.0f);
        const ImGuiSliderFlags flags = aMin < aMax ? ImGuiSliderFlags_AlwaysClamp : ImGuiSliderFlags_None;
        const bool changed = ImGui::DragFloat(anId, &inoutValue, aSpeed, aMin, aMax, "%.3f", flags);
        ImGui::PopStyleVar();
        return changed;
    }

    // Clean 2-column property row: left muted label, right full-width control.
    inline float BeginPropertyRow(std::string_view aRawName)
    {
        const std::string label = HumanizeLabel(aRawName);
        const float totalWidth = ImGui::GetContentRegionAvail().x;
        const float labelWidth = (std::clamp)(totalWidth * 0.39f, 92.0f, 165.0f);
        const float startX = ImGui::GetCursorPosX();

        ImGui::AlignTextToFramePadding();
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.75f, 0.75f, 0.75f, 1.0f));
        ImGui::TextUnformatted(label.c_str());
        ImGui::PopStyleColor();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip) && ImGui::CalcTextSize(label.c_str()).x > labelWidth - 6.0f)
        {
            ImGui::SetTooltip("%s", label.c_str());
        }

        ImGui::SameLine(startX + labelWidth);
        const float fieldWidth = (std::max)(40.0f, totalWidth - labelWidth);
        ImGui::SetNextItemWidth(fieldWidth);
        return fieldWidth;
    }

    // Runs heavy CPU tasks on a background std::async worker thread so the
    // loading popup spinner animates smoothly at 60 FPS and Windows never
    // reports the editor as "Not Responding".
    struct BusyState
    {
        bool active = false;
        bool isAsync = false;
        bool lockScene = false;
        int framesPainted = 0;
        std::chrono::steady_clock::time_point startedAt{};
        std::string title;
        std::string detail;
        std::function<void()> syncTask;
        std::future<void> asyncFuture;
        std::function<void()> onComplete;
        std::exception_ptr workerError;
    };

    inline BusyState& GetBusyState()
    {
        static BusyState locState;
        return locState;
    }

    inline bool IsBusy()
    {
        return GetBusyState().active;
    }

    inline bool IsSceneLocked()
    {
        const BusyState& state = GetBusyState();
        return state.active && state.lockScene;
    }

    inline void EnqueueBusy(std::string aTitle, std::string aDetail, std::function<void()> aTask)
    {
        BusyState& state = GetBusyState();
        if (state.active)
        {
            return;
        }
        state.active = true;
        state.isAsync = false;
        state.framesPainted = 0;
        state.startedAt = std::chrono::steady_clock::now();
        state.title = std::move(aTitle);
        state.detail = std::move(aDetail);
        state.syncTask = std::move(aTask);
        state.onComplete = nullptr;
        state.workerError = nullptr;
    }

    inline void RunAsyncBusy(
        std::string aTitle,
        std::string aDetail,
        std::function<void()> aWorkerTask,
        std::function<void()> aOnCompleteMainThread = nullptr,
        bool aLockScene = false)
    {
        BusyState& state = GetBusyState();
        if (state.active)
        {
            return;
        }
        state.active = true;
        state.isAsync = true;
        state.lockScene = aLockScene;
        state.framesPainted = 0;
        state.startedAt = std::chrono::steady_clock::now();
        state.title = std::move(aTitle);
        state.detail = std::move(aDetail);
        state.syncTask = nullptr;
        state.onComplete = std::move(aOnCompleteMainThread);
        state.workerError = nullptr;
        state.asyncFuture = std::async(std::launch::async, [worker = std::move(aWorkerTask), &state]()
        {
            try
            {
                if (worker)
                {
                    worker();
                }
            }
            catch (...)
            {
                state.workerError = std::current_exception();
            }
        });
    }

    inline void WaitForBusyTask()
    {
        BusyState& state = GetBusyState();
        if (state.active && state.isAsync && state.asyncFuture.valid())
        {
            state.asyncFuture.wait();
        }
    }

    inline void DrawBusyOverlay()
    {
        BusyState& state = GetBusyState();
        if (!state.active)
        {
            return;
        }

        ImGuiViewport* viewport = ImGui::GetMainViewport();
        ImDrawList* draw = ImGui::GetForegroundDrawList(viewport);
        const ImVec2 vpMin = viewport->Pos;
        const ImVec2 vpMax(vpMin.x + viewport->Size.x, vpMin.y + viewport->Size.y);

        // Dim the entire editor window behind the loading card.
        draw->AddRectFilled(vpMin, vpMax, IM_COL32(8, 8, 8, 170));

        const float cardW = 360.0f;
        const float cardH = 92.0f;
        const ImVec2 cardMin(
            vpMin.x + (viewport->Size.x - cardW) * 0.5f,
            vpMin.y + (viewport->Size.y - cardH) * 0.5f);
        const ImVec2 cardMax(cardMin.x + cardW, cardMin.y + cardH);

        draw->AddRectFilled(cardMin, cardMax, IM_COL32(34, 34, 34, 252), 6.0f);
        draw->AddRect(cardMin, cardMax, IM_COL32(82, 82, 82, 200), 6.0f, 0, 1.2f);
        // Subtle gray top bar.
        draw->AddRectFilled(cardMin, ImVec2(cardMax.x, cardMin.y + 3.0f),
            Colors::ICON, 6.0f, ImDrawFlags_RoundCornersTop);

        // Animated spinner ring.
        const ImVec2 spinCenter(cardMin.x + 38.0f, cardMin.y + cardH * 0.5f + 2.0f);
        const float radius = 15.0f;
        const float angle = static_cast<float>(ImGui::GetTime()) * 5.0f;
        draw->AddCircle(spinCenter, radius, IM_COL32(68, 68, 68, 220), 28, 3.0f);
        draw->PathArcTo(spinCenter, radius, angle, angle + 2.1f, 20);
        draw->PathStroke(Colors::ICON_ACTIVE, 0, 3.2f);

        ImFont* bold = GetBoldFont();
        draw->AddText(bold, ImGui::GetFontSize() + 1.5f,
            ImVec2(cardMin.x + 70.0f, cardMin.y + 24.0f),
            ImGui::GetColorU32(Colors::TEXT_PRIMARY), state.title.c_str());
        if (!state.detail.empty())
        {
            draw->AddText(ImGui::GetFont(), ImGui::GetFontSize() - 0.5f,
                ImVec2(cardMin.x + 70.0f, cardMin.y + 49.0f),
                ImGui::GetColorU32(Colors::TEXT_MUTED), state.detail.c_str());
        }
    }

    inline void StepBusyTaskAfterPresent()
    {
        BusyState& state = GetBusyState();
        if (!state.active)
        {
            return;
        }
        if (state.isAsync)
        {
            ++state.framesPainted;
            const auto elapsed = std::chrono::steady_clock::now() - state.startedAt;
            constexpr auto MIN_VISIBLE = std::chrono::milliseconds(250);
            if (state.framesPainted >= 2 &&
                elapsed >= MIN_VISIBLE &&
                state.asyncFuture.valid() &&
                state.asyncFuture.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
            {
                state.asyncFuture.get();
                auto done = std::move(state.onComplete);
                auto err = std::move(state.workerError);
                state.active = false;
                state.isAsync = false;
                state.lockScene = false;
                state.framesPainted = 0;
                state.title.clear();
                state.detail.clear();
                state.onComplete = nullptr;
                state.workerError = nullptr;
                if (err)
                {
                    try
                    {
                        std::rethrow_exception(err);
                    }
                    catch (const std::exception& e)
                    {
                        std::cerr << "[Async] " << e.what() << '\n';
                    }
                    return;
                }
                if (done)
                {
                    done();
                }
            }
            return;
        }
        ++state.framesPainted;
        if (state.framesPainted < 2)
        {
            return;
        }
        auto task = std::move(state.syncTask);
        state.active = false;
        state.framesPainted = 0;
        state.title.clear();
        state.detail.clear();
        state.syncTask = nullptr;
        if (task)
        {
            task();
        }
    }
}
