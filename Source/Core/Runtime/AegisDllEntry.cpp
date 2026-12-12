// ZZKEEP0003430000ZZ DLL 形态入口：被注入器加载进宿主进程（如 explorer.exe）时使用。
//
// 启动时序：
//   1. ZZKEEP0003440000ZZ(ZZKEEP0003440001ZZ) 创建启动事件 + 引导线程；
//   2. 引导线程按优先级取命令行：
//        a. 命名共享内存（注入器在 LoadLibraryW 之前写入）——与装载耗时无关；
//        b. 导出 AegisStartW 置位的启动事件（第三方注入器兼容通道）；
//        c. <DLL目录>\Data\ZZKEEP0003450000ZZ.txt（手工/脚本启动）；
//        d. 无参数，GUI 默认路径。
//   3. AegisApplicationMain（登录 -> 主窗口 -> 事件循环）。
//   4. 事件循环结束（托盘退出 / AegisStop / 宿主退出）后进入收尾：
//        按 ZZKEEP0003460000ZZ 决定是否卸载模块（默认不卸载，见下）。
//
// 为什么默认不卸载：
//   本 DLL 是静态 ZZKEEP0003470000ZZ + 静态 ZZKEEP0003470001ZZ 构建。在宿主进程内卸载时，
//   ZZKEEP0003480000ZZ(ZZKEEP0003480001ZZ) 里的 ZZKEEP0003480002ZZ/ZZKEEP0003480003ZZ 静态析构会访问已释放的状态，
//   实测导致宿主（explorer.exe）以 0xC0000005 崩溃重启。因此默认只结束
//   引导线程、让模块常驻到宿主退出；"DLL 文件被占用"由注入器侧解决
//   （按构建哈希注入独立副本），不依赖进程内卸载。
//
// ZZKEEP0003500000ZZ：
//   never（默认）——不卸载；
//   safe         ——仅当没有任何线程的指令指针落在本模块内时才卸载；
//   force        ——无条件卸载（旧行为，可能崩宿主，仅供实验）。
//
// 迟到参数：应用已启动后才到达的 AegisStartW 命令行交给注册的 GUI 回调
// 补做登录（AegisDllHost::SetLateArgsHandler），不再静默丢弃。
//
// 崩溃兜底：应用线程顶层 SEH 捕获后写 minidump + crash.log 并安静结束线程，
// 宿主进程存活；兜底路径不做运行时清理（崩溃现场不可信）。

#include "Source/Core/Runtime/AegisEntry.h"
#include "Source/Core/Runtime/AegisDllHost.h"
#include "Source/Core/Runtime/RuntimePaths.h"

#include <windows.h>
#include <dbghelp.h>
#include <shellapi.h>
#include <tlhelp32.h>

#include <QCoreApplication>
#include <QFile>
#include <QIODevice>
#include <QMetaObject>

#include <algorithm>
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <iterator>
#include <string>
#include <vector>

#pragma comment(lib, "dbghelp.lib")

