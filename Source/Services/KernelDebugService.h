#pragma once

#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <memory>

namespace AegisNT {

// 所有目标地址和 64 位计数器作为字符串交叉 IPC。 JSON 双打
// 无法准确表示内核地址或长时间运行的停止生成。
struct KernelDebugIdentity {
    QString Session;
    quint64 StopGeneration = 0;
    quint64 ContextRevision = 0;
    static KernelDebugIdentity FromSnapshot(const QJsonObject &Snapshot);
    bool Accepts(const KernelDebugIdentity &Other) const;
};

struct KernelDebugResult {
    bool Ok = false;
    QString Error;
    QJsonObject Snapshot;
    QJsonObject Data;
    QStringList Events;
};

class IKernelDebugService {
public:
    virtual ~IKernelDebugService() = default;
    // 阻塞：来自工作人员的呼叫。一次一个命令拥有该引擎。
    virtual KernelDebugResult Execute(const QString &Command,
                                     const QJsonObject &Arguments = {}) = 0;
    // 独立通道；执行等待目标事件时是安全的。
    // 成功确认中断请求，而不是观察到的目标停止。
    virtual KernelDebugResult Interrupt(bool ExitWait = false) = 0;
    virtual QJsonObject Status() const = 0;
    virtual void Shutdown() noexcept = 0;
};

// 应用程序拥有的单例：页面隐藏和渲染器更改不会分离目标。
std::shared_ptr<IKernelDebugService> CreateKernelDebugService();
void ShutdownKernelDebugService() noexcept;

// 用于独立离线集成测试；从不选择实时目标。
std::shared_ptr<IKernelDebugService> CreateKernelDebugServiceAt(const QString &RuntimeDirectory);
#ifdef AEGIS_DEBUGGER_TESTING
std::shared_ptr<IKernelDebugService> CreateKernelDebugServiceForTesting(const QString &RuntimeDirectory);
#endif
QString KernelDebugAddress(quint64 Address);
bool ParseKernelDebugAddress(QString Text, quint64 &Address);

} // namespace AegisNT
