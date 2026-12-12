#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "KernelDebugService.h"
#include "KernelDebugDriver.h"
#include "../Core/Runtime/RuntimePaths.h"
#include "../Debugger/Monitor/MonitorCore.h"
#include <Windows.h>
#include <intrin.h>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QUuid>
#include <atomic>
#include <chrono>
#include <mutex>
#include <utility>

namespace AegisNT {
namespace {
constexpr qsizetype MaxFrame = 4 * 1024 * 1024;
constexpr DWORD CommandTimeout = 120000;
QJsonObject EmptySnapshot(const QString &Reason = {}) {
    return {{"state", "disconnected"}, {"capabilities", QJsonObject{}}, {"reason", Reason}};
}
KernelDebugResult Failure(QString Error) {
    KernelDebugResult Result; Result.Error = std::move(Error); return Result;
}
QString OsError(const QString &Operation, DWORD Error = GetLastError()) {
    wchar_t *Message = nullptr;
    FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
                   FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, Error, 0,
                   reinterpret_cast<wchar_t *>(&Message), 0, nullptr);
    const auto Text = QString("%1: %2 (%3)").arg(Operation,
        Message ? QString::fromWCharArray(Message).trimmed() : QString("Windows error"))
        .arg(Error);
    if (Message) LocalFree(Message);
    return Text;
}
// CommandLineToArgvW 引用，包括引用前的尾部反斜杠。
QString QuoteArgument(const QString &Argument) {
    QString Out = "\""; int Slashes = 0;
    for (const auto Ch : Argument) {
        if (Ch == '\\') { ++Slashes; continue; }
        if (Ch == '"') Out += QString(Slashes * 2 + 1, '\\');
        else Out += QString(Slashes, '\\');
        Slashes = 0; Out += Ch;
    }
    Out += QString(Slashes * 2, '\\'); return Out + '"';
}
struct HelperProcess {
    HANDLE Process = nullptr;
    HANDLE Pipe = INVALID_HANDLE_VALUE;
    QString PipeName, Token;
    QByteArray Pending;
    std::atomic_bool Poisoned{false};
    ~HelperProcess() {
        if (Pipe != INVALID_HANDLE_VALUE) CloseHandle(Pipe);
        if (Process) CloseHandle(Process);
    }
};
HANDLE ConnectPipe(const QString &Name, HANDLE Process, DWORD Timeout, QString &Error,
                   const std::atomic_bool *Cancel = nullptr) {
    const auto Path = (QStringLiteral("\\\\.\\pipe\\") + Name).toStdWString();
    const auto Deadline = GetTickCount64() + Timeout;
    do {
        if (Cancel && Cancel->load()) {
            Error = "Debugger startup cancelled during shutdown."; return INVALID_HANDLE_VALUE;
        }
        HANDLE Pipe = CreateFileW(Path.c_str(), GENERIC_READ | GENERIC_WRITE, 0,
            nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
        if (Pipe != INVALID_HANDLE_VALUE) return Pipe;
        const DWORD Code = GetLastError();
        if (Code != ERROR_PIPE_BUSY && Code != ERROR_FILE_NOT_FOUND) {
            Error = OsError("Connect debugger pipe", Code); return INVALID_HANDLE_VALUE;
        }
        if (Process && WaitForSingleObject(Process, 0) == WAIT_OBJECT_0) {
            Error = "Debugger helper exited before opening its pipe."; return INVALID_HANDLE_VALUE;
        }
        // 有限的本机管道等待； FILE_NOT_FOUND 立即返回。
        if (!WaitNamedPipeW(Path.c_str(), 50) && GetLastError() == ERROR_FILE_NOT_FOUND)
            Sleep(10);
    } while (GetTickCount64() < Deadline);
    Error = "Timed out connecting to the debugger helper.";
    return INVALID_HANDLE_VALUE;
}

class KernelDebugService final : public IKernelDebugService {
public:
    explicit KernelDebugService(QString Directory, bool TestTransport = false)
        : Runtime(QDir(Directory).absolutePath()), AllowTestTransport(TestTransport) {}
    ~KernelDebugService() override { Shutdown(); }
    QJsonObject Status() const override { std::lock_guard Lock(StateMutex); return Cached; }
    KernelDebugResult Execute(const QString &Command, const QJsonObject &Arguments) override {
        if (Command == "status") { KernelDebugResult R; R.Ok = true; R.Snapshot = Status(); return R; }
        if (Command == "pause") return Interrupt();
        if (Command == "cancelAnalysis") return ControlRequest("cancelAnalysis");
        std::unique_lock Lock(EngineMutex);
        if (Closing.load()) return Failure("Debugger service is shutting down.");
        auto Previous = Status();
        if (Command == "connect") {
            const auto State = Previous["state"].toString();
            if (State != "disconnected" && State != "error")
                return Failure("Disconnect the active debugging session first.");
            const QString Backend = Arguments["backend"].toString();
            if (Backend != "local" && Backend != "dump")
                return Failure("Only this computer's Ring0Core debugger and offline dumps are supported.");
            if (Backend == "dump" && !QFileInfo(Arguments["target"].toString()).isFile())
                return Failure("The kernel dump file does not exist.");
            // 助手只属于一个会话。切勿重复使用有毒的
            // 超时、解析失败或附件中断后的流。
            const bool PreviousUnverified = bool(Current);
            if (Current) {
                if (!Current->Poisoned.load() && Alive(Current)) Request(Current, "shutdown", {}, 2000, true);
                Reap(Current); Current.reset();
            }
            if (Backend == "local" && (!AllowTestTransport || Arguments["probeOnly"].toBool())) {
                auto Result = LocalMonitorReadiness();
                if (PreviousUnverified) Result.Events.prepend("Previous helper closed; the previous target's execution state remains unverified.");
                return Result;
            }
            QString Error;
            if (!Current && !StartHelper(Error)) return Failure(Error);
            if (Closing.load()) {
                Reap(Current); Current.reset(); return Failure("Debugger startup cancelled during shutdown.");
            }
            Previous = {{"state", "connecting"}, {"backend", Backend},
                        {"capabilities", QJsonObject{{"pause", AllowTestTransport}}},
                        {"reason", "Waiting for the first debugger event."}};
            SetStatus(Previous);
        } else if (!Current) return Failure("No debugging session is connected.");

        if (NeedsIdentity(Command)) {
            const auto Error = ValidateIdentity(Arguments);
            if (!Error.isEmpty()) return Failure(Error);
        }

        if (Command == "writeMemory") {
            auto Result = WriteMemoryVerified(Arguments);
            ObserveResult(Result, false);
            return Result;
        }
        if (Command == "continue" || Command == "stepInto" || Command == "stepOver" ||
            Command == "stepOut" || Command == "runTo") {
            if (!Previous["capabilities"].toObject()[Command].toBool())
                return Failure("This backend does not support the requested execution operation.");
            auto Running = Previous; Running["state"] = "running";
            Running["reason"] = "Waiting for the next target stop."; SetStatus(Running);
        }
        const bool WaitForStop = Command == "connect" || Command == "continue" ||
            Command == "stepInto" || Command == "stepOver" || Command == "stepOut" || Command == "runTo";
        auto Result = Request(Current, Command, Arguments, WaitForStop ? INFINITE : CommandTimeout);
        ObserveResult(Result, WaitForStop);
        if (Command == "disconnect" && Result.Ok) {
            Request(Current, "shutdown", {}, 2000, true);
            Reap(Current); Current.reset(); SetStatus(EmptySnapshot());
            Result.Snapshot = Status();
        }
        return Result;
    }
    KernelDebugResult Interrupt(bool ExitWait = false) override {
        return ControlRequest(ExitWait ? "exit" : "pause");
    }
    KernelDebugResult ControlRequest(const QString &Command) {
        std::shared_ptr<HelperProcess> Helper;
        { std::lock_guard Lock(StateMutex); Helper = Published; }
        if (!Helper) return Failure("No debugger helper is running.");
        // 切勿从中断路径触摸所有者的管道或引擎锁。
        std::lock_guard Lock(ControlMutex);
        QString Error;
        HANDLE Pipe = ConnectPipe(Helper->PipeName + ".control", Helper->Process, 2000, Error);
        if (Pipe == INVALID_HANDLE_VALUE) return Failure(Error);
        auto Control = std::make_shared<HelperProcess>();
        Control->Pipe = Pipe; Control->Token = Helper->Token;
        return Request(Control, Command, {}, 3000, true);
    }
    void Shutdown() noexcept override {
        if (Closing.exchange(true)) return;
        try {
            Interrupt(true);
            std::unique_lock Lock(EngineMutex, std::defer_lock);
            if (!Lock.try_lock_for(std::chrono::seconds(4))) {
                CancelPending.store(true);
                std::shared_ptr<HelperProcess> Helper;
                { std::lock_guard StateLock(StateMutex); Helper = Published; }
                if (Helper) {
                    if (Helper->Pipe != INVALID_HANDLE_VALUE) CancelIoEx(Helper->Pipe, nullptr);
                    if (Helper->Process) TerminateProcess(Helper->Process, ERROR_CANCELLED);
                }
                Lock.lock(); // 所有者 I/O 在 <=250 毫秒内观察到进程死亡/取消
            }
            if (Current && Alive(Current)) Request(Current, "shutdown", {}, 2000, true);
            Reap(Current); Current.reset();
            { std::lock_guard StateLock(StateMutex); Published.reset();
              Cached = EmptySnapshot("Session closed; target resume was not requested or verified."); }
        } catch (...) { /* shutdown cannot throw across the runtime cleanup boundary */ }
    }
private:
    static bool NeedsIdentity(const QString &Command) {
        return Command == "writeMemory" || Command == "writeRegister" || Command == "setBreakpoint" ||
            Command == "removeBreakpoint" || Command == "enableBreakpoint" || Command == "selectCpu" ||
            Command == "selectProcess" || Command == "selectThread" || Command == "selectFrame" ||
            Command == "continue" || Command == "stepInto" || Command == "stepOver" ||
            Command == "stepOut" || Command == "runTo" || Command == "execute" ||
            Command == "analyzeModule" || Command == "listFunctions" || Command == "listStrings" ||
            Command == "xrefs" || Command == "graph" || Command == "decompile";
    }
    QString ValidateIdentity(const QJsonObject &Arguments) const {
        const auto CurrentStatus = Status();
        for (const auto *Key : {"sessionId", "stopGeneration", "contextRevision"}) {
            if (!Arguments[Key].isString() || Arguments[Key].toString().isEmpty())
                return "The operation requires session, stop generation and context revision captured with its target data.";
            if (Arguments[Key] != CurrentStatus[Key])
                return "Target session, stop generation or context changed; refresh before performing this operation.";
        }
        return {};
    }
    bool Alive(const std::shared_ptr<HelperProcess> &Helper) const {
        return Helper && (!Helper->Process || WaitForSingleObject(Helper->Process, 0) == WAIT_TIMEOUT);
    }
    void SetStatus(const QJsonObject &Value) { std::lock_guard Lock(StateMutex); Cached = Value; }
    void ObserveResult(KernelDebugResult &Result, bool WaitForStop) {
        if (Current && (Current->Poisoned.load() || !Alive(Current))) {
            auto Broken = Status(); Broken["state"] = "error";
            Broken["capabilities"] = QJsonObject{};
            Broken["reason"] = Result.Error.isEmpty() ? "Debugger helper exited; target state is unverified." : Result.Error;
            Result.Ok = false; Result.Error = Broken["reason"].toString();
            SetStatus(Broken); Result.Snapshot = Broken;
        } else if (!Result.Snapshot.isEmpty()) SetStatus(Result.Snapshot);
        else if (!Result.Ok && WaitForStop) {
            auto Broken = Status(); Broken["state"] = "error";
            Broken["capabilities"] = QJsonObject{}; Broken["reason"] = Result.Error;
            SetStatus(Broken); Result.Snapshot = Broken;
        }
    }
    void Reap(const std::shared_ptr<HelperProcess> &Helper) {
        if (!Helper || !Helper->Process) return;
        if (WaitForSingleObject(Helper->Process, 1500) == WAIT_TIMEOUT) {
            TerminateProcess(Helper->Process, ERROR_CANCELLED);
            WaitForSingleObject(Helper->Process, 1000);
        }
        std::lock_guard Lock(StateMutex);
        if (Published == Helper) Published.reset();
    }
    bool StartHelper(QString &Error) {
        if (Closing.load()) { Error = "Debugger service is shutting down."; return false; }
        const auto Directory = Runtime + "/Debugger";
        const auto Executable = Directory + "/AegisDebugHelper.exe";
        const auto EngineRuntime = Directory + "/runtime";
        if (!QFileInfo::exists(Executable) || !QFileInfo::exists(EngineRuntime + "/dbgeng.dll")) {
            Error = "Debugger runtime is missing. Build and deploy Debugger/AegisDebugHelper.exe and Debugger/runtime with build_debugger.ps1.";
            return false;
        }
        auto Helper = std::make_shared<HelperProcess>();
        Helper->PipeName = "AegisNT.Debuger." + QUuid::createUuid().toString(QUuid::Id128);
        Helper->Token = QUuid::createUuid().toString(QUuid::Id128) + QUuid::createUuid().toString(QUuid::Id128);
        QStringList Args{Executable, "--pipe", Helper->PipeName, "--token", Helper->Token,
                         "--runtime", QDir::toNativeSeparators(EngineRuntime)};
        for (auto &Arg : Args) Arg = QuoteArgument(Arg);
        auto Line = Args.join(' ').toStdWString();
        const auto File = QDir::toNativeSeparators(Executable).toStdWString();
        const auto Work = QDir::toNativeSeparators(Directory).toStdWString();
        STARTUPINFOW Startup{}; Startup.cb = sizeof(Startup);
        Startup.dwFlags = STARTF_USESHOWWINDOW; Startup.wShowWindow = SW_HIDE;
        PROCESS_INFORMATION Process{};
        if (!CreateProcessW(File.c_str(), Line.data(), nullptr, nullptr, FALSE,
                            CREATE_NO_WINDOW, nullptr, Work.c_str(), &Startup, &Process)) {
            Error = OsError("Launch debugger helper"); return false;
        }
        CloseHandle(Process.hThread); Helper->Process = Process.hProcess;
        Helper->Pipe = ConnectPipe(Helper->PipeName, Helper->Process, 10000, Error, &Closing);
        if (Helper->Pipe == INVALID_HANDLE_VALUE) { Reap(Helper); return false; }
        if (Closing.load()) { Error = "Debugger startup cancelled during shutdown."; Reap(Helper); return false; }
        Current = Helper;
        { std::lock_guard Lock(StateMutex); Published = Helper; }
        return true;
    }
    bool Transfer(HANDLE Pipe, char *Bytes, DWORD Length, bool Write, ULONGLONG Deadline,
                  const std::shared_ptr<HelperProcess> &Helper, bool DuringShutdown, QString &Error,
                  DWORD &Transferred) {
        OVERLAPPED Async{}; Async.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (!Async.hEvent) { Error = OsError("Create debugger I/O event"); return false; }
        BOOL Done = Write ? WriteFile(Pipe, Bytes, Length, &Transferred, &Async)
                          : ReadFile(Pipe, Bytes, Length, &Transferred, &Async);
        if (!Done && GetLastError() == ERROR_IO_PENDING) {
            for (;;) {
                const DWORD Wait = WaitForSingleObject(Async.hEvent, 250);
                if (Wait == WAIT_OBJECT_0) { Done = GetOverlappedResult(Pipe, &Async, &Transferred, FALSE); break; }
                if (Wait != WAIT_TIMEOUT || (!DuringShutdown && CancelPending.load()) ||
                    (Deadline && GetTickCount64() >= Deadline) || !Alive(Helper)) {
                    CancelIoEx(Pipe, &Async);
                    // OVERLAPPED must outlive cancellation completion.
                    GetOverlappedResult(Pipe, &Async, &Transferred, TRUE);
                    Error = Closing.load() ? "Debugger request cancelled during shutdown."
                        : "Debugger helper exited or the request timed out; target state is unverified.";
                    CloseHandle(Async.hEvent); return false;
                }
            }
        }
        if (!Done) Error = OsError(Write ? "Write debugger pipe" : "Read debugger pipe");
        CloseHandle(Async.hEvent); return Done && Transferred > 0;
    }
    KernelDebugResult Request(const std::shared_ptr<HelperProcess> &Helper, const QString &Command,
                              const QJsonObject &Arguments, DWORD Timeout, bool DuringShutdown = false) {
        if (!Helper || Helper->Pipe == INVALID_HANDLE_VALUE) return Failure("Debugger pipe is closed.");
        if (Closing.load() && !DuringShutdown) return Failure("Debugger service is shutting down.");
        if (Helper->Poisoned.load()) return Failure("Debugger IPC is no longer synchronized; reconnect the session.");
        const auto ProtocolFailure = [&Helper](const QString &Text) {
            Helper->Poisoned.store(true); return Failure(Text);
        };
        const QString Id = QString::number(++Serial);
        const auto Wire = QJsonDocument(QJsonObject{{"id", Id}, {"token", Helper->Token},
            {"command", Command}, {"arguments", Arguments}}).toJson(QJsonDocument::Compact) + '\n';
        if (Wire.size() > MaxFrame) return Failure("Debugger request exceeds the protocol limit.");
        const auto Deadline = Timeout == INFINITE ? 0 : GetTickCount64() + Timeout;
        QString Error; qsizetype Offset = 0;
        while (Offset < Wire.size()) {
            if (Offset == 0 && Closing.load() && !DuringShutdown)
                return Failure("Debugger service is shutting down.");
            DWORD Count = 0;
            if (!Transfer(Helper->Pipe, const_cast<char *>(Wire.constData()) + Offset,
                          DWORD(Wire.size() - Offset), true, Deadline, Helper, DuringShutdown, Error, Count))
                return ProtocolFailure(Error);
            Offset += Count;
        }
        for (;;) {
            const auto Newline = Helper->Pending.indexOf('\n');
            if (Newline >= 0) {
                const auto Frame = Helper->Pending.left(Newline); Helper->Pending.remove(0, Newline + 1);
                QJsonParseError Parse;
                const auto Document = QJsonDocument::fromJson(Frame, &Parse);
                if (Parse.error != QJsonParseError::NoError || !Document.isObject())
                    return ProtocolFailure("Invalid JSON from debugger helper.");
                const auto Object = Document.object();
                if (Object["id"].toString() != Id) return ProtocolFailure("Debugger response ID mismatch; reconnect the session.");
                KernelDebugResult Result;
                Result.Ok = Object["ok"].toBool(); Result.Error = Object["error"].toString();
                Result.Snapshot = Object["snapshot"].toObject(); Result.Data = Object["data"].toObject();
                for (const auto &Event : Object["events"].toArray()) Result.Events.append(Event.toString());
                return Result;
            }
            char Buffer[16384]; DWORD Count = 0;
            if (!Transfer(Helper->Pipe, Buffer, sizeof(Buffer), false, Deadline, Helper, DuringShutdown, Error, Count))
                return ProtocolFailure(Error);
            Helper->Pending.append(Buffer, Count);
            if (Helper->Pending.size() > MaxFrame) return ProtocolFailure("Debugger response exceeds the protocol limit.");
        }
    }
    KernelDebugResult WriteMemoryVerified(const QJsonObject &Arguments) {
        const auto Snapshot = Status();
        if (Snapshot["state"] != "stopped" || !Snapshot["capabilities"].toObject()["writeMemory"].toBool())
            return Failure("Memory editing requires a stopped writable target.");
        if (Arguments.contains("sessionId") && Arguments["sessionId"] != Snapshot["sessionId"])
            return Failure("Memory edit belongs to a previous session.");
        if (Arguments.contains("stopGeneration") && Arguments["stopGeneration"] != Snapshot["stopGeneration"])
            return Failure("Memory edit belongs to a previous stop.");
        const auto Hex = Arguments["bytes"].toString().remove(' ').toLatin1();
        if (Hex.isEmpty() || Hex.size() > 8192 || Hex.size() % 2)
            return Failure("Enter between 1 and 4096 complete hex bytes.");
        for (const auto Ch : Hex) if (!((Ch >= '0' && Ch <= '9') || (Ch >= 'A' && Ch <= 'F') || (Ch >= 'a' && Ch <= 'f')))
            return Failure("Memory edit contains invalid hex bytes.");
        const auto Bytes = QByteArray::fromHex(Hex);
        const QJsonObject ReadArgs{{"address", Arguments["address"]}, {"size", Bytes.size()}};
        auto Before = Request(Current, "readMemory", ReadArgs, CommandTimeout);
        if (!Before.Ok || QByteArray::fromHex(Before.Data["bytes"].toString().toLatin1()).size() != Bytes.size())
            return Failure("Cannot read the complete original bytes: " + Before.Error);
        quint64 Address = 0;
        const auto ResolvedAddress = Before.Data["address"].toString();
        if (!ParseKernelDebugAddress(ResolvedAddress, Address))
            return Failure("The debugger did not return a resolved numeric address; memory was not edited.");
        const auto CanonicalAddress = KernelDebugAddress(Address);
        if (Arguments.contains("expected") &&
            QByteArray::fromHex(Arguments["expected"].toString().toLatin1()) !=
            QByteArray::fromHex(Before.Data["bytes"].toString().toLatin1()))
            return Failure("Target memory changed since capture; refresh before editing.");
        auto Written = Request(Current, "writeMemory", {{"address", CanonicalAddress},
            {"bytes", QString::fromLatin1(Bytes.toHex())}, {"expected", Before.Data["bytes"]}}, CommandTimeout);
        Written.Data["address"] = CanonicalAddress;
        // Preserve the original bytes even on a partial write or failed verification.
        if (!Written.Data.contains("before") && (Written.Ok || Current->Poisoned.load())) {
            Written.Data["before"] = Before.Data["bytes"];
            Written.Data["recoveryUncertain"] = !Written.Ok;
        }
        if (!Written.Ok) return Written;
        auto After = Request(Current, "readMemory", {{"address", CanonicalAddress}, {"size", Bytes.size()}}, CommandTimeout);
        if (!After.Snapshot.isEmpty()) Written.Snapshot = After.Snapshot;
        Written.Events.append(After.Events);
        Written.Data["bytes"] = After.Data["bytes"];
        if (!After.Ok || QByteArray::fromHex(After.Data["bytes"].toString().toLatin1()) != Bytes) {
            Written.Ok = false;
            Written.Error = "Memory write readback failed; original bytes are retained for recovery. " + After.Error;
        }
        return Written;
    }
    KernelDebugResult LocalMonitorReadiness() {
        Monitor::Requirements Requirements;
        int Cpu[4]{}; __cpuid(Cpu, 0);
        Requirements.intelX64 = Cpu[1] == 0x756e6547 && Cpu[3] == 0x49656e69 && Cpu[2] == 0x6c65746e;
        __cpuid(Cpu, 1); Requirements.externalHypervisor = (unsigned(Cpu[2]) & (1u << 31)) != 0;
        Requirements.logicalCpus = GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
        Requirements.processorGroups = GetActiveProcessorGroupCount();
        // Topology is observed, but no platform adapter has pinned it or proved
        // ownership of any root resources. Never turn an observation into proof.
        KernelDebugResult Result;
        VT_DEBUGGER_OUTPUT DriverState{};
        QString DriverError;
        if (KernelDriver::Query(DriverState, DriverError)) {
            Result.Data = KernelDriver::Describe(DriverState);
            Result.Error = "Ring0Core local debugger cannot enter a verified stop yet. No second driver was loaded and no hardware state was changed.";
        } else {
            Result.Error = DriverError;
            Result.Data = {{"driverAvailable", false}, {"driver", "Ring0Core.sys"},
                {"armed", false}, {"realtimeVerified", false},
                {"readinessFailures", QString::number(uint64_t{0xff})},
                {"blockers", KernelDriver::Blockers(0xff)}};
        }
        Result.Snapshot = EmptySnapshot(Result.Error);
        Result.Snapshot["backend"] = "local";
        Result.Data["leaseSeconds"] = 300;
        Result.Data["logicalCpus"] = int(Requirements.logicalCpus);
        Result.Data["processorGroups"] = int(Requirements.processorGroups);
        Result.Data["externalHypervisor"] = Requirements.externalHypervisor;
        Result.Snapshot["localReadiness"] = Result.Data;
        for (const auto &Blocker : Result.Data["blockers"].toArray()) Result.Events.append(Blocker.toString());
        SetStatus(Result.Snapshot); return Result;
    }
    QString Runtime;
    bool AllowTestTransport = false;
    mutable std::mutex StateMutex;
    std::mutex ControlMutex;
    std::timed_mutex EngineMutex;
    std::atomic_bool Closing{false};
    std::atomic_bool CancelPending{false};
    std::atomic<quint64> Serial{0};
    std::shared_ptr<HelperProcess> Current, Published;
    QJsonObject Cached = EmptySnapshot();
};
std::mutex SingletonMutex;
std::shared_ptr<IKernelDebugService> Singleton;
} // namespace

KernelDebugIdentity KernelDebugIdentity::FromSnapshot(const QJsonObject &Snapshot) {
    return {Snapshot["sessionId"].toString(), Snapshot["stopGeneration"].toString().toULongLong(),
            Snapshot["contextRevision"].toString().toULongLong()};
}
bool KernelDebugIdentity::Accepts(const KernelDebugIdentity &Other) const {
    return Session == Other.Session && (Other.StopGeneration > StopGeneration ||
        (Other.StopGeneration == StopGeneration && Other.ContextRevision >= ContextRevision));
}
QString KernelDebugAddress(quint64 Address) { return "0x" + QString::number(Address, 16).rightJustified(16, '0'); }
bool ParseKernelDebugAddress(QString Text, quint64 &Address) {
    Text = Text.trimmed(); Text.remove('`');
    if (Text.startsWith("0x", Qt::CaseInsensitive)) Text.remove(0, 2);
    bool Ok = false; const auto Value = Text.toULongLong(&Ok, 16);
    if (Ok) Address = Value; return Ok;
}
std::shared_ptr<IKernelDebugService> CreateKernelDebugServiceAt(const QString &Directory) {
    return std::make_shared<KernelDebugService>(Directory);
}
#ifdef AEGIS_DEBUGGER_TESTING
std::shared_ptr<IKernelDebugService> CreateKernelDebugServiceForTesting(const QString &Directory) {
    return std::make_shared<KernelDebugService>(Directory, true);
}
#endif
std::shared_ptr<IKernelDebugService> CreateKernelDebugService() {
    std::lock_guard Lock(SingletonMutex);
    if (!Singleton) Singleton = CreateKernelDebugServiceAt(AegisRuntimeDirPath());
    return Singleton;
}
void ShutdownKernelDebugService() noexcept {
    std::shared_ptr<IKernelDebugService> Service;
    { std::lock_guard Lock(SingletonMutex); Service = Singleton; }
    if (Service) Service->Shutdown();
    // DLL hosts can stop and start the application without unloading this
    // module. A later runtime must not inherit the permanently closed service.
    { std::lock_guard Lock(SingletonMutex); if (Singleton == Service) Singleton.reset(); }
}
} // namespace AegisNT