namespace {

// ---- 常量 ------------------------------------------------------------------

// 兼容通道（AegisStartW）等待窗口。共享内存通道命中时不会走到这里，
// 因此该值只影响第三方注入器的最大延迟。
constexpr DWORD KStartWindowMs = 3000;
constexpr DWORD KArgsPollMs = 25;
constexpr wchar_t KBootstrapMutexName[] = L"Local\\AegisNT_Bootstrap_Mutex";
constexpr wchar_t KUnloadModeVariable[] = L"AEGIS_DLL_UNLOAD_MODE";
constexpr wchar_t KKeepLoadedVariable[] = L"AEGIS_DLL_KEEP_LOADED";

// ---- 全局状态 --------------------------------------------------------------

std::atomic<bool> G_Requested{false};
std::atomic<const wchar_t *> G_CommandLine{nullptr};
std::atomic<bool> G_ApplicationStarted{false};
std::atomic<bool> G_ApplicationRunning{false};
std::atomic<AegisDllHost::LateArgsHandler> G_LateArgsHandler{nullptr};
std::atomic<DWORD> G_LastConsumedSequence{0};
HANDLE G_StartEvent = nullptr;
HANDLE G_BootstrapMutex = nullptr;

bool BeginApplicationOnce() {
  bool Expected = false;
  return G_ApplicationStarted.compare_exchange_strong(Expected, true);
}

// ---- 诊断日志 --------------------------------------------------------------

// 无堆分配地取本模块目录。成功返回 true 并填充 Dir（目录部分）。
bool ModuleDirectoryRaw(wchar_t *Dir, DWORD Capacity) {
  HMODULE Self = nullptr;
  if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                              GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                          reinterpret_cast<LPCWSTR>(&ModuleDirectoryRaw),
                          &Self)) {
    return false;
  }
  wchar_t Path[4096] = {};
  const DWORD Length = GetModuleFileNameW(Self, Path, 4096);
  if (Length == 0 || Length >= 4096) {
    return false;
  }
  DWORD Last = 0;
  for (DWORD Index = 0; Index < Length; ++Index) {
    if (Path[Index] == L'\\' || Path[Index] == L'/') {
      Last = Index;
    }
  }
  if (Last == 0 || Last >= Capacity) {
    return false;
  }
  memcpy(Dir, Path, Last * sizeof(wchar_t));
  Dir[Last] = L'\0';
  return true;
}

// 追加一行（已格式化）到 <DLL目录>\Data\Inject.log。任何失败静默忽略：
// 日志不能成为新的故障点。调用方负责不把密码写进正文。
void WriteInjectLogLine(const wchar_t *Body) {
  wchar_t Dir[4096] = {};
  if (!ModuleDirectoryRaw(Dir, 4096)) {
    return;
  }
  wchar_t DataDir[4120] = {};
  swprintf_s(DataDir, L"%s\\Data", Dir);
  CreateDirectoryW(DataDir, nullptr);
  wchar_t LogPath[4200] = {};
  swprintf_s(LogPath, L"%s\\Inject.log", DataDir);

  SYSTEMTIME Now{};
  GetLocalTime(&Now);
  wchar_t Line[2560] = {};
  swprintf_s(Line,
             L"[%04u-%02u-%02u %02u:%02u:%02u.%03u] pid=%lu tid=%lu %s\r\n",
             Now.wYear, Now.wMonth, Now.wDay, Now.wHour, Now.wMinute,
             Now.wSecond, Now.wMilliseconds, GetCurrentProcessId(),
             GetCurrentThreadId(), Body ? Body : L"");

  // 以 UTF-8 落盘，注入器与编辑器统一可读。
  char Utf8[5120] = {};
  const int Bytes = WideCharToMultiByte(CP_UTF8, 0, Line, -1, Utf8,
                                        static_cast<int>(sizeof(Utf8)), nullptr,
                                        nullptr);
  if (Bytes <= 1) {
    return;
  }
  HANDLE File = CreateFileW(LogPath, FILE_APPEND_DATA,
                            FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                            OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (File == INVALID_HANDLE_VALUE) {
    return;
  }
  DWORD Written = 0;
  WriteFile(File, Utf8, static_cast<DWORD>(Bytes - 1), &Written, nullptr);
  CloseHandle(File);
}

// 读环境变量，区分"未设置"与"空值"。
bool ReadEnvironment(const wchar_t *Name, wchar_t *Buffer, DWORD Capacity,
                     DWORD *LengthOut) {
  const DWORD Length = GetEnvironmentVariableW(Name, Buffer, Capacity);
  if (LengthOut) {
    *LengthOut = Length;
  }
  return Length > 0 && Length < Capacity;
}

// ---- 卸载策略 --------------------------------------------------------------

// 本模块映像范围（用 PE 头里的 ZZKEEP0003530000ZZ，免去 psapi 依赖）。
bool ModuleImageRange(HMODULE Module, uintptr_t *Begin, uintptr_t *End) {
  if (!Module) {
    return false;
  }
  const auto *Base = reinterpret_cast<const BYTE *>(Module);
  const auto *Dos = reinterpret_cast<const IMAGE_DOS_HEADER *>(Base);
  if (Dos->e_magic != IMAGE_DOS_SIGNATURE) {
    return false;
  }
  const auto *Nt =
      reinterpret_cast<const IMAGE_NT_HEADERS *>(Base + Dos->e_lfanew);
  if (Nt->Signature != IMAGE_NT_SIGNATURE) {
    return false;
  }
  *Begin = reinterpret_cast<uintptr_t>(Base);
  *End = *Begin + Nt->OptionalHeader.SizeOfImage;
  return true;
}

// 除当前线程外，是否还有线程正在本模块内执行。
// 有则说明卸载会抽掉正在运行的代码，必然崩溃。
bool AnyThreadInsideModule(HMODULE Module) {
  uintptr_t Begin = 0;
  uintptr_t End = 0;
  if (!ModuleImageRange(Module, &Begin, &End)) {
    return true;  // 无法判定时按"不安全"处理
  }

  const DWORD SelfPid = GetCurrentProcessId();
  const DWORD SelfTid = GetCurrentThreadId();
  HANDLE Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
  if (Snapshot == INVALID_HANDLE_VALUE) {
    return true;
  }

  bool Found = false;
  THREADENTRY32 Entry{};
  Entry.dwSize = sizeof(Entry);
  if (Thread32First(Snapshot, &Entry)) {
    do {
      if (Entry.th32OwnerProcessID != SelfPid || Entry.th32ThreadID == SelfTid) {
        continue;
      }
      HANDLE Thread = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT |
                                     THREAD_QUERY_LIMITED_INFORMATION,
                                 FALSE, Entry.th32ThreadID);
      if (!Thread) {
        continue;
      }
      if (SuspendThread(Thread) != static_cast<DWORD>(-1)) {
        CONTEXT Context{};
        Context.ContextFlags = CONTEXT_CONTROL;
        if (GetThreadContext(Thread, &Context)) {
          const uintptr_t Ip = static_cast<uintptr_t>(Context.Rip);
          if (Ip >= Begin && Ip < End) {
            Found = true;
          }
        }
        ResumeThread(Thread);
      }
      CloseHandle(Thread);
    } while (!Found && Thread32Next(Snapshot, &Entry));
  }
  CloseHandle(Snapshot);
  return Found;
}

