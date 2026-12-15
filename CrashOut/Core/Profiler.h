#pragma once

#include "EngineAPI.h"
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>

namespace CrashOut::Profiler
{
    // Explicit, main-thread instrumentation. No allocations or locks per scope.
    enum class Stage : std::size_t
    {
        Runtime, ScriptsUpdate, ScriptsFixed, ScriptsCollision, Physics,
        Audio, Scene, Shadows, Opaque, Transparent, Gizmos, ImGuiRender, Present, PostProcess, TerrainPrepare,
        TerrainAssets, TerrainMeshBuild, TerrainSplatCpu, TerrainSplatGpu, TerrainFrameUpload,
        TerrainFoliageIndex, TerrainFoliageCache, TerrainFoliageVisibility, TerrainFoliageUpload, Count
    };

    struct Timing
    {
        double milliseconds = 0;
        std::uint64_t calls = 0;
    };

    struct Frame
    {
        std::array<Timing, static_cast<std::size_t>(Stage::Count)> timings{};
        std::uint64_t modelDraws = 0, modelVertices = 0, modelTriangles = 0;
        std::uint64_t shaderUses = 0, materialUses = 0;
        std::uint64_t opaqueMeshes = 0, transparentMeshes = 0, skippedMeshes = 0, culledMeshes = 0;
        std::uint64_t foliageVisible = 0, foliageDistanceCulled = 0, foliageFrustumCulled = 0, foliageBatches = 0;
        std::uint64_t foliageGroupsTested = 0, foliageGroupsRejected = 0, foliageCacheRebuilds = 0;
        std::uint64_t terrainSplatAllocations = 0, terrainSplatUpdates = 0, terrainSplatTexels = 0;
        std::uint64_t foliageRefreshDeferred = 0, foliagePartialRefreshes = 0, foliageInstancesResampled = 0;
        std::uint64_t fixedSteps = 0, collisionEvents = 0;
        std::uint64_t scriptCallbacks = 0;
    };

    // The editor owns the sample. The engine DLL and editor share this one
    // thread-local pointer; the standalone runtime never needs to enable it.
    CRASHOUT_API void SetFrame(Frame* frame) noexcept;
    CRASHOUT_API Frame* GetFrame() noexcept;

    class Scope
    {
    public:
        explicit Scope(Stage stage) noexcept : myFrame(GetFrame()), myStage(stage)
        {
            if (myFrame) myStart = Clock::now();
        }
        ~Scope()
        {
            if (!myFrame) return;
            auto& timing = myFrame->timings[static_cast<std::size_t>(myStage)];
            timing.milliseconds += std::chrono::duration<double, std::milli>(Clock::now() - myStart).count();
            ++timing.calls;
        }
        Scope(const Scope&) = delete;
        Scope& operator=(const Scope&) = delete;
    private:
        using Clock = std::chrono::steady_clock;
        Frame* myFrame;
        Stage myStage;
        Clock::time_point myStart{};
    };
}
