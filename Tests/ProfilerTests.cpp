#include "TestSupport.h"
#include "Core/Profiler.h"
#include <chrono>
#include <iostream>
#include <thread>

int main()
{
    using namespace CrashOut::Profiler;
    try
    {
        CHECK(GetFrame() == nullptr);
        { Scope disabled(Stage::Runtime); }
        Frame first{};
        SetFrame(&first);
        {
            Scope parent(Stage::Runtime);
            for (int i = 0; i < 2; ++i)
            {
                Scope child(Stage::ScriptsUpdate);
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
            ++GetFrame()->scriptCallbacks;
        }
        const auto& parent = first.timings[static_cast<std::size_t>(Stage::Runtime)];
        const auto& child = first.timings[static_cast<std::size_t>(Stage::ScriptsUpdate)];
        CHECK(parent.calls == 1);
        CHECK(child.calls == 2);
        CHECK(child.milliseconds > 0);
        CHECK(parent.milliseconds >= child.milliseconds);
        CHECK(first.scriptCallbacks == 1);
        bool workerDisabled = false;
        std::thread worker([&] {
            workerDisabled = GetFrame() == nullptr;
            Scope ignored(Stage::Runtime);
        });
        worker.join();
        CHECK(workerDisabled);
        CHECK(parent.calls == 1);
        SetFrame(nullptr);
        { Scope disabled(Stage::Runtime); }
        CHECK(parent.calls == 1);

        Frame next{};
        SetFrame(&next);
        { Scope enabled(Stage::Present); }
        CHECK(next.timings[static_cast<std::size_t>(Stage::Present)].calls == 1);
        CHECK(next.timings[static_cast<std::size_t>(Stage::Runtime)].calls == 0);
        CHECK(next.scriptCallbacks == 0);
        SetFrame(nullptr);
        std::cout << "Profiler tests passed\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        SetFrame(nullptr);
        std::cerr << error.what() << '\n';
        return 1;
    }
}
