#pragma once

#include "Core/Profiler.h"
#include <array>
#include <d3d11.h>
#include <dxgi1_4.h>
#include <wrl/client.h>

class Renderer;
class ResourceManager;
namespace CrashOut { class Scene; }

class ProfilerPanel
{
public:
    ~ProfilerPanel();
    void Toggle();
    void Draw();
    void BeginFrame(Renderer& renderer, std::chrono::steady_clock::time_point frameStart);
    void CaptureScene(CrashOut::Scene& scene, const ResourceManager& resources, bool playing);
    void FinishGpu(ID3D11DeviceContext* context);
    void EndFrame();

private:
    using Clock = std::chrono::steady_clock;
    using Query = Microsoft::WRL::ComPtr<ID3D11Query>;

    struct Sample
    {
        CrashOut::Profiler::Frame engine;
        double frameMs = 0;
        std::uint64_t number = 0;
        std::size_t entities = 0, meshes = 0, audioSources = 0, playingVoices = 0;
        std::size_t models = 0, textures = 0, materials = 0, shaders = 0;
        int bodies = 0, shapes = 0, contacts = 0;
        int uiVertices = 0, uiIndices = 0, uiCommands = 0;
        std::uint64_t workingSet = 0, privateBytes = 0, gpuUsage = 0, gpuBudget = 0;
        bool playing = false, memoryValid = false, videoMemoryValid = false;
    };

    struct GpuSlot
    {
        Query disjoint, start, end;
        bool pending = false;
        std::uint64_t frame = 0;
    };

    void InitGpu(Renderer& renderer);
    void PollGpu(ID3D11DeviceContext* context);
    void Clear();

    static constexpr int HistorySize = 240;
    std::array<float, HistorySize> myHistory{};
    int myHistoryCount = 0, myHistoryOffset = 0;
    Sample myCurrent{}, myLatest{};
    bool myHasSample = false, myOpen = false, myPaused = false, myFocus = false;
    bool myRecording = false;
    Clock::time_point myFrameStart{};
    std::uint64_t myFrameNumber = 0, myMinGpuFrame = 1, myGpuFrame = 0;
    double myGpuMs = 0;
    bool myGpuInitialized = false, myGpuAvailable = false;
    std::array<GpuSlot, 4> myGpuSlots{};
    GpuSlot* myActiveGpu = nullptr;
    Microsoft::WRL::ComPtr<IDXGIAdapter3> myAdapter;
};
