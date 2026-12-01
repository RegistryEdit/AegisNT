#include "KernelDiagnosticsService.h"
#include "DbgHelpSession.h"
#include "../Core/Runtime/RuntimePaths.h"
#include <processsnapshot.h>
#include <TlHelp32.h>
#include <dbghelp.h>
#include <wct.h>
#include <QJsonArray>
#include <QCoreApplication>
#include <QDir>
#include <map>
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "dbghelp.lib")

namespace AegisNT {
namespace {
struct ThreadHandle {
    HANDLE Value = nullptr;
    ~ThreadHandle() { if (Value && Value != INVALID_HANDLE_VALUE) CloseHandle(Value); }
};
struct ThreadSnapshot {
    HANDLE Process = nullptr;
    HPSS Value = nullptr;
    HPSSWALK Marker = nullptr;
    ~ThreadSnapshot() {
        if (Marker) PssWalkMarkerFree(Marker);
        if (Value) PssFreeSnapshot(Process, Value);
    }
};
struct ResumeThreadGuard {
    HANDLE Thread = nullptr;
    ~ResumeThreadGuard() { if (Thread) ResumeThread(Thread); }
};
struct WaitCapture {
    ThreadHandle Event{CreateEventW(nullptr, TRUE, FALSE, nullptr)};
    DWORD Status = ERROR_IO_PENDING, Count = WCT_MAX_NODE_COUNT;
    BOOL Cycle = FALSE;
    WAITCHAIN_NODE_INFO Nodes[WCT_MAX_NODE_COUNT]{};
};
std::mutex WaitMutex;
std::map<DWORD_PTR, std::shared_ptr<WaitCapture>> WaitRequests;
std::atomic<DWORD_PTR> NextWaitId{1};
void CALLBACK WaitCallback(HWCT, DWORD_PTR Id, DWORD Status, LPDWORD Count,
                          PWAITCHAIN_NODE_INFO Nodes, LPBOOL Cycle) {
    std::shared_ptr<WaitCapture> State;
    { std::lock_guard Lock(WaitMutex); auto Found = WaitRequests.find(Id);
      if (Found == WaitRequests.end()) return; State = Found->second; }
    State->Status = Status;
    if (Status == ERROR_SUCCESS && Count && Nodes && Cycle) {
        State->Count = (std::min)(*Count, static_cast<DWORD>(WCT_MAX_NODE_COUNT));
        std::copy_n(Nodes, State->Count, State->Nodes); State->Cycle = *Cycle;
    }
    SetEvent(State->Event.Value);
}
QJsonObject CaptureWait(DWORD Tid, std::atomic_bool& Cancel) {
    auto State = std::make_shared<WaitCapture>();
    if (!State->Event.Value) return {{"Error", "Wait event allocation failed"}};
    HWCT Session = OpenThreadWaitChainSession(WCT_ASYNC_OPEN_FLAG, WaitCallback);
    if (!Session) return {{"Error", QString("WCT open failed (%1)").arg(GetLastError())}};
    DWORD_PTR Id = NextWaitId.fetch_add(1);
    { std::lock_guard Lock(WaitMutex); WaitRequests.emplace(Id, State); }
    DWORD Count = WCT_MAX_NODE_COUNT; BOOL Cycle = FALSE; WAITCHAIN_NODE_INFO Nodes[WCT_MAX_NODE_COUNT]{};
    BOOL Started = GetThreadWaitChain(Session, Id, WCT_OUT_OF_PROC_FLAG | WCT_OUT_OF_PROC_CS_FLAG,
                                     Tid, &Count, Nodes, &Cycle);
    DWORD Error = Started ? ERROR_SUCCESS : GetLastError();
    if (Started) { State->Count = Count; State->Cycle = Cycle; std::copy_n(Nodes, Count, State->Nodes); State->Status = ERROR_SUCCESS; }
    else if (Error == ERROR_IO_PENDING) {
        const auto Deadline = GetTickCount64() + 2000;
        while (!Cancel && GetTickCount64() < Deadline && WaitForSingleObject(State->Event.Value, 50) == WAIT_TIMEOUT) {}
        if (WaitForSingleObject(State->Event.Value, 0) != WAIT_OBJECT_0) Error = Cancel ? ERROR_CANCELLED : WAIT_TIMEOUT;
        else Error = State->Status;
    }
    CloseThreadWaitChainSession(Session);
    { std::lock_guard Lock(WaitMutex); WaitRequests.erase(Id); }
    QJsonArray Result;
    if (Error == ERROR_SUCCESS) for (DWORD Index = 0; Index < State->Count; ++Index) {
        const auto& Node = State->Nodes[Index];
        QJsonObject Item{{"Index", int(Index)}, {"Type", int(Node.ObjectType)}, {"Status", int(Node.ObjectStatus)}};
        if (Node.ObjectType == WctThreadType) {
            Item["ProcessId"] = qint64(Node.ThreadObject.ProcessId); Item["ThreadId"] = qint64(Node.ThreadObject.ThreadId);
            Item["WaitTime"] = qint64(Node.ThreadObject.WaitTime); Item["ContextSwitches"] = qint64(Node.ThreadObject.ContextSwitches);
        } else Item["Name"] = QString::fromWCharArray(Node.LockObject.ObjectName,
            static_cast<int>(wcsnlen(Node.LockObject.ObjectName, WCT_OBJNAME_LENGTH)));
        Result.append(Item);
    }
    return {{"Status", qint64(Error)}, {"Cycle", State->Cycle != FALSE}, {"Nodes", Result}};
}
BOOL CALLBACK ReadStackMemory(HANDLE Process, DWORD64 Address, PVOID Buffer, DWORD Size, LPDWORD Read) {
    SIZE_T Count = 0; BOOL Result = ReadProcessMemory(Process, reinterpret_cast<LPCVOID>(Address), Buffer, Size, &Count);
    *Read = static_cast<DWORD>(Count); return Result;
}
}
QJsonObject CaptureUserThread(DWORD Pid, DWORD Tid, std::atomic_bool& Cancel) {
    QJsonObject Result;
    ThreadHandle Thread{OpenThread(THREAD_QUERY_INFORMATION | THREAD_GET_CONTEXT | THREAD_SUSPEND_RESUME, FALSE, Tid)};
    if (!Thread.Value) return {{"Error", QString("OpenThread failed (%1)").arg(GetLastError())}};
    const DWORD ActualPid = GetProcessIdOfThread(Thread.Value);
    if (!ActualPid || (Pid && ActualPid != Pid)) return {{"Error", "PID/TID no longer match"}};
    Pid = ActualPid;
    Result["WaitChain"] = CaptureWait(Tid, Cancel);
    if (Cancel) { Result["Error"] = "Cancelled"; return Result; }
    ThreadHandle Process{OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ | PROCESS_CREATE_PROCESS |
        PROCESS_DUP_HANDLE, FALSE, Pid)};
    if (!Process.Value) { Result["Error"] = QString("OpenProcess/PSS access failed (%1)").arg(GetLastError()); return Result; }
    BOOL Wow64 = FALSE; IsWow64Process(Process.Value, &Wow64);
    Result["Architecture"] = Wow64 ? "WOW64" : "x64";
    CONTEXT Native{}; WOW64_CONTEXT Wow{}; Wow.ContextFlags = WOW64_CONTEXT_FULL;
    ThreadSnapshot Snapshot{Process.Value};
    DWORD Error = ERROR_SUCCESS;
    {
        ResumeThreadGuard Resume;
        if (Wow64) {
            if (Tid == GetCurrentThreadId() || Wow64SuspendThread(Thread.Value) == DWORD(-1)) {
                Result["Error"] = "WOW64 thread suspension failed"; return Result;
            }
            Resume.Thread = Thread.Value;
            if (!Wow64GetThreadContext(Thread.Value, &Wow)) {
                Result["Error"] = QString("WOW64 context failed (%1)").arg(GetLastError()); return Result;
            }
        }
        Error = PssCaptureSnapshot(Process.Value,
            PSS_CAPTURE_VA_CLONE | PSS_CAPTURE_THREADS | PSS_CAPTURE_THREAD_CONTEXT, CONTEXT_FULL, &Snapshot.Value);
    } // 立即恢复线程；符号下载与栈回溯均使用克隆。
    if (Error != ERROR_SUCCESS) { Result["Error"] = QString("PSS capture failed (%1)").arg(Error); return Result; }
    PSS_VA_CLONE_INFORMATION Clone{};
    Error = PssQuerySnapshot(Snapshot.Value, PSS_QUERY_VA_CLONE_INFORMATION, &Clone, sizeof(Clone));
    if (Error) { Result["Error"] = QString("PSS clone query failed (%1)").arg(Error); return Result; }
    bool Found = Wow64 != FALSE;
    if (!Wow64 && PssWalkMarkerCreate(nullptr, &Snapshot.Marker) == ERROR_SUCCESS) {
        PSS_THREAD_ENTRY Entry{};
        while (PssWalkSnapshot(Snapshot.Value, PSS_WALK_THREADS, Snapshot.Marker, &Entry, sizeof(Entry)) == ERROR_SUCCESS) {
            if (Entry.ThreadId == Tid && Entry.ContextRecord && Entry.SizeOfContextRecord >= sizeof(CONTEXT)) {
                Native = *Entry.ContextRecord; Found = true; break;
            }
        }
    }
    if (!Found) { Result["Error"] = "Thread exited or its snapshot context is unavailable"; return Result; }
    std::lock_guard Lock(DbgHelpMutex());
    QString Cache = QDir(AegisRuntimeDirPath()).filePath("Data/SymbolCache"); QDir().mkpath(Cache);
    const auto Search = qEnvironmentVariable("AegisDiagnosticsSymbolPath", "srv*" + Cache + "*https://msdl.microsoft.com/download/symbols").toStdWString();
    HANDLE Session = Clone.VaCloneHandle;
    if (!SymInitializeW(Session, Search.c_str(), FALSE)) { Result["Error"] = "Stack symbol session failed"; return Result; }
    // 按快照地址加载模块。内存读取与回溯元数据均使用克隆。
    ThreadHandle Modules{CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, Pid)};
    MODULEENTRY32W Module{}; Module.dwSize = sizeof(Module);
    if (Modules.Value != INVALID_HANDLE_VALUE && Module32FirstW(Modules.Value, &Module)) do {
        SymLoadModuleExW(Session, nullptr, Module.szExePath, Module.szModule,
            reinterpret_cast<DWORD64>(Module.modBaseAddr), Module.modBaseSize, nullptr, 0);
    } while (!Cancel && Module32NextW(Modules.Value, &Module));
    STACKFRAME64 Frame{};
    Frame.AddrPC.Offset = Wow64 ? Wow.Eip : Native.Rip;
    Frame.AddrStack.Offset = Wow64 ? Wow.Esp : Native.Rsp;
    Frame.AddrFrame.Offset = Wow64 ? Wow.Ebp : Native.Rbp;
    Frame.AddrPC.Mode = Frame.AddrStack.Mode = Frame.AddrFrame.Mode = AddrModeFlat;
    QJsonArray Frames;
    DWORD64 PreviousPc = 0, PreviousStack = 0;
    for (unsigned Index = 0; Index < AegisDiagnostics::MaxFrames && !Cancel && Frame.AddrPC.Offset; ++Index) {
        if (!StackWalk64(Wow64 ? IMAGE_FILE_MACHINE_I386 : IMAGE_FILE_MACHINE_AMD64, Session, Thread.Value, &Frame,
            Wow64 ? static_cast<PVOID>(&Wow) : static_cast<PVOID>(&Native), ReadStackMemory,
            SymFunctionTableAccess64, SymGetModuleBase64, nullptr)) break;
        if (Frame.AddrPC.Offset == PreviousPc && Frame.AddrStack.Offset == PreviousStack) break;
        PreviousPc = Frame.AddrPC.Offset; PreviousStack = Frame.AddrStack.Offset;
        alignas(SYMBOL_INFOW) char Buffer[sizeof(SYMBOL_INFOW) + MAX_SYM_NAME * sizeof(WCHAR)]{};
        auto Symbol = reinterpret_cast<SYMBOL_INFOW*>(Buffer); Symbol->SizeOfStruct = sizeof(SYMBOL_INFOW); Symbol->MaxNameLen = MAX_SYM_NAME;
        DWORD64 Delta = 0; QString Name;
        if (SymFromAddrW(Session, Frame.AddrPC.Offset, &Delta, Symbol)) Name = QString::fromWCharArray(Symbol->Name) + "+" + DiagnosticsHex(Delta);
        IMAGEHLP_MODULEW64 Owner{}; Owner.SizeOfStruct = sizeof(Owner);
        SymGetModuleInfoW64(Session, Frame.AddrPC.Offset, &Owner);
        Frames.append(QJsonObject{{"Address", DiagnosticsHex(Frame.AddrPC.Offset)}, {"Stack", DiagnosticsHex(Frame.AddrStack.Offset)},
            {"Symbol", Name}, {"Module", QString::fromWCharArray(Owner.ModuleName)}});
    }
    SymCleanup(Session);
    Result["Frames"] = Frames; Result["Snapshot"] = "PSS VA clone";
    Result["Truncated"] = Frames.size() == AegisDiagnostics::MaxFrames;
    return Result;
}
}
