#pragma once

#include <QObject>
#include <QPointer>
#include <QThread>
#include <functional>
#include <utility>
#include <vector>

namespace AegisNT {

// 工作项拥有其输入与结果；仅完成回调允许访问 GUI。
// 关闭时由所有者 join 等待，因此 worker 绝不会比其捕获的资源存活更久。
class AsyncStartupTask final : public QObject {
public:
    explicit AsyncStartupTask(QObject *Parent = nullptr) : QObject(Parent) {}

    ~AsyncStartupTask() override {
        if (Worker) {
            Worker->wait();
            delete Worker;
        }
    }

    bool Start(std::function<void()> Work,
               std::function<void()> Complete = {}) {
        Q_ASSERT(QThread::currentThread() == thread());
        if (Worker)
            return false;
        Completion = std::move(Complete);
        Worker = QThread::create(std::move(Work));
        Worker->setParent(this);
        const auto StartedGeneration = ++Generation;
        connect(Worker, &QThread::finished, this, [this, StartedGeneration] {
            if (Worker && Generation == StartedGeneration)
                Finish();
        }, Qt::QueuedConnection);
        Worker->start(QThread::LowPriority);
        return true;
    }

    bool IsRunning() const { return Worker != nullptr; }

    void OnFinished(QObject *Context, std::function<void()> Callback) {
        Q_ASSERT(QThread::currentThread() == thread());
        if (!Context)
            return;
        if (Worker)
            Observers.push_back({Context, std::move(Callback)});
        else
            Callback();
    }

    // 在驱动/模块关闭前先行收割完成发布，即使排队的 finished 信号
    // 尚未被事件循环投递也是如此。
    void Wait() {
        Q_ASSERT(QThread::currentThread() == thread());
        if (Worker) {
            Worker->wait();
            Finish();
        }
    }

private:
    struct Observer {
        QPointer<QObject> Context;
        std::function<void()> Callback;
    };

    void Finish() {
        Worker->wait();
        delete std::exchange(Worker, nullptr);
        auto Complete = std::move(Completion);
        auto FinishedObservers = std::move(Observers);
        Observers.clear();
        if (Complete)
            Complete();
        for (auto &Item : FinishedObservers) {
            if (Item.Context)
                Item.Callback();
        }
    }

    QThread *Worker = nullptr;
    quint64 Generation = 0;
    std::function<void()> Completion;
    std::vector<Observer> Observers;
};

} // 命名空间 AegisNT