// 引导线程收尾：按策略决定是否卸载模块。由引导线程最后调用，不返回。
[[noreturn]] void FinishBootstrapThread() {
  wchar_t Mode[32] = {};
  DWORD ModeLength = 0;
  ReadEnvironment(KUnloadModeVariable, Mode, static_cast<DWORD>(std::size(Mode)),
                  &ModeLength);

  wchar_t Legacy[8] = {};
  DWORD LegacyLength = 0;
  ReadEnvironment(KKeepLoadedVariable, Legacy,
                  static_cast<DWORD>(std::size(Legacy)), &LegacyLength);

  bool Unload = false;
  const wchar_t *Reason = L"default never";
  if (ModeLength > 0) {
    if (_wcsicmp(Mode, L"force") == 0) {
      Unload = true;
      Reason = L"mode=force";
    } else if (_wcsicmp(Mode, L"safe") == 0) {
      Unload = true;  // 仍需通过下面的安全检查
      Reason = L"mode=safe";
    } else {
      Reason = L"mode=never";
    }
  } else if (LegacyLength > 0 && Legacy[0] == L'0') {
    // 兼容旧变量：ZZKEEP0003540000ZZ=0 等价于 force。
    Unload = true;
    Reason = L"legacy keep-loaded=0";
  }

  HMODULE Self = nullptr;
  if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                              GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                          reinterpret_cast<LPCWSTR>(&FinishBootstrapThread),
                          &Self) ||
      !Self) {
    WriteInjectLogLine(L"unload: module handle unavailable; thread exits");
    ExitThread(0);
  }

  if (!Unload) {
    wchar_t Message[224] = {};
    swprintf_s(Message,
               L"unload: skipped (%ls); module stays resident until the host "
               L"exits. Set AEGIS_DLL_UNLOAD_MODE=force to unload anyway.",
               Reason);
    WriteInjectLogLine(Message);
    ExitThread(0);
  }

  // safe/force 都要求没有其它线程正在本模块内执行，否则卸载必崩。
  if (AnyThreadInsideModule(Self)) {
    WriteInjectLogLine(
        L"unload: aborted (a thread is still executing inside the module); "
        L"module stays resident");
    ExitThread(0);
  }

  wchar_t Message[160] = {};
  swprintf_s(Message, L"unload: FreeLibraryAndExitThread base=%p (%ls)", Self,
             Reason);
  WriteInjectLogLine(Message);
  FreeLibraryAndExitThread(Self, 0);
  ExitThread(0);  // 不可达
}

