#pragma once
#include "imgui.h"
#include "EditorScenePath.h"
#include <optional>
#include <initializer_list>
#include <algorithm>
#include <cwctype>

inline void DragAsset(const std::filesystem::path& path)
{
    if (ImGui::BeginDragDropSource())
    {
        auto value=EditorPathText(path.lexically_relative(EditorProjectRoot()));
        ImGui::SetDragDropPayload("CRASHOUT_ASSET",value.c_str(),value.size()+1);
        ImGui::TextUnformatted(value.c_str());
        ImGui::EndDragDropSource();
    }
}
inline std::optional<std::string> AcceptAsset(std::initializer_list<const wchar_t*> extensions)
{
    std::optional<std::string> result;
    const auto* current=ImGui::GetDragDropPayload();
    if (!current || !current->IsDataType("CRASHOUT_ASSET") || current->DataSize<2) return result;
    const auto* bytes=static_cast<const char*>(current->Data);
    if (bytes[current->DataSize-1]!=0) return result;
    auto p=std::filesystem::u8path(bytes).lexically_normal();
    if (p.empty() || p.has_root_path() || *p.begin()!=L"Assets") return result;
    for (const auto& part:p) if (part==L"..") return result;
    auto ext=p.extension().wstring();
    std::transform(ext.begin(),ext.end(),ext.begin(),[](wchar_t c){return std::towlower(c);});
    if (std::find_if(extensions.begin(),extensions.end(),[&](const wchar_t* e){return ext==e;})==extensions.end()) return result;
    if (ImGui::BeginDragDropTarget())
    {
        if (const auto* payload=ImGui::AcceptDragDropPayload("CRASHOUT_ASSET"))
            if (payload->IsDelivery()) result=EditorPathText(p);
        ImGui::EndDragDropTarget();
    }
    return result;
}
