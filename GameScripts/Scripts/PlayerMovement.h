#pragma once

#include "Scripting/ScriptRegistry.h"
#include <algorithm>
#include <cmath>

class Script_PlayerMovement : public CrashOut::Script
{
public:
    float movementSpeed = 5.0f;
    float sensitivity = 0.002f; // radians per mouse pixel
    float sprintMultiplier = 1.6f;
    float jumpSpeed = 5.0f;

    void OnStart() override
    {
        auto* player = GetComponent<TransformComponent>();
        auto* collider = GetComponent<BoxColliderComponent>();
        if (!player || !collider || collider->isStatic || collider->isSensor)
        {
            std::cerr << "[PlayerMovement] A dynamic, non-sensor BoxCollider is required.\n";
            return;
        }

        // Find the actual camera child rather than assuming children[0].
        for (Entity child : GetScene().GetChildren(GetEntity()))
        {
            if (GetComponent<CameraComponent>(child) &&
                GetComponent<TransformComponent>(child))
            {
                myCamera = child;
                break;
            }
        }
        if (!myCamera)
        {
            std::cerr << "[PlayerMovement] Add a CameraComponent to a direct child.\n";
            return;
        }

        // Preserve the initial heading and pitch of the scene camera.
        const auto playerRotation = player->GetRotationDegrees();
        const auto cameraRotation = GetComponent<TransformComponent>(myCamera)->GetRotationDegrees();
        myYaw = DirectX::XMConvertToRadians(playerRotation.y + cameraRotation.y);
        myPitch = std::clamp(DirectX::XMConvertToRadians(cameraRotation.x),
            -MaxPitch, MaxPitch);

        if (!ApplyLook())
        {
            std::cerr << "[PlayerMovement] Player physics body is not ready.\n";
            myCamera = 0;
            return;
        }

        if (auto* input = GetInput(); HasFocus(input))
            CaptureMouse(*input);
    }

    void OnUpdate(float /*deltaTime*/) override
    {
        auto* input = GetInput();
        if (!myCamera || !GetComponent<TransformComponent>(myCamera) ||
            !HasFocus(input))
        {
            ReleaseMouse();
            return;
        }

        if (input->IsKeyPressed(VK_ESCAPE))
        {
            ReleaseMouse();
            return;
        }
        if (!myMouseCaptured)
        {
            // Right click to capture again; left click remains usable in editor.
            if (input->IsMouseButtonPressed(VK_RBUTTON))
                CaptureMouse(*input);
            return;
        }

        if (input->IsKeyPressed(VK_SPACE))
            myJumpQueued = true; // consumed on the next physics step

        POINT center{};
        if (!GetClientCenter(*input, center))
        {
            ReleaseMouse();
            return;
        }

        // Reclip/recenter after a resize; don't interpret the change as input.
        if (center.x != myMouseCenter.x || center.y != myMouseCenter.y)
        {
            input->CaptureMouse();
            myMouseCenter = center;
            input->SetMousePosition(center.x, center.y);
            return;
        }

        // GetMouseDelta() is event-to-event movement in this engine. Reading
        // displacement from the center avoids feeding cursor-warp WM_MOUSEMOVE
        // messages back into the camera rotation.
        const POINT mouse = input->GetAbsoluteMousePosition();
        const float dx = static_cast<float>(mouse.x - center.x);
        const float dy = static_cast<float>(mouse.y - center.y);

        if (dx != 0.f || dy != 0.f)
        {
            myYaw = std::remainder(myYaw + dx * sensitivity, DirectX::XM_2PI);
            // DirectX LH: positive pitch looks down, positive yaw turns right.
            myPitch = std::clamp(myPitch + dy * sensitivity, -MaxPitch, MaxPitch);
            if (!ApplyLook())
            {
                ReleaseMouse();
                return;
            }
            input->SetMousePosition(center.x, center.y);
        }
    }

