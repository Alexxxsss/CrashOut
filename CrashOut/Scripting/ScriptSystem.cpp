#include "ScriptSystem.h"

#include <algorithm>
#include <iostream>

namespace CrashOut
{
    void ScriptSystem::Start(
        Scene& scene,
        const ScriptRegistry& registry,
        CommonUtilities::InputHandler* input)
    {
        Stop();

        myScene = &scene;

        auto& ecs = scene.GetRegistry();

        for (Entity entity : scene.GetEntities())
        {
            auto* component =
                ecs.GetComponent<ScriptComponent>(entity);

            if (!component)
                continue;

            for (const auto& entry : component->scripts)
            {
                if (!entry.enabled)
                    continue;

                const auto* type = registry.Find(entry.type);

                if (!type)
                {
                    std::cerr << "Missing script: "
                        << entry.type << '\n';

                    continue;
                }

                auto instance = type->create();

                instance->myEntity = entity;
                instance->myScene = &scene;
                instance->myInput = input;

                instance->myPendingDestruction =
                    &myPendingDestruction;

                // Apply values saved in the Inspector.
                for (const auto& field : type->fields)
                {
                    auto it =
                        entry.properties.find(field.name);

                    const auto& value =
                        it != entry.properties.end()
                        ? *it
                        : field.defaultValue;

                    field.apply(*instance, value);
                }

                myScripts.push_back({
                    entity,
                    std::move(instance),
                    false
                    });
            }
        }

        // Create every instance before calling OnStart.
        for (auto& script : myScripts)
        {
            if (myPendingDestruction.contains(script.entity))
                continue;

            script.started = true;
            script.instance->OnStart();
        }

        FlushDestruction();
    }










    bool ScriptSystem::IsActive(
        const RunningScript& script) const
    {
        return myScene &&
            script.started &&
            myScene->GetRegistry().HasEntity(script.entity) &&
            !myPendingDestruction.contains(script.entity);
    }

    void ScriptSystem::Update(float deltaTime)
    {
        for (auto& script : myScripts)
        {
            if (IsActive(script))
                script.instance->OnUpdate(deltaTime);
        }
    }

    void ScriptSystem::FixedUpdate(float deltaTime)
    {
        for (auto& script : myScripts)
        {
            if (IsActive(script))
                script.instance->OnFixedUpdate(deltaTime);
        }
    }







    void ScriptSystem::DispatchCollision(
        const CollisionEvent& event)
    {
        for (auto& script : myScripts)
        {
            if (!IsActive(script))
                continue;

            Entity other = 0;

            if (script.entity == event.entityA)
                other = event.entityB;
            else if (script.entity == event.entityB)
                other = event.entityA;
            else
                continue;

            switch (event.type)
            {
            case CollisionEventType::Begin:
                script.instance->OnCollisionEnter(other);
                break;

            case CollisionEventType::End:
                script.instance->OnCollisionExit(other);
                break;

            case CollisionEventType::TriggerEnter:
                script.instance->OnTriggerEnter(other);
                break;

            case CollisionEventType::TriggerExit:
                script.instance->OnTriggerExit(other);
                break;
            }
        }
    }












    void ScriptSystem::RequestDestroy(Entity entity)
    {
        myPendingDestruction.insert(entity);
    }

    void ScriptSystem::DestroyInstance(
        RunningScript& script) noexcept
    {
        if (script.started)
        {
            script.started = false;

            try
            {
                script.instance->OnDestroy();
            }
            catch (...)
            {
                std::cerr << "Exception in OnDestroy\n";
            }
        }
    }

    void ScriptSystem::FlushDestruction()
    {
        if (!myScene)
            return;

        while (!myPendingDestruction.empty())
        {
            Entity entity = *myPendingDestruction.begin();
            myPendingDestruction.erase(entity);

            for (auto& script : myScripts)
            {
                if (script.entity == entity)
                    DestroyInstance(script);
            }

            std::erase_if(
                myScripts,
                [entity](const RunningScript& script)
                {
                    return script.entity == entity;
                }
            );

            myScene->DestroyEntity(entity);
        }
    }

    void ScriptSystem::Stop() noexcept
    {
        for (auto it = myScripts.rbegin();
            it != myScripts.rend();
            ++it)
        {
            DestroyInstance(*it);
        }

        myScripts.clear();
        myPendingDestruction.clear();

        myScene = nullptr;
    }
}