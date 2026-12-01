// AegisNT DLL 形态入口：被注入器加载进宿主进程（如 explorer.exe）时使用。
//
// 启动时序：
//   1. DllMain(DLL_PROCESS_ATTACH) 创建启动事件 + 引导线程（不立即启动应用，
//      避免与注入器的第二阶段传参竞态）；
//   2. 注入器在 3 秒窗口内通过导出 AegisStartW 传入命令行；
//   3. 超时则读取 <DLL目录>\Data\StartupArgs.txt（可选，一行命令行）；
//   4. 仍无参数则无参启动 GUI 默认路径。
// 启动路径与 EXE 完全一致：AegisApplicationMain（登录 -> 主窗口 -> 事件循环）。
//
// 崩溃兜底：应用线程顶层 SEH 捕获后写 minidump + crash.log 并安静结束线程，
// 宿主进程存活；兜底路径保持最小动作，不做运行时清理（崩溃现场不可信）。
// 覆盖范围：SEH 异常与未捕获 C++ 异常(0xE06D7363)；Qt 内部线程与 CRT
// fail-fast 不在覆盖范围内（物理上限）。
//
// 静态 Qt/CRT 构建：不卸载（DETACH 不做清理），DLL 常驻至宿主退出。

#include "Source/Core/Runtime/AegisEntry.h"
#include "Source/Core/Runtime/RuntimePaths.h"

#include <windows.h>
#include <dbghelp.h>
#include <shellapi.h>

#include <QCoreApplication>
#include <QFile>
#include <QIODevice>
#include <QMetaObject>

#include <atomic>
#include <cwchar>
#include <cstdlib>
#include <string>
#include <vector>

#pragma comment(lib, "dbghelp.lib")

namespace {

constexpr DWORD KStartWindowMs = 3000;
constexpr wchar_t KBootstrapMutexName[] = L"Local\\AegisNT_Bootstrap_Mutex";

std::atomic<bool> G_Requested{false};
std::atomic<const wchar_t *> G_CommandLine{nullptr};
std::atomic<bool> G_ApplicationStarted{false};
HANDLE G_StartEvent = nullptr;
HANDLE G_BootstrapMutex = nullptr;

bool BeginApplicationOnce() {
  bool Expected = false;
  return G_ApplicationStarted.compare_exchange_strong(Expected, true);
}

// 读取 <DLL目录>\Data\StartupArgs.txt（可选）：一行命令行参数。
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
    Text = QString::fromRawData(reinterpret_cast<const QChar *>(Bytes.constData() + 2),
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
// 参数按 ACP 编码转换（EXE 的 CRT main argv 同样是 ACP 语义，
// 应用内部用 QString::fromLocal8Bit 解析）。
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
      std::string Item(static_cast<size_t>(Bytes - 1), '\0');
      WideCharToMultiByte(CP_ACP, 0, WideArgs[Index], -1, Item.data(), Bytes,
                          nullptr, nullptr);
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
  swprintf_s(Line,
             L"[%llu] code=0x%08lX addr=0x%p tid=%lu dump=%s.dmp\r\n",
             static_cast<unsigned long long>(GetTickCount64()),
             Record ? Record->ExceptionCode : 0,
             Record ? Record->ExceptionAddress : nullptr,
             GetCurrentThreadId(), Stem);
  DWORD Written = 0;
  WriteFile(File, Line, static_cast<DWORD>(wcslen(Line) * sizeof(wchar_t)),
            &Written, nullptr);
  CloseHandle(File);
}

// __except 过滤器：写 minidump + 摘要日志 + OutputDebugString，然后让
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
  swprintf_s(Stem,
             L"crash-%04u%02u%02u-%02u%02u%02u-%03u-pid%lu",
             Now.wYear, Now.wMonth, Now.wDay, Now.wHour, Now.wMinute,
             Now.wSecond, Now.wMilliseconds, GetCurrentProcessId());