// ---- 共享内存参数通道 ------------------------------------------------------

// 读取注入器写入的命令行。成功返回 true；Ack=true 时回写 Consumed，
// 让注入器知道可以安全关闭映射。
bool ReadSharedArgs(std::wstring &Out, bool Ack) {
  HANDLE Mapping = OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE,
                                    AegisDllHost::KArgsMappingName);
  const bool Writable = Mapping != nullptr;
  if (!Mapping) {
    Mapping = OpenFileMappingW(FILE_MAP_READ, FALSE,
                               AegisDllHost::KArgsMappingName);
  }
  if (!Mapping) {
    return false;
  }

  auto *Base = static_cast<BYTE *>(
      MapViewOfFile(Mapping, Writable ? FILE_MAP_ALL_ACCESS : FILE_MAP_READ, 0,
                    0, AegisDllHost::KArgsMappingBytes));
  if (!Base) {
    CloseHandle(Mapping);
    return false;
  }

  bool Ok = false;
  const auto *Header = reinterpret_cast<const AegisDllHost::ArgsHeader *>(Base);
  if (Header->Magic == AegisDllHost::KArgsMagic &&
      Header->Version == AegisDllHost::KArgsVersion &&
      Header->TargetPid == GetCurrentProcessId() &&
      Header->LengthBytes >= sizeof(wchar_t) &&
      Header->LengthBytes <= AegisDllHost::KArgsMaxChars * sizeof(wchar_t) &&
      Header->Sequence != G_LastConsumedSequence.load()) {
    const auto *Text =
        reinterpret_cast<const wchar_t *>(Base + sizeof(AegisDllHost::ArgsHeader));
    const size_t Chars = Header->LengthBytes / sizeof(wchar_t);
    // 只接受以 NUL 结尾的载荷，避免读到越界内容。
    if (Text[Chars - 1] == L'\0') {
      Out.assign(Text, Chars - 1);
      Ok = !Out.empty();
      if (Ok) {
        G_LastConsumedSequence.store(Header->Sequence);
        if (Ack && Writable) {
          auto *WritableHeader =
              reinterpret_cast<AegisDllHost::ArgsHeader *>(Base);
          WritableHeader->Consumed = Header->Sequence;
        }
      }
    }
  }

  UnmapViewOfFile(Base);
  CloseHandle(Mapping);
  return Ok;
}

// 读取 <DLL目录>\Data\ZZKEEP0003560000ZZ.txt（可选）：一行命令行参数。
// 仅引导线程启动时读一次。UTF-8 优先，含非法序列时退回本地编码。
std::wstring ReadStartupArgsFile() {
  QFile File(AegisRuntimeDirPath() + "/Data/StartupArgs.txt");
  if (!File.open(QIODevice::ReadOnly | QIODevice::Text)) {
    return {};
  }
  const QByteArray Bytes = File.readAll().trimmed();
  if (Bytes.isEmpty()) {
    return {};
  }
  QString Text;
  if (Bytes.size() >= 2 && static_cast<unsigned char>(Bytes[0]) == 0xFF &&
      static_cast<unsigned char>(Bytes[1]) == 0xFE) {
    Text = QString::fromRawData(
        reinterpret_cast<const QChar *>(Bytes.constData() + 2),
        static_cast<qsizetype>((Bytes.size() - 2) / 2));
  } else {
    Text = QString::fromUtf8(Bytes);
    if (Text.contains(QChar(QChar::ReplacementCharacter))) {
      Text = QString::fromLocal8Bit(Bytes);
    }
  }
  return Text.toStdWString();
}

