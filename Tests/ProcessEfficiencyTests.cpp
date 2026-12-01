#include <windows.h>
#include <cassert>
#include <cstring>
#include <iostream>
#include <string>

bool RejectPowerChange = false;

BOOL WINAPI RejectProcessInformation(HANDLE, PROCESS_INFORMATION_CLASS,
                                     LPVOID, DWORD) {
  SetLastError(ERROR_ACCESS_DENIED);
  return FALSE;
}

FARPROC ResolveTestProcessFunction(HMODULE Module, LPCSTR Name) {
  if (RejectPowerChange && std::strcmp(Name, "SetProcessInformation") == 0)
    return reinterpret_cast<FARPROC>(&RejectProcessInformation);
  return GetProcAddress(Module, Name);
}

#define GetProcAddress ResolveTestProcessFunction
#include "../Platform/ProcessEfficiency.h"
#undef GetProcAddress

int wmain(int Argc, wchar_t **Argv) {
  if (Argc == 2 && std::wstring(Argv[1]) == L"--child") {
    Sleep(INFINITE);
    return 0;
  }
  wchar_t Path[MAX_PATH]{};
  assert(GetModuleFileNameW(nullptr, Path, MAX_PATH) != 0);
  std::wstring Command = L"\"" + std::wstring(Path) + L"\" --child";
  STARTUPINFOW Startup{sizeof(Startup)};
  PROCESS_INFORMATION Child{};
  HANDLE Job = CreateJobObjectW(nullptr, nullptr);
  assert(Job);
  JOBOBJECT_EXTENDED_LIMIT_INFORMATION Limits{};
  Limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
  assert(SetInformationJobObject(Job, JobObjectExtendedLimitInformation,
                                 &Limits, sizeof(Limits)));
  assert(CreateProcessW(Path, Command.data(), nullptr, nullptr, FALSE,
                        CREATE_NO_WINDOW | CREATE_SUSPENDED, nullptr, nullptr,
                        &Startup, &Child));
  assert(AssignProcessToJobObject(Job, Child.hProcess));

  const auto Initial = AegisNT::QueryProcessEfficiencyMode(Child.dwProcessId);
  assert(Initial.Available);
  assert(std::strcmp(AegisNT::FormatProcessEfficiencyMode({}), "Unavailable") == 0);
  PROCESS_POWER_THROTTLING_STATE Original{};
  Original.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
  assert(GetProcessInformation(Child.hProcess, ProcessPowerThrottling,
                               &Original, sizeof(Original)));
#ifdef PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION
  Original.ControlMask |= PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION;
  Original.StateMask |= PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION;
  assert(SetProcessInformation(Child.hProcess, ProcessPowerThrottling,
                               &Original, sizeof(Original)));
#endif

  DWORD ErrorCode = ERROR_SUCCESS;
  DWORD RollbackError = ERROR_SUCCESS;
  for (int Attempt = 0; Attempt < 8; ++Attempt) {
    assert(AegisNT::SetProcessEfficiencyMode(Child.dwProcessId, true,
                                             ErrorCode, RollbackError));
    auto State = AegisNT::QueryProcessEfficiencyMode(Child.dwProcessId);
    assert(State.Available && State.Enabled);
    assert(GetPriorityClass(Child.hProcess) == IDLE_PRIORITY_CLASS);
    assert(ErrorCode == ERROR_SUCCESS && RollbackError == ERROR_SUCCESS);
    assert(std::strcmp(AegisNT::FormatProcessEfficiencyMode(State), "Enabled") == 0);
    assert(AegisNT::SetProcessEfficiencyMode(Child.dwProcessId, false,
                                             ErrorCode, RollbackError));
    State = AegisNT::QueryProcessEfficiencyMode(Child.hProcess);
    assert(State.Available && !State.Enabled);
    assert(GetPriorityClass(Child.hProcess) == NORMAL_PRIORITY_CLASS);
    assert(std::strcmp(AegisNT::FormatProcessEfficiencyMode(State), "Disabled") == 0);
  }
  PROCESS_POWER_THROTTLING_STATE Final{};
  Final.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
  assert(GetProcessInformation(Child.hProcess, ProcessPowerThrottling,
                               &Final, sizeof(Final)));
  const ULONG OtherBits = ~static_cast<ULONG>(PROCESS_POWER_THROTTLING_EXECUTION_SPEED);
  assert((Original.ControlMask & OtherBits) == (Final.ControlMask & OtherBits));
  assert((Original.StateMask & OtherBits) == (Final.StateMask & OtherBits));
  assert(SetPriorityClass(Child.hProcess, BELOW_NORMAL_PRIORITY_CLASS));
  assert(AegisNT::SetProcessEfficiencyMode(Child.dwProcessId, false,
                                           ErrorCode, RollbackError));
  assert(GetPriorityClass(Child.hProcess) == BELOW_NORMAL_PRIORITY_CLASS);

  RejectPowerChange = true;
  assert(!AegisNT::SetProcessEfficiencyMode(Child.dwProcessId, true,
                                            ErrorCode, RollbackError));
  assert(ErrorCode == ERROR_ACCESS_DENIED && RollbackError == ERROR_SUCCESS);
  assert(GetPriorityClass(Child.hProcess) == BELOW_NORMAL_PRIORITY_CLASS);
  assert(!AegisNT::QueryProcessEfficiencyMode(Child.hProcess).Enabled);
  RejectPowerChange = false;
  assert(AegisNT::SetProcessEfficiencyMode(Child.dwProcessId, true,
                                           ErrorCode, RollbackError));
  RejectPowerChange = true;
  assert(!AegisNT::SetProcessEfficiencyMode(Child.dwProcessId, false,
                                            ErrorCode, RollbackError));
  assert(ErrorCode == ERROR_ACCESS_DENIED && RollbackError == ERROR_SUCCESS);
  assert(GetPriorityClass(Child.hProcess) == IDLE_PRIORITY_CLASS);
  assert(AegisNT::QueryProcessEfficiencyMode(Child.hProcess).Enabled);
  RejectPowerChange = false;

  assert(!AegisNT::QueryProcessEfficiencyMode(DWORD{0}).Available);
  assert(!AegisNT::SetProcessEfficiencyMode(0, true, ErrorCode, RollbackError));
  assert(ErrorCode != ERROR_SUCCESS && RollbackError == ERROR_SUCCESS);
  assert(TerminateProcess(Child.hProcess, 0));
  assert(WaitForSingleObject(Child.hProcess, 5000) == WAIT_OBJECT_0);
  const auto Exited = AegisNT::QueryProcessEfficiencyMode(Child.hProcess);
  assert(!Exited.Available && Exited.ErrorCode != ERROR_SUCCESS);
  assert(!AegisNT::SetProcessEfficiencyMode(Child.dwProcessId, true,
                                            ErrorCode, RollbackError));
  CloseHandle(Child.hThread);
  CloseHandle(Child.hProcess);
  CloseHandle(Job);
  std::cout << "PASS: EcoQoS, priority, flags, rollback, invalid/exited processes\n";
}
