#include "SplashPlayer.h"
#include "Core/AssetPack.h"
#include "Core/Debug.h"
#include "Renderer/Renderer.h"
#include "Renderer/Texture.h"
#include "Resources/ResourceManager.h"

#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace CrashOut
{
    struct SplashPlayer::VideoState
    {
        bool mfStarted = false;
        bool comStarted = false;
        ComPtr<IMFSourceReader> reader;
        ComPtr<ID3D11Texture2D> gpuTexture;
        ComPtr<ID3D11ShaderResourceView> srv;
        UINT width = 0;
        UINT height = 0;
        LONG stride = 0;
        double currentSampleSec = 0.0;
        double nextSampleSec = 0.0;
        double playbackTime = 0.0;
        bool endOfStream = false;
        bool hasFrame = false;
        std::filesystem::path tempFile;
        std::vector<uint8_t> uploadBuffer;
    };

    SplashPlayer::SplashPlayer() = default;

    SplashPlayer::~SplashPlayer()
    {
        Stop();
    }

    void SplashPlayer::CloseVideo()
    {
        if (!myVideo)
        {
            return;
        }
        auto v = std::move(myVideo);
        v->srv.Reset();
        v->gpuTexture.Reset();
        v->reader.Reset();
        if (v->mfStarted)
        {
            MFShutdown();
        }
        if (v->comStarted)
        {
            CoUninitialize();
        }
        if (!v->tempFile.empty())
        {
            std::error_code ec;
            std::filesystem::remove(v->tempFile, ec);
        }
    }

    void SplashPlayer::Stop()
    {
        CloseVideo();
        myCurrentImage.reset();
        myItems.clear();
        myActive = false;
        myInGap = false;
        myIndex = 0;
        myElapsed = 0.0f;
        myImageAlpha = 0.0f;
        myFrameWidth = 0;
        myFrameHeight = 0;
    }

    bool SplashPlayer::CanSkipCurrent() const
    {
        if (!myActive || myInGap || myIndex >= myItems.size())
        {
            return false;
        }
        return myItems[myIndex].skippable;
    }

    ID3D11ShaderResourceView* SplashPlayer::GetTextureSRV() const
    {
        if (!myActive || myInGap)
        {
            return nullptr;
        }
        if (myVideo && myVideo->srv)
        {
            return myVideo->srv.Get();
        }
        if (myCurrentImage)
        {
            return myCurrentImage->GetShaderResourceView();
        }
        return nullptr;
    }

    bool SplashPlayer::OpenVideo(const std::string& anAssetPath, ResourceManager& aResources)
    {
        CloseVideo();
        myVideo = std::make_unique<VideoState>();

        const HRESULT comHr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        if (SUCCEEDED(comHr))
        {
            myVideo->comStarted = true;
        }
        const HRESULT mfHr = MFStartup(MF_VERSION);
        if (FAILED(mfHr))
        {
            CrashOut::Debug::LogWarning("Failed to initialize Windows Media Foundation for splash video.", "Splash");
            CloseVideo();
            return false;
        }
        myVideo->mfStarted = true;

        std::filesystem::path resolvedPath;
        const auto relPath = std::filesystem::u8path(anAssetPath);
        std::vector<uint8_t> packedBytes;
        if (AssetPack::ReadBytes(relPath, packedBytes) && !packedBytes.empty())
        {
            std::error_code ec;
            const auto tempDir = std::filesystem::temp_directory_path(ec);
            const std::wstring tempName = L"crashout_splash_" + std::to_wstring(GetCurrentProcessId()) +
                L"_" + std::to_wstring(GetTickCount64()) + L".mp4";
            myVideo->tempFile = tempDir / tempName;
            std::ofstream out(myVideo->tempFile, std::ios::binary | std::ios::trunc);
            if (!out)
            {
                CloseVideo();
                return false;
            }
            out.write(reinterpret_cast<const char*>(packedBytes.data()), static_cast<std::streamsize>(packedBytes.size()));
            out.close();
            resolvedPath = myVideo->tempFile;
        }
        else
        {
            resolvedPath = aResources.ResolveAssetPath(relPath);
        }

        if (!std::filesystem::is_regular_file(resolvedPath))
        {
            CrashOut::Debug::LogWarning("Splash video not found: " + anAssetPath, "Splash");
            CloseVideo();
            return false;
        }

        ComPtr<IMFAttributes> attrs;
        if (FAILED(MFCreateAttributes(attrs.GetAddressOf(), 2)))
        {
            CloseVideo();
            return false;
        }
        attrs->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);

        HRESULT hr = MFCreateSourceReaderFromURL(resolvedPath.c_str(), attrs.Get(), myVideo->reader.GetAddressOf());
        if (FAILED(hr) || !myVideo->reader)
        {
            CrashOut::Debug::LogWarning("Could not open splash MP4: " + anAssetPath, "Splash");
            CloseVideo();
            return false;
        }

        // Deselect all streams, then select only the first video stream.
        myVideo->reader->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS), FALSE);
        hr = myVideo->reader->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), TRUE);
        if (FAILED(hr))
        {
            CloseVideo();
            return false;
        }

        ComPtr<IMFMediaType> outputType;
        if (FAILED(MFCreateMediaType(outputType.GetAddressOf())))
        {
            CloseVideo();
            return false;
        }
        outputType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
        outputType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
        hr = myVideo->reader->SetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), nullptr, outputType.Get());
        if (FAILED(hr))
        {
            CrashOut::Debug::LogWarning("Could not configure RGB32 decode for splash MP4: " + anAssetPath, "Splash");
            CloseVideo();
            return false;
        }

        ComPtr<IMFMediaType> actualType;
        if (FAILED(myVideo->reader->GetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), actualType.GetAddressOf())))
        {
            CloseVideo();
            return false;
        }
        UINT32 w = 0, h = 0;
        if (FAILED(MFGetAttributeSize(actualType.Get(), MF_MT_FRAME_SIZE, &w, &h)) || w == 0 || h == 0)
        {
            CloseVideo();
            return false;
        }
        UINT32 rawStride = 0;
        if (SUCCEEDED(actualType->GetUINT32(MF_MT_DEFAULT_STRIDE, &rawStride)))
        {
            myVideo->stride = static_cast<LONG>(rawStride);
        }
        else
        {
            myVideo->stride = static_cast<LONG>(w * 4);
        }
        myVideo->width = w;
        myVideo->height = h;
        myFrameWidth = static_cast<int>(w);
        myFrameHeight = static_cast<int>(h);

        auto* device = aResources.GetRenderer().GetDevice();
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = w;
        desc.Height = h;
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_DYNAMIC;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        if (FAILED(device->CreateTexture2D(&desc, nullptr, myVideo->gpuTexture.GetAddressOf())))
        {
            CloseVideo();
            return false;
        }
        D3D11_SHADER_RESOURCE_VIEW_DESC srvDesc{};
        srvDesc.Format = desc.Format;
        srvDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        srvDesc.Texture2D.MipLevels = 1;
        if (FAILED(device->CreateShaderResourceView(myVideo->gpuTexture.Get(), &srvDesc, myVideo->srv.GetAddressOf())))
        {
            CloseVideo();
            return false;
        }

        // Decode the first frame immediately so there's no blank flicker on frame 0.
        if (!ReadNextVideoFrame())
        {
            CloseVideo();
            return false;
        }
        return true;
    }

    bool SplashPlayer::ReadNextVideoFrame()
    {
        if (!myVideo || !myVideo->reader || myVideo->endOfStream)
        {
            return false;
        }

        while (true)
        {
            DWORD streamIndex = 0;
            DWORD flags = 0;
            LONGLONG timestamp = 0;
            ComPtr<IMFSample> sample;
            const HRESULT hr = myVideo->reader->ReadSample(
                static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM),
                0,
                &streamIndex,
                &flags,
                &timestamp,
                sample.GetAddressOf());
            if (FAILED(hr) || (flags & MF_SOURCE_READERF_ENDOFSTREAM))
            {
                myVideo->endOfStream = true;
                return false;
            }
            if (!sample)
            {
                continue;
            }
            ComPtr<IMFMediaBuffer> buffer;
            if (FAILED(sample->ConvertToContiguousBuffer(buffer.GetAddressOf())) || !buffer)
            {
                continue;
            }
            BYTE* rawData = nullptr;
            DWORD maxLen = 0, curLen = 0;
            if (FAILED(buffer->Lock(&rawData, &maxLen, &curLen)) || !rawData)
            {
                continue;
            }

            const UINT w = myVideo->width;
            const UINT h = myVideo->height;
            const size_t rowBytes = static_cast<size_t>(w) * 4;
            const LONG absStride = (myVideo->stride < 0) ? -myVideo->stride : myVideo->stride;
            const bool bottomUp = (myVideo->stride < 0);

            if (curLen >= rowBytes * h || (absStride > 0 && curLen >= static_cast<size_t>(absStride) * (h - 1) + rowBytes))
            {
                myVideo->uploadBuffer.resize(rowBytes * h);
                for (UINT y = 0; y < h; ++y)
                {
                    const UINT srcRow = bottomUp ? (h - 1 - y) : y;
                    const size_t srcOffset = static_cast<size_t>(srcRow) * (absStride > 0 ? static_cast<size_t>(absStride) : rowBytes);
                    uint8_t* dst = myVideo->uploadBuffer.data() + static_cast<size_t>(y) * rowBytes;
                    if (srcOffset + rowBytes <= curLen)
                    {
                        std::memcpy(dst, rawData + srcOffset, rowBytes);
                        // Ensure alpha channel is fully opaque for RGB32 video frames.
                        for (UINT x = 0; x < w; ++x)
                        {
                            dst[x * 4 + 3] = 255;
                        }
                    }
                }
                myVideo->hasFrame = true;
            }
            buffer->Unlock();

            myVideo->currentSampleSec = static_cast<double>(timestamp) * 1e-7;
            LONGLONG duration = 0;
            if (SUCCEEDED(sample->GetSampleDuration(&duration)) && duration > 0)
            {
                myVideo->nextSampleSec = myVideo->currentSampleSec + static_cast<double>(duration) * 1e-7;
            }
            else
            {
                myVideo->nextSampleSec = myVideo->currentSampleSec + (1.0 / 30.0);
            }
            return myVideo->hasFrame;
        }
    }

    bool SplashPlayer::BeginItem(size_t anIndex, ResourceManager& aResources)
    {
        CloseVideo();
        myCurrentImage.reset();
        myFrameWidth = 0;
        myFrameHeight = 0;
        myElapsed = 0.0f;
        myInGap = false;

        while (anIndex < myItems.size())
        {
            myIndex = anIndex;
            const auto& item = myItems[myIndex];
            myCurrentBg = item.baseColor;
            if (item.IsVideo())
            {
                if (OpenVideo(item.assetPath, aResources))
                {
                    myImageAlpha = 1.0f;
                    return true;
                }
            }
            else
            {
                try
                {
                    const auto path = aResources.ResolveAssetPath(std::filesystem::u8path(item.assetPath));
                    // Load as linear UNORM (not _SRGB) because ImGui renders straight
                    // to the UNORM backbuffer without re-applying sRGB gamma.
                    auto tex = aResources.LoadTexture(path.wstring(), true);
                    if (tex && tex->GetShaderResourceView())
                    {
                        myCurrentImage = std::move(tex);
                        ComPtr<ID3D11Resource> res;
                        myCurrentImage->GetShaderResourceView()->GetResource(res.GetAddressOf());
                        ComPtr<ID3D11Texture2D> tex2D;
                        if (res && SUCCEEDED(res.As(&tex2D)))
                        {
                            D3D11_TEXTURE2D_DESC desc{};
                            tex2D->GetDesc(&desc);
                            myFrameWidth = static_cast<int>(desc.Width);
                            myFrameHeight = static_cast<int>(desc.Height);
                        }
                        else
                        {
                            myFrameWidth = 1280;
                            myFrameHeight = 720;
                        }
                        myImageAlpha = (item.fadeIn > 0.001f) ? 0.0f : 1.0f;
                        return true;
                    }
                }
                catch (const std::exception& e)
                {
                    CrashOut::Debug::LogWarning("Could not load splash PNG '" + item.assetPath + "': " + e.what(), "Splash");
                }
            }
            ++anIndex;
        }
        Stop();
        return false;
    }

    void SplashPlayer::Start(const ProjectSettings& aSettings, ResourceManager& aResources)
    {
        Stop();
        if (aSettings.splashScreens.empty())
        {
            return;
        }
        myItems = aSettings.splashScreens;
        myGapSeconds = (std::max)(0.0f, aSettings.splashGapSeconds);
        myGapColor = aSettings.splashGapColor;
        myActive = true;
        BeginItem(0, aResources);
    }

    void SplashPlayer::SkipCurrent(ResourceManager& aResources)
    {
        if (!myActive)
        {
            return;
        }
        if (myInGap)
        {
            BeginItem(myIndex + 1, aResources);
            return;
        }
        if (myIndex + 1 < myItems.size() && myGapSeconds > 0.001f)
        {
            CloseVideo();
            myCurrentImage.reset();
            myInGap = true;
            myElapsed = 0.0f;
            myImageAlpha = 0.0f;
            myCurrentBg = myGapColor;
        }
        else
        {
            BeginItem(myIndex + 1, aResources);
        }
    }

    void SplashPlayer::Update(float aDeltaTime, ResourceManager& aResources)
    {
        if (!myActive)
        {
            return;
        }
        const float dt = std::clamp(aDeltaTime, 0.0f, 0.1f);
        myElapsed += dt;

        if (myInGap)
        {
            myCurrentBg = myGapColor;
            myImageAlpha = 0.0f;
            if (myElapsed >= myGapSeconds)
            {
                BeginItem(myIndex + 1, aResources);
            }
            return;
        }

        if (myIndex >= myItems.size())
        {
            Stop();
            return;
        }
        const auto& item = myItems[myIndex];
        myCurrentBg = item.baseColor;

        if (item.IsVideo() && myVideo)
        {
            const float speed = std::clamp(item.playbackSpeed, 0.25f, 4.0f);
            myVideo->playbackTime += static_cast<double>(dt) * static_cast<double>(speed);

            while (!myVideo->endOfStream && myVideo->playbackTime >= myVideo->nextSampleSec)
            {
                ReadNextVideoFrame();
            }

            if (myVideo->hasFrame && myVideo->gpuTexture && !myVideo->uploadBuffer.empty())
            {
                auto* ctx = aResources.GetRenderer().GetContext();
                D3D11_MAPPED_SUBRESOURCE mapped{};
                if (SUCCEEDED(ctx->Map(myVideo->gpuTexture.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
                {
                    const size_t rowBytes = static_cast<size_t>(myVideo->width) * 4;
                    for (UINT y = 0; y < myVideo->height; ++y)
                    {
                        std::memcpy(
                            static_cast<uint8_t*>(mapped.pData) + static_cast<size_t>(y) * mapped.RowPitch,
                            myVideo->uploadBuffer.data() + static_cast<size_t>(y) * rowBytes,
                            rowBytes);
                    }
                    ctx->Unmap(myVideo->gpuTexture.Get(), 0);
                }
            }

            myImageAlpha = 1.0f;
            if (myVideo->endOfStream)
            {
                SkipCurrent(aResources);
            }
        }
        else
        {
            const float fadeIn = (std::max)(0.0f, item.fadeIn);
            const float hold = (std::max)(0.1f, item.duration);
            const float fadeOut = (std::max)(0.0f, item.fadeOut);
            const float total = fadeIn + hold + fadeOut;

            if (myElapsed < fadeIn && fadeIn > 0.001f)
            {
                myImageAlpha = std::clamp(myElapsed / fadeIn, 0.0f, 1.0f);
            }
            else if (myElapsed < fadeIn + hold)
            {
                myImageAlpha = 1.0f;
            }
            else if (myElapsed < total && fadeOut > 0.001f)
            {
                myImageAlpha = std::clamp(1.0f - (myElapsed - (fadeIn + hold)) / fadeOut, 0.0f, 1.0f);
            }
            else
            {
                myImageAlpha = 0.0f;
                SkipCurrent(aResources);
            }
        }
    }
}
