#include "../Runtime/RuntimeUI.h"
#include "Core/EngineEntry.h" 
#include "Core/AssetPath.h"
#include <iostream>
#include <DirectXMath.h>
#include <memory>
#include <cmath>
#include <stdexcept>
#include "Renderer/DebugDraw/GizmoSystem.h"
#include "Renderer/Texture.h"
#include <cassert>
#include "Scripting/ScriptComponent.h"

class SandboxApp : public CrashOut::Application
{
    RuntimeUI myUI;
    Camera myCamera;
    GizmoSystem myGizmoSystem;
    Camera myGameCamera;
    std::shared_ptr<Material> myDefaultMaterial;
    Entity myEntity1 = 0;
    Entity myEntity2 = 0;
    Entity myFloor = 0;

public:
    SandboxApp() = default;

    ~SandboxApp() override = default;

    void OnStart() override
    {
        ApplyProjectSettings(CrashOut::ProjectSettings::Load(CrashOut::AssetPath(L"ProjectSettings.json")));
        myCamera.Init(GetWindowWidth(), GetWindowHeight());
        myGizmoSystem.Init(&GetRenderer());
        auto& resources = GetResourceManager();
        auto defaultTexture = resources.LoadTexture(CrashOut::AssetPath(L"Assets/Textures/PrototypeTexture.png").wstring());
        myDefaultMaterial = resources.CreateMaterial("DefaultMaterial", defaultTexture);
        
        myEntity1 = GetScene().FindEntityByName("Player");
        myEntity2 = GetScene().FindEntityByName("Cube");
        myFloor = GetScene().FindEntityByName("Floor");
        LoadGameScripts(
            CrashOut::AssetPath(L"GameScripts.dll")
        );

        SetScene(CrashOut::SceneSerializer::Load(
            CrashOut::AssetPath(L"Scenes/StartScene.json"), resources));

        Entity player = GetScene().FindEntityByName("Player");

        auto& registry = GetScene().GetRegistry();

        if (registry.HasEntity(player))
        {
            auto* scripts =
                registry.GetComponent<CrashOut::ScriptComponent>(
                    player
                );

            if (!scripts)
            {
                scripts =
                    &registry.AddComponent<
                    CrashOut::ScriptComponent
                    >(player);
            }

            bool exists = false;

            for (const auto& entry : scripts->scripts)
            {
                if (entry.type == "PlayerController")
                    exists = true;
            }

            if (!exists)
            {
                scripts->scripts.push_back({
                    "PlayerController",
                    true,
                    { {"movementSpeed", 3.0f} }
                    });
            }
        }

        StartPlay();
        myUI.Init(*this);

    }

    void OnUpdate(float deltaTime) override
    {
        if (!IsPlaying()) return;
        auto& registry = GetScene().GetRegistry();
        auto* input = GetWindow().GetInputHandler();

        if (input->IsKeyPressed('E'))
        {
            DestroyEntity(myFloor);
        }

        if (input->IsKeyPressed('T'))
        {
            auto* transform =
                registry.GetComponent<TransformComponent>(
                    myFloor
                );

            if (transform)
            {
                transform->position.y -= 1.0f;
            }
        }

        if (input->IsKeyPressed(VK_F1))
        {
            GetRasterState().ToggleWireframe();
        }
    }






    void OnFixedUpdate(float fixedDeltaTime) override
    {
        auto& registry = GetScene().GetRegistry();
        auto& physics = GetScene().GetPhysics();
        auto* input = GetWindow().GetInputHandler();

        float x = 0.0f;
        float z = 0.0f;



        float lengthSq = x * x + z * z;

        if (lengthSq > 0.0f)
        {
            float invLength = 1.0f / std::sqrt(lengthSq);

            x *= invLength;
            z *= invLength;
        }

        constexpr float movementSpeed = 3.0f;

        physics.SetHorizontalVelocity(
            registry,
            myEntity1,
            x * movementSpeed,
            z * movementSpeed
        );

        if (input->IsKeyDown('R'))
        {
            physics.SetAngularVelocity(
                registry,
                myEntity1,
                { 0.0f, 2.5f, 0.0f }
            );

            physics.SetAngularVelocity(
                registry,
                myEntity2,
                { 5.0f, 0.0f, 2.5f }
            );
        }

        if (input->IsKeyDown('Y'))
        {

            auto* transform =
                registry.GetComponent<TransformComponent>(
                    myFloor
                );

            if (transform)
            {
                transform->position.z -=
                    5.0f * fixedDeltaTime;
            }
            auto next = CrashOut::SceneSerializer::Load(
                "Scenes/EmberCitadel.json", GetResourceManager());

        }
    }


    void OnRender() override
    {
        Camera* view = &myCamera;
        if (IsPlaying() && GetScene().BuildPrimaryCamera(myGameCamera,
            GetWindowWidth(), GetWindowHeight()))
        {
            view = &myGameCamera;
        }
        RenderScene(*view, *myDefaultMaterial);
        myUI.Draw(*this);
    }

    void OnCollision(const CollisionEvent& event) override
    {
        switch (event.type)
        {
        case CollisionEventType::Begin:
        {
            if (event.entityA == myEntity1 || event.entityB == myEntity1)
            {
                std::cout << "Player Enter Collider!\n";
            }
            break;
        }
        case CollisionEventType::End:
        {
            if (event.entityA == myEntity1 || event.entityB == myEntity1)
            {
                std::cout << "Player Exit Collider!\n";
            }
            break;
        }
        case CollisionEventType::TriggerEnter:
        {
            break;
        }
        case CollisionEventType::TriggerExit:
        {
            break;
        }
        }
    }


    void OnResize(UINT width, UINT height) override
    {
        myCamera.UpdateAspectRatio(width, height);
    }

    void OnShutdown() override
    {
        myUI.Shutdown();
        StopPlay();
        myDefaultMaterial.reset();
    }
};


// Define the factory function required by EntryPoint.h
CrashOut::Application* CrashOut::CreateApplication()
{
    return new SandboxApp();
}