// 宽命令行 -> main 风格 argv。argv[0] 填占位程序名，与 EXE 语义一致；
// 参数按 ACP 编码转换（EXE 的 ZZKEEP0003580000ZZ main argv 同样是 ACP 语义，
// 应用内部用 ZZKEEP0003590000ZZ::fromLocal8Bit 解析）。
void BuildAnsiArgv(const wchar_t *CommandLine, int &Argc, char **&Argv,
                   std::vector<std::string> &ArgStorage,
                   std::vector<char *> &ArgPointerStorage) {
  ArgStorage.push_back("AegisNT");
  int WideCount = 0;
  LPWSTR *WideArgs =
      CommandLine && *CommandLine ? CommandLineToArgvW(CommandLine, &WideCount)
                                  : nullptr;
  if (WideArgs) {
    for (int Index = 0; Index < WideCount; ++Index) {
      const int Bytes = WideCharToMultiByte(CP_ACP, 0, WideArgs[Index], -1,
                                            nullptr, 0, nullptr, nullptr);
      if (Bytes <= 1) {
        continue;
      }
      // 预留结尾 NUL 位，转换后再裁掉，避免写入 data()[size()]。
      std::string Item(static_cast<size_t>(Bytes), '\0');
      WideCharToMultiByte(CP_ACP, 0, WideArgs[Index], -1, Item.data(), Bytes,
                          nullptr, nullptr);
      Item.resize(static_cast<size_t>(Bytes - 1));
      ArgStorage.push_back(std::move(Item));
    }
    LocalFree(WideArgs);
  }
  ArgPointerStorage.reserve(ArgStorage.size());
  for (std::string &Item : ArgStorage) {
    ArgPointerStorage.push_back(Item.data());
  }
  ArgPointerStorage.push_back(nullptr);
  Argc = static_cast<int>(ArgStorage.size());
  Argv = ArgPointerStorage.data();
}

// ---- 崩溃兜底（纯 WinAPI，不触碰 Qt/堆敏感状态）--------------------------

void AppendCrashLogLine(const wchar_t *Dir, const wchar_t *Stem,
                        const EXCEPTION_RECORD *Record) {
  wchar_t LogPath[4200] = {};
  swprintf_s(LogPath, L"%s\\Data\\CrashDumps\\crash.log", Dir);
  HANDLE File = CreateFileW(LogPath, FILE_APPEND_DATA, FILE_SHARE_READ,
                            nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL,
                            nullptr);
  if (File == INVALID_HANDLE_VALUE) {
    return;
  }
  wchar_t Line[320] = {};
  swprintf_s(Line, L"[%llu] code=0x%08lX addr=0x%p tid=%lu dump=%s.dmp\r\n",
             static_cast<unsigned long long>(GetTickCount64()),
             Record ? Record->ExceptionCode : 0,
             Record ? Record->ExceptionAddress : nullptr,
             GetCurrentThreadId(), Stem);
  DWORD Written = 0;
  WriteFile(File, Line, static_cast<DWORD>(wcslen(Line) * sizeof(wchar_t)),
            &Written, nullptr);
  CloseHandle(File);
}

