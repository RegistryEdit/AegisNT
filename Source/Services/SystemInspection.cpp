#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <TlHelp32.h>
#include <Psapi.h>
#include <winternl.h>
#include <winioctl.h>
#include "SystemOperations.h"
#include <QTemporaryFile>
#include "FileOperationService.h"
#include <QCryptographicHash>
#include <QFile>
#include <QDir>
#include <QSaveFile>
#include <QElapsedTimer>
#include <QDateTime>
#include <QFileInfo>
#include <QJsonDocument>
#include <QMap>
#include <QSysInfo>
#include <QCoreApplication>
#include <vector>
#pragma comment(lib, "Psapi.lib")

namespace AegisNT {
namespace {
struct Handle {
    HANDLE Value;
    explicit Handle(HANDLE H = nullptr) : Value(H) {}
    ~Handle() { if (Value && Value != INVALID_HANDLE_VALUE) CloseHandle(Value); }
    explicit operator bool() const { return Value && Value != INVALID_HANDLE_VALUE; }
    Handle(const Handle &) = delete;
};
quint64 TimeValue(FILETIME T) { return (quint64(T.dwHighDateTime) << 32) | T.dwLowDateTime; }
QString Number(quint64 N) { return QString::number(N); }
LPCWSTR W(const QString &S) { return reinterpret_cast<LPCWSTR>(S.utf16()); }
QJsonObject Error(const QString &Key, DWORD E, const QString &Source) {
    return {{"key", Key}, {"error", static_cast<qint64>(E)}, {"source", Source}};
}
}
quint64 ProcessCreationTime(quint32 Pid) {
    Handle H(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, Pid)); FILETIME C{}, E{}, K{}, U{};
    return H && GetProcessTimes(H.Value, &C, &E, &K, &U) ? TimeValue(C) : 0;
}
namespace SystemDetail {
QJsonArray Diagnostics() {
    QJsonArray Rows;
    Rows.append(QJsonObject{{"key", "runtime"}, {"os", QSysInfo::prettyProductName()}, {"architecture", QSysInfo::currentCpuArchitecture()},
        {"qt", qVersion()}, {"executable", QCoreApplication::applicationFilePath()}, {"pid", qint64(GetCurrentProcessId())}});
    HANDLE Token = nullptr; TOKEN_ELEVATION Elevation{}; DWORD Size = 0;
    if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &Token)) {
        const bool Ok = GetTokenInformation(Token, TokenElevation, &Elevation, sizeof(Elevation), &Size) != FALSE;
        CloseHandle(Token); Rows.append(QJsonObject{{"key", "privilege"}, {"querySucceeded", Ok}, {"elevated", Ok && Elevation.TokenIsElevated != 0}});
    } else Rows.append(Error("privilege", GetLastError(), "OpenProcessToken"));
    QDir Directory(OperationLogDirectory()); const bool Created = Directory.mkpath(".");
    QTemporaryFile Probe(Directory.filePath(".write-probe-XXXXXX"));
    const bool Writable = Created && Probe.open() && Probe.write("probe") == 5 && Probe.flush();
    Rows.append(QJsonObject{{"key", "storage"}, {"path", Directory.absolutePath()}, {"writable", Writable}});
    const auto Modes = FileOperations().Describe({}, false); QJsonArray Capabilities;
    for (const auto &Mode : Modes.Modes) if (Mode.Id.startsWith("kernel."))
        Capabilities.append(QJsonObject{{"id", Mode.Id}, {"available", Mode.Available}, {"reason", Mode.UnavailableReason}});
    Rows.append(QJsonObject{{"key", "fileCapabilities"}, {"modes", Capabilities}, {"source", "Loaded driver capability query"}});
    return Rows;
}
QJsonArray KernelImages(OperationTask *Task) {
    struct Module { PVOID Section, Mapped, Base; ULONG Size, Flags; USHORT LoadOrder, InitOrder, LoadCount, NameOffset; UCHAR Path[256]; };
    struct List { ULONG Count; Module Items[1]; };
    using QueryType = NTSTATUS (NTAPI *)(SYSTEM_INFORMATION_CLASS, PVOID, ULONG, PULONG);
    const auto Query = reinterpret_cast<QueryType>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQuerySystemInformation"));
    if (!Query) return {Error("images", ERROR_PROC_NOT_FOUND, "SystemModuleInformation")};
    ULONG Needed = 0; std::vector<BYTE> Buffer(1 << 20); NTSTATUS Status = 0;
    for (int I = 0; I < 5; ++I) {
        if (Task && Task->IsCancelled()) return {};
        Status = Query(static_cast<SYSTEM_INFORMATION_CLASS>(11), Buffer.data(), ULONG(Buffer.size()), &Needed);
        if (Status >= 0 || Status != static_cast<NTSTATUS>(0xC0000004L) || Needed > (16u << 20)) break;
        Buffer.resize(qMax<size_t>(Needed, Buffer.size() * 2));
    }
    if (Status < 0) return {QJsonObject{{"key", "images"}, {"error", qint64(Status)}, {"source", "SystemModuleInformation"}}};
    const auto *Modules = reinterpret_cast<const List *>(Buffer.data());
    if (Modules->Count > (Buffer.size() - offsetof(List, Items)) / sizeof(Module)) return {Error("images", ERROR_INVALID_DATA, "module bounds")};
    QJsonArray Rows;
    for (ULONG I = 0; I < Modules->Count; ++I) {
        const auto &M = Modules->Items[I]; const auto Base = reinterpret_cast<quintptr>(M.Base);
        QJsonObject Row{{"key", Number(Base)}, {"base", Number(Base)}, {"size", qint64(M.Size)},
            {"path", QString::fromLocal8Bit(reinterpret_cast<const char *>(M.Path), int(strnlen(reinterpret_cast<const char *>(M.Path), 256)))}, {"source", "SystemModuleInformation"}};
        if (!Base) Row["error"] = "Kernel image address unavailable for current token";
        Rows.append(Row);
    }
    return Rows;
}
QJsonArray Processes(OperationTask *Task) {
    QJsonArray Rows; Handle Snapshot(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0));
    if (!Snapshot) return {Error("process-snapshot", GetLastError(), "Toolhelp")};
    PROCESSENTRY32W P{}; P.dwSize = sizeof(P);
    if (!Process32FirstW(Snapshot.Value, &P)) return {Error("process-first", GetLastError(), "Toolhelp")};
    do {
        if (Task && Task->IsCancelled()) break;
        QJsonObject Row{{"pid", qint64(P.th32ProcessID)}, {"parentPid", qint64(P.th32ParentProcessID)},
            {"name", QString::fromWCharArray(P.szExeFile)}, {"threads", qint64(P.cntThreads)}, {"source", "Toolhelp/Win32"}};
        Handle Process(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, P.th32ProcessID));
        FILETIME C{}, E{}, K{}, U{};
        if (Process && GetProcessTimes(Process.Value, &C, &E, &K, &U)) {
            Row["creationTime"] = Number(TimeValue(C)); Row["cpuKernel100ns"] = Number(TimeValue(K)); Row["cpuUser100ns"] = Number(TimeValue(U));
            Row["key"] = Number(P.th32ProcessID) + ":" + Number(TimeValue(C));
            WCHAR Path[32768]{}; DWORD Length = 32768;
            if (QueryFullProcessImageNameW(Process.Value, 0, Path, &Length)) Row["path"] = QString::fromWCharArray(Path, Length);
            PROCESS_MEMORY_COUNTERS_EX Memory{}; Memory.cb = sizeof(Memory);
            if (GetProcessMemoryInfo(Process.Value, reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&Memory), sizeof(Memory))) {
                Row["workingSet"] = Number(Memory.WorkingSetSize); Row["privateBytes"] = Number(Memory.PrivateUsage);
            }
            IO_COUNTERS Io{};
            if (GetProcessIoCounters(Process.Value, &Io)) { Row["readBytes"] = Number(Io.ReadTransferCount); Row["writeBytes"] = Number(Io.WriteTransferCount); }
            DWORD Count = 0; if (GetProcessHandleCount(Process.Value, &Count)) Row["handles"] = qint64(Count);
        } else {
            Row["identityError"] = qint64(GetLastError());
            // 缺少创建时间只是观察结果，不能作为可重复使用的标识。
            Row["key"] = Number(P.th32ProcessID) + ":unresolved:" + QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
        }
        Rows.append(Row);
    } while (Process32NextW(Snapshot.Value, &P));
    QMap<quint32, QJsonObject> ByPid;
    for (const auto &Item : Rows) ByPid.insert(static_cast<quint32>(Item.toObject().value("pid").toInteger()), Item.toObject());
    for (int I = 0; I < Rows.size(); ++I) {
        auto Row = Rows[I].toObject(); const auto Parent = ByPid.value(static_cast<quint32>(Row.value("parentPid").toInteger()));
        const auto ChildTime = Row.value("creationTime").toString().toULongLong(), ParentTime = Parent.value("creationTime").toString().toULongLong();
        if (ParentTime && ChildTime && ParentTime <= ChildTime) Row["parentKey"] = Parent.value("key");
        else Row["parentIdentity"] = "Unavailable or parent PID reused";
        Rows[I] = Row;
    }
    return Rows;
}
QJsonArray Threads(const QVariantMap &Parameters, OperationTask *Task) {
    bool Ok = false; const auto Filter = Parameters.value("pid", "0").toString().toUInt(&Ok, 0);
    if (!Ok) return {Error("threads", ERROR_INVALID_PARAMETER, "PID")};
    Handle Snapshot(CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0));
    if (!Snapshot) return {Error("threads", GetLastError(), "Toolhelp threads")};
    THREADENTRY32 T{}; T.dwSize = sizeof(T); QJsonArray Rows;
    if (!Thread32First(Snapshot.Value, &T)) return {Error("threads", GetLastError(), "Thread32First")};
    const auto Observed = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    do {
        if (Task && Task->IsCancelled()) break;
        if (Filter && T.th32OwnerProcessID != Filter) continue;
        QJsonObject R{{"tid", qint64(T.th32ThreadID)}, {"pid", qint64(T.th32OwnerProcessID)}, {"basePriority", int(T.tpBasePri)}, {"source", "Toolhelp/Win32 thread"}};
        Handle Thread(OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, T.th32ThreadID)); FILETIME C{}, E{}, K{}, U{};
        if (Thread && GetProcessIdOfThread(Thread.Value) == T.th32OwnerProcessID && GetThreadTimes(Thread.Value, &C, &E, &K, &U)) {
            R["creationTime"] = Number(TimeValue(C)); R["cpuKernel100ns"] = Number(TimeValue(K)); R["cpuUser100ns"] = Number(TimeValue(U));
            R["key"] = Number(T.th32ThreadID) + ":" + Number(TimeValue(C));
        } else { R["identityError"] = qint64(GetLastError()); R["key"] = Number(T.th32ThreadID) + ":unresolved:" + Observed; }
        Rows.append(R);
    } while (Thread32Next(Snapshot.Value, &T));
    return Rows;
}
QJsonArray Windows(OperationTask *Task) {
    struct Context { QJsonArray Rows; OperationTask *Task; } Ctx{{}, Task};
    EnumWindows([](HWND Window, LPARAM Param) -> BOOL {
        auto &C = *reinterpret_cast<struct Context *>(Param);
        if (C.Task && C.Task->IsCancelled()) return FALSE;
        DWORD Pid = 0; DWORD Tid = GetWindowThreadProcessId(Window, &Pid);
        WCHAR Title[4096]{}, Class[512]{};
        DWORD_PTR Ignored = 0;
        const bool Responding = SendMessageTimeoutW(Window, WM_GETTEXT, 4096, reinterpret_cast<LPARAM>(Title),
            SMTO_ABORTIFHUNG | SMTO_BLOCK, 100, &Ignored) != 0;
        GetClassNameW(Window, Class, 512); RECT R{}; GetWindowRect(Window, &R);
        const quint64 Created = ProcessCreationTime(Pid);
        C.Rows.append(QJsonObject{{"key", QString::number(reinterpret_cast<quintptr>(Window), 16) + ":" + Number(Created)},
            {"hwnd", QString::number(reinterpret_cast<quintptr>(Window), 16)}, {"pid", qint64(Pid)}, {"tid", qint64(Tid)},
            {"creationTime", Number(Created)}, {"title", QString::fromWCharArray(Title)}, {"class", QString::fromWCharArray(Class)},
            {"visible", IsWindowVisible(Window) != FALSE}, {"responding", Responding}, {"source", "EnumWindows"},
            {"x", int(R.left)}, {"y", int(R.top)}, {"width", int(R.right-R.left)}, {"height", int(R.bottom-R.top)}});
        return TRUE;
    }, reinterpret_cast<LPARAM>(&Ctx));
    return Ctx.Rows;
}
QJsonArray Handles(const QVariantMap &Parameters, OperationTask *Task) {
    struct Entry { PVOID Object; ULONG_PTR Pid, Value; ULONG Access; USHORT Trace, Type; ULONG Attributes, Reserved; };
    struct Table { ULONG_PTR Count, Reserved; Entry Items[1]; };
    using QueryType = NTSTATUS (NTAPI *)(SYSTEM_INFORMATION_CLASS, PVOID, ULONG, PULONG);
    const auto Query = reinterpret_cast<QueryType>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQuerySystemInformation"));
    if (!Query) return {Error("handles", ERROR_PROC_NOT_FOUND, "NtQuerySystemInformation")};
    ULONG Needed = 0; std::vector<BYTE> Bytes(1 << 20); NTSTATUS Status = 0;
    for (int Retry = 0; Retry < 8; ++Retry) {
        Status = Query(static_cast<SYSTEM_INFORMATION_CLASS>(64), Bytes.data(), static_cast<ULONG>(Bytes.size()), &Needed);
        if (Status >= 0) break;
        if (Status != static_cast<NTSTATUS>(0xC0000004L) || Needed > (128u << 20)) break;
        Bytes.resize(qMax<size_t>(Needed + (1 << 20), Bytes.size() * 2));
    }
    if (Status < 0) return {QJsonObject{{"key", "handles"}, {"error", qint64(Status)}, {"source", "SystemExtendedHandleInformation"}}};
    auto *List = reinterpret_cast<const Table *>(Bytes.data());
    const size_t Capacity = (Bytes.size() - offsetof(Table, Items)) / sizeof(Entry);
    if (List->Count > Capacity) return {Error("handles", ERROR_INVALID_DATA, "handle bounds")};
    bool ValidPid = false; const quint64 FilterPid = Parameters.value("pid", "0").toString().toULongLong(&ValidPid, 0);
    if (!ValidPid || FilterPid > MAXDWORD) return {Error("handles", ERROR_INVALID_PARAMETER, "PID")};
    const auto Search = Parameters.value("search").toString();
    QJsonArray Rows; QElapsedTimer Deadline; Deadline.start();
    for (size_t I = 0; I < List->Count; ++I) {
        if ((Task && Task->IsCancelled()) || Rows.size() >= 50000 || Deadline.elapsed() > 30000) {
            Rows.append(Error("truncated", ERROR_MORE_DATA, "Handle enumeration limit/cancellation")); break;
        }
        const auto &E = List->Items[I]; if (FilterPid && E.Pid != FilterPid) continue;
        if (E.Pid > MAXDWORD) continue;
        QJsonObject Row{{"key", Number(E.Pid) + ":" + Number(E.Value) + ":" + Number(reinterpret_cast<quintptr>(E.Object))},
            {"pid", qint64(E.Pid)}, {"handle", Number(E.Value)}, {"object", Number(reinterpret_cast<quintptr>(E.Object))},
            {"typeIndex", int(E.Type)}, {"access", qint64(E.Access)}, {"source", "SystemExtendedHandleInformation"}};
        Handle P(OpenProcess(PROCESS_DUP_HANDLE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, static_cast<DWORD>(E.Pid)));
        FILETIME C{}, Exit{}, K{}, U{};
        if (P && GetProcessTimes(P.Value, &C, &Exit, &K, &U)) Row["creationTime"] = Number(TimeValue(C));
        Row["key"] = Row.value("key").toString() + ":" + Row.value("creationTime").toString("unresolved");
        HANDLE Copy = nullptr;
        if (P && DuplicateHandle(P.Value, reinterpret_cast<HANDLE>(E.Value), GetCurrentProcess(), &Copy, 0, FALSE, DUPLICATE_SAME_ACCESS)) {
            Handle H(Copy);
            if (GetFileType(H.Value) == FILE_TYPE_DISK) {
                BY_HANDLE_FILE_INFORMATION Info{};
                if (GetFileInformationByHandle(H.Value, &Info)) {
                    Row["fileId"] = Number((quint64(Info.nFileIndexHigh) << 32) | Info.nFileIndexLow);
                    Row["volume"] = Number(Info.dwVolumeSerialNumber);
                }
                WCHAR Name[32768]{};
                DWORD N = GetFinalPathNameByHandleW(H.Value, Name, 32768, FILE_NAME_OPENED);
                if (N && N < 32768) Row["name"] = QString::fromWCharArray(Name, N);
            }
        } else Row["queryError"] = qint64(GetLastError());
        if (Search.isEmpty() || QString::fromUtf8(QJsonDocument(Row).toJson(QJsonDocument::Compact)).contains(Search, Qt::CaseInsensitive)) Rows.append(Row);
    }
    return Rows;
}
OperationItemResult ExportDiskRange(const OperationSelection &S, OperationTask &Task) {
    OperationItemResult R; R.Target = S.Parameters.value("path").toString(); R.Method = "disk.range"; R.Stage = "Validate"; R.State = "Failed";
    bool O = false, L = false;
    const quint64 Offset = S.Parameters.value("offset").toString().toULongLong(&O, 0);
    const quint64 Length = S.Parameters.value("length").toString().toULongLong(&L, 0);
    const QString Destination = S.Parameters.value("output").toString();
    if (!O || !L || !Length || Length > (1ull << 30) || Offset > (quint64(LLONG_MAX) - Length) || Destination.isEmpty() || QFileInfo::exists(Destination)) {
        R.Detail = "Invalid range or output already exists"; return R;
    }
    const QString Source = R.Target.startsWith("\\\\.\\") ? R.Target : FileLongPath(R.Target);
    Handle H(CreateFileW(W(Source), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr));
    if (!H) { R.Win32Error = GetLastError(); R.Detail = "Cannot open source"; return R; }
    if (Source.startsWith("\\\\.\\")) {
        DISK_GEOMETRY Geometry{}; DWORD Returned = 0;
        if (!DeviceIoControl(H.Value, IOCTL_DISK_GET_DRIVE_GEOMETRY, nullptr, 0, &Geometry, sizeof(Geometry), &Returned, nullptr) ||
            !Geometry.BytesPerSector || Offset % Geometry.BytesPerSector || Length % Geometry.BytesPerSector) {
            R.Detail = "Raw disk range must be aligned to the reported sector size"; return R;
        }
        R.Data["sectorSize"] = qint64(Geometry.BytesPerSector);
    }
    LARGE_INTEGER Position; Position.QuadPart = static_cast<LONGLONG>(Offset);
    if (!SetFilePointerEx(H.Value, Position, nullptr, FILE_BEGIN)) { R.Win32Error = GetLastError(); R.Detail = "Seek failed"; return R; }
    QTemporaryFile Out(QFileInfo(Destination).absolutePath() + "/.aegis-range-XXXXXX");
    if (!Out.open()) { R.Detail = Out.errorString(); return R; }
    QCryptographicHash Hash(QCryptographicHash::Sha256); QByteArray Buffer(1024 * 1024, 0);
    QFile Baseline(S.Parameters.value("baseline").toString()); bool Compare = !Baseline.fileName().isEmpty();
    if (Compare && (!Baseline.open(QIODevice::ReadOnly) || Baseline.size() != static_cast<qint64>(Length))) { R.Detail = "Baseline length must match range length"; return R; }
    quint64 Read = 0, Differences = 0; QJsonArray Examples; Task.SetTotal(static_cast<int>((Length + Buffer.size()-1)/Buffer.size()));
    while (Read < Length && !Task.IsCancelled()) {
        DWORD Got = 0, Count = static_cast<DWORD>(qMin<quint64>(Buffer.size(), Length - Read));
        if (!ReadFile(H.Value, Buffer.data(), Count, &Got, nullptr) || Got != Count) { R.Win32Error = GetLastError(); R.Detail = "Short or failed read"; return R; }
        if (Out.write(Buffer.constData(), Got) != Got) { R.Detail = Out.errorString(); return R; }
        Hash.addData(QByteArrayView(Buffer.constData(), Got));
        if (Compare) {
            const auto Before = Baseline.read(Got); if (Before.size() != Got) { R.Detail = "Baseline read failed"; return R; }
            for (DWORD I = 0; I < Got; ++I) if (Before[I] != Buffer[I]) { ++Differences; if (Examples.size() < 256) Examples.append(Number(Offset + Read + I)); }
        }
        Read += Got; Task.SetCurrent(QString("%1 / %2 bytes").arg(Read).arg(Length));
    }
    if (Task.IsCancelled()) { R.State = "Cancelled"; R.Detail = "Partial output discarded"; return R; }
    if (!Out.flush()) { R.Detail = Out.errorString(); return R; }
    if (!Out.rename(Destination)) {
        R.Detail = "Cannot publish range output without replacing an existing file: " + Out.errorString(); return R;
    }
    Out.setAutoRemove(false);
    R.Data["sha256"] = QString::fromLatin1(Hash.result().toHex()); R.Data["offset"] = Number(Offset); R.Data["length"] = Number(Length);
    if (Compare) { R.Data["differentBytes"] = Number(Differences); R.Data["firstDifferenceOffsets"] = Examples; }
    R.FinalPath = Destination; R.State = "Exported"; R.Succeeded = true; return R;
}
QJsonArray MemoryRegions(const QVariantMap &Parameters, OperationTask *Task) {
    bool Ok = false; const auto Pid = Parameters.value("pid").toString().toUInt(&Ok, 0);
    if (!Ok || !Pid) return {Error("memory", ERROR_INVALID_PARAMETER, "PID")};
    Handle Process(OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, Pid));
    if (!Process) return {Error("memory", GetLastError(), "OpenProcess")};
    FILETIME Created{}, E{}, K{}, U{};
    if (!GetProcessTimes(Process.Value, &Created, &E, &K, &U)) return {Error("memory", GetLastError(), "Process identity")};
    QJsonArray Rows; quintptr Address = 0; MEMORY_BASIC_INFORMATION M{};
    while (VirtualQueryEx(Process.Value, reinterpret_cast<PVOID>(Address), &M, sizeof(M)) == sizeof(M)) {
        if (Task && Task->IsCancelled()) break;
        Rows.append(QJsonObject{{"key", Number(Pid) + ":" + Number(TimeValue(Created)) + ":" + Number(reinterpret_cast<quintptr>(M.BaseAddress))},
            {"base", Number(reinterpret_cast<quintptr>(M.BaseAddress))}, {"allocationBase", Number(reinterpret_cast<quintptr>(M.AllocationBase))},
            {"bytes", Number(M.RegionSize)}, {"state", qint64(M.State)}, {"protection", qint64(M.Protect)}, {"type", qint64(M.Type)}, {"source", "VirtualQueryEx"}});
        const quintptr Next = reinterpret_cast<quintptr>(M.BaseAddress) + M.RegionSize;
        if (Next <= Address) break; Address = Next;
        if (Rows.size() >= 100000) { Rows.append(Error("limit", ERROR_MORE_DATA, "Memory region limit")); break; }
    }
    return Rows;
}
}
}
