#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <QString>
#include <QThread>
#include <QThreadPool>

#include <QtCore/qt_windows.h>

#include <algorithm>
#include <array>

#ifdef min
#undef min
#endif
#ifdef max
#undef max
#endif

#ifndef PROCESS_POWER_THROTTLING_CURRENT_VERSION
#define PROCESS_POWER_THROTTLING_CURRENT_VERSION 1
typedef struct _PROCESS_POWER_THROTTLING_STATE {
  ULONG Version;
  ULONG ControlMask;
  ULONG StateMask;
} PROCESS_POWER_THROTTLING_STATE, *PPROCESS_POWER_THROTTLING_STATE;
#endif

#ifndef PROCESS_POWER_THROTTLING_EXECUTION_SPEED
#define PROCESS_POWER_THROTTLING_EXECUTION_SPEED 0x1
#endif

#ifndef PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION
#define PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION 0x4
#endif

#ifndef PROCESS_POWER_THROTTLING_VALID_FLAGS
#define PROCESS_POWER_THROTTLING_VALID_FLAGS                             \
  (PROCESS_POWER_THROTTLING_EXECUTION_SPEED |                            \
   PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION)
#endif

namespace AegisNT {

inline constexpr char PerformancePolicySection[] = "Performance";
inline constexpr char PerformancePolicyKey[] = "Policy";
inline constexpr char PerformanceCpuCapacityKey[] = "CpuCapacityOverride";
inline constexpr int DefaultPerformancePolicyIndex = 1;
inline constexpr int KPerformancePolicyMaxCpuCapacity = 32;

inline int PerformancePolicyCpuCapacity() {
  const int Ideal = QThread::idealThreadCount();
  return (std::max)(1, Ideal > 0 ? Ideal : 4);
}

inline QThreadPool *OperationWorkerPool() {
  static QThreadPool Pool;
  return &Pool;
}

struct PerformancePolicyOption {
  const char *Key;
  const char *Label;
  const char *Description;
};

inline constexpr std::array<PerformancePolicyOption, 3>
    PerformancePolicyOptions{{
        {"power_saving", "Power saving",
         "Lowers process CPU priority and limits operation tasks to one worker."},
        {"balanced", "Balanced",
         "Uses default CPU priority and a moderate operation task pool limit."},
        {"performance", "Performance first",
         "Raises process CPU priority and allows more operation tasks to run in parallel."},
    }};

inline int PerformancePolicyIndex(const QString &Key) {
  for (int Index = 0; Index < static_cast<int>(PerformancePolicyOptions.size());
       ++Index) {
    if (Key == QLatin1String(PerformancePolicyOptions[Index].Key))
      return Index;
  }
  return DefaultPerformancePolicyIndex;
}

inline int BalancedPerformancePolicyWorkerLimit(int BalancedLimit) {
  const int Limit = (std::max)(1, BalancedLimit);
  return (std::min)(8, (std::max)(1, (Limit + 1) / 2));
}

inline int PerformancePolicyWorkerLimit(int PolicyIndex, int BalancedLimit) {
  const int Limit = (std::max)(1, BalancedLimit);
  if (PolicyIndex == 0)
    return 1;
  if (PolicyIndex == 2)
    return (std::min)(32, (std::max)(Limit + 1, Limit * 2));
  return BalancedPerformancePolicyWorkerLimit(Limit);
}

inline int ConfiguredPerformanceCpuCapacity(int Override) {
  Override = (std::clamp)(Override, 0, KPerformancePolicyMaxCpuCapacity);
  return Override > 0 ? Override : PerformancePolicyCpuCapacity();
}

inline int ConfiguredPerformanceWorkerLimit(int PolicyIndex, int Override) {
  return PerformancePolicyWorkerLimit(
      PolicyIndex, ConfiguredPerformanceCpuCapacity(Override));
}

struct ApplicationPerformancePolicyResult {
  bool Applied = false;
  bool EcoQoSAvailable = false;
  DWORD ErrorCode = ERROR_SUCCESS;
  DWORD RollbackErrorCode = ERROR_SUCCESS;
};

inline ApplicationPerformancePolicyResult
ApplyApplicationPerformancePolicy(const QString &Key,
                                 bool ApplyProcessSettings = true,
                                 int CpuCapacityOverride = 0) {
  const int PolicyIndex = PerformancePolicyIndex(Key);
  if (Key != QLatin1String(PerformancePolicyOptions[PolicyIndex].Key))
    return {false, false, ERROR_INVALID_PARAMETER};

  struct InitialProcessState {
    bool Captured = false;
    DWORD Priority = NORMAL_PRIORITY_CLASS;
    bool EcoQoSAvailable = false;
    DWORD EcoQoSControlMask = 0;
    DWORD EcoQoSStateMask = 0;
  };
  static InitialProcessState Initial;

  const DWORD PreviousPriority =
      ApplyProcessSettings ? GetPriorityClass(GetCurrentProcess()) : 0;
  if (ApplyProcessSettings && !PreviousPriority)
    return {false, false, GetLastError()};

  const HMODULE Kernel = GetModuleHandleW(L"kernel32.dll");
  using ProcessInfoFunction = BOOL(WINAPI *)(HANDLE, PROCESS_INFORMATION_CLASS,
                                              LPVOID, DWORD);
  const auto QueryInformation = reinterpret_cast<ProcessInfoFunction>(
      GetProcAddress(Kernel, "GetProcessInformation"));
  const auto SetInformation = reinterpret_cast<ProcessInfoFunction>(
      GetProcAddress(Kernel, "SetProcessInformation"));
  constexpr DWORD ExecutionSpeed =
      PROCESS_POWER_THROTTLING_EXECUTION_SPEED;

  PROCESS_POWER_THROTTLING_STATE PreviousPowerState{};
  bool PowerStateWasQueried = false;
  bool EcoQoSAvailable = ApplyProcessSettings && QueryInformation &&
                         SetInformation &&
                         (!Initial.Captured || Initial.EcoQoSAvailable);
  if (EcoQoSAvailable) {
    PreviousPowerState.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
    if (!QueryInformation(GetCurrentProcess(),
                          ProcessPowerThrottling,
                          &PreviousPowerState, sizeof(PreviousPowerState))) {
      const DWORD ErrorCode = GetLastError();
      const bool Unsupported = ErrorCode == ERROR_NOT_SUPPORTED ||
                               ErrorCode == ERROR_INVALID_FUNCTION ||
                               ErrorCode == ERROR_INVALID_PARAMETER;
      if (!Unsupported)
        return {false, false, ErrorCode};
      EcoQoSAvailable = false;
    } else {
      PowerStateWasQueried = true;
    }
  }
  if (ApplyProcessSettings && Initial.Captured && Initial.EcoQoSAvailable &&
      !PowerStateWasQueried)
    return {false, false, GetLastError(), ERROR_SUCCESS};

  const int PreviousWorkerLimit = OperationWorkerPool()->maxThreadCount();
  const int ConfiguredCapacity =
      ConfiguredPerformanceCpuCapacity(CpuCapacityOverride);

  const auto Fail = [&](DWORD ErrorCode, bool RestorePowerState = true) {
    DWORD RollbackErrorCode = ERROR_SUCCESS;
    if (ApplyProcessSettings && PreviousPriority &&
        !SetPriorityClass(GetCurrentProcess(), PreviousPriority))
      RollbackErrorCode = GetLastError();
    if (RestorePowerState && PowerStateWasQueried && SetInformation) {
      PROCESS_POWER_THROTTLING_STATE RestoreState = PreviousPowerState;
      RestoreState.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
      if (!SetInformation(GetCurrentProcess(), ProcessPowerThrottling,
                          &RestoreState, sizeof(RestoreState)) &&
          RollbackErrorCode == ERROR_SUCCESS)
        RollbackErrorCode = GetLastError();
    }
    OperationWorkerPool()->setMaxThreadCount(PreviousWorkerLimit);
    return ApplicationPerformancePolicyResult{
        false, PowerStateWasQueried, ErrorCode, RollbackErrorCode};
  };

  if (!Initial.Captured) {
    Initial.Priority = PreviousPriority;
    Initial.EcoQoSAvailable = EcoQoSAvailable;
    if (PowerStateWasQueried) {
      Initial.EcoQoSControlMask = PreviousPowerState.ControlMask;
      Initial.EcoQoSStateMask = PreviousPowerState.StateMask;
    }
  }

  if (ApplyProcessSettings) {
    DWORD TargetPriority = Initial.Priority;
    if (PolicyIndex == 0)
      TargetPriority = BELOW_NORMAL_PRIORITY_CLASS;
    else if (PolicyIndex == 2)
      TargetPriority = ABOVE_NORMAL_PRIORITY_CLASS;
    if (!SetPriorityClass(GetCurrentProcess(), TargetPriority))
      return {false, EcoQoSAvailable, GetLastError()};
  }

  if (EcoQoSAvailable) {
    PROCESS_POWER_THROTTLING_STATE TargetPowerState = PreviousPowerState;
    TargetPowerState.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
    if (PolicyIndex == DefaultPerformancePolicyIndex) {
      TargetPowerState.ControlMask =
          (TargetPowerState.ControlMask & ~ExecutionSpeed) |
          (Initial.EcoQoSControlMask & ExecutionSpeed);
      TargetPowerState.StateMask =
          (TargetPowerState.StateMask & ~ExecutionSpeed) |
          (Initial.EcoQoSStateMask & ExecutionSpeed);
    } else {
      TargetPowerState.ControlMask |= ExecutionSpeed;
      if (PolicyIndex == 0)
        TargetPowerState.StateMask |= ExecutionSpeed;
      else
        TargetPowerState.StateMask &= ~ExecutionSpeed;
    }

    if (!SetInformation(GetCurrentProcess(),
                        ProcessPowerThrottling,
                        &TargetPowerState, sizeof(TargetPowerState))) {
      const DWORD ErrorCode = GetLastError();
      const bool NewlyDiscoveredUnsupported =
          !Initial.Captured &&
          (ErrorCode == ERROR_NOT_SUPPORTED ||
           ErrorCode == ERROR_INVALID_FUNCTION ||
           ErrorCode == ERROR_INVALID_PARAMETER);
      if (NewlyDiscoveredUnsupported) {
        EcoQoSAvailable = false;
        Initial.EcoQoSAvailable = false;
      } else {
        return Fail(ErrorCode);
      }
    }
  }

  OperationWorkerPool()->setMaxThreadCount(
      PerformancePolicyWorkerLimit(PolicyIndex, ConfiguredCapacity));

  Initial.Captured = true;
  if (!EcoQoSAvailable) {
    return {true, false, ERROR_NOT_SUPPORTED};
  }
  PROCESS_POWER_THROTTLING_STATE VerifyState{};
  VerifyState.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
  if (!QueryInformation(GetCurrentProcess(),
                        ProcessPowerThrottling,
                        &VerifyState, sizeof(VerifyState)))
    return Fail(GetLastError());
  const bool TargetThrottleEnabled =
      PolicyIndex == 0 ||
      (PolicyIndex == DefaultPerformancePolicyIndex &&
       (Initial.EcoQoSControlMask & Initial.EcoQoSStateMask &
        ExecutionSpeed) != 0);
  const bool VerifyControl =
      (VerifyState.ControlMask & ExecutionSpeed) != 0;
  const bool VerifyStateMask = (VerifyState.StateMask & ExecutionSpeed) != 0;
  const bool StateMatches = PolicyIndex == DefaultPerformancePolicyIndex
                                ? VerifyControl ==
                                          ((Initial.EcoQoSControlMask &
                                            ExecutionSpeed) != 0) &&
                                      VerifyStateMask ==
                                          ((Initial.EcoQoSStateMask &
                                            ExecutionSpeed) != 0)
                                : VerifyControl &&
                                      VerifyStateMask == TargetThrottleEnabled;
  if (!StateMatches)
    return Fail(ERROR_INVALID_STATE);
  return {true, true, ERROR_SUCCESS};
}

} // namespace AegisNT
