#pragma once
#include <Windows.h>
#include "../../Drivers/Ring0Core/Include/Protocol/VtDebugger.h"
#include <QJsonArray>
#include <QJsonObject>
#include <QString>

namespace AegisNT::KernelDriver {
inline bool Valid(const VT_DEBUGGER_OUTPUT &Value, DWORD Bytes) {
    return Bytes == sizeof(Value) && Value.Size == sizeof(Value) &&
        Value.Version == VT_DEBUGGER_VERSION && Value.CpuCount <= 64 &&
        Value.BreakpointCount <= VT_DEBUGGER_MAX_BREAKPOINTS &&
        Value.State <= VT_DEBUGGER_FAILED;
}
inline bool Query(VT_DEBUGGER_OUTPUT &Value, QString &Error) {
    const auto Device = CreateFileW(L"\\\\.\\AegisCore", GENERIC_READ | GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (Device == INVALID_HANDLE_VALUE) {
        Error = QString("Ring0Core device is unavailable (Windows error %1). Load the existing signed Ring0Core driver from the Driver page.").arg(GetLastError());
        return false;
    }
    VT_DEBUGGER_QUERY Input{sizeof(Input), VT_DEBUGGER_VERSION};
    DWORD Bytes = 0;
    const BOOL Ok = DeviceIoControl(Device, IOCTL_VT_DEBUGGER_QUERY, &Input, sizeof(Input),
        &Value, sizeof(Value), &Bytes, nullptr);
    const DWORD Code = Ok ? ERROR_SUCCESS : GetLastError();
    CloseHandle(Device);
    if (!Ok || !Valid(Value, Bytes)) {
        Error = Ok ? QString("Ring0Core returned an incompatible debugger protocol.") :
            QString("Ring0Core debugger query failed (Windows error %1). The loaded driver may predate debugger support.").arg(Code);
        return false;
    }
    return true;
}
inline QJsonArray Blockers(uint64_t Mask) {
    QJsonArray Result;
    const char *Messages[] = {
        "The shared Ring0Core VT engine is not active.",
        "Independent VMX-root memory and exception handling are not verified.",
        "Complete CPU and XSTATE restoration is not verified.",
        "All-CPU stop and resume rendezvous is not verified.",
        "Current GPU scanout ownership and restoration are not verified.",
        "Shared USB keyboard transport and restoration are not verified.",
        "Hardware breakpoint and INT3 publication are not verified.",
        "Independent root clock and timeout recovery are not verified."
    };
    for (unsigned Index = 0; Index < 8; ++Index)
        if (Mask & (uint64_t{1} << Index)) Result.append(QString::fromUtf8(Messages[Index]));
    if (Mask & ~uint64_t{0xff}) Result.append("Driver reports additional unsupported platform requirements.");
    return Result;
}
inline QJsonObject Describe(const VT_DEBUGGER_OUTPUT &Value) {
    QJsonArray Breakpoints;
    const char *Kinds[] = {"software", "hardwareExecute", "hardwareWrite", "hardwareReadWrite"};
    for (uint32_t Index = 0; Index < Value.BreakpointCount; ++Index) {
        const auto &Breakpoint = Value.Breakpoints[Index];
        Breakpoints.append(QJsonObject{{"id", QString::number(Breakpoint.Id)},
            {"address", QString("0x%1").arg(qulonglong(Breakpoint.Address), 16, 16, QLatin1Char('0'))},
            {"type", Breakpoint.Kind < 4 ? Kinds[Breakpoint.Kind] : "unknown"},
            {"length", int(Breakpoint.Length)}, {"enabled", bool(Breakpoint.Enabled)},
            {"state", Breakpoint.State == VT_DEBUGGER_BREAKPOINT_INSTALLED ? "installed" :
                Breakpoint.State == VT_DEBUGGER_BREAKPOINT_CONFLICT ? "conflict" : "staged"}});
    }
    return {{"driverAvailable", true}, {"driver", "Ring0Core.sys"},
        {"armed", Value.State == VT_DEBUGGER_RUNNING || Value.State == VT_DEBUGGER_STOPPED},
        {"coherent", bool(Value.CoherentContext)}, {"realtimeVerified", false},
        {"sessionGeneration", QString::number(Value.SessionGeneration)},
        {"stopGeneration", QString::number(Value.StopEpoch)},
        {"contextRevision", QString::number(Value.ContextRevision)},
        {"logicalCpus", int(Value.CpuCount)}, {"implemented", QString::number(Value.Implemented)},
        {"readinessFailures", QString::number(Value.MissingProofs)},
        {"blockers", Blockers(Value.MissingProofs)}, {"breakpoints", Breakpoints}};
}
}
