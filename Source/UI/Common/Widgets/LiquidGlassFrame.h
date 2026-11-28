#pragma once

#include "LiquidGlassRenderer.h"
#include <QColor>
#include <QCoreApplication>
#include <QEasingCurve>
#include <QFrame>
#include <QEnterEvent>
#include <QHoverEvent>
#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPaintEvent>
#include <QTimer>
#include <QVariantAnimation>
#include <algorithm>
#include <cmath>

namespace LiquidGlass {

// 窗口与背景快照使用完全相同的坐标系与光照。
inline void PaintBackdrop(QPainter &Painter, const QRectF &Bounds,
                          const QColor &Base, const QColor &Accent, bool Dark) {
  Painter.save();
  QColor Veil = Base;
  // DWM 负责模糊。浅色薄膜向白色收拢，仍让桌面的明暗与色彩透过。
  if (!Dark)
    Veil = QColor::fromRgbF(0.85 + 0.15 * Base.redF(), 0.85 + 0.15 * Base.greenF(),
                            0.85 + 0.15 * Base.blueF());
  Veil.setAlpha(Dark ? 168 : 184);
  Painter.fillRect(Bounds, Veil);
  const qreal Span = std::max(Bounds.width(), Bounds.height());
  QRadialGradient Cool(Bounds.topLeft() +
                          QPointF(Bounds.width() * 0.18, Bounds.height() * 0.08),
                      Span * 0.84);
  QColor CoolLight = Accent;
  CoolLight.setAlpha(Dark ? 4 : 6);
  Cool.setColorAt(0.0, CoolLight);
  Cool.setColorAt(1.0, Qt::transparent);
  Painter.fillRect(Bounds, Cool);
  QRadialGradient Warm(Bounds.bottomRight(), Span * 0.72);
  Warm.setColorAt(0.0, QColor(255, 255, 255, Dark ? 3 : 4));
  Warm.setColorAt(1.0, Qt::transparent);
  Painter.fillRect(Bounds, Warm);
  Painter.restore();
}

inline void RefreshSurfaces(QWidget *Root) {
  if (!Root)
    return;
  for (QWidget *Surface : Root->findChildren<QWidget *>())
    if (Surface->property("LiquidGlassSurface").toBool())
      Surface->update();
}

} // 命名空间 LiquidGlass

// 普通边框与 QFluent 卡片共用 QWidget 镜片，材质由共享 OpenGL 渲染器生成。
template <class Base>
class LiquidGlassSurface : public Base {
public:
  explicit LiquidGlassSurface(QWidget *Parent = nullptr) : Base(Parent) {
    this->setProperty("LiquidGlassSurface", true);
    EnableHighlight();
  }

  void EnableHighlight() {
    this->setAttribute(Qt::WA_Hover);
    this->setMouseTracking(true);
  }

protected:
  void enterEvent(QEnterEvent *Event) override {
    if (!GlassActive())
      Base::enterEvent(Event);
  }

  void leaveEvent(QEvent *Event) override {
    if (!GlassActive())
      Base::leaveEvent(Event);
  }

  bool event(QEvent *Event) override {
    if (GlassActive()) {
      // Qt 将子控件的悬停坐标传播到镜片坐标系。
      if (Event->type() == QEvent::HoverEnter || Event->type() == QEvent::HoverMove) {
        GlintCenter = static_cast<QHoverEvent *>(Event)->position();
        if (!GlintActive) {
          GlintActive = true;
          AnimateGlintTo(1.0);
        }
        ScheduleGlintUpdate();
        return true;
      } else if (Event->type() == QEvent::HoverLeave) {
        GlintActive = false;
        AnimateGlintTo(0.0);
        return true;
      }
    } else if (GlintActive || GlintOpacity > 0.0) {
      if (GlintAnimation)
        GlintAnimation->stop();
      GlintActive = false;
      GlintOpacity = 0.0;
    }
    if (Event->type() == QEvent::Hide && GlintAnimation) {
      GlintAnimation->stop();
      GlintActive = false;
      GlintOpacity = 0.0;
    }
    if (Event->type() == QEvent::Show && FallbackCache)
      LensCache = {};
    return Base::event(Event);
  }

