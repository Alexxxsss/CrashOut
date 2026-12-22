#include "RuntimeUI.h"
#include "Core/EngineEntry.h"
#include "Core/AssetPath.h"
#include "Core/AssetPack.h"
#include <array>
#include <fstream>
#include <stdexcept>

class GameRuntimeApp : public CrashOut::Application
{
    RuntimeUI myUI;
    CrashOut::SplashPlayer mySplash;
    bool myGameStarted = false;
    Camera myFallbackCamera;
    Camera myGameCamera;
    std::shared_ptr<Material> myDefaultMaterial;
    HICON myLargeIcon = nullptr;
    HICON mySmallIcon = nullptr;

    void ApplyGameIdentity()
    {
        std::array<wchar_t, 32768> path{};
        const DWORD length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
        if (length != 0 && length < path.size())
        {
            const auto title = std::filesystem::path(path.data()).stem().wstring();
            SetWindowTextW(GetWindowHandle(), title.c_str());
        }

        // The build panel embeds the selected icon as resource group ID 1.
        HMODULE module = GetModuleHandleW(nullptr);
        myLargeIcon = static_cast<HICON>(LoadImageW(module, MAKEINTRESOURCEW(1), IMAGE_ICON,
            GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), 0));
        mySmallIcon = static_cast<HICON>(LoadImageW(module, MAKEINTRESOURCEW(1), IMAGE_ICON,
            GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0));
        if (myLargeIcon)
            SendMessageW(GetWindowHandle(), WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(myLargeIcon));
        if (mySmallIcon)
            SendMessageW(GetWindowHandle(), WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(mySmallIcon));
    }

public:
    ~GameRuntimeApp() override
    {
        if (myLargeIcon) DestroyIcon(myLargeIcon);
        if (mySmallIcon) DestroyIcon(mySmallIcon);
    }

    void OnStart() override
    {
        ApplyGameIdentity();
        const auto packPath = CrashOut::AssetPath(L"game.pak");
        if (!CrashOut::AssetPack::IsMounted() && std::filesystem::is_regular_file(packPath))
        {
            if (!CrashOut::AssetPack::Mount(packPath))
                throw std::runtime_error("Failed to mount game.pak.");
        }
        const auto settings = CrashOut::ProjectSettings::Load(CrashOut::AssetPath(L"ProjectSettings.json"));
        ApplyProjectSettings(settings);
        auto& resources = GetResourceManager();
        myFallbackCamera.Init(GetWindowWidth(), GetWindowHeight());
        myGameCamera.Init(GetWindowWidth(), GetWindowHeight());
        auto texture = resources.LoadTexture(CrashOut::AssetPath(
            L"Assets/Textures/PrototypeTexture.png").wstring());
        myDefaultMaterial = resources.CreateMaterial("DefaultMaterial", texture);

        auto scriptDll = CrashOut::AssetPath(L"GameScripts.dll");
        if (!std::filesystem::is_regular_file(scriptDll))
        {
            const auto debugDll = CrashOut::AssetPath(L"GameScriptsd.dll");
            if (std::filesystem::is_regular_file(debugDll))
            {
                scriptDll = debugDll;
            }
        }
        LoadGameScripts(scriptDll);

        std::string name;
        if (auto startText = CrashOut::AssetPack::ReadText(CrashOut::AssetPath(L"StartScene.txt")))
        {
            const auto nl = startText->find_first_of("\r\n");
            name = nl == std::string::npos ? *startText : startText->substr(0, nl);
        }
        else
        {
            std::ifstream config(CrashOut::AssetPath(L"StartScene.txt"));
            std::getline(config, name);
        }
        if (name.empty())
            throw std::runtime_error("Missing start scene in StartScene.txt.");
        auto filename = std::filesystem::u8path(name);
        if (filename.has_root_path() || filename.has_parent_path() || filename.extension() != ".json")
            throw std::runtime_error("Invalid start scene filename.");

        SetScene(CrashOut::SceneSerializer::Load(
            CrashOut::AssetPath(std::filesystem::path(L"Scenes") / filename), resources));
        myUI.Init(*this);
        if (!settings.splashScreens.empty())
        {
            mySplash.Start(settings, resources);
            myGameStarted = !mySplash.IsActive();
            if (myGameStarted)
            {
                StartPlay();
            }
        }
        else
        {
            myGameStarted = true;
            StartPlay();
        }
    }

    void OnUpdate(float dt) override
    {
        if (mySplash.IsActive())
        {
            mySplash.Update(dt, GetResourceManager());
            if (!mySplash.IsActive() && !myGameStarted)
            {
                myGameStarted = true;
                StartPlay();
            }
        }
        else if (!myGameStarted)
        {
            myGameStarted = true;
            StartPlay();
        }
    }

    void OnRender() override
    {
        if (mySplash.IsActive())
        {
            myUI.Draw(*this, &mySplash);
            return;
        }
        Camera* view = &myFallbackCamera;
        if (GetScene().BuildPrimaryCamera(myGameCamera, GetWindowWidth(), GetWindowHeight()))
            view = &myGameCamera;
        RenderScene(*view, *myDefaultMaterial);
        myUI.Draw(*this);
    }

    void OnResize(UINT width, UINT height) override
    {
        myFallbackCamera.UpdateAspectRatio(width, height);
    }

    void OnShutdown() override
    {
        mySplash.Stop();
        myUI.Shutdown();
        if (myGameStarted)
        {
            StopPlay();
        }
        myDefaultMaterial.reset();
    }
};

CrashOut::Application* CrashOut::CreateApplication()
{
    return new GameRuntimeApp();
}
