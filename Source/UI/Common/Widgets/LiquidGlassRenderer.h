#pragma once

#include <QColor>
#include <QImage>
#include <QPixmap>
#include <QPoint>
#include <QSize>
#include <QString>

namespace LiquidGlass {

struct LensParameters {
  QSize Size;
  QPoint Origin;
  qreal Dpr = 1.0;
  qreal Radius = 0.0;
  QColor Tint;
  QColor Accent;
  bool Dark = false;
  bool operator==(const LensParameters &) const = default;
};

// QWidget 合成离屏镜片，保留原生透明窗口与普通子控件的绘制顺序。
// 仅在 GUI 线程调用；上下文、壁纸纹理和模糊结果由所有镜片共享。
QImage RenderLens(const LensParameters &Parameters, const QPixmap &Wallpaper);
QString RendererDescription();
quint64 RenderCount();

} // 命名空间 LiquidGlass
