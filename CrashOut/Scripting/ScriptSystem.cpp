#include "Core/Profiler.h"
#include "ScriptSystem.h"

#include <algorithm>
#include <iostream>

namespace CrashOut
{
    void ScriptSystem::Start(
        Scene& scene,
        const ScriptRegistry& registry,
        CommonUtilities::InputHandler* input,
        ResourceManager& resources)
    {
        Stop();

        myScene = &scene;
        myScriptRegistry = &registry;
        myInput = input;
        myResources = &resources;

        FlushNewScripts();

        FlushDestruction();
    }




    void ScriptSystem::FlushNewScripts()
    {
        if (!myScene || !myScriptRegistry)
            return;

        auto& ecs = myScene->GetRegistry();

        size_t firstNewScript = myScripts.size();

        for (Entity entity : myScene->GetEntities())
        {
            if (IsPendingDestruction(entity) || !IsEntityActive(ecs, entity))
                continue;

            auto* component =
                ecs.GetComponent<ScriptComponent>(entity);

            if (!component)
                continue;

            // Skip entities that have already been initialized.
            if (!myInitializedEntities.insert(entity).second)
                continue;

            for (const auto& entry : component->scripts)
            {
                if (!entry.enabled)
                    continue;

                const auto* type =
                    myScriptRegistry->Find(entry.type);

                if (!type)
                {
                    std::cerr << "Missing script: "
                        << entry.type << '\n';

                    continue;
                }

                auto instance = type->create();

                instance->myEntity = entity;
                instance->myScene = myScene;
                instance->myInput = myInput;

                // New!
                instance->myResources = myResources;

                instance->myPendingDestruction =
                    &myPendingDestruction;

                // Apply exposed properties.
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

        // Only call OnStart on the new scripts.
        for (size_t i = firstNewScript;
            i < myScripts.size();
            ++i)
        {
            auto& script = myScripts[i];

            if (IsPendingDestruction(script.entity))
                continue;

            script.started = true;

            script.instance->OnStart();
        }
    }





    bool ScriptSystem::IsActive(
        const RunningScript& script) const
    {
        return myScene &&
            script.started &&
            myScene->GetRegistry().HasEntity(
                script.entity
            ) &&
            IsEntityActive(myScene->GetRegistry(), script.entity) &&
            !IsPendingDestruction(script.entity);
    }

    void ScriptSystem::Update(float deltaTime)
    {
        Profiler::Scope timing(Profiler::Stage::ScriptsUpdate);
        for (auto& script : myScripts)
        {
            if (IsActive(script))
            {
                if (auto* sample = Profiler::GetFrame()) ++sample->scriptCallbacks;
                script.instance->OnUpdate(deltaTime);
            }
        }
    }

    void ScriptSystem::FixedUpdate(float deltaTime)
    {
        Profiler::Scope timing(Profiler::Stage::ScriptsFixed);
        for (auto& script : myScripts)
        {
            if (IsActive(script))
            {
                if (auto* sample = Profiler::GetFrame()) ++sample->scriptCallbacks;
                script.instance->OnFixedUpdate(deltaTime);
            }
        }
    }







    void ScriptSystem::DispatchCollision(
        const CollisionEvent& event)
    {
        Profiler::Scope timing(Profiler::Stage::ScriptsCollision);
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

            if (auto* sample = Profiler::GetFrame()) ++sample->scriptCallbacks;
            switch (event.type)
            {
            case CollisionEventType::Begin:
            {
                script.instance->OnCollisionEnter(other);
                break;
            }
            case CollisionEventType::End:
            {
                script.instance->OnCollisionExit(other);
                break;
            }
            case CollisionEventType::TriggerEnter:
            {
                script.instance->OnTriggerEnter(other);
                break;
            }
            case CollisionEventType::TriggerExit:
            {
                script.instance->OnTriggerExit(other);
                break;
            }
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
            Entity entity =
                *myPendingDestruction.begin();

            myPendingDestruction.erase(entity);

            auto subtree =
                myScene->GetSubtree(entity);

            if (subtree.empty())
                continue;

            std::set<Entity> destroyed(
                subtree.begin(),
                subtree.end()
            );

            for (Entity child : subtree)
            {
                myPendingDestruction.insert(child);
            }

            for (auto it = subtree.rbegin();
                it != subtree.rend();
                ++it)
            {
                for (auto& script : myScripts)
                {
                    if (script.entity == *it)
                    {
                        DestroyInstance(script);
                    }
                }
            }

            std::erase_if(
                myScripts,
                [&](const RunningScript& script)
                {
                    return destroyed.contains(
                        script.entity
                    );
                }
            );

            myScene->DestroyEntity(entity);

            for (Entity child : subtree)
            {
                myInitializedEntities.erase(child);
                myPendingDestruction.erase(child);
            }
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
        myInitializedEntities.clear(); // FIX

        myScene = nullptr;
    }



    bool ScriptSystem::IsPendingDestruction(
        Entity entity) const
    {
        while (entity != 0)
        {
            if (myPendingDestruction.contains(entity))
                return true;

            entity = myScene->GetParent(entity);
        }

        return false;
    }
}