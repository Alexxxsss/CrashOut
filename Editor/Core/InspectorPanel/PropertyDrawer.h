#pragma once

#include <imgui.h>
#include <DirectXMath.h>
#include "../../External/Boost.PFR/include/boost/pfr.hpp"
#include "../../External/Boost.PFR/include/boost/pfr/core_name.hpp"
#include "Ecs/Components.h"
#include "EditorTheme.h"
#include <type_traits>
#include <string>
#include <string_view>

namespace PropertyDrawer
{
    struct DrawResult
    {
        bool changed = false;
        bool finished = false;
    };

    template<typename T>
    DrawResult DrawField(std::string_view name, T& value, float min = 0.0f, float max = 0.0f)
    {
        if constexpr (std::is_same_v<T, std::string>)
        {
            if (name == "assetPath" || name == "texturePath")
            {
                return {};
            }
        }

        ImGui::PushID(name.data(), name.data() + name.size());
        bool changed = false;
        bool finished = false;
        const ImGuiSliderFlags flags = min < max ? ImGuiSliderFlags_AlwaysClamp : ImGuiSliderFlags_None;

        if constexpr (std::is_same_v<T, float>)
        {
            EditorTheme::BeginPropertyRow(name);
            changed = ImGui::DragFloat("##Value", &value, 0.1f, min, max, "%.3f", flags);
            finished = ImGui::IsItemDeactivatedAfterEdit() || (changed && !ImGui::IsItemActive());
        }
        else if constexpr (std::is_same_v<T, int>)
        {
            EditorTheme::BeginPropertyRow(name);
            changed = ImGui::DragInt("##Value", &value);
            finished = ImGui::IsItemDeactivatedAfterEdit() || (changed && !ImGui::IsItemActive());
        }
        else if constexpr (std::is_same_v<T, bool>)
        {
            EditorTheme::BeginPropertyRow(name);
            if (name == "isInitialized")
            {
                ImGui::AlignTextToFramePadding();
                ImGui::TextColored(value ? EditorTheme::Colors::PLAY_GREEN : EditorTheme::Colors::TEXT_MUTED,
                    "%s", value ? "Yes" : "No");
                ImGui::PopID();
                return {};
            }
            changed = ImGui::Checkbox("##Value", &value);
            ImGui::PopID();
            return { changed, changed };
        }
        else if constexpr (std::is_same_v<T, DirectX::XMFLOAT2>)
        {
            const float fieldWidth = EditorTheme::BeginPropertyRow(name);
            const float gap = 4.0f;
            const float cellWidth = (fieldWidth - gap) * 0.5f;
            const bool cX = EditorTheme::DrawAxisDragFloat("##X", "X", EditorTheme::Colors::AXIS_X, value.x, 0.1f, min, max, cellWidth);
            const bool fX = ImGui::IsItemDeactivatedAfterEdit() || (cX && !ImGui::IsItemActive());
            ImGui::SameLine(0.0f, gap);
            const bool cY = EditorTheme::DrawAxisDragFloat("##Y", "Y", EditorTheme::Colors::AXIS_Y, value.y, 0.1f, min, max, cellWidth);
            const bool fY = ImGui::IsItemDeactivatedAfterEdit() || (cY && !ImGui::IsItemActive());
            changed = cX || cY;
            finished = fX || fY;
        }
        else if constexpr (std::is_same_v<T, DirectX::XMFLOAT3>)
        {
            const float fieldWidth = EditorTheme::BeginPropertyRow(name);
            if (name == "color")
            {
                changed = ImGui::ColorEdit3("##Value", &value.x);
                finished = ImGui::IsItemDeactivatedAfterEdit() || (changed && !ImGui::IsItemActive());
            }
            else
            {
                const float gap = 4.0f;
                const float cellWidth = (fieldWidth - gap * 2.0f) / 3.0f;
                const bool cX = EditorTheme::DrawAxisDragFloat("##X", "X", EditorTheme::Colors::AXIS_X, value.x, 0.1f, min, max, cellWidth);
                const bool fX = ImGui::IsItemDeactivatedAfterEdit() || (cX && !ImGui::IsItemActive());
                ImGui::SameLine(0.0f, gap);
                const bool cY = EditorTheme::DrawAxisDragFloat("##Y", "Y", EditorTheme::Colors::AXIS_Y, value.y, 0.1f, min, max, cellWidth);
                const bool fY = ImGui::IsItemDeactivatedAfterEdit() || (cY && !ImGui::IsItemActive());
                ImGui::SameLine(0.0f, gap);
                const bool cZ = EditorTheme::DrawAxisDragFloat("##Z", "Z", EditorTheme::Colors::AXIS_Z, value.z, 0.1f, min, max, cellWidth);
                const bool fZ = ImGui::IsItemDeactivatedAfterEdit() || (cZ && !ImGui::IsItemActive());
                changed = cX || cY || cZ;
                finished = fX || fY || fZ;
            }
        }
        else if constexpr (std::is_same_v<T, DirectX::XMFLOAT4>)
        {
            const float fieldWidth = EditorTheme::BeginPropertyRow(name);
            const float gap = 3.0f;
            const float cellWidth = (fieldWidth - gap * 3.0f) * 0.25f;
            const bool cX = EditorTheme::DrawAxisDragFloat("##X", "X", EditorTheme::Colors::AXIS_X, value.x, 0.01f, 0.0f, 0.0f, cellWidth);
            const bool fX = ImGui::IsItemDeactivatedAfterEdit() || (cX && !ImGui::IsItemActive());
            ImGui::SameLine(0.0f, gap);
            const bool cY = EditorTheme::DrawAxisDragFloat("##Y", "Y", EditorTheme::Colors::AXIS_Y, value.y, 0.01f, 0.0f, 0.0f, cellWidth);
            const bool fY = ImGui::IsItemDeactivatedAfterEdit() || (cY && !ImGui::IsItemActive());
            ImGui::SameLine(0.0f, gap);
            const bool cZ = EditorTheme::DrawAxisDragFloat("##Z", "Z", EditorTheme::Colors::AXIS_Z, value.z, 0.01f, 0.0f, 0.0f, cellWidth);
            const bool fZ = ImGui::IsItemDeactivatedAfterEdit() || (cZ && !ImGui::IsItemActive());
            ImGui::SameLine(0.0f, gap);
            const bool cW = EditorTheme::DrawAxisDragFloat("##W", "W", EditorTheme::Colors::AXIS_W, value.w, 0.01f, 0.0f, 0.0f, cellWidth);
            const bool fW = ImGui::IsItemDeactivatedAfterEdit() || (cW && !ImGui::IsItemActive());
            changed = cX || cY || cZ || cW;
            finished = fX || fY || fZ || fW;

            if (changed && name == "rotation")
            {
                using namespace DirectX;
                auto q = XMLoadFloat4(&value);
                if (XMVectorGetX(XMVector4LengthSq(q)) > 0.000001f)
                {
                    XMStoreFloat4(&value, XMQuaternionNormalize(q));
                }
                else
                {
                    value = { 0, 0, 0, 1 };
                }
            }
        }
        else if constexpr (std::is_same_v<T, std::string>)
        {
            EditorTheme::BeginPropertyRow(name);
            char buffer[256] = {};
            value.copy(buffer, sizeof(buffer) - 1);
            changed = ImGui::InputText("##Value", buffer, sizeof(buffer));
            if (changed)
            {
                value = buffer;
            }
            finished = ImGui::IsItemDeactivatedAfterEdit() || (changed && !ImGui::IsItemActive());
        }
        else if constexpr (std::is_same_v<T, std::shared_ptr<Model>> || std::is_same_v<T, std::shared_ptr<Material>>)
        {
            EditorTheme::BeginPropertyRow(name);
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(value ? EditorTheme::Colors::PLAY_GREEN : EditorTheme::Colors::TEXT_MUTED,
                "%s", value ? "Loaded" : "Not loaded");
            ImGui::PopID();
            return {};
        }
        else if constexpr (std::is_same_v<T, b3BodyId>)
        {
            EditorTheme::BeginPropertyRow(name);
            ImGui::AlignTextToFramePadding();
            ImGui::TextDisabled("%llu", static_cast<unsigned long long>(b3StoreBodyId(value)));
            ImGui::PopID();
            return {};
        }
        else if constexpr (std::is_same_v<T, b3ShapeId>)
        {
            EditorTheme::BeginPropertyRow(name);
            ImGui::AlignTextToFramePadding();
            ImGui::TextDisabled("%llu", static_cast<unsigned long long>(b3StoreShapeId(value)));
            ImGui::PopID();
            return {};
        }
        else
        {
            ImGui::PopID();
            return {};
        }

        ImGui::PopID();
        return { changed, finished };
    }

