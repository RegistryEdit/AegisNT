#pragma once
#include "Workbench.h"
#include <condition_variable>
#include <future>
#include <mutex>
#include <thread>

namespace AegisNT::Workbench {
class ProcessDebugger {
public:
    explicit ProcessDebugger(IMemoryWorkbenchService &service);
    ~ProcessDebugger();
    bool command(const QString &command, const QJsonObject &args, QString &error);
    QVector<DebugEvent> events();
    QVector<Breakpoint> breakpoints() const;
    Context context() const;
    bool stopped() const;
    void shutdown();
private:
    struct Impl;
    std::unique_ptr<Impl> P;
};
}
