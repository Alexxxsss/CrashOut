#pragma once

#include <iostream>
#include <windows.h>
#include "Window.h"
#include "ProjectSettings.h"
#include "Renderer/SkyboxRenderer.h"
#include "Renderer/PostProcessSystem.h"
#include "../Renderer/Renderer.h"
#include "../Renderer/RasterState.h"
#include "../Renderer/Camera.h"
#include <memory>
#include "../Renderer/RenderSystem.h"
#include "../Resources/ResourceManager.h"
#include "../Renderer/Shader.h"
#include "../Renderer/LightingSystem.h"
#include "../Renderer/ShadowSystem.h"
#include "../Scene/Scene.h"
#include "Scene/SceneRuntime.h"
#include "Scripting/ScriptRegistry.h"
#include "Core/EngineAPI.h"
#include "Scripting/ScriptModule.h"

namespace CrashOut
{
    class CRASHOUT_API Application
    {
    public:
        Application();
        virtual ~Application() = default;

        Application(const Application&) = delete;
        Application& operator=(const Application&) = delete;

        bool ProcessEvents();
        void Update(float deltaTime);
        void RenderFrame();
        void CleanUp();

        // Call scene replacement / Play / Stop at a frame boundary,
        // e.g. OnStart or OnUpdate, not OnFixedUpdate/OnCollision/OnRender.
        Scene& GetScene();
        Scene& GetEditScene() { return *myEditScene; }
        void SetScene(std::unique_ptr<Scene> scene);
        void StartPlay();
        void StopPlay();
        bool IsPlaying() const { return myRuntime.IsPlaying(); }
        const ScriptRegistry& GetScriptRegistry() const
        {
            return myScriptModule.GetRegistry();
        }
        void RenderScene(Camera& camera, Material& defaultMaterial);
        void ApplyProjectSettings(const ProjectSettings& settings);

        void DestroyEntity(Entity entity);

        HWND GetWindowHandle() const { return myWindow.GetHwnd(); }
        UINT GetWindowWidth() const { return myWindow.GetWidth(); }

        UINT GetWindowHeight() const { return myWindow.GetHeight(); }
        Renderer& GetRenderer() { return myRenderer; }
        Shader& GetShader() { return *myShader; }
        RasterState& GetRasterState() { return myRasterState; }
        Window& GetWindow() { return myWindow; }
        ResourceManager& GetResourceManager()
        {
            return myResourceManager;
        }

        virtual void OnStart() = 0;
        virtual void OnUpdate(float deltaTime) = 0;
        virtual void OnFixedUpdate(float fixedDeltaTime) {}
        virtual void OnRender() = 0;
        virtual void OnShutdown() = 0;
        virtual void OnCollision(const CollisionEvent& event) {}

        virtual void OnResize(UINT width, UINT height) {}
        void LoadGameScripts(
            const std::filesystem::path& path
        );

    protected:
        const UINT myScreenWidth = 1280;
        const UINT myScreenHeight = 720;

        Window myWindow;

        Renderer myRenderer;
        ResourceManager myResourceManager{ myRenderer };
        std::shared_ptr<Shader> myShader;
        RasterState myRasterState;
        RenderSystem myRenderSystem;
        LightingSystem myLightingSystem;
        ShadowSystem myShadowSystem;
        SkyboxRenderer mySkybox;
        PostProcessSystem myPostProcess;
        std::string myLoadedSkybox;

    private:
        std::unique_ptr<Scene> myEditScene;
        ScriptModule myScriptModule;

        SceneRuntime myRuntime;
    };

    // Forward declaration for client factory function
    Application* CreateApplication();

}