    template<typename T>
    DrawResult Draw(T& component)
    {
        DrawResult result;

        boost::pfr::for_each_field_with_name(
            component,
            [&](std::string_view name, auto& value)
            {
                float min = 0.0f;
                float max = 0.0f;

                if constexpr (
                    std::is_same_v<T, BoxColliderComponent> ||
                    std::is_same_v<T, StandaloneBoxColliderComponent>)
                {
                    if (name == "halfExtents" ||
                        name == "density")
                    {
                        min = 0.001f;
                        max = 10000.0f;
                    }
                    else if (name == "friction")
                    {
                        min = 0.0f;
                        max = 10.0f;
                    }
                    else if (name == "restitution")
                    {
                        min = 0.0f;
                        max = 1.0f;
                    }
                }

                if constexpr (
                    std::is_same_v<T, CameraComponent>)
                {
                    if (name == "backgroundMode" || name == "backgroundColor" || name == "postFx") return;
                    if (name == "fov")
                    {
                        min = 1.0f;
                        max = 179.0f;
                    }
                    else if (name == "nearPlane")
                    {
                        min = 0.001f;
                        max = component.farPlane - 0.001f;
                    }
                    else if (name == "farPlane")
                    {
                        min = component.nearPlane + 0.001f;
                        max = 100000.0f;
                    }
                }

                if constexpr (
                    std::is_same_v<T, MeshComponent> ||
                    std::is_same_v<T, CameraComponent> ||
                    std::is_same_v<T, BoxColliderComponent> ||
                    std::is_same_v<T, StandaloneBoxColliderComponent> ||
                    std::is_same_v<T, DirectionalLightComponent> ||
                    std::is_same_v<T, PointLightComponent> ||
                    std::is_same_v<T, SpotLightComponent>)
                {
                    if (name == "enabled")
                    {
                        return;
                    }
                }
                if constexpr (std::is_same_v<T, DirectionalLightComponent>)
                {
                    if(name=="shadowDistance") {min=0; max=8192;}
                }
                auto field = DrawField(
                    name, value, min, max
                );
                if constexpr (std::is_same_v<T, DirectionalLightComponent>)
                {
                    if(name=="shadowDistance" && ImGui::IsItemHovered())
                        ImGui::SetTooltip("World units from the camera. 0 = default 256. Larger distances reduce shadow detail.");
                }

                result.changed |= field.changed;
                result.finished |= field.finished;
            }
        );

        return result;
    }
}