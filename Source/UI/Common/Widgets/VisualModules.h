#pragma once

#include "VisualOverlayModule.h"

#include <QElapsedTimer>
#include <QHash>
#include <QList>
#include <QMargins>
#include <QRect>
#include <QString>

#include "../../../../Platform/CpuUsageSampler.h"

#include <array>
#include <deque>
#include <vector>

namespace AegisNT {

// 内核/安全状态徽章：驱动程序通道、挂钩计数、监控规则。
class KernelBadgeModule final : public VisualOverlayModule {
public:
  static constexpr const char *ModuleId = "kernel-badge";
  KernelBadgeModule();

  QJsonObject DefaultAppearance() const override;
  QSize DesignSize(const QJsonObject &Values) const override;
  void DrawContent(ImDrawList *Draw, float Alpha,
                   const QJsonObject &Values) override;
  bool Tick(qint64 NowNs, const QJsonObject &Values) override;
  int TickIntervalMs(const QJsonObject &Values) const override;
  QString StatusTag() const override;

private:
  bool DeviceOpen = false;
  int ActiveHooks = 0;
  int RuleCountStored = 0;
  bool Sampled = false;
};

// 磁盘防护和哨兵队列计数器。
class GuardTickerModule final : public VisualOverlayModule {
public:
  static constexpr const char *ModuleId = "guard-ticker";
  GuardTickerModule();

  QJsonObject DefaultAppearance() const override;
  QSize DesignSize(const QJsonObject &Values) const override;
  void DrawContent(ImDrawList *Draw, float Alpha,
                   const QJsonObject &Values) override;
  bool Tick(qint64 NowNs, const QJsonObject &Values) override;
  int TickIntervalMs(const QJsonObject &Values) const override;
  QString StatusTag() const override;

private:
  bool DiskKnown = false;
  bool DiskEnabled = false;
  bool DiskAuditOnly = false;
  quint64 BlockedWrites = 0;
  int PendingEvents = 0;
  bool SentinelKnown = false;
  quint64 Dropped = 0;
  int Queued = 0;
};

// 钩子完整性：状态分布加上相对于先前样本的漂移。
class IntegrityModule final : public VisualOverlayModule {
public:
  static constexpr const char *ModuleId = "integrity";
  IntegrityModule();

  QJsonObject DefaultAppearance() const override;
  QSize DesignSize(const QJsonObject &Values) const override;
  void DrawContent(ImDrawList *Draw, float Alpha,
                   const QJsonObject &Values) override;
  bool Tick(qint64 NowNs, const QJsonObject &Values) override;
  int TickIntervalMs(const QJsonObject &Values) const override;
  QString StatusTag() const override;

private:
  int Active = 0;
  int Disabled = 0;
  int Failed = 0;
  int Other = 0;
  int PreviousActive = -1;
  bool Sampled = false;
};

// 在桌面上每个可见的顶级窗口周围绘制轮廓。
class WindowEspModule final : public VisualOverlayModule {
public:
  static constexpr const char *ModuleId = "window-esp";
  WindowEspModule();
  ~WindowEspModule() override;

  QJsonObject DefaultAppearance() const override;
  QSize DesignSize(const QJsonObject &Values) const override;
  void DrawContent(ImDrawList *Draw, float Alpha,
                   const QJsonObject &Values) override;
  bool Tick(qint64 NowNs, const QJsonObject &Values) override;
  int TickIntervalMs(const QJsonObject &Values) const override;
  bool AutoPlace() const override { return false; }
  bool DirectRasterPaint() const override { return true; }
  void PositionSelf(const QRect &Available, const QJsonObject &Values) override;
  QString StatusTag() const override;

  struct Entry {
    HWND Handle = nullptr;
    QRect Frame;
    QMargins ShadowInset;
    QSize LastRawSize;
    QString Title;
    QString ClassName;
    QString Process;
    DWORD Pid = 0;
    bool Foreground = false;
  };

protected:
  bool event(QEvent *Event) override;
  void paintEvent(QPaintEvent *Event) override;

private:
  void SyncFollowTimer();
  void OnFollowTick();
  void HandleWinEvent(unsigned long Event, HWND Handle, long IdObject,
                      long IdChild);
  static void __stdcall WinEventProc(void *Hook, unsigned long Event,
                                     HWND Handle, long IdObject, long IdChild,
                                     unsigned long EventThread,
                                     unsigned long EventTime);
  void InstallWinEventHooks();
  void RemoveWinEventHooks();
  QString CachedProcessName(DWORD Pid);
  QRect EntryDirtyRect(const QRect &PhysicalFrame, int FontSize) const;

  QList<Entry> Windows;
  QList<Entry> WindowsCandidate;
  QRect Desktop;
  QRect CachedAvailable;
  qreal CachedDpr = 1.0;
  QTimer FollowTimer;
  QElapsedTimer RenderThrottle;
  QHash<DWORD, QString> ProcessCache;
  void *LocationHook = nullptr;
  void *ForegroundHook = nullptr;
  void *MoveSizeEndHook = nullptr;
  void *MinimizeHook = nullptr;
};

// 跟随一个窗口并在其旁边绘制一张信息卡。
class WindowInfoModule final : public VisualOverlayModule {
public:
  static constexpr const char *ModuleId = "window-info";
  WindowInfoModule();
  ~WindowInfoModule() override;

