#include "Profiler.h"

namespace CrashOut::Profiler
{
    namespace { thread_local Frame* currentFrame = nullptr; }

    void SetFrame(Frame* frame) noexcept { currentFrame = frame; }
    Frame* GetFrame() noexcept { return currentFrame; }
}
