#include "../Source/Core/Runtime/AsyncStartupTask.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QThread>
#include <QTimer>
#include <atomic>
#include <cstdlib>
#include <functional>
#include <iostream>

namespace {
int Checks = 0;

void Check(bool Value, const char *Description) {
    ++Checks;
    if (!Value) {
        std::cerr << "FAIL: " << Description << '\n';
        std::exit(1);
    }
}

bool PumpUntil(const std::function<bool()> &Finished, int TimeoutMs = 3000) {
    QElapsedTimer Timer;
    Timer.start();
    while (!Finished() && Timer.elapsed() < TimeoutMs) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        QThread::msleep(1);
    }
    QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    return Finished();
}
}

int main(int ArgCount, char **Arguments) {
    QCoreApplication Application(ArgCount, Arguments);
    QThread *OwnerThread = QThread::currentThread();
    {
        AegisNT::AsyncStartupTask Task;
        std::atomic_int WorkCalls{0};
        std::atomic_bool WorkerWasSeparate{false};
        int Completions = 0;
        int Observations = 0;
        int DuplicateCompletions = 0;
        int Heartbeats = 0;
        bool CallbacksOnOwner = true;
        QTimer Heartbeat;
        Heartbeat.setInterval(10);
        QObject::connect(&Heartbeat, &QTimer::timeout, &Application, [&] {
            if (Task.IsRunning()) ++Heartbeats;
        });
        Heartbeat.start();

        Check(Task.Start([&] {
            ++WorkCalls;
            WorkerWasSeparate = QThread::currentThread() != OwnerThread;
            // 模拟缓慢的插件构造函数或服务就绪等待。
            QThread::msleep(250);
        }, [&] {
            ++Completions;
            CallbacksOnOwner &= QThread::currentThread() == OwnerThread;
        }), "initial startup task starts");
        Check(Task.IsRunning(), "task reports running immediately");
        for (int Request = 0; Request < 5; ++Request) {
            Check(!Task.Start([&] { ++WorkCalls; }, [&] { ++DuplicateCompletions; }),
                  "duplicate startup request is coalesced");
        }
        Task.OnFinished(&Application, [&] {
            ++Observations;
            CallbacksOnOwner &= QThread::currentThread() == OwnerThread;
        });
        Check(PumpUntil([&] { return !Task.IsRunning(); }), "slow task finishes within deadline");
        Check(WorkCalls == 1 && WorkerWasSeparate, "work runs once on a separate thread");
        Check(Heartbeats >= 5, "event loop keeps responding during slow startup work");
        Check(Completions == 1 && Observations == 1 && DuplicateCompletions == 0,
              "completion and subscribed observer run exactly once");
        Check(CallbacksOnOwner, "publication and observers run on the owner thread");
        Task.Wait();
        QCoreApplication::processEvents();
        Check(Completions == 1 && Observations == 1, "Wait after completion does not republish");
        int IdleObservations = 0;
        Task.OnFinished(&Application, [&] { ++IdleObservations; });
        Check(IdleObservations == 1, "idle observer is notified immediately");
    }
    {
        AegisNT::AsyncStartupTask Task;
        int StaleCallbacks = 0;
        auto *Receiver = new QObject;
        Check(Task.Start([] { QThread::msleep(100); }), "lifetime test work starts");
        Task.OnFinished(Receiver, [&] { ++StaleCallbacks; });
        delete Receiver;
        Check(PumpUntil([&] { return !Task.IsRunning(); }), "lifetime test work completes");
        Check(StaleCallbacks == 0, "destroyed page is not called by startup completion");
    }
    {
        AegisNT::AsyncStartupTask Task;
        std::atomic_bool WorkerFinished{false};
        int Completions = 0;
        int Observations = 0;
        bool CallbackOnOwner = false;
        Check(Task.Start([&] {
            QThread::msleep(100);
            WorkerFinished = true;
        }, [&] {
            ++Completions;
            CallbackOnOwner = QThread::currentThread() == OwnerThread;
        }), "Wait test work starts");
        Task.OnFinished(&Application, [&] { ++Observations; });
        Task.Wait();
        Check(WorkerFinished && !Task.IsRunning(), "Wait joins active worker");
        Check(Completions == 1 && Observations == 1 && CallbackOnOwner,
              "Wait publishes completion once on the owner thread");
        QCoreApplication::processEvents();
        Task.Wait();
        Check(Completions == 1 && Observations == 1, "queued finish after Wait does not duplicate callbacks");

        Check(Task.Start([] {}, [&] { ++Completions; }), "completed coordinator can start another scan");
        Check(PumpUntil([&] { return !Task.IsRunning(); }), "second task completes");
        Check(Completions == 2, "second task receives its own completion");
    }
    {
        AegisNT::AsyncStartupTask Task;
        std::atomic_bool SecondWorkerFinished{false};
        int SecondCompletions = 0;
        bool PublishedAfterWork = false;
        Check(Task.Start([] { QThread::msleep(20); }), "reuse test first work starts");
        Task.Wait();
        // 第一个工作线程已排队的 finished 信号此时可能仍未送达。
        Check(Task.Start([&] {
            QThread::msleep(100);
            SecondWorkerFinished = true;
        }, [&] {
            ++SecondCompletions;
            PublishedAfterWork = SecondWorkerFinished.load();
        }), "reuse starts before old queued signal is delivered");
        Check(PumpUntil([&] { return !Task.IsRunning(); }), "immediate reuse completes");
        Check(SecondCompletions == 1 && PublishedAfterWork,
              "previous queued finish cannot publish a new scan early");
    }
    {
        std::atomic_bool WorkerFinished{false};
        int DestructionCallbacks = 0;
        auto *Task = new AegisNT::AsyncStartupTask;
        Check(Task->Start([&] {
            QThread::msleep(100);
            WorkerFinished = true;
        }, [&] { ++DestructionCallbacks; }), "destructor test work starts");
        Task->OnFinished(&Application, [&] { ++DestructionCallbacks; });
        delete Task;
        Check(WorkerFinished, "coordinator destruction joins worker before releasing state");
        QCoreApplication::processEvents();
        Check(DestructionCallbacks == 0, "destruction suppresses completion and page callbacks");
    }
    std::cout << "PASS: " << Checks << " startup responsiveness and lifetime checks\n";
    return 0;
}
