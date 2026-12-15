# UI Canvas

## Authoring
- In **Assets**, right-click a folder or empty space and choose **Create > UI Asset**. The resulting `.ui` file stores layout and default control values as versioned JSON.
- Double-click the asset to open **UI Editor**. Add objects in the left pane, select and drag them around the 2D reference-resolution canvas, and drag the blue bottom-right handle to resize. Right-click on an object in the hierarchy or canvas to move it up/down, duplicate it or delete it. Scroll to zoom, middle-drag to pan, and use Fit to reset.
- The properties pane edits position, size, colors, text, visibility, slider range, dropdown options, and other type-specific settings. Drop a texture from Assets onto the canvas to create an Image, or onto the selected Image's texture field to replace it.
- **Save** (Ctrl+S) writes the UI asset. Right-click the asset filename to find Undo, Redo and Revert (which discards unsaved changes); closing the panel retains the draft until it's reopened.
- Add **UI Canvas** to a scene entity, then drop a `.ui` asset into its asset field. Alternatively, drop the asset directly into the Scene view to create a canvas entity. The optional `Assets/UI/ExampleUI.ui` asset demonstrates all nine object types.
- Use the existing game-camera preview or Play mode to see the canvas over the scene. The standalone player also renders UI after the scene.

## Runtime
The canvas is screen-space (the entity's world transform is not used). It scales uniformly to fit the viewport at the authored reference resolution. Higher sort order renders later; object order is back-to-front. Each canvas has independent runtime values. Edits to these values during Play don't rewrite the `.ui` file.

In a game script attached to the canvas entity, e.g.:

```cpp
void OnUpdate(float) override
{
    if (auto* ui = GetComponent<UICanvasComponent>())
    {
        if (auto* button = ui->FindElement("StartButton"); button && button->clicked)
        {
            // Start the game, change a scene, show another UI, etc.
        }
        if (auto* slider = ui->FindElement("Volume"))
        {
            // slider->value is the current slider value.
        }
    }
}
```

`FindElement` retrieves the first object with the given name; use distinct names when scripting. `clicked` is set by the render frame and is available on the following Update. Dropdowns expose `selected` and `options`, toggles expose `checked`, and input fields expose `text`. Scripts can also change text, value, visibility and canvas enabled state. These controls do not automatically run gameplay actions or suppress gameplay input; scripts implement the desired behavior. Layer order controls painting; keep interactive controls from overlapping to avoid ambiguous hit targets. Canvas positioning is reference-resolution based, without anchors or automatic layout groups.

Run the new CTest cases `UI.AssetRoundTrip` and `UI.EditorAndControls`. The latter runs against a headless ImGui context. Windows/DirectX deployment and exported game rendering should be verified locally.

## UI Editor upgrades

- **Undo / redo:** Ctrl+Z, Ctrl+Y, Ctrl+Shift+Z or the asset filename context menu. A continuous drag or property edit is one history step. Saving marks the current revision clean; switching assets resets that asset's editor history.
- **Alignment snapping:** moving or resizing snaps within six screen pixels to other visible elements' left/center/right and top/center/bottom coordinates. Guides show both axes. Toggle Snap or hold Alt to bypass it.
- **Textures:** every built-in object supports a background/image texture. Sliders and progress bars support fill textures; sliders, toggles and dropdowns support handle/indicator textures. Drop an image from Assets on the property's texture slot and adjust the tint. Texture slots stretch the sprite to their UI rectangle.
- **Fonts:** import a .ttf or .otf in Assets and drag it onto Custom font in the object's inspector. The same font is used in the editor and game, including input fields and dropdown options. Missing or unsupported font files fall back to the default font. The renderer caches loaded fonts for the session.
- **Button states:** Normal, Highlighted and Pressed are independently configurable. Choose None (base), Color (background tint), Sprite (sprite replacement), TextColor (text tint), or Animation. Animation supports eased scale/background/text-color changes, a duration, and optional ordered sprite frames with FPS and loop settings. Select Preview state to view and animate the selected button in the 2D editor. The original hit rectangle stays stable during scale animation. The return-duration setting smooths the return from an animated state to an ordinary normal state.
- Version 1 UI assets still load; saving writes version 3. Older custom objects load as script-only objects; inherited widget styling is intentionally no longer used. The example `Assets/UI/ExampleStyledUI.ui` demonstrates button styling and a custom object.

## Creating your own UI objects

1. In **Add Object**, select **New custom object...**, enter a C++ identifier (for example `ScoreDisplay`), and click **Create**. This creates a C++ header under `GameScripts/Scripts` and adds the custom object to the UI asset automatically. The editor attempts to open the header in your code editor.
2. The new class has empty callbacks and no registered fields. It has no inherited widget, appearance, or default exposed script variables. The outline in the 2D editor is only a selection/placement guide until you implement `OnPreview`. Nothing is drawn in the game until your runtime code draws it.
3. Build and reload GameScripts. Registered custom types can also be added again without creating another script file.
4. Save the UI asset and press Play. Each custom object has its own runtime script instance; normal gameplay callbacks run only in Play/runtime. Undoing object creation or deleting an instance does not delete the script file.

For example, implement your own meter with an optional explicitly exposed number:

```cpp
// GameScripts/Scripts/ScoreDisplay.h
#pragma once
#include "Scripting/ScriptRegistry.h"
#include <algorithm>

class ScoreDisplay : public CrashOut::UIObject
{
public:
    float fill = 0.5f;

    void OnUpdate(CrashOut::UIElement& e, const CrashOut::UIObjectContext&, float) override
    {
        e.customDraw.clear();
        CrashOut::UIDrawCommand bar;
        bar.width = e.width * std::clamp(fill, 0.0f, 1.0f);
        bar.height = e.height;
        bar.color = {0.1f, 0.8f, 0.4f, 1.0f};
        e.customDraw.push_back(bar);
    }
};

inline void Register_ScoreDisplay(CrashOut::ScriptRegistry& registry)
{
    registry.RegisterUIObject<ScoreDisplay>("ScoreDisplay", {
        CrashOut::ExposeUI("Fill", &ScoreDisplay::fill, 0.5f)
    });
}
```

Omit the field list to expose nothing. The supported exposed types are `bool`, `int`, `float`, and `std::string`. After rebuilding and reloading, only explicitly registered fields appear in the custom object's inspector. Values are applied to that instance before `OnStart`; overrides are stored in the UI asset. Right-click a field to reset it to its script default. The name is object identity, and bounds are editable through the canvas.

Populate `e.customDraw` with `UIDrawCommand` rectangles, text or images. Coordinates are local to the object in reference-resolution pixels; commands are clipped to its bounds. Clear or replace the vector when needed. Your script can change its bounds, visibility, and font path, and implement all styling and behavior itself. Set `e.customHitTarget = true` in code to opt in to an invisible pointer target; `e.hovered`, `e.held`, `e.clicked`, `e.pointerPressed`, `e.pointerReleased` and local `e.pointerX/Y` are available in callbacks. `context.scene`, `context.canvasEntity`, and optional `context.input` identify the runtime context. Do not retain a reference to an element or modify the canvas's element collection/destroy the owning entity during a callback. Instances are destroyed when removed or when Play stops.

## Preview custom UI in the editor

Add this public override to a custom UI class which already has a drawing helper (like the included Click Counter):

```cpp
void OnPreview(CrashOut::UIElement& e) override
{
    Draw(e);
}
```

Build and reload scripts. The UI Editor now paints your custom object using the same renderer as the live game, instead of just showing its outline. Select it and change **Preview state** to Normal, Highlighted or Pressed to simulate appearance without actual game clicks. The main scene's game-camera preview also displays custom visuals in their normal state when Play is stopped. The editor still uses the authored bounds and selection handles; it does not save preview state or draw commands into your UI asset.

`OnPreview` is an explicit opt-in, separate from `OnStart`, `OnUpdate` and `OnClick`. Every preview uses a fresh temporary script instance with its registered inspector fields applied and a copy of the authored element. No runtime scene context is supplied and no gameplay callbacks are called. Keep this method visual-only, and initialize preview values from field defaults or your own sample values when needed. For example, a counter displays its initial count in the editor, not the live Play instance's count. Use the same drawing helper in both runtime and preview whenever possible. Scripts that do not override `OnPreview` (or do not add visible draw commands) keep a selectable outline. Preview errors are shown in the selected object's inspector. No preview instance persists across a script reload.

The script API version is now 4 because the preview callback and registry layout changed. Rebuild CrashOut, Editor, GameScripts and the runtime programs together before using this update. The included Click Counter sample implements the new preview hook. Older custom scripts continue to work in Play, but need their own preview override to show their appearance in the UI Editor. The previous base-widget migration still applies: custom scripts implement their own appearance and interaction. Run CTest `UI.AssetRoundTrip`, `UI.EditorAndControls`, and `UI.CustomObjects`.
