#include "Core/Profiler.h"
#include "AudioSystem.h"
#include "Core/AssetPack.h"
#include <cstring>
#include "Scene/Scene.h"
#include "Ecs/TransformSystem.h"
#include "Resources/ResourceManager.h"
#include <Audio.h>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <unordered_map>

namespace CrashOut
{
    namespace
    {
        float SafeClamp(float value, float low, float high, float fallback)
        {
            return std::isfinite(value) ? (std::clamp)(value, low, high) : fallback;
        }

        void SetOrientation(DirectX::AudioListener& listener, const DirectX::XMFLOAT4& rotation)
        {
            using namespace DirectX;
            const auto q = XMLoadFloat4(&rotation);
            listener.SetOrientation(XMVector3Rotate(XMVectorSet(0, 0, 1, 0), q),
                XMVector3Rotate(XMVectorSet(0, 1, 0, 0), q));
        }
    }

    struct AudioSystem::Impl
    {
        struct Voice
        {
            std::string path;
            bool spatial = false;
            bool loop = false;
            // Destruction is reverse declaration order: instance before effect.
            std::unique_ptr<DirectX::SoundEffect> effect;
            std::unique_ptr<DirectX::SoundEffectInstance> instance;
        };

        // Destroy all voices before the engine. COM is balanced on the runtime thread.
        bool ownsCom = false;
        std::unique_ptr<DirectX::AudioEngine> engine;
        std::unordered_map<Entity, Voice> voices;

        ~Impl()
        {
            voices.clear();
            engine.reset();
            if (ownsCom) CoUninitialize();
        }

        void EnsureEngine()
        {
            if (engine) return;
            if (!ownsCom)
            {
                const HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
                if (FAILED(hr) && hr != RPC_E_CHANGED_MODE)
                    throw std::runtime_error("Could not initialize COM for audio");
                ownsCom = SUCCEEDED(hr);
            }
            engine = std::make_unique<DirectX::AudioEngine>(DirectX::AudioEngine_DisableDopplerEffect);
            if (!engine->IsAudioDevicePresent())
                std::cerr << "Audio: no output device; playback is unavailable.\n";
        }
    };

    AudioSystem::AudioSystem() = default;
    AudioSystem::~AudioSystem() = default;

    void AudioSystem::Stop() noexcept
    {
        myImpl.reset();
    }

