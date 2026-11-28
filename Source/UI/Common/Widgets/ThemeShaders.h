#pragma once

#include <QColor>
#include <QImage>
#include <QSize>

namespace ThemeShaders {

enum class Style { Plain, Aurora, Silk, Contour };

// 时间来自可见窗口的动画时钟。尺寸是实际离屏分辨率，独立于窗口的逻辑大小。
QImage Render(Style Effect, const QSize &Pixels, float Aspect, const QColor &Base,
              const QColor &Accent, bool Dark, float Seconds);

} // namespace ThemeShaders
