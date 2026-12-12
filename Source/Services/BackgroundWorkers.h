#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <exception>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

namespace AegisNT {
namespace BackgroundWorkDetail {

struct Worker {
    std::thread Thread;
    std::atomic_bool Finished{false};
};

struct WorkerState {
    std::mutex Mutex;
    std::condition_variable ShutdownFinished;
    std::vector<std::unique_ptr<Worker>> Workers;
    size_t ActiveWorkers = 0;
    bool ShuttingDown = false;
    bool ShutdownComplete = false;
};

inline WorkerState &State() {
    static WorkerState Value;
    return Value;
}

} // 命名空间 BackgroundWorkDetail

// 工作项在其退出前持有自身的值。GUI 结果仍必须投递给所属的
// QObject；本设施只负责拥有并 join 各工作线程。
inline bool StartBackgroundWork(std::function<void()> Work) {
    if (!Work)
        return false;
    auto &State = BackgroundWorkDetail::State();
    std::lock_guard Lock(State.Mutex);
    if (State.ShuttingDown)
        return false;

    // 在正常使用期间收割已完成的查询，而不是为每次定时器刷新都保留
    // 一个线程句柄直至应用程序退出。
    for (auto It = State.Workers.begin(); It != State.Workers.end();) {
        if ((*It)->Finished.load(std::memory_order_acquire)) {
            (*It)->Thread.join();
            It = State.Workers.erase(It);
        } else {
            ++It;
        }
    }
    auto Item = std::make_unique<BackgroundWorkDetail::Worker>();
    auto *Worker = Item.get();
    State.Workers.push_back(std::move(Item));
    ++State.ActiveWorkers;
    try {
        Worker->Thread = std::thread([&State, Worker, Work = std::move(Work)]() mutable {
            try {
                Work();
            } catch (const std::exception &Error) {
                std::fprintf(stderr, "Background worker failed: %s\n", Error.what());
            } catch (...) {
                std::fputs("Background worker failed with an unexpected exception.\n", stderr);
            }
            // 在将查询标记为完成之前先释放捕获值。关闭流程必须同时
            // 覆盖这些析构过程与函数体本身。
            Work = {};
            std::lock_guard WorkerLock(State.Mutex);
            --State.ActiveWorkers;
            Worker->Finished.store(true, std::memory_order_release);
        });
    } catch (...) {
        --State.ActiveWorkers;
        State.Workers.pop_back();
        throw;
    }
    return true;
}

// 在停止持久监视器之后、卸载其驱动/DLL 依赖之前，由运行时关闭
// 所有者调用。并发调用同样会等待首次关闭完成；只要仍有 worker
// 在运行，任何调用都不能返回。
inline void ShutdownBackgroundWorkers() {
    auto &State = BackgroundWorkDetail::State();
    std::vector<std::unique_ptr<BackgroundWorkDetail::Worker>> Workers;
    {
        std::unique_lock Lock(State.Mutex);
        if (State.ShuttingDown) {
            State.ShutdownFinished.wait(Lock, [&State] { return State.ShutdownComplete; });
            return;
        }
        State.ShuttingDown = true;
        Workers = std::move(State.Workers);
    }
    for (auto &Worker : Workers)
        Worker->Thread.join();
    {
        std::lock_guard Lock(State.Mutex);
        State.ShutdownComplete = true;
    }
    State.ShutdownFinished.notify_all();
}

} // 命名空间 AegisNT