  void paintEvent(QPaintEvent *Event) override {
    if (!GlassActive()) {
      Base::paintEvent(Event);
      return;
    }
    EnsureLensCache();
    QPainter Painter(this);
    Painter.drawImage(QPointF(0, 0), LensCache);
    if (GlintOpacity > 0.005 && GlintCenter.x() >= 0.0) {
      Painter.setRenderHint(QPainter::Antialiasing);
      Painter.setClipPath(LensPath);
      const qreal Reach = std::clamp(this->width() * 0.48, 100.0, 340.0);
      QRadialGradient Glint(GlintCenter, Reach);
      Glint.setColorAt(0.0, QColor(255, 255, 255, qRound((CacheKey.Dark ? 8 : 62) * GlintOpacity)));
      QColor AccentLight = CacheKey.Accent;
      AccentLight.setAlpha(qRound((CacheKey.Dark ? 3 : 12) * GlintOpacity));
      Glint.setColorAt(0.5, AccentLight);
      Glint.setColorAt(1.0, Qt::transparent);
      Painter.fillPath(LensPath, Glint);
    }
  }

private:
  struct LensKey : LiquidGlass::LensParameters {
    qint64 BackdropKey = 0;
    bool operator==(const LensKey &) const = default;
  };

  bool GlassActive() const {
    return this->window()->property("ThemeBackdropEffectiveMaterial").toInt() == 3 &&
           this->width() > 2 && this->height() > 2;
  }

