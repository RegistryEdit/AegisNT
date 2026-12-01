// Ring0Core - 统一内核驱动（AegisCore + AegisSentinel + AegisDisk）。
// 统一构建：所有内容按依赖顺序 #include 到这一单一翻译单元中，
// 定义必须出现在首次使用之前。

// 核心前奏：Driver.h + 表驱动IOCTL 框架 + AegisCore 全局变量。
#include "Impl/Core/Preamble.h"
#include "Impl/AegisCore/Vt/VtControl.h"

// ---- AegisCore：映像信任与保护列表 ----
#include "Impl/AegisCore/ImageTrust.cpp"
#include "Impl/AegisCore/Protect/ProcessList.cpp"
#include "Impl/AegisCore/Protect/RegistryList.cpp"
#include "Impl/AegisCore/Protect/FileList.cpp"
#include "Impl/AegisCore/Protect/ClearLists.cpp"
#include "Impl/AegisCore/Callback/ObProtect.cpp"

// ---- AegisCore：进程/ 令牌 / 线程 ----
#include "Impl/AegisCore/Process/Terminate.cpp"
#include "Impl/AegisCore/Process/PplDiscovery.cpp"
#include "Impl/AegisCore/Process/PplControl.cpp"
#include "Impl/AegisCore/Process/ActiveLinks.cpp"
#include "Impl/AegisCore/Process/Hide.cpp"
#include "Impl/AegisCore/File.ForceDelete.cpp"
#include "Impl/AegisCore/File.Operations.cpp"
#include "Impl/AegisCore/Token/Privileges.cpp"
#include "Impl/AegisCore/Thread/Terminate.cpp"
#include "Impl/AegisCore/Thread/Hijack.cpp"
#include "Impl/AegisCore/Thread/ShellcodeInject.cpp"
#include "Impl/AegisCore/Process/ApcQueue.cpp"
#include "Impl/AegisCore/Process/ApcDiscovery.cpp"
#include "Impl/AegisCore/Process/ApcToggle.cpp"
#include "Impl/AegisCore/Process/FindPid.cpp"
#include "Impl/AegisCore/Token/Steal.cpp"
#include "Impl/AegisCore/Process/Environment.cpp"
#include "Impl/AegisCore/Process/Launch.cpp"
#include "Impl/AegisCore/Process/DllInjectApc.cpp"
#include "Impl/AegisCore/Process/DllInjectThread.cpp"

// ---- AegisCore：内存/ 调试 / 系统表----
#include "Impl/AegisCore/Memory/Access.cpp"
#include "Impl/AegisCore/Memory/KernelRW.cpp"
#include "Impl/AegisCore/Memory/Control.cpp"
#include "Impl/AegisCore/SystemTable/Query.cpp"
#include "Impl/AegisCore/IdtLimit.cpp"

// ---- AegisCore：库存查询与回调 ----
#include "Impl/AegisCore/Process/Enumerate.cpp"
#include "Impl/AegisCore/Inventory.cpp"
#include "Impl/AegisCore/Thread/Manage.cpp"
#include "Impl/AegisCore/Advanced.cpp"
#include "Impl/AegisCore/Process/CreateBlock.cpp"   // 在Callbacks.cpp 之前（进程创建钩子）
#include "Impl/AegisCore/DriverBlock.cpp"           // 在CreateBlock.cpp 之后（复用CreateBlockPatternMatch）
#include "Impl/AegisCore/Callbacks.cpp"
#include "Impl/AegisCore/Callback/ObDiscovery.cpp"
#include "Impl/AegisCore/Callback/ObRemove.cpp"
#include "Impl/AegisCore/Callback/RegistryDiscovery.cpp"
#include "Impl/AegisCore/Callback/RegistryRemove.cpp"
#include "Impl/AegisCore/Callback/ModuleInfo.cpp"
#include "Impl/AegisCore/Callback/FilterDetach.cpp"
#include "Impl/AegisCore/Callback/Enumerate.cpp"
#include "Impl/AegisCore/Callback/RemoveByAddress.cpp"

// ---- AegisCore：窗口/ 注册表/ 服务 / 会话 ----
#include "Impl/AegisCore/Window/Offset.cpp"
#include "Impl/AegisCore/Window/Enum.cpp"
#include "Impl/AegisCore/Window/Operate.cpp"
#include "Impl/AegisCore/Window/HotKey.cpp"   // 复用 Offset.cpp/Query.cpp 的静态符号，须在其后
#include "Impl/AegisCore/Process/CommandLine.cpp"
#include "Impl/AegisCore/Registry.Operate.cpp"
#include "Impl/AegisCore/Service.Manage.cpp"
#include "Impl/AegisCore/Firewall.Manage.cpp"   // 在Dispatch.cpp 之前（WFP 管理处理例程）
#include "Impl/AegisCore/Session.Manage.cpp"
#include "Impl/AegisCore/Process/Mitigation.cpp"
#include "Impl/AegisCore/Object/Enum.cpp"

