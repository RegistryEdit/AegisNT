#pragma once

#include <windows.h>
#include <winternl.h>
#include <winioctl.h>

// 保留版本 1 的状态 ABI，供现有驱动与独立 CLI 使用。
#define IOCTL_VT_QUERY_STATUS \
  CTL_CODE(0x8000u, 0x897u, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_VT_SELFTEST \
  CTL_CODE(0x8000u, 0x898u, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_VT_ENABLE \
  CTL_CODE(0x8000u, 0x899u, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_VT_DISABLE \
  CTL_CODE(0x8000u, 0x89Au, METHOD_BUFFERED, FILE_ANY_ACCESS)

#define VT_PROTOCOL_VERSION 1u
#define VT_MAX_CPUS 64
#define VT_CPU_OFF 0u
#define VT_CPU_ACTIVE 1u
#define VT_CPU_FAILED 2u

#pragma pack(push, 8)
typedef struct _VT_STATUS_OUTPUT {
  ULONG Size;
  ULONG Version;
  ULONG CpuCount;
  ULONG ActiveCpuCount;
  ULONG VmxSupported;
  ULONG EptEnabled;
  ULONG EptHookCount;
  ULONG Reserved1;
  ULONG64 EptPointer;
  ULONG64 EptViolationCount;
  ULONG64 EptFlipCount;
  ULONG64 VmExitCount;
  ULONG64 CpuidExitCount;
  NTSTATUS LastStatus;
  ULONG Reserved2;
  ULONG CpuState[VT_MAX_CPUS];
  NTSTATUS CpuStatus[VT_MAX_CPUS];
} VT_STATUS_OUTPUT, *PVT_STATUS_OUTPUT;
#pragma pack(pop)

static_assert(sizeof(VT_STATUS_OUTPUT) == 592, "VT_STATUS_OUTPUT ABI mismatch");
static_assert(IOCTL_VT_QUERY_STATUS == 0x8000225Cu, "VT query IOCTL ABI mismatch");