// __except 过滤器：写 minidump + 摘要日志 + ZZKEEP0003610000ZZ，然后让
// 异常被吞掉（线程安静结束），宿主进程存活。任何一步失败都忽略。
LONG AegisCrashFilter(EXCEPTION_POINTERS *Info) {
  wchar_t Dir[4096] = {};
  if (!ModuleDirectoryRaw(Dir, 4096)) {
    return EXCEPTION_EXECUTE_HANDLER;
  }
  wchar_t DataDir[4120] = {};
  swprintf_s(DataDir, L"%s\\Data", Dir);
  CreateDirectoryW(DataDir, nullptr);
  wchar_t DumpDir[4140] = {};
  swprintf_s(DumpDir, L"%s\\CrashDumps", DataDir);
  CreateDirectoryW(DumpDir, nullptr);

  SYSTEMTIME Now{};
  GetLocalTime(&Now);
  wchar_t Stem[96] = {};
  swprintf_s(Stem, L"crash-%04u%02u%02u-%02u%02u%02u-%03u-pid%lu", Now.wYear,
             Now.wMonth, Now.wDay, Now.wHour, Now.wMinute, Now.wSecond,
             Now.wMilliseconds, GetCurrentProcessId());

  wchar_t DumpPath[4260] = {};
  swprintf_s(DumpPath, L"%s\\%s.dmp", DumpDir, Stem);
  HANDLE File = CreateFileW(DumpPath, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                            FILE_ATTRIBUTE_NORMAL, nullptr);
  if (File != INVALID_HANDLE_VALUE) {
    MINIDUMP_EXCEPTION_INFORMATION Mei{GetCurrentThreadId(), Info, FALSE};
    MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), File,
                      MiniDumpNormal, Info ? &Mei : nullptr, nullptr, nullptr);
    CloseHandle(File);
  }
  AppendCrashLogLine(Dir, Stem, Info ? Info->ExceptionRecord : nullptr);

  wchar_t DebugLine[4400] = {};
  swprintf_s(DebugLine,
             L"AegisNT crashed (code=0x%08lX); dump: %s.dmp; host survives.\r\n",
             Info && Info->ExceptionRecord ? Info->ExceptionRecord->ExceptionCode
                                           : 0,
             Stem);
  OutputDebugStringW(DebugLine);
  return EXCEPTION_EXECUTE_HANDLER;
}

// 顶层 SEH 包装：本函数内不得有需要析构的 C++ 对象（C2712）。
int RunApplicationGuarded(int Argc, char *Argv[]) {
  __try {
    return AegisApplicationMain(Argc, Argv);
  } __except (AegisCrashFilter(GetExceptionInformation())) {
    // 崩溃已记录；故意不调用 CleanupRuntimeOnExit（崩溃现场不可信，
    // 清理可能引发二次故障）。宿主进程存活。
    return -1;
  }
}

int AegisInvokeApplication(const wchar_t *CommandLine) {
  if (!BeginApplicationOnce()) {
    return 0;  // 应用已在运行/已启动过（LoadLibrary 自动启动与显式调用互斥）。
  }
  int Argc = 0;
  char **Argv = nullptr;
  std::vector<std::string> ArgStorage;
  std::vector<char *> ArgPointerStorage;
  BuildAnsiArgv(CommandLine, Argc, Argv, ArgStorage, ArgPointerStorage);
  return RunApplicationGuarded(Argc, Argv);
}

// ---- 引导线程 --------------------------------------------------------------

