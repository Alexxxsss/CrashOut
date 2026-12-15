#include "ProfilerPanel.h"
#include "Renderer/Renderer.h"
#include "Resources/ResourceManager.h"
#include "Scene/Scene.h"
#include "Ecs/Components.h"
#include "imgui.h"
#include <psapi.h>
#include <algorithm>
#include <cinttypes>

namespace
{
    using CrashOut::Profiler::Stage;
    using CrashOut::Profiler::Frame;
    constexpr double MiB = 1024.0 * 1024.0;

    const CrashOut::Profiler::Timing& Timing(const Frame& frame, Stage stage)
    {
        return frame.timings[static_cast<std::size_t>(stage)];
    }

    template<class T> std::size_t ComponentCount(const Registry& registry)
    {
        const auto* pool = registry.GetPool<T>();
        return pool ? pool->data.size() : 0;
    }

    void Count(const char* label, std::uint64_t value)
    {
        ImGui::Text("%s: %" PRIu64, label, value);
    }

    void TimingRow(const Frame& frame, Stage stage, const char* name, int depth = 0)
    {
        auto& value = Timing(frame, stage);
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        if (depth) ImGui::Indent(ImGui::GetStyle().IndentSpacing*depth);
        ImGui::TextUnformatted(name);
        if (depth) ImGui::Unindent(ImGui::GetStyle().IndentSpacing*depth);
        ImGui::TableNextColumn();
        ImGui::Text("%.3f", value.milliseconds);
        ImGui::TableNextColumn();
        ImGui::Text("%" PRIu64, value.calls);
    }
}

ProfilerPanel::~ProfilerPanel()
{
    if (myRecording) CrashOut::Profiler::SetFrame(nullptr);
}

void ProfilerPanel::Toggle()
{
    myOpen = !myOpen;
    myFocus = myOpen;
}

void ProfilerPanel::Clear()
{
    myHistoryCount = myHistoryOffset = 0;
    myHasSample = false;
    myGpuFrame = 0;
    // Ignore outstanding queries from before the clear. Never reuse an
    // outstanding query until the driver has finished with it.
    myMinGpuFrame = myFrameNumber + 1;
}

void ProfilerPanel::InitGpu(Renderer& renderer)
{
    if (myGpuInitialized) return;
    myGpuInitialized = true;
    auto* device = renderer.GetDevice();
    if (!device) return;
    Microsoft::WRL::ComPtr<IDXGIDevice> dxgiDevice;
    Microsoft::WRL::ComPtr<IDXGIAdapter> adapter;
    if (SUCCEEDED(device->QueryInterface(IID_PPV_ARGS(dxgiDevice.GetAddressOf()))) &&
        SUCCEEDED(dxgiDevice->GetAdapter(adapter.GetAddressOf())))
        adapter.As(&myAdapter); // DXGI 1.4 is optional.

    D3D11_QUERY_DESC disjoint{ D3D11_QUERY_TIMESTAMP_DISJOINT, 0 };
    D3D11_QUERY_DESC timestamp{ D3D11_QUERY_TIMESTAMP, 0 };
    for (auto& slot : myGpuSlots)
    {
        if (FAILED(device->CreateQuery(&disjoint, slot.disjoint.GetAddressOf())) ||
            FAILED(device->CreateQuery(&timestamp, slot.start.GetAddressOf())) ||
            FAILED(device->CreateQuery(&timestamp, slot.end.GetAddressOf())))
            return;
    }
    myGpuAvailable = true;
}

void ProfilerPanel::PollGpu(ID3D11DeviceContext* context)
{
    if (!myGpuAvailable) return;
    // No Flush, blocking loops, or waiting for a particular frame.
    constexpr UINT flags = D3D11_ASYNC_GETDATA_DONOTFLUSH;
    for (auto& slot : myGpuSlots)
    {
        if (!slot.pending) continue;
        D3D11_QUERY_DATA_TIMESTAMP_DISJOINT data{};
        UINT64 start = 0, end = 0;
        const auto a = context->GetData(slot.disjoint.Get(), &data, sizeof(data), flags);
        const auto b = context->GetData(slot.start.Get(), &start, sizeof(start), flags);
        const auto c = context->GetData(slot.end.Get(), &end, sizeof(end), flags);
        if (FAILED(a) || FAILED(b) || FAILED(c))
        {
            myGpuAvailable = false;
            myGpuFrame = 0;
            return;
        }
        if (a != S_OK || b != S_OK || c != S_OK) continue;
        slot.pending = false;
        if (!data.Disjoint && data.Frequency && end >= start &&
            slot.frame >= myMinGpuFrame && slot.frame > myGpuFrame)
        {
            myGpuFrame = slot.frame;
            myGpuMs = 1000.0 * static_cast<double>(end - start) / data.Frequency;
        }
    }
}

