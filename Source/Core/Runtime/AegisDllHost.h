#pragma once

// DLL 宿主 <-> 应用之间的桥接契约。
// 只在 ZZKEEP0003370000ZZ 下有意义：ZZKEEP0003370001ZZ.cpp 定义，ZZKEEP0003370002ZZ.cpp 调用。
//
// 解决两个注入期问题：
//   1. 参数投递竞态：注入器在 ZZKEEP0003380000ZZ 之后才调用 ZZKEEP0003380001ZZ，而 DLL 的
//      引导线程只等固定窗口（3s）。34 ZZKEEP0003390000ZZ 静态 ZZKEEP0003390001ZZ DLL 在冷缓存下装载 + 注入器
//      的模块快照/本地映射可能超过窗口，凭据就被丢弃。改为注入器在
//      LoadLibraryW 之前把命令行写进命名共享内存，DLL 引导线程直接读取，
//      与时序无关；AegisStartW 保留作为兼容通道。
//   2. 迟到参数：应用已启动后才收到的命令行交给 GUI 线程补做登录。

#ifdef AEGIS_DLL_BUILD

#include <windows.h>

namespace AegisDllHost {

// ---- 命名共享内存参数通道 ------------------------------------------------
// 注入器 ZZKEEP0003400000ZZ(KArgsMappingName, KArgsMappingBytes) 后写入
// 头部 + 宽字符命令行；DLL 读取并回写 Consumed 表示已消费。

constexpr wchar_t KArgsMappingName[] = L"Local\\AegisNT.InjectArgs.v1";
constexpr DWORD KArgsMagic = 0x314E4741;  // 'AGN1'
constexpr DWORD KArgsVersion = 1;
constexpr DWORD KArgsMaxChars = 16384;    // 32 KiB 命令行上限

#pragma pack(push, 8)
struct ArgsHeader {
  DWORD Magic;        // KArgsMagic
  DWORD Version;      // KArgsVersion
  DWORD TargetPid;    // 目标进程 PID，防止跨进程误读
  DWORD Sequence;     // 注入器每次写入递增
  DWORD Consumed;     // DLL 回写：已消费的 Sequence
  DWORD LengthBytes;  // 命令行字节数（含结尾 NUL）
  DWORD Reserved0;
  DWORD Reserved1;
};
#pragma pack(pop)

constexpr SIZE_T KArgsMappingBytes =
    sizeof(ArgsHeader) + KArgsMaxChars * sizeof(wchar_t);

// ---- 诊断日志 ------------------------------------------------------------
// 追加一行到 <DLL目录>\Data\Inject.log（ZZKEEP0003410000ZZ）。任何一步失败都静默忽略：
// 日志不能成为新的故障点。参数里绝不能出现密码。
void AppendInjectLog(const wchar_t *Format, ...);

// ---- 迟到命令行 ----------------------------------------------------------
// 应用侧在 GUI 线程可用后注册；AegisStartW 在应用已启动时调用它。
// 回调在非 Qt 线程上执行，实现方负责投递到 GUI 线程。
using LateArgsHandler = void (*)(const wchar_t *CommandLine);
void SetLateArgsHandler(LateArgsHandler Handler);
void ClearLateArgsHandler(LateArgsHandler Handler);

// ---- 运行状态 ------------------------------------------------------------
void MarkApplicationRunning(bool Running);
bool IsApplicationRunning();

}  // namespace AegisDllHost

#endif  // ZZKEEP0003420000ZZ
