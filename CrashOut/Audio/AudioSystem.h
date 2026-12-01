#pragma once
#include <memory>

class ResourceManager;

namespace CrashOut
{
    class Scene;

    // Owns DirectXTK voices only while a scene is running.
    // No XAudio headers or handles are exposed to GameScripts or scene data.
    class AudioSystem
    {
    public:
        AudioSystem();
        ~AudioSystem();
        AudioSystem(const AudioSystem&) = delete;
        AudioSystem& operator=(const AudioSystem&) = delete;

        void Update(Scene& scene, ResourceManager& resources);
        void Stop() noexcept;

    private:
        struct Impl;
        std::unique_ptr<Impl> myImpl;
    };
}
