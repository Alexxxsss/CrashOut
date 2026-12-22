#include "Application.h"
#include <iostream>
#include <DirectXMath.h> 
#include <windows.h>
#include "Window.h"
#include "AssetPath.h"
#include "AssetPack.h"
#include "../Scene/SceneSerializer.h"
#include "../Ecs/TransformSystem.h"
#include <algorithm>
using namespace DirectX;

namespace CrashOut
{

    Application::Application()
    {
        // Mount game.pak before any subsystem compiles shaders or loads assets.
        const auto packPath = AssetPath(L"game.pak");
        if (!AssetPack::IsMounted() && std::filesystem::is_regular_file(packPath))
        {
            if (!AssetPack::Mount(packPath))
            {
                throw std::runtime_error("Failed to mount game.pak");
            }
        }

        if (!myWindow.StartUpWindow(myScreenWidth, myScreenHeight, L"DirectX 11 Engine"))
        {
            throw std::runtime_error("Window initialization failed");
        }

        if (!myRenderer.Initialize(GetWindowHandle(), GetWindowWidth(), GetWindowHeight()))
        {
            throw std::runtime_error("Renderer initialization failed");
        }
        myRasterState.Init(&myRenderer);
        myLightingSystem.Init(myRenderer);
        myShadowSystem.Init(myRenderer);
        myShadowSystem.SetFocus({ 0.0f, 0.0f, 0.0f });
        myShadowSystem.SetCoverage(90.0f, 90.0f);

        myShader = myResourceManager.LoadShader(
            AssetPath(L"Shaders/Vertex.hlsl"),
            AssetPath(L"Shaders/Pixel.hlsl")
        );


        myEditScene = std::make_unique<Scene>();
    }


    bool Application::ProcessEvents()
    {
        if (!myWindow.UpdateOpenWindow())
            return false;

        if (myWindow.WasResized() &&
            !myWindow.IsMinimized())
        {
            UINT width = GetWindowWidth();
            UINT height = GetWindowHeight();

            if (width > 0 && height > 0)
            {
                myRenderer.Resize(width, height);

                OnResize(width, height);
            }
        }

        return true;
    }



    void Application::Update(float deltaTime)
    {
        deltaTime = std::clamp(deltaTime, 0.0f, 0.25f);

        OnUpdate(deltaTime);

        myRuntime.Tick(
            deltaTime,

            [this](float dt)
            {
                OnFixedUpdate(dt);
            },

            [this](const CollisionEvent& event)
            {
                OnCollision(event);
            }
        );
    }




    void Application::RenderFrame()
    {
        if (myWindow.IsMinimized())
            return;

        if (GetWindowWidth() == 0 ||
            GetWindowHeight() == 0)
            return;

        myRenderer.BeginFrame(
            0.1f,
            0.2f,
            0.4f,
            1.0f
        );

        myRasterState.Use();

        OnRender();

        myRenderer.EndFrame();
    }


    void Application::CleanUp()
    {
        StopPlay();

        myScriptModule.Unload();

        myEditScene.reset();

        myRenderer.CleanUp();
    }

    Scene& Application::GetScene()
    {
        return IsPlaying() ? myRuntime.GetScene() : *myEditScene;
    }

    void Application::SetScene(std::unique_ptr<Scene> scene)
    {
        if (IsPlaying() || !scene)
        {
            throw std::runtime_error(
                "Stop Play before replacing the scene"
            );
        }

        myPostProcess.ResetHistory();
        myEditScene = std::move(scene);
    }

    void Application::StartPlay()
    {
        myPostProcess.ResetHistory();
        myRuntime.Start(
            *myEditScene,
            myResourceManager,
            myScriptModule.GetRegistry(),
            myWindow.GetInputHandler()
        );
    }

    void Application::StopPlay()
    {
        myPostProcess.ResetHistory();
        myRuntime.Stop();
    }

