#pragma once
#include <Windows.h>
#include "../../Platform/KernelDiagnosticsProtocol.h"
#include <QJsonObject>
#include <QString>
#include <atomic>
#include <memory>
#include <mutex>
#include <vector>

namespace AegisNT {
struct DiagnosticsResult {
    AegisDiagnostics::SnapshotHeader Header{};
    std::vector<AegisDiagnostics::Record> Records;
    QJsonObject Extra;
    QString Error;
};
struct IoTraceResult {
    AegisDiagnostics::TraceHeader Header{};
    std::vector<AegisDiagnostics::IoRecord> Records;
    QString Error;
};
class IKernelDiagnosticsService {
public:
    virtual ~IKernelDiagnosticsService() = default;
    virtual DiagnosticsResult Capture(unsigned Tab, DWORD Pid, DWORD Tid, std::atomic_bool& Cancel) = 0;
    virtual QString StartTrace(const AegisDiagnostics::TraceRequest& Request) = 0;
    virtual IoTraceResult ReadTrace(bool Stop = false) = 0;
};
std::shared_ptr<IKernelDiagnosticsService> CreateKernelDiagnosticsService();
QJsonObject CaptureUserThread(DWORD Pid, DWORD Tid, std::atomic_bool& Cancel);
QJsonObject DiagnosticsJson(const DiagnosticsResult& Result);
QJsonObject IoTraceJson(const IoTraceResult& Result);
QString DiagnosticsHex(quint64 Value);
}
