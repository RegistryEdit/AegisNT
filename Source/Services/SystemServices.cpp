#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include "SystemOperations.h"
#include <vector>

namespace AegisNT::SystemDetail {
namespace {
struct ServiceHandle {
    SC_HANDLE Value;
    explicit ServiceHandle(SC_HANDLE H) : Value(H) {}
    ~ServiceHandle() { if (Value) CloseServiceHandle(Value); }
    explicit operator bool() const { return Value != nullptr; }
};
LPCWSTR W(const QString &S) { return reinterpret_cast<LPCWSTR>(S.utf16()); }
QString Str(LPCWSTR S) { return S ? QString::fromWCharArray(S) : QString(); }
QJsonArray Multi(LPCWSTR P) { QJsonArray A; if (P) while (*P) { A.append(Str(P)); P += wcslen(P) + 1; } return A; }
QJsonObject QueryService(SC_HANDLE Manager, const QString &Name) {
    QJsonObject R{{"key", Name.toCaseFolded()}, {"name", Name}, {"source", "Service Control Manager"}};
    ServiceHandle Service(OpenServiceW(Manager, W(Name), SERVICE_QUERY_CONFIG | SERVICE_QUERY_STATUS));
    if (!Service) { R["error"] = qint64(GetLastError()); return R; }
    DWORD Needed = 0; QueryServiceConfigW(Service.Value, nullptr, 0, &Needed);
    if (Needed > (1u << 20) || Needed < sizeof(QUERY_SERVICE_CONFIGW)) { R["error"] = qint64(GetLastError()); return R; }
    std::vector<BYTE> Buffer(Needed); auto *Config = reinterpret_cast<QUERY_SERVICE_CONFIGW *>(Buffer.data());
    if (!QueryServiceConfigW(Service.Value, Config, Needed, &Needed)) { R["error"] = qint64(GetLastError()); return R; }
    R["displayName"] = Str(Config->lpDisplayName); R["path"] = Str(Config->lpBinaryPathName); R["start"] = qint64(Config->dwStartType);
    R["type"] = qint64(Config->dwServiceType); R["errorControl"] = qint64(Config->dwErrorControl);
    R["account"] = Str(Config->lpServiceStartName); R["dependencies"] = Multi(Config->lpDependencies);
    SERVICE_STATUS_PROCESS Status{};
    if (QueryServiceStatusEx(Service.Value, SC_STATUS_PROCESS_INFO, reinterpret_cast<BYTE *>(&Status), sizeof(Status), &Needed)) {
        R["state"] = qint64(Status.dwCurrentState); R["pid"] = qint64(Status.dwProcessId);
    }
    SERVICE_DELAYED_AUTO_START_INFO Delay{};
    if (QueryServiceConfig2W(Service.Value, SERVICE_CONFIG_DELAYED_AUTO_START_INFO, reinterpret_cast<BYTE *>(&Delay), sizeof(Delay), &Needed))
        R["delayed"] = Delay.fDelayedAutostart != FALSE;
    else R["delayedQueryError"] = qint64(GetLastError());
    QueryServiceConfig2W(Service.Value, SERVICE_CONFIG_FAILURE_ACTIONS, nullptr, 0, &Needed);
    if (Needed > 0 && Needed <= (1u << 20)) {
        Buffer.resize(Needed);
        if (QueryServiceConfig2W(Service.Value, SERVICE_CONFIG_FAILURE_ACTIONS, Buffer.data(), Needed, &Needed)) {
            const auto *Actions = reinterpret_cast<SERVICE_FAILURE_ACTIONSW *>(Buffer.data());
            QJsonArray Items; for (DWORD I = 0; I < Actions->cActions; ++I) Items.append(QJsonObject{{"type", int(Actions->lpsaActions[I].Type)}, {"delay", qint64(Actions->lpsaActions[I].Delay)}});
            R["failureActions"] = Items; R["resetSeconds"] = qint64(Actions->dwResetPeriod);
            R["rebootMessage"] = Str(Actions->lpRebootMsg); R["command"] = Str(Actions->lpCommand);
        } else R["recoveryQueryError"] = qint64(GetLastError());
    }
    ServiceHandle DependentHandle(OpenServiceW(Manager, W(Name), SERVICE_ENUMERATE_DEPENDENTS));
    DWORD Count = 0; Needed = 0;
    if (DependentHandle) EnumDependentServicesW(DependentHandle.Value, SERVICE_STATE_ALL, nullptr, 0, &Needed, &Count);
    else R["dependentsQueryError"] = qint64(GetLastError());
    QJsonArray Dependents;
    if (Needed && Needed < (1u << 20)) {
        Buffer.resize(Needed); auto *Items = reinterpret_cast<ENUM_SERVICE_STATUSW *>(Buffer.data());
        if (EnumDependentServicesW(DependentHandle.Value, SERVICE_STATE_ALL, Items, Needed, &Needed, &Count))
            for (DWORD I = 0; I < Count; ++I) Dependents.append(Str(Items[I].lpServiceName));
        else R["dependentsQueryError"] = qint64(GetLastError());
    }
    R["dependents"] = Dependents;
    return R;
}
}
QString ValidateServiceRestore(const QJsonObject &R) {
    const auto Dword = [](const QJsonValue &V) {
        const auto N = V.toInteger(-1); return V.isDouble() && N >= 0 && N <= MAXDWORD && V.toDouble() == double(N);
    };
    if (R.value("name").toString().isEmpty() || R.value("name").toString().contains(QChar(0)) || R.contains("error") ||
        !Dword(R.value("start")) || R.value("start").toInt() < 2 || R.value("start").toInt() > 4 ||
        !R.value("delayed").isBool() || (R.value("delayed").toBool() && R.value("start").toInt() != SERVICE_AUTO_START))
        return "Invalid or unsupported startup configuration in backup";
    if (!R.value("failureActions").isArray() || R.value("failureActions").toArray().size() > 1024 ||
        !Dword(R.value("resetSeconds")) || !R.value("command").isString() || !R.value("rebootMessage").isString() ||
        R.value("command").toString().contains(QChar(0)) || R.value("rebootMessage").toString().contains(QChar(0)))
        return "Invalid recovery configuration in backup";
    for (const auto &V : R.value("failureActions").toArray()) {
        const auto A = V.toObject();
        if (!Dword(A.value("type")) || A.value("type").toInt() > SC_ACTION_RUN_COMMAND || !Dword(A.value("delay")))
            return "Invalid recovery action in backup";
    }
    return {};
}
QJsonArray Services(OperationTask *Task, const QString &Name) {
    ServiceHandle Manager(OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT | SC_MANAGER_ENUMERATE_SERVICE));
    if (!Manager) return {QJsonObject{{"key", "scm"}, {"error", qint64(GetLastError())}}};
    if (!Name.isEmpty()) return {QueryService(Manager.Value, Name)};
    QJsonArray Rows; DWORD Needed = 0, Count = 0, Resume = 0;
    std::vector<BYTE> Buffer(256 * 1024);
    do {
        const bool Ok = EnumServicesStatusExW(Manager.Value, SC_ENUM_PROCESS_INFO, SERVICE_WIN32 | SERVICE_DRIVER, SERVICE_STATE_ALL,
            Buffer.data(), static_cast<DWORD>(Buffer.size()), &Needed, &Count, &Resume, nullptr) != FALSE;
        const DWORD Error = Ok ? ERROR_SUCCESS : GetLastError();
        if (!Ok && Error != ERROR_MORE_DATA) { Rows.append(QJsonObject{{"key", "enumeration"}, {"error", qint64(Error)}}); break; }
        const auto *Items = reinterpret_cast<ENUM_SERVICE_STATUS_PROCESSW *>(Buffer.data());
        for (DWORD I = 0; I < Count; ++I) { if (Task && Task->IsCancelled()) return Rows; Rows.append(QueryService(Manager.Value, Str(Items[I].lpServiceName))); }
        if (Ok) break;
        if (!Count || Rows.size() > 50000) { Rows.append(QJsonObject{{"key", "limit"}, {"error", "Incomplete service enumeration"}}); break; }
    } while (Resume);
    return Rows;
}
OperationItemResult ConfigureService(const OperationSelection &S, OperationTask &Task) {
    OperationItemResult R; R.Target = S.Parameters.value("service").toString(); R.Method = "service." + S.ModeId; R.State = "Failed";
    QJsonObject Desired; QString Error;
    if (S.ModeId == "restore") {
        const auto Input = ReadSystemArtifact(S.Parameters.value("input").toString(), &Error);
        const auto Rows = Input.value("records").toArray();
        if (Input.value("domain") != "service" || Input.value("cancelled").toBool() || Rows.size() != 1 || Rows[0].toObject().contains("error")) { R.Detail = "Select a successful single-service backup"; return R; }
        Desired = Rows[0].toObject(); R.Target = Desired.value("name").toString();
        R.Detail = ValidateServiceRestore(Desired); if (!R.Detail.isEmpty()) return R;
    }
    if (R.Target.isEmpty() || R.Target.contains(QChar(0))) { R.Detail = "Invalid service name"; return R; }
    ServiceHandle Manager(OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT));
    if (!Manager) { R.Win32Error = GetLastError(); return R; }
    auto Before = QueryService(Manager.Value, R.Target);
    if (!ValidateServiceRestore(Before).isEmpty()) { R.Data = Before; R.Detail = "Cannot capture complete startup/recovery rollback configuration"; return R; }
    auto Backup = CollectSystemSnapshot("service", {{"service", R.Target}}, &Task);
    Backup["records"] = QJsonArray{Before};
    const auto BackupPath = WriteSystemArtifact("service", Backup, &Error);
    if (BackupPath.isEmpty()) { R.Detail = Error; return R; }
    R.Data["backup"] = BackupPath;
    if (Task.IsCancelled()) { R.State = "Cancelled"; return R; }
    bool Ok = true; uint Start = 0;
    if (S.ModeId == "configure") Start = S.Parameters.value("start").toString().toUInt(&Ok);
    else { Start = Desired.value("start").toInt(99); }
    const bool Delayed = S.ModeId == "configure" ? S.Parameters.value("delayed").toBool() : Desired.value("delayed").toBool();
    if (!Ok || Start < 2 || Start > 4 || (Delayed && Start != SERVICE_AUTO_START)) { R.Detail = "Use startup type 2, 3 or 4; delay requires automatic start"; return R; }
    bool DelayOk = true;
    const qint64 RestartDelay = S.ModeId == "configure" ? S.Parameters.value("restartDelay", "-1").toString().toLongLong(&DelayOk) : -1;
    if (!DelayOk || RestartDelay < -1 || RestartDelay > MAXDWORD) { R.Detail = "Invalid recovery delay"; return R; }
    std::vector<SC_ACTION> Actions;
    QJsonArray ExpectedActions;
    if (S.ModeId == "configure" && RestartDelay >= 0) {
        Actions.push_back({SC_ACTION_RESTART, static_cast<DWORD>(RestartDelay)});
        ExpectedActions.append(QJsonObject{{"type", SC_ACTION_RESTART}, {"delay", RestartDelay}});
    } else if (S.ModeId == "restore") {
        ExpectedActions = Desired.value("failureActions").toArray();
        for (const auto &V : ExpectedActions) { const auto A = V.toObject(); Actions.push_back({static_cast<SC_ACTION_TYPE>(A.value("type").toInt()), static_cast<DWORD>(A.value("delay").toInteger())}); }
    }
    ServiceHandle Service(OpenServiceW(Manager.Value, W(R.Target), SERVICE_CHANGE_CONFIG | SERVICE_START));
    if (!Service) { R.Win32Error = GetLastError(); return R; }
    // 保持凭据和二进制路径不变；备份中保留这些内容以供检查。
    R.Stage = "Startup";
    if (!ChangeServiceConfigW(Service.Value, SERVICE_NO_CHANGE, Start, SERVICE_NO_CHANGE, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr)) { R.Win32Error = GetLastError(); return R; }
    SERVICE_DELAYED_AUTO_START_INFO Delay{Delayed}; R.Stage = "Delayed start";
    if (!ChangeServiceConfig2W(Service.Value, SERVICE_CONFIG_DELAYED_AUTO_START_INFO, &Delay)) { R.Win32Error = GetLastError(); R.Detail = "Startup changed; use backup to restore"; return R; }
    if (RestartDelay >= 0 || S.ModeId == "restore") {
        QString Command = S.ModeId == "restore" ? Desired.value("command").toString() : Before.value("command").toString();
        QString Message = S.ModeId == "restore" ? Desired.value("rebootMessage").toString() : Before.value("rebootMessage").toString();
        SERVICE_FAILURE_ACTIONSW Failure{};
        Failure.dwResetPeriod = S.ModeId == "restore" ? static_cast<DWORD>(Desired.value("resetSeconds").toInteger()) : 86400;
        Failure.lpCommand = const_cast<LPWSTR>(W(Command)); Failure.lpRebootMsg = const_cast<LPWSTR>(W(Message));
        SC_ACTION Empty{SC_ACTION_NONE, 0};
        Failure.cActions = static_cast<DWORD>(Actions.size()); Failure.lpsaActions = Actions.empty() ? &Empty : Actions.data(); R.Stage = "Recovery";
        if (!ChangeServiceConfig2W(Service.Value, SERVICE_CONFIG_FAILURE_ACTIONS, &Failure)) { R.Win32Error = GetLastError(); R.Detail = "Startup applied; recovery failed. Backup retained."; return R; }
    }
    const auto After = QueryService(Manager.Value, R.Target);
    R.Succeeded = ValidateServiceRestore(After).isEmpty() && After.value("start").toInt() == int(Start) && After.value("delayed").toBool() == Delayed;
    if (RestartDelay >= 0 || S.ModeId == "restore") {
        R.Succeeded &= After.value("failureActions").toArray() == ExpectedActions;
        const auto &Source = S.ModeId == "restore" ? Desired : Before;
        R.Succeeded &= After.value("command") == Source.value("command") && After.value("rebootMessage") == Source.value("rebootMessage");
        if (!ExpectedActions.isEmpty()) R.Succeeded &= After.value("resetSeconds").toInteger() == (S.ModeId == "restore" ? Desired.value("resetSeconds").toInteger() : 86400);
    }
    R.Data["scope"] = "Startup type, delayed automatic start and failure actions";
    R.State = R.Succeeded ? "Applied and queried" : "Verification failed"; R.Data["after"] = After;
    return R;
}
}
