#pragma once

#include <QColor>
#include <QElapsedTimer>
#include <QImage>
#include <QJsonObject>
#include <QList>
#include <QMetaObject>
#include <QRasterWindow>
#include <QRect>
#include <QTimer>

#include <memory>

namespace AegisNT {

struct VisualModuleListOptions {
  enum class TextColorMode { Solid, Gradient };
  enum class GradientDirection { Horizontal, Vertical, Diagonal };

  int FontSize = 30;
  int Opacity = 92;
  int Margin = 24;
  bool SortByWidth = true;
  TextColorMode ColorMode = TextColorMode::Gradient;
  QColor TextColor = QColor(QStringLiteral("#FF77F2FE"));
  QColor GradientStartColor = QColor(QStringLiteral("#FF77F2FE"));
  QColor GradientEndColor = QColor(QStringLiteral("#FF54ACFF"));
  GradientDirection Direction = GradientDirection::Horizontal;
  QColor StatusColor = QColor(QStringLiteral("#FFFFAC9B"));
  bool TextGlowEnabled = false;
  QColor GlowColor = QColor(QStringLiteral("#FF54ACFF"));
  int GlowIntensity = 55;
  QColor OutlineColor = QColor(QStringLiteral("#FF050C15"));
  QColor RailColor = QColor(QStringLiteral("#FFE4F5F1"));
  bool AnimatedGradient = true;
  int GradientSpeed = 40;
  int Anchor = 2;
  int OffsetX = -24;
  int OffsetY = 24;
  bool HasPlacement = false;

  static VisualModuleListOptions FromJson(const QJsonObject &Object);
  bool operator==(const VisualModuleListOptions &) const = default;
};

struct VisualModuleListEntry {
  QString Id;
  QString Name;
  QString Tag;

  bool operator==(const VisualModuleListEntry &) const = default;
};

class VisualModuleList final : public QRasterWindow {
public:
  VisualModuleList();
  ~VisualModuleList() override;

  bool IsEnabled() const;
  bool IsRequestedEnabled() const { return RequestedEnabled; }
  const VisualModuleListOptions &Options() const { return Appearance; }
  const QList<VisualModuleListEntry> &ActiveEntries() const { return Entries; }
  const QImage &CurrentFrame() const { return Frame; }
  QRect ResolvedBounds() const { return LastResolvedBounds; }

  void SetEnabled(bool Enabled);
  void SetOptions(const VisualModuleListOptions &Value);
  void SetEntries(QList<VisualModuleListEntry> Value);
  void SetReservedTop(int LogicalPixels);
  void Preview();
  void RefreshRenderer();

protected:
  bool event(QEvent *Event) override;
  void paintEvent(QPaintEvent *Event) override;

private:
  void ApplyPremiumAccess();
  void ScheduleRetry();
  bool StartOverlay();
  void StopOverlay(bool CancelPreview = true);
  bool UpdateFrame();
  void ConnectScreenSignals();
  void QueueRefresh();
  bool ShouldAnimateGradient() const;
  void UpdateAnimationTimer();
  void OnAnimationTick();
  class Renderer;
  std::unique_ptr<Renderer> Graphics;
  QTimer PreviewTimer;
  QTimer RetryTimer;
  QTimer AnimationTimer;
  QElapsedTimer AnimationClock;
  QList<QMetaObject::Connection> ScreenConnections;
  VisualModuleListOptions Appearance;
  VisualModuleListOptions RequestedAppearance;
  QList<VisualModuleListEntry> Entries;
  QImage Frame;
  QRect LastResolvedBounds;
  float GradientPhase = 0.0f;
  int ReservedTop = 0;
  bool Enabled = false;
  bool RequestedEnabled = false;
  bool RefreshQueued = false;
  bool ShuttingDown = false;
};

} // namespace AegisNT
