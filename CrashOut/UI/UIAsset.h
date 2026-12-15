#pragma once
#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>
#include <map>
#include <variant>

namespace CrashOut
{
    enum class UIElementType { Button, Image, Slider, Dropdown, InputField, Text, Panel, Toggle, ProgressBar, Custom };
    const char* UIElementTypeName(UIElementType type);

    enum class UIButtonTransition { None, Color, Sprite, TextColor, Animation };
    enum class UIButtonState { Normal, Highlighted, Pressed };
    const char* UIButtonTransitionName(UIButtonTransition type);

    struct UIButtonStyle
    {
        UIButtonTransition transition=UIButtonTransition::Color;
        std::array<float,4> color{.32f,.40f,.52f,1};
        std::array<float,4> textColor{1,1,1,1};
        std::string spritePath;
        float scale=1.f, duration=.12f;
        std::vector<std::string> frames;
        float framesPerSecond=12.f;
        bool loopFrames=true;
        bool operator==(const UIButtonStyle&) const=default;
    };
    struct UIVisual
    {
        std::array<float,4> color{}, textColor{};
        std::string spritePath;
        float scale=1.f;
        bool operator==(const UIVisual&) const=default;
    };
    struct UIButtonRuntime
    {
        bool initialized=false;
        UIButtonState state=UIButtonState::Normal;
        UIVisual current, from, target;
        float elapsed=0, duration=0, stateElapsed=0;
        bool operator==(const UIButtonRuntime&) const=default;
    };

    // Only fields explicitly declared by a custom UI script are exposed.
    using UIPropertyValue=std::variant<bool,int,float,std::string>;

    // Script-authored drawing, in pixels local to the element.
    enum class UIDrawType { Rectangle, Text, Image };
    struct UIDrawCommand
    {
        UIDrawType type=UIDrawType::Rectangle;
        float x=0,y=0,width=32,height=32,fontSize=20;
        std::array<float,4> color{1,1,1,1};
        std::string text, imagePath;
        bool operator==(const UIDrawCommand&) const=default;
    };

    struct UIElement
    {
        uint32_t id = 1;
        UIElementType type = UIElementType::Button;
        std::string name = "Button";
        std::string text = "Button";
        float x = 40, y = 40, width = 200, height = 48;
        float fontSize = 24;
        std::array<float, 4> color{0.20f, 0.28f, 0.40f, 1.f};
        std::array<float, 4> textColor{1,1,1,1};
        bool visible = true;
        std::string imagePath, fillTexturePath, handleTexturePath, fontPath;
        float minimum = 0, maximum = 1, value = 0.5f;
        std::vector<std::string> options{"Option 1", "Option 2"};
        int selected = 0;
        bool checked = false;

        // Custom elements are script-only. customData is retained for legacy
        // scripts, but is no longer an inspector field.
        std::string customType, customData;
        std::map<std::string,UIPropertyValue> customProperties;
        // Opt into pointer interaction from the script; no automatic widget.
        bool customHitTarget=false;
        UIButtonStyle normal{UIButtonTransition::None}, highlighted, pressed{UIButtonTransition::Color,{.12f,.18f,.28f,1}};
        float normalReturnDuration=.12f;

        // Transient: per-instance state and custom drawing commands, never saved.
        bool clicked=false, hovered=false, held=false;
        float pointerX=0,pointerY=0; // Reference pixels relative to this object's origin.
        bool pointerPressed=false,pointerReleased=false;
        UIButtonRuntime buttonRuntime;
        std::vector<UIDrawCommand> customDraw;
        std::string customError;
        UIElementType WidgetType() const { return type; }
        bool operator==(const UIElement&) const=default;
    };

    // Ordered back-to-front, in reference-resolution pixels (top-left origin).
    struct UIAsset
    {
        int width = 1280, height = 720;
        std::vector<UIElement> elements;
        UIElement& Add(UIElementType type);
        UIElement* Find(const std::string& name);
        const UIElement* Find(const std::string& name) const;
        bool operator==(const UIAsset&) const=default;
        void Validate() const;
        void Save(const std::filesystem::path& path) const;
        static UIAsset Load(const std::filesystem::path& path);
    };

    bool IsUIAssetPath(const std::string& path);
    bool IsUIImagePath(const std::string& path);
    bool IsUIFontPath(const std::string& path);
    UIVisual ButtonVisual(const UIElement& e, UIButtonState state);
    UIVisual UpdateButtonVisual(UIElement& e, UIButtonState state, float deltaTime);

    // Independent nearest-alignment logic. Translate or resize from the
    // requested coordinates, with tolerance expressed in reference pixels.
    struct UISnapResult
    {
        float x,y,width,height;
        bool snappedX=false,snappedY=false;
        float guideX=0,guideY=0;
    };
    UISnapResult SnapUIRect(const UIAsset& asset,uint32_t id,float x,float y,
        float width,float height,float tolerance,bool resize=false);
}

// Screen-space canvas. Only assetPath/enabled/sortOrder are scene-authored.
// layout is instance-local: scripts may change values/text/visibility in Play.
struct UICanvasComponent
{
    std::string assetPath;
    bool enabled = true;
    int sortOrder = 0;
    CrashOut::UIAsset layout;
    std::string loadedPath, loadError;

    CrashOut::UIElement* FindElement(const std::string& name) { return layout.Find(name); }
    const CrashOut::UIElement* FindElement(const std::string& name) const { return layout.Find(name); }
};