  QJsonObject DefaultAppearance() const override;
  QSize DesignSize(const QJsonObject &Values) const override;
  void DrawContent(ImDrawList *Draw, float Alpha,
                   const QJsonObject &Values) override;
  bool Tick(qint64 NowNs, const QJsonObject &Values) override;
  int TickIntervalMs(const QJsonObject &Values) const override;
  bool AutoPlace() const override { return false; }
  void PositionSelf(const QRect &Available, const QJsonObject &Values) override;
  QString StatusTag() const override;

protected:
  bool event(QEvent *Event) override;

private:
  struct Target {
    bool Valid = false;
    HWND Handle = nullptr;
    QRect Frame;
    QMargins ShadowInset;
    QSize LastRawSize;
    QString Title;
    QString ClassName;
    QString Process;
    QString ProcessPath;
    QString CommandArgs;
    DWORD Pid = 0;
    DWORD Style = 0;
    DWORD ExStyle = 0;
    bool Minimized = false;
    bool Maximized = false;
    bool Topmost = false;
    bool Foreground = false;
  };

  void SyncFollowTimer();
  void OnFollowTick();
  void HandleWinEvent(unsigned long Event, HWND Handle, long IdObject,
                      long IdChild);
  static void __stdcall WinEventProc(void *Hook, unsigned long Event,
                                     HWND Handle, long IdObject, long IdChild,
                                     unsigned long EventThread,
                                     unsigned long EventTime);
  void InstallWinEventHooks();
  void RemoveWinEventHooks();
  void QueryProcessDetails(DWORD Pid, QString &Name, QString &Path,
                           QString &Args);

  Target Followed;
  QSize Canvas = QSize(348, 176);
  QRect Desktop;
  QRect CachedAvailable;
  qreal CachedDpr = 1.0;
  QTimer FollowTimer;
  QElapsedTimer RenderThrottle;
  DWORD CachedPid = 0;
  QString CachedProcessName;
  QString CachedProcessPath;
  QString CachedCommandArgs;
  void *LocationHook = nullptr;
  void *ForegroundHook = nullptr;
  void *MoveSizeEndHook = nullptr;
  void *MinimizeHook = nullptr;
};

// 欺骗客户端顶部水印栏，带有流动的霓虹灯装饰条。
class WatermarkModule final : public VisualOverlayModule {
public:
  static constexpr const char *ModuleId = "watermark";
  WatermarkModule();
  ~WatermarkModule() override;

  QJsonObject DefaultAppearance() const override;
  QSize DesignSize(const QJsonObject &Values) const override;
  void DrawContent(ImDrawList *Draw, float Alpha,
                   const QJsonObject &Values) override;
  bool Tick(qint64 NowNs, const QJsonObject &Values) override;
  int TickIntervalMs(const QJsonObject &Values) const override;
  QString StatusTag() const override;

protected:
  bool event(QEvent *Event) override;

private:
  void SyncAnimTimer();
  void OnAnimTick();
  QStringList BuildSegments(const QJsonObject &Values) const;

  CpuUsageSampler CpuSampler;
  bool DeviceOpen = false;
  int CpuPercent = 0;
  int RamPercent = 0;
  QString ClockText;
  float GradientPhase = 0.0f;
  QTimer AnimTimer;
  QElapsedTimer AnimClock;
};

// VT-x / EPT 虚拟机管理程序遥测卡，具有每核状态矩阵。
class VtStatusModule final : public VisualOverlayModule {
public:
  static constexpr const char *ModuleId = "vt-status";
  VtStatusModule();

  QJsonObject DefaultAppearance() const override;
  QSize DesignSize(const QJsonObject &Values) const override;
  void DrawContent(ImDrawList *Draw, float Alpha,
                   const QJsonObject &Values) override;
  bool Tick(qint64 NowNs, const QJsonObject &Values) override;
  int TickIntervalMs(const QJsonObject &Values) const override;
  QString StatusTag() const override;

private:
  bool Sampled = false;
  bool QueryOk = false;
  bool VmxSupported = false;
  bool EptEnabled = false;
  int CpuCount = 0;
  int ActiveCpuCount = 0;
  int EptHookCount = 0;
  quint64 VmExitsPerSec = 0;
  quint64 EptViolationsPerSec = 0;
  quint64 EptFlipsPerSec = 0;
  quint64 PrevVmExits = 0;
  quint64 PrevEptViolations = 0;
  quint64 PrevEptFlips = 0;
  qint64 PrevSampleNs = -1;
  std::array<unsigned int, 64> CpuState{};
};

// 过程监视器（顶部 CPU/RAM）和顶部活动 TCP 连接 + 带宽 HUD。
class ProcNetHudModule final : public VisualOverlayModule {
public:
  static constexpr const char *ModuleId = "proc-net-hud";
  ProcNetHudModule();

