#pragma once
#include "../Models/OperationModels.h"
#include <atomic>
#include <functional>
#include <memory>
#include <mutex>

namespace AegisNT {
struct OperationTaskSnapshot {
    QString Id, Title, CreatedUtc, State, Current, LogError;
    int Total = 0, Completed = 0, Failed = 0;
    QJsonObject Request;
    bool CanCancel = true;
    QVector<OperationItemResult> Results;
    QJsonObject ToJson() const;
};
class OperationTask {
public:
    explicit OperationTask(const QString &Title);
    explicit OperationTask(OperationTaskSnapshot Archived);
    void SetRequest(const QJsonObject &Request);
    void SetTotal(int Count);
    void SetCurrent(const QString &Target);
    void AddResult(OperationItemResult Result);
    void Finish();
    void Cancel();
    // 处理器在任务互斥锁保护下运行，以保证模块生命周期。它只能
    // 发出停止信号并迅速返回，绝不能调用其他 OperationTask 方法。
    void SetCancelHandler(std::function<void()> Handler, bool Available = true);
    bool IsCancelled() const { return Cancelled.load(); }
    OperationTaskSnapshot Snapshot() const;
private:
    void AppendLog(const QJsonObject &Record);
    mutable std::mutex Mutex;
    OperationTaskSnapshot Value;
    std::atomic_bool Cancelled{false};
    std::function<void()> CancelHandler;
};
using OperationWork = std::function<void(OperationTask &)>;
std::shared_ptr<OperationTask> SubmitOperation(const QString &Title, OperationWork Work);
// 停止接受新工作，请求协作式取消，并在其模块/驱动依赖被释放
// 之前 join 各工作线程。
void ShutdownOperationTasks();
QVector<std::shared_ptr<OperationTask>> OperationTasks();
QString OperationLogDirectory();
QString ExportOperationLog(const QString &Id, const QString &Destination);
}
