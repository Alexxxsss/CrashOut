#pragma once

#include "Scene.h"
#include "Scripting/ScriptSystem.h"

#include <functional>
#include <memory>

namespace CrashOut
{
    class SceneRuntime
    {
    public:

        ~SceneRuntime()
        {
            Stop();
        }

        void Start(
            const Scene& editScene,
            ResourceManager& resources,
            const ScriptRegistry& registry,
            CommonUtilities::InputHandler* input
        );

        void Tick(
            float deltaTime,
            const std::function<void(float)>&
            onFixedUpdate = {},
            const std::function<void(const CollisionEvent&)>&
            onCollision = {}
        );

        void Stop() noexcept;

        void DestroyEntity(Entity entity);

        bool IsPlaying() const
        {
            return myScene != nullptr;
        }

        Scene& GetScene()
        {
            return *myScene;
        }

    private:

        std::unique_ptr<Scene> myScene;

        ScriptSystem myScriptSystem;

        float myAccumulator = 0.0f;
    };
}