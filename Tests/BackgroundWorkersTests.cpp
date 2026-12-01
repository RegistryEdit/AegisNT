#include "../Source/Services/BackgroundWorkers.h"

#include <cassert>
#include <chrono>
#include <stdexcept>

using namespace std::chrono_literals;

int main() {
    // 关闭之前，重复的已完成查询依然可用。
    std::atomic_int Completed{0};
    for (int Batch = 0; Batch < 8; ++Batch) {
        for (int Index = 0; Index < 8; ++Index)
            assert(AegisNT::StartBackgroundWork([&] { ++Completed; }));
        const auto Deadline = std::chrono::steady_clock::now() + 2s;
        while (Completed.load() < (Batch + 1) * 8 && std::chrono::steady_clock::now() < Deadline)
            std::this_thread::yield();
        assert(Completed.load() == (Batch + 1) * 8);
    }

    std::mutex Mutex;
    std::condition_variable Gate;
    bool Entered = false;
    bool Release = false;
    std::atomic_bool WorkExited{false};
    std::atomic_bool ShutdownReturned{false};
    std::atomic_bool SecondShutdownReturned{false};
    auto Capture = std::make_shared<int>(42);
    std::weak_ptr<int> CaptureLifetime = Capture;
    assert(AegisNT::StartBackgroundWork([&, Capture] {
        std::unique_lock Lock(Mutex);
        Entered = true;
        Gate.notify_all();
        Gate.wait(Lock, [&] { return Release; });
        WorkExited = true;
    }));
    Capture.reset();
    {
        std::unique_lock Lock(Mutex);
        assert(Gate.wait_for(Lock, 2s, [&] { return Entered; }));
    }
    assert(!CaptureLifetime.expired());

    std::thread Shutdown([&] {
        AegisNT::ShutdownBackgroundWorkers();
        ShutdownReturned = true;
    });
    // 在第一个工作线程仍持有其资源时观察拒绝行为。
    bool Rejected = false;
    const auto Deadline = std::chrono::steady_clock::now() + 2s;
    do {
        Rejected = !AegisNT::StartBackgroundWork([] {});
        if (!Rejected)
            std::this_thread::sleep_for(1ms);
    } while (!Rejected && std::chrono::steady_clock::now() < Deadline);
    assert(Rejected);
    std::thread SecondShutdown([&] {
        AegisNT::ShutdownBackgroundWorkers();
        SecondShutdownReturned = true;
    });
    std::this_thread::sleep_for(20ms);
    assert(!ShutdownReturned && !SecondShutdownReturned && !WorkExited);
    {
        std::lock_guard Lock(Mutex);
        Release = true;
    }
    Gate.notify_all();
    Shutdown.join();
    SecondShutdown.join();
    assert(WorkExited && ShutdownReturned && SecondShutdownReturned);
    assert(CaptureLifetime.expired());

    bool RanRejectedWork = false;
    assert(!AegisNT::StartBackgroundWork([&] { RanRejectedWork = true; }));
    assert(!RanRejectedWork);
    // 监视类停止辅助函数为其可移动线程保留一个可拷贝的所有者。
    // 被拒绝的生命周期辅助函数在捕获释放时会同步 join，
    // 而不是销毁一个可 join 的 std::thread。
    auto MonitorThread = std::make_shared<std::thread>([] {});
    const auto StopWork = [MonitorThread] { MonitorThread->join(); };
    if (!AegisNT::StartBackgroundWork(StopWork))
        StopWork();
    assert(!MonitorThread->joinable());
    AegisNT::ShutdownBackgroundWorkers();
    std::puts("PASS: repeated queries, shutdown join/capture release, concurrent drain, rejection, monitor thread cleanup");
}
