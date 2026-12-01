// 独立、只读的 VT 诊断工具。不创建/加载服务，也不启用 VT。
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <intrin.h>
#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <string>
#include "../Platform/DriverStageLog.h"
#include "../Platform/VtStatusProtocol.h"
#include "../Drivers/Ring0Core/Include/Protocol/VtDiagnostics.h"

namespace VtDiagnose {
struct DeviceApi {
  HANDLE (*Open)();
  BOOL (*Query)(HANDLE, DWORD, PVOID, DWORD, PDWORD);
  BOOL (*Close)(HANDLE);
};

HANDLE NativeOpen() {
  return CreateFileW(L"\\\\.\\AegisCore", GENERIC_READ | GENERIC_WRITE, 0,
                     nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
}

BOOL NativeQuery(HANDLE Device, DWORD Code, PVOID Output, DWORD Size,
                 PDWORD Bytes) {
  // 即使调用方日后获得更多命令行选项，也要保留此允许列表。
  if (Code != IOCTL_VT_QUERY_STATUS && Code != IOCTL_VT_DIAGNOSTICS) {
    SetLastError(ERROR_INVALID_FUNCTION);
    return FALSE;
  }
  return DeviceIoControl(Device, Code, nullptr, 0, Output, Size, Bytes, nullptr);
}

BOOL NativeClose(HANDLE Device) { return CloseHandle(Device); }

const DeviceApi NativeApi{NativeOpen, NativeQuery, NativeClose};

bool Report(const char *Format, ...) {
  char Text[640];
  va_list Arguments;
  va_start(Arguments, Format);
  int Length = _vsnprintf_s(Text, sizeof(Text), _TRUNCATE, Format, Arguments);
  va_end(Arguments);
  if (Length < 0) return false;
  printf("%s\n", Text);
  fflush(stdout);
  return AegisNTDriverTrace::Record(Text);
}

void PrintPlatform() {
  Report("client.build=%s mode=status device=\\\\.\\AegisCore",
         VT_DIAGNOSTICS_BUILD_STRING);
  Report("client.policy=read-only no-service-load no-vmx-enable");
  int Registers[4]{};
  __cpuidex(Registers, 0, 0);
  char Vendor[13]{};
  memcpy(Vendor, &Registers[1], 4);
  memcpy(Vendor + 4, &Registers[3], 4);
  memcpy(Vendor + 8, &Registers[2], 4);
  __cpuidex(Registers, 1, 0);
  Report("host.cpu vendor=%s signature=0x%08X vmx=%u hypervisor=%u "
         "cpuid1.eax=0x%08X ebx=0x%08X ecx=0x%08X edx=0x%08X",
         Vendor, static_cast<unsigned>(Registers[0]),
         (static_cast<unsigned>(Registers[2]) >> 5) & 1u,
         (static_cast<unsigned>(Registers[2]) >> 31) & 1u,
         static_cast<unsigned>(Registers[0]), static_cast<unsigned>(Registers[1]),
         static_cast<unsigned>(Registers[2]), static_cast<unsigned>(Registers[3]));
  Report("host.processors groups=%u active=%lu process_bits=%u",
         GetActiveProcessorGroupCount(), GetActiveProcessorCount(ALL_PROCESSOR_GROUPS),
         static_cast<unsigned>(sizeof(void *) * 8));
  using GetVersionFn = LONG(WINAPI *)(OSVERSIONINFOW *);
  auto GetVersion = reinterpret_cast<GetVersionFn>(
      GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion"));
  OSVERSIONINFOW Version{};
  Version.dwOSVersionInfoSize = sizeof(Version);
  if (GetVersion && GetVersion(&Version) >= 0)
    Report("host.windows version=%lu.%lu build=%lu", Version.dwMajorVersion,
           Version.dwMinorVersion, Version.dwBuildNumber);
}

bool Query(const DeviceApi &Api, HANDLE Device, DWORD Code, void *Output,
           DWORD Size, DWORD &Bytes, DWORD &Error) {
  Bytes = 0;
  Error = ERROR_SUCCESS;
  if (!AegisNTDriverTrace::Record("diagnose.ioctl.begin", Code)) {
    Error = AegisNTDriverTrace::Error();
    return false;
  }
  const BOOL Result = Api.Query(Device, Code, Output, Size, &Bytes);
  Error = Result ? ERROR_SUCCESS : GetLastError();
  AegisNTDriverTrace::Record("diagnose.ioctl.return", Code, Result, Error, Bytes);
  Report("ioctl code=0x%08lX ok=%u win32=%lu bytes=%lu expected=%lu",
         Code, Result != FALSE, Error, Bytes, Size);
  return Result != FALSE;
}

bool PrintStatus(const VT_STATUS_OUTPUT &Status, DWORD Bytes) {
  if (Bytes < sizeof(Status) || Status.Size != sizeof(Status) ||
      Status.Version != VT_PROTOCOL_VERSION) {
    Report("status.protocol invalid bytes=%lu size=%lu version=%lu",
           Bytes, Status.Size, Status.Version);
    return false;
  }
  Report("status.protocol supported=1 version=%lu size=%lu", Status.Version,
         Status.Size);
  Report("status cpu_count=%lu active=%lu vmx_supported=%lu ept_enabled=%lu "
         "ept_hooks=%lu last_status=0x%08lX", Status.CpuCount,
         Status.ActiveCpuCount, Status.VmxSupported, Status.EptEnabled,
         Status.EptHookCount, static_cast<ULONG>(Status.LastStatus));
  Report("status counters vmexit=%llu cpuid=%llu ept_violation=%llu "
         "ept_flip=%llu ept_pointer=0x%016llX", Status.VmExitCount,
         Status.CpuidExitCount, Status.EptViolationCount, Status.EptFlipCount,
         Status.EptPointer);
  for (ULONG Index = 0; Index < std::min<ULONG>(Status.CpuCount, VT_MAX_CPUS);
       ++Index)
    Report("status.cpu index=%lu state=%lu status=0x%08lX", Index,
           Status.CpuState[Index], static_cast<ULONG>(Status.CpuStatus[Index]));
  return true;
}

bool PrintDiagnostics(const VT_DIAGNOSTICS_OUTPUT &Output, DWORD Bytes) {
  if (Bytes < sizeof(Output) || Output.Size != sizeof(Output) ||
      Output.Version != VT_DIAGNOSTICS_VERSION ||
      Output.CpuCapacity > VT_DIAGNOSTICS_MAX_CPUS) {
    Report("diagnostics.protocol invalid bytes=%lu size=%u version=%u capacity=%u",
           Bytes, Output.Size, Output.Version, Output.CpuCapacity);
    return false;
  }
  char Build[sizeof(Output.Build) + 1]{};
  memcpy(Build, Output.Build, sizeof(Output.Build));
  for (char &Character : Build)
    if (Character != '\0' && (Character < 32 || Character > 126)) Character = '?';
  Report("diagnostics.protocol supported=1 version=%u size=%u driver.build=%s",
         Output.Version, Output.Size, Build);
  Report("diagnostics flags=0x%08X best_effort=%u cpu_migrated=%u cpus_truncated=%u",
         Output.Flags, (Output.Flags & VT_DIAGNOSTICS_FLAG_BEST_EFFORT) != 0,
         (Output.Flags & VT_DIAGNOSTICS_FLAG_CPU_MIGRATED) != 0,
         (Output.Flags & VT_DIAGNOSTICS_FLAG_CPUS_TRUNCATED) != 0);
  Report("diagnostics current_cpu=%u current_group=%u end_cpu=%u end_group=%u "
         "groups=%u total_cpu=%u configured=%u active=%u capacity=%u irql=%u "
         "startup_phase=%u last_status=0x%08X", Output.CurrentCpu,
         Output.CurrentGroup, Output.EndCpu, Output.EndGroup, Output.GroupCount,
         Output.CpuCount, Output.ConfiguredCpuCount, Output.ActiveCpuCount,
         Output.CpuCapacity, Output.CurrentIrql, Output.StartupPhase,
         static_cast<unsigned>(Output.LastStatus));
  Report("diagnostics cpuid1.eax=0x%08X ebx=0x%08X ecx=0x%08X edx=0x%08X "
         "cr0=0x%016llX cr4=0x%016llX", Output.Cpuid1[0], Output.Cpuid1[1],
         Output.Cpuid1[2], Output.Cpuid1[3], static_cast<unsigned long long>(Output.Cr0),
         static_cast<unsigned long long>(Output.Cr4));
  char Hypervisor[13]{};
  memcpy(Hypervisor, &Output.HypervisorCpuid0[1], 4);
  memcpy(Hypervisor + 4, &Output.HypervisorCpuid0[2], 4);
  memcpy(Hypervisor + 8, &Output.HypervisorCpuid0[3], 4);
  for (char &Character : Hypervisor)
    if (Character != '\0' && (Character < 32 || Character > 126)) Character = '?';
  Report("diagnostics.hypervisor present=%u vendor=%s max_leaf=0x%08X "
         "interface=0x%08X hv1=%u", (Output.Cpuid1[2] >> 31) & 1u,
         Hypervisor, Output.HypervisorCpuid0[0], Output.HypervisorCpuid1[0],
         Output.HypervisorCpuid1[0] == 0x31237648u);
  Report("diagnostics.hypervisor cpuid0.eax=0x%08X ebx=0x%08X ecx=0x%08X "
         "edx=0x%08X cpuid1.eax=0x%08X ebx=0x%08X ecx=0x%08X edx=0x%08X",
         Output.HypervisorCpuid0[0], Output.HypervisorCpuid0[1],
         Output.HypervisorCpuid0[2], Output.HypervisorCpuid0[3],
         Output.HypervisorCpuid1[0], Output.HypervisorCpuid1[1],
         Output.HypervisorCpuid1[2], Output.HypervisorCpuid1[3]);
  Report("diagnostics counters vmexit=%llu cpuid=%llu msr_readable_mask=0x%016llX",
         static_cast<unsigned long long>(Output.VmExitCount),
         static_cast<unsigned long long>(Output.CpuidExitCount),
         static_cast<unsigned long long>(Output.MsrReadableMask));
  const char *Names[VT_DIAGNOSTICS_MSR_COUNT] = {
      "FEATURE_CONTROL", "VMX_BASIC", "LEGACY_PIN", "LEGACY_PROC", "LEGACY_EXIT",
      "LEGACY_ENTRY", "SECONDARY_PROC", "TRUE_PIN", "TRUE_PROC", "TRUE_EXIT",
      "TRUE_ENTRY", "EPT_VPID_CAP", "CR0_FIXED0", "CR0_FIXED1", "CR4_FIXED0",
      "CR4_FIXED1", "VMX_MISC", "VMCS_ENUM"};
  for (unsigned Index = 0; Index < VT_DIAGNOSTICS_MSR_COUNT; ++Index)
    Report("diagnostics.msr index=%u name=%s id=0x%08X readable=%u value=0x%016llX",
           Index, Names[Index], Output.Msr[Index].Id,
           (Output.MsrReadableMask & (1ull << Index)) != 0,
           static_cast<unsigned long long>(Output.Msr[Index].Value));
  for (unsigned Index = 0; Index < Output.CpuCapacity; ++Index) {
    const auto &Cpu = Output.Cpu[Index];
    Report("diagnostics.cpu slot=%u index=%u state=%u status=0x%08X startup_phase=%u "
           "exit_phase=%u vmexit=%llu last_exit=0x%016llX guest_rip=0x%016llX "
           "qualification=0x%016llX instruction_error=0x%016llX guest_rcx=0x%016llX",
           Index, Cpu.Index,
           Cpu.State, static_cast<unsigned>(Cpu.FailStatus), Cpu.StartupPhase,
           Cpu.ExitPhase, static_cast<unsigned long long>(Cpu.ExitCount),
           static_cast<unsigned long long>(Cpu.LastExitReason),
           static_cast<unsigned long long>(Cpu.LastGuestRip),
           static_cast<unsigned long long>(Cpu.LastQualification),
           static_cast<unsigned long long>(Cpu.LastVmInstructionError),
           static_cast<unsigned long long>(Cpu.LastGuestRcx));
  }
  return true;
}

int RunStatus(const DeviceApi &Api = NativeApi) {
  PrintPlatform();
  if (!AegisNTDriverTrace::Record("diagnose.device-open.begin")) return 2;
  HANDLE Device = Api.Open();
  const DWORD OpenError = Device == INVALID_HANDLE_VALUE ? GetLastError() : 0;
  AegisNTDriverTrace::Record("diagnose.device-open.return", 0,
                            Device != INVALID_HANDLE_VALUE, OpenError);
  if (Device == INVALID_HANDLE_VALUE) {
    Report("device unavailable win32=%lu; existing driver required; no driver loaded",
           OpenError);
    return 3;
  }
  DWORD Bytes = 0, Error = 0;
  bool AnyValid = false;
  VT_DIAGNOSTICS_OUTPUT Diagnostics{};
  // 扩展快照不会获取驱动的 VT 管理互斥体。
  // 应优先使用它，这样进行中的启动就不会在旧的状态处理程序中
  // 阻塞这个只读工具。仅当设备拒绝此不受支持的操作时才回退；
  // 数据格式错误或其他失败属于真实错误。
  if (Query(Api, Device, IOCTL_VT_DIAGNOSTICS, &Diagnostics, sizeof(Diagnostics),
            Bytes, Error)) {
    AnyValid = PrintDiagnostics(Diagnostics, Bytes);
  } else {
    const bool Unsupported = Error == ERROR_INVALID_FUNCTION ||
                             Error == ERROR_NOT_SUPPORTED;
    Report("diagnostics.protocol supported=0 win32=%lu legacy_fallback=%u",
           Error, Unsupported);
    if (Unsupported) {
      VT_STATUS_OUTPUT Status{};
      if (Query(Api, Device, IOCTL_VT_QUERY_STATUS, &Status, sizeof(Status),
                Bytes, Error))
        AnyValid = PrintStatus(Status, Bytes);
      else
        Report("status.protocol supported=0 win32=%lu", Error);
    }
  }

  AegisNTDriverTrace::Record("diagnose.device-close.begin");
  const BOOL Closed = Api.Close(Device);
  const DWORD CloseError = Closed ? ERROR_SUCCESS : GetLastError();
  AegisNTDriverTrace::Record("diagnose.device-close.return", 0, Closed, CloseError);
  Report("device closed=%u win32=%lu", Closed != FALSE, CloseError);
  if (AegisNTDriverTrace::Error() != ERROR_SUCCESS) return 2;
  return AnyValid && Closed ? 0 : 4;
}
} // 命名空间 VtDiagnose

int wmain(int Argc, wchar_t **Argv) {
  if (Argc == 2 && (wcscmp(Argv[1], L"--help") == 0 ||
                    wcscmp(Argv[1], L"-h") == 0)) {
    printf("VtDiagnose --status\n"
           "Queries only an already-loaded \\\\.\\AegisCore device.\n"
           "Saves a flushed log beside the executable in Data\\Operations.\n"
           "Never loads a driver or enables VMX.\n");
    return 0;
  }
  if (Argc != 2 || wcscmp(Argv[1], L"--status") != 0) {
    fprintf(stderr, "Usage: VtDiagnose --status | --help\n");
    return 1;
  }
  if (!AegisNTDriverTrace::Initialize()) {
    fprintf(stderr, "Cannot commit diagnostic log (Win32 %lu).\n",
            AegisNTDriverTrace::Error());
    return 2;
  }
  const std::wstring LogPath = AegisNTDriverTrace::Path();
  // 对管道/重定向使用 UTF-8，并避免混用 CRT 的宽/窄 stdout。
  int Size = WideCharToMultiByte(CP_UTF8, 0, LogPath.c_str(), -1, nullptr, 0,
                                 nullptr, nullptr);
  std::string Utf8Path(Size > 0 ? Size : 1, '\0');
  if (Size > 0)
    WideCharToMultiByte(CP_UTF8, 0, LogPath.c_str(), -1, Utf8Path.data(), Size,
                        nullptr, nullptr);
  printf("VT diagnostic log: %s\n", Utf8Path.c_str());
  fflush(stdout);
  return VtDiagnose::RunStatus();
}
