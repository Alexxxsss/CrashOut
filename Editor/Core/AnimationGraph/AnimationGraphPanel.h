#pragma once
#include "AnimationGraphDocument.h"
#include <filesystem>
#include <functional>
#include <optional>
#include <string>

class AnimationGraphPanel
{
public:
    using ClipValidator=std::function<void(const std::filesystem::path&)>;
    void Open(const std::filesystem::path& path);
    void Draw(bool canEdit,const ClipValidator& validateClips);
    bool IsFocused() const { return focused; }
private:
    void Load(const std::filesystem::path& path);
    bool Save();
    void DrawCanvas(bool canEdit);
    void DrawDetails();
    void DrawParameters();
    void DrawTransitionList();
    void DrawStateDetails();
    void DrawTransition();
    void DrawClip(GraphEditor::Clip& clip,int dimensions);
    void DrawBlendSpace2D(const GraphEditor::State& state);
    void SelectState(int index);
    void SelectTransition(int index);
    void CreateState(GraphEditor::Point position,int dimensions);
    void Connect(const std::string& to);
    void Changed() { dirty=true; status.clear(); }
    void FrameGraph();

    std::filesystem::path path;
    std::optional<std::filesystem::path> pendingPath;
    GraphEditor::Document doc;
    std::string originalBytes,status;
    bool open=false,focusNext=false,focused=false,loaded=false,dirty=false;
    bool reloadRequested=false,frameRequested=true,wideLayout=false;
    int selectedState=-1,selectedTransition=-1;
    bool anySelected=false;
    int draggingNode=-2; // -2 none, -1 Any State.
    bool panning=false,linkDrag=false;
    std::string linkFrom;
    GraphEditor::Point pan{25,25},canvasSize{640,480},contextPosition{};
    float zoom=1.f;
    float previewX=0,previewY=0;
    int previewState=-1;
    int contextNode=-2,contextTransition=-1;
};
