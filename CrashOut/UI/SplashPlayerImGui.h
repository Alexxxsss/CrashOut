#pragma once

#include "SplashPlayer.h"
#include "imgui.h"
#include <algorithm>

namespace CrashOut::UI
{
    inline bool DrawSplashOverlay(SplashPlayer& aPlayer, ResourceManager& aResources, ImVec2 aMin, ImVec2 aMax)
    {
        if (!aPlayer.IsActive())
        {
            return false;
        }
        if (aPlayer.CanSkipCurrent())
        {
            if (ImGui::IsKeyPressed(ImGuiKey_Space, false) ||
                ImGui::IsKeyPressed(ImGuiKey_Enter, false) ||
                ImGui::IsKeyPressed(ImGuiKey_Escape, false))
            {
                aPlayer.SkipCurrent(aResources);
                if (!aPlayer.IsActive())
                {
                    return false;
                }
            }
        }

        ImDrawList* draw = ImGui::GetForegroundDrawList();
        const auto bg = aPlayer.GetBackgroundColor();
        const ImU32 bgCol = ImGui::ColorConvertFloat4ToU32(ImVec4(bg[0], bg[1], bg[2], 1.0f));
        draw->PushClipRect(aMin, aMax, true);
        draw->AddRectFilled(aMin, aMax, bgCol);

        if (auto* srv = aPlayer.GetTextureSRV())
        {
            const float vw = aMax.x - aMin.x;
            const float vh = aMax.y - aMin.y;
            const float tw = static_cast<float>((std::max)(1, aPlayer.GetWidth()));
            const float th = static_cast<float>((std::max)(1, aPlayer.GetHeight()));
            const float scale = (std::min)(vw / tw, vh / th);
            const float dw = tw * scale;
            const float dh = th * scale;
            const ImVec2 imgMin(aMin.x + (vw - dw) * 0.5f, aMin.y + (vh - dh) * 0.5f);
            const ImVec2 imgMax(imgMin.x + dw, imgMin.y + dh);
            const float alpha = std::clamp(aPlayer.GetImageAlpha(), 0.0f, 1.0f);
            const ImU32 tint = IM_COL32(255, 255, 255, static_cast<int>(alpha * 255.0f + 0.5f));
            draw->AddImage(reinterpret_cast<ImTextureID>(srv), imgMin, imgMax, ImVec2(0, 0), ImVec2(1, 1), tint);
        }
        draw->PopClipRect();
        return true;
    }
}