DWORD WINAPI AegisBootstrapThread(LPVOID) {
  // 静态析构在加载器锁内运行；抑制 ZZKEEP0003620000ZZ 的 fail-fast 上报，让宿主正常走完
  // 自己的退出流程，而不是以 0xC0000409 连带宿主崩溃。
  _set_abort_behavior(0, _CALL_REPORTFAULT);

  AegisDllHost::AppendInjectLog(L"bootstrap.begin");

  // 自举锁：DLL 被同时注入多个进程（如钩子全局注入）时只有第一个真正启动。
  G_BootstrapMutex = CreateMutexW(nullptr, TRUE, KBootstrapMutexName);
  if (!G_BootstrapMutex) {
    AegisDllHost::AppendInjectLog(L"bootstrap.mutex-failed err=%lu",
                                 GetLastError());
    FinishBootstrapThread();
  }
  if (GetLastError() == ERROR_ALREADY_EXISTS) {
    AegisDllHost::AppendInjectLog(L"bootstrap.secondary-instance");
    ReleaseMutex(G_BootstrapMutex);
    CloseHandle(G_BootstrapMutex);
    G_BootstrapMutex = nullptr;
    FinishBootstrapThread();
  }

  {
    std::wstring CommandLine;

    // a. 共享内存：注入器在 LoadLibraryW 之前写入，与装载耗时无关。
    const bool FromMapping = ReadSharedArgs(CommandLine, /*Ack*/ true);
    if (FromMapping) {
      AegisDllHost::AppendInjectLog(L"args.source=mapping");
    } else {
      // b. 兼容通道：轮询启动事件，同时继续轮询共享内存——注入器顺序
      //    变化与第三方注入器两种情形都能覆盖。
      const ULONGLONG Deadline = GetTickCount64() + KStartWindowMs;
      for (;;) {
        const ULONGLONG Now = GetTickCount64();
        if (Now >= Deadline) {
          break;
        }
        const DWORD Slice = static_cast<DWORD>(
            (std::min)(static_cast<ULONGLONG>(KArgsPollMs), Deadline - Now));
        if (WaitForSingleObject(G_StartEvent, Slice) == WAIT_OBJECT_0) {
          const wchar_t *Pending = G_CommandLine.load();
          if (Pending) {
            CommandLine.assign(Pending);
          }
          AegisDllHost::AppendInjectLog(L"args.source=startw");
          break;
        }
        if (ReadSharedArgs(CommandLine, /*Ack*/ true)) {
          AegisDllHost::AppendInjectLog(L"args.source=mapping-late");
          break;
        }
      }
      if (CommandLine.empty()) {
        AegisDllHost::AppendInjectLog(L"args.source=none-after-window");
      }
    }

    // c. 文件兜底。
    if (CommandLine.empty()) {
      CommandLine = ReadStartupArgsFile();
      if (!CommandLine.empty()) {
        AegisDllHost::AppendInjectLog(L"args.source=startup-args-file");
      }
    }

    AegisDllHost::AppendInjectLog(L"bootstrap.args chars=%zu",
                                 CommandLine.size());
    AegisInvokeApplication(CommandLine.empty() ? nullptr : CommandLine.c_str());
  }

  AegisDllHost::AppendInjectLog(L"bootstrap.application-returned");
  G_ApplicationRunning.store(false);

  // 引导锁随应用线程结束释放；随后按策略收尾（默认不卸载模块）。
  if (G_BootstrapMutex) {
    ReleaseMutex(G_BootstrapMutex);
    CloseHandle(G_BootstrapMutex);
    G_BootstrapMutex = nullptr;
  }
  FinishBootstrapThread();
}

}  // namespace

// ---- 导出 ------------------------------------------------------------------

// 单指针签名，适配注入器 CreateRemoteThread 传参（与 LoadLibraryW 注入同构）。
// 轻量动作：复制命令行到本进程堆 -> 置事件 -> 返回。幂等。
// 应用已启动时走迟到参数通道（GUI 线程补登录），不再丢弃。
extern "C" __declspec(dllexport) int __stdcall
AegisStartW(const wchar_t *CommandLine) {
  wchar_t *Copy = CommandLine ? _wcsdup(CommandLine) : nullptr;
  const size_t Chars = Copy ? wcslen(Copy) : 0;
  const bool Running = G_ApplicationRunning.load();
  AegisDllHost::AppendInjectLog(L"startw.received chars=%zu running=%d", Chars,
                               Running ? 1 : 0);

  if (Running) {
    const auto Handler = G_LateArgsHandler.load();
    if (Handler && Copy) {
      AegisDllHost::AppendInjectLog(L"startw.late-dispatch");
      Handler(Copy);
    } else {
      AegisDllHost::AppendInjectLog(L"startw.late-dropped (no handler)");
    }
    free(Copy);
    return 0;
  }

  if (!G_Requested.exchange(true)) {
    // _wcsdup 复制到本进程堆：注入器可安全释放其跨进程缓冲区。
    G_CommandLine.store(Copy);
    if (G_StartEvent) {
      SetEvent(G_StartEvent);
    }
  } else {
    // 启动窗口内重复调用：保留第一条（幂等），记录以便排查。
    AegisDllHost::AppendInjectLog(L"startw.duplicate-ignored");
    free(Copy);
  }
  return 0;
}

