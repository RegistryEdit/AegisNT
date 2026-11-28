#pragma once

#include "ThemeShaders.h"

#include <QElapsedTimer>
#include <QEvent>
#include <QPainter>
#include <QPainterPath>
#include <QTimer>
#include <QWidget>
#include <algorithm>
#include <cmath>

// 每个顶层窗口有自己的动画时钟和最近一帧。普通子控件共享父窗口合成的背景。
class ThemeBackdrop final : public QObject {
public:
  static ThemeBackdrop *For(QWidget *Window) {
    return static_cast<ThemeBackdrop *>(Window->property("ShaderBackdropController").value<QObject *>());
  }

  static void Configure(QWidget *Window, ThemeShaders::Style Style, bool Dark,
                        const QColor &Base, const QColor &Accent, bool Animated) {
    auto *Backdrop = For(Window);
    if (Style == ThemeShaders::Style::Plain) {
      if (Backdrop) {
        Window->setProperty("ShaderBackdropController", QVariant());
        delete Backdrop;
        Window->update();
      }
      return;
    }
    if (!Backdrop) {
      Backdrop = new ThemeBackdrop(Window);
      Window->setProperty("ShaderBackdropController", QVariant::fromValue<QObject *>(Backdrop));
    }
    if (Backdrop->Style != Style || Backdrop->Dark != Dark ||
        Backdrop->Base != Base || Backdrop->Accent != Accent) {
      Backdrop->Frame = {};
      Backdrop->Fallback = false;
      if (Backdrop->Style != Style)
        Backdrop->Milliseconds = 0;
      Backdrop->Style = Style;
      Backdrop->Dark = Dark;
      Backdrop->Base = Base;
      Backdrop->Accent = Accent;
      Backdrop->Dirty = true;
    }
    Backdrop->Animated = Animated;
    Backdrop->SyncTimer();
    Window->update();
  }

  bool Paint(QPainter &Painter) {
    if (Style == ThemeShaders::Style::Plain || Window->size().isEmpty())
      return false;
    const qreal Dpr = Window->devicePixelRatioF();
    QSize Pixels = (QSizeF(Window->size()) * Dpr).toSize();
    if (Pixels.width() > 1440 || Pixels.height() > 1440)
      Pixels.scale(1440, 1440, Qt::KeepAspectRatio);
    Pixels = Pixels.expandedTo(QSize(1, 1));
    const float Aspect = float(Window->width()) / Window->height();
    if (Dirty || Frame.size() != Pixels || Aspect != LastAspect) {
      if (!Fallback)
        Frame = ThemeShaders::Render(Style, Pixels, Aspect, Base, Accent, Dark,
                                     float(Milliseconds / 1000.0));
      if (Fallback || Frame.isNull()) {
        Fallback = true;
        Frame = PaintFallback(Pixels);
        SyncTimer();
      }
      LastAspect = Aspect;
      Dirty = false;
    }
    Painter.save();
    Painter.setRenderHint(QPainter::SmoothPixmapTransform);
    Painter.drawImage(Window->rect(), Frame);
    Painter.restore();
    return true;
  }

private:
  explicit ThemeBackdrop(QWidget *Parent) : QObject(Parent), Window(Parent) {
    Timer.setTimerType(Qt::PreciseTimer);
    Timer.setInterval(34);
    connect(&Timer, &QTimer::timeout, this, [this] {
      Milliseconds += Clock.restart();
      Dirty = true;
      Window->update();
    });
    Window->installEventFilter(this);
  }

  bool eventFilter(QObject *Object, QEvent *Event) override {
    if (Event->type() == QEvent::Show || Event->type() == QEvent::Hide ||
        Event->type() == QEvent::WindowStateChange)
      SyncTimer();
    return QObject::eventFilter(Object, Event);
  }

  void SyncTimer() {
    const bool Run = Animated && !Fallback && Style != ThemeShaders::Style::Plain &&
                     Window->isVisible() && !Window->isMinimized();
    if (Run && !Timer.isActive()) {
      Clock.start();
      Timer.start();
    } else if (!Run && Timer.isActive()) {
      Timer.stop();
    }
  }

  QImage PaintFallback(QSize Pixels) const {
    QImage Image(Pixels, QImage::Format_RGB32);
    Image.fill(Base);
    QPainter P(&Image);
    P.setRenderHint(QPainter::Antialiasing);
    P.scale(Pixels.width(), Pixels.height());
    if (Style == ThemeShaders::Style::Contour) {
      QColor Ink = Accent;
      Ink.setAlpha(105);
      QPen Pen(Ink);
      Pen.setCosmetic(true);
      P.setPen(Pen);
      for (int I = -12; I < 38; ++I) {
        const qreal Y = I / 25.0;
        QPainterPath Line;
        for (int J = 0; J <= 128; ++J) {
          const qreal X = J / 128.0;
          const QPointF Point(X, Y + 0.15*std::sin(6*X + 2*Y) + 0.08*std::cos(10*X - 3*Y));
          if (J == 0) Line.moveTo(Point);
          else Line.lineTo(Point);
        }
        P.drawPath(Line);
      }
    } else if (Style == ThemeShaders::Style::Silk) {
      QLinearGradient Folds(0, 0, 0.36, 0.82);
      Folds.setSpread(QGradient::ReflectSpread);
      const QColor Pearl = Dark ? QColor("#9b7962") : QColor("#fff7e5");
      for (int I = 0; I <= 3; ++I) {
        Folds.setColorAt(I / 4.0, Base);
        Folds.setColorAt((I + 0.72) / 4.0, Pearl);
      }
      Folds.setColorAt(1, Base);
      P.fillRect(QRectF(0, 0, 1, 1), Folds);
    } else {
      for (int I = 0; I < 3; ++I) {
        QColor Glow = I == 1 ? QColor("#9e82dd") : QColor("#54c5ab");
        QRadialGradient Ribbon(QPointF(0.15 + I*0.39, 0.78 - I*0.26), 0.58);
        Glow.setAlpha(Dark ? 158 : 114);
        Ribbon.setColorAt(0, Glow);
        Glow.setAlpha(0);
        Ribbon.setColorAt(1, Glow);
        P.fillRect(QRectF(0, 0, 1, 1), Ribbon);
      }
    }
    return Image;
  }

  QWidget *Window;
  QTimer Timer;
  QElapsedTimer Clock;
  qint64 Milliseconds = 0;
  ThemeShaders::Style Style = ThemeShaders::Style::Plain;
  QColor Base, Accent;
  bool Dark = false;
  bool Animated = true;
  bool Fallback = false;
  bool Dirty = true;
  float LastAspect = 0;
  QImage Frame;
};
