#include "RegisterScripts.h"

#include "Scripts/PlayerController.h"
#include "Scripts/MovingPlatform.h"

void RegisterGameScripts(
    CrashOut::ScriptRegistry& registry)
{
    using CrashOut::Expose;

    registry.Register<PlayerController>(
        "PlayerController",
        {
            Expose(
                "movementSpeed",
                &PlayerController::movementSpeed,
                3.0f
            )
        }
    );

    registry.Register<MovingPlatform>(
        "MovingPlatform",
        {
            Expose(
                "speed",
                &MovingPlatform::speed,
                2.0f
            ),

            Expose(
                "distance",
                &MovingPlatform::distance,
                3.0f
            )
        }
    );
}