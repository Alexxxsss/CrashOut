#pragma once
#include "Core/Application.h"
#include "UI/UIImGui.h"
#include "UI/SplashPlayerImGui.h"
#include "imgui_impl_win32.h"
#include "imgui_impl_dx11.h"
#include <stdexcept>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND,UINT,WPARAM,LPARAM);

// Runs the same UI renderer as the editor game preview, on the backbuffer
// after scene rendering/post-processing. No editor dependencies.
class RuntimeUI
{
public:
    ~RuntimeUI() { Shutdown(); }
    void Init(CrashOut::Application& app)
    {
        if(context) return;
        IMGUI_CHECKVERSION();
        context=ImGui::CreateContext();
        ImGui::GetIO().IniFilename=nullptr;
        if(!ImGui_ImplWin32_Init(app.GetWindowHandle()))
        { Shutdown(); throw std::runtime_error("Cannot initialize UI input"); }
        win32=true;
        if(!ImGui_ImplDX11_Init(app.GetRenderer().GetDevice(),app.GetRenderer().GetContext()))
        { Shutdown(); throw std::runtime_error("Cannot initialize UI renderer"); }
        dx11=true;
        window=&app.GetWindow();
        window->SetMessageObserver([](HWND hwnd,UINT m,WPARAM w,LPARAM l)
        { ImGui_ImplWin32_WndProcHandler(hwnd,m,w,l); });
    }
    void Draw(CrashOut::Application& app, CrashOut::SplashPlayer* splash = nullptr)
    {
        if(!context) return;
        ImGui::SetCurrentContext(context);
        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();
        const ImVec2 size=ImGui::GetIO().DisplaySize;
        if(splash && splash->IsActive())
        {
            CrashOut::UI::DrawSplashOverlay(*splash, app.GetResourceManager(), {0,0}, size);
        }
        else
        {
            ImGui::SetNextWindowPos({0,0});
            ImGui::SetNextWindowSize(size);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,{0,0});
            if(ImGui::Begin("##GameUI",nullptr,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoMove|
                ImGuiWindowFlags_NoBackground|ImGuiWindowFlags_NoSavedSettings|ImGuiWindowFlags_NoScrollbar|
                ImGuiWindowFlags_NoScrollWithMouse|ImGuiWindowFlags_NoBringToFrontOnFocus))
            {
                ImGui::Dummy(size);
                CrashOut::UI::DrawCanvases(app.GetScene().GetRegistry(),app.GetResourceManager(),{0,0},size,true);
            }
            ImGui::End();
            ImGui::PopStyleVar();
        }
        ImGui::Render();
        auto& renderer=app.GetRenderer();
        auto* target=renderer.GetRenderTargetView();
        renderer.GetContext()->OMSetRenderTargets(1,&target,nullptr);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    }
    void Shutdown()
    {
        if(!context) return;
        if(window) window->SetMessageObserver(nullptr);
        ImGui::SetCurrentContext(context);
        if(dx11) ImGui_ImplDX11_Shutdown();
        if(win32) ImGui_ImplWin32_Shutdown();
        CrashOut::UI::ClearFontCache();
        ImGui::DestroyContext(context);
        context=nullptr; window=nullptr; dx11=win32=false;
    }
private:
    ImGuiContext* context=nullptr;
    Window* window=nullptr;
    bool dx11=false,win32=false;
};
