#pragma once

#include <windows.h>
#include <cstdio>
#include <cwchar>
#include <mutex>
#include <string>

// 显式 --vmxon 诊断日志绕过 ZZKEEP0004430000ZZ/ZZKEEP0004430001ZZ 输出队列。每条记录都会在返回前写入并刷新，
// 同时保留调用方的错误码。
namespace AegisNTDriverTrace {
// Independent of the file mutex and of disk I/O. A debugger can distinguish a
// returned ZZKEEP0004450000ZZ from a record blocked in ZZKEEP0004450001ZZ/ZZKEEP0004450002ZZ. Values are
// individually published best-effort observations, not a transactional record.
enum FastPhase : LONG {
  FastRecordEntered = 1,
  FastFileWriteEntered,
  FastFileWriteReturned,
  FastFileFlushEntered,
  FastFileFlushReturned,
  FastIoctlReturned,
  FastDeviceCloseEntered,
  FastDeviceCloseReturned,
  FastRecordFailed
};

struct FastTraceState {
  volatile LONG64 Sequence = 0;
  volatile LONG Phase = 0;
  volatile LONG StageHash = 0;
  volatile LONG Code = 0;
  volatile LONG Error = 0;
  volatile LONG Failures = 0;
};

inline FastTraceState &FastState() {
  static FastTraceState Value;
  return Value;
}

inline void Checkpoint(FastPhase Phase, DWORD Code = 0, DWORD Error = 0,
                       const char *Stage = nullptr) {
  auto &Trace = FastState();
  if (Stage) {
    DWORD Hash = 2166136261u;
    for (const unsigned char *At =
             reinterpret_cast<const unsigned char *>(Stage); *At; ++At)
      Hash = (Hash ^ *At) * 16777619u;
    InterlockedExchange(&Trace.StageHash, static_cast<LONG>(Hash));
  }
  InterlockedExchange(&Trace.Code, static_cast<LONG>(Code));
  InterlockedExchange(&Trace.Error, static_cast<LONG>(Error));
  InterlockedExchange(&Trace.Phase, Phase);
  InterlockedIncrement64(&Trace.Sequence);
}

struct LogState {
  std::mutex Mutex;
  HANDLE File = INVALID_HANDLE_VALUE;
  bool Enabled = false;
  DWORD Error = ERROR_SUCCESS;
  unsigned long long Sequence = 0;
  std::wstring Path;
  ~LogState() {
    if (File != INVALID_HANDLE_VALUE)
      CloseHandle(File);
  }
};

inline LogState &State() {
  static LogState Value;
  return Value;
}

inline bool WriteLocked(LogState &Log, const char *Stage, DWORD Code,
                        BOOL Result, DWORD Error, DWORD Bytes) {
  if (Log.File == INVALID_HANDLE_VALUE) {
    if (Log.Error == ERROR_SUCCESS)
      Log.Error = ERROR_INVALID_HANDLE;
    return false;
  }
  SYSTEMTIME Now{};
  GetSystemTime(&Now);
  char Line[768];
  const int Length = _snprintf_s(
      Line, sizeof(Line), _TRUNCATE,
      "%04u-%02u-%02uT%02u:%02u:%02u.%03uZ seq=%llu pid=%lu tid=%lu "
      "tick=%llu stage=%s code=0x%08lX result=%d win32=%lu bytes=%lu\r\n",
      Now.wYear, Now.wMonth, Now.wDay, Now.wHour, Now.wMinute, Now.wSecond,
      Now.wMilliseconds, ++Log.Sequence, GetCurrentProcessId(),
      GetCurrentThreadId(), GetTickCount64(), Stage, Code, Result, Error, Bytes);
  if (Length < 0) {
    Log.Error = ERROR_INVALID_DATA;
    return false;
  }
  DWORD Offset = 0;
  while (Offset < static_cast<DWORD>(Length)) {
    DWORD Written = 0;
    Checkpoint(FastFileWriteEntered, Code, Error, Stage);
    if (!WriteFile(Log.File, Line + Offset,
                   static_cast<DWORD>(Length) - Offset, &Written, nullptr)) {
      Log.Error = GetLastError();
      return false;
    }
    Checkpoint(FastFileWriteReturned, Code, Error, Stage);
    if (Written == 0) {
      Log.Error = ERROR_WRITE_FAULT;
      return false;
    }
    Offset += Written;
  }
  Checkpoint(FastFileFlushEntered, Code, Error, Stage);
  if (!FlushFileBuffers(Log.File)) {
    Log.Error = GetLastError();
    return false;
  }
  Checkpoint(FastFileFlushReturned, Code, Error, Stage);
  Log.Error = ERROR_SUCCESS;
  return true;
}

inline bool Record(const char *Stage, DWORD Code = 0, BOOL Result = TRUE,
                   DWORD Error = ERROR_SUCCESS, DWORD Bytes = 0) {
  const DWORD SavedError = GetLastError();
  auto &Log = State();
  bool Written = true;
  DWORD TraceError = ERROR_SUCCESS;
  if (Log.Enabled)
    Checkpoint(FastRecordEntered, Code, Error, Stage);
  {
    std::lock_guard<std::mutex> Lock(Log.Mutex);
    if (Log.Enabled) {
      Written = WriteLocked(Log, Stage, Code, Result, Error, Bytes);
      TraceError = Log.Error;
    }
  }
  if (!Written) {
    Checkpoint(FastRecordFailed, Code, TraceError, Stage);
    InterlockedIncrement(&FastState().Failures);
    // Report a broken file trace through a separate channel. Never replace the
    // driver's original error with this secondary diagnostic failure.
    char Message[256];
    _snprintf_s(Message, sizeof(Message), _TRUNCATE,
                "[AegisNT] VT trace failed stage=%s code=0x%08lX error=%lu\n",
                Stage ? Stage : "", Code, TraceError);
    OutputDebugStringA(Message);
  }
  SetLastError(SavedError);
  return Written;
}

inline bool Initialize(const wchar_t *ExplicitPath = nullptr) {
  const DWORD SavedError = GetLastError();
  auto &Log = State();
  bool Ready = false;
  {
    std::lock_guard<std::mutex> Lock(Log.Mutex);
    Log.Enabled = true;
    if (Log.File != INVALID_HANDLE_VALUE) {
      Ready = WriteLocked(Log, "trace.reinitialized", 0, TRUE, 0, 0);
    } else {
      if (ExplicitPath) {
        Log.Path = ExplicitPath;
      } else {
        // 本模块路径(EXE=exe / DLL=DLL 自身)，不用宿主进程 exe 路径：
        // 注入 explorer 后 ZZKEEP0004500000ZZ(ZZKEEP0004500001ZZ) 会指向 ZZKEEP0004500002ZZ
        HMODULE SelfModule = nullptr;
        std::wstring Executable(32768, L'\0');
        const DWORD Length =
            GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                   GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                               reinterpret_cast<LPCWSTR>(&Initialize),
                               &SelfModule)
                ? GetModuleFileNameW(SelfModule, Executable.data(),
                                     static_cast<DWORD>(Executable.size()))
                : 0;
        if (Length != 0 && Length < Executable.size()) {
          Executable.resize(Length);
          const auto Slash = Executable.find_last_of(L"\\/");
          std::wstring Directory = Executable.substr(0, Slash) + L"\\Data";
          bool DirectoryReady = CreateDirectoryW(Directory.c_str(), nullptr) ||
                                GetLastError() == ERROR_ALREADY_EXISTS;
          Directory += L"\\Operations";
          DirectoryReady = DirectoryReady &&
              (CreateDirectoryW(Directory.c_str(), nullptr) ||
               GetLastError() == ERROR_ALREADY_EXISTS);
          if (DirectoryReady) {
            SYSTEMTIME Now{};
            GetSystemTime(&Now);
            wchar_t Name[112];
            swprintf_s(Name,
                L"\\vt-startup-%04u%02u%02u-%02u%02u%02u-%03u-pid%lu.log",
                Now.wYear, Now.wMonth, Now.wDay, Now.wHour, Now.wMinute,
                Now.wSecond, Now.wMilliseconds, GetCurrentProcessId());
            Log.Path = Directory + Name;
          } else {
            Log.Error = GetLastError();
          }
        } else {
          Log.Error = Length == 0 ? GetLastError() : ERROR_INSUFFICIENT_BUFFER;
        }
      }
      if (!Log.Path.empty()) {
        Log.File = CreateFileW(Log.Path.c_str(), GENERIC_WRITE, FILE_SHARE_READ,
            nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_WRITE_THROUGH,
            nullptr);
        if (Log.File == INVALID_HANDLE_VALUE)
          Log.Error = GetLastError();
        else
          Ready = WriteLocked(Log, "trace.initialized", 0, TRUE, 0, 0);
      }
    }
  }
  SetLastError(SavedError);
  return Ready;
}

inline std::wstring Path() {
  const DWORD SavedError = GetLastError();
  auto &Log = State();
  std::wstring Value;
  {
    std::lock_guard<std::mutex> Lock(Log.Mutex);
    Value = Log.Path;
  }
  SetLastError(SavedError);
  return Value;
}

inline DWORD Error() {
  const DWORD SavedError = GetLastError();
  auto &Log = State();
  DWORD Value;
  {
    std::lock_guard<std::mutex> Lock(Log.Mutex);
    Value = Log.Error;
  }
  SetLastError(SavedError);
  return Value;
}
} // 命名空间 AegisNTDriverTrace
