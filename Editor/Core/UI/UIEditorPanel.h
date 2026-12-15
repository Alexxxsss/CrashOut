#pragma once
#include "UI/UIAsset.h"
#include "UI/UIObject.h"
#include "UIEditorHistory.h"
#include "imgui.h"
#include <filesystem>
#include <array>
#include <functional>
#include <string>

class ResourceManager;

class UIEditorPanel
{
public:
    void Open(const std::filesystem::path& path);
    void Draw(bool canEdit, ResourceManager& resources,
        const std::function<void(const std::filesystem::path&)>& onSaved,
        const CrashOut::UIObjectRegistry* customTypes=nullptr,
        const std::function<void(const std::string&)>& createCustom={});
    bool IsFocused() const { return focused; }
private:
    void Save(const std::function<void(const std::filesystem::path&)>& onSaved);
    void DrawObjects(bool canEdit,const CrashOut::UIObjectRegistry* customTypes,
        const std::function<void(const std::string&)>& createCustom);
    enum class ObjectAction { None,MoveUp,MoveDown,Duplicate,Delete };
    ObjectAction DrawObjectActions(uint32_t id,bool canEdit);
    void ApplyObjectAction(uint32_t id,ObjectAction action);
    void DrawScene(bool canEdit, ResourceManager& resources,const CrashOut::UIObjectRegistry* customTypes);
    void DrawInspector(bool canEdit,const CrashOut::UIObjectRegistry* customTypes);
    CrashOut::UIElement* Selected();
    void Add(CrashOut::UIElementType type,const std::string& customName={});

    std::filesystem::path path;
    CrashOut::UIAsset asset;
    UIEditorHistory history;
    bool snapping=true;
    uint32_t previewId=0;
    CrashOut::UIButtonRuntime previewRuntime;
    CrashOut::UIButtonState previewState=CrashOut::UIButtonState::Normal;
    bool open=false, focusNext=false, focused=false, loaded=false, dirty=false;
    uint32_t selection=0,contextObject=0;
    std::array<char,256> newCustomName{};
    std::string createError;
    std::string selectedPreviewError;
    std::string status;
    float zoom=1.f;
    ImVec2 pan{};
    bool dragging=false, resizing=false;
    ImVec2 dragStart{};
    float startX=0,startY=0,startW=0,startH=0;
};
