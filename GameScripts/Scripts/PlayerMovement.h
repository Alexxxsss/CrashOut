#pragma once

#include "Scripting/ScriptRegistry.h"

class Script_PlayerMovement : public CrashOut::Script
{
public:
    float movementSpeed = 5.0f;
    float sensitivity = 0.002f; // radians per pixel (tune to taste)

    void OnStart() override
    {
    }





    void OnUpdate(float deltaTime) override
    {
        auto* input = GetInput();
        //input->CaptureMouse();
        auto children = GetScene().GetChildren(GetEntity());
        auto* camTransform = GetComponent<TransformComponent>(children[0]);
        std::cout << input->GetMouseDelta().x <<" : "<< input->GetMouseDelta().y << "\n";
    }

    void OnFixedUpdate(float fixedDeltaTime) override
    {
        float x = 0.0f;
        float z = 0.0f;

        auto* input = GetInput();

        if (!input)
            return;

        if (input->IsKeyDown('W'))
            z += 1.0f;

        if (input->IsKeyDown('S'))
            z -= 1.0f;

        if (input->IsKeyDown('D'))
            x += 1.0f;

        if (input->IsKeyDown('A'))
            x -= 1.0f;

        // Prevent faster diagonal movement.
        float length = std::sqrt(x * x + z * z);

        if (length > 0.0f)
        {
            x /= length;
            z /= length;
        }

        GetPhysics().SetHorizontalVelocity(
            GetRegistry(),
            GetEntity(),
            x * movementSpeed,
            z * movementSpeed
        );
    }

    void OnDestroy() override
    {
    }
};

inline void Register_PlayerMovement(
    CrashOut::ScriptRegistry& registry)
{
    registry.Register<Script_PlayerMovement>("PlayerMovement");
}