// ---- AegisCore：窗口保护/ PatchGuard / 句柄 ----
#include "Impl/AegisCore/Protect/WindowList.cpp"
#include "Impl/AegisCore/Protect/WindowDispatch.cpp"
// PatchGuardDpc.cpp 依赖 SystemTable/Query.cpp 的MdvReadDpcMemory /
// MdvResolveProcessorBlock / MdvTimer* 等静态符号，必须紧随其后。
#include "Impl/AegisCore/Protect/PatchGuardDpc.cpp"
// PatchGuardApc.cpp 与PatchGuardDpc.cpp 对称，依赖Query.cpp 的
// MdvReadDpcMemory / MdvIsAddressMapped / GetNtoskrnlInfo / ResolveNtExportByName。
#include "Impl/AegisCore/Protect/PatchGuardApc.cpp"
// ---- VT-x / EPT 核心：必须在 Hook.Manager.cpp 之前（其 HOOK_TARGET_VT_EPT
//      分支调用 VmEptHook* 系列）。VtEpt.cpp 先于 VtCore.cpp：VM-exit 分发
//      在 VtCore.cpp 里调用 VmEptHandleViolation。
#include "Impl/AegisCore/Vt/VtEpt.cpp"
#include "Impl/AegisCore/Vt/VtCore.cpp"
#include "Impl/AegisCore/Vt/VtRoot.cpp"
#include "Impl/AegisCore/Vt/VtDiagnostics.cpp"
// Debug/Block.cpp 在 VT 模式下要把 KdSystemDebugControl 的钩子改走 EPT
// （真实代码页不留 E9），因此必须在其后。Patch.cpp 与它配对（调用
// DbgBlockInstall/DbgBlockRemove），紧随其后。
#include "Impl/AegisCore/Debug/Block.cpp"
#include "Impl/AegisCore/Debug/Patch.cpp"
// Hook.Manager.cpp 提前到PatchGuard.cpp 之前：PPN 路径与PatchGuard 编排
// 都要用到它的 HookWriteBytes / HookInstallIdtAllCpus 等静态符号。
#include "Impl/AegisCore/Hook.Manager.cpp"
// 自检走完整钩子面（HookOperate → HookInstallVtEpt），故必须在 Hook.Manager.cpp 之后。
#include "Impl/AegisCore/Vt/VtSelfTest.cpp"
// ---- PPN 路径（第三路径）：PG 代码页NX 区+ #PF 拦截 ----
// 依赖 Hook.Manager.cpp（HookReadBytes/HookWriteBytes/IDT）、Query.cpp（MdvIsAddressMapped）。
// PTE 自映射读取走 HookReadBytes：MmCopyMemory 在 Win11 上拒绝 PTE 空间。
// PgInternals.h（G_PgInternals.KprcbContext）、以口PatchGuard.cpp 提供的
// PgFillResolveStatus 等。顺序：PgInternals -> PgPte -> PgPfHandler ->
// PgPageTargets -> PgPageGuard。
#include "Impl/AegisCore/Protect/PgInternals.h"
#include "Impl/AegisCore/Protect/PgPte.h"
#include "Impl/AegisCore/Protect/PgPfHandler.h"
#include "Impl/AegisCore/Protect/PgPageTargets.h"
#include "Impl/AegisCore/Protect/PgPageGuard.cpp"
#include "Impl/AegisCore/Protect/PatchGuard.cpp"
#include "Impl/AegisCore/Handle/Operate.cpp"

// ---- AegisCore：ETW / 挂钩 / 新功能模块----
#include "Impl/AegisCore/Etw/Hook.cpp"
#include "Impl/AegisCore/Etw/Providers.cpp"
#include "Impl/AegisCore/DriverHide.cpp"
#include "Impl/AegisCore/Msr.Protect.cpp"
#include "Impl/AegisCore/Rootkit.Detect.cpp"
#include "Impl/AegisCore/Process/Disguise.cpp"
// ApcCapture.cpp 依赖 Query.cpp（MdvReadDpcMemory/MdvIsAddressMapped/
// GetNtoskrnlInfo/ResolveNtExportByName）与 PatchGuardApc.cpp（MdvClassifyApc
// 相关的标志）。放在Dispatch.cpp 之前以提供IoctlEnumerateApc 等处理例程。
#include "Impl/AegisCore/Protect/ApcCapture.cpp"

// ---- AegisCore：分发（表驱动，引用上述所有处理例程） ----
#include "Impl/AegisCore/KernelScan.cpp"        // 在Dispatch.cpp 之前（模式扫描处理例程）
#include "Impl/AegisCore/Memory/SuspectScan.cpp" // 在Dispatch.cpp 之前（可疑内存处理例程）
#include "Impl/Diagnostics/Diagnostics.cpp"
#include "Impl/AegisCore/Dispatch.cpp"
#include "Impl/AegisCore/Syscall.Privileges.cpp"

// ---- AegisSentinel：监控子系统 ----
#include "Impl/Sentinel/Preamble.h"
#include "Impl/Sentinel/Comm/Queue.cpp"
#include "Impl/Sentinel/Comm/WatchDirectory.cpp"
#include "Impl/Sentinel/Rules.cpp"
#include "Impl/Sentinel/Callbacks/Ps.cpp"
#include "Impl/Sentinel/Callbacks/Registry.cpp"
#include "Impl/Sentinel/Callbacks/Ob.cpp"
#include "Impl/Sentinel/Callbacks/MiniFilter.cpp"
#include "Impl/Sentinel/Callbacks/Wfp.cpp"
#include "Impl/Sentinel/Callbacks/DriverModules.cpp"
#include "Impl/Sentinel/Callbacks/ServiceWatch.cpp"
#include "Impl/Sentinel/Callbacks/CallbackWatch.cpp"
#include "Impl/Sentinel/Callbacks/Pnp.cpp"
#include "Impl/Sentinel/Dispatch.cpp"

// ---- AegisDisk：磁盘保护子系统 ----
#include "Impl/AegisDisk/Protect.cpp"

// ---- 生命周期：DriverEntry / 卸载 / 设备路由（引用上述全部） ----
#include "Impl/AegisCore/Lifecycle.cpp"