  QJsonObject DefaultAppearance() const override;
  QSize DesignSize(const QJsonObject &Values) const override;
  void DrawContent(ImDrawList *Draw, float Alpha,
                   const QJsonObject &Values) override;
  bool Tick(qint64 NowNs, const QJsonObject &Values) override;
  int TickIntervalMs(const QJsonObject &Values) const override;
  QString StatusTag() const override;

private:
  struct ProcEntry {
    DWORD Pid = 0;
    QString Name;
    float CpuPct = 0.0f;
    double MemMb = 0.0;
  };
  struct ConnEntry {
    QString Process;
    QString Remote;
    QString State;
    bool Established = false;
  };

  QString CachedProcessName(DWORD Pid);

  QList<ProcEntry> TopProcs;
  QList<ConnEntry> TopConns;
  double DownBps = 0.0;
  double UpBps = 0.0;
  quint64 PrevInBytes = 0;
  quint64 PrevOutBytes = 0;
  qint64 PrevNetNs = -1;
  QHash<DWORD, quint64> PrevProcTime;
  qint64 PrevProcNs = -1;
  QHash<DWORD, QString> ProcessCache;
  int TotalConnections = 0;
};

// 全屏战术十字准线和实时光标像素/窗口探针。
class CursorProbeModule final : public VisualOverlayModule {
public:
  static constexpr const char *ModuleId = "cursor-probe";
  CursorProbeModule();
  ~CursorProbeModule() override;

  QJsonObject DefaultAppearance() const override;
  QSize DesignSize(const QJsonObject &Values) const override;
  void DrawContent(ImDrawList *Draw, float Alpha,
                   const QJsonObject &Values) override;
  bool Tick(qint64 NowNs, const QJsonObject &Values) override;
  int TickIntervalMs(const QJsonObject &Values) const override;
  bool AutoPlace() const override { return false; }
  void PositionSelf(const QRect &Available, const QJsonObject &Values) override;
  QString StatusTag() const override;

protected:
  bool event(QEvent *Event) override;

private:
  void SyncProbeTimer();
  void OnProbeTick();
  QString CachedProcessName(DWORD Pid);

  QRect Desktop;
  QPoint CursorLogical;
  QPoint CursorPhysical;
  QColor PixelColor = QColor("#FF000000");
  QString UnderProcess;
  QString UnderClass;
  DWORD UnderPid = 0;
  bool HasCursor = false;
  QTimer ProbeTimer;
  QHash<DWORD, QString> ProcessCache;
};

// 作弊客户端击键和鼠标 CPS 可视化工具。
class KeystrokesModule final : public VisualOverlayModule {
public:
  static constexpr const char *ModuleId = "keystrokes";
  KeystrokesModule();
  ~KeystrokesModule() override;

  QJsonObject DefaultAppearance() const override;
  QSize DesignSize(const QJsonObject &Values) const override;
  void DrawContent(ImDrawList *Draw, float Alpha,
                   const QJsonObject &Values) override;
  bool Tick(qint64 NowNs, const QJsonObject &Values) override;
  int TickIntervalMs(const QJsonObject &Values) const override;
  QString StatusTag() const override;

protected:
  bool event(QEvent *Event) override;

private:
  struct KeyState {
    bool Down = false;
    float Glow = 0.0f;
  };

  void SyncInputTimer();
  void OnInputTick();

  KeyState KeyW, KeyA, KeyS, KeyD, KeySpace, KeyShift, KeyLmb, KeyRmb;
  std::deque<qint64> LmbClicks;
  std::deque<qint64> RmbClicks;
  int LmbCps = 0;
  int RmbCps = 0;
  QTimer InputTimer;
  QElapsedTimer InputClock;
};

// 用于模块切换和安全/系统事件的滑入式 Toast 通知源。
class NotificationFeedModule final : public VisualOverlayModule {
public:
  static constexpr const char *ModuleId = "notifications";
  NotificationFeedModule();
  ~NotificationFeedModule() override;

  QJsonObject DefaultAppearance() const override;
  QSize DesignSize(const QJsonObject &Values) const override;
  void DrawContent(ImDrawList *Draw, float Alpha,
                   const QJsonObject &Values) override;
  bool Tick(qint64 NowNs, const QJsonObject &Values) override;
  int TickIntervalMs(const QJsonObject &Values) const override;
  QString StatusTag() const override;

  void Enqueue(VisualNotificationKind Kind, const QString &Title,
               const QString &Detail);

protected:
  bool event(QEvent *Event) override;

private:
  struct ToastItem {
    VisualNotificationKind Kind = VisualNotificationKind::Info;
    QString Title;
    QString Detail;
    qint64 CreatedMs = 0;
    int DurationMs = 4500;
  };

  void SyncAnimTimer();
  void OnAnimTick();
  void PruneExpired(qint64 NowMs);

  QList<ToastItem> Items;
  QTimer AnimTimer;
  bool BaselineReady = false;
  bool LastDeviceOpen = false;
  quint64 LastBlockedWrites = 0;
  int LastFailedHooks = 0;
};

} // namespace AegisNT
