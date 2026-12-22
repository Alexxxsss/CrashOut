#pragma once

#include "Core/ProjectSettings.h"
#include <d3d11.h>
#include <wrl/client.h>
#include <array>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

class ResourceManager;
class Texture;

namespace CrashOut
{
    class SplashPlayer
    {
    public:
        SplashPlayer();
        ~SplashPlayer();

        SplashPlayer(const SplashPlayer&) = delete;
        SplashPlayer& operator=(const SplashPlayer&) = delete;

        void Start(const ProjectSettings& aSettings, ResourceManager& aResources);
        void Stop();
        void Update(float aDeltaTime, ResourceManager& aResources);
        void SkipCurrent(ResourceManager& aResources);

        bool IsActive() const { return myActive; }
        bool CanSkipCurrent() const;

        ID3D11ShaderResourceView* GetTextureSRV() const;
        int GetWidth() const { return myFrameWidth; }
        int GetHeight() const { return myFrameHeight; }
        float GetImageAlpha() const { return myImageAlpha; }
        std::array<float, 3> GetBackgroundColor() const { return myCurrentBg; }

    private:
        struct VideoState;

        bool BeginItem(size_t anIndex, ResourceManager& aResources);
        bool OpenVideo(const std::string& anAssetPath, ResourceManager& aResources);
        bool ReadNextVideoFrame();
        void CloseVideo();

        bool myActive = false;
        bool myInGap = false;
        size_t myIndex = 0;
        float myElapsed = 0.0f;
        float myGapSeconds = 0.35f;
        std::array<float, 3> myGapColor{ 0.0f, 0.0f, 0.0f };
        std::array<float, 3> myCurrentBg{ 0.0f, 0.0f, 0.0f };
        float myImageAlpha = 0.0f;
        int myFrameWidth = 0;
        int myFrameHeight = 0;
        std::vector<SplashScreenItem> myItems;
        std::shared_ptr<Texture> myCurrentImage;
        std::unique_ptr<VideoState> myVideo;
    };
}
