#pragma once

#include <windows.h>
#include <winternl.h>
#include <algorithm>
#include <cwctype>
#include <mutex>
#include <string>
#include <vector>
#include "DriverStageLog.h"
#include "../Drivers/Ring0Core/Include/Protocol/VtLifecycle.h"

#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "ntdll.lib")

// Shared by both client adapters and the ZZKEEP0004320000ZZ path.  The short open lock also
// covers older ZZKEEP0004330000ZZ call sites which open the global device outside ZZKEEP0004330001ZZ.
inline std::mutex G_DeviceMutex;
inline std::mutex G_DeviceOpenMutex;
inline HANDLE G_DeviceHandle = INVALID_HANDLE_VALUE;
inline bool G_CoreDeviceDraining = false; // Protected by G_DeviceOpenMutex.

namespace AegisNTCoreLifecycle {

enum class Action { Stop, Delete, StopAndDelete };

struct Result {
    bool Handled = true;
    bool Success = false;
    bool IsCore = false;
    DWORD Error = ERROR_SUCCESS;
    DWORD State = 0;
    LONG NtStatus = 0;
    unsigned long long Generation = 0;
};

inline bool SameText(const std::wstring &Left, const std::wstring &Right) {
    return !Left.empty() && !Right.empty() && _wcsicmp(Left.c_str(), Right.c_str()) == 0;
}

inline bool KnownName(const std::wstring &Name) {
    return SameText(Name, L"Ring0Core") || SameText(Name, L"AegisCore");
}

inline std::wstring FileName(const std::wstring &Path) {
    const auto Slash = Path.find_last_of(L"\\/");
    return Slash == std::wstring::npos ? Path : Path.substr(Slash + 1);
}

template<size_t Count>
inline std::wstring WireText(const uint16_t (&Text)[Count]) {
    const auto End = std::find(Text, Text + Count, uint16_t{0});
    if (End == Text + Count) return {};
    return std::wstring(Text, End);
}

inline bool ValidSnapshot(const VT_LIFECYCLE_OUTPUT &Value) {
    return Value.Size == sizeof(Value) && Value.Version == VT_LIFECYCLE_VERSION &&
        Value.ConfiguredCpuCount <= VT_LIFECYCLE_MAX_CPUS &&
        !WireText(Value.SelfServiceName).empty();
}

inline bool Ready(const VT_LIFECYCLE_OUTPUT &Value) {
    return ValidSnapshot(Value) && Value.OperationStatus >= 0 &&
        Value.State == VT_LIFECYCLE_PREPARED && Value.Generation != 0 &&
        (Value.Flags & (VT_LIFECYCLE_FLAG_READY | VT_LIFECYCLE_FLAG_CALLER_OWNER)) ==
            (VT_LIFECYCLE_FLAG_READY | VT_LIFECYCLE_FLAG_CALLER_OWNER) &&
        Value.ActiveCpuCount == 0 && Value.OwnedCpuCount == 0 &&
        Value.UnackedCpuCount == 0 && Value.HookCount == 0 &&
        Value.AdmittedIoctlCount == 0;
}

inline bool ExplicitStopRejection(DWORD Error) {
    // A transport timeout is ambiguous even when a subsequent status happens
    // to say RUNNING. Never release another in-flight stop's preparation.
    return Error == ERROR_ACCESS_DENIED || Error == ERROR_INVALID_SERVICE_CONTROL ||
        Error == ERROR_SERVICE_CANNOT_ACCEPT_CTRL ||
        Error == ERROR_DEPENDENT_SERVICES_RUNNING;
}

struct NativeApi {
    bool CorePreparation = false;
    bool Initialize() { return AegisNTDriverTrace::Initialize(); }
    DWORD LogError() { return AegisNTDriverTrace::Error(); }
    DWORD Error() { return ::GetLastError(); }
    DWORD NtError(LONG Status) { return ::RtlNtStatusToDosError(Status); }
    ULONGLONG Now() { return ::GetTickCount64(); }
    void Pause() { ::Sleep(50); }
    void Trace(const char *Stage, BOOL Ok = TRUE, DWORD Error = 0, DWORD State = 0) {
        AegisNTDriverTrace::Record(Stage, IOCTL_VT_LIFECYCLE, Ok, Error, State);
    }
    SC_HANDLE OpenManager() {
        return ::OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    }
    SC_HANDLE OpenService(SC_HANDLE Manager, const wchar_t *Name, DWORD Access) {
        return ::OpenServiceW(Manager, Name, Access);
    }
    void CloseService(SC_HANDLE Handle) { ::CloseServiceHandle(Handle); }
    bool Status(SC_HANDLE Handle, SERVICE_STATUS_PROCESS &Value) {
        DWORD Bytes = 0;
        Value = {};
        return ::QueryServiceStatusEx(Handle, SC_STATUS_PROCESS_INFO,
            reinterpret_cast<LPBYTE>(&Value), sizeof(Value), &Bytes) != FALSE;
    }
    bool ImagePath(SC_HANDLE Manager, const wchar_t *Name, std::wstring &Path) {
        SC_HANDLE Service = OpenService(Manager, Name, SERVICE_QUERY_CONFIG);
        if (!Service) return false;
        DWORD Bytes = 0;
        ::QueryServiceConfigW(Service, nullptr, 0, &Bytes);
        std::vector<BYTE> Buffer(Bytes);
        auto *Config = reinterpret_cast<QUERY_SERVICE_CONFIGW *>(Buffer.data());
        const BOOL Ok = Bytes && ::QueryServiceConfigW(Service, Config, Bytes, &Bytes);
        const DWORD SavedError = Ok ? 0 : Error();
        if (Ok && Config->lpBinaryPathName) Path = Config->lpBinaryPathName;
        CloseService(Service);
        ::SetLastError(SavedError);
        return Ok != FALSE;
    }
    static std::wstring NormalizeImage(std::wstring Path) {
        const auto First = Path.find_first_not_of(L" \t");
        if (First == std::wstring::npos) return {};
        Path.erase(0, First);
        if (Path.front() == L'"') {
            const auto End = Path.find(L'"', 1);
            if (End == std::wstring::npos) return {};
            Path = Path.substr(1, End - 1);
        } else {
            const auto Last = Path.find_last_not_of(L" \t");
            Path.resize(Last + 1);
        }
        wchar_t Expanded[32768]{};
        const DWORD ExpandedSize = ::ExpandEnvironmentStringsW(Path.c_str(), Expanded, 32768);
        if (ExpandedSize && ExpandedSize <= 32768) Path = Expanded;
        std::replace(Path.begin(), Path.end(), L'/', L'\\');
        if (Path.rfind(L"\\??\\", 0) == 0 || Path.rfind(L"\\\\?\\", 0) == 0)
            Path.erase(0, 4);
        wchar_t Windows[MAX_PATH]{};
        if (::GetWindowsDirectoryW(Windows, MAX_PATH)) {
            if (_wcsnicmp(Path.c_str(), L"\\SystemRoot\\", 12) == 0)
                Path = std::wstring(Windows) + Path.substr(11);
            else if (_wcsnicmp(Path.c_str(), L"System32\\", 9) == 0)
                Path = std::wstring(Windows) + L"\\" + Path;
        }
        if (_wcsnicmp(Path.c_str(), L"\\Device\\", 8) == 0) {
            for (wchar_t Drive = L'A'; Drive <= L'Z'; ++Drive) {
                wchar_t Dos[] = {Drive, L':', 0};
                wchar_t Device[32768]{};
                if (!::QueryDosDeviceW(Dos, Device, 32768)) continue;
                const size_t Length = wcslen(Device);
                if (_wcsnicmp(Path.c_str(), Device, Length) == 0 &&
                    Path.size() > Length && Path[Length] == L'\\') {
                    Path = std::wstring(Dos) + Path.substr(Length);
                    break;
                }
            }
        }
        if (Path.size() > 2 && Path[1] == L':') {
            wchar_t Full[32768]{};
            const DWORD Length = ::GetFullPathNameW(Path.c_str(), 32768, Full, nullptr);
            if (Length && Length < 32768) Path = Full;
        }
        return Path;
    }
    bool SameImage(const std::wstring &Left, const std::wstring &Right) {
        const std::wstring A = NormalizeImage(Left), B = NormalizeImage(Right);
        if (SameText(A, B)) return true;
        if (A.empty() || B.empty()) return false;
        const HANDLE One = ::CreateFileW(A.c_str(), FILE_READ_ATTRIBUTES,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
            OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        const HANDLE Two = ::CreateFileW(B.c_str(), FILE_READ_ATTRIBUTES,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
            OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        BY_HANDLE_FILE_INFORMATION InfoA{}, InfoB{};
        const bool Equal = One != INVALID_HANDLE_VALUE && Two != INVALID_HANDLE_VALUE &&
            ::GetFileInformationByHandle(One, &InfoA) &&
            ::GetFileInformationByHandle(Two, &InfoB) &&
            InfoA.dwVolumeSerialNumber == InfoB.dwVolumeSerialNumber &&
            InfoA.nFileIndexHigh == InfoB.nFileIndexHigh &&
            InfoA.nFileIndexLow == InfoB.nFileIndexLow;
        if (One != INVALID_HANDLE_VALUE) ::CloseHandle(One);
        if (Two != INVALID_HANDLE_VALUE) ::CloseHandle(Two);
        return Equal;
    }
    bool BeginCoreStop() {
        std::lock_guard<std::mutex> Lock(G_DeviceOpenMutex);
        G_CoreDeviceDraining = true;
        CorePreparation = true;
        if (G_DeviceHandle != INVALID_HANDLE_VALUE) {
            Trace("unload.legacy-device-close.begin");
            const BOOL Closed = ::CloseHandle(G_DeviceHandle);
            const DWORD CloseError = Closed ? 0 : Error();
            Trace("unload.legacy-device-close.return", Closed, CloseError);
            if (!Closed) {
                G_CoreDeviceDraining = false;
                CorePreparation = false;
                ::SetLastError(CloseError);
                return false;
            }
            G_DeviceHandle = INVALID_HANDLE_VALUE;
        }
        return true;
    }
    void EndCoreStop() {
        std::lock_guard<std::mutex> Lock(G_DeviceOpenMutex);
        G_CoreDeviceDraining = false;
        CorePreparation = false;
    }
    DWORD Exchange(ULONG Operation, unsigned long long Generation, VT_LIFECYCLE_OUTPUT &Output) {
        Output = {};
        Trace("unload.device-open.begin", TRUE, 0, Operation);
        HANDLE Device = ::CreateFileW(L"\\\\.\\AegisCore", GENERIC_READ | GENERIC_WRITE,
            FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL, nullptr);
        DWORD SavedError = Device == INVALID_HANDLE_VALUE ? Error() : 0;
        Trace("unload.device-open.return", Device != INVALID_HANDLE_VALUE, SavedError, Operation);
        if (Device == INVALID_HANDLE_VALUE) return SavedError;
        VT_LIFECYCLE_INPUT Input{};
        Input.Size = sizeof(Input);
        Input.Version = VT_LIFECYCLE_VERSION;
        Input.Operation = Operation;
        Input.Generation = Generation;
        DWORD Bytes = 0;
        if (!AegisNTDriverTrace::Record("unload.lifecycle.ioctl.begin",
                IOCTL_VT_LIFECYCLE, TRUE, 0, Operation)) {
            SavedError = AegisNTDriverTrace::Error();
            ::CloseHandle(Device);
            return SavedError ? SavedError : ERROR_WRITE_FAULT;
        }
        const BOOL Ok = ::DeviceIoControl(Device, IOCTL_VT_LIFECYCLE,
            &Input, sizeof(Input), &Output, sizeof(Output), &Bytes, nullptr);
        SavedError = Ok ? 0 : Error();
        Trace("unload.lifecycle.ioctl.return", Ok, SavedError, Operation);
        Trace("unload.device-close.begin", TRUE, 0, Operation);
        const BOOL Closed = ::CloseHandle(Device);
        const DWORD CloseError = Closed ? 0 : Error();
        Trace("unload.device-close.return", Closed, CloseError, Operation);
        if (!SavedError && !Closed) SavedError = CloseError;
        if (!SavedError && (Bytes != sizeof(Output) || !ValidSnapshot(Output)))
            SavedError = ERROR_REVISION_MISMATCH;
        return SavedError;
    }
    bool Stop(SC_HANDLE Service) {
        if (CorePreparation &&
            !AegisNTDriverTrace::Record("unload.scm-stop.dispatch", IOCTL_VT_LIFECYCLE)) {
            ::SetLastError(AegisNTDriverTrace::Error());
            return false;
        }
        SERVICE_STATUS Value{};
        return ::ControlService(Service, SERVICE_CONTROL_STOP, &Value) != FALSE;
    }
    bool Delete(SC_HANDLE Service) { return ::DeleteService(Service) != FALSE; }
};

template<typename Api> struct ServiceGuard {
    Api &Calls;
    SC_HANDLE Handle;
    ~ServiceGuard() { if (Handle) Calls.CloseService(Handle); }
    void Reset(SC_HANDLE Next) {
        if (Handle) Calls.CloseService(Handle);
        Handle = Next;
    }
};

template<typename Api> struct GateGuard {
    Api &Calls;
    bool Held = false;
    ~GateGuard() { if (Held) Calls.EndCoreStop(); }
};

// The production flow is also instantiated with an offline ZZKEEP0004370000ZZ fixture. All
// ZZKEEP0004380000ZZ handles are closed by Exchange before this code can reach Stop().
template<typename Api>
Result RunWithApi(Api &Calls, const wchar_t *ServiceName, Action Operation,
                  bool CoreOnly = false, DWORD TimeoutMs = 10000) {
    Result Out;
    const std::wstring Name = ServiceName ? ServiceName : L"";
    Out.IsCore = KnownName(Name);
    Out.Handled = !CoreOnly || Out.IsCore;
    const bool Logging = Calls.Initialize();
    Calls.Trace("unload.begin");
    const auto Fail = [&](DWORD Error) {
        Out.Error = Error ? Error : ERROR_GEN_FAILURE;
        Calls.Trace("unload.failed", FALSE, Out.Error, Out.State);
        return Out;
    };
    if (Name.empty() || Name.size() > 256 || Name.find_first_of(L"\\/") != std::wstring::npos)
        return Fail(ERROR_INVALID_NAME);
    ServiceGuard<Api> Manager{Calls, Calls.OpenManager()};
    if (!Manager.Handle) return Fail(Calls.Error());
    const DWORD Access = SERVICE_QUERY_STATUS |
        (Operation == Action::Delete ? 0 : SERVICE_STOP) |
        (Operation == Action::Stop ? 0 : DELETE);
    ServiceGuard<Api> Service{Calls, Calls.OpenService(Manager.Handle, Name.c_str(), Access)};
    if (!Service.Handle) {
        const DWORD Error = Calls.Error();
        if (Error == ERROR_SERVICE_DOES_NOT_EXIST && Operation == Action::StopAndDelete) {
            Out.Success = true;
            return Out;
        }
        return Fail(Error);
    }
    SERVICE_STATUS_PROCESS Status{};
    if (!Calls.Status(Service.Handle, Status)) return Fail(Calls.Error());
    Out.State = Status.dwCurrentState;
    const bool IsDriver = (Status.dwServiceType & SERVICE_DRIVER) != 0;
    std::wstring Image;
    if (IsDriver || Out.IsCore) {
        Calls.ImagePath(Manager.Handle, Name.c_str(), Image);
        const std::wstring Base = FileName(NativeApi::NormalizeImage(Image));
        Out.IsCore = Out.IsCore || SameText(Base, L"Ring0Core.sys") || SameText(Base, L"AegisCore.sys");
    }
    VT_LIFECYCLE_OUTPUT Query{};
    DWORD QueryError = ERROR_SUCCESS;
    if ((IsDriver || Out.IsCore) && Out.State != SERVICE_STOPPED && Out.State != SERVICE_STOP_PENDING) {
        QueryError = Calls.Exchange(VT_LIFECYCLE_QUERY, 0, Query);
        if (!QueryError && !ValidSnapshot(Query)) QueryError = ERROR_REVISION_MISMATCH;
        if (!QueryError) {
            Out.IsCore = Out.IsCore || SameText(Name, WireText(Query.SelfServiceName)) ||
                SameText(Name, FileName(WireText(Query.SelfRegistryPath))) ||
                Calls.SameImage(Image, WireText(Query.SelfImagePath));
        }
    }
    Out.Handled = !CoreOnly || Out.IsCore;
    if (!Out.Handled) return Out;

    if (Out.IsCore && Operation == Action::Delete && Out.State != SERVICE_STOPPED) {
        SC_HANDLE StopHandle = Calls.OpenService(Manager.Handle, Name.c_str(),
            SERVICE_QUERY_STATUS | SERVICE_STOP | DELETE);
        if (!StopHandle) return Fail(Calls.Error());
        Service.Reset(StopHandle);
    }

    GateGuard<Api> Gate{Calls};
    if (Out.IsCore && Out.State != SERVICE_STOPPED && Out.State != SERVICE_STOP_PENDING) {
        if (!Logging) return Fail(Calls.LogError());
        if (QueryError) return Fail(QueryError);
        if (!Calls.BeginCoreStop()) return Fail(Calls.Error());
        Gate.Held = true;
        VT_LIFECYCLE_OUTPUT Prepared{};
        const DWORD PrepareError = Calls.Exchange(VT_LIFECYCLE_PREPARE, 0, Prepared);
        Out.NtStatus = Prepared.OperationStatus;
        Out.Generation = Prepared.Generation;
        Calls.Trace("unload.prepare.checked", !PrepareError && Ready(Prepared), PrepareError, Prepared.State);
        if (PrepareError) return Fail(PrepareError);
        if (Prepared.OperationStatus < 0) return Fail(Calls.NtError(Prepared.OperationStatus));
        if (!Ready(Prepared) || !SameText(WireText(Query.SelfServiceName), WireText(Prepared.SelfServiceName)))
            return Fail(ERROR_BUSY);
    }

    const bool MustStop = Operation != Action::Delete || Out.IsCore;
    if (MustStop && Out.State != SERVICE_STOPPED) {
        if (Out.State != SERVICE_STOP_PENDING) {
            Calls.Trace("unload.scm-stop.begin");
            const bool Stopped = Calls.Stop(Service.Handle);
            const DWORD StopError = Stopped ? 0 : Calls.Error();
            Calls.Trace("unload.scm-stop.return", Stopped, StopError);
            if (!Stopped && StopError != ERROR_SERVICE_NOT_ACTIVE) {
                SERVICE_STATUS_PROCESS Current{};
                if (Gate.Held && ExplicitStopRejection(StopError) &&
                    Calls.Status(Service.Handle, Current) && Current.dwCurrentState == SERVICE_RUNNING) {
                    VT_LIFECYCLE_OUTPUT Cancelled{};
                    const DWORD CancelError = Calls.Exchange(VT_LIFECYCLE_CANCEL, Out.Generation, Cancelled);
                    Calls.Trace("unload.cancel.after-rejected-stop", !CancelError && Cancelled.OperationStatus >= 0,
                        CancelError ? CancelError : Calls.NtError(Cancelled.OperationStatus));
                }
                return Fail(StopError);
            }
        }
        const ULONGLONG Started = Calls.Now();
        do {
            if (!Calls.Status(Service.Handle, Status)) return Fail(Calls.Error());
            Out.State = Status.dwCurrentState;
            if (Out.State == SERVICE_STOPPED) break;
            if (Calls.Now() - Started >= TimeoutMs) return Fail(ERROR_TIMEOUT);
            Calls.Pause();
        } while (true);
    }
    if (Operation != Action::Stop) {
        Calls.Trace("unload.scm-delete.begin");
        const bool Deleted = Calls.Delete(Service.Handle);
        const DWORD DeleteError = Deleted ? 0 : Calls.Error();
        Calls.Trace("unload.scm-delete.return", Deleted, DeleteError, Out.State);
        if (!Deleted && DeleteError != ERROR_SERVICE_MARKED_FOR_DELETE) return Fail(DeleteError);
    }
    Out.Success = true;
    Calls.Trace("unload.complete", TRUE, 0, Out.State);
    return Out;
}

inline Result RunLocked(const std::unique_lock<std::mutex> &DeviceLock,
                        const wchar_t *ServiceName, Action Operation,
                        bool CoreOnly = false, DWORD TimeoutMs = 10000) {
    if (!DeviceLock.owns_lock() || DeviceLock.mutex() != &G_DeviceMutex) {
        Result Out;
        Out.Error = ERROR_INVALID_PARAMETER;
        ::SetLastError(Out.Error);
        return Out;
    }
    NativeApi Calls;
    Result Out = RunWithApi(Calls, ServiceName, Operation, CoreOnly, TimeoutMs);
    ::SetLastError(Out.Error);
    return Out;
}

inline Result Run(const wchar_t *ServiceName, Action Operation,
                  bool CoreOnly = false, DWORD TimeoutMs = 10000) {
    std::unique_lock<std::mutex> Lock(G_DeviceMutex);
    return RunLocked(Lock, ServiceName, Operation, CoreOnly, TimeoutMs);
}

} // namespace AegisNTCoreLifecycle