    void OnFixedUpdate(float /*fixedDeltaTime*/) override
    {
        if (!myCamera)
            return;

        auto* input = GetInput();
        float x = 0.f, z = 0.f;

        // Physics owns dynamic rotation, so enforce the upright yaw on the
        // actual body and use velocity instead of writing player position.
        if (!GetPhysics().SetUprightYaw(GetRegistry(), GetEntity(), myYaw))
        {
            ReleaseMouse();
            return;
        }

        const bool canMove = myMouseCaptured && HasFocus(input) &&
            GetComponent<TransformComponent>(myCamera);
        if (canMove)
        {
            if (input->IsKeyDown('W')) z += 1.f;
            if (input->IsKeyDown('S')) z -= 1.f;
            if (input->IsKeyDown('D')) x += 1.f;
            if (input->IsKeyDown('A')) x -= 1.f;
        }

        const float length = std::sqrt(x*x + z*z);
        if (length > 0.f)
        {
            x /= length;
            z /= length; // normalise diagonal movement
        }

        const float speed = movementSpeed *
            (canMove && input->IsKeyDown(VK_SHIFT) ? sprintMultiplier : 1.f);
        const float sinYaw = std::sin(myYaw);
        const float cosYaw = std::cos(myYaw);

        // Rotate local X/Z input by the player's yaw. Camera pitch does
        // not affect movement, so looking up/down cannot make the player fly.
        GetPhysics().SetHorizontalVelocity(
            GetRegistry(), GetEntity(),
            (x * cosYaw + z * sinYaw) * speed,
            (z * cosYaw - x * sinYaw) * speed
        );

        if (myJumpQueued && canMove)
            GetPhysics().TryJump(GetRegistry(), GetEntity(), jumpSpeed);
        myJumpQueued = false;
    }

    void OnDestroy() override
    {
        ReleaseMouse();
    }

private:
    static constexpr float MaxPitch = DirectX::XM_PIDIV2 - 0.017453293f; // 89 degrees
    Entity myCamera = 0;
    float myYaw = 0.f;
    float myPitch = 0.f;
    bool myMouseCaptured = false;
    bool myJumpQueued = false;
    POINT myMouseCenter{};

    bool ApplyLook()
    {
        auto* camera = GetComponent<TransformComponent>(myCamera);
        if (!camera ||
            !GetPhysics().SetUprightYaw(GetRegistry(), GetEntity(), myYaw))
            return false;

        // The parent owns yaw; the child owns pitch.
        camera->SetRotationDegrees(DirectX::XMConvertToDegrees(myPitch), 0.f, 0.f);
        return true;
    }

    static bool HasFocus(CommonUtilities::InputHandler* input)
    {
        return input && GetForegroundWindow() == input->GetWindowHandle() &&
            !IsIconic(input->GetWindowHandle());
    }

    static bool GetClientCenter(CommonUtilities::InputHandler& input, POINT& center)
    {
        RECT rect{};
        if (!GetClientRect(input.GetWindowHandle(), &rect) ||
            rect.right <= rect.left || rect.bottom <= rect.top)
            return false;
        center = {(rect.left + rect.right) / 2, (rect.top + rect.bottom) / 2};
        return true;
    }

    void CaptureMouse(CommonUtilities::InputHandler& input)
    {
        if (myMouseCaptured || !GetClientCenter(input, myMouseCenter))
            return;
        input.CaptureMouse();
        input.SetMousePosition(myMouseCenter.x, myMouseCenter.y);
        ShowCursor(FALSE);
        myMouseCaptured = true;
    }

    void ReleaseMouse()
    {
        myJumpQueued = false;
        if (!myMouseCaptured)
            return;
        if (auto* input = GetInput())
            input->ReleaseMouse();
        ShowCursor(TRUE);
        myMouseCaptured = false;
    }
};

inline void Register_PlayerMovement(CrashOut::ScriptRegistry& registry)
{
    registry.Register<Script_PlayerMovement>("PlayerMovement", {
        CrashOut::Expose("movementSpeed", &Script_PlayerMovement::movementSpeed, 5.0f),
        CrashOut::Expose("sensitivity", &Script_PlayerMovement::sensitivity, 0.002f),
        CrashOut::Expose("sprintMultiplier", &Script_PlayerMovement::sprintMultiplier, 1.6f),
        CrashOut::Expose("jumpSpeed", &Script_PlayerMovement::jumpSpeed, 5.0f)
    });
}
