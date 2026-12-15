#include "RuntimeUI.h"
#include "Core/EngineEntry.h"
#include "Core/AssetPath.h"
#include <array>
#include <fstream>
#include <stdexcept>

class GameRuntimeApp : public CrashOut::Application
{
    RuntimeUI myUI;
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
        ApplyProjectSettings(CrashOut::ProjectSettings::Load(CrashOut::AssetPath(L"ProjectSettings.json")));
        auto& resources = GetResourceManager();
        myFallbackCamera.Init(GetWindowWidth(), GetWindowHeight());
        myGameCamera.Init(GetWindowWidth(), GetWindowHeight());
        auto texture = resources.LoadTexture(CrashOut::AssetPath(
            L"Assets/Textures/PrototypeTexture.png").wstring());
        myDefaultMaterial = resources.CreateMaterial("DefaultMaterial", texture);

        LoadGameScripts(CrashOut::AssetPath(L"GameScripts.dll"));

        std::ifstream config(CrashOut::AssetPath(L"StartScene.txt"));
        std::string name;
        if (!std::getline(config, name) || name.empty())
            throw std::runtime_error("Missing start scene in StartScene.txt.");
        auto filename = std::filesystem::u8path(name);
        if (filename.has_root_path() || filename.has_parent_path() || filename.extension() != ".json")
            throw std::runtime_error("Invalid start scene filename.");

        SetScene(CrashOut::SceneSerializer::Load(
            CrashOut::AssetPath(std::filesystem::path(L"Scenes") / filename), resources));
        StartPlay();
        myUI.Init(*this);
    }

    void OnUpdate(float) override {}

    void OnRender() override
    {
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
        myUI.Shutdown();
        StopPlay();
        myDefaultMaterial.reset();
    }
};

CrashOut::Application* CrashOut::CreateApplication()
{
    return new GameRuntimeApp();
}