  void EnsureLensCache() {
    const QWidget *Window = this->window();
    const auto *Application = QCoreApplication::instance();
    // DWM 已合成无壁纸的实时背景；再次采样 Qt 薄膜会让卡片多蒙一层白。
    const bool Desktop = Window->property("ThemeBackdropSupported").toBool() &&
                         !Window->property("LiquidGlassHasWallpaper").toBool();
    const QPixmap Wallpaper = Desktop ? QPixmap()
        : Window->property("LiquidGlassWallpaper").template value<QPixmap>();
    LensKey Key;
    Key.Size = this->size();
    Key.BackdropKey = Wallpaper.cacheKey();
    // 无壁纸时直接透出父窗口与原生背景，镜片缓存不依赖位置。
    Key.Origin = Wallpaper.isNull() ? QPoint() : this->mapTo(Window, QPoint(0, 0));
    Key.Dpr = this->devicePixelRatioF();
    Key.Dark = Window->property("LiquidGlassDarkMode").toBool();
    const int ThemeRadius = Application ? Application->property("ThemeGlassRadius").toInt() : 8;
    Key.Radius = ThemeRadius == 0 ? 0.0 : std::min<qreal>(ThemeRadius + 6.0,
                                             std::min(this->width(), this->height()) / 2.0);
    if (this->objectName() == "Sidebar" && ThemeRadius > 0)
      Key.Radius = std::min<qreal>(18.0, this->width() / 2.0);
    Key.Tint = Application ? Application->property("ThemeGlassTint").template value<QColor>() : QColor();
    if (!Key.Tint.isValid())
      Key.Tint = Key.Dark ? QColor(27, 34, 47, 172) : QColor(248, 251, 255, 148);
    Key.Accent = Application ? Application->property("ThemeGlassAccent").template value<QColor>() : QColor();
    if (!Key.Accent.isValid())
      Key.Accent = QColor(75, 139, 245);
    if (Key == CacheKey && !LensCache.isNull())
      return;
    CacheKey = Key;
    const QRectF Bounds = QRectF(this->rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    LensPath = QPainterPath();
    LensPath.addRoundedRect(Bounds, Key.Radius, Key.Radius);
    LensCache = LiquidGlass::RenderLens(Key, Wallpaper);
    const bool GpuRendered = !LensCache.isNull();
    FallbackCache = !GpuRendered;
    this->setProperty("LiquidGlassRenderer", GpuRendered
        ? LiquidGlass::RendererDescription() : QStringLiteral("QWidget fallback"));
    if (GpuRendered)
      RetryCount = 0;
    else if (RetryCount < 2 && !RetryPending) {
      ++RetryCount;
      RetryPending = true;
      QTimer::singleShot(1100, this, [this] {
        RetryPending = false;
        if (this->isVisible() && GlassActive()) {
          LensCache = {};
          this->update();
        }
      });
    }
    if (!LensCache.isNull())
      return;
    // 无 GL 上下文或显存不足时保留可读的半透明材质与原有子控件。
    const QSize DeviceSize(qRound(Key.Size.width() * Key.Dpr),
                           qRound(Key.Size.height() * Key.Dpr));
    LensCache = QImage(DeviceSize, QImage::Format_ARGB32_Premultiplied);
    LensCache.setDevicePixelRatio(Key.Dpr);
    LensCache.fill(Qt::transparent);
    QPainter Painter(&LensCache);
    Painter.setRenderHint(QPainter::Antialiasing);
    QColor Body = Key.Tint;
    if (!Key.Dark)
      Body.setAlphaF(Body.alphaF() * 0.55);
    Painter.fillPath(LensPath, Body);
    if (!Key.Dark) {
      Painter.setClipPath(LensPath);
      QLinearGradient Edge(Bounds.topLeft(), Bounds.bottomRight());
      Edge.setColorAt(0.0, QColor(41, 59, 79, 24));
      Edge.setColorAt(1.0, QColor(41, 59, 79, 42));
      Painter.strokePath(LensPath, QPen(QBrush(Edge), 5.0));
    }
    QLinearGradient Rim(Bounds.topLeft(), Bounds.bottomRight());
    Rim.setColorAt(0.0, QColor(255, 255, 255, Key.Dark ? 112 : 218));
    Rim.setColorAt(1.0, QColor(214, 231, 255, Key.Dark ? 56 : 132));
    Painter.setPen(QPen(QBrush(Rim), 1.0));
    Painter.drawPath(LensPath);
  }

  void ScheduleGlintUpdate() {
    if (GlintUpdatePending)
      return;
    GlintUpdatePending = true;
    QTimer::singleShot(16, this, [this] {
      GlintUpdatePending = false;
      if (GlassActive())
        this->update();
    });
  }

  void AnimateGlintTo(qreal Target) {
    if (!GlintAnimation) {
      GlintAnimation = new QVariantAnimation(this);
      GlintAnimation->setEasingCurve(QEasingCurve::OutCubic);
      QObject::connect(GlintAnimation, &QVariantAnimation::valueChanged, this,
                       [this](const QVariant &Value) {
                         GlintOpacity = Value.toReal();
                         ScheduleGlintUpdate();
                       });
    }
    GlintAnimation->stop();
    GlintAnimation->setDuration(Target > GlintOpacity ? 180 : 260);
    GlintAnimation->setStartValue(GlintOpacity);
    GlintAnimation->setEndValue(Target);
    GlintAnimation->start();
  }

  QImage LensCache;
  QPainterPath LensPath;
  LensKey CacheKey;
  QPointF GlintCenter{-1.0, -1.0};
  qreal GlintOpacity = 0.0;
  bool GlintActive = false;
  bool GlintUpdatePending = false;
  bool RetryPending = false;
  bool FallbackCache = false;
  int RetryCount = 0;
  QVariantAnimation *GlintAnimation = nullptr;
};

using LiquidGlassFrame = LiquidGlassSurface<QFrame>;
class SimpleCardWidget;
using LiquidGlassCard = LiquidGlassSurface<SimpleCardWidget>;
