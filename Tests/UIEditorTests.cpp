#include "UI/UIEditorPanel.h"
#include "UI/UIImGui.h"
#include "imgui_internal.h"
#include "Renderer/Renderer.h"
#include "TestSupport.h"
#include <filesystem>
#include <chrono>
#include <iostream>

class PreviewProbe:public CrashOut::UIObject
{
public:
    inline static int previews=0,starts=0;
    void OnStart(CrashOut::UIElement&,const CrashOut::UIObjectContext&)override{++starts;}
    void OnPreview(CrashOut::UIElement& e)override
    {
        ++previews;
        CrashOut::UIDrawCommand rectangle;
        rectangle.width=e.width;rectangle.height=e.height;
        rectangle.color={1,0,1,1};
        e.customDraw.push_back(rectangle);
        // Test that preview changes cannot modify the saved layout.
        e.name="Preview only";
    }
};

int main()
{
    using namespace CrashOut;
    namespace fs=std::filesystem;
    struct Fixture
    {
        fs::path path=fs::temp_directory_path()/("CrashOutUIEditor-"+std::to_string(
            std::chrono::steady_clock::now().time_since_epoch().count())+".ui");
        ~Fixture(){std::error_code ec;fs::remove(path,ec);}
    } fixture;
    try
    {
        Renderer renderer; // No window or D3D device needed for non-image controls.
        ResourceManager resources(renderer);
        UIAsset asset;
        for(int i=0;i<9;++i)
        {
            auto& e=asset.Add(static_cast<UIElementType>(i));
            e.x=10.f+i*120.f; e.y=10.f+i*50.f;
        }
        auto& custom=asset.Add(UIElementType::Custom);
        custom.customType="PreviewProbe";custom.x=10;custom.y=600;
        asset.Save(fixture.path);
        const auto savedBefore=UIAsset::Load(fixture.path);
        ImGui::CreateContext();
        auto& io=ImGui::GetIO();
        io.DisplaySize={1280,720};io.DeltaTime=1.f/60;io.IniFilename=nullptr;
        unsigned char* pixels;int w,h;io.Fonts->GetTexDataAsRGBA32(&pixels,&w,&h);
        UIEditorPanel panel;panel.Open(fixture.path);
        UIObjectRegistry types;
        types.Register<PreviewProbe>("PreviewProbe");
        auto editorFrame=[&](){ImGui::NewFrame();panel.Draw(true,resources,{},&types);ImGui::Render();};
        for(int i=0;i<3;++i)editorFrame();
        CHECK(PreviewProbe::previews>0&&PreviewProbe::starts==0);
        bool hasPreviewGeometry=false;
        for(auto* window:ImGui::GetCurrentContext()->Windows)
            if(std::string(window->Name).find("/UIScene_")!=std::string::npos)
                for(const auto& vertex:window->DrawList->VtxBuffer)
                    if(vertex.col==IM_COL32(255,0,255,255))hasPreviewGeometry=true;
        CHECK(hasPreviewGeometry);
        CHECK(UIAsset::Load(fixture.path)==savedBefore);
        CHECK(asset.elements.back().customDraw.empty());

        // The hierarchy is drawn topmost first. Right-click its first row
        // (under the separator and Add Object button).
        ImGuiWindow* hierarchy=nullptr;
        for(auto* window:ImGui::GetCurrentContext()->Windows)
            if(std::string(window->Name).find("/UIObjects_")!=std::string::npos)hierarchy=window;
        CHECK(hierarchy);
        const auto start=hierarchy->DC.CursorStartPos;
        const float rowY=start.y+ImGui::GetTextLineHeight()+ImGui::GetStyle().ItemSpacing.y
            +ImGui::GetFrameHeight()+ImGui::GetStyle().ItemSpacing.y+ImGui::GetTextLineHeight()*.5f;
        io.AddMousePosEvent(start.x+30,rowY);editorFrame();
        io.AddMouseButtonEvent(1,true);editorFrame();
        io.AddMouseButtonEvent(1,false);editorFrame();
        CHECK(ImGui::GetCurrentContext()->OpenPopupStack.Size==1);
        editorFrame();
        CHECK(ImGui::GetCurrentContext()->OpenPopupStack.back().Window!=nullptr);
        // Clicking outside dismisses the menu.
        io.AddMousePosEvent(5,5);editorFrame();
        io.AddMouseButtonEvent(0,true);editorFrame();
        io.AddMouseButtonEvent(0,false);editorFrame();
        CHECK(ImGui::GetCurrentContext()->OpenPopupStack.empty());

        Registry registry;
        auto id=registry.CreateEntity();
        auto& canvas=registry.AddComponent<UICanvasComponent>(id);
        canvas.assetPath=canvas.loadedPath="Assets/HUD.ui";canvas.layout=asset;
        auto frame=[&](bool interactive=true,const UIObjectRegistry* previewTypes=nullptr){
            ImGui::NewFrame();
            ImGui::SetNextWindowPos({0,0});ImGui::SetNextWindowSize({1280,720});
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,{0,0});
            ImGui::Begin("Game",nullptr,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoSavedSettings|ImGuiWindowFlags_NoMove);
            ImGui::Dummy({1280,720});UI::DrawCanvases(registry,resources,{0,0},{1280,720},interactive,previewTypes);
            ImGui::End();ImGui::PopStyleVar();ImGui::Render();
        };
        frame(false,&types);frame(false,&types);
        // The edit-scene game-camera view also paints the custom preview.
        bool gamePreview=false;
        if(auto* game=ImGui::FindWindowByName("Game"))
            for(const auto& vertex:game->DrawList->VtxBuffer)
                if(vertex.col==IM_COL32(255,0,255,255))gamePreview=true;
        CHECK(gamePreview&&canvas.layout.elements.back().customDraw.empty());
        CHECK(PreviewProbe::starts==0);
        const int beforePlay=PreviewProbe::previews;
        frame();frame();
        CHECK(PreviewProbe::previews==beforePlay);
        // A blank custom object neither paints nor intercepts pointer input.
        ImGui::NewFrame();
        ImGui::Begin("Blank test");
        const auto before=ImGui::GetWindowDrawList()->VtxBuffer.Size;
        UI::PaintElement(custom,UI::View{{0,0},1.f},resources);
        CHECK(ImGui::GetWindowDrawList()->VtxBuffer.Size==before);
        ImGui::End();ImGui::Render();
        io.AddMousePosEvent(custom.x+20,custom.y+20);frame();
        io.AddMouseButtonEvent(0,true);frame();
        io.AddMouseButtonEvent(0,false);frame();
        CHECK(!canvas.layout.elements.back().clicked&&!canvas.layout.elements.back().hovered);
        canvas.layout.elements.back().customHitTarget=true;
        frame();
        io.AddMouseButtonEvent(0,true);frame();
        CHECK(canvas.layout.elements.back().pointerPressed&&canvas.layout.elements.back().held);
        io.AddMouseButtonEvent(0,false);frame();
        CHECK(canvas.layout.elements.back().clicked&&canvas.layout.elements.back().pointerReleased);
        io.AddMousePosEvent(60,30);frame();
        io.AddMouseButtonEvent(0,true);frame();
        io.AddMouseButtonEvent(0,false);frame();
        CHECK(canvas.layout.elements[0].clicked);
        frame();CHECK(!canvas.layout.elements[0].clicked);
        // Slider and toggle change runtime values without changing the saved asset.
        const auto slider=canvas.layout.elements[2];
        io.AddMousePosEvent(slider.x+slider.width*.8f,slider.y+20);frame();
        io.AddMouseButtonEvent(0,true);frame();
        io.AddMouseButtonEvent(0,false);frame();
        CHECK(canvas.layout.elements[2].value>.7f);
        const auto toggle=canvas.layout.elements[7];
        io.AddMousePosEvent(toggle.x+40,toggle.y+20);frame();
        io.AddMouseButtonEvent(0,true);frame();
        io.AddMouseButtonEvent(0,false);frame();
        CHECK(canvas.layout.elements[7].checked);
        CHECK(!UIAsset::Load(fixture.path).elements[7].checked);
        ImGui::DestroyContext();
        std::cout<<"UI editor layout and runtime controls passed\n";
    }
    catch(const std::exception& e)
    {
        if(ImGui::GetCurrentContext()) ImGui::DestroyContext();
        std::cerr<<e.what()<<'\n';return 1;
    }
}
