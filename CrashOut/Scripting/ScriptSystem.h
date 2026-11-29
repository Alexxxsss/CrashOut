#pragma once

#include "Script.h"
#include "ScriptComponent.h"
#include "ScriptRegistry.h"

#include <vector>
#include <memory>
#include <set>

namespace CrashOut
{
    class ScriptSystem
    {
    public:

        void Start(
            Scene& scene,
            const ScriptRegistry& registry,
            CommonUtilities::InputHandler* input
        );

        void Update(float deltaTime);
        void FixedUpdate(float deltaTime);

        void DispatchCollision(const CollisionEvent& event);

        void RequestDestroy(Entity entity);
        void FlushDestruction();

        void Stop() noexcept;

    private:

        struct RunningScript
        {
            Entity entity;
            std::unique_ptr<Script> instance;
            bool started = false;
        };

        bool IsActive(const RunningScript& script) const;

        void DestroyInstance(RunningScript& script) noexcept;

        Scene* myScene = nullptr;

        std::vector<RunningScript> myScripts;
        std::set<Entity> myPendingDestruction;
    };
}