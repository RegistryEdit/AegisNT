#pragma once

#include <windows.h>

namespace AegisNT {

struct ProcessEfficiencyState {
  bool Available = false;
  bool Enabled = false;
  DWORD ErrorCode = ERROR_SUCCESS;
};

inline ProcessEfficiencyState QueryProcessEfficiencyMode(HANDLE Process) {
  ProcessEfficiencyState Result;
  DWORD ExitCode = 0;
  if (!GetExitCodeProcess(Process, &ExitCode)) {
    Result.ErrorCode = GetLastError();
    return Result;
  }
  if (ExitCode != STILL_ACTIVE) {
    Result.ErrorCode = ERROR_PROCESS_ABORTED;
    return Result;
  }
  const auto QueryInformation = reinterpret_cast<decltype(&GetProcessInformation)>(
      GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "GetProcessInformation"));
  if (!QueryInformation) {
    Result.ErrorCode = ERROR_NOT_SUPPORTED;
    return Result;
  }

  PROCESS_POWER_THROTTLING_STATE State{};
  State.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
  if (!QueryInformation(Process, ProcessPowerThrottling, &State, sizeof(State))) {
    Result.ErrorCode = GetLastError();
    return Result;
  }
  Result.Available = true;
  Result.Enabled =
      (State.ControlMask & State.StateMask &
       PROCESS_POWER_THROTTLING_EXECUTION_SPEED) != 0;
  return Result;
}

inline ProcessEfficiencyState QueryProcessEfficiencyMode(DWORD Pid) {
  HANDLE Process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, Pid);
  if (!Process)
    return {false, false, GetLastError()};
  const ProcessEfficiencyState Result = QueryProcessEfficiencyMode(Process);
  CloseHandle(Process);
  return Result;
}

inline const char *FormatProcessEfficiencyMode(const ProcessEfficiencyState &State) {
  return State.Available ? (State.Enabled ? "Enabled" : "Disabled") : "Unavailable";
}

// Task Manager 的效率模式：ZZKEEP0002170000ZZ + Idle 优先级。关闭时仅恢复 Idle
// 优先级为 Normal，保留用户设置的其他优先级及其他电源节流位。
// 第二步失败时恢复原优先级，并将回滚错误单独交给前端报告。
inline bool SetProcessEfficiencyMode(DWORD Pid, bool Enabled, DWORD &ErrorCode,
                                     DWORD &RollbackError) {
  ErrorCode = ERROR_SUCCESS;
  RollbackError = ERROR_SUCCESS;
  const HMODULE Kernel = GetModuleHandleW(L"kernel32.dll");
  const auto QueryInformation = reinterpret_cast<decltype(&GetProcessInformation)>(
      GetProcAddress(Kernel, "GetProcessInformation"));
  const auto SetInformation = reinterpret_cast<decltype(&SetProcessInformation)>(
      GetProcAddress(Kernel, "SetProcessInformation"));
  if (!QueryInformation || !SetInformation) {
    ErrorCode = ERROR_NOT_SUPPORTED;
    return false;
  }

  HANDLE Process = OpenProcess(
      PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_SET_INFORMATION, FALSE, Pid);
  if (!Process) {
    ErrorCode = GetLastError();
    return false;
  }

  DWORD ExitCode = 0;
  if (!GetExitCodeProcess(Process, &ExitCode)) {
    ErrorCode = GetLastError();
    CloseHandle(Process);
    return false;
  }
  if (ExitCode != STILL_ACTIVE) {
    ErrorCode = ERROR_PROCESS_ABORTED;
    CloseHandle(Process);
    return false;
  }

  PROCESS_POWER_THROTTLING_STATE State{};
  State.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
  if (!QueryInformation(Process, ProcessPowerThrottling, &State, sizeof(State))) {
    ErrorCode = GetLastError();
    CloseHandle(Process);
    return false;
  }
  const DWORD PreviousPriority = GetPriorityClass(Process);
  if (PreviousPriority == 0) {
    ErrorCode = GetLastError();
    CloseHandle(Process);
    return false;
  }
  const DWORD Priority = Enabled ? IDLE_PRIORITY_CLASS
                                : PreviousPriority == IDLE_PRIORITY_CLASS
                                      ? NORMAL_PRIORITY_CLASS : PreviousPriority;
  const bool PriorityChanged = Priority != PreviousPriority;
  if (PriorityChanged && !SetPriorityClass(Process, Priority)) {
    ErrorCode = GetLastError();
    CloseHandle(Process);
    return false;
  }

  State.ControlMask |= PROCESS_POWER_THROTTLING_EXECUTION_SPEED;
  if (Enabled)
    State.StateMask |= PROCESS_POWER_THROTTLING_EXECUTION_SPEED;
  else
    State.StateMask &= ~PROCESS_POWER_THROTTLING_EXECUTION_SPEED;
  const bool Success =
      SetInformation(Process, ProcessPowerThrottling, &State, sizeof(State)) != FALSE;
  if (!Success) {
    ErrorCode = GetLastError();
    if (PriorityChanged && !SetPriorityClass(Process, PreviousPriority))
      RollbackError = GetLastError();
  }
  CloseHandle(Process);
  return Success;
}

} // 命名空间 AegisNT