    void Application::RenderScene(Camera& camera, Material& defaultMaterial)
    {
        auto& scene = GetScene();
        if (scene.skyboxPath != myLoadedSkybox)
        {
            myLoadedSkybox=scene.skyboxPath;
            mySkybox.Clear();
            try
            {
                if (!myLoadedSkybox.empty())
                    mySkybox.Load(myRenderer,myResourceManager.ResolveAssetPath(std::filesystem::u8path(myLoadedSkybox)));
            }
            catch (const std::exception& e) { mySkybox.Clear(); std::cerr << "[Skybox] " << e.what() << '\n'; }
        }
        RenderFogParams fogParams{};
        fogParams.sceneEnabled = scene.fog.enabled;
        fogParams.sceneMode = scene.fog.mode;
        fogParams.sceneColor = scene.fog.color;
        fogParams.sceneDensity = scene.fog.density;
        fogParams.sceneStart = scene.fog.startDistance;
        fogParams.sceneEnd = scene.fog.endDistance;
        fogParams.sceneMaxOpacity = scene.fog.maxOpacity;
        fogParams.sceneAffectSkybox = scene.fog.affectSkybox;
        if (auto* terrains = scene.GetRegistry().GetPool<TerrainComponent>())
        {
            for (auto& [tEntity, terrain] : terrains->data)
            {
                if (!terrain.enabled || !terrain.fog.enabled || !IsEntityActive(scene.GetRegistry(), tEntity))
                {
                    continue;
                }
                float baseY = 0.0f;
                if (scene.GetRegistry().HasComponent<TransformComponent>(tEntity))
                {
                    const auto tw = CrashOut::TransformSystem::GetWorldMatrix(scene.GetRegistry(), tEntity);
                    baseY = XMVectorGetY(tw.r[3]);
                }
                fogParams.heightEnabled = true;
                fogParams.heightColor = { terrain.fog.color[0], terrain.fog.color[1], terrain.fog.color[2] };
                fogParams.heightMin = terrain.fog.minHeight + baseY;
                fogParams.heightMax = terrain.fog.maxHeight + baseY;
                fogParams.heightSoftness = terrain.fog.edgeSoftness;
                fogParams.heightDensity = terrain.fog.density;
                fogParams.heightStart = terrain.fog.startDistance;
                fogParams.heightMaxOpacity = terrain.fog.maxOpacity;
                break;
            }
        }
        const bool postFx = myPostProcess.Begin(myRenderer, camera, GetWindowWidth(), GetWindowHeight(), &scene, &fogParams);
        mySkybox.Draw(myRenderer, camera);
        myLightingSystem.SetAmbient(scene.ambientColor, scene.ambientIntensity);
        myRenderSystem.Render(scene.GetRegistry(), camera, GetShader(),
            defaultMaterial, myLightingSystem, myShadowSystem, &myResourceManager);
        if (postFx)
        {
            myPostProcess.End(myRenderer, camera, myRenderer.GetRenderTargetView());
            GetShader().Use();
        }
    }

    void Application::ApplyProjectSettings(const ProjectSettings& settings)
    {
        settings.Validate();
        myRenderer.SetVSync(settings.vsync);
        auto* swap = myRenderer.GetSwapChain();
        swap->SetFullscreenState(FALSE, nullptr);
        HWND hwnd = GetWindowHandle();
        // Disable DXGI's implicit Alt+Enter so the selected startup mode is authoritative.
        ComPtr<IDXGIFactory> factory;
        if (SUCCEEDED(swap->GetParent(IID_PPV_ARGS(factory.GetAddressOf()))))
            factory->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER);
        auto applyBorderless = [&]()
        {
            MONITORINFO monitor{sizeof(MONITORINFO)};
            if (!GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &monitor))
                throw std::runtime_error("Cannot locate game display.");
            const RECT& r = monitor.rcMonitor;
            SetWindowLongPtrW(hwnd, GWL_STYLE, WS_POPUP | WS_VISIBLE);
            SetWindowPos(hwnd, HWND_TOP, r.left, r.top, r.right - r.left, r.bottom - r.top,
                SWP_FRAMECHANGED | SWP_NOACTIVATE);
        };
        auto applyWindowed = [&]()
        {
            DWORD style = WS_OVERLAPPEDWINDOW;
            if (!settings.resizable) style &= ~(WS_THICKFRAME | WS_MAXIMIZEBOX);
            RECT rect{0, 0, settings.width, settings.height};
            AdjustWindowRect(&rect, style, FALSE);
            SetWindowLongPtrW(hwnd, GWL_STYLE, style | WS_VISIBLE);
            SetWindowPos(hwnd, nullptr, 0, 0, rect.right - rect.left, rect.bottom - rect.top,
                SWP_NOMOVE | SWP_NOZORDER | SWP_FRAMECHANGED | SWP_NOACTIVATE);
        };
        if (settings.windowMode == WindowMode::Borderless) applyBorderless();
        else
        {
            applyWindowed();
            if (settings.windowMode == WindowMode::Fullscreen)
            {
                // Request the selected resolution in exclusive mode; fallback if unavailable.
                DXGI_MODE_DESC mode{};
                mode.Width = settings.width;
                mode.Height = settings.height;
                mode.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
                const HRESULT entered = swap->SetFullscreenState(TRUE, nullptr);
                if (FAILED(entered) || FAILED(swap->ResizeTarget(&mode)))
                {
                    swap->SetFullscreenState(FALSE, nullptr);
                    applyBorderless();
                    std::cerr << "Exclusive fullscreen unavailable; using borderless.\n";
                }
            }
        }
        // ProcessEvents handles WM_SIZE before rendering.
    }

    void Application::DestroyEntity(Entity entity)
    {
        if (IsPlaying())
            myRuntime.DestroyEntity(entity);
        else
            myEditScene->DestroyEntity(entity);
    }






    void Application::LoadGameScripts(
        const std::filesystem::path& path)
    {
        if (IsPlaying())
        {
            throw std::runtime_error(
                "Stop Play before loading scripts"
            );
        }

        myScriptModule.Load(path);
    }
}
