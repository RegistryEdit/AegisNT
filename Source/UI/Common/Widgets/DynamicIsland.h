#pragma once

#include <QElapsedTimer>
#include <QImage>
#include <QJsonObject>
#include <QTimer>
#include <QRasterWindow>
#include <memory>

namespace AegisNT {

struct IslandOptions {
  enum class Face { Clock, Cpu, Memory, Text };
  static constexpr int MinScale = 75, MaxScale = 175, MaxTextLength = 40;
  int Scale = 100;
  Face Compact = Face::Clock;
  QString Text;
  bool Seconds = false;
  bool Date = true;
  bool Cpu = true;
  bool Memory = true;
  int Alignment = 1, Margin = 8, Opacity = 98;
  bool HoverExpand = true, AlwaysExpanded = false, Motion = true, History = false;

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
  const QImage &CurrentFrame() const { return Frame; }

signals:
  void EnabledChanged(bool Enabled);
  void RenderFailed();

protected:
  bool event(QEvent *Event) override;
  void paintEvent(QPaintEvent *Event) override;

private:
  void ApplyPremiumAccess();
  bool UpdateFrame();
  bool StartOverlay();
  void StopOverlay();
  void ReportFailure();
  class Renderer;
  std::unique_ptr<Renderer> Graphics;
  QTimer Timer;
  QElapsedTimer Clock;
  QElapsedTimer PreviewClock;
  QElapsedTimer HoverLeaveClock;
  IslandOptions Appearance;
  IslandOptions RequestedAppearance;
  QImage Frame;
  qint64 LastTick = -1;
  bool Dirty = true;
  bool Enabled = false;
  bool RequestedEnabled = false;
  float Expansion = 0.0f;
};

} // 命名空间 AegisNT
