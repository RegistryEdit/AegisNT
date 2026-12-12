#pragma once

// VisualPage.cpp 由应用程序包含在匿名命名空间内。
// 在与其他 HUD 类型相同的全局范围内声明共享编辑器。
#include "VisualHudPreview.h"
#include "../../../Services/MusicLyricsFrame.h"

#include <QElapsedTimer>
#include <QImage>
#include <QJsonObject>
#include <QPointer>
#include <QRect>
#include <QScreen>
#include <QMetaObject>
#include <QTimer>
#include <QRasterWindow>
#include <memory>
#include <array>

namespace AegisNT {

class MusicLyricsService;

struct IslandOptions {
  enum class Face {
    Clock,
    Cpu,
    Memory,
    Text,
    FrameRate,
    Battery,
    Network,
    Uptime,
    Disk,
    Processes,
    Driver,
    Lyrics
  };
  static constexpr int MinScale = 75, MaxScale = 175, MaxTextLength = 40;
  static constexpr int MinRotateSeconds = 3, MaxRotateSeconds = 60;
  int Scale = 100;
  Face Compact = Face::Clock;
  QString Text;
  bool Seconds = false;
  bool Date = true;
  bool Cpu = true;
  bool Memory = true;
  bool Fps = false;
  bool Battery = false, Network = false, Uptime = false;
  bool Disk = false, Processes = false, Driver = false;
  bool MusicLyricsEnabled = true;
  int LyricsOffsetMs = 0;
  int Alignment = 1, Margin = 8, Opacity = 98;
  // 相对于传统对齐+边距位置的逻辑像素。
  int OffsetX = 0, OffsetY = 0;
  bool HoverExpand = true, AlwaysExpanded = false, Motion = true, History = false;
  // 旋转胶囊通过紧凑面和每个启用的循环
  // 扩展行。旋转状态保留在渲染器中并且永远不会保存。
  bool Rotate = false;
  int RotateSeconds = 6;

  static IslandOptions FromJson(const QJsonObject &Object);
  bool operator==(const IslandOptions &) const = default;
};

class DynamicIsland final : public QRasterWindow {
  Q_OBJECT

public:
  DynamicIsland();
  ~DynamicIsland() override;
  bool IsEnabled() const { return Enabled; }
  const IslandOptions &Options() const { return Appearance; }
  void SetOptions(const IslandOptions &Value);
  void SetEnabled(bool Enabled);
  void Preview();
  void RefreshRenderer();
  QSize DesignSize(const QRect &Available) const;
  QRect Placement(const QRect &Available) const;
  int ReservedTopForRightOverlay() const;
  const QImage &CurrentFrame() const { return Frame; }
  MusicLyricsService *LyricsServiceForTesting() const {
    return LyricsService.get();
  }
  MusicLyricsFrame LyricsFrame() const { return LatestLyrics; }
  QString LyricsDiagnostic() const { return LyricsStatus; }

signals:
  void EnabledChanged(bool Enabled);
  void RenderFailed();
  void PlacementChanged();
  void LyricsChanged();

protected:
  bool event(QEvent *Event) override;
  void paintEvent(QPaintEvent *Event) override;

private:
  void ApplyPremiumAccess();
  bool UpdateFrame();
  bool StartOverlay();
  void StopOverlay();
  void ReportFailure();
  void BindScreenSignals(QScreen *Screen);
  void QueueRedraw(bool InvalidateReadback = true);
  void SetFrame(QImage Image);
  void RefreshLyrics();
  IslandOptions MusicAppearance() const;
  class Renderer;
  std::unique_ptr<Renderer> Graphics;
  std::unique_ptr<MusicLyricsService> LyricsService;
  QTimer Timer;
  QTimer FrameResumeTimer;
  QElapsedTimer Clock;
  QElapsedTimer PreviewClock;
  QElapsedTimer HoverLeaveClock;
  IslandOptions Appearance;
  IslandOptions RequestedAppearance;
  MusicLyricsFrame LatestLyrics;
  QString LyricsStatus;
  QImage Frame;
  quint64 RendererGeneration = 0;
  qint64 NextFrameNs = 0;
  qint64 LastRenderNs = -1;
  qint64 AnimationStartNs = 0;
  qint64 LastFramePeriodNs = -1;
  qreal LastDevicePixelRatio = 0.0;
  QSize LastLogicalSize;
  QSize LastCanvas;
  QSize LastPixelSize;
  QRect LastGeometry;
  QPointer<QScreen> ObservedScreen;
  std::array<QMetaObject::Connection, 4> ScreenConnections;
  bool Dirty = true;
  bool Enabled = false;
  bool RequestedEnabled = false;
  bool InvalidateReadbacksOnNextFrame = false;
  bool FramePendingPaint = false;
  float Expansion = 0.0f;
  float AnimationFrom = 0.0f;
  float ExpansionGoal = 0.0f;
};

} // 鍛藉悕绌洪棿 AegisNT