    void AudioSystem::Update(Scene& scene, ResourceManager& resources)
    {
        Profiler::Scope timing(Profiler::Stage::Audio);
        using namespace DirectX;
        auto& registry = scene.GetRegistry();
        auto* pool = registry.GetPool<AudioSourceComponent>();
        if (!pool || pool->data.empty())
        {
            if (myImpl) myImpl->voices.clear();
            return;
        }
        if (!myImpl) myImpl = std::make_unique<Impl>();
        auto& state = *myImpl;

        // Releasing an instance stops it, including looping audio on destroyed entities.
        for (auto it = state.voices.begin(); it != state.voices.end();)
        {
            if (!registry.HasComponent<AudioSourceComponent>(it->first))
                it = state.voices.erase(it);
            else ++it;
        }
        if (state.engine)
        {
            try
            {
                if (!state.engine->Update() && state.engine->IsCriticalError())
                {
                    std::cerr << "Audio: output device lost; call Play after reconnecting it.\n";
                    state.voices.clear();
                    state.engine.reset();
                }
            }
            catch (const std::exception& e)
            {
                std::cerr << "Audio update: " << e.what() << '\n';
                state.voices.clear();
                state.engine.reset();
            }
        }

        AudioListener listener;
        // The engine is left-handed: +Z is forward, +Y is up.
        listener.SetOrientation(XMFLOAT3{0, 0, 1}, XMFLOAT3{0, 1, 0});
        const Entity camera = scene.GetPrimaryCamera();
        if (camera && registry.HasComponent<TransformComponent>(camera))
        {
            listener.SetPosition(TransformSystem::GetWorldPosition(registry, camera));
            SetOrientation(listener, TransformSystem::GetWorldRotation(registry, camera));
        }

        for (auto& [entity, a] : pool->data)
        {
            using Command = AudioSourceComponent::Command;
            if (!a.enabled || !IsEntityActive(registry, entity))
            {
                state.voices.erase(entity);
                a.myCommand = Command::None;
                a.myPlaying = a.myPaused = false;
                continue;
            }
            auto command = a.myCommand;
            a.myCommand = Command::None;
            if (!a.mySeen)
            {
                state.voices.erase(entity); // Handles remove/re-add between updates.
                a.mySeen = true;
                if (command == Command::None && a.playOnAwake) command = Command::Play;
            }
            a.myPlaying = a.myPaused = false;
            if (a.assetPath.empty())
            {
                state.voices.erase(entity);
                continue;
            }

            try
            {
                auto found = state.voices.find(entity);
                bool pauseAfterRestart = false;
                if (found != state.voices.end())
                {
                    auto& old = found->second;
                    if (old.path != a.assetPath || old.spatial != a.spatial3D || old.loop != a.loop)
                    {
                        const auto previous = old.instance->GetState();
                        if (command == Command::None && previous != STOPPED)
                        {
                            command = Command::Play;
                            pauseAfterRestart = previous == PAUSED;
                        }
                        state.voices.erase(found);
                        found = state.voices.end();
                    }
                }

                if (command == Command::Play && found == state.voices.end())
                {
                    state.EnsureEngine();
                    // A silent engine can be retried explicitly after plugging in a device.
                    if (!state.engine->IsAudioDevicePresent() && !state.engine->Reset()) continue;
                    Impl::Voice voice;
                    voice.path = a.assetPath;
                    voice.spatial = a.spatial3D;
                    voice.loop = a.loop;
                    auto relative = std::filesystem::u8path(a.assetPath).lexically_normal();
                    if (relative.has_root_path())
                        throw std::runtime_error("Expected a relative audio asset path");
                    for (const auto& part : relative)
                        if (part == "..") throw std::runtime_error("Audio asset path escapes root");
                    auto path = resources.ResolveAssetPath(relative);
                    std::vector<uint8_t> packedWav;
                    if (AssetPack::ReadBytes(path, packedWav))
                    {
                        auto readU32 = [&](size_t off) -> uint32_t {
                            uint32_t v = 0;
                            if (off + 4 <= packedWav.size()) std::memcpy(&v, packedWav.data() + off, 4);
                            return v;
                        };
                        if (packedWav.size() < 44 || std::memcmp(packedWav.data(), "RIFF", 4) != 0 ||
                            std::memcmp(packedWav.data() + 8, "WAVE", 4) != 0)
                            throw std::runtime_error("Invalid packed WAV audio: " + a.assetPath);
                        size_t pos = 12;
                        size_t fmtOff = 0, fmtSize = 0, dataOff = 0, dataSize = 0;
                        while (pos + 8 <= packedWav.size())
                        {
                            const uint32_t chunkSize = readU32(pos + 4);
                            if (std::memcmp(packedWav.data() + pos, "fmt ", 4) == 0)
                            {
                                fmtOff = pos + 8;
                                fmtSize = chunkSize;
                            }
                            else if (std::memcmp(packedWav.data() + pos, "data", 4) == 0)
                            {
                                dataOff = pos + 8;
                                dataSize = chunkSize;
                            }
                            pos += 8 + chunkSize + (chunkSize & 1u);
                        }
                        if (!fmtOff || fmtSize < sizeof(PCMWAVEFORMAT) || !dataOff ||
                            fmtOff + fmtSize > packedWav.size() || dataOff + dataSize > packedWav.size())
                            throw std::runtime_error("Incomplete packed WAV chunks: " + a.assetPath);
                        auto owned = std::make_unique<uint8_t[]>(packedWav.size());
                        std::memcpy(owned.get(), packedWav.data(), packedWav.size());
                        const auto* wfx = reinterpret_cast<const WAVEFORMATEX*>(owned.get() + fmtOff);
                        const uint8_t* startAudio = owned.get() + dataOff;
                        voice.effect = std::make_unique<SoundEffect>(
                            state.engine.get(), owned, wfx, startAudio, dataSize);
                    }
                    else
                    {
                        voice.effect = std::make_unique<SoundEffect>(state.engine.get(), path.c_str());
                    }
                    voice.instance = voice.effect->CreateInstance(a.spatial3D
                        ? SoundEffectInstance_Use3D : SoundEffectInstance_Default);
                    found = state.voices.emplace(entity, std::move(voice)).first;
                }
                if (found == state.voices.end()) continue;
                auto& instance = *found->second.instance;
                const float volume = SafeClamp(a.volume, 0.0f, 1.0f, 1.0f);
                const float pitch = SafeClamp(a.pitch, 0.5f, 2.0f, 1.0f);
                instance.SetVolume(volume);
                // DirectXTK pitch is measured in octaves, not playback-rate multipliers.
                instance.SetPitch(std::log2(pitch));
                // DirectXTK's stereo pan matrix is intended for mono/stereo
                // clips on a stereo output. Keep native routing on surround devices.
                if (!a.spatial3D && instance.GetChannelCount() <= 2 &&
                    state.engine->GetOutputFormat().Format.nChannels == 2)
                    instance.SetPan(SafeClamp(a.pan, -1.0f, 1.0f, 0.0f));

                switch (command)
                {
                case Command::Play:
                {
                    instance.Stop(true);
                    instance.Play(a.loop);
                    if (pauseAfterRestart)
                    {
                        instance.Pause();
                    }
                    break;
                }
                case Command::Stop:
                {
                    instance.Stop(true);
                    break;
                }
                case Command::Pause:
                {
                    instance.Pause();
                    break;
                }
                case Command::Resume:
                {
                    instance.Resume();
                    break;
                }
                default:
                {
                    break;
                }
                }

                if (a.spatial3D && instance.GetState() != STOPPED &&
                    registry.HasComponent<TransformComponent>(entity))
                {
                    AudioEmitter emitter;
                    emitter.SetPosition(TransformSystem::GetWorldPosition(registry, entity));
                    const auto worldRotation = TransformSystem::GetWorldRotation(registry, entity);
                    emitter.SetOrientationFromQuaternion(XMLoadFloat4(&worldRotation));
                    emitter.EnableDefaultMultiChannel(instance.GetChannelCount());
                    emitter.EnableLinearCurves();
                    emitter.CurveDistanceScaler = SafeClamp(a.maxDistance, 0.01f, 100000.0f, 25.0f);
                    instance.Apply3D(listener, emitter, false); // left-handed coordinates
                }
                a.myPlaying = instance.GetState() == PLAYING;
                a.myPaused = instance.GetState() == PAUSED;
            }
            catch (const std::exception& e)
            {
                // Bad/missing WAV files must not bring down the game or editor.
                std::cerr << "Audio source " << entity << " (" << a.assetPath << "): " << e.what() << '\n';
                state.voices.erase(entity);
            }
        }
    }
}
