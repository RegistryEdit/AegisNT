#pragma once

// KernelInspectorPg.h - PG 链条状态的表格化显示模型。
// GUI 与 TUI 共用同一份字段名与数值映射，避免两处文案漂移。
// 这里只做只读映射，不调用驱动；输入为 ZZKEEP0001860000ZZ /
// ZZKEEP0001870000ZZ 或字段同名的替身结构（单元测试用）。

#include <QString>
#include <vector>

namespace KernelInspectorPg {

/* 以下枚举镜像驱动侧定义（Pg/ZZKEEP0001880000ZZ.h、Pg/ZZKEEP0001880001ZZ.h）。
   使用页面的 TU 里有 static_assert 校验与 PG_* 宏逐项一致。 */
enum HookId : unsigned long {
  HookBigPool = 0,
  HookIndep = 1,
  HookProtect = 2,
  HookFault = 3,
  HookDpc = 4,
  HookContext = 5,
  HookMax = 6,
};

enum Lifecycle : unsigned long {
  LcOff = 0,
  LcPreparing = 1,
  LcEnabled = 2,
  LcStopping = 3,
};

enum Failure : unsigned long {
  FailNone = 0,
  FailNoIdentity = 1,
  FailNoExport = 2,
  FailNotFound = 3,
  FailAmbiguous = 4,
  FailHookLength = 5,
  FailBehavior = 6,
  FailPteBase = 7,
  FailIdt = 8,
  FailAlloc = 9,
  FailPteWrite = 10,
  FailNxVerify = 11,
  FailBusy = 12,
  FailAbi = 13,
};

// 一行表格数据：Field 为字典键，Value 为状态词或计数，
// Detail 保留原始计数器供复核。
struct Row {
  QString Field;
  QString Value;
  QString Detail;
};

inline QString LifecycleText(unsigned long Value) {
  switch (Value) {
  case LcOff:
    return QStringLiteral("Off");
  case LcPreparing:
    return QStringLiteral("Preparing");
  case LcEnabled:
    return QStringLiteral("Enabled");
  case LcStopping:
    return QStringLiteral("Stopping");
  default:
    return QStringLiteral("Unknown");
  }
}

inline QString FailureText(unsigned long Code) {
  switch (Code) {
  case FailNone:
    return QStringLiteral("None");
  case FailNoIdentity:
    return QStringLiteral("No identity");
  case FailNoExport:
    return QStringLiteral("No export");
  case FailNotFound:
    return QStringLiteral("Not found");
  case FailAmbiguous:
    return QStringLiteral("Ambiguous");
  case FailHookLength:
    return QStringLiteral("Hook length");
  case FailBehavior:
    return QStringLiteral("Behavior mismatch");
  case FailPteBase:
    return QStringLiteral("PTE base");
  case FailIdt:
    return QStringLiteral("IDT");
  case FailAlloc:
    return QStringLiteral("Allocation");
  case FailPteWrite:
    return QStringLiteral("PTE write");
  case FailNxVerify:
    return QStringLiteral("NX verify");
  case FailBusy:
    return QStringLiteral("Busy");
  case FailAbi:
    return QStringLiteral("ABI mismatch");
  default:
    return QStringLiteral("Unknown");
  }
}

inline QString HookField(unsigned long Hook) {
  switch (Hook) {
  case HookBigPool:
    return QStringLiteral("PG hook · Big pool query");
  case HookIndep:
    return QStringLiteral("PG hook · Independent pages");
  case HookProtect:
    return QStringLiteral("PG hook · Page protection");
  case HookFault:
    return QStringLiteral("PG hook · Page fault");
  case HookDpc:
    return QStringLiteral("PG hook · Scan DPC");
  case HookContext:
    return QStringLiteral("PG hook · Context scan");
  default:
    return QStringLiteral("PG hook %1").arg(Hook);
  }
}

inline QString HookStateText(unsigned long Installed, unsigned long Validated,
                             unsigned long Resolved) {
  if (Installed != 0)
    return QStringLiteral("Installed");
  if (Resolved == 0)
    return QStringLiteral("Unavailable");
  if (Validated == 0)
    return QStringLiteral("Not validated");
  return QStringLiteral("Not installed");
}

/* 把一次状态快照展开成表格行：每个计数器/开关独立成行，
   绝不折叠成单个“已禁用”位。 */
template <class StateT, class HooksT>
inline std::vector<Row> BuildRows(const StateT &State, const HooksT &Hooks) {
  std::vector<Row> Rows;
  Rows.reserve(static_cast<size_t>(HookMax) + 8);

  Rows.push_back(
      {QStringLiteral("PG chain"), LifecycleText(State.Lifecycle),
       QStringLiteral("lifecycle=%1 · rollback=%2")
           .arg(State.Lifecycle)
           .arg(State.RollbackState)});

  Rows.push_back(
      {QStringLiteral("PG hooks"),
       State.HooksInstalled ? QStringLiteral("Installed")
                            : QStringLiteral("Not installed"),
       QStringLiteral("install=0x%1 · validate=0x%2")
           .arg(State.HookInstallMask, 0, 16)
           .arg(State.HookValidationMask, 0, 16)});

  Rows.push_back(
      {QStringLiteral("PG pages"),
       State.PagesTracked ? QStringLiteral("Tracked")
                          : QStringLiteral("Not tracked"),
       QStringLiteral("tracked=%1 · nx=%2")
           .arg(State.PageTracked)
           .arg(State.NxAppliedCount)});

  Rows.push_back(
      {QStringLiteral("PG big pool"), QString::number(State.BigPoolCandidateCount),
       QStringLiteral("candidates=%1 · independent pages=%2")
           .arg(State.BigPoolCandidateCount)
           .arg(State.IndependentPageCount)});

  Rows.push_back(
      {QStringLiteral("PG contexts"),
       State.ContextsLocated ? QStringLiteral("Located")
                             : QStringLiteral("Not found"),
       QStringLiteral("high=%1 · medium=%2 · low=%3\nprocessed=%4 · rejected=%5")
           .arg(State.ConfirmedContextHigh)
           .arg(State.ConfirmedContextMedium)
           .arg(State.ConfirmedContextLow)
           .arg(State.ContextProcessed)
           .arg(State.ContextRejected)});

  Rows.push_back(
      {QStringLiteral("PG page faults"),
       State.PfTelemetryActive ? QStringLiteral("Active") : QStringLiteral("Off"),
       QStringLiteral("exec=%1 · unknown=%2 · retry=%3 · reentry=%4")
           .arg(State.PageFaultExecuteCount)
           .arg(State.PageFaultUnknownCount)
           .arg(State.PageFaultRetryCount)
           .arg(State.PageFaultReentryCount)});

  Rows.push_back(
      {QStringLiteral("PG recurring scan"),
       State.RecurringScanActive ? QStringLiteral("Active")
                                 : QStringLiteral("Off"),
       QStringLiteral("generation=%1 · last scan=%2")
           .arg(State.DpcGeneration)
           .arg(State.LastScanTimestamp)});

  Rows.push_back(
      {QStringLiteral("PG last error"), FailureText(State.LastError),
       QStringLiteral("code=%1 · status=0x%2")
           .arg(State.LastError)
           .arg(State.LastErrorStatus, 0, 16)});

  for (unsigned long Index = 0; Index < HookMax && Index < Hooks.Count; ++Index) {
    const auto &Hook = Hooks.Entries[Index];
    Rows.push_back(
        {HookField(Index),
         HookStateText(Hook.Installed, Hook.Validated, Hook.Resolved),
         QStringLiteral(
             "src=%1 · score=%2 · margin=%3 · length=%4\n"
             "resolved=%5 · validated=%6 · installed=%7 · failure=%8 · hits=%9")
             .arg(Hook.SignatureSource)
             .arg(Hook.Score)
             .arg(Hook.Margin)
             .arg(Hook.HookLen)
             .arg(Hook.Resolved)
             .arg(Hook.Validated)
             .arg(Hook.Installed)
             .arg(Hook.FailureCode)
             .arg(Hook.HitCount)});
  }

  return Rows;
}

} // namespace KernelInspectorPg