void ProfilerPanel::BeginFrame(Renderer& renderer, Clock::time_point frameStart)
{
    if (!myOpen || myPaused) return;
    myRecording = true;
    myCurrent = {};
    myCurrent.number = ++myFrameNumber;
    myFrameStart = frameStart;
    CrashOut::Profiler::SetFrame(&myCurrent.engine);

    InitGpu(renderer);
    auto* context = renderer.GetContext();
    if (!context || !myGpuAvailable) return;
    PollGpu(context);
    if (!myGpuAvailable) return;
    for (auto& slot : myGpuSlots)
    {
        if (slot.pending) continue;
        slot.frame = myCurrent.number;
        myActiveGpu = &slot;
        context->Begin(slot.disjoint.Get());
        context->End(slot.start.Get());
        break;
    }
}

void ProfilerPanel::CaptureScene(CrashOut::Scene& scene, const ResourceManager& resources, bool playing)
{
    if (!myRecording) return;
    myCurrent.playing = playing;
    const auto& registry = scene.GetRegistry();
    myCurrent.entities = registry.GetEntityCount();
    myCurrent.meshes = ComponentCount<MeshComponent>(registry);
    myCurrent.audioSources = ComponentCount<AudioSourceComponent>(registry);
    if (playing)
    {
        const auto physics = scene.GetPhysics().GetCounters();
        myCurrent.bodies = physics.bodyCount;
        myCurrent.shapes = physics.shapeCount;
        myCurrent.contacts = physics.contactCount;
        if (auto* pool = registry.GetPool<AudioSourceComponent>())
            for (const auto& [entity, source] : pool->data)
                if (source.IsPlaying() && !source.IsPaused()) ++myCurrent.playingVoices;
    }
    myCurrent.models = resources.GetCachedModelCount();
    myCurrent.textures = resources.GetCachedTextureCount();
    myCurrent.materials = resources.GetCachedMaterialCount();
    myCurrent.shaders = resources.GetCachedShaderCount();

    PROCESS_MEMORY_COUNTERS_EX memory{};
    memory.cb = sizeof(memory);
    if (GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory), sizeof(memory)))
    {
        myCurrent.memoryValid = true;
        myCurrent.workingSet = memory.WorkingSetSize;
        myCurrent.privateBytes = memory.PrivateUsage;
    }
    DXGI_QUERY_VIDEO_MEMORY_INFO video{};
    if (myAdapter && SUCCEEDED(myAdapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &video)))
    {
        myCurrent.videoMemoryValid = true;
        myCurrent.gpuUsage = video.CurrentUsage;
        myCurrent.gpuBudget = video.Budget;
    }
}

void ProfilerPanel::FinishGpu(ID3D11DeviceContext* context)
{
    if (!myRecording) return;
    if (const auto* draw = ImGui::GetDrawData())
    {
        myCurrent.uiVertices = draw->TotalVtxCount;
        myCurrent.uiIndices = draw->TotalIdxCount;
        for (const auto* list : draw->CmdLists)
            for (const auto& command : list->CmdBuffer)
                if (!command.UserCallback && command.ElemCount) ++myCurrent.uiCommands;
    }
    if (myActiveGpu)
    {
        context->End(myActiveGpu->end.Get());
        context->End(myActiveGpu->disjoint.Get());
        myActiveGpu->pending = true;
        myActiveGpu = nullptr;
    }
}

void ProfilerPanel::EndFrame()
{
    if (!myRecording) return;
    myCurrent.frameMs = std::chrono::duration<double, std::milli>(Clock::now() - myFrameStart).count();
    CrashOut::Profiler::SetFrame(nullptr);
    myRecording = false;
    // A pause or clear button can be clicked in the middle of a frame.
    if (myPaused || myCurrent.number < myMinGpuFrame) return;
    myLatest = myCurrent;
    myHasSample = true;
    myHistory[myHistoryOffset] = static_cast<float>(myCurrent.frameMs);
    myHistoryOffset = (myHistoryOffset + 1) % HistorySize;
    myHistoryCount = (std::min)(myHistoryCount + 1, HistorySize);
}

