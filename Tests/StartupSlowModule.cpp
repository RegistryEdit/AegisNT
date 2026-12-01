// 用于启动响应性测试的合成插件。它不执行任何 IO、网络流量、
// 进程操作或驱动加载。
#include "../Module/ModuleBase.h"
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <atomic>
#include <iostream>

namespace {
std::atomic_int Creates{0};
std::atomic_int Destroys{0};
std::atomic_int LiveInstances{0};
std::atomic<DWORD> CreatorThread{0};
std::atomic_bool BlockRuns{false};
std::atomic_bool StopRequested{false};
std::atomic_int ActiveRuns{0};
std::atomic_int RunStarts{0};
std::atomic_int RunFinishes{0};
std::atomic_int StopCalls{0};
std::atomic_int DestroyedWhileRunning{0};

class SlowStartupModule final : public ModuleBase {
public:
    SlowStartupModule() {
        CreatorThread = GetCurrentThreadId();
        ++Creates;
        Sleep(500);
        RegisterOption("TEST_VALUE", std::make_unique<OptString>(
            "fixture", OptionRequired::Optional, "Synthetic test option"));
        ++LiveInstances;
    }
    ~SlowStartupModule() override {
        if (ActiveRuns.load()) ++DestroyedWhileRunning;
        --LiveInstances;
        ++Destroys;
    }
    ModuleInfo Info() const override {
        ModuleInfo Info;
        Info.Name = "Startup Slow Fixture";
        Info.Description = "A synthetic 500 ms startup constructor";
        Info.Author = "AegisNT tests";
        Info.Type = ModuleType::Auxiliary;
        return Info;
    }
    bool Check() override { return true; }
    bool Run() override {
        ++ActiveRuns;
        ++RunStarts;
        std::cout << "StartupFixture Run started" << std::endl;
        while (BlockRuns.load() && !StopRequested.load()) Sleep(5);
        --ActiveRuns;
        ++RunFinishes;
        std::cout << "StartupFixture Run finished" << std::endl;
        return true;
    }
};
}

extern "C" __declspec(dllexport) ModuleBase *CreateModule() {
    return new SlowStartupModule;
}
extern "C" __declspec(dllexport) void DestroyModule(ModuleBase *Module) {
    delete Module;
}
extern "C" __declspec(dllexport) int StartupFixtureCreateCount() { return Creates.load(); }
extern "C" __declspec(dllexport) int StartupFixtureDestroyCount() { return Destroys.load(); }
extern "C" __declspec(dllexport) int StartupFixtureLiveCount() { return LiveInstances.load(); }
extern "C" __declspec(dllexport) DWORD StartupFixtureCreatorThread() { return CreatorThread.load(); }
extern "C" __declspec(dllexport) void StartupFixtureBlockRuns(int Block) {
    StopRequested = false;
    BlockRuns = Block != 0;
}
extern "C" __declspec(dllexport) void StopModule() { ++StopCalls; StopRequested = true; }
extern "C" __declspec(dllexport) int StartupFixtureRunStartCount() { return RunStarts.load(); }
extern "C" __declspec(dllexport) int StartupFixtureRunFinishCount() { return RunFinishes.load(); }
extern "C" __declspec(dllexport) int StartupFixtureStopCount() { return StopCalls.load(); }
extern "C" __declspec(dllexport) int StartupFixtureDestroyedWhileRunning() { return DestroyedWhileRunning.load(); }