  wchar_t DumpPath[4260] = {};
  swprintf_s(DumpPath, L"%s\\%s.dmp", DumpDir, Stem);
  HANDLE File = CreateFileW(DumpPath, GENERIC_WRITE, 0, nullptr,
                            CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (File != INVALID_HANDLE_VALUE) {
    MINIDUMP_EXCEPTION_INFORMATION Mei{
        GetCurrentThreadId(), Info, FALSE};
    MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), File,
                      MiniDumpNormal, Info ? &Mei : nullptr, nullptr,
                      nullptr);
    CloseHandle(File);
  }
  AppendCrashLogLine(Dir, Stem, Info ? Info->ExceptionRecord : nullptr);

  wchar_t DebugLine[4400] = {};
  swprintf_s(DebugLine,
             L"AegisNT crashed (code=0x%08lX); dump: %s.dmp; host survives.\r\n",
             Info && Info->ExceptionRecord
                 ? Info->ExceptionRecord->ExceptionCode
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
  // DLL 常驻宿主：宿主进程退出阶段的静态析构（在加载器锁内运行）可能
  // abort——抑制 CRT 的 fail-fast 上报，让宿主正常走完自己的退出流程，
  // 而不是以 0xC0000409 连带宿主崩溃。仅影响本 DLL 的静态 CRT 实例。
  _set_abort_behavior(0, _CALL_REPORTFAULT);

  // 自举锁：DLL 被同时注入多个进程（如钩子全局注入）时只有第一个真正启动。
  G_BootstrapMutex = CreateMutexW(nullptr, TRUE, KBootstrapMutexName);
  if (!G_BootstrapMutex) {
    return 0;
  }
  if (GetLastError() == ERROR_ALREADY_EXISTS) {
    ReleaseMutex(G_BootstrapMutex);
    CloseHandle(G_BootstrapMutex);
    G_BootstrapMutex = nullptr;
    return 0;
  }

  // 等待注入器显式传参；超时按参数文件/无参启动。
  std::wstring FileArgs;
  const wchar_t *CommandLine = nullptr;
  if (WaitForSingleObject(G_StartEvent, KStartWindowMs) == WAIT_OBJECT_0) {
    CommandLine = G_CommandLine.load();
  } else {
    FileArgs = ReadStartupArgsFile();
    if (!FileArgs.empty()) {
      CommandLine = FileArgs.c_str();
    }
  }

  AegisInvokeApplication(CommandLine);

  // 引导锁随应用线程结束释放；DLL 不卸载，再次注入由单实例探测/幂等标志兜底。
  ReleaseMutex(G_BootstrapMutex);
  CloseHandle(G_BootstrapMutex);
  G_BootstrapMutex = nullptr;
  return 0;
}

}  // namespace

// ---- 导出 ------------------------------------------------------------------

// 单指针签名，适配注入器 CreateRemoteThread 传参（与 LoadLibraryW 注入同构）。
// 轻量动作：复制命令行到本进程堆 -> 置事件 -> 返回。幂等。
extern "C" __declspec(dllexport) int __stdcall
AegisStartW(const wchar_t *CommandLine) {
  if (!G_Requested.exchange(true)) {
    // wcsdup 复制到本进程堆：注入器可安全释放其跨进程缓冲区。
    wchar_t *Copy = CommandLine ? _wcsdup(CommandLine) : nullptr;
    G_CommandLine.store(Copy);
    if (G_StartEvent) {
      SetEvent(G_StartEvent);
    }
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
  QCoreApplication *Application = QCoreApplication::instance();
  if (Application) {
    QMetaObject::invokeMethod(Application, "quit", Qt::QueuedConnection);
  }
}

extern "C" __declspec(dllexport) bool
AegisIsRunning() {
  return G_ApplicationStarted.load() && QCoreApplication::instance() != nullptr;
}

// ---- 模块入口 ---------------------------------------------------------------

BOOL WINAPI DllMain(HINSTANCE Instance, DWORD Reason, LPVOID) {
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
    // 静态 Qt 不支持运行中卸载：故意不做任何清理，DLL 常驻至宿主退出。
    break;
  default:
    break;
  }
  return TRUE;
}