void ProfilerPanel::Draw()
{
    if (!myOpen) return;
    ImGui::SetNextWindowSize(ImVec2(480, 580), ImGuiCond_FirstUseEver);
    if (myFocus) ImGui::SetNextWindowFocus();
    myFocus = false;
    if (!ImGui::Begin("Profiler", &myOpen))
    {
        ImGui::End();
        return;
    }
    if (ImGui::Button(myPaused ? "Resume" : "Pause")) myPaused = !myPaused;
    ImGui::SameLine();
    if (ImGui::Button("Clear history")) Clear();
    ImGui::SameLine();
    ImGui::TextDisabled("%s", myPaused ? "Paused" : "Recording");
    if (!myHasSample)
    {
        ImGui::TextUnformatted(myPaused ? "Resume to collect samples." : "Waiting for a completed frame...");
        ImGui::End();
        return;
    }

    const auto& s = myLatest;
    const auto& f = s.engine;
    double sum = 0;
    float peak = 0;
    for (int i = 0; i < myHistoryCount; ++i)
    {
        sum += myHistory[i];
        peak = (std::max)(peak, myHistory[i]);
    }
    const double average = sum / myHistoryCount;
    ImGui::Text("%s | Frame %" PRIu64, s.playing ? "Play mode" : "Edit mode", s.number);
    ImGui::Text("%.1f FPS   %.2f ms   (avg %.2f ms / peak %.2f ms)",
        average > 0 ? 1000.0 / average : 0.0, s.frameMs, average, peak);
    ImGui::PlotLines("##FrameHistory", myHistory.data(), myHistoryCount,
        myHistoryCount == HistorySize ? myHistoryOffset : 0, "Frame time (ms)",
        0, (std::max)(33.33f, peak), ImVec2(-1, 90));
    ImGui::TextDisabled("Frame includes editor event pump, update and Present.");
    if (myGpuFrame)
        ImGui::Text("GPU timestamp span: %.2f ms (frame %" PRIu64 ")", myGpuMs, myGpuFrame);
    else
        ImGui::TextDisabled("GPU timestamp span: %s", myGpuAvailable ? "waiting for query" : "unavailable");
    ImGui::TextDisabled("Async GPU span may include idle gaps; excludes Present.");

    if (ImGui::BeginTabBar("##ProfilerTabs"))
    {
        if (ImGui::BeginTabItem("CPU"))
        {
            ImGui::TextWrapped("Main-thread CPU wall times. Indented rows are included in their parent; no separate render/RHI thread is used.");
            if (ImGui::BeginTable("##Timings", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV))
            {
                ImGui::TableSetupColumn("Scope");
                ImGui::TableSetupColumn("Inclusive ms", ImGuiTableColumnFlags_WidthFixed);
                ImGui::TableSetupColumn("Calls", ImGuiTableColumnFlags_WidthFixed);
                ImGui::TableHeadersRow();
                TimingRow(f, Stage::Runtime, "Runtime start / tick");
                TimingRow(f, Stage::ScriptsUpdate, "Script update", true);
                TimingRow(f, Stage::ScriptsFixed, "Script fixed update", true);
                TimingRow(f, Stage::ScriptsCollision, "Script collision dispatch", true);
                TimingRow(f, Stage::Physics, "Physics step + sync", true);
                TimingRow(f, Stage::Audio, "Audio update", true);
                TimingRow(f, Stage::Scene, "Scene rendering");
                TimingRow(f, Stage::TerrainPrepare, "Terrain / foliage preparation", true);
                TimingRow(f, Stage::TerrainAssets, "Terrain asset validation / loading", 2);
                TimingRow(f, Stage::TerrainMeshBuild, "Terrain mesh generation / upload", 2);
                TimingRow(f, Stage::TerrainSplatCpu, "Splatmap CPU pixel generation", 2);
                TimingRow(f, Stage::TerrainSplatGpu, "Splatmap D3D11 allocation / upload", 2);
                TimingRow(f, Stage::TerrainFrameUpload, "Foliage frame constants upload", 2);
                TimingRow(f, Stage::TerrainFoliageIndex, "Foliage placement indexing", 2);
                TimingRow(f, Stage::TerrainFoliageCache, "Foliage chunk cache generation", 2);
                TimingRow(f, Stage::TerrainFoliageVisibility, "Foliage visibility / batching", 2);
                TimingRow(f, Stage::TerrainFoliageUpload, "Foliage instance buffer upload", 2);
                TimingRow(f, Stage::Shadows, "Shadow pass", true);
                TimingRow(f, Stage::Opaque, "Opaque submission", true);
                TimingRow(f, Stage::Transparent, "Transparent submission", true);
                TimingRow(f, Stage::PostProcess, "Post FX submission", true);
                TimingRow(f, Stage::Gizmos, "Gizmos");
                TimingRow(f, Stage::ImGuiRender, "ImGui rendering");
                TimingRow(f, Stage::Present, "Present / possible sync wait");
                double other = s.frameMs;
                for (Stage stage : { Stage::Runtime, Stage::Scene, Stage::Gizmos, Stage::ImGuiRender, Stage::Present })
                    other -= Timing(f, stage).milliseconds;
                ImGui::TableNextRow();
                ImGui::TableNextColumn(); ImGui::TextUnformatted("Other editor work");
                ImGui::TableNextColumn(); ImGui::Text("%.3f", (std::max)(0.0, other));
                ImGui::TableNextColumn(); ImGui::TextUnformatted("-");
                ImGui::EndTable();
            }
            ImGui::TextDisabled("Present time can include VSync/driver waits; not isolated idle time.");
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Rendering"))
        {
            ImGui::TextUnformatted("Model submissions (main + shadow passes)");
            Count("Indexed draw calls", f.modelDraws);
            Count("Triangles submitted", f.modelTriangles);
            Count("Mesh buffer vertex count (per draw)", f.modelVertices);
            Count("Shader Use calls", f.shaderUses);
            Count("Material Use calls", f.materialUses);
            ImGui::Separator();
            Count("Opaque mesh items", f.opaqueMeshes);
            Count("Transparent mesh items", f.transparentMeshes);
            Count("Skipped mesh items (missing model/transform)", f.skippedMeshes);
            Count("Camera-frustum culled mesh items", f.culledMeshes);
            Count("Scene mesh components", s.meshes);
            ImGui::Separator();
            Count("Visible foliage instances", f.foliageVisible);
            Count("Foliage distance culled", f.foliageDistanceCulled);
            Count("Foliage frustum culled", f.foliageFrustumCulled);
            Count("Foliage instance batches", f.foliageBatches);
            Count("Foliage spatial groups tested", f.foliageGroupsTested);
            Count("Foliage spatial groups rejected", f.foliageGroupsRejected);
            Count("Foliage chunk cache rebuilds", f.foliageCacheRebuilds);
            Count("Foliage partial chunk refreshes", f.foliagePartialRefreshes);
            Count("Foliage instances resampled", f.foliageInstancesResampled);
            Count("Foliage refreshes deferred", f.foliageRefreshDeferred);
            Count("Terrain splatmap allocations", f.terrainSplatAllocations);
            Count("Terrain splatmap partial/full updates", f.terrainSplatUpdates);
            Count("Terrain splatmap lattice texels uploaded", f.terrainSplatTexels);
            ImGui::TextWrapped("Model counters exclude skybox, gizmos and ImGui. Shader/material Use calls count bindings, not unique state switches. Culling excludes animated/custom-shader meshes and does not affect shadow submissions.");
            ImGui::Separator();
            ImGui::TextUnformatted("Editor UI");
            Count("Draw commands", s.uiCommands);
            Count("Vertices", s.uiVertices);
            Count("Indices", s.uiIndices);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Memory"))
        {
            if (s.memoryValid)
            {
                ImGui::Text("Process working set: %.1f MiB", s.workingSet / MiB);
                ImGui::Text("Process private bytes: %.1f MiB", s.privateBytes / MiB);
            }
            else ImGui::TextDisabled("Process memory unavailable");
            if (s.videoMemoryValid)
            {
                ImGui::Text("DXGI local usage: %.1f MiB", s.gpuUsage / MiB);
                ImGui::Text("DXGI local budget: %.1f MiB", s.gpuBudget / MiB);
            }
            else ImGui::TextDisabled("DXGI video memory unavailable");
            ImGui::TextWrapped("Process totals, not per-asset allocation measurements. Local GPU memory may be shared on integrated adapters.");
            ImGui::Separator();
            ImGui::TextUnformatted("Resource manager cache");
            Count("Models", s.models);
            Count("Textures", s.textures);
            Count("Materials", s.materials);
            Count("Shader pairs", s.shaders);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Subsystems"))
        {
            Count("Scene entities", s.entities);
            Count("Script update/fixed/collision callbacks", f.scriptCallbacks);
            ImGui::Separator();
            Count("Physics bodies", s.bodies);
            Count("Physics shapes", s.shapes);
            Count("Physics contacts", s.contacts);
            Count("Fixed steps", f.fixedSteps);
            Count("Collision/trigger events", f.collisionEvents);
            ImGui::TextDisabled("Physics bodies, contacts and audio playback are Play-mode metrics.");
            ImGui::Separator();
            Count("Audio source components", s.audioSources);
            Count("Playing audio sources", s.playingVoices);
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    ImGui::End();
}
