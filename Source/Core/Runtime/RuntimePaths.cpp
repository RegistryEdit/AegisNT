#include "Source/Core/Runtime/RuntimePaths.h"

#include <QCoreApplication>
#include <QFileInfo>

#include <windows.h>

namespace {

// 4096 足以容纳常规安装路径；ZZKEEP0003040000ZZ 在缓冲区大于 ZZKEEP0003040001ZZ 时
// 也能返回被截断前的长度。
constexpr DWORD KModulePathBuffer = 4096;

QString ModuleFilePathRaw() {
  HMODULE Module = nullptr;
  if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                              GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                          reinterpret_cast<LPCWSTR>(&ModuleFilePathRaw),
                          &Module)) {
    return {};
  }
  wchar_t Path[KModulePathBuffer] = {};
  const DWORD Length = GetModuleFileNameW(Module, Path, KModulePathBuffer);
  if (Length == 0 || Length >= KModulePathBuffer) {
    return {};
  }
  return QString::fromWCharArray(Path, static_cast<int>(Length));
}

}  // namespace

QString AegisModuleFilePath() {
  return ModuleFilePathRaw();
}

QString AegisRuntimeDirPath() {
  const QString FilePath = ModuleFilePathRaw();
  if (FilePath.isEmpty()) {
    // 反查失败时退回 exe 目录(仅影响异常场景, 正常路径不会走到这里)。
    return QCoreApplication::applicationDirPath();
  }
  return QFileInfo(FilePath).absolutePath();
}