// 显式启动（EXE 风格 argv），同进程内直接调用；幂等。
extern "C" __declspec(dllexport) int
AegisMain(int Argc, char *Argv[]) {
  if (!BeginApplicationOnce()) {
    return 0;
  }
  return RunApplicationGuarded(Argc, Argv);
}

// 请求应用退出（线程安全，经 Qt 队列投递到应用线程）。
extern "C" __declspec(dllexport) void
AegisStop() {
  AegisDllHost::AppendInjectLog(L"stop.requested");
  QCoreApplication *Application = QCoreApplication::instance();
  if (Application) {
    QMetaObject::invokeMethod(Application, "quit", Qt::QueuedConnection);
  }
}

// 请求退出并等待事件循环结束（供注入器的"卸载"按钮使用）。
extern "C" __declspec(dllexport) bool __stdcall
AegisShutdownAndWait(DWORD TimeoutMs) {
  const ULONGLONG Deadline = GetTickCount64() + TimeoutMs;
  AegisStop();
  while (GetTickCount64() < Deadline) {
    if (G_ApplicationStarted.load() && !G_ApplicationRunning.load()) {
      return true;
    }
    Sleep(25);
  }
  return G_ApplicationStarted.load() && !G_ApplicationRunning.load();
}

extern "C" __declspec(dllexport) bool
AegisIsRunning() {
  return G_ApplicationStarted.load() && QCoreApplication::instance() != nullptr;
}

// 参数通道协议版本：注入器据此确认共享内存布局匹配。
extern "C" __declspec(dllexport) DWORD __stdcall
AegisArgsProtocolVersion() {
  return AegisDllHost::KArgsVersion;
}

// ---- 模块入口 ---------------------------------------------------------------

BOOL WINAPI DllMain(HINSTANCE Instance, DWORD Reason, LPVOID Reserved) {
  switch (Reason) {
  case DLL_PROCESS_ATTACH:
    DisableThreadLibraryCalls(Instance);
    G_StartEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!G_StartEvent) {
      return FALSE;
    }
    // 引导线程此刻可能仍受加载器锁约束，只做内核等待/文件读取，安全。
    if (!CreateThread(nullptr, 0, AegisBootstrapThread, nullptr, 0, nullptr)) {
      return FALSE;
    }
    break;
  case DLL_PROCESS_DETACH:
    // 正常退出走引导线程的 FinishBootstrapThread：此处不重复清理。
    // 宿主进程终止（Reserved != nullptr）时也不做任何动作。
    break;
  default:
    break;
  }
  return TRUE;
}

// ---- 桥接实现（AegisDllHost）------------------------------------------------

namespace AegisDllHost {

void AppendInjectLog(const wchar_t *Format, ...) {
  wchar_t Body[2048] = {};
  va_list Args;
  va_start(Args, Format);
  _vsnwprintf_s(Body, _TRUNCATE, Format, Args);
  va_end(Args);
  WriteInjectLogLine(Body);
}

void SetLateArgsHandler(LateArgsHandler Handler) {
  G_LateArgsHandler.store(Handler);
}

void ClearLateArgsHandler(LateArgsHandler Handler) {
  LateArgsHandler Expected = Handler;
  G_LateArgsHandler.compare_exchange_strong(Expected, nullptr);
}

void MarkApplicationRunning(bool Running) {
  G_ApplicationRunning.store(Running);
}

bool IsApplicationRunning() { return G_ApplicationRunning.load(); }

}  // namespace AegisDllHost
