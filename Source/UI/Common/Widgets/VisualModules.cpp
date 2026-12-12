#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <dwmapi.h>
#include <iphlpapi.h>
#include <netioapi.h>
#include <psapi.h>
#include <tlhelp32.h>

#include "VisualModules.h"

#include "../../../../Platform/AegisCoreCall.h"
#include "../../../../Platform/AegisCoreClient.h"
#include "../../../../Platform/AegisDiskCall.h"
#include "../../../../Platform/AegisSentinelCall.h"
#include "../../../../Platform/VtStatusProtocol.h"
#include "../../../AppContext.h"
#include "../RuntimeLanguage.h"
#include "imgui.h"

#include <QDateTime>
#include <QEvent>
#include <QFont>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonObject>
#include <QLinearGradient>
#include <QMetaObject>
#include <QPaintEvent>
#include <QPainter>
#include <QPen>
#include <QPointer>
#include <QScreen>
#include <QStringList>
#include <QThread>

#include <algorithm>
#include <cmath>
#include <mutex>
#include <string>
#include <vector>

namespace AegisNT {
namespace {

constexpr float KCardInset = 4.0f;
constexpr float KCardRadius = 8.0f;
constexpr float KTopBarHeight = 0.0f;

// 极简半透明HUD调色板（暖金色标题、淡紫色按键、
// 柔和的霓虹灯语义值经过调整，可在半透明卡片上实现清晰的可读性）。
const QColor KHudTitleGold("#FFF4D66E");
const QColor KHudLabelViolet("#FFD7AAFF");
const QColor KHudValMint("#FF8FF5A8");
const QColor KHudValAmber("#FFF7D48C");
const QColor KHudValCoral("#FFFF8C8C");
const QColor KHudValIce("#FFF4F8FF");
const QColor KHudMuted("#FFC6D3E6");

struct HudCardMetrics {
  float FontSize = 15.0f;
  float LabelSize = 15.0f;
  float PillSize = 12.5f;
  float PadX = 11.0f;
  float PadY = 8.0f;
  float HeaderHeight = 21.0f;
  float DividerGap = 6.0f;
  float RowHeight = 20.0f;
  float Scale = 1.0f;

  explicit HudCardMetrics(int Size, float ViewportScale = 1.0f) {
    FontSize = std::clamp(float(std::clamp(Size, 10, 28)) * ViewportScale,
                          10.0f, 34.0f);
    Scale = std::max(0.76f, FontSize / 14.0f);
    LabelSize = FontSize;
    PillSize = std::max(12.0f, std::round(FontSize * 0.86f));
    PadX = std::max(10.0f, std::round(11.0f * Scale));
    PadY = std::max(7.0f, std::round(8.0f * Scale));
    HeaderHeight = std::max(22.0f, std::round(FontSize * 1.50f));
    DividerGap = std::max(4.0f, std::round(5.0f * Scale));
    RowHeight = std::max(21.0f, std::round(FontSize * 1.56f));
  }

  int TotalHeight(int Rows, float ExtraHeight = 0.0f) const {
    const float Inner = KTopBarHeight + 2.0f * PadY + HeaderHeight + DividerGap +
                        float(std::max(1, Rows)) * RowHeight + ExtraHeight;
    return int(std::ceil(Inner + 2.0f * KCardInset));
  }

  int TotalWidth(float BaseWidth) const {
    return int(std::ceil(BaseWidth * Scale + 2.0f * KCardInset));
  }
};

ImU32 Rgba(const QColor &Color, float Alpha) {
  const auto Channel = [](int Value, float Scale) {
    return ImU32(std::clamp(int(std::lround(Value * Scale)), 0, 255));
  };
  return (Channel(Color.alpha(), Alpha) << 24) |
         (Channel(Color.blue(), 1.0f) << 16) |
         (Channel(Color.green(), 1.0f) << 8) | Channel(Color.red(), 1.0f);
}

QColor MixColor(const QColor &A, const QColor &B, float T) {
  const float Clamped = std::clamp(T, 0.0f, 1.0f);
  const auto Blend = [Clamped](int Left, int Right) {
    return std::clamp(int(std::lround(Left + (Right - Left) * Clamped)), 0, 255);
  };
  return QColor(Blend(A.red(), B.red()), Blend(A.green(), B.green()),
                Blend(A.blue(), B.blue()), Blend(A.alpha(), B.alpha()));
}

QColor HudKeyColor(const QColor &Accent) {
  return MixColor(KHudLabelViolet, Accent, 0.22f);
}

QColor ShiftAccentHue(const QColor &Base, int DeltaHue) {
  float H = 0.0f, S = 0.0f, V = 0.0f, A = 1.0f;
  Base.getHsvF(&H, &S, &V, &A);
  if (H < 0.0f)
    H = 0.56f;
  float NextH = std::fmod(H + float(DeltaHue) / 360.0f + 1.0f, 1.0f);
  return QColor::fromHsvF(NextH, std::clamp(std::max(S, 0.55f), 0.0f, 1.0f),
                          std::clamp(std::max(V, 0.88f), 0.0f, 1.0f), A);
}

template <typename DrawLabelFn>
void DrawShadowLabel(ImDrawList *Draw, float X, float Y, float Size,
                     const QColor &Color, float Alpha, const QString &Text,
                     const DrawLabelFn &Label) {
  if (Text.isEmpty())
    return;
  // 单通道着色器轮廓 (MSDF) 或清晰的阴影（位图后备）
  // 保持小型半透明 HUD 标签清晰，没有模糊的 4 路位图出血。
  const unsigned Outline = Rgba(QColor("#FF050A12"), Alpha * 0.82f);
  Label(Draw, X, Y, Size, Rgba(Color, Alpha), Text, Outline, 0.85f, 1.0f);
}

template <typename MeasureFn, typename DrawLabelFn>
void DrawRightPair(ImDrawList *Draw, float RightX, float Y, float Size,
                   const QString &LeftVal, const QColor &LeftColor,
                   const QString &RightVal, const QColor &RightColor,
                   const QColor &SlashColor, float Alpha,
                   const MeasureFn &Measure, const DrawLabelFn &Label) {
  const QString Sep = QStringLiteral(" / ");
  const float RightW = Measure(Size, RightVal);
  const float SepW = Measure(Size, Sep);
  const float LeftW = Measure(Size, LeftVal);
  float X = RightX - (LeftW + SepW + RightW);
  DrawShadowLabel(Draw, X, Y, Size, LeftColor, Alpha, LeftVal, Label);
  X += LeftW;
  DrawShadowLabel(Draw, X, Y, Size, SlashColor, Alpha * 0.92f, Sep, Label);
  X += SepW;
  DrawShadowLabel(Draw, X, Y, Size, RightColor, Alpha, RightVal, Label);
}

QString Elide(const std::function<float(float, const QString &)> &Measure,
              const QString &Text, float Size, float Width) {
  if (!Measure || Text.isEmpty())
    return Text;
  if (Width <= 0.0f)
    return {};
  if (Measure(Size, Text) <= Width)
    return Text;
  const QString Suffix = QStringLiteral("\u2026");
  QString Result;
  for (qsizetype Index = 0; Index < Text.size(); ++Index) {
    const QString Candidate = Text.left(Index + 1) + Suffix;
    if (Measure(Size, Candidate) > Width) {
      Result = Text.left(Index) + Suffix;
      break;
    }
  }
  return Result.isEmpty() ? Suffix : Result;
}

QString MiddleElide(const std::function<float(float, const QString &)> &Measure,
                    const QString &Text, float Size, float Width) {
  if (!Measure || Text.isEmpty())
    return Text;
  if (Width <= 0.0f)
    return {};
  if (Measure(Size, Text) <= Width)
    return Text;
  const QString Mid = QStringLiteral("\u2026");
  if (Measure(Size, Mid) > Width)
    return Mid;
  qsizetype LeftLen = 0;
  qsizetype RightLen = 0;
  const qsizetype Total = Text.size();
  // 保留比头部（驱动器/文件夹）稍多的尾部（文件名）。
  while (LeftLen + RightLen + 1 < Total) {
    const bool GrowRight = (RightLen <= LeftLen + 6);
    const qsizetype NextLeft = GrowRight ? LeftLen : LeftLen + 1;
    const qsizetype NextRight = GrowRight ? RightLen + 1 : RightLen;
    const QString Candidate =
        Text.left(NextLeft) + Mid + Text.right(NextRight);
    if (Measure(Size, Candidate) > Width)
      break;
    LeftLen = NextLeft;
    RightLen = NextRight;
  }
  if (LeftLen == 0 && RightLen == 0)
    return Mid;
  return Text.left(LeftLen) + Mid + Text.right(RightLen);
}

// 超洁净半透明玻璃纱（无边框、透气、让桌面呼吸）。
void DrawHudCardFrame(ImDrawList *Draw, float CanvasWidth, float CanvasHeight,
                      const QColor &Background, const QColor &Accent,
                      float Alpha, bool ShowBackground) {
  Q_UNUSED(Accent);
  if (!Draw || !ShowBackground)
    return;
  const ImVec2 Min{KCardInset, KCardInset};
  const ImVec2 Max{std::max(KCardInset + 2.0f, CanvasWidth - KCardInset),
                   std::max(KCardInset + 2.0f, CanvasHeight - KCardInset)};
  // 半透明面纱后面散发着柔软的羽毛光芒。
  Draw->AddRectFilled({Min.x - 1.5f, Min.y - 1.0f},
                      {Max.x + 1.5f, Max.y + 1.5f},
                      Rgba(QColor("#FF000000"), Alpha * 0.06f),
                      KCardRadius + 2.0f);
  Draw->AddRectFilled(Min, Max, Rgba(Background, Alpha * 0.16f), KCardRadius);
}

// 干净的暖金色标题行，带有可选的内联右侧状态文本（无框）。
template <typename MeasureFn, typename DrawLabelFn>
float DrawHudHeader(ImDrawList *Draw, float CanvasWidth,
                    const HudCardMetrics &Metrics, const QColor &Accent,
                    const QColor &DotColor, const QString &TitleText,
                    const QString &PillText, const QColor &PillColor,
                    float Alpha, const MeasureFn &Measure,
                    const DrawLabelFn &Label) {
  Q_UNUSED(Accent);
  Q_UNUSED(DotColor);
  const float Left = KCardInset + Metrics.PadX;
  const float Right = CanvasWidth - KCardInset - Metrics.PadX;
  const float HeaderTop = KCardInset + KTopBarHeight + Metrics.PadY;
  const float CenterY = HeaderTop + Metrics.HeaderHeight * 0.5f;
  const float TitleFont = Metrics.FontSize + 1.0f;

  float PillLeft = Right;
  if (!PillText.isEmpty()) {
    const float PillTextW = Measure(Metrics.PillSize, PillText);
    PillLeft = Right - PillTextW;
    DrawShadowLabel(Draw, PillLeft,
                    CenterY - Metrics.PillSize * 0.5f - 0.5f, Metrics.PillSize,
                    PillColor, Alpha, PillText, Label);
  }

  const float MaxTitleW = std::max(24.0f, PillLeft - Left - 8.0f);
  const QString FittedTitle = Elide(Measure, TitleText, TitleFont, MaxTitleW);
  DrawShadowLabel(Draw, Left, CenterY - TitleFont * 0.5f - 0.5f,
                  TitleFont, KHudTitleGold, Alpha, FittedTitle,
                  Label);

  return HeaderTop + Metrics.HeaderHeight + Metrics.DividerGap;
}

void DrawSubtleDivider(ImDrawList *Draw, float Left, float Right, float Y,
                       float Alpha) {
  if (!Draw || Right <= Left)
    return;
  Draw->AddRectFilledMultiColor(
      {Left, Y}, {Right, Y + 1.0f},
      Rgba(QColor("#FFFFFFFF"), Alpha * 0.08f),
      Rgba(QColor("#FFFFFFFF"), Alpha * 0.02f),
      Rgba(QColor("#FFFFFFFF"), Alpha * 0.02f),
      Rgba(QColor("#FFFFFFFF"), Alpha * 0.08f));
}

// 绘制黑色轮廓的霓虹灯线段（经典 ESP 在任何背景上可见）。
void DrawEspSegment(ImDrawList *Draw, const ImVec2 &A, const ImVec2 &B,
                    const QColor &Color, float Alpha, float Stroke,
                    bool Glow) {
  if (Glow) {
    Draw->AddLine(A, B, Rgba(Color, Alpha * 0.28f), Stroke + 4.0f);
  }
  Draw->AddLine(A, B, Rgba(QColor("#FF020408"), Alpha * 0.90f), Stroke + 2.0f);
  Draw->AddLine(A, B, Rgba(Color, Alpha), Stroke);
}

bool IsCloaked(HWND Handle) {
  int Cloaked = 0;
  if (SUCCEEDED(DwmGetWindowAttribute(Handle, DWMWA_CLOAKED, &Cloaked,
                                      sizeof(Cloaked))))
    return Cloaked != 0;
  return false;
}

QRect FrameBounds(HWND Handle) {
  RECT Frame{};
  if (SUCCEEDED(DwmGetWindowAttribute(Handle, DWMWA_EXTENDED_FRAME_BOUNDS, &Frame,
                                      sizeof(Frame))) &&
      Frame.right > Frame.left && Frame.bottom > Frame.top)
    return QRect(QPoint(Frame.left, Frame.top),
                 QSize(Frame.right - Frame.left, Frame.bottom - Frame.top));
  if (GetWindowRect(Handle, &Frame) && Frame.right > Frame.left &&
      Frame.bottom > Frame.top)
    return QRect(QPoint(Frame.left, Frame.top),
                 QSize(Frame.right - Frame.left, Frame.bottom - Frame.top));
  return {};
}

QRect FrameBoundsWithInset(HWND Handle, QMargins *OutInset,
                           QSize *OutRawSize = nullptr) {
  RECT WinRect{};
  const bool HasWin = GetWindowRect(Handle, &WinRect) &&
                      WinRect.right > WinRect.left &&
                      WinRect.bottom > WinRect.top;
  if (HasWin && OutRawSize) {
    *OutRawSize =
        QSize(WinRect.right - WinRect.left, WinRect.bottom - WinRect.top);
  }
  RECT DwmRect{};
  const bool HasDwm =
      SUCCEEDED(DwmGetWindowAttribute(Handle, DWMWA_EXTENDED_FRAME_BOUNDS,
                                      &DwmRect, sizeof(DwmRect))) &&
      DwmRect.right > DwmRect.left && DwmRect.bottom > DwmRect.top;
  if (HasDwm && HasWin) {
    if (OutInset) {
      *OutInset = QMargins(
          std::clamp(int(DwmRect.left - WinRect.left), -32, 32),
          std::clamp(int(DwmRect.top - WinRect.top), -32, 32),
          std::clamp(int(WinRect.right - DwmRect.right), -32, 32),
          std::clamp(int(WinRect.bottom - DwmRect.bottom), -32, 32));
    }
    return QRect(QPoint(DwmRect.left, DwmRect.top),
                 QSize(DwmRect.right - DwmRect.left,
                       DwmRect.bottom - DwmRect.top));
  }
  if (OutInset)
    *OutInset = QMargins();
  if (HasDwm)
    return QRect(QPoint(DwmRect.left, DwmRect.top),
                 QSize(DwmRect.right - DwmRect.left,
                       DwmRect.bottom - DwmRect.top));
  if (HasWin)
    return QRect(QPoint(WinRect.left, WinRect.top),
                 QSize(WinRect.right - WinRect.left,
                       WinRect.bottom - WinRect.top));
  return {};
}

// 零 DWM 滞后快速边界：GetWindowRect 在内核中同步更新
// 每个移动帧，而 DWMWA_EXTENDED_FRAME_BOUNDS 可能会滞后 1-2 个垂直同步，
// 需要跨进程 DWM IPC。我们在纯期间重用缓存的阴影插图
// 平移拖动并在窗口大小变化时自动重新校准。
QRect FastFrameBounds(HWND Handle, QMargins &ShadowInset, QSize &LastRawSize) {
  RECT Raw{};
  if (!GetWindowRect(Handle, &Raw) || Raw.right <= Raw.left ||
      Raw.bottom <= Raw.top)
    return {};
  const QSize RawSize(Raw.right - Raw.left, Raw.bottom - Raw.top);
  if (RawSize != LastRawSize) {
    return FrameBoundsWithInset(Handle, &ShadowInset, &LastRawSize);
  }
  const int Left = Raw.left + ShadowInset.left();
  const int Top = Raw.top + ShadowInset.top();
  const int Right = Raw.right - ShadowInset.right();
  const int Bottom = Raw.bottom - ShadowInset.bottom();
  if (Right > Left && Bottom > Top)
    return QRect(QPoint(Left, Top), QSize(Right - Left, Bottom - Top));
  return QRect(QPoint(Raw.left, Raw.top), RawSize);
}

// DWM / GetWindowRect 返回窗口所在监视器的物理像素，
//，而覆盖窗口定位并渲染在 Qt 的逻辑像素中。
// 桥接两者所需的一切都源自拥有
// 重叠，因为两个模块都绘制到该表面中。
struct OverlaySpace {
  QScreen *Screen = nullptr;
  qreal Dpr = 1.0;
  QRect Available; // 覆盖屏幕的逻辑工作区
  QRect Desktop;   // 覆盖屏幕的设备像素中的相同工作区域
};

OverlaySpace ResolveOverlaySpace(QScreen *Target, const QRect &Available) {
  OverlaySpace Space;
  Space.Screen = Target ? Target : QGuiApplication::primaryScreen();
  if (Space.Screen && Space.Screen->devicePixelRatio() > 0.0)
    Space.Dpr = Space.Screen->devicePixelRatio();
  Space.Available = Available;
  const auto Device = [&Space](int Value) {
    return int(std::lround(Value * Space.Dpr));
  };
  Space.Desktop =
      QRect(QPoint(Device(Available.left()), Device(Available.top())),
            QSize(std::max(1, Device(Available.width())),
                  std::max(1, Device(Available.height()))));
  return Space;
}

// 解析支持窗口的监视器，以便其物理矩形可以
// 锚定到匹配的 QScreen。 Qt 保持每个屏幕的本机（物理）
// 位于 QScreen::geometry() 的左上角，并且仅缩放大小，因此比较
//来源准确识别显示器，包括次要和消极
// 定位的。 QScreen::name() 是 Windows 上的友好监视器名称，因此它
// 仅用作辅助提示。
QString MonitorDeviceName(HWND Handle, QRect *Physical) {
  const HMONITOR Monitor = MonitorFromWindow(Handle, MONITOR_DEFAULTTONEAREST);
  if (!Monitor)
    return {};
  MONITORINFOEXW Info{};
  Info.cbSize = sizeof(Info);
  if (!GetMonitorInfoW(Monitor, &Info))
    return {};
  if (Physical) {
    const RECT &Bounds = Info.rcMonitor;
    *Physical = QRect(QPoint(Bounds.left, Bounds.top),
                      QSize(Bounds.right - Bounds.left,
                            Bounds.bottom - Bounds.top));
  }
  return QString::fromWCharArray(Info.szDevice);
}

QScreen *ScreenForMonitor(const QString &Device, const QRect &Physical,
                          QScreen *Fallback) {
  const QList<QScreen *> Screens = QGuiApplication::screens();
  if (!Physical.isEmpty()) {
    for (QScreen *Candidate : Screens) {
      if (Candidate && Candidate->geometry().topLeft() == Physical.topLeft())
        return Candidate;
    }
  }
  if (!Device.isEmpty()) {
    for (QScreen *Candidate : Screens) {
      if (Candidate &&
          Candidate->name().compare(Device, Qt::CaseInsensitive) == 0)
        return Candidate;
    }
  }
  if (!Physical.isEmpty()) {
    // 最后的手段：缩放后的逻辑大小必须覆盖物理大小。
    for (QScreen *Candidate : Screens) {
      if (!Candidate)
        continue;
      const qreal Dpr =
          Candidate->devicePixelRatio() > 0.0 ? Candidate->devicePixelRatio() : 1.0;
      const QSize Scaled(Candidate->geometry().width() * Dpr,
                         Candidate->geometry().height() * Dpr);
      if (qAbs(Scaled.width() - Physical.width()) <= 2 &&
          qAbs(Scaled.height() - Physical.height()) <= 2)
        return Candidate;
    }
  }
  return Fallback ? Fallback : QGuiApplication::primaryScreen();
}

// 将 Win32 物理矩形转换为覆盖层的设备像素空间。
// 结果以与 OverlaySpace::Desktop 相同的坐标表示，因此
// 现有的 DrawContent() 数学（框架 - 桌面）/ devicePixelRatio() 产量
// 在每个监视器和缩放因子上覆盖本地逻辑像素。
QRect PhysicalToOverlay(const QRect &Physical, HWND Handle,
                        const OverlaySpace &Space) {
  if (Physical.isEmpty() || !Space.Screen || Space.Available.isEmpty())
    return {};
  QRect MonitorBounds;
  const QString Device = MonitorDeviceName(Handle, &MonitorBounds);
  QScreen *Target = ScreenForMonitor(Device, MonitorBounds, Space.Screen);
  QPointF LogicalTopLeft;
  QSizeF LogicalSize;
  if (Target && !MonitorBounds.isEmpty()) {
    const qreal Dpr =
        Target->devicePixelRatio() > 0.0 ? Target->devicePixelRatio() : 1.0;
    // 镜像 QHighDpiScaling::mapPositionFromNative(): Qt 保留显示器的
    // 物理左上角及其周围的缩放偏移。
    const QRect ScreenLogical = Target->geometry();
    LogicalTopLeft = QPointF(
        ScreenLogical.left() + (Physical.left() - MonitorBounds.left()) / Dpr,
        ScreenLogical.top() + (Physical.top() - MonitorBounds.top()) / Dpr);
    LogicalSize = QSizeF(Physical.width() / Dpr, Physical.height() / Dpr);
  } else {
    // 没有监视器数据，假设矩形位于覆盖屏幕上
    // 并将其锚定在该屏幕的本机原点上，就像正常路径一样。
    const qreal Dpr = Space.Dpr > 0.0 ? Space.Dpr : 1.0;
    const QRect ScreenLogical = Space.Screen->geometry();
    LogicalTopLeft =
        QPointF(ScreenLogical.left() +
                    (Physical.left() - ScreenLogical.left()) / Dpr,
                ScreenLogical.top() +
                    (Physical.top() - ScreenLogical.top()) / Dpr);
    LogicalSize = QSizeF(Physical.width() / Dpr, Physical.height() / Dpr);
  }
  const qreal Dpr = Space.Dpr > 0.0 ? Space.Dpr : 1.0;
  const QPointF DeviceTopLeft(
      Space.Desktop.left() +
          (LogicalTopLeft.x() - Space.Available.left()) * Dpr,
      Space.Desktop.top() + (LogicalTopLeft.y() - Space.Available.top()) * Dpr);
  return QRect(
      QPoint(int(std::lround(DeviceTopLeft.x())),
             int(std::lround(DeviceTopLeft.y()))),
      QSize(std::max(1, int(std::lround(LogicalSize.width() * Dpr))),
            std::max(1, int(std::lround(LogicalSize.height() * Dpr)))));
}

// 模块预览时（或刚预览时）使用的可读占位符矩形
// 已启用）并且没有真正的桌面窗口可用于目标。
QRect SampleOverlayFrame(const OverlaySpace &Space) {
  if (!Space.Screen || Space.Available.isEmpty())
    return {};
  const int Width = std::clamp(Space.Available.width() / 3, 280, 640);
  const int Height = std::clamp(Space.Available.height() / 3, 180, 420);
  const int Left =
      Space.Available.left() + std::clamp(Space.Available.width() / 8, 24, 240);
  const int Top =
      Space.Available.top() + std::clamp(Space.Available.height() / 6, 24, 200);
  const qreal Dpr = Space.Dpr > 0.0 ? Space.Dpr : 1.0;
  return QRect(
      QPoint(Space.Desktop.left() +
                 int(std::lround((Left - Space.Available.left()) * Dpr)),
             Space.Desktop.top() +
                 int(std::lround((Top - Space.Available.top()) * Dpr))),
      QSize(std::max(1, int(std::lround(Width * Dpr))),
            std::max(1, int(std::lround(Height * Dpr)))));
}

QString WindowTitle(HWND Handle) {
  const int Length = GetWindowTextLengthW(Handle);
  if (Length <= 0)
    return {};
  std::wstring Buffer(static_cast<size_t>(Length) + 1, L'\0');
  const int Written = GetWindowTextW(Handle, Buffer.data(), Length + 1);
  if (Written <= 0)
    return {};
  return QString::fromWCharArray(Buffer.data(), Written);
}

QString WindowClass(HWND Handle) {
  wchar_t Buffer[256]{};
  const int Written = GetClassNameW(Handle, Buffer, 256);
  if (Written <= 0)
    return {};
  return QString::fromWCharArray(Buffer, Written);
}

QString ProcessName(DWORD Pid) {
  if (Pid == 0)
    return {};
  const HANDLE Process =
      OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, Pid);
  if (!Process)
    return {};
  wchar_t Path[32768]{};
  DWORD Size = 32768;
  QString Name;
  if (QueryFullProcessImageNameW(Process, 0, Path, &Size) && Size > 0) {
    const QString Full = QString::fromWCharArray(Path, static_cast<qsizetype>(Size));
    Name = Full.mid(Full.lastIndexOf('\\') + 1);
  }
  CloseHandle(Process);
  return Name;
}

QString ExtractCommandArgs(const QString &CommandLine) {
  const QString Trimmed = CommandLine.trimmed();
  if (Trimmed.isEmpty())
    return {};
  qsizetype Index = 0;
  const qsizetype Length = Trimmed.size();
  if (Trimmed.at(0) == QLatin1Char('"')) {
    ++Index;
    while (Index < Length && Trimmed.at(Index) != QLatin1Char('"'))
      ++Index;
    if (Index < Length && Trimmed.at(Index) == QLatin1Char('"'))
      ++Index;
  } else {
    while (Index < Length && !Trimmed.at(Index).isSpace())
      ++Index;
  }
  return Trimmed.mid(Index).trimmed();
}

QString QueryProcessCommandLine(HANDLE Process) {
  if (!Process)
    return {};
  struct NtUnicodeString {
    USHORT Length;
    USHORT MaximumLength;
    PWSTR Buffer;
  };
  using NtQueryInfoProcFn = LONG(NTAPI *)(HANDLE, ULONG, PVOID, ULONG, PULONG);
  static const NtQueryInfoProcFn QueryFn = []() -> NtQueryInfoProcFn {
    const HMODULE Ntdll = GetModuleHandleW(L"ntdll.dll");
    if (!Ntdll)
      return nullptr;
    return reinterpret_cast<NtQueryInfoProcFn>(
        GetProcAddress(Ntdll, "NtQueryInformationProcess"));
  }();
  if (!QueryFn)
    return {};

  constexpr ULONG ProcessCommandLineInformation = 60;
  ULONG Needed = 0;
  std::vector<BYTE> Buffer(1024, 0);
  LONG Status = QueryFn(Process, ProcessCommandLineInformation, Buffer.data(),
                        static_cast<ULONG>(Buffer.size()), &Needed);
  if (Status < 0 && Needed > Buffer.size() && Needed <= 65536) {
    Buffer.assign(Needed + 16, 0);
    Status = QueryFn(Process, ProcessCommandLineInformation, Buffer.data(),
                     static_cast<ULONG>(Buffer.size()), &Needed);
  }
  if (Status < 0 || Buffer.size() < sizeof(NtUnicodeString))
    return {};
  const auto *Str = reinterpret_cast<const NtUnicodeString *>(Buffer.data());
  if (!Str->Buffer || Str->Length == 0)
    return {};
  const auto BaseAddr = reinterpret_cast<uintptr_t>(Buffer.data());
  const auto EndAddr = BaseAddr + Buffer.size();
  const auto StrAddr = reinterpret_cast<uintptr_t>(Str->Buffer);
  if (StrAddr < BaseAddr || StrAddr + Str->Length > EndAddr)
    return {};
  return QString::fromWCharArray(Str->Buffer,
                                 static_cast<qsizetype>(Str->Length / sizeof(wchar_t)));
}

QList<WindowEspModule *> &ActiveWindowEspModules() {
  static QList<WindowEspModule *> Instances;
  return Instances;
}

QList<WindowInfoModule *> &ActiveWindowInfoModules() {
  static QList<WindowInfoModule *> Instances;
  return Instances;
}

QList<NotificationFeedModule *> &ActiveNotificationModules() {
  static QList<NotificationFeedModule *> Instances;
  return Instances;
}

QString FormatByteRate(double BytesPerSec) {
  if (BytesPerSec < 1024.0)
    return QStringLiteral("%1 B/s").arg(int(std::lround(BytesPerSec)));
  if (BytesPerSec < 1024.0 * 1024.0)
    return QStringLiteral("%1 KB/s").arg(BytesPerSec / 1024.0, 0, 'f', 1);
  return QStringLiteral("%1 MB/s").arg(BytesPerSec / (1024.0 * 1024.0), 0, 'f', 2);
}

QString FormatCompactRate(double BytesPerSec) {
  if (BytesPerSec < 1024.0)
    return QStringLiteral("%1B").arg(int(std::lround(BytesPerSec)));
  if (BytesPerSec < 1024.0 * 1024.0)
    return QStringLiteral("%1K").arg(BytesPerSec / 1024.0, 0, 'f', 0);
  return QStringLiteral("%1M").arg(BytesPerSec / (1024.0 * 1024.0), 0, 'f', 1);
}

QString FormatCountRate(quint64 PerSec) {
  if (PerSec >= 1000000ULL)
    return QStringLiteral("%1M/s").arg(double(PerSec) / 1000000.0, 0, 'f', 2);
  if (PerSec >= 1000ULL)
    return QStringLiteral("%1K/s").arg(double(PerSec) / 1000.0, 0, 'f', 1);
  return QStringLiteral("%1/s").arg(PerSec);
}

QString TcpStateLabel(DWORD State) {
  switch (State) {
  case MIB_TCP_STATE_ESTAB: return QStringLiteral("ESTAB");
  case MIB_TCP_STATE_SYN_SENT: return QStringLiteral("SYN");
  case MIB_TCP_STATE_SYN_RCVD: return QStringLiteral("SYN_R");
  case MIB_TCP_STATE_FIN_WAIT1:
  case MIB_TCP_STATE_FIN_WAIT2: return QStringLiteral("FIN");
  case MIB_TCP_STATE_CLOSE_WAIT: return QStringLiteral("CLOSE_W");
  case MIB_TCP_STATE_TIME_WAIT: return QStringLiteral("TIME_W");
  case MIB_TCP_STATE_LISTEN: return QStringLiteral("LISTEN");
  default: return QStringLiteral("TCP");
  }
}

QColor SampleFlowAccent(const QColor &StartColor, const QColor &EndColor,
                        float Phase) {
  const float Wrapped = Phase - std::floor(Phase);
  const float Wave = 0.5f - 0.5f * std::cos(Wrapped * 6.28318530718f);
  return MixColor(StartColor, EndColor, Wave);
}

bool IsOwnProcessWindow(HWND Handle) {
  DWORD Pid = 0;
  GetWindowThreadProcessId(Handle, &Pid);
  return Pid == GetCurrentProcessId();
}

QString FormatFlags(DWORD Style, DWORD ExStyle, bool Minimized, bool Hung) {
  QStringList Flags;
  if (ExStyle & WS_EX_TOPMOST)
    Flags << QStringLiteral("topmost");
  if (ExStyle & WS_EX_LAYERED)
    Flags << QStringLiteral("layered");
  if (ExStyle & WS_EX_TOOLWINDOW)
    Flags << QStringLiteral("tool");
  if (ExStyle & WS_EX_NOACTIVATE)
    Flags << QStringLiteral("no-activate");
  if (Style & WS_POPUP)
    Flags << QStringLiteral("popup");
  if (Minimized)
    Flags << QStringLiteral("minimized");
  if (Hung)
    Flags << QStringLiteral("hung");
  return Flags.isEmpty() ? QStringLiteral("normal") : Flags.join(' ');
}

int RuleCount() {
  const QJsonObject Monitor =
      ApplicationContext().Configuration.value("Monitor").toObject();
  if (Monitor.contains("Rules"))
    return Monitor.value("Rules").toArray().size();
  return Monitor.value("RulesV3").toArray().size();
}

} // namespace

// ---------------------------------------------------------------- kernel badge

KernelBadgeModule::KernelBadgeModule()
    : VisualOverlayModule(QLatin1String(ModuleId), QStringLiteral("Kernel badge"),
                          QStringLiteral("Driver channel, hook and rule status.")) {}

QJsonObject KernelBadgeModule::DefaultAppearance() const {
  return QJsonObject{{"Anchor", 6},        {"OffsetX", 24},
                     {"OffsetY", -24},     {"Opacity", 96},
                     {"Background", true}, {"BackgroundColor", "#FF0A1018"},
                     {"AccentColor", "#FF6CE5B8"}, {"FontSize", 15},
                     {"ShowHooks", true},  {"ShowRules", true},
                     {"PollSeconds", 3}};
}

QSize KernelBadgeModule::DesignSize(const QJsonObject &Values) const {
  const HudCardMetrics Metrics(ReadInt(Values, "FontSize", 15, 10, 28),
                               ViewportScale());
  int Rows = 0;
  if (ReadBool(Values, "ShowHooks", true))
    ++Rows;
  if (ReadBool(Values, "ShowRules", true))
    ++Rows;
  if (Rows == 0) {
    const float Inner = KTopBarHeight + 2.0f * Metrics.PadY + Metrics.HeaderHeight;
    return QSize(Metrics.TotalWidth(236.0f),
                 int(std::ceil(Inner + 2.0f * KCardInset)));
  }
  return QSize(Metrics.TotalWidth(236.0f), Metrics.TotalHeight(Rows));
}

bool KernelBadgeModule::Tick(qint64 NowNs, const QJsonObject &Values) {
  Q_UNUSED(NowNs);
  const bool Open = GlobalAegisCoreClient().IsDeviceOpened();
  int Hooks = ActiveHooks;
  if (ReadBool(Values, "ShowHooks", true)) {
    std::vector<HOOK_RECORD> Records;
    if (QueryHooks(Records)) {
      Hooks = 0;
      for (const auto &Record : Records)
        if (Record.State == HOOK_STATE_ACTIVE)
          ++Hooks;
    }
  }
  int Rules = RuleCount();
  const bool Changed = !Sampled || Open != DeviceOpen || Hooks != ActiveHooks ||
                       Rules != RuleCountStored;
  DeviceOpen = Open;
  ActiveHooks = Hooks;
  RuleCountStored = Rules;
  Sampled = true;
  return Changed;
}

int KernelBadgeModule::TickIntervalMs(const QJsonObject &Values) const {
  return std::clamp(ReadInt(Values, "PollSeconds", 3, 1, 60), 1, 60) * 1000;
}

QString KernelBadgeModule::StatusTag() const {
  return DeviceOpen ? TranslateText("On") : TranslateText("Off");
}

void KernelBadgeModule::DrawContent(ImDrawList *Draw, float Alpha,
                                    const QJsonObject &Values) {
  const QColor Accent = ReadColor(Values, "AccentColor", QColor("#FF6CE5B8"));
  const QColor Background =
      ReadColor(Values, "BackgroundColor", QColor("#FF0A1018"));
  const int FontSize = ReadInt(Values, "FontSize", 15, 10, 28);
  const bool ShowBackground = ReadBool(Values, "Background", true);
  const HudCardMetrics Metrics(FontSize, ViewportScale());
  const QSize CardSize = DesignSize(Values);
  const float Width = float(CardSize.width());
  const float Height = float(CardSize.height());
  DrawHudCardFrame(Draw, Width, Height, Background, Accent, Alpha,
                   ShowBackground);

  const QColor GoodColor = KHudValMint;
  const QColor BadColor = KHudValCoral;
  const QColor LabelColor = HudKeyColor(Accent);
  const QColor StateColor = DeviceOpen ? GoodColor : BadColor;
  const QString PillText =
      DeviceOpen ? QStringLiteral("LIVE") : QStringLiteral("OFFLINE");

  const auto Measure = [this](float Size, const QString &Text) {
    return MeasureText(Size, Text);
  };
  const auto Label = [this](ImDrawList *List, float X, float Y, float Size,
                            unsigned Color, const QString &Text,
                            unsigned OutlineColor = 0,
                            float OutlineRadius = 0.0f,
                            float OutlineSoftness = 1.0f) {
    DrawLabel(List, X, Y, Size, Color, Text, OutlineColor, OutlineRadius,
              OutlineSoftness);
  };

  const bool ShowHooks = ReadBool(Values, "ShowHooks", true);
  const bool ShowRules = ReadBool(Values, "ShowRules", true);
  float Y = DrawHudHeader(Draw, Width, Metrics, Accent, StateColor,
                          QStringLiteral("Kernel Ring0"), PillText, StateColor,
                          Alpha, Measure, Label);

  const float Left = KCardInset + Metrics.PadX;
  const float Right = Width - KCardInset - Metrics.PadX;
  const auto DrawRow = [&](const QString &Key, const QString &Value,
                           const QColor &ValueColor) {
    const float RowMid = Y + Metrics.RowHeight * 0.5f;
    DrawShadowLabel(Draw, Left, RowMid - Metrics.LabelSize * 0.5f - 0.5f,
                    Metrics.LabelSize, LabelColor, Alpha, Key, Label);
    const float ValW = MeasureText(Metrics.FontSize, Value);
    DrawShadowLabel(Draw, Right - ValW, RowMid - Metrics.FontSize * 0.5f - 0.5f,
                    Metrics.FontSize, ValueColor, Alpha, Value, Label);
    Y += Metrics.RowHeight;
  };

  if (ShowHooks) {
    DrawRow(QStringLiteral("Hooks"), QString::number(ActiveHooks),
            ActiveHooks > 0 ? GoodColor : KHudValAmber);
  }
  if (ShowRules) {
    DrawRow(QStringLiteral("Rules"), QString::number(RuleCountStored),
            RuleCountStored > 0 ? GoodColor : KHudValIce);
  }
}

// ---------------------------------------------------------------- guard ticker

GuardTickerModule::GuardTickerModule()
    : VisualOverlayModule(QLatin1String(ModuleId),
                          QStringLiteral("Guard ticker"),
                          QStringLiteral("Disk guard and monitor queue counters.")) {}

QJsonObject GuardTickerModule::DefaultAppearance() const {
  return QJsonObject{{"Anchor", 6},        {"OffsetX", 24},
                     {"OffsetY", -124},    {"Opacity", 96},
                     {"Background", true}, {"BackgroundColor", "#FF0A1018"},
                     {"AccentColor", "#FFF5B963"}, {"FontSize", 15},
                     {"ShowDisk", true},   {"ShowSentinel", true},
                     {"PollSeconds", 2}};
}

QSize GuardTickerModule::DesignSize(const QJsonObject &Values) const {
  const HudCardMetrics Metrics(ReadInt(Values, "FontSize", 15, 10, 28),
                               ViewportScale());
  const bool ShowDisk = ReadBool(Values, "ShowDisk", true);
  const bool ShowSentinel = ReadBool(Values, "ShowSentinel", true);
  int Rows = 0;
  if (ShowDisk)
    Rows += 3;
  if (ShowSentinel)
    Rows += 2;
  const float GroupGap = (ShowDisk && ShowSentinel) ? 6.0f : 0.0f;
  return QSize(Metrics.TotalWidth(274.0f),
               Metrics.TotalHeight(std::max(1, Rows), GroupGap));
}

bool GuardTickerModule::Tick(qint64 NowNs, const QJsonObject &Values) {
  Q_UNUSED(NowNs);
  bool Changed = false;
  if (ReadBool(Values, "ShowDisk", true)) {
    AEGISDISK_STATE_OUTPUT State{};
    if (AegisDiskQueryState(&State)) {
      Changed |= !DiskKnown || State.Enabled != DiskEnabled ||
                 State.AuditOnly != DiskAuditOnly ||
                 State.BlockedWriteCount != BlockedWrites ||
                 State.PendingEventCount != quint32(PendingEvents);
      DiskKnown = true;
      DiskEnabled = State.Enabled != FALSE;
      DiskAuditOnly = State.AuditOnly != FALSE;
      BlockedWrites = State.BlockedWriteCount;
      PendingEvents = int(State.PendingEventCount);
    } else {
      if (DiskKnown)
        Changed = true;
      DiskKnown = false;
    }
  }
  if (ReadBool(Values, "ShowSentinel", true)) {
    MonitorStats Stats{};
    if (AegisSentinelQueryStats(&Stats)) {
      const quint64 DroppedTotal = Stats.SystemDropped + Stats.FileDropped +
                                   Stats.NetworkDropped;
      const int QueuedTotal = int(Stats.SystemQueued + Stats.FileQueued +
                                  Stats.NetworkQueued);
      Changed |= !SentinelKnown || DroppedTotal != Dropped ||
                 QueuedTotal != Queued;
      SentinelKnown = true;
      Dropped = DroppedTotal;
      Queued = QueuedTotal;
    } else {
      if (SentinelKnown)
        Changed = true;
      SentinelKnown = false;
    }
  }
  return Changed;
}

int GuardTickerModule::TickIntervalMs(const QJsonObject &Values) const {
  return std::clamp(ReadInt(Values, "PollSeconds", 2, 1, 60), 1, 60) * 1000;
}

QString GuardTickerModule::StatusTag() const {
  if (!DiskKnown)
    return TranslateText("Off");
  if (!DiskEnabled)
    return TranslateText("Off");
  return DiskAuditOnly ? TranslateText("Audit") : TranslateText("Protect");
}

void GuardTickerModule::DrawContent(ImDrawList *Draw, float Alpha,
                                    const QJsonObject &Values) {
  const QColor Accent = ReadColor(Values, "AccentColor", QColor("#FFF5B963"));
  const QColor Background =
      ReadColor(Values, "BackgroundColor", QColor("#FF0A1018"));
  const int FontSize = ReadInt(Values, "FontSize", 15, 10, 28);
  const HudCardMetrics Metrics(FontSize, ViewportScale());
  const QSize CardSize = DesignSize(Values);
  const float Width = float(CardSize.width());
  const float Height = float(CardSize.height());
  DrawHudCardFrame(Draw, Width, Height, Background, Accent, Alpha,
                   ReadBool(Values, "Background", true));

  const QColor LabelColor = HudKeyColor(Accent);
  const QColor GoodColor = KHudValMint;
  const QColor WarnColor = KHudValAmber;
  const QColor BadColor = KHudValCoral;
  const QColor NeutralColor = KHudValIce;

  const QString PillText = !DiskKnown || !DiskEnabled
                               ? QStringLiteral("OFF")
                               : DiskAuditOnly ? QStringLiteral("AUDIT")
                                               : QStringLiteral("PROTECT");
  const QColor PillColor = !DiskKnown || !DiskEnabled
                               ? BadColor
                               : DiskAuditOnly ? WarnColor : GoodColor;

  const auto Measure = [this](float Size, const QString &Text) {
    return MeasureText(Size, Text);
  };
  const auto Label = [this](ImDrawList *List, float X, float Y, float Size,
                            unsigned Color, const QString &Text,
                            unsigned OutlineColor = 0,
                            float OutlineRadius = 0.0f,
                            float OutlineSoftness = 1.0f) {
    DrawLabel(List, X, Y, Size, Color, Text, OutlineColor, OutlineRadius,
              OutlineSoftness);
  };

  float Y = DrawHudHeader(Draw, Width, Metrics, Accent, PillColor,
                          QStringLiteral("Guard Shield"), PillText,
                          PillColor, Alpha, Measure, Label);

  const float Left = KCardInset + Metrics.PadX;
  const float Right = Width - KCardInset - Metrics.PadX;
  const auto Row = [&](const QString &Key, const QString &Value,
                       const QColor &ValueColor) {
    const float RowMid = Y + Metrics.RowHeight * 0.5f;
    DrawShadowLabel(Draw, Left, RowMid - Metrics.LabelSize * 0.5f - 0.5f,
                    Metrics.LabelSize, LabelColor, Alpha, Key, Label);
    const float ValW = MeasureText(Metrics.FontSize, Value);
    DrawShadowLabel(Draw, Right - ValW, RowMid - Metrics.FontSize * 0.5f - 0.5f,
                    Metrics.FontSize, ValueColor, Alpha, Value, Label);
    Y += Metrics.RowHeight;
  };

  const bool ShowDisk = ReadBool(Values, "ShowDisk", true);
  const bool ShowSentinel = ReadBool(Values, "ShowSentinel", true);
  if (ShowDisk) {
    Row(QStringLiteral("Blocked"), QString::number(BlockedWrites),
        BlockedWrites > 0 ? BadColor : GoodColor);
    Row(QStringLiteral("Pending"), QString::number(PendingEvents),
        PendingEvents > 0 ? WarnColor : NeutralColor);
    Row(QStringLiteral("Disk"),
        DiskKnown && DiskEnabled ? QStringLiteral("Active")
                                 : QStringLiteral("Standby"),
        DiskKnown && DiskEnabled ? GoodColor : WarnColor);
  }
  if (ShowDisk && ShowSentinel) {
    Y += 6.0f;
  }
  if (ShowSentinel) {
    Row(QStringLiteral("Queue"), QString::number(Queued),
        Queued > 0 ? WarnColor : GoodColor);
    Row(QStringLiteral("Dropped"), QString::number(Dropped),
        Dropped > 0 ? BadColor : GoodColor);
  }
}

// ---------------------------------------------------------------- integrity

IntegrityModule::IntegrityModule()
    : VisualOverlayModule(QLatin1String(ModuleId), QStringLiteral("Integrity"),
                          QStringLiteral("Hook state distribution and drift.")) {}

QJsonObject IntegrityModule::DefaultAppearance() const {
  return QJsonObject{{"Anchor", 6},        {"OffsetX", 24},
                     {"OffsetY", -268},    {"Opacity", 96},
                     {"Background", true}, {"BackgroundColor", "#FF0A1018"},
                     {"AccentColor", "#FF8FB4FF"}, {"FontSize", 15},
                     {"OnlyProblems", false}, {"PollSeconds", 5}};
}

QSize IntegrityModule::DesignSize(const QJsonObject &Values) const {
  const HudCardMetrics Metrics(ReadInt(Values, "FontSize", 15, 10, 28),
                               ViewportScale());
  const bool OnlyProblems = ReadBool(Values, "OnlyProblems", false);
  int Rows = 0;
  if (!OnlyProblems || Active > 0)
    ++Rows;
  if (!OnlyProblems || Disabled > 0)
    ++Rows;
  if (!OnlyProblems || Failed > 0)
    ++Rows;
  if (!OnlyProblems || Other > 0)
    ++Rows;
  ++Rows; // drift row
  const float BarSectionHeight = std::max(13.0f, std::round(14.0f * Metrics.Scale));
  return QSize(Metrics.TotalWidth(256.0f),
               Metrics.TotalHeight(std::max(1, Rows), BarSectionHeight));
}

bool IntegrityModule::Tick(qint64 NowNs, const QJsonObject &Values) {
  Q_UNUSED(NowNs);
  Q_UNUSED(Values);
  std::vector<HOOK_RECORD> Records;
  if (!QueryHooks(Records))
    return false;
  int NextActive = 0, NextDisabled = 0, NextFailed = 0, NextOther = 0;
  for (const auto &Record : Records) {
    switch (Record.State) {
    case HOOK_STATE_ACTIVE: ++NextActive; break;
    case HOOK_STATE_DISABLED: ++NextDisabled; break;
    case HOOK_STATE_FAILED: ++NextFailed; break;
    default: ++NextOther; break;
    }
  }
  const bool Changed = !Sampled || NextActive != Active ||
                       NextDisabled != Disabled || NextFailed != Failed ||
                       NextOther != Other;
  PreviousActive = Sampled ? Active : -1;
  Active = NextActive;
  Disabled = NextDisabled;
  Failed = NextFailed;
  Other = NextOther;
  Sampled = true;
  return Changed;
}

int IntegrityModule::TickIntervalMs(const QJsonObject &Values) const {
  return std::clamp(ReadInt(Values, "PollSeconds", 5, 1, 120), 1, 120) * 1000;
}

QString IntegrityModule::StatusTag() const {
  if (Failed > 0)
    return TranslateText("Failed");
  return QStringLiteral("OK");
}

void IntegrityModule::DrawContent(ImDrawList *Draw, float Alpha,
                                  const QJsonObject &Values) {
  const QColor Accent = ReadColor(Values, "AccentColor", QColor("#FF8FB4FF"));
  const QColor Background =
      ReadColor(Values, "BackgroundColor", QColor("#FF0A1018"));
  const int FontSize = ReadInt(Values, "FontSize", 15, 10, 28);
  const bool OnlyProblems = ReadBool(Values, "OnlyProblems", false);
  const HudCardMetrics Metrics(FontSize, ViewportScale());
  const QSize CardSize = DesignSize(Values);
  const float Width = float(CardSize.width());
  const float Height = float(CardSize.height());
  DrawHudCardFrame(Draw, Width, Height, Background, Accent, Alpha,
                   ReadBool(Values, "Background", true));

  const QColor LabelColor = HudKeyColor(Accent);
  const QColor GoodColor = KHudValMint;
  const QColor WarnColor = KHudValAmber;
  const QColor BadColor = KHudValCoral;
  const QColor RestoredColor = KHudValIce;

  const int TotalCount = Active + Disabled + Failed + Other;
  const QColor PillColor = Failed > 0 ? BadColor : GoodColor;
  const QString PillText = Failed > 0
                               ? QStringLiteral("FAULT %1").arg(Failed)
                               : QStringLiteral("OK / %1").arg(TotalCount);

  const auto Measure = [this](float Size, const QString &Text) {
    return MeasureText(Size, Text);
  };
  const auto Label = [this](ImDrawList *List, float X, float Y, float Size,
                            unsigned Color, const QString &Text,
                            unsigned OutlineColor = 0,
                            float OutlineRadius = 0.0f,
                            float OutlineSoftness = 1.0f) {
    DrawLabel(List, X, Y, Size, Color, Text, OutlineColor, OutlineRadius,
              OutlineSoftness);
  };

  float Y = DrawHudHeader(Draw, Width, Metrics, Accent, PillColor,
                          QStringLiteral("Integrity Hooks"), PillText, PillColor,
                          Alpha, Measure, Label);

  const float Left = KCardInset + Metrics.PadX;
  const float Right = Width - KCardInset - Metrics.PadX;

  // 极简 3px 半透明分段条。
  const float BarH = 3.0f;
  const float BarY = Y + 3.0f;
  const float BarW = std::max(10.0f, Right - Left);
  Draw->AddRectFilled({Left, BarY}, {Right, BarY + BarH},
                      Rgba(QColor("#FF000000"), Alpha * 0.35f), 1.5f);
  if (TotalCount > 0) {
    struct Segment {
      int Count;
      QColor Color;
    };
    const Segment Segments[] = {{Active, GoodColor},
                                {Disabled, WarnColor},
                                {Failed, BadColor},
                                {Other, RestoredColor}};
    int NonZero = 0;
    for (const auto &Seg : Segments) {
      if (Seg.Count > 0)
        ++NonZero;
    }
    const float Gap = NonZero > 1 ? 2.0f : 0.0f;
    const float UsableW = std::max(4.0f, BarW - Gap * float(std::max(0, NonZero - 1)));
    float Cursor = Left;
    int Drawn = 0;
    for (const auto &Seg : Segments) {
      if (Seg.Count <= 0)
        continue;
      ++Drawn;
      const float RawW = UsableW * (float(Seg.Count) / float(TotalCount));
      const float SegW = Drawn == NonZero
                             ? std::max(2.0f, Right - Cursor)
                             : std::max(3.0f, RawW);
      const float SegEnd = std::min(Right, Cursor + SegW);
      if (SegEnd > Cursor) {
        Draw->AddRectFilled({Cursor, BarY}, {SegEnd, BarY + BarH},
                            Rgba(Seg.Color, Alpha * 0.92f), 1.5f);
      }
      Cursor = SegEnd + Gap;
      if (Cursor >= Right)
        break;
    }
  }
  Y += std::max(14.0f, std::round(15.0f * Metrics.Scale));

  const auto Row = [&](const QString &Name, int Value, const QColor &Dot,
                       const QColor &ValColor) {
    Q_UNUSED(Dot);
    const float RowMid = Y + Metrics.RowHeight * 0.5f;
    DrawShadowLabel(Draw, Left, RowMid - Metrics.LabelSize * 0.5f - 0.5f,
                    Metrics.LabelSize, LabelColor, Alpha, Name, Label);
    const QString Text = QString::number(Value);
    const float TextW = MeasureText(Metrics.FontSize, Text);
    DrawShadowLabel(Draw, Right - TextW, RowMid - Metrics.FontSize * 0.5f - 0.5f,
                    Metrics.FontSize, ValColor, Alpha, Text, Label);
    Y += Metrics.RowHeight;
  };

  if (!OnlyProblems || Active > 0) {
    Row(TranslateText("Active"), Active, GoodColor,
        Active > 0 ? GoodColor : KHudMuted);
  }
  if (!OnlyProblems || Disabled > 0) {
    Row(TranslateText("Disabled"), Disabled, WarnColor,
        Disabled > 0 ? WarnColor : KHudMuted);
  }
  if (!OnlyProblems || Failed > 0) {
    Row(TranslateText("Failed"), Failed, BadColor,
        Failed > 0 ? BadColor : KHudMuted);
  }
  if (!OnlyProblems || Other > 0) {
    Row(TranslateText("Restored"), Other, RestoredColor,
        Other > 0 ? RestoredColor : KHudMuted);
  }

  const int Drift = PreviousActive < 0 ? 0 : Active - PreviousActive;
  const QString DriftText = Drift == 0 ? QStringLiteral("0")
      : (Drift > 0 ? QStringLiteral("+") : QString()) + QString::number(Drift);
  const QColor DriftColor = Drift == 0 ? KHudMuted
      : Drift > 0 ? GoodColor : BadColor;
  const float DriftMid = Y + Metrics.RowHeight * 0.5f;
  DrawShadowLabel(Draw, Left, DriftMid - Metrics.LabelSize * 0.5f - 0.5f,
                  Metrics.LabelSize, LabelColor, Alpha, QStringLiteral("Drift"),
                  Label);
  const float DriftW = MeasureText(Metrics.FontSize, DriftText);
  DrawShadowLabel(Draw, Right - DriftW, DriftMid - Metrics.FontSize * 0.5f - 0.5f,
                  Metrics.FontSize, DriftColor, Alpha, DriftText, Label);
}

// ---------------------------------------------------------------- window ESP

WindowEspModule::WindowEspModule()
    : VisualOverlayModule(QLatin1String(ModuleId), QStringLiteral("Window ESP"),
                          QStringLiteral("Outline every visible top-level window.")) {
  FollowTimer.setTimerType(Qt::PreciseTimer);
  FollowTimer.setInterval(8);
  connect(&FollowTimer, &QTimer::timeout, this, [this] { OnFollowTick(); });
}

WindowEspModule::~WindowEspModule() {
  FollowTimer.stop();
  RemoveWinEventHooks();
}

bool WindowEspModule::event(QEvent *Event) {
  const QEvent::Type Type = Event->type();
  const bool Result = VisualOverlayModule::event(Event);
  if (Type == QEvent::Show || Type == QEvent::Hide)
    SyncFollowTimer();
  if (Type == QEvent::DevicePixelRatioChange ||
      Type == QEvent::ScreenChangeInternal) {
    if (isVisible() && (IsEnabled() || IsPreviewing())) {
      QScreen *OverlayScreen =
          screen() ? screen() : QGuiApplication::primaryScreen();
      if (OverlayScreen) {
        const QRect Available = OverlayScreen->availableGeometry();
        if (!Available.isEmpty())
          PositionSelf(Available, Appearance());
      }
      for (Entry &Item : Windows)
        Item.LastRawSize = QSize();
      Tick(0, Appearance());
      update();
    }
  }
  return Result;
}

void __stdcall WindowEspModule::WinEventProc(void *, unsigned long Event,
                                             HWND Handle, long IdObject,
                                             long IdChild, unsigned long,
                                             unsigned long) {
  if (IdObject != OBJID_WINDOW || IdChild != CHILDID_SELF || !Handle)
    return;
  const auto Snapshot = ActiveWindowEspModules();
  for (WindowEspModule *Module : Snapshot) {
    if (Module)
      Module->HandleWinEvent(Event, Handle, IdObject, IdChild);
  }
}

void WindowEspModule::InstallWinEventHooks() {
  auto &List = ActiveWindowEspModules();
  if (!List.contains(this))
    List.append(this);
  if (!LocationHook) {
    LocationHook = SetWinEventHook(
        EVENT_OBJECT_LOCATIONCHANGE, EVENT_OBJECT_LOCATIONCHANGE, nullptr,
        reinterpret_cast<WINEVENTPROC>(&WindowEspModule::WinEventProc), 0, 0,
        WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
  }
  if (!ForegroundHook) {
    ForegroundHook = SetWinEventHook(
        EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr,
        reinterpret_cast<WINEVENTPROC>(&WindowEspModule::WinEventProc), 0, 0,
        WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
  }
  if (!MoveSizeEndHook) {
    MoveSizeEndHook = SetWinEventHook(
        EVENT_SYSTEM_MOVESIZEEND, EVENT_SYSTEM_MOVESIZEEND, nullptr,
        reinterpret_cast<WINEVENTPROC>(&WindowEspModule::WinEventProc), 0, 0,
        WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
  }
  if (!MinimizeHook) {
    MinimizeHook = SetWinEventHook(
        EVENT_SYSTEM_MINIMIZESTART, EVENT_SYSTEM_MINIMIZEEND, nullptr,
        reinterpret_cast<WINEVENTPROC>(&WindowEspModule::WinEventProc), 0, 0,
        WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
  }
}

void WindowEspModule::RemoveWinEventHooks() {
  ActiveWindowEspModules().removeAll(this);
  if (LocationHook) {
    UnhookWinEvent(static_cast<HWINEVENTHOOK>(LocationHook));
    LocationHook = nullptr;
  }
  if (ForegroundHook) {
    UnhookWinEvent(static_cast<HWINEVENTHOOK>(ForegroundHook));
    ForegroundHook = nullptr;
  }
  if (MoveSizeEndHook) {
    UnhookWinEvent(static_cast<HWINEVENTHOOK>(MoveSizeEndHook));
    MoveSizeEndHook = nullptr;
  }
  if (MinimizeHook) {
    UnhookWinEvent(static_cast<HWINEVENTHOOK>(MinimizeHook));
    MinimizeHook = nullptr;
  }
}

QString WindowEspModule::CachedProcessName(DWORD Pid) {
  if (Pid == 0)
    return {};
  auto It = ProcessCache.constFind(Pid);
  if (It != ProcessCache.constEnd())
    return It.value();
  if (ProcessCache.size() > 256)
    ProcessCache.clear();
  QString Name = ProcessName(Pid);
  if (Name.endsWith(QStringLiteral(".exe"), Qt::CaseInsensitive))
    Name.chop(4);
  ProcessCache.insert(Pid, Name);
  return Name;
}

QRect WindowEspModule::EntryDirtyRect(const QRect &PhysicalFrame,
                                      int FontSize) const {
  if (PhysicalFrame.isEmpty())
    return {};
  const qreal Dpr = CachedDpr > 0.0 ? CachedDpr : 1.0;
  const int X0 = int(std::floor((PhysicalFrame.left() - Desktop.left()) / Dpr));
  const int Y0 = int(std::floor((PhysicalFrame.top() - Desktop.top()) / Dpr));
  const int X1 = int(std::ceil(
      (PhysicalFrame.left() + PhysicalFrame.width() - Desktop.left()) / Dpr));
  const int Y1 = int(std::ceil(
      (PhysicalFrame.top() + PhysicalFrame.height() - Desktop.top()) / Dpr));
  const QRect Logical(QPoint(X0, Y0), QSize(std::max(1, X1 - X0),
                                            std::max(1, Y1 - Y0)));
  const QRect Inflated =
      Logical.marginsAdded(QMargins(32, FontSize + 28, 32, FontSize + 24));
  return Inflated.intersected(QRect(QPoint(0, 0), size()));
}

void WindowEspModule::HandleWinEvent(unsigned long Event, HWND Handle,
                                     long IdObject, long IdChild) {
  if (IdObject != OBJID_WINDOW || IdChild != CHILDID_SELF || !Handle)
    return;
  if (!isVisible() || (!IsEnabled() && !IsPreviewing()))
    return;
  const int FontSize = ReadInt(Appearance(), "FontSize", 14, 10, 28);
  if (Event == EVENT_SYSTEM_FOREGROUND) {
    bool Changed = false;
    bool FoundTarget = false;
    QRect Dirty;
    for (Entry &Item : Windows) {
      const bool NextFg = (Item.Handle == Handle);
      if (NextFg)
        FoundTarget = true;
      if (Item.Foreground != NextFg) {
        Item.Foreground = NextFg;
        Changed = true;
        Dirty |= EntryDirtyRect(Item.Frame, FontSize);
      }
    }
    if (!FoundTarget && !IsOwnProcessWindow(Handle)) {
      if (Tick(0, Appearance()))
        update();
    } else if (Changed && !Dirty.isEmpty()) {
      update(Dirty);
    }
    return;
  }
  if (Event == EVENT_SYSTEM_MOVESIZEEND ||
      Event == EVENT_SYSTEM_MINIMIZESTART ||
      Event == EVENT_SYSTEM_MINIMIZEEND) {
    if (Tick(0, Appearance()))
      update();
    return;
  }
  if (Event == EVENT_OBJECT_LOCATIONCHANGE) {
    for (Entry &Item : Windows) {
      if (Item.Handle != Handle)
        continue;
      QScreen *OverlayScreen =
          screen() ? screen() : QGuiApplication::primaryScreen();
      if (!OverlayScreen || CachedAvailable.isEmpty())
        return;
      OverlaySpace Space;
      Space.Screen = OverlayScreen;
      Space.Dpr = CachedDpr;
      Space.Available = CachedAvailable;
      Space.Desktop = Desktop;
      const QRect Physical =
          FastFrameBounds(Handle, Item.ShadowInset, Item.LastRawSize);
      const QRect NextFrame = PhysicalToOverlay(Physical, Handle, Space);
      if (!NextFrame.isEmpty() && NextFrame != Item.Frame) {
        const QRect Dirty = EntryDirtyRect(Item.Frame, FontSize) |
                            EntryDirtyRect(NextFrame, FontSize);
        Item.Frame = NextFrame;
        if (!Dirty.isEmpty())
          update(Dirty);
      }
      return;
    }
  }
}

void WindowEspModule::SyncFollowTimer() {
  const bool Active = isVisible() && (IsEnabled() || IsPreviewing());
  if (!Active) {
    if (FollowTimer.isActive())
      FollowTimer.stop();
    RemoveWinEventHooks();
    ProcessCache.clear();
    return;
  }
  InstallWinEventHooks();
  if (FollowTimer.interval() != 8)
    FollowTimer.setInterval(8);
  if (!FollowTimer.isActive())
    FollowTimer.start();
}

void WindowEspModule::OnFollowTick() {
  if (!isVisible() || (!IsEnabled() && !IsPreviewing())) {
    FollowTimer.stop();
    RemoveWinEventHooks();
    return;
  }
  QScreen *OverlayScreen =
      screen() ? screen() : QGuiApplication::primaryScreen();
  if (!OverlayScreen || CachedAvailable.isEmpty())
    return;
  OverlaySpace Space;
  Space.Screen = OverlayScreen;
  Space.Dpr = CachedDpr;
  Space.Available = CachedAvailable;
  Space.Desktop = Desktop;

  const HWND Foreground = GetForegroundWindow();
  const int FontSize = ReadInt(Appearance(), "FontSize", 14, 10, 28);
  bool NeedFullRescan = false;
  QRect Dirty;

  for (Entry &Item : Windows) {
    if (!Item.Handle)
      continue;
    if (!IsWindow(Item.Handle) || !IsWindowVisible(Item.Handle) ||
        IsIconic(Item.Handle)) {
      NeedFullRescan = true;
      continue;
    }
    const QRect Physical =
        FastFrameBounds(Item.Handle, Item.ShadowInset, Item.LastRawSize);
    const QRect NextFrame = PhysicalToOverlay(Physical, Item.Handle, Space);
    const bool NextFg = (Item.Handle == Foreground);
    if ((!NextFrame.isEmpty() && NextFrame != Item.Frame) ||
        NextFg != Item.Foreground) {
      Dirty |= EntryDirtyRect(Item.Frame, FontSize);
      if (!NextFrame.isEmpty())
        Item.Frame = NextFrame;
      Item.Foreground = NextFg;
      Dirty |= EntryDirtyRect(Item.Frame, FontSize);
    }
  }

  if (NeedFullRescan) {
    if (Tick(0, Appearance()))
      update();
  } else if (!Dirty.isEmpty()) {
    update(Dirty);
  }
}

QJsonObject WindowEspModule::DefaultAppearance() const {
  return QJsonObject{{"Opacity", 100}, {"Color", "#FF54ACFF"},
                     {"Thickness", 1},  {"ShowTitle", true},
                     {"FontSize", 14},  {"MinWidth", 80},
                     {"MinHeight", 48}, {"ShowToolWindows", false},
                     {"PollMs", 8}};
}

QSize WindowEspModule::DesignSize(const QJsonObject &Values) const {
  Q_UNUSED(Values);
  QScreen *Screen = QGuiApplication::primaryScreen();
  if (!Screen)
    return QSize(1, 1);
  return Screen->availableGeometry().size();
}

void WindowEspModule::PositionSelf(const QRect &Available,
                                   const QJsonObject &Values) {
  Q_UNUSED(Values);
  QScreen *OverlayScreen =
      screen() ? screen() : QGuiApplication::primaryScreen();
  const OverlaySpace Space = ResolveOverlaySpace(OverlayScreen, Available);
  Desktop = Space.Desktop;
  CachedAvailable = Space.Available;
  CachedDpr = Space.Dpr > 0.0 ? Space.Dpr : 1.0;
  const QSize Target = Available.size().expandedTo({1, 1});
  if (size() != Target)
    resize(Target);
  if (position() != Available.topLeft())
    setPosition(Available.topLeft());
}

bool WindowEspModule::Tick(qint64 NowNs, const QJsonObject &Values) {
  Q_UNUSED(NowNs);
  const int MinWidth = ReadInt(Values, "MinWidth", 80, 0, 2000);
  const int MinHeight = ReadInt(Values, "MinHeight", 48, 0, 2000);
  const bool ShowToolWindows = ReadBool(Values, "ShowToolWindows", false);
  const HWND Foreground = GetForegroundWindow();
  QScreen *OverlayScreen =
      screen() ? screen() : QGuiApplication::primaryScreen();
  const OverlaySpace Space = ResolveOverlaySpace(
      OverlayScreen,
      OverlayScreen ? OverlayScreen->availableGeometry() : QRect());
  const qreal Dpr = Space.Dpr > 0.0 ? Space.Dpr : 1.0;
  Desktop = Space.Desktop;
  CachedAvailable = Space.Available;
  CachedDpr = Dpr;

  struct EnumContext {
    WindowEspModule *Owner = nullptr;
    QList<Entry> *List = nullptr;
    bool ShowTools = false;
    int MinWidth = 0;
    int MinHeight = 0;
    HWND Foreground = nullptr;
    const OverlaySpace *Space = nullptr;
  } Context{this,
            &WindowsCandidate,
            ShowToolWindows,
            int(std::lround(MinWidth * Dpr)),
            int(std::lround(MinHeight * Dpr)),
            Foreground,
            &Space};

  EnumWindows(
      [](HWND Handle, LPARAM Parameter) -> BOOL {
        auto *Ctx = reinterpret_cast<EnumContext *>(Parameter);
        if (!IsWindowVisible(Handle) || IsIconic(Handle) ||
            IsOwnProcessWindow(Handle))
          return TRUE;
        const DWORD ExStyle =
            static_cast<DWORD>(GetWindowLongW(Handle, GWL_EXSTYLE));
        if (!Ctx->ShowTools && !(ExStyle & WS_EX_APPWINDOW) &&
            (ExStyle & WS_EX_TOOLWINDOW))
          return TRUE;
        const QString Title = WindowTitle(Handle);
        const QString Class = WindowClass(Handle);
        if (Title.isEmpty() && Class.isEmpty())
          return TRUE;
        if (IsCloaked(Handle))
          return TRUE;
        QMargins Inset;
        QSize RawSize;
        const QRect Physical = FrameBoundsWithInset(Handle, &Inset, &RawSize);
        if (Physical.isEmpty())
          return TRUE;
        Entry Item;
        Item.Handle = Handle;
        Item.Frame = PhysicalToOverlay(Physical, Handle, *Ctx->Space);
        Item.ShadowInset = Inset;
        Item.LastRawSize = RawSize;
        if (Item.Frame.isEmpty() || Item.Frame.width() < Ctx->MinWidth ||
            Item.Frame.height() < Ctx->MinHeight)
          return TRUE;
        Item.Title = Title;
        Item.ClassName = Class;
        GetWindowThreadProcessId(Handle, &Item.Pid);
        Item.Process = Ctx->Owner ? Ctx->Owner->CachedProcessName(Item.Pid)
                                  : QString();
        Item.Foreground = Handle == Ctx->Foreground;
        Ctx->List->append(std::move(Item));
        return TRUE;
      },
      reinterpret_cast<LPARAM>(&Context));

  // 此桌面上没有任何内容可供概述（或者每个窗口都是我们自己的）：保留
  // 模块在预览/启用时通过一个原理图框架明显可见
  // 第一个油漆绝不是空的覆盖层。
  if (WindowsCandidate.isEmpty() && (IsPreviewing() || IsEnabled())) {
    const QRect Sample = SampleOverlayFrame(Space);
    if (!Sample.isEmpty()) {
      Entry Placeholder;
      Placeholder.Frame = Sample;
      Placeholder.Title = QStringLiteral("Preview Window");
      Placeholder.ClassName = QStringLiteral("AegisPreview");
      WindowsCandidate.append(std::move(Placeholder));
    }
  }

  const bool Changed = WindowsCandidate.size() != Windows.size() ||
      !std::equal(WindowsCandidate.begin(), WindowsCandidate.end(),
                  Windows.begin(), [](const Entry &Left, const Entry &Right) {
                    return Left.Frame == Right.Frame &&
                           Left.Title == Right.Title &&
                           Left.Foreground == Right.Foreground;
                  });
  Windows = std::move(WindowsCandidate);
  WindowsCandidate.clear();
  return Changed;
}

int WindowEspModule::TickIntervalMs(const QJsonObject &Values) const {
  // 后台发现扫描（新/关闭窗口、标题、DWM 插图刷新）。
  // 实时运动跟踪由 WinEventHook + 8ms FollowTimer 以 0ms 处理。
  return std::clamp(ReadInt(Values, "PollMs", 120, 80, 1000), 80, 1000);
}

QString WindowEspModule::StatusTag() const {
  return QString::number(Windows.size());
}

void WindowEspModule::paintEvent(QPaintEvent *Event) {
  const QRect Clip = Event ? Event->rect() : QRect(QPoint(0, 0), size());
  QPainter Painter(this);
  if (Event)
    Painter.setClipRegion(Event->region());
  Painter.setCompositionMode(QPainter::CompositionMode_Source);
  Painter.fillRect(Clip, Qt::transparent);
  Painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
  Painter.setRenderHint(QPainter::Antialiasing, false);
  Painter.setRenderHint(QPainter::TextAntialiasing, true);

  const QJsonObject &Values = Appearance();
  const float Alpha =
      std::clamp(ReadInt(Values, "Opacity", 100, 0, 100) / 100.0f, 0.0f, 1.0f);
  if (Alpha <= 0.001f)
    return;
  const QColor Color = ReadColor(Values, "Color", QColor("#FF54ACFF"));
  const float VScale = ViewportScale();
  const qreal Thickness =
      std::max<qreal>(1.0, qreal(ReadInt(Values, "Thickness", 1, 1, 6)) * VScale);
  const int FontSize = std::clamp(
      int(std::lround(ReadInt(Values, "FontSize", 14, 10, 28) * VScale)), 10, 28);
  const bool ShowTitle = ReadBool(Values, "ShowTitle", true);
  const qreal Dpr = CachedDpr > 0.0 ? CachedDpr : EffectiveDpr();
  const qreal SurfaceW = qreal(std::max(1, size().width()));
  const qreal SurfaceH = qreal(std::max(1, size().height()));

  QFont BadgeFont(QStringLiteral("Segoe UI"));
  BadgeFont.setPixelSize(FontSize);
  BadgeFont.setWeight(QFont::DemiBold);
  BadgeFont.setStyleStrategy(QFont::PreferAntialias);
  const QFontMetricsF BadgeFm(BadgeFont);

  const int MetaPx = std::max(11, FontSize - 2);
  QFont MetaFont(QStringLiteral("Consolas"));
  MetaFont.setPixelSize(MetaPx);
  MetaFont.setWeight(QFont::DemiBold);
  MetaFont.setStyleStrategy(QFont::PreferAntialias);
  const QFontMetricsF MetaFm(MetaFont);

  const auto WithAlpha = [](const QColor &Base, qreal Factor) {
    QColor Result = Base;
    Result.setAlphaF(std::clamp(Base.alphaF() * Factor, 0.0, 1.0));
    return Result;
  };

  const auto DrawSegment = [&](const QPointF &A, const QPointF &B,
                               const QColor &Col, qreal LayerAlpha,
                               qreal Stroke, bool Glow) {
    if (Glow) {
      QPen GlowPen(WithAlpha(Col, LayerAlpha * 0.26), Stroke + 4.0,
                   Qt::SolidLine, Qt::FlatCap);
      Painter.setPen(GlowPen);
      Painter.drawLine(A, B);
    }
    QPen OutlinePen(WithAlpha(QColor("#FF020408"), LayerAlpha * 0.90),
                    Stroke + 2.0, Qt::SolidLine, Qt::FlatCap);
    Painter.setPen(OutlinePen);
    Painter.drawLine(A, B);
    QPen CorePen(WithAlpha(Col, LayerAlpha), Stroke, Qt::SolidLine,
                 Qt::FlatCap);
    Painter.setPen(CorePen);
    Painter.drawLine(A, B);
  };

  auto DrawWindow = [&](const Entry &Item) {
    if (!EntryDirtyRect(Item.Frame, FontSize).intersects(Clip))
      return;
    const qreal X0 = (Item.Frame.left() - Desktop.left()) / Dpr;
    const qreal Y0 = (Item.Frame.top() - Desktop.top()) / Dpr;
    const qreal X1 =
        (Item.Frame.left() + Item.Frame.width() - Desktop.left()) / Dpr;
    const qreal Y1 =
        (Item.Frame.top() + Item.Frame.height() - Desktop.top()) / Dpr;
    const qreal BoxW = X1 - X0;
    const qreal BoxH = Y1 - Y0;
    if (BoxW < 4.0 || BoxH < 4.0)
      return;

    const QColor FocusTint = MixColor(Color, QColor("#FF9AF0FF"), 0.35f);
    const QColor AccentAlt = ShiftAccentHue(Color, 48);
    const QColor BaseTint = Item.Foreground ? FocusTint : Color;
    const qreal LayerAlpha = qreal(Alpha) * (Item.Foreground ? 0.98 : 0.48);

    // 微妙垂直 ESP 扫描填充。
    QLinearGradient ScanGrad(X0, Y0, X0, Y1);
    ScanGrad.setColorAt(
        0.0, WithAlpha(BaseTint, LayerAlpha * (Item.Foreground ? 0.09 : 0.03)));
    ScanGrad.setColorAt(
        1.0,
        WithAlpha(AccentAlt, LayerAlpha * (Item.Foreground ? 0.02 : 0.005)));
    Painter.fillRect(QRectF(X0, Y0, BoxW, BoxH), ScanGrad);

    // 清晰的 1px 周边，带有深色外键线。
    Painter.setBrush(Qt::NoBrush);
    Painter.setPen(
        QPen(WithAlpha(QColor("#FF020408"), LayerAlpha * 0.55), 1.0));
    Painter.drawRect(QRectF(X0 - 1.0, Y0 - 1.0, BoxW + 2.0, BoxH + 2.0));
    Painter.setPen(QPen(
        WithAlpha(BaseTint, LayerAlpha * (Item.Foreground ? 0.35 : 0.18)),
        1.0));
    Painter.drawRect(QRectF(X0, Y0, BoxW, BoxH));

    // 黑色轮廓霓虹灯角 L 型支架。
    const qreal Arm = std::clamp(std::min(BoxW, BoxH) * 0.20, 10.0, 32.0);
    const qreal BracketW =
        std::max(1.5, Thickness + (Item.Foreground ? 0.8 : 0.2));
    const bool Glow = Item.Foreground;
    DrawSegment({X0, Y0}, {X0 + Arm, Y0}, BaseTint, LayerAlpha, BracketW, Glow);
    DrawSegment({X0, Y0}, {X0, Y0 + Arm}, BaseTint, LayerAlpha, BracketW, Glow);
    DrawSegment({X1 - Arm, Y0}, {X1, Y0}, BaseTint, LayerAlpha, BracketW, Glow);
    DrawSegment({X1, Y0}, {X1, Y0 + Arm}, BaseTint, LayerAlpha, BracketW, Glow);
    DrawSegment({X0, Y1}, {X0 + Arm, Y1}, BaseTint, LayerAlpha, BracketW, Glow);
    DrawSegment({X0, Y1 - Arm}, {X0, Y1}, BaseTint, LayerAlpha, BracketW, Glow);
    DrawSegment({X1 - Arm, Y1}, {X1, Y1}, BaseTint, LayerAlpha, BracketW, Glow);
    DrawSegment({X1, Y1 - Arm}, {X1, Y1}, BaseTint, LayerAlpha, BracketW, Glow);

    // 左垂直 ESP 焦点/能量条。
    if (BoxH >= 28.0 && X0 >= 8.0) {
      const qreal BarX1 = X0 - 4.0;
      const qreal BarX0 = BarX1 - 3.0;
      Painter.fillRect(QRectF(BarX0 - 1.0, Y0 - 1.0, 5.0, BoxH + 2.0),
                       WithAlpha(QColor("#FF020408"), LayerAlpha * 0.88));
      const qreal FillFrac = Item.Foreground ? 1.0 : 0.45;
      const qreal FillTop = Y1 - BoxH * FillFrac;
      const QColor BarTop = Item.Foreground ? QColor("#FF5CE6B8") : BaseTint;
      const QColor BarBot = Item.Foreground ? BaseTint : AccentAlt;
      QLinearGradient BarGrad(BarX0, FillTop, BarX0, Y1);
      BarGrad.setColorAt(0.0, WithAlpha(BarTop, LayerAlpha));
      BarGrad.setColorAt(1.0, WithAlpha(BarBot, LayerAlpha));
      Painter.fillRect(QRectF(BarX0, FillTop, 3.0, Y1 - FillTop), BarGrad);
    }

    if (ShowTitle) {
      const QString &Proc = Item.Process;
      QString BadgeText;
      if (!Proc.isEmpty() && !Item.Title.isEmpty())
        BadgeText = QStringLiteral("[%1] %2").arg(Proc, Item.Title);
      else if (!Item.Title.isEmpty())
        BadgeText = QStringLiteral("[%1]").arg(Item.Title);
      else if (!Item.ClassName.isEmpty())
        BadgeText = QStringLiteral("[%1]").arg(Item.ClassName);
      if (!BadgeText.isEmpty()) {
        const qreal PadX = 6.0;
        const qreal PadY = 2.0;
        const qreal MaxBadgeW =
            std::clamp(std::min(BoxW - 6.0, SurfaceW - 12.0), 48.0, 360.0);
        const QString Fitted = BadgeFm.elidedText(
            BadgeText, Qt::ElideRight, std::max(24.0, MaxBadgeW - PadX * 2.0));
        const qreal TextW = BadgeFm.horizontalAdvance(Fitted);
        const qreal PillW = TextW + PadX * 2.0;
        const qreal PillH = qreal(FontSize) + PadY * 2.0 + 2.0;

        qreal PillX = X0 + (BoxW - PillW) * 0.5;
        qreal PillY = Y0 - PillH - 3.0;
        if (PillY < 2.0)
          PillY = Y0 + 4.0;
        PillX = std::clamp(PillX, 2.0, std::max(2.0, SurfaceW - PillW - 2.0));
        PillY = std::clamp(PillY, 2.0, std::max(2.0, SurfaceH - PillH - 2.0));

        Painter.fillRect(QRectF(PillX, PillY, PillW, PillH),
                         WithAlpha(QColor("#FF05080F"),
                                   Alpha * (Item.Foreground ? 0.86 : 0.64)));
        Painter.fillRect(QRectF(PillX, PillY, PillW, 1.5),
                         WithAlpha(BaseTint,
                                   Alpha * (Item.Foreground ? 0.92 : 0.45)));
        Painter.setPen(QPen(WithAlpha(QColor("#FF020408"), Alpha * 0.80), 1.0));
        Painter.drawRect(QRectF(PillX, PillY, PillW, PillH));

        Painter.setFont(BadgeFont);
        const QRectF TextRect(std::round(PillX + PadX), std::round(PillY + 1.0),
                              std::ceil(TextW + 2.0),
                              PillH - 2.0);
        const qreal TextAlpha = Alpha * (Item.Foreground ? 0.99 : 0.88);
        Painter.setPen(WithAlpha(QColor("#FF020408"), TextAlpha * 0.85));
        Painter.drawText(TextRect.translated(1.0, 1.0),
                         Qt::AlignVCenter | Qt::AlignLeft, Fitted);
        Painter.setPen(WithAlpha(
            Item.Foreground ? QColor("#FFF8FBFF") : QColor("#FFDCE7F5"),
            TextAlpha));
        Painter.drawText(TextRect, Qt::AlignVCenter | Qt::AlignLeft, Fitted);
      }

      if (BoxW >= 120.0) {
        const QString Meta = Item.Pid > 0
                                 ? QStringLiteral("PID:%1  %2x%3")
                                       .arg(Item.Pid)
                                       .arg(int(std::lround(BoxW)))
                                       .arg(int(std::lround(BoxH)))
                                 : QStringLiteral("%1x%2")
                                       .arg(int(std::lround(BoxW)))
                                       .arg(int(std::lround(BoxH)));
        const qreal MetaW = MetaFm.horizontalAdvance(Meta);
        const qreal MetaH = qreal(MetaPx) + 4.0;
        const qreal MetaX = std::clamp(X1 - MetaW - 4.0, 2.0,
                                       std::max(2.0, SurfaceW - MetaW - 2.0));
        qreal MetaY = Y1 + 2.0;
        if (MetaY + MetaH + 2.0 > SurfaceH)
          MetaY = Y1 - MetaH - 2.0;

        Painter.fillRect(QRectF(MetaX - 4.0, MetaY - 1.0, MetaW + 8.0, MetaH),
                         WithAlpha(QColor("#FF05080F"), LayerAlpha * 0.72));
        Painter.setFont(MetaFont);
        const QRectF MetaRect(std::round(MetaX), std::round(MetaY - 1.0),
                              std::ceil(MetaW + 2.0), MetaH);
        Painter.setPen(WithAlpha(QColor("#FF020408"), LayerAlpha * 0.85));
        Painter.drawText(MetaRect.translated(1.0, 1.0),
                         Qt::AlignVCenter | Qt::AlignLeft, Meta);
        Painter.setPen(
            WithAlpha(Item.Foreground ? BaseTint : QColor("#FFC2D2E4"),
                      LayerAlpha));
        Painter.drawText(MetaRect, Qt::AlignVCenter | Qt::AlignLeft, Meta);
      }
    }
  };

  for (const Entry &Item : Windows) {
    if (!Item.Foreground)
      DrawWindow(Item);
  }
  for (const Entry &Item : Windows) {
    if (Item.Foreground)
      DrawWindow(Item);
  }
}

void WindowEspModule::DrawContent(ImDrawList *Draw, float Alpha,
                                  const QJsonObject &Values) {
  const QColor Color = ReadColor(Values, "Color", QColor("#FF54ACFF"));
  const float Thickness = float(ReadInt(Values, "Thickness", 1, 1, 6));
  const int FontSize = ReadInt(Values, "FontSize", 14, 10, 28);
  const bool ShowTitle = ReadBool(Values, "ShowTitle", true);
  const qreal Dpr = devicePixelRatio() > 0 ? devicePixelRatio() : 1.0;
  const float SurfaceW = float(std::max(1, size().width()));
  const float SurfaceH = float(std::max(1, size().height()));

  const auto Measure = [this](float Size, const QString &Value) {
    return MeasureText(Size, Value);
  };
  const auto Label = [this](ImDrawList *List, float X, float Y, float Size,
                            unsigned Col, const QString &Text,
                            unsigned OutlineColor = 0,
                            float OutlineRadius = 0.0f,
                            float OutlineSoftness = 1.0f) {
    DrawLabel(List, X, Y, Size, Col, Text, OutlineColor, OutlineRadius,
              OutlineSoftness);
  };

  // 经典游戏作弊 2D 角盒 ESP + 侧面状态栏 + 轮廓名称/元标签。
  auto DrawWindow = [&](const Entry &Item) {
    const float X0 = float((Item.Frame.left() - Desktop.left()) / Dpr);
    const float Y0 = float((Item.Frame.top() - Desktop.top()) / Dpr);
    const float X1 =
        float((Item.Frame.left() + Item.Frame.width() - Desktop.left()) / Dpr);
    const float Y1 =
        float((Item.Frame.top() + Item.Frame.height() - Desktop.top()) / Dpr);
    const float BoxW = X1 - X0;
    const float BoxH = Y1 - Y0;
    if (BoxW < 4.0f || BoxH < 4.0f)
      return;

    const QColor FocusTint = MixColor(Color, QColor("#FF9AF0FF"), 0.35f);
    const QColor AccentAlt = ShiftAccentHue(Color, 48);
    const QColor BaseTint = Item.Foreground ? FocusTint : Color;
    const float LayerAlpha = Alpha * (Item.Foreground ? 0.98f : 0.48f);

    // 微妙的垂直 ESP 扫描填充（顶部较亮，向下渐变）。
    Draw->AddRectFilledMultiColor(
        {X0, Y0}, {X1, Y1},
        Rgba(BaseTint, LayerAlpha * (Item.Foreground ? 0.09f : 0.03f)),
        Rgba(BaseTint, LayerAlpha * (Item.Foreground ? 0.09f : 0.03f)),
        Rgba(AccentAlt, LayerAlpha * (Item.Foreground ? 0.02f : 0.005f)),
        Rgba(AccentAlt, LayerAlpha * (Item.Foreground ? 0.02f : 0.005f)));

    // 清晰的 1 像素周边，带有深色外键线，因此盒子永远不会被洗掉。
    Draw->AddRect({X0 - 1.0f, Y0 - 1.0f}, {X1 + 1.0f, Y1 + 1.0f},
                  Rgba(QColor("#FF020408"), LayerAlpha * 0.55f), 0.0f, 0, 1.0f);
    Draw->AddRect({X0, Y0}, {X1, Y1},
                  Rgba(BaseTint, LayerAlpha * (Item.Foreground ? 0.35f : 0.18f)),
                  0.0f, 0, 1.0f);

    // 黑色轮廓霓虹灯角 L 型支架。
    const float Arm = std::clamp(std::min(BoxW, BoxH) * 0.20f, 10.0f, 32.0f);
    const float BracketW = std::max(1.5f, Thickness + (Item.Foreground ? 0.8f : 0.2f));
    const bool Glow = Item.Foreground;
    // Top-left
    DrawEspSegment(Draw, {X0, Y0}, {X0 + Arm, Y0}, BaseTint, LayerAlpha, BracketW, Glow);
    DrawEspSegment(Draw, {X0, Y0}, {X0, Y0 + Arm}, BaseTint, LayerAlpha, BracketW, Glow);
    // Top-right
    DrawEspSegment(Draw, {X1 - Arm, Y0}, {X1, Y0}, BaseTint, LayerAlpha, BracketW, Glow);
    DrawEspSegment(Draw, {X1, Y0}, {X1, Y0 + Arm}, BaseTint, LayerAlpha, BracketW, Glow);
    // Bottom-left
    DrawEspSegment(Draw, {X0, Y1}, {X0 + Arm, Y1}, BaseTint, LayerAlpha, BracketW, Glow);
    DrawEspSegment(Draw, {X0, Y1 - Arm}, {X0, Y1}, BaseTint, LayerAlpha, BracketW, Glow);
    // Bottom-right
    DrawEspSegment(Draw, {X1 - Arm, Y1}, {X1, Y1}, BaseTint, LayerAlpha, BracketW, Glow);
    DrawEspSegment(Draw, {X1, Y1 - Arm}, {X1, Y1}, BaseTint, LayerAlpha, BracketW, Glow);

    // 左垂直 ESP 健康/焦点能量条（黑色轮廓）。
    if (BoxH >= 28.0f && X0 >= 8.0f) {
      const float BarX1 = X0 - 4.0f;
      const float BarX0 = BarX1 - 3.0f;
      Draw->AddRectFilled({BarX0 - 1.0f, Y0 - 1.0f}, {BarX1 + 1.0f, Y1 + 1.0f},
                          Rgba(QColor("#FF020408"), LayerAlpha * 0.88f));
      const float FillFrac = Item.Foreground ? 1.0f : 0.45f;
      const float FillTop = Y1 - (Y1 - Y0) * FillFrac;
      const QColor BarTop = Item.Foreground ? QColor("#FF5CE6B8") : BaseTint;
      const QColor BarBot = Item.Foreground ? BaseTint : AccentAlt;
      Draw->AddRectFilledMultiColor(
          {BarX0, FillTop}, {BarX1, Y1},
          Rgba(BarTop, LayerAlpha), Rgba(BarTop, LayerAlpha),
          Rgba(BarBot, LayerAlpha), Rgba(BarBot, LayerAlpha));
    }

    if (ShowTitle) {
      const QString &Proc = Item.Process;
      QString BadgeText;
      if (!Proc.isEmpty() && !Item.Title.isEmpty())
        BadgeText = QStringLiteral("[%1] %2").arg(Proc, Item.Title);
      else if (!Item.Title.isEmpty())
        BadgeText = QStringLiteral("[%1]").arg(Item.Title);
      else if (!Item.ClassName.isEmpty())
        BadgeText = QStringLiteral("[%1]").arg(Item.ClassName);
      if (!BadgeText.isEmpty()) {
        const float BadgeFont = float(FontSize);
        const float PadX = 6.0f;
        const float PadY = 2.0f;
        const float MaxBadgeW =
            std::clamp(std::min(BoxW - 6.0f, SurfaceW - 12.0f), 48.0f, 360.0f);
        const QString Fitted = Elide(Measure, BadgeText, BadgeFont,
                                     std::max(24.0f, MaxBadgeW - PadX * 2.0f));
        const float TextW = MeasureText(BadgeFont, Fitted);
        const float PillW = TextW + PadX * 2.0f;
        const float PillH = BadgeFont + PadY * 2.0f;

        // 盒子上方中心名称标签，如经典 ESP 铭牌。
        float PillX = X0 + (BoxW - PillW) * 0.5f;
        float PillY = Y0 - PillH - 3.0f;
        if (PillY < 2.0f)
          PillY = Y0 + 4.0f;
        PillX = std::clamp(PillX, 2.0f, std::max(2.0f, SurfaceW - PillW - 2.0f));
        PillY = std::clamp(PillY, 2.0f, std::max(2.0f, SurfaceH - PillH - 2.0f));

        Draw->AddRectFilled({PillX, PillY}, {PillX + PillW, PillY + PillH},
                            Rgba(QColor("#FF05080F"),
                                 Alpha * (Item.Foreground ? 0.86f : 0.64f)),
                            2.0f);
        Draw->AddRectFilled({PillX, PillY}, {PillX + PillW, PillY + 1.5f},
                            Rgba(BaseTint, Alpha * (Item.Foreground ? 0.92f : 0.45f)));
        Draw->AddRect({PillX, PillY}, {PillX + PillW, PillY + PillH},
                      Rgba(QColor("#FF020408"), Alpha * 0.80f), 2.0f, 0, 1.0f);
        DrawShadowLabel(Draw, PillX + PadX, PillY + PadY - 0.5f, BadgeFont,
                        Item.Foreground ? QColor("#FFF4F9FF") : QColor("#FFC4D3E5"),
                        Alpha * (Item.Foreground ? 0.98f : 0.78f), Fitted, Label);
      }

      // 紧凑型右下 ESP 元数据标签（PID + 分辨率）。
      if (BoxW >= 120.0f) {
        const float MetaFont = std::max(11.0f, float(FontSize) - 2.0f);
        const QString Meta = Item.Pid > 0
                                 ? QStringLiteral("PID:%1  %2x%3")
                                       .arg(Item.Pid)
                                       .arg(int(std::lround(BoxW)))
                                       .arg(int(std::lround(BoxH)))
                                 : QStringLiteral("%1x%2")
                                       .arg(int(std::lround(BoxW)))
                                       .arg(int(std::lround(BoxH)));
        const float MetaW = MeasureText(MetaFont, Meta);
        const float MetaX = std::clamp(X1 - MetaW - 4.0f, 2.0f,
                                       std::max(2.0f, SurfaceW - MetaW - 2.0f));
        float MetaY = Y1 + 2.0f;
        if (MetaY + MetaFont + 4.0f > SurfaceH)
          MetaY = Y1 - MetaFont - 4.0f;
        Draw->AddRectFilled({MetaX - 4.0f, MetaY - 1.0f},
                            {MetaX + MetaW + 4.0f, MetaY + MetaFont + 2.0f},
                            Rgba(QColor("#FF05080F"), LayerAlpha * 0.72f), 2.0f);
        DrawShadowLabel(Draw, MetaX, MetaY, MetaFont,
                        Item.Foreground ? BaseTint : QColor("#FF9FB2C8"),
                        LayerAlpha, Meta, Label);
      }
    }
  };

  for (const Entry &Item : Windows) {
    if (!Item.Foreground)
      DrawWindow(Item);
  }
  for (const Entry &Item : Windows) {
    if (Item.Foreground)
      DrawWindow(Item);
  }
}

// ---------------------------------------------------------------- window info

WindowInfoModule::WindowInfoModule()
    : VisualOverlayModule(QLatin1String(ModuleId), QStringLiteral("Window info"),
                          QStringLiteral("Follow a window and show its details.")) {
  FollowTimer.setTimerType(Qt::PreciseTimer);
  FollowTimer.setInterval(8);
  connect(&FollowTimer, &QTimer::timeout, this, [this] { OnFollowTick(); });
}

WindowInfoModule::~WindowInfoModule() {
  FollowTimer.stop();
  RemoveWinEventHooks();
}

bool WindowInfoModule::event(QEvent *Event) {
  const QEvent::Type Type = Event->type();
  const bool Result = VisualOverlayModule::event(Event);
  if (Type == QEvent::Show || Type == QEvent::Hide)
    SyncFollowTimer();
  return Result;
}

void __stdcall WindowInfoModule::WinEventProc(void *, unsigned long Event,
                                              HWND Handle, long IdObject,
                                              long IdChild, unsigned long,
                                              unsigned long) {
  if (IdObject != OBJID_WINDOW || IdChild != CHILDID_SELF || !Handle)
    return;
  const auto Snapshot = ActiveWindowInfoModules();
  for (WindowInfoModule *Module : Snapshot) {
    if (Module)
      Module->HandleWinEvent(Event, Handle, IdObject, IdChild);
  }
}

void WindowInfoModule::InstallWinEventHooks() {
  auto &List = ActiveWindowInfoModules();
  if (!List.contains(this))
    List.append(this);
  if (!LocationHook) {
    LocationHook = SetWinEventHook(
        EVENT_OBJECT_LOCATIONCHANGE, EVENT_OBJECT_LOCATIONCHANGE, nullptr,
        reinterpret_cast<WINEVENTPROC>(&WindowInfoModule::WinEventProc), 0, 0,
        WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
  }
  if (!ForegroundHook) {
    ForegroundHook = SetWinEventHook(
        EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr,
        reinterpret_cast<WINEVENTPROC>(&WindowInfoModule::WinEventProc), 0, 0,
        WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
  }
  if (!MoveSizeEndHook) {
    MoveSizeEndHook = SetWinEventHook(
        EVENT_SYSTEM_MOVESIZEEND, EVENT_SYSTEM_MOVESIZEEND, nullptr,
        reinterpret_cast<WINEVENTPROC>(&WindowInfoModule::WinEventProc), 0, 0,
        WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
  }
  if (!MinimizeHook) {
    MinimizeHook = SetWinEventHook(
        EVENT_SYSTEM_MINIMIZESTART, EVENT_SYSTEM_MINIMIZEEND, nullptr,
        reinterpret_cast<WINEVENTPROC>(&WindowInfoModule::WinEventProc), 0, 0,
        WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
  }
}

void WindowInfoModule::RemoveWinEventHooks() {
  ActiveWindowInfoModules().removeAll(this);
  if (LocationHook) {
    UnhookWinEvent(static_cast<HWINEVENTHOOK>(LocationHook));
    LocationHook = nullptr;
  }
  if (ForegroundHook) {
    UnhookWinEvent(static_cast<HWINEVENTHOOK>(ForegroundHook));
    ForegroundHook = nullptr;
  }
  if (MoveSizeEndHook) {
    UnhookWinEvent(static_cast<HWINEVENTHOOK>(MoveSizeEndHook));
    MoveSizeEndHook = nullptr;
  }
  if (MinimizeHook) {
    UnhookWinEvent(static_cast<HWINEVENTHOOK>(MinimizeHook));
    MinimizeHook = nullptr;
  }
}

void WindowInfoModule::QueryProcessDetails(DWORD Pid, QString &Name,
                                           QString &Path, QString &Args) {
  if (Pid == 0) {
    Name.clear();
    Path.clear();
    Args.clear();
    return;
  }
  if (Pid == CachedPid && !CachedProcessName.isEmpty()) {
    Name = CachedProcessName;
    Path = CachedProcessPath;
    Args = CachedCommandArgs;
    return;
  }
  CachedPid = Pid;
  CachedProcessName.clear();
  CachedProcessPath.clear();
  CachedCommandArgs.clear();

  const HANDLE Process =
      OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, Pid);
  if (Process) {
    std::vector<wchar_t> Buffer(32768, L'\0');
    DWORD Size = static_cast<DWORD>(Buffer.size());
    if (QueryFullProcessImageNameW(Process, 0, Buffer.data(), &Size) &&
        Size > 0) {
      CachedProcessPath =
          QString::fromWCharArray(Buffer.data(), static_cast<qsizetype>(Size));
      CachedProcessName =
          CachedProcessPath.mid(CachedProcessPath.lastIndexOf('\\') + 1);
    }
    const QString CmdLine = QueryProcessCommandLine(Process);
    CachedCommandArgs = ExtractCommandArgs(CmdLine);
    CloseHandle(Process);
  }
  Name = CachedProcessName;
  Path = CachedProcessPath;
  Args = CachedCommandArgs;
}

void WindowInfoModule::HandleWinEvent(unsigned long Event, HWND Handle,
                                      long IdObject, long IdChild) {
  if (IdObject != OBJID_WINDOW || IdChild != CHILDID_SELF || !Handle)
    return;
  if (!isVisible() || (!IsEnabled() && !IsPreviewing()))
    return;
  if (Event == EVENT_SYSTEM_FOREGROUND) {
    OnFollowTick();
    return;
  }
  if (Event == EVENT_SYSTEM_MOVESIZEEND ||
      Event == EVENT_SYSTEM_MINIMIZESTART ||
      Event == EVENT_SYSTEM_MINIMIZEEND) {
    if (Followed.Valid && Followed.Handle == Handle)
      Followed.LastRawSize = QSize(); // 重新校准 DWM 插图
    OnFollowTick();
    RefreshRenderer();
    return;
  }
  if (Event == EVENT_OBJECT_LOCATIONCHANGE && Followed.Valid &&
      Followed.Handle == Handle) {
    QScreen *OverlayScreen =
        screen() ? screen() : QGuiApplication::primaryScreen();
    if (!OverlayScreen)
      return;
    const QRect Available = CachedAvailable.isEmpty()
                                ? OverlayScreen->availableGeometry()
                                : CachedAvailable;
    if (Available.isEmpty())
      return;
    const OverlaySpace Space = ResolveOverlaySpace(OverlayScreen, Available);
    const QRect Physical =
        FastFrameBounds(Handle, Followed.ShadowInset, Followed.LastRawSize);
    const QRect NextFrame = PhysicalToOverlay(Physical, Handle, Space);
    const bool NextMaximized = IsZoomed(Handle) != FALSE;
    if (!NextFrame.isEmpty() &&
        (NextFrame != Followed.Frame || NextMaximized != Followed.Maximized)) {
      Followed.Frame = NextFrame;
      Followed.Maximized = NextMaximized;
      PositionSelf(Available, Appearance());
      // setPosition() 已经在 0ms 同步移动了覆盖层；
      // 油门 DX11 RECT 文本重绘至约 33 毫秒，因此 GPU 读回永远不会停止拖动。
      if (!RenderThrottle.isValid() || RenderThrottle.elapsed() >= 33) {
        RenderThrottle.restart();
        RefreshRenderer();
      }
    }
  }
}

void WindowInfoModule::SyncFollowTimer() {
  const bool Active = isVisible() && (IsEnabled() || IsPreviewing());
  if (!Active) {
    if (FollowTimer.isActive())
      FollowTimer.stop();
    RemoveWinEventHooks();
    CachedPid = 0;
    return;
  }
  InstallWinEventHooks();
  // 始终保持清晰的 8ms 实时回退计时器，无论较旧的保存情况如何
  // PollMs 值，而 WinEventHook 处理即时 0ms 移动/焦点更新。
  if (FollowTimer.interval() != 8)
    FollowTimer.setInterval(8);
  if (!FollowTimer.isActive())
    FollowTimer.start();
}

void WindowInfoModule::OnFollowTick() {
  if (!isVisible() || (!IsEnabled() && !IsPreviewing())) {
    FollowTimer.stop();
    RemoveWinEventHooks();
    return;
  }
  const QJsonObject &Values = Appearance();
  const HWND PrevHandle = Followed.Handle;
  const QString PrevTitle = Followed.Title;
  const bool PrevMaximized = Followed.Maximized;
  const bool PrevForeground = Followed.Foreground;
  const bool Changed = Tick(0, Values);
  QScreen *OverlayScreen =
      screen() ? screen() : QGuiApplication::primaryScreen();
  if (OverlayScreen) {
    const QRect Available = OverlayScreen->availableGeometry();
    if (!Available.isEmpty())
      PositionSelf(Available, Values);
  }
  if (Changed) {
    const bool StructuralChange =
        PrevHandle != Followed.Handle || PrevTitle != Followed.Title ||
        PrevMaximized != Followed.Maximized ||
        PrevForeground != Followed.Foreground;
    if (StructuralChange || !RenderThrottle.isValid() ||
        RenderThrottle.elapsed() >= 33) {
      RenderThrottle.restart();
      RefreshRenderer();
    }
  }
}

QJsonObject WindowInfoModule::DefaultAppearance() const {
  return QJsonObject{{"Opacity", 100},  {"Background", true},
                     {"BackgroundColor", "#FF0B0F17"},
                     {"AccentColor", "#FF54ACFF"}, {"FontSize", 15},
                     {"Follow", 0},     {"Side", 1},
                     {"ShowProcess", true}, {"ShowFlags", true},
                     {"PollMs", 8},     {"Gap", 8}};
}

QSize WindowInfoModule::DesignSize(const QJsonObject &Values) const {
  const float VScale = ViewportScale();
  const float RawFont = std::clamp(
      float(ReadInt(Values, "FontSize", 15, 10, 28)) * VScale, 10.0f, 34.0f);
  const float ValueSize = RawFont + 1.0f;
  const float TitleSize = RawFont + 2.0f;
  const float Scale = std::max(0.75f, ValueSize / 14.0f);
  const float PadY = std::max(8.0f, std::round(9.0f * Scale));
  const float HeaderH = std::max(20.0f, std::round(TitleSize * 1.42f));
  const float DivGap = std::max(6.0f, std::round(7.0f * Scale));
  const float RowH = std::max(19.0f, std::round(ValueSize * 1.45f));
  const int Rows = 4 + (ReadBool(Values, "ShowProcess", true) ? 1 : 0) +
                   (ReadBool(Values, "ShowFlags", true) ? 1 : 0);
  const float Width = std::round(344.0f * Scale);
  const float Height = 2.0f + 2.0f * PadY + HeaderH + DivGap + float(Rows) * RowH;
  return QSize(int(std::ceil(Width + 4.0f)), int(std::ceil(Height + 4.0f)));
}

void WindowInfoModule::PositionSelf(const QRect &Available,
                                    const QJsonObject &Values) {
  CachedAvailable = Available;
  const float VScale = ViewportScale();
  const int Gap = std::max(
      0, int(std::lround(ReadInt(Values, "Gap", 8, 0, 64) * VScale)));
  Canvas = DesignSize(Values);
  QSize Target = Canvas;
  if (!Followed.Valid) {
    Target = QSize(1, 1);
    if (size() != Target)
      resize(Target);
    return;
  }
  if (size() != Target)
    resize(Target);
  QScreen *OverlayScreen =
      screen() ? screen() : QGuiApplication::primaryScreen();
  const OverlaySpace Space = ResolveOverlaySpace(OverlayScreen, Available);
  Desktop = Space.Desktop;
  const qreal Dpr = Space.Dpr > 0.0 ? Space.Dpr : EffectiveDpr();
  CachedDpr = Dpr;
  const QRect Logical(
      Available.left() +
          int(std::lround((Followed.Frame.left() - Desktop.left()) / Dpr)),
      Available.top() +
          int(std::lround((Followed.Frame.top() - Desktop.top()) / Dpr)),
      std::max(1, int(std::lround(Followed.Frame.width() / Dpr))),
      std::max(1, int(std::lround(Followed.Frame.height() / Dpr))));

  // 更喜欢将紧凑卡放置在目标窗口的左侧。
  // 用于最大化窗口或左侧无法放入窗口时
  // 工作区域，干净地停靠在目标的左上角。
  const int LeftX = Logical.left() - Canvas.width() - Gap;
  const bool CoversWorkArea = Logical.left() <= Available.left() + 4 &&
                              Logical.width() >= Available.width() - 8;
  const bool DockTopLeft =
      Followed.Maximized || CoversWorkArea || (LeftX < Available.left());
  QPoint Position;
  if (DockTopLeft) {
    const int Inset = std::max(8, Gap);
    Position = {std::max(Available.left(), Logical.left()) + Inset,
                std::max(Available.top(), Logical.top()) + Inset};
  } else {
    Position = {LeftX, Logical.top()};
  }
  Position.setX(std::clamp(Position.x(), Available.left(),
                           std::max(Available.left(),
                                    Available.right() + 1 - Canvas.width())));
  Position.setY(std::clamp(Position.y(), Available.top(),
                           std::max(Available.top(),
                                    Available.bottom() + 1 - Canvas.height())));
  if (position() != Position)
    setPosition(Position);
}

bool WindowInfoModule::Tick(qint64 NowNs, const QJsonObject &Values) {
  Q_UNUSED(NowNs);
  const int Follow = ReadInt(Values, "Follow", 0, 0, 1);
  HWND Handle = nullptr;
  if (Follow == 1) {
    POINT Point{};
    if (GetCursorPos(&Point))
      Handle = WindowFromPoint(Point);
    if (Handle)
      Handle = GetAncestor(Handle, GA_ROOT);
  } else {
    Handle = GetForegroundWindow();
  }

  QScreen *OverlayScreen =
      screen() ? screen() : QGuiApplication::primaryScreen();
  if (Handle && IsWindow(Handle) && !IsOwnProcessWindow(Handle)) {
    QRect MonitorBounds;
    const QString Device = MonitorDeviceName(Handle, &MonitorBounds);
    if (QScreen *TargetScreen =
            ScreenForMonitor(Device, MonitorBounds, OverlayScreen)) {
      if (screen() != TargetScreen)
        setScreen(TargetScreen);
      OverlayScreen = TargetScreen;
    }
  }
  const OverlaySpace Space = ResolveOverlaySpace(
      OverlayScreen,
      OverlayScreen ? OverlayScreen->availableGeometry() : QRect());
  Desktop = Space.Desktop;
  CachedAvailable = Space.Available;
  CachedDpr = Space.Dpr > 0.0 ? Space.Dpr : 1.0;

  // 视觉页面位于此过程中，因此切换模块或按
  // Preview 使我们自己的窗口成为前台窗口。继续关注最后一条
  // 外部目标还活着，而不是将卡折叠到
  // 1x1，并在尚不存在外部目标时使用可读示例。
  if (!Handle || !IsWindow(Handle) || IsOwnProcessWindow(Handle)) {
    if (Followed.Valid && Followed.Handle &&
        IsWindow(Followed.Handle) && !IsOwnProcessWindow(Followed.Handle)) {
      Handle = Followed.Handle;
    } else if (IsPreviewing() || IsEnabled()) {
      const QRect Sample = SampleOverlayFrame(Space);
      if (Sample.isEmpty()) {
        const bool HadTarget = Followed.Valid;
        Followed = Target{};
        return HadTarget;
      }
      Target Preview;
      Preview.Valid = true;
      Preview.Handle = nullptr;
      Preview.Frame = Sample;
      Preview.Title = QStringLiteral("Preview Target");
      Preview.ClassName = QStringLiteral("Notepad");
      Preview.Process = QStringLiteral("notepad.exe");
      Preview.ProcessPath = QStringLiteral("C:\\Windows\\System32\\notepad.exe");
      Preview.CommandArgs = QStringLiteral("--preview");
      Preview.Pid = 0;
      Preview.Style = WS_OVERLAPPEDWINDOW | WS_VISIBLE | WS_CLIPCHILDREN;
      Preview.ExStyle = 0;
      Preview.Minimized = false;
      Preview.Maximized = false;
      Preview.Topmost = false;
      Preview.Foreground = false;
      const bool Changed = !Followed.Valid || Followed.Handle != nullptr ||
                           Followed.Title != Preview.Title ||
                           Followed.Frame != Preview.Frame;
      Followed = std::move(Preview);
      return Changed;
    } else {
      const bool HadTarget = Followed.Valid;
      Followed = Target{};
      return HadTarget;
    }
  }

  QMargins Inset =
      (Followed.Valid && Followed.Handle == Handle) ? Followed.ShadowInset : QMargins();
  QSize RawSize =
      (Followed.Valid && Followed.Handle == Handle) ? Followed.LastRawSize : QSize();
  const QRect Physical =
      (Followed.Valid && Followed.Handle == Handle && !RawSize.isEmpty())
          ? FastFrameBounds(Handle, Inset, RawSize)
          : FrameBoundsWithInset(Handle, &Inset, &RawSize);
  const QRect Frame = PhysicalToOverlay(Physical, Handle, Space);
  if (Frame.isEmpty()) {
    if (Followed.Valid && Followed.Handle == Handle &&
        !Followed.Frame.isEmpty())
      return false;
    const bool HadTarget = Followed.Valid;
    Followed = Target{};
    return HadTarget;
  }
  Target Next;
  Next.Valid = true;
  Next.Handle = Handle;
  Next.Frame = Frame;
  Next.ShadowInset = Inset;
  Next.LastRawSize = RawSize;
  Next.Title = WindowTitle(Handle);
  Next.ClassName = WindowClass(Handle);
  GetWindowThreadProcessId(Handle, &Next.Pid);
  QueryProcessDetails(Next.Pid, Next.Process, Next.ProcessPath,
                      Next.CommandArgs);
  Next.Style = static_cast<DWORD>(GetWindowLongW(Handle, GWL_STYLE));
  Next.ExStyle = static_cast<DWORD>(GetWindowLongW(Handle, GWL_EXSTYLE));
  Next.Minimized = IsIconic(Handle) != FALSE;
  Next.Maximized = IsZoomed(Handle) != FALSE;
  Next.Topmost = (Next.ExStyle & WS_EX_TOPMOST) != 0;
  Next.Foreground = Handle == GetForegroundWindow();
  const bool Changed = !Followed.Valid || Followed.Handle != Next.Handle ||
                       Followed.Title != Next.Title ||
                       Followed.ClassName != Next.ClassName ||
                       Followed.Pid != Next.Pid ||
                       Followed.ProcessPath != Next.ProcessPath ||
                       Followed.CommandArgs != Next.CommandArgs ||
                       Followed.Frame != Next.Frame ||
                       Followed.Minimized != Next.Minimized ||
                       Followed.Maximized != Next.Maximized ||
                       Followed.Topmost != Next.Topmost ||
                       Followed.Foreground != Next.Foreground;
  Followed = std::move(Next);
  return Changed;
}

int WindowInfoModule::TickIntervalMs(const QJsonObject &Values) const {
  return std::clamp(ReadInt(Values, "PollMs", 8, 8, 1000), 8, 1000);
}

QString WindowInfoModule::StatusTag() const {
  return Followed.Valid ? QString::number(Followed.Pid) : QString();
}

void WindowInfoModule::DrawContent(ImDrawList *Draw, float Alpha,
                                   const QJsonObject &Values) {
  if (!Followed.Valid)
    return;
  const QColor Accent = ReadColor(Values, "AccentColor", QColor("#FF54ACFF"));
  const QColor Background =
      ReadColor(Values, "BackgroundColor", QColor("#FF0B0F17"));
  const float VScale = ViewportScale();
  const float RawFont = std::clamp(
      float(ReadInt(Values, "FontSize", 15, 10, 28)) * VScale, 10.0f, 34.0f);
  const float TitleSize = RawFont + 2.0f;
  const float ValueSize = RawFont + 1.0f;
  const float KeySize = std::max(12.5f, std::round(RawFont * 0.94f));
  const float Scale = std::max(0.75f, ValueSize / 14.0f);
  const float PadX = std::max(11.0f, std::round(12.0f * Scale));
  const float PadY = std::max(8.0f, std::round(9.0f * Scale));
  const float HeaderH = std::max(20.0f, std::round(TitleSize * 1.42f));
  const float DivGap = std::max(6.0f, std::round(7.0f * Scale));
  const float RowH = std::max(19.0f, std::round(ValueSize * 1.45f));

  const float Width = float(Canvas.width());
  const float Height = float(Canvas.height());
  DrawHudCardFrame(Draw, Width, Height, Background, Accent, Alpha,
                   ReadBool(Values, "Background", true));

  const QColor KeyColor = HudKeyColor(Accent);
  const QColor ValueColor = KHudValIce;
  const QColor GoodColor = KHudValMint;
  const QColor WarnColor = KHudValAmber;
  const QColor BadColor = KHudValCoral;

  const bool Hung =
      Followed.Handle != nullptr && IsHungAppWindow(Followed.Handle) != FALSE;
  const QColor PidColor = Hung ? BadColor
      : Followed.Foreground ? GoodColor : WarnColor;
  const QString PidText = Followed.Pid > 0
                              ? QStringLiteral("#%1").arg(Followed.Pid)
                              : QStringLiteral("PREVIEW");
  const QString TitleText =
      Followed.Title.isEmpty() ? Followed.ClassName : Followed.Title;

  const auto Measure = [this](float Size, const QString &Value) {
    return MeasureText(Size, Value);
  };
  const auto Label = [this](ImDrawList *List, float X, float Y, float Size,
                            unsigned Color, const QString &Text,
                            unsigned OutlineColor = 0,
                            float OutlineRadius = 0.0f,
                            float OutlineSoftness = 1.0f) {
    DrawLabel(List, X, Y, Size, Color, Text, OutlineColor, OutlineRadius,
              OutlineSoftness);
  };

  const float Left = KCardInset + PadX;
  const float Right = Width - KCardInset - PadX;
  const float HeaderTop = KCardInset + PadY;
  const float HeaderMid = HeaderTop + HeaderH * 0.5f;

  // 暖金色标题+正确语义PID（图像#2半透明轮廓样式）。
  const float PidW = MeasureText(KeySize, PidText);
  const float PidX = Right - PidW;
  DrawShadowLabel(Draw, PidX, HeaderMid - KeySize * 0.5f - 0.5f, KeySize,
                  PidColor, Alpha, PidText, Label);

  const float MaxTitleW = std::max(24.0f, PidX - Left - 8.0f);
  DrawShadowLabel(Draw, Left, HeaderMid - TitleSize * 0.5f - 0.5f, TitleSize,
                  KHudTitleGold, Alpha,
                  Elide(Measure, TitleText, TitleSize, MaxTitleW), Label);

  float Y = HeaderTop + HeaderH + DivGap;
  const float TotalW = std::max(40.0f, Right - Left);
  const float KeyColumnW = std::min(TotalW * 0.24f,
                                    std::max(48.0f, std::round(52.0f * Scale)));
  const float MaxValW = std::max(48.0f, TotalW - KeyColumnW - 8.0f);

  const auto Row = [&](const QString &Key, const QString &Value,
                       const QColor &ValColor, bool MiddleTruncate = false) {
    const float RowMid = Y + RowH * 0.5f;
    DrawShadowLabel(Draw, Left, RowMid - KeySize * 0.5f - 0.5f, KeySize,
                    KeyColor, Alpha, Key, Label);
    const QString Fitted =
        MiddleTruncate ? MiddleElide(Measure, Value, ValueSize, MaxValW)
                       : Elide(Measure, Value, ValueSize, MaxValW);
    const float ValW = MeasureText(ValueSize, Fitted);
    DrawShadowLabel(Draw, Right - ValW, RowMid - ValueSize * 0.5f - 0.5f,
                    ValueSize, ValColor, Alpha, Fitted, Label);
    Y += RowH;
  };

  if (ReadBool(Values, "ShowProcess", true))
    Row(QStringLiteral("PROC"),
        Followed.Process.isEmpty() ? QStringLiteral("-") : Followed.Process,
        GoodColor);
  Row(QStringLiteral("PATH"),
      Followed.ProcessPath.isEmpty() ? QStringLiteral("-")
                                     : Followed.ProcessPath,
      WarnColor, true);
  Row(QStringLiteral("ARGS"),
      Followed.CommandArgs.isEmpty() ? QStringLiteral("-")
                                     : Followed.CommandArgs,
      Followed.CommandArgs.isEmpty() ? KHudMuted : ValueColor);
  Row(QStringLiteral("CLASS"), Followed.ClassName, ValueColor);
  Row(QStringLiteral("RECT"),
      QStringLiteral("%1×%2 @ %3,%4")
          .arg(Followed.Frame.width())
          .arg(Followed.Frame.height())
          .arg(Followed.Frame.left())
          .arg(Followed.Frame.top()),
      GoodColor);
  if (ReadBool(Values, "ShowFlags", true)) {
    const QString Flags =
        FormatFlags(Followed.Style, Followed.ExStyle, Followed.Minimized, Hung);
    Row(QStringLiteral("FLAGS"), Flags,
        Hung ? BadColor : (Followed.Topmost ? WarnColor : KHudMuted));
  }
}

// ---------------------------------------------------------------- notification bus

void PushVisualNotification(VisualNotificationKind Kind, const QString &Title,
                            const QString &Detail) {
  const auto Snapshot = ActiveNotificationModules();
  for (NotificationFeedModule *Module : Snapshot) {
    if (!Module)
      continue;
    const QPointer<NotificationFeedModule> Guard(Module);
    if (QGuiApplication::instance() &&
        Module->thread() == QThread::currentThread()) {
      Module->Enqueue(Kind, Title, Detail);
    } else {
      QMetaObject::invokeMethod(
          Module,
          [Guard, Kind, Title, Detail] {
            if (Guard)
              Guard->Enqueue(Kind, Title, Detail);
          },
          Qt::QueuedConnection);
    }
  }
}

// ---------------------------------------------------------------- watermark

WatermarkModule::WatermarkModule()
    : VisualOverlayModule(QLatin1String(ModuleId), QStringLiteral("Watermark"),
                          QStringLiteral("Compact cheat-client status bar.")) {
  AnimTimer.setTimerType(Qt::PreciseTimer);
  AnimTimer.setInterval(33);
  connect(&AnimTimer, &QTimer::timeout, this, [this] { OnAnimTick(); });
}

WatermarkModule::~WatermarkModule() {
  AnimTimer.stop();
}

bool WatermarkModule::event(QEvent *Event) {
  const QEvent::Type Type = Event->type();
  const bool Result = VisualOverlayModule::event(Event);
  if (Type == QEvent::Show || Type == QEvent::Hide)
    SyncAnimTimer();
  return Result;
}

void WatermarkModule::SyncAnimTimer() {
  const bool Active = isVisible() && (IsEnabled() || IsPreviewing()) &&
                      ReadBool(Appearance(), "AnimatedGradient", true);
  if (Active) {
    if (!AnimTimer.isActive()) {
      AnimClock.restart();
      AnimTimer.start(33);
    }
  } else if (AnimTimer.isActive()) {
    AnimTimer.stop();
  }
}

void WatermarkModule::OnAnimTick() {
  if (!isVisible() || (!IsEnabled() && !IsPreviewing()) ||
      !ReadBool(Appearance(), "AnimatedGradient", true)) {
    AnimTimer.stop();
    return;
  }
  const qint64 ElapsedMs = AnimClock.isValid() ? AnimClock.restart() : 33;
  const float Dt = std::clamp(float(ElapsedMs) / 1000.0f, 0.0f, 0.1f);
  GradientPhase = std::fmod(GradientPhase + Dt * 0.35f, 1.0f);
  RefreshRenderer();
}

QJsonObject WatermarkModule::DefaultAppearance() const {
  return QJsonObject{{"Anchor", 0},
                     {"OffsetX", 20},
                     {"OffsetY", 18},
                     {"Opacity", 96},
                     {"Background", true},
                     {"BackgroundColor", "#FF0A1018"},
                     {"AccentColor", "#FF54ACFF"},
                     {"FontSize", 15},
                     {"CustomText", "AEGISNT"},
                     {"AnimatedGradient", true},
                     {"ShowDriver", true},
                     {"ShowCpu", true},
                     {"ShowRam", true},
                     {"ShowClock", true}};
}

QStringList WatermarkModule::BuildSegments(const QJsonObject &Values) const {
  QStringList Segments;
  const QString Brand =
      Values.value(QLatin1String("CustomText")).toString(QStringLiteral("AEGISNT")).trimmed();
  Segments << (Brand.isEmpty() ? QStringLiteral("AEGISNT") : Brand);
  if (ReadBool(Values, "ShowDriver", true))
    Segments << (DeviceOpen ? QStringLiteral("RING0") : QStringLiteral("USER"));
  if (ReadBool(Values, "ShowCpu", true))
    Segments << QStringLiteral("CPU %1%").arg(std::max(0, CpuPercent));
  if (ReadBool(Values, "ShowRam", true))
    Segments << QStringLiteral("RAM %1%").arg(std::clamp(RamPercent, 0, 100));
  if (ReadBool(Values, "ShowClock", true))
    Segments << (ClockText.isEmpty()
                     ? QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss"))
                     : ClockText);
  return Segments;
}

QSize WatermarkModule::DesignSize(const QJsonObject &Values) const {
  const float FontSize = std::clamp(
      float(ReadInt(Values, "FontSize", 15, 10, 28)) * ViewportScale(),
      10.0f, 34.0f);
  const float Scale = std::max(0.72f, FontSize / 13.0f);
  const QStringList Segments = BuildSegments(Values);
  float ContentW = 14.0f * Scale; // 龙头钻石+缺口
  for (qsizetype Index = 0; Index < Segments.size(); ++Index) {
    if (Index > 0)
      ContentW += 16.0f * Scale;
    // 慷慨的字符宽度估计，因此文本在初始化前不会被剪切。
    ContentW += float(Segments[Index].size()) * FontSize * 0.64f + 4.0f;
  }
  const float PadX = std::max(12.0f, std::round(13.0f * Scale));
  const float BarH = std::max(28.0f, std::round(FontSize * 2.18f));
  return QSize(int(std::ceil(ContentW + 2.0f * PadX + 2.0f * KCardInset)),
               int(std::ceil(BarH + 2.0f * KCardInset)));
}

bool WatermarkModule::Tick(qint64 NowNs, const QJsonObject &Values) {
  Q_UNUSED(NowNs);
  Q_UNUSED(Values);
  SyncAnimTimer();
  const bool NextOpen = GlobalAegisCoreClient().IsDeviceOpened();
  const int NextCpu = CpuSampler.Sample();
  MEMORYSTATUSEX Mem{};
  Mem.dwLength = sizeof(Mem);
  const int NextRam =
      GlobalMemoryStatusEx(&Mem) ? int(Mem.dwMemoryLoad) : RamPercent;
  const QString NextClock =
      QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss"));
  const int ResolvedCpu = NextCpu >= 0 ? NextCpu : CpuPercent;
  const bool Changed = NextOpen != DeviceOpen || ResolvedCpu != CpuPercent ||
                       NextRam != RamPercent || NextClock != ClockText;
  DeviceOpen = NextOpen;
  CpuPercent = ResolvedCpu;
  RamPercent = NextRam;
  ClockText = NextClock;
  return Changed;
}

int WatermarkModule::TickIntervalMs(const QJsonObject &Values) const {
  Q_UNUSED(Values);
  return 1000;
}

QString WatermarkModule::StatusTag() const {
  return QStringLiteral("%1%").arg(std::max(0, CpuPercent));
}

void WatermarkModule::DrawContent(ImDrawList *Draw, float Alpha,
                                  const QJsonObject &Values) {
  const QColor Accent = ReadColor(Values, "AccentColor", QColor("#FF54ACFF"));
  const QColor Background =
      ReadColor(Values, "BackgroundColor", QColor("#FF0A1018"));
  const float FontSize = std::clamp(
      float(ReadInt(Values, "FontSize", 15, 10, 28)) * ViewportScale(),
      10.0f, 34.0f);
  const float Scale = std::max(0.72f, FontSize / 13.0f);
  const bool Animated = ReadBool(Values, "AnimatedGradient", true);
  const QSize CardSize = DesignSize(Values);
  const float Width = float(CardSize.width());
  const float Height = float(CardSize.height());

  const QColor AccentAlt = ShiftAccentHue(Accent, 52);
  const QColor FlowLeft =
      Animated ? SampleFlowAccent(Accent, AccentAlt, GradientPhase) : Accent;
  const QColor FlowRight =
      Animated ? SampleFlowAccent(Accent, AccentAlt, GradientPhase + 0.42f)
               : AccentAlt;

  const ImVec2 Min{KCardInset, KCardInset};
  const ImVec2 Max{Width - KCardInset, Height - KCardInset};
  Q_UNUSED(FlowRight);
  DrawHudCardFrame(Draw, Width, Height, Background, Accent, Alpha,
                   ReadBool(Values, "Background", true));

  const auto Label = [this](ImDrawList *List, float X, float Y, float Size,
                            unsigned Color, const QString &Text,
                            unsigned OutlineColor = 0,
                            float OutlineRadius = 0.0f,
                            float OutlineSoftness = 1.0f) {
    DrawLabel(List, X, Y, Size, Color, Text, OutlineColor, OutlineRadius,
              OutlineSoftness);
  };

  const float PadX = std::max(12.0f, std::round(13.0f * Scale));
  const float CenterY = Min.y + (Max.y - Min.y) * 0.5f;
  float X = Min.x + PadX;

  const QStringList Segments = BuildSegments(Values);
  const QColor GoodColor = KHudValMint;
  const QColor WarnColor = KHudValAmber;
  const QColor BadColor = KHudValCoral;
  const QColor TextColor = KHudValIce;
  const QColor SepColor = HudKeyColor(Accent);
  const QString Slash = QStringLiteral("/");
  const float SlashW = MeasureText(FontSize, Slash);

  for (qsizetype Index = 0; Index < Segments.size(); ++Index) {
    if (Index > 0) {
      const float SepX = X + 5.0f * Scale;
      DrawShadowLabel(Draw, SepX, CenterY - FontSize * 0.5f - 0.5f, FontSize,
                      SepColor, Alpha * 0.90f, Slash, Label);
      X += SlashW + 10.0f * Scale;
    }
    const QString &Seg = Segments[Index];
    QColor SegColor = TextColor;
    if (Index == 0) {
      SegColor = Animated ? MixColor(KHudTitleGold, FlowLeft, 0.35f) : KHudTitleGold;
    } else if (Seg == QLatin1String("RING0")) {
      SegColor = GoodColor;
    } else if (Seg == QLatin1String("USER")) {
      SegColor = WarnColor;
    } else if (Seg.startsWith(QLatin1String("CPU "))) {
      SegColor = CpuPercent >= 85 ? BadColor : CpuPercent >= 60 ? WarnColor : GoodColor;
    } else if (Seg.startsWith(QLatin1String("RAM "))) {
      SegColor = RamPercent >= 88 ? BadColor : RamPercent >= 70 ? WarnColor : WarnColor;
    }
    DrawShadowLabel(Draw, X, CenterY - FontSize * 0.5f - 0.5f, FontSize,
                    SegColor, Alpha, Seg, Label);
    X += MeasureText(FontSize, Seg);
  }
}

// ---------------------------------------------------------------- VT / ZZKEEP0012030000ZZ ZZKEEP0012030001ZZ

VtStatusModule::VtStatusModule()
    : VisualOverlayModule(QLatin1String(ModuleId), QStringLiteral("VT / EPT status"),
                          QStringLiteral("Hypervisor virtualization, EPT hooks and per-core state.")) {}

QJsonObject VtStatusModule::DefaultAppearance() const {
  return QJsonObject{{"Anchor", 0},
                     {"OffsetX", 20},
                     {"OffsetY", 64},
                     {"Opacity", 96},
                     {"Background", true},
                     {"BackgroundColor", "#FF0A1018"},
                     {"AccentColor", "#FF77E5FF"},
                     {"FontSize", 15},
                     {"ShowCoreGrid", true},
                     {"PollSeconds", 2}};
}

QSize VtStatusModule::DesignSize(const QJsonObject &Values) const {
  const HudCardMetrics Metrics(ReadInt(Values, "FontSize", 15, 10, 28),
                               ViewportScale());
  const bool ShowGrid = ReadBool(Values, "ShowCoreGrid", true);
  const int Count = CpuCount > 0 ? std::min(CpuCount, 64) : 8;
  const int Cols = Count > 16 ? 16 : 8;
  const int GridRows = ShowGrid ? std::max(1, (Count + Cols - 1) / Cols) : 0;
  const float GridExtra =
      ShowGrid ? (10.0f + float(GridRows) * (10.0f * Metrics.Scale) +
                  float(std::max(0, GridRows - 1)) * 3.0f)
               : 0.0f;
  return QSize(Metrics.TotalWidth(268.0f), Metrics.TotalHeight(5, GridExtra));
}

bool VtStatusModule::Tick(qint64 NowNs, const QJsonObject &Values) {
  Q_UNUSED(Values);
  VT_STATUS_OUTPUT Out{};
  const bool Ok = QueryVtStatus(&Out) != FALSE;
  if (!Ok) {
    if (IsPreviewing()) {
      const bool Changed = !Sampled || QueryOk || CpuCount != 8 || ActiveCpuCount != 8;
      Sampled = true;
      QueryOk = false;
      VmxSupported = true;
      EptEnabled = true;
      CpuCount = 8;
      ActiveCpuCount = 8;
      EptHookCount = 4;
      VmExitsPerSec = 18420;
      EptViolationsPerSec = 64;
      EptFlipsPerSec = 12;
      CpuState.fill(VT_CPU_OFF);
      for (int I = 0; I < 8; ++I)
        CpuState[I] = VT_CPU_ACTIVE;
      return Changed;
    }
    const bool Changed = !Sampled || QueryOk || ActiveCpuCount != 0;
    Sampled = true;
    QueryOk = false;
    VmxSupported = false;
    EptEnabled = false;
    CpuCount = 0;
    ActiveCpuCount = 0;
    EptHookCount = 0;
    VmExitsPerSec = 0;
    EptViolationsPerSec = 0;
    EptFlipsPerSec = 0;
    PrevSampleNs = -1;
    CpuState.fill(VT_CPU_OFF);
    return Changed;
  }

  const int NextCpuCount = std::clamp(int(Out.CpuCount), 0, VT_MAX_CPUS);
  const int NextActive = std::clamp(int(Out.ActiveCpuCount), 0, NextCpuCount);
  const bool NextVmx = Out.VmxSupported != 0;
  const bool NextEpt = Out.EptEnabled != 0;
  const int NextHooks = int(Out.EptHookCount);
  quint64 NextExitsSec = 0;
  quint64 NextViolSec = 0;
  quint64 NextFlipSec = 0;
  if (PrevSampleNs > 0 && NowNs > PrevSampleNs) {
    const double Dt = double(NowNs - PrevSampleNs) / 1'000'000'000.0;
    if (Dt >= 0.05) {
      if (Out.VmExitCount >= PrevVmExits)
        NextExitsSec = quint64(double(Out.VmExitCount - PrevVmExits) / Dt);
      if (Out.EptViolationCount >= PrevEptViolations)
        NextViolSec =
            quint64(double(Out.EptViolationCount - PrevEptViolations) / Dt);
      if (Out.EptFlipCount >= PrevEptFlips)
        NextFlipSec = quint64(double(Out.EptFlipCount - PrevEptFlips) / Dt);
    }
  }
  std::array<unsigned int, 64> NextStates{};
  for (int I = 0; I < NextCpuCount; ++I)
    NextStates[I] = Out.CpuState[I];

  const bool Changed = !Sampled || !QueryOk || NextCpuCount != CpuCount ||
                       NextActive != ActiveCpuCount ||
                       NextVmx != VmxSupported || NextEpt != EptEnabled ||
                       NextHooks != EptHookCount ||
                       NextExitsSec != VmExitsPerSec ||
                       NextViolSec != EptViolationsPerSec ||
                       NextFlipSec != EptFlipsPerSec ||
                       NextStates != CpuState;
  Sampled = true;
  QueryOk = true;
  CpuCount = NextCpuCount;
  ActiveCpuCount = NextActive;
  VmxSupported = NextVmx;
  EptEnabled = NextEpt;
  EptHookCount = NextHooks;
  VmExitsPerSec = NextExitsSec;
  EptViolationsPerSec = NextViolSec;
  EptFlipsPerSec = NextFlipSec;
  PrevVmExits = Out.VmExitCount;
  PrevEptViolations = Out.EptViolationCount;
  PrevEptFlips = Out.EptFlipCount;
  PrevSampleNs = NowNs;
  CpuState = NextStates;
  return Changed;
}

int VtStatusModule::TickIntervalMs(const QJsonObject &Values) const {
  return std::clamp(ReadInt(Values, "PollSeconds", 2, 1, 30), 1, 30) * 1000;
}

QString VtStatusModule::StatusTag() const {
  if (!QueryOk && !IsPreviewing())
    return TranslateText("Off");
  if (EptEnabled)
    return QStringLiteral("EPT");
  return ActiveCpuCount > 0 ? QStringLiteral("VMX") : TranslateText("Off");
}

void VtStatusModule::DrawContent(ImDrawList *Draw, float Alpha,
                                 const QJsonObject &Values) {
  const QColor Accent = ReadColor(Values, "AccentColor", QColor("#FF77E5FF"));
  const QColor Background =
      ReadColor(Values, "BackgroundColor", QColor("#FF0A1018"));
  const int FontSize = ReadInt(Values, "FontSize", 15, 10, 28);
  const HudCardMetrics Metrics(FontSize, ViewportScale());
  const QSize CardSize = DesignSize(Values);
  const float Width = float(CardSize.width());
  const float Height = float(CardSize.height());
  DrawHudCardFrame(Draw, Width, Height, Background, Accent, Alpha,
                   ReadBool(Values, "Background", true));

  const QColor LabelColor = HudKeyColor(Accent);
  const QColor GoodColor = KHudValMint;
  const QColor WarnColor = KHudValAmber;
  const QColor BadColor = KHudValCoral;
  const QColor NeutralColor = KHudValIce;

  const bool ActiveNow = (QueryOk || IsPreviewing()) && ActiveCpuCount > 0;
  const QString PillText = !ActiveNow
                               ? QStringLiteral("STANDBY")
                               : EptEnabled ? QStringLiteral("VMX+EPT")
                                            : QStringLiteral("VMX ON");
  const QColor PillColor = !ActiveNow ? WarnColor : GoodColor;

  const auto Measure = [this](float Size, const QString &Text) {
    return MeasureText(Size, Text);
  };
  const auto Label = [this](ImDrawList *List, float X, float Y, float Size,
                            unsigned Color, const QString &Text,
                            unsigned OutlineColor = 0,
                            float OutlineRadius = 0.0f,
                            float OutlineSoftness = 1.0f) {
    DrawLabel(List, X, Y, Size, Color, Text, OutlineColor, OutlineRadius,
              OutlineSoftness);
  };

  float Y = DrawHudHeader(Draw, Width, Metrics, Accent, PillColor,
                          QStringLiteral("VT Hypervisor"), PillText,
                          PillColor, Alpha, Measure, Label);

  const float Left = KCardInset + Metrics.PadX;
  const float Right = Width - KCardInset - Metrics.PadX;
  const auto Row = [&](const QString &Key, const QString &Value,
                       const QColor &ValColor) {
    const float RowMid = Y + Metrics.RowHeight * 0.5f;
    DrawShadowLabel(Draw, Left, RowMid - Metrics.LabelSize * 0.5f - 0.5f,
                    Metrics.LabelSize, LabelColor, Alpha, Key, Label);
    const float ValW = MeasureText(Metrics.FontSize, Value);
    DrawShadowLabel(Draw, Right - ValW, RowMid - Metrics.FontSize * 0.5f - 0.5f,
                    Metrics.FontSize, ValColor, Alpha, Value, Label);
    Y += Metrics.RowHeight;
  };

  {
    const float RowMid = Y + Metrics.RowHeight * 0.5f;
    DrawShadowLabel(Draw, Left, RowMid - Metrics.LabelSize * 0.5f - 0.5f,
                    Metrics.LabelSize, LabelColor, Alpha,
                    QStringLiteral("Cores"), Label);
    DrawRightPair(Draw, Right, RowMid - Metrics.FontSize * 0.5f - 0.5f,
                  Metrics.FontSize, QString::number(ActiveCpuCount),
                  ActiveCpuCount > 0 ? GoodColor : WarnColor,
                  QString::number(CpuCount), NeutralColor, LabelColor, Alpha,
                  Measure, Label);
    Y += Metrics.RowHeight;
  }
  Row(QStringLiteral("EPT Hooks"), QString::number(EptHookCount),
      EptHookCount > 0 ? GoodColor : NeutralColor);
  Row(QStringLiteral("VMExit"), FormatCountRate(VmExitsPerSec), WarnColor);
  Row(QStringLiteral("Violations"), FormatCountRate(EptViolationsPerSec),
      EptViolationsPerSec > 0 ? WarnColor : NeutralColor);
  Row(QStringLiteral("EPT Flips"), FormatCountRate(EptFlipsPerSec),
      EptFlipsPerSec > 0 ? GoodColor : NeutralColor);

  if (ReadBool(Values, "ShowCoreGrid", true)) {
    Y += 7.0f;
    const int Count = CpuCount > 0 ? std::min(CpuCount, 64) : 8;
    const int Cols = Count > 16 ? 16 : 8;
    const float Gap = 3.0f;
    const float CellW =
        std::max(6.0f, (Right - Left - Gap * float(Cols - 1)) / float(Cols));
    const float CellH = std::max(6.0f, std::round(8.0f * Metrics.Scale));
    for (int I = 0; I < Count; ++I) {
      const int Col = I % Cols;
      const int RowN = I / Cols;
      const float CX = Left + float(Col) * (CellW + Gap);
      const float CY = Y + float(RowN) * (CellH + Gap);
      const unsigned int St = (I < CpuCount) ? CpuState[I] : VT_CPU_OFF;
      const QColor Fill = St == VT_CPU_ACTIVE ? GoodColor
          : St == VT_CPU_FAILED ? BadColor : QColor("#FF404856");
      Draw->AddRectFilled({CX, CY}, {CX + CellW, CY + CellH},
                          Rgba(Fill, Alpha * (St == VT_CPU_OFF ? 0.35f : 0.85f)),
                          1.5f);
    }
  }
}

// ---------------------------------------------------------------- 流程/网络 HUD

ProcNetHudModule::ProcNetHudModule()
    : VisualOverlayModule(
          QLatin1String(ModuleId), QStringLiteral("Process & Connections"),
          QStringLiteral("Top active processes, live bandwidth and TCP connections.")) {}

QJsonObject ProcNetHudModule::DefaultAppearance() const {
  return QJsonObject{{"Anchor", 8},
                     {"OffsetX", -20},
                     {"OffsetY", -20},
                     {"Opacity", 96},
                     {"Background", true},
                     {"BackgroundColor", "#FF0A1018"},
                     {"AccentColor", "#FF54ACFF"},
                     {"FontSize", 14},
                     {"ShowProcesses", true},
                     {"ShowConnections", true},
                     {"MaxProcesses", 4},
                     {"MaxConnections", 4},
                     {"PollSeconds", 2}};
}

QSize ProcNetHudModule::DesignSize(const QJsonObject &Values) const {
  const HudCardMetrics Metrics(ReadInt(Values, "FontSize", 14, 10, 28),
                               ViewportScale());
  const bool ShowProc = ReadBool(Values, "ShowProcesses", true);
  const bool ShowConn = ReadBool(Values, "ShowConnections", true);
  const int MaxP = ShowProc ? ReadInt(Values, "MaxProcesses", 4, 1, 8) : 0;
  const int MaxC = ShowConn ? ReadInt(Values, "MaxConnections", 4, 1, 8) : 0;
  int Rows = 0;
  if (ShowProc)
    Rows += 1 + MaxP; // 副标题 + 处理行
  if (ShowConn)
    Rows += 1 + MaxC; // 副标题 + 连接行
  const float Extra = (ShowProc && ShowConn) ? 6.0f : 0.0f;
  return QSize(Metrics.TotalWidth(322.0f),
               Metrics.TotalHeight(std::max(1, Rows), Extra));
}

QString ProcNetHudModule::CachedProcessName(DWORD Pid) {
  if (Pid == 0)
    return QStringLiteral("System");
  auto It = ProcessCache.constFind(Pid);
  if (It != ProcessCache.constEnd())
    return It.value();
  if (ProcessCache.size() > 512)
    ProcessCache.clear();
  QString Name = ProcessName(Pid);
  if (Name.endsWith(QStringLiteral(".exe"), Qt::CaseInsensitive))
    Name.chop(4);
  if (Name.isEmpty())
    Name = QStringLiteral("pid:%1").arg(Pid);
  ProcessCache.insert(Pid, Name);
  return Name;
}

bool ProcNetHudModule::Tick(qint64 NowNs, const QJsonObject &Values) {
  const bool ShowProc = ReadBool(Values, "ShowProcesses", true);
  const bool ShowConn = ReadBool(Values, "ShowConnections", true);
  const int MaxP = ReadInt(Values, "MaxProcesses", 4, 1, 8);
  const int MaxC = ReadInt(Values, "MaxConnections", 4, 1, 8);

  // 通过 GetIfTable2 的实时接口吞吐量。
  MIB_IF_TABLE2 *IfTable = nullptr;
  if (GetIfTable2(&IfTable) == NO_ERROR && IfTable) {
    quint64 InSum = 0;
    quint64 OutSum = 0;
    for (ULONG I = 0; I < IfTable->NumEntries; ++I) {
      const MIB_IF_ROW2 &Row = IfTable->Table[I];
      if (Row.OperStatus != IfOperStatusUp ||
          Row.Type == IF_TYPE_SOFTWARE_LOOPBACK ||
          Row.Type == IF_TYPE_TUNNEL)
        continue;
      if (!Row.InterfaceAndOperStatusFlags.HardwareInterface)
        continue;
      InSum += Row.InOctets;
      OutSum += Row.OutOctets;
    }
    FreeMibTable(IfTable);
    if (PrevNetNs > 0 && NowNs > PrevNetNs) {
      const double Dt = double(NowNs - PrevNetNs) / 1'000'000'000.0;
      if (Dt >= 0.05) {
        DownBps = InSum >= PrevInBytes ? double(InSum - PrevInBytes) / Dt : 0.0;
        UpBps = OutSum >= PrevOutBytes ? double(OutSum - PrevOutBytes) / Dt : 0.0;
      }
    }
    PrevInBytes = InSum;
    PrevOutBytes = OutSum;
    PrevNetNs = NowNs;
  }

  // 最活跃进程为 CPU%，然后为 WorkingSet RAM。
  if (ShowProc) {
    QHash<DWORD, quint64> NextTimes;
    QList<ProcEntry> Candidates;
    SYSTEM_INFO SysInfo{};
    GetSystemInfo(&SysInfo);
    const double CpuDiv =
        double(std::max<DWORD>(1, SysInfo.dwNumberOfProcessors));
    const double Elapsed100Ns =
        (PrevProcNs > 0 && NowNs > PrevProcNs)
            ? double(NowNs - PrevProcNs) / 100.0
            : 0.0;

    const HANDLE Snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (Snap != INVALID_HANDLE_VALUE) {
      PROCESSENTRY32W Pe{};
      Pe.dwSize = sizeof(Pe);
      if (Process32FirstW(Snap, &Pe)) {
        do {
          if (Pe.th32ProcessID == 0 || Pe.th32ProcessID == 4)
            continue;
          const HANDLE Proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,
                                          FALSE, Pe.th32ProcessID);
          if (!Proc)
            continue;
          FILETIME Create{}, Exit{}, Kernel{}, User{};
          float CpuPct = 0.0f;
          if (GetProcessTimes(Proc, &Create, &Exit, &Kernel, &User)) {
            const quint64 Total =
                ((quint64(Kernel.dwHighDateTime) << 32) | Kernel.dwLowDateTime) +
                ((quint64(User.dwHighDateTime) << 32) | User.dwLowDateTime);
            NextTimes.insert(Pe.th32ProcessID, Total);
            auto PrevIt = PrevProcTime.constFind(Pe.th32ProcessID);
            if (PrevIt != PrevProcTime.constEnd() && Elapsed100Ns > 1000.0 &&
                Total >= PrevIt.value()) {
              CpuPct = float(std::clamp(
                  (double(Total - PrevIt.value()) / (Elapsed100Ns * CpuDiv)) *
                      100.0,
                  0.0, 100.0));
            }
          }
          PROCESS_MEMORY_COUNTERS Mem{};
          Mem.cb = sizeof(Mem);
          double MemMb = 0.0;
          if (K32GetProcessMemoryInfo(Proc, &Mem, sizeof(Mem)))
            MemMb = double(Mem.WorkingSetSize) / (1024.0 * 1024.0);
          CloseHandle(Proc);

          QString Name = QString::fromWCharArray(Pe.szExeFile);
          if (Name.endsWith(QStringLiteral(".exe"), Qt::CaseInsensitive))
            Name.chop(4);
          Candidates.append({Pe.th32ProcessID, std::move(Name), CpuPct, MemMb});
        } while (Process32NextW(Snap, &Pe));
      }
      CloseHandle(Snap);
    }
    PrevProcTime = std::move(NextTimes);
    PrevProcNs = NowNs;

    std::sort(Candidates.begin(), Candidates.end(),
              [](const ProcEntry &A, const ProcEntry &B) {
                if (std::abs(A.CpuPct - B.CpuPct) > 0.25f)
                  return A.CpuPct > B.CpuPct;
                return A.MemMb > B.MemMb;
              });
    if (Candidates.size() > MaxP)
      Candidates.resize(MaxP);
    TopProcs = std::move(Candidates);
  } else {
    TopProcs.clear();
  }

  // 通过 GetExtendedTcpTable 的顶级活动 IPv4 TCP 连接。
  if (ShowConn) {
    QList<ConnEntry> Conns;
    ULONG Size = 0;
    GetExtendedTcpTable(nullptr, &Size, FALSE, AF_INET,
                        TCP_TABLE_OWNER_PID_ALL, 0);
    if (Size > 0) {
      std::vector<BYTE> Buf(Size, 0);
      if (GetExtendedTcpTable(Buf.data(), &Size, FALSE, AF_INET,
                              TCP_TABLE_OWNER_PID_ALL, 0) == NO_ERROR) {
        const auto *Table =
            reinterpret_cast<const MIB_TCPTABLE_OWNER_PID *>(Buf.data());
        TotalConnections = 0;
        for (DWORD I = 0; I < Table->dwNumEntries; ++I) {
          const auto &Row = Table->table[I];
          if (Row.dwState == MIB_TCP_STATE_LISTEN)
            continue;
          if (Row.dwRemoteAddr == 0 || Row.dwRemoteAddr == 0x0100007Fu)
            continue;
          ++TotalConnections;
          if (Conns.size() >= MaxC * 2)
            continue;
          IN_ADDR Addr{};
          Addr.S_un.S_addr = Row.dwRemoteAddr;
          char IpBuf[64]{};
          inet_ntop(AF_INET, &Addr, IpBuf, sizeof(IpBuf));
          const unsigned short Port = ntohs(static_cast<u_short>(Row.dwRemotePort));
          Conns.append({CachedProcessName(Row.dwOwningPid),
                        QStringLiteral("%1:%2").arg(QLatin1String(IpBuf)).arg(Port),
                        TcpStateLabel(Row.dwState),
                        Row.dwState == MIB_TCP_STATE_ESTAB});
        }
      }
    }
    std::stable_sort(Conns.begin(), Conns.end(),
                     [](const ConnEntry &A, const ConnEntry &B) {
                       return A.Established && !B.Established;
                     });
    if (Conns.size() > MaxC)
      Conns.resize(MaxC);
    TopConns = std::move(Conns);
  } else {
    TopConns.clear();
    TotalConnections = 0;
  }
  return true;
}

int ProcNetHudModule::TickIntervalMs(const QJsonObject &Values) const {
  return std::clamp(ReadInt(Values, "PollSeconds", 2, 1, 30), 1, 30) * 1000;
}

QString ProcNetHudModule::StatusTag() const {
  return QStringLiteral("%1").arg(FormatCompactRate(DownBps));
}

void ProcNetHudModule::DrawContent(ImDrawList *Draw, float Alpha,
                                   const QJsonObject &Values) {
  const QColor Accent = ReadColor(Values, "AccentColor", QColor("#FF54ACFF"));
  const QColor Background =
      ReadColor(Values, "BackgroundColor", QColor("#FF0A1018"));
  const int FontSize = ReadInt(Values, "FontSize", 14, 10, 28);
  const HudCardMetrics Metrics(FontSize, ViewportScale());
  const QSize CardSize = DesignSize(Values);
  const float Width = float(CardSize.width());
  const float Height = float(CardSize.height());
  DrawHudCardFrame(Draw, Width, Height, Background, Accent, Alpha,
                   ReadBool(Values, "Background", true));

  const QColor LabelColor = HudKeyColor(Accent);
  const QColor GoodColor = KHudValMint;
  const QColor WarnColor = KHudValAmber;
  const QColor BadColor = KHudValCoral;
  const QColor TextColor = KHudValIce;

  const QString RatePill = QStringLiteral("%1 / %2")
                               .arg(FormatCompactRate(DownBps),
                                    FormatCompactRate(UpBps));
  const auto Measure = [this](float Size, const QString &Text) {
    return MeasureText(Size, Text);
  };
  const auto Label = [this](ImDrawList *List, float X, float Y, float Size,
                            unsigned Color, const QString &Text,
                            unsigned OutlineColor = 0,
                            float OutlineRadius = 0.0f,
                            float OutlineSoftness = 1.0f) {
    DrawLabel(List, X, Y, Size, Color, Text, OutlineColor, OutlineRadius,
              OutlineSoftness);
  };

  float Y = DrawHudHeader(Draw, Width, Metrics, Accent, GoodColor,
                          QStringLiteral("Monitor Net"), RatePill, GoodColor,
                          Alpha, Measure, Label);

  const float Left = KCardInset + Metrics.PadX;
  const float Right = Width - KCardInset - Metrics.PadX;
  const float TotalW = std::max(60.0f, Right - Left);
  const bool ShowProc = ReadBool(Values, "ShowProcesses", true);
  const bool ShowConn = ReadBool(Values, "ShowConnections", true);

  if (ShowProc) {
    const float SubMid = Y + Metrics.RowHeight * 0.5f;
    DrawShadowLabel(Draw, Left, SubMid - Metrics.PillSize * 0.5f - 0.5f,
                    Metrics.PillSize, KHudTitleGold, Alpha * 0.92f,
                    QStringLiteral("Processes"), Label);
    const QString ColHdr = QStringLiteral("CPU / MEM");
    DrawShadowLabel(Draw, Right - MeasureText(Metrics.PillSize, ColHdr),
                    SubMid - Metrics.PillSize * 0.5f - 0.5f, Metrics.PillSize,
                    KHudMuted, Alpha * 0.85f, ColHdr, Label);
    Y += Metrics.RowHeight;

    const int MaxP = ReadInt(Values, "MaxProcesses", 4, 1, 8);
    for (int I = 0; I < MaxP; ++I) {
      if (I >= TopProcs.size()) {
        Y += Metrics.RowHeight;
        continue;
      }
      const auto &Item = TopProcs[I];
      const float Mid = Y + Metrics.RowHeight * 0.5f;
      const QString CpuStr = QStringLiteral("%1%").arg(Item.CpuPct, 0, 'f', 1);
      const QString MemStr = QStringLiteral("%1M").arg(int(std::lround(Item.MemMb)));
      const float PairW = MeasureText(Metrics.LabelSize, CpuStr + QStringLiteral(" / ") + MemStr);
      const QColor CpuColor = Item.CpuPct >= 35.0f ? BadColor
          : Item.CpuPct >= 12.0f ? WarnColor : GoodColor;
      DrawShadowLabel(Draw, Left, Mid - Metrics.LabelSize * 0.5f - 0.5f,
                      Metrics.LabelSize, LabelColor, Alpha,
                      Elide(Measure, Item.Name, Metrics.LabelSize,
                            std::max(36.0f, TotalW - PairW - 10.0f)),
                      Label);
      DrawRightPair(Draw, Right, Mid - Metrics.LabelSize * 0.5f - 0.5f,
                    Metrics.LabelSize, CpuStr, CpuColor, MemStr, WarnColor,
                    LabelColor, Alpha, Measure, Label);
      Y += Metrics.RowHeight;
    }
  }

  if (ShowProc && ShowConn) {
    Y += 6.0f;
  }

  if (ShowConn) {
    const float SubMid = Y + Metrics.RowHeight * 0.5f;
    DrawShadowLabel(Draw, Left, SubMid - Metrics.PillSize * 0.5f - 0.5f,
                    Metrics.PillSize, KHudTitleGold, Alpha * 0.92f,
                    QStringLiteral("Connections"), Label);
    const QString CountHdr = QStringLiteral("%1 active").arg(TotalConnections);
    DrawShadowLabel(Draw, Right - MeasureText(Metrics.PillSize, CountHdr),
                    SubMid - Metrics.PillSize * 0.5f - 0.5f, Metrics.PillSize,
                    KHudMuted, Alpha * 0.85f, CountHdr, Label);
    Y += Metrics.RowHeight;

    const int MaxC = ReadInt(Values, "MaxConnections", 4, 1, 8);
    if (TopConns.isEmpty()) {
      const float Mid = Y + Metrics.RowHeight * 0.5f;
      DrawShadowLabel(Draw, Left, Mid - Metrics.LabelSize * 0.5f - 0.5f,
                      Metrics.LabelSize, KHudMuted, Alpha * 0.85f,
                      QStringLiteral("No external TCP connections"), Label);
    } else {
      for (int I = 0; I < std::min(MaxC, int(TopConns.size())); ++I) {
        const auto &Conn = TopConns[I];
        const float Mid = Y + Metrics.RowHeight * 0.5f;
        const float RemoteW = MeasureText(Metrics.LabelSize, Conn.Remote);
        const float NameW = std::max(36.0f, TotalW - RemoteW - 10.0f);
        DrawShadowLabel(Draw, Left, Mid - Metrics.LabelSize * 0.5f - 0.5f,
                        Metrics.LabelSize, LabelColor, Alpha,
                        Elide(Measure, Conn.Process, Metrics.LabelSize, NameW),
                        Label);
        DrawShadowLabel(Draw, Right - RemoteW,
                        Mid - Metrics.LabelSize * 0.5f - 0.5f,
                        Metrics.LabelSize,
                        Conn.Established ? GoodColor : TextColor, Alpha,
                        Conn.Remote, Label);
        Y += Metrics.RowHeight;
      }
    }
  }
}

// ---------------------------------------------------------------- 光标/像素探头

CursorProbeModule::CursorProbeModule()
    : VisualOverlayModule(
          QLatin1String(ModuleId), QStringLiteral("Cursor & Pixel Probe"),
          QStringLiteral("Center tactical crosshair and real-time cursor pixel/window probe.")) {
  ProbeTimer.setTimerType(Qt::PreciseTimer);
  ProbeTimer.setInterval(16);
  connect(&ProbeTimer, &QTimer::timeout, this, [this] { OnProbeTick(); });
}

CursorProbeModule::~CursorProbeModule() {
  ProbeTimer.stop();
}

bool CursorProbeModule::event(QEvent *Event) {
  const QEvent::Type Type = Event->type();
  const bool Result = VisualOverlayModule::event(Event);
  if (Type == QEvent::Show || Type == QEvent::Hide)
    SyncProbeTimer();
  return Result;
}

void CursorProbeModule::SyncProbeTimer() {
  const bool Active = isVisible() && (IsEnabled() || IsPreviewing());
  if (Active) {
    if (!ProbeTimer.isActive())
      ProbeTimer.start(16);
  } else {
    if (ProbeTimer.isActive())
      ProbeTimer.stop();
    ProcessCache.clear();
  }
}

void CursorProbeModule::OnProbeTick() {
  if (!isVisible() || (!IsEnabled() && !IsPreviewing())) {
    ProbeTimer.stop();
    return;
  }
  if (Tick(0, Appearance()))
    RefreshRenderer();
}

QString CursorProbeModule::CachedProcessName(DWORD Pid) {
  if (Pid == 0)
    return {};
  auto It = ProcessCache.constFind(Pid);
  if (It != ProcessCache.constEnd())
    return It.value();
  if (ProcessCache.size() > 256)
    ProcessCache.clear();
  QString Name = ProcessName(Pid);
  if (Name.endsWith(QStringLiteral(".exe"), Qt::CaseInsensitive))
    Name.chop(4);
  ProcessCache.insert(Pid, Name);
  return Name;
}

QJsonObject CursorProbeModule::DefaultAppearance() const {
  return QJsonObject{{"Opacity", 100},
                     {"Background", true},
                     {"BackgroundColor", "#FF0B0F17"},
                     {"AccentColor", "#FF54ACFF"},
                     {"Color", "#FF5CE6B8"},
                     {"FontSize", 14},
                     {"ShowCrosshair", true},
                     {"ShowProbe", true},
                     {"CrosshairSize", 8},
                     {"CrosshairGap", 4},
                     {"CrosshairThickness", 2}};
}

QSize CursorProbeModule::DesignSize(const QJsonObject &Values) const {
  Q_UNUSED(Values);
  QScreen *Screen = QGuiApplication::primaryScreen();
  if (!Screen)
    return QSize(1, 1);
  return Screen->availableGeometry().size();
}

void CursorProbeModule::PositionSelf(const QRect &Available,
                                     const QJsonObject &Values) {
  Q_UNUSED(Values);
  QScreen *OverlayScreen =
      screen() ? screen() : QGuiApplication::primaryScreen();
  Desktop = ResolveOverlaySpace(OverlayScreen, Available).Desktop;
  const QSize Target = Available.size().expandedTo({1, 1});
  if (size() != Target)
    resize(Target);
  if (position() != Available.topLeft())
    setPosition(Available.topLeft());
}

bool CursorProbeModule::Tick(qint64 NowNs, const QJsonObject &Values) {
  Q_UNUSED(NowNs);
  if (!ReadBool(Values, "ShowProbe", true)) {
    const bool Changed = HasCursor;
    HasCursor = false;
    return Changed;
  }
  POINT Pt{};
  if (!GetCursorPos(&Pt))
    return false;
  const QPoint NextPhys(Pt.x, Pt.y);
  QScreen *OverlayScreen =
      screen() ? screen() : QGuiApplication::primaryScreen();
  const QRect Available =
      OverlayScreen ? OverlayScreen->availableGeometry() : QRect();
  const OverlaySpace Space = ResolveOverlaySpace(OverlayScreen, Available);
  const qreal Dpr = Space.Dpr > 0.0 ? Space.Dpr : 1.0;
  const QRect Mapped =
      PhysicalToOverlay(QRect(NextPhys, QSize(1, 1)), nullptr, Space);
  const QPoint NextLogical(
      int(std::lround((Mapped.left() - Space.Desktop.left()) / Dpr)),
      int(std::lround((Mapped.top() - Space.Desktop.top()) / Dpr)));

  QColor NextColor = PixelColor;
  if (HDC Dc = GetDC(nullptr)) {
    const COLORREF Cr = GetPixel(Dc, Pt.x, Pt.y);
    ReleaseDC(nullptr, Dc);
    if (Cr != CLR_INVALID)
      NextColor = QColor(GetRValue(Cr), GetGValue(Cr), GetBValue(Cr), 255);
  }

  HWND Handle = WindowFromPoint(Pt);
  if (Handle)
    Handle = GetAncestor(Handle, GA_ROOT);
  DWORD NextPid = 0;
  QString NextProc;
  QString NextClass;
  if (Handle && IsWindow(Handle) && !IsOwnProcessWindow(Handle)) {
    GetWindowThreadProcessId(Handle, &NextPid);
    NextProc = CachedProcessName(NextPid);
    NextClass = WindowClass(Handle);
  }

  const bool Changed = !HasCursor || NextPhys != CursorPhysical ||
                       NextLogical != CursorLogical ||
                       NextColor != PixelColor || NextPid != UnderPid ||
                       NextProc != UnderProcess || NextClass != UnderClass;
  HasCursor = true;
  CursorPhysical = NextPhys;
  CursorLogical = NextLogical;
  PixelColor = NextColor;
  UnderPid = NextPid;
  UnderProcess = NextProc;
  UnderClass = NextClass;
  return Changed;
}

int CursorProbeModule::TickIntervalMs(const QJsonObject &Values) const {
  Q_UNUSED(Values);
  return 33;
}

QString CursorProbeModule::StatusTag() const {
  return HasCursor ? PixelColor.name(QColor::HexRgb).toUpper()
                   : QStringLiteral("ARMED");
}

void CursorProbeModule::DrawContent(ImDrawList *Draw, float Alpha,
                                    const QJsonObject &Values) {
  const float SurfaceW = float(std::max(1, size().width()));
  const float SurfaceH = float(std::max(1, size().height()));
  const QColor CrossColor = ReadColor(Values, "Color", QColor("#FF5CE6B8"));
  const QColor Accent = ReadColor(Values, "AccentColor", QColor("#FF54ACFF"));
  const QColor Background =
      ReadColor(Values, "BackgroundColor", QColor("#FF0B0F17"));
  const float VScale = ViewportScale();
  const float FontSize = std::clamp(
      float(ReadInt(Values, "FontSize", 14, 10, 28)) * VScale, 10.0f, 32.0f);

  if (ReadBool(Values, "ShowCrosshair", true)) {
    const float Cx = std::round(SurfaceW * 0.5f);
    const float Cy = std::round(SurfaceH * 0.5f);
    const float Size =
        std::max(3.0f, float(ReadInt(Values, "CrosshairSize", 8, 3, 28)) * VScale);
    const float Gap =
        std::max(0.0f, float(ReadInt(Values, "CrosshairGap", 4, 0, 16)) * VScale);
    const float Thick = std::max(
        1.0f, float(ReadInt(Values, "CrosshairThickness", 2, 1, 5)) * VScale);
    DrawEspSegment(Draw, {Cx - Gap - Size, Cy}, {Cx - Gap, Cy}, CrossColor,
                   Alpha, Thick, false);
    DrawEspSegment(Draw, {Cx + Gap, Cy}, {Cx + Gap + Size, Cy}, CrossColor,
                   Alpha, Thick, false);
    DrawEspSegment(Draw, {Cx, Cy - Gap - Size}, {Cx, Cy - Gap}, CrossColor,
                   Alpha, Thick, false);
    DrawEspSegment(Draw, {Cx, Cy + Gap}, {Cx, Cy + Gap + Size}, CrossColor,
                   Alpha, Thick, false);
    Draw->AddCircleFilled({Cx, Cy}, 2.2f,
                          Rgba(QColor("#FF020408"), Alpha * 0.90f));
    Draw->AddCircleFilled({Cx, Cy}, 1.2f, Rgba(CrossColor, Alpha));
  }

  if (!ReadBool(Values, "ShowProbe", true) || !HasCursor)
    return;

  const auto Measure = [this](float Size, const QString &Value) {
    return MeasureText(Size, Value);
  };
  const auto Label = [this](ImDrawList *List, float X, float Y, float Size,
                            unsigned Color, const QString &Text,
                            unsigned OutlineColor = 0,
                            float OutlineRadius = 0.0f,
                            float OutlineSoftness = 1.0f) {
    DrawLabel(List, X, Y, Size, Color, Text, OutlineColor, OutlineRadius,
              OutlineSoftness);
  };

  const float Scale = std::max(0.72f, FontSize / 12.0f);
  const float CardW = std::round(196.0f * Scale);
  const float RowH = std::max(15.0f, std::round(FontSize * 1.38f));
  const float CardH = std::round(14.0f + RowH * 3.0f);
  float X = float(CursorLogical.x()) + 18.0f;
  float Y = float(CursorLogical.y()) + 18.0f;
  if (X + CardW + 4.0f > SurfaceW)
    X = float(CursorLogical.x()) - CardW - 14.0f;
  if (Y + CardH + 4.0f > SurfaceH)
    Y = float(CursorLogical.y()) - CardH - 14.0f;
  X = std::clamp(X, 4.0f, std::max(4.0f, SurfaceW - CardW - 4.0f));
  Y = std::clamp(Y, 4.0f, std::max(4.0f, SurfaceH - CardH - 4.0f));

  if (ReadBool(Values, "Background", true)) {
    Draw->AddRectFilled({X - 1.5f, Y - 1.0f}, {X + CardW + 1.5f, Y + CardH + 2.0f},
                        Rgba(QColor("#FF000000"), Alpha * 0.06f), 9.0f);
    Draw->AddRectFilled({X, Y}, {X + CardW, Y + CardH},
                        Rgba(Background, Alpha * 0.16f), 8.0f);
  }

  const float PadX = 8.0f;
  const float Swatch = std::max(12.0f, FontSize);
  const float Row1Y = Y + 7.0f;
  Draw->AddRectFilled({X + PadX, Row1Y + 1.0f},
                      {X + PadX + Swatch, Row1Y + 1.0f + Swatch},
                      Rgba(PixelColor, Alpha), 2.0f);
  Draw->AddRect({X + PadX, Row1Y + 1.0f},
                {X + PadX + Swatch, Row1Y + 1.0f + Swatch},
                Rgba(QColor("#FF000000"), Alpha * 0.75f), 2.0f, 0, 1.0f);
  const QString HexText = PixelColor.name(QColor::HexRgb).toUpper();
  const QString RgbText = QStringLiteral("%1,%2,%3")
                              .arg(PixelColor.red())
                              .arg(PixelColor.green())
                              .arg(PixelColor.blue());
  DrawShadowLabel(Draw, X + PadX + Swatch + 7.0f, Row1Y, FontSize,
                  KHudTitleGold, Alpha, HexText, Label);
  const float RgbW = MeasureText(FontSize - 1.0f, RgbText);
  DrawShadowLabel(Draw, X + CardW - PadX - RgbW, Row1Y + 0.5f, FontSize - 1.0f,
                  KHudValAmber, Alpha, RgbText, Label);

  const float Row2Y = Row1Y + RowH;
  const QColor KeyCol = HudKeyColor(Accent);
  DrawShadowLabel(Draw, X + PadX, Row2Y, FontSize - 0.5f, KeyCol, Alpha,
                  QStringLiteral("XY"), Label);
  DrawRightPair(Draw, X + CardW - PadX, Row2Y, FontSize - 0.5f,
                QString::number(CursorPhysical.x()), KHudValMint,
                QString::number(CursorPhysical.y()), KHudValMint, KeyCol,
                Alpha, Measure, Label);

  const float Row3Y = Row2Y + RowH;
  const QString TargetText = !UnderProcess.isEmpty()
                                 ? QStringLiteral("%1 (%2)").arg(UnderProcess, UnderClass)
                                 : QStringLiteral("Desktop");
  DrawShadowLabel(Draw, X + PadX, Row3Y, FontSize - 0.5f, KHudValIce,
                  Alpha, Elide(Measure, TargetText, FontSize - 0.5f, CardW - 2.0f * PadX),
                  Label);
}

// ---------------------------------------------------------------- keystrokes HUD

KeystrokesModule::KeystrokesModule()
    : VisualOverlayModule(
          QLatin1String(ModuleId), QStringLiteral("Keystrokes"),
          QStringLiteral("Real-time WASD, Space and LMB/RMB CPS input visualizer.")) {
  InputTimer.setTimerType(Qt::PreciseTimer);
  InputTimer.setInterval(16);
  connect(&InputTimer, &QTimer::timeout, this, [this] { OnInputTick(); });
}

KeystrokesModule::~KeystrokesModule() {
  InputTimer.stop();
}

bool KeystrokesModule::event(QEvent *Event) {
  const QEvent::Type Type = Event->type();
  const bool Result = VisualOverlayModule::event(Event);
  if (Type == QEvent::Show || Type == QEvent::Hide)
    SyncInputTimer();
  return Result;
}

void KeystrokesModule::SyncInputTimer() {
  const bool Active = isVisible() && (IsEnabled() || IsPreviewing());
  if (Active) {
    if (!InputTimer.isActive()) {
      InputClock.restart();
      InputTimer.start(16);
    }
  } else if (InputTimer.isActive()) {
    InputTimer.stop();
  }
}

void KeystrokesModule::OnInputTick() {
  if (!isVisible() || (!IsEnabled() && !IsPreviewing())) {
    InputTimer.stop();
    return;
  }
  if (Tick(0, Appearance()))
    RefreshRenderer();
}

QJsonObject KeystrokesModule::DefaultAppearance() const {
  return QJsonObject{{"Anchor", 6},
                     {"OffsetX", 24},
                     {"OffsetY", -24},
                     {"Opacity", 96},
                     {"Background", true},
                     {"BackgroundColor", "#FF0A1018"},
                     {"AccentColor", "#FFE6489A"},
                     {"FontSize", 14},
                     {"ShowSpace", true},
                     {"ShowMouse", true},
                     {"ShowCps", true}};
}

QSize KeystrokesModule::DesignSize(const QJsonObject &Values) const {
  const float FontSize = std::clamp(
      float(ReadInt(Values, "FontSize", 14, 10, 28)) * ViewportScale(),
      10.0f, 34.0f);
  const float Scale = std::max(0.72f, FontSize / 13.0f);
  const float KeySz = std::round(46.0f * Scale);
  const float Gap = std::round(8.0f * Scale);
  const float BarH = std::round(28.0f * Scale);
  const float MouseH = std::round(40.0f * Scale);
  const bool ShowMouse = ReadBool(Values, "ShowMouse", true);
  const bool ShowSpace = ReadBool(Values, "ShowSpace", true);

  const float TotalW = KeySz * 3.0f + Gap * 2.0f + 8.0f;
  float TotalH = KeySz * 2.0f + Gap + 8.0f;
  if (ShowSpace)
    TotalH += Gap + BarH;
  TotalH += Gap + BarH; // Shift bar
  if (ShowMouse)
    TotalH += Gap + MouseH;
  return QSize(int(std::ceil(TotalW)), int(std::ceil(TotalH)));
}

bool KeystrokesModule::Tick(qint64 NowNs, const QJsonObject &Values) {
  Q_UNUSED(NowNs);
  Q_UNUSED(Values);
  const qint64 ElapsedMs = InputClock.isValid() ? InputClock.restart() : 16;
  const float Dt = std::clamp(float(ElapsedMs) / 1000.0f, 0.004f, 0.1f);
  const qint64 NowMs = QDateTime::currentMSecsSinceEpoch();

  bool Changed = false;
  const auto UpdateKey = [&](KeyState &State, int Vk,
                             std::deque<qint64> *Clicks = nullptr) {
    const bool Down = (GetAsyncKeyState(Vk) & 0x8000) != 0;
    if (Clicks && Down && !State.Down)
      Clicks->push_back(NowMs);
    if (State.Down != Down) {
      State.Down = Down;
      Changed = true;
    }
    const float Target = Down ? 1.0f : 0.0f;
    const float Rate = Down ? 32.0f : 16.0f;
    const float NextGlow = State.Glow + (Target - State.Glow) * std::min(1.0f, Dt * Rate);
    const float Clamped = std::abs(NextGlow - Target) < 0.01f ? Target : NextGlow;
    if (std::abs(Clamped - State.Glow) > 0.002f) {
      State.Glow = Clamped;
      Changed = true;
    }
  };

  UpdateKey(KeyW, 'W');
  UpdateKey(KeyA, 'A');
  UpdateKey(KeyS, 'S');
  UpdateKey(KeyD, 'D');
  UpdateKey(KeySpace, VK_SPACE);
  UpdateKey(KeyShift, VK_SHIFT);
  UpdateKey(KeyLmb, VK_LBUTTON, &LmbClicks);
  UpdateKey(KeyRmb, VK_RBUTTON, &RmbClicks);

  while (!LmbClicks.empty() && NowMs - LmbClicks.front() > 1000)
    LmbClicks.pop_front();
  while (!RmbClicks.empty() && NowMs - RmbClicks.front() > 1000)
    RmbClicks.pop_front();
  const int NextLmb = int(LmbClicks.size());
  const int NextRmb = int(RmbClicks.size());
  if (NextLmb != LmbCps || NextRmb != RmbCps) {
    LmbCps = NextLmb;
    RmbCps = NextRmb;
    Changed = true;
  }
  return Changed;
}

int KeystrokesModule::TickIntervalMs(const QJsonObject &Values) const {
  Q_UNUSED(Values);
  return 33;
}

QString KeystrokesModule::StatusTag() const {
  return QStringLiteral("%1 CPS").arg(LmbCps + RmbCps);
}

void KeystrokesModule::DrawContent(ImDrawList *Draw, float Alpha,
                                   const QJsonObject &Values) {
  const QColor Accent = ReadColor(Values, "AccentColor", QColor("#FFE6489A"));
  const QColor Background =
      ReadColor(Values, "BackgroundColor", QColor("#FF0A1018"));
  const float FontSize = std::clamp(
      float(ReadInt(Values, "FontSize", 14, 10, 28)) * ViewportScale(),
      10.0f, 34.0f);
  const float Scale = std::max(0.72f, FontSize / 13.0f);
  const bool ShowBg = ReadBool(Values, "Background", true);
  const bool ShowMouse = ReadBool(Values, "ShowMouse", true);
  const bool ShowSpace = ReadBool(Values, "ShowSpace", true);
  const bool ShowCps = ReadBool(Values, "ShowCps", true);

  const float KeySz = std::round(46.0f * Scale);
  const float Gap = std::round(8.0f * Scale);
  const float BarH = std::round(28.0f * Scale);
  const float MouseH = std::round(40.0f * Scale);
  const float OriginX = 4.0f;
  const float OriginY = 4.0f;
  const float TotalW = KeySz * 3.0f + Gap * 2.0f;
  const float KeyFont = std::round(FontSize * 1.45f);
  const float BarFont = std::round(FontSize * 1.25f);
  const float MouseFont = std::round(FontSize * 1.15f);
  const float CpsFont = std::max(11.0f, std::round(FontSize * 0.84f));

  const auto Label = [this](ImDrawList *List, float X, float Y, float Size,
                            unsigned Color, const QString &Text,
                            unsigned OutlineColor = 0,
                            float OutlineRadius = 0.0f,
                            float OutlineSoftness = 1.0f) {
    DrawLabel(List, X, Y, Size, Color, Text, OutlineColor, OutlineRadius,
              OutlineSoftness);
  };

  // 清晰线框键帽：透明未压制，带有 1px 强调轮廓，
  // 固体亮白色填充，按下时带有深色木炭标签。
  const auto DrawCap = [&](float X, float Y, float W, float H,
                           const QString &Main, const QString &Sub,
                           float MainSize, const KeyState &State,
                           bool IsDashBar = false) {
    const float Pressed = State.Glow;
    if (ShowBg && Pressed < 0.99f) {
      Draw->AddRectFilled({X, Y}, {X + W, Y + H},
                          Rgba(Background, Alpha * 0.08f * (1.0f - Pressed)),
                          0.0f);
    }
    if (Pressed > 0.01f) {
      Draw->AddRectFilled({X, Y}, {X + W, Y + H},
                          Rgba(QColor("#FFFFFFFF"), Alpha * 0.96f * Pressed),
                          0.0f);
    }
    // 尖锐的 1px 重音边框（始终清晰，0px 角半径）。
    Draw->AddRect({X, Y}, {X + W, Y + H}, Rgba(Accent, Alpha * 0.95f), 0.0f, 0,
                  1.0f);

    const QColor DarkText("#FF2B3038");
    const QColor MainFg = MixColor(Accent, DarkText, Pressed);
    const QColor SubFg = MixColor(QColor("#FFF2F6FC"), DarkText, Pressed);

    if (IsDashBar) {
      const float DashW = std::max(16.0f, W * 0.18f);
      const float MidX = X + W * 0.5f;
      const float MidY = Y + H * 0.5f;
      if (Pressed < 0.5f) {
        Draw->AddLine({MidX - DashW * 0.5f, MidY + 1.0f},
                      {MidX + DashW * 0.5f, MidY + 1.0f},
                      Rgba(QColor("#FF000000"), Alpha * 0.70f * (1.0f - Pressed)),
                      2.0f);
      }
      Draw->AddLine({MidX - DashW * 0.5f, MidY},
                    {MidX + DashW * 0.5f, MidY},
                    Rgba(MainFg, Alpha), 2.0f);
      return;
    }

    const auto DrawKeyText = [&](float TX, float TY, float Size,
                                 const QColor &Color, const QString &Text) {
      if (Pressed < 0.45f) {
        DrawShadowLabel(Draw, TX, TY, Size, Color, Alpha, Text, Label);
      } else {
        Label(Draw, TX, TY, Size, Rgba(Color, Alpha), Text);
      }
    };

    if (Sub.isEmpty()) {
      const float TextW = MeasureText(MainSize, Main);
      DrawKeyText(X + (W - TextW) * 0.5f, Y + (H - MainSize) * 0.5f - 0.5f,
                  MainSize, MainFg, Main);
    } else {
      const float MainW = MeasureText(MainSize, Main);
      const float SubW = MeasureText(CpsFont, Sub);
      const float StackH = MainSize + CpsFont + 2.0f;
      const float Top = Y + (H - StackH) * 0.5f;
      DrawKeyText(X + (W - MainW) * 0.5f, Top - 0.5f, MainSize, MainFg, Main);
      DrawKeyText(X + (W - SubW) * 0.5f, Top + MainSize + 1.5f, CpsFont, SubFg,
                  Sub);
    }
  };

  // Row 1: W
  DrawCap(OriginX + KeySz + Gap, OriginY, KeySz, KeySz, QStringLiteral("W"), {},
          KeyFont, KeyW);
  // Row 2: A S D
  const float Row2Y = OriginY + KeySz + Gap;
  DrawCap(OriginX, Row2Y, KeySz, KeySz, QStringLiteral("A"), {}, KeyFont, KeyA);
  DrawCap(OriginX + KeySz + Gap, Row2Y, KeySz, KeySz, QStringLiteral("S"), {},
          KeyFont, KeyS);
  DrawCap(OriginX + (KeySz + Gap) * 2.0f, Row2Y, KeySz, KeySz,
          QStringLiteral("D"), {}, KeyFont, KeyD);

  float CurY = Row2Y + KeySz;
  // 第 3 行：带有居中破折号的空格键
  if (ShowSpace) {
    CurY += Gap;
    DrawCap(OriginX, CurY, TotalW, BarH, {}, {}, BarFont, KeySpace, true);
    CurY += BarH;
  }
  // 第 4 行：换档杆
  CurY += Gap;
  DrawCap(OriginX, CurY, TotalW, BarH, QStringLiteral("Shift"), {}, BarFont,
          KeyShift);
  CurY += BarH;
  // 第 5 行：LMB / RMB 带 CPS
  if (ShowMouse) {
    CurY += Gap;
    const float HalfW = (TotalW - Gap) * 0.5f;
    DrawCap(OriginX, CurY, HalfW, MouseH, QStringLiteral("LMB"),
            ShowCps ? QStringLiteral("%1 CPS").arg(LmbCps) : QString(),
            MouseFont, KeyLmb);
    DrawCap(OriginX + HalfW + Gap, CurY, HalfW, MouseH, QStringLiteral("RMB"),
            ShowCps ? QStringLiteral("%1 CPS").arg(RmbCps) : QString(),
            MouseFont, KeyRmb);
  }
}

// ---------------------------------------------------------------- notifications feed

NotificationFeedModule::NotificationFeedModule()
    : VisualOverlayModule(
          QLatin1String(ModuleId), QStringLiteral("Notifications"),
          QStringLiteral("Toast feed for module toggles and security/system events.")) {
  auto &List = ActiveNotificationModules();
  if (!List.contains(this))
    List.append(this);
  AnimTimer.setTimerType(Qt::PreciseTimer);
  AnimTimer.setInterval(16);
  connect(&AnimTimer, &QTimer::timeout, this, [this] { OnAnimTick(); });
}

NotificationFeedModule::~NotificationFeedModule() {
  AnimTimer.stop();
  ActiveNotificationModules().removeAll(this);
}

bool NotificationFeedModule::event(QEvent *Event) {
  const QEvent::Type Type = Event->type();
  const bool Result = VisualOverlayModule::event(Event);
  if (Type == QEvent::Show || Type == QEvent::Hide)
    SyncAnimTimer();
  return Result;
}

void NotificationFeedModule::SyncAnimTimer() {
  const bool Active =
      isVisible() && (IsEnabled() || IsPreviewing()) && !Items.isEmpty();
  if (Active) {
    if (!AnimTimer.isActive())
      AnimTimer.start(16);
  } else if (AnimTimer.isActive()) {
    AnimTimer.stop();
  }
}

void NotificationFeedModule::PruneExpired(qint64 NowMs) {
  for (qsizetype I = Items.size() - 1; I >= 0; --I) {
    if (NowMs - Items[I].CreatedMs >= Items[I].DurationMs)
      Items.removeAt(I);
  }
}

void NotificationFeedModule::OnAnimTick() {
  if (!isVisible() || (!IsEnabled() && !IsPreviewing())) {
    AnimTimer.stop();
    return;
  }
  PruneExpired(QDateTime::currentMSecsSinceEpoch());
  RefreshRenderer();
  if (Items.isEmpty())
    AnimTimer.stop();
}

void NotificationFeedModule::Enqueue(VisualNotificationKind Kind,
                                     const QString &Title,
                                     const QString &Detail) {
  const QJsonObject &Values = Appearance();
  if (!ReadBool(Values, "ShowModuleEvents", true) &&
      (Detail == TranslateText("Enabled") ||
       Detail == TranslateText("Disabled")))
    return;
  const int MaxItems = ReadInt(Values, "MaxItems", 5, 1, 8);
  const int DurationMs =
      ReadInt(Values, "DurationSeconds", 4, 2, 15) * 1000;
  ToastItem Item;
  Item.Kind = Kind;
  Item.Title = Title;
  Item.Detail = Detail;
  Item.CreatedMs = QDateTime::currentMSecsSinceEpoch();
  Item.DurationMs = DurationMs;
  Items.prepend(std::move(Item));
  while (Items.size() > MaxItems)
    Items.removeLast();
  if (isVisible() && (IsEnabled() || IsPreviewing())) {
    SyncAnimTimer();
    RefreshRenderer();
  }
}

QJsonObject NotificationFeedModule::DefaultAppearance() const {
  return QJsonObject{{"Anchor", 8},
                     {"OffsetX", -20},
                     {"OffsetY", -20},
                     {"Opacity", 96},
                     {"Background", true},
                     {"BackgroundColor", "#FF0E121A"},
                     {"AccentColor", "#FF4FA8FF"},
                     {"FontSize", 15},
                     {"Style", 0},
                     {"MaxItems", 5},
                     {"DurationSeconds", 4},
                     {"ShowModuleEvents", true},
                     {"ShowSecurityEvents", true}};
}

QSize NotificationFeedModule::DesignSize(const QJsonObject &Values) const {
  const float FontSize = std::clamp(
      float(ReadInt(Values, "FontSize", 15, 10, 28)) * ViewportScale(),
      10.0f, 34.0f);
  const float Scale = std::max(0.72f, FontSize / 13.0f);
  const int MaxItems = ReadInt(Values, "MaxItems", 5, 1, 8);
  const int Style = std::clamp(ReadInt(Values, "Style", 0, 0, 4), 0, 4);
  float BaseH = 50.0f;
  float BaseGap = 7.0f;
  float BaseW = 296.0f;
  switch (Style) {
  case 1: // Neverlose
    BaseH = 56.0f;
    BaseGap = 8.0f;
    BaseW = 312.0f;
    break;
  case 2: // Skeet / GameSense
    BaseH = 46.0f;
    BaseGap = 6.0f;
    BaseW = 308.0f;
    break;
  case 3: // Rise 6
    BaseH = 56.0f;
    BaseGap = 9.0f;
    BaseW = 316.0f;
    break;
  case 4: // Tenacity
    BaseH = 50.0f;
    BaseGap = 7.0f;
    BaseW = 298.0f;
    break;
  default: // Vape V4
    break;
  }
  const float ToastH = std::round(BaseH * Scale);
  const float Gap = std::round(BaseGap * Scale);
  const float Width = std::round(BaseW * Scale) + 12.0f;
  const float Height =
      float(MaxItems) * ToastH + float(std::max(0, MaxItems - 1)) * Gap + 12.0f;
  return QSize(int(std::ceil(Width)), int(std::ceil(Height)));
}

bool NotificationFeedModule::Tick(qint64 NowNs, const QJsonObject &Values) {
  Q_UNUSED(NowNs);
  const qint64 NowMs = QDateTime::currentMSecsSinceEpoch();
  const qsizetype Before = Items.size();
  PruneExpired(NowMs);
  bool Changed = (Items.size() != Before);

  if (ReadBool(Values, "ShowSecurityEvents", true)) {
    const bool Open = GlobalAegisCoreClient().IsDeviceOpened();
    quint64 Blocked = LastBlockedWrites;
    AEGISDISK_STATE_OUTPUT DiskState{};
    if (AegisDiskQueryState(&DiskState))
      Blocked = DiskState.BlockedWriteCount;
    int FailedHooks = LastFailedHooks;
    std::vector<HOOK_RECORD> Records;
    if (QueryHooks(Records)) {
      FailedHooks = 0;
      for (const auto &Rec : Records)
        if (Rec.State == HOOK_STATE_FAILED)
          ++FailedHooks;
    }
    if (BaselineReady) {
      if (Open != LastDeviceOpen) {
        Enqueue(Open ? VisualNotificationKind::Success
                     : VisualNotificationKind::Warning,
                QStringLiteral("Ring0 Channel"),
                Open ? QStringLiteral("Driver connected")
                     : QStringLiteral("Driver disconnected"));
        Changed = true;
      }
      if (Blocked > LastBlockedWrites) {
        Enqueue(VisualNotificationKind::Warning, QStringLiteral("Disk Guard"),
                QStringLiteral("Blocked +%1 write(s)")
                    .arg(Blocked - LastBlockedWrites));
        Changed = true;
      }
      if (FailedHooks > LastFailedHooks) {
        Enqueue(VisualNotificationKind::Error, QStringLiteral("Hook Integrity"),
                QStringLiteral("%1 hook(s) failed").arg(FailedHooks));
        Changed = true;
      }
    }
    LastDeviceOpen = Open;
    LastBlockedWrites = Blocked;
    LastFailedHooks = FailedHooks;
    BaselineReady = true;
  }
  SyncAnimTimer();
  return Changed;
}

int NotificationFeedModule::TickIntervalMs(const QJsonObject &Values) const {
  Q_UNUSED(Values);
  return 1000;
}

QString NotificationFeedModule::StatusTag() const {
  return Items.isEmpty() ? QStringLiteral("IDLE")
                         : QString::number(Items.size());
}

void NotificationFeedModule::DrawContent(ImDrawList *Draw, float Alpha,
                                         const QJsonObject &Values) {
  const QColor Accent = ReadColor(Values, "AccentColor", QColor("#FF4FA8FF"));
  const QColor Background =
      ReadColor(Values, "BackgroundColor", QColor("#FF0E121A"));
  const int Style = std::clamp(ReadInt(Values, "Style", 0, 0, 4), 0, 4);
  const float FontSize = std::clamp(
      float(ReadInt(Values, "FontSize", 15, 10, 28)) * ViewportScale(),
      10.0f, 34.0f);
  const float Scale = std::max(0.72f, FontSize / 13.0f);
  const float DetailSize = std::max(12.0f, std::round(FontSize * 0.88f));
  const bool ShowBg = ReadBool(Values, "Background", true);
  const int Anchor = std::clamp(ReadInt(Values, "Anchor", 8, 0, 8), 0, 8);
  const bool AnchorBottom = (Anchor / 3) == 2;
  const bool AnchorLeft = (Anchor % 3) == 0;

  const qint64 NowMs = QDateTime::currentMSecsSinceEpoch();
  QList<ToastItem> RenderList = Items;
  if (RenderList.isEmpty() && IsPreviewing()) {
    RenderList.append({VisualNotificationKind::Success,
                       QStringLiteral("Window ESP"),
                       QStringLiteral("Enabled"), NowMs - 900, 5000});
    RenderList.append({VisualNotificationKind::Info,
                       QStringLiteral("Keystrokes"),
                       QStringLiteral("Disabled"), NowMs - 2100, 5000});
  }
  if (RenderList.isEmpty())
    return;

  const QSize CardSize = DesignSize(Values);
  const float CanvasW = float(CardSize.width());
  const float CanvasH = float(CardSize.height());
  const float PadOuter = 6.0f;
  const float ToastW = CanvasW - 2.0f * PadOuter;
  float BaseH = 50.0f;
  float BaseGap = 7.0f;
  switch (Style) {
  case 1:
    BaseH = 56.0f;
    BaseGap = 8.0f;
    break;
  case 2:
    BaseH = 46.0f;
    BaseGap = 6.0f;
    break;
  case 3:
    BaseH = 56.0f;
    BaseGap = 9.0f;
    break;
  case 4:
    BaseH = 50.0f;
    BaseGap = 7.0f;
    break;
  default:
    break;
  }
  const float ToastH = std::round(BaseH * Scale);
  const float Gap = std::round(BaseGap * Scale);

  const auto Measure = [this](float Size, const QString &Text) {
    return MeasureText(Size, Text);
  };
  const auto Label = [this](ImDrawList *List, float X, float Y, float Size,
                            unsigned Color, const QString &Text,
                            unsigned OutlineColor = 0,
                            float OutlineRadius = 0.0f,
                            float OutlineSoftness = 1.0f) {
    DrawLabel(List, X, Y, Size, Color, Text, OutlineColor, OutlineRadius,
              OutlineSoftness);
  };

  const auto DrawGlassText = [&](float TX, float TY, float Size,
                                 const QColor &Color, float A,
                                 const QString &Text) {
    if (Text.isEmpty())
      return;
    const unsigned Outline = Rgba(QColor("#FF050A12"), A * 0.72f);
    Label(Draw, TX, TY, Size, Rgba(Color, A), Text, Outline, 0.75f, 1.0f);
  };

  const auto DrawVectorGlyph = [&](VisualNotificationKind Kind, float Cx,
                                   float Cy, float S, float Stroke,
                                   ImU32 GlyphCol) {
    switch (Kind) {
    case VisualNotificationKind::Success: {
      const ImVec2 Pts[3] = {{Cx - S * 0.92f, Cy + S * 0.05f},
                             {Cx - S * 0.18f, Cy + S * 0.78f},
                             {Cx + S * 1.02f, Cy - S * 0.68f}};
      Draw->AddPolyline(Pts, 3, GlyphCol, 0, Stroke);
      break;
    }
    case VisualNotificationKind::Warning:
      Draw->AddLine({Cx, Cy - S * 0.92f}, {Cx, Cy + S * 0.22f}, GlyphCol,
                    Stroke);
      Draw->AddCircleFilled({Cx, Cy + S * 0.78f}, Stroke * 0.62f, GlyphCol, 12);
      break;
    case VisualNotificationKind::Error:
      Draw->AddLine({Cx - S * 0.72f, Cy - S * 0.72f},
                    {Cx + S * 0.72f, Cy + S * 0.72f}, GlyphCol, Stroke);
      Draw->AddLine({Cx + S * 0.72f, Cy - S * 0.72f},
                    {Cx - S * 0.72f, Cy + S * 0.72f}, GlyphCol, Stroke);
      break;
    case VisualNotificationKind::Info:
      Draw->AddCircleFilled({Cx, Cy - S * 0.72f}, Stroke * 0.62f, GlyphCol, 12);
      Draw->AddLine({Cx, Cy - S * 0.12f}, {Cx, Cy + S * 0.90f}, GlyphCol,
                    Stroke);
      break;
    }
  };

  const float FlowBasePhase =
      float(std::fmod(double(NowMs) / 2400.0, 1.0));

  for (qsizetype I = 0; I < RenderList.size(); ++I) {
    const auto &Item = RenderList[I];
    const float Elapsed = float(std::max<qint64>(0, NowMs - Item.CreatedMs));
    const float Dur = float(std::max(1000, Item.DurationMs));
    const float Remain = std::clamp(1.0f - Elapsed / Dur, 0.0f, 1.0f);
    if (Remain <= 0.0f)
      continue;

    const float InT = std::clamp(Elapsed / 220.0f, 0.0f, 1.0f);
    const float InvIn = 1.0f - InT;
    const float EaseIn = 1.0f - InvIn * InvIn * InvIn;
    const float OutT = std::clamp((Dur - Elapsed) / 260.0f, 0.0f, 1.0f);
    const float EaseOut = OutT * OutT * (3.0f - 2.0f * OutT);
    const float ToastAlpha = Alpha * EaseIn * EaseOut;
    const float SlideDist = 34.0f * Scale;
    const float Dir = AnchorLeft ? -1.0f : 1.0f;
    const float SlidePx =
        ((1.0f - EaseIn) + (1.0f - EaseOut) * 0.65f) * SlideDist * Dir;

    const float X0 = PadOuter + SlidePx;
    const float X1 = X0 + ToastW;
    const float Y0 = AnchorBottom
                         ? (CanvasH - PadOuter - float(I + 1) * ToastH -
                            float(I) * Gap)
                         : (PadOuter + float(I) * (ToastH + Gap));
    const float Y1 = Y0 + ToastH;
    if (Y0 < 0.0f || Y1 > CanvasH)
      continue;

    QColor Tone = Accent;
    switch (Item.Kind) {
    case VisualNotificationKind::Success:
      Tone = (Style == 0) ? QColor("#FF2ED573") : QColor("#FF4CE0A8");
      break;
    case VisualNotificationKind::Warning:
      Tone = QColor("#FFF5B849");
      break;
    case VisualNotificationKind::Error:
      Tone = QColor("#FFF25F6C");
      break;
    case VisualNotificationKind::Info:
      Tone = Accent;
      break;
    }

    if (Style == 0) {
      // Vape V4：哑光木炭圆形卡片，纯色图标圈，清晰的 1.5px 计时器条。
      const float Radius = std::round(6.0f * Scale);
      if (ShowBg) {
        Draw->AddRectFilled({X0 - 2.0f, Y0 - 1.0f}, {X1 + 2.0f, Y1 + 3.0f},
                            Rgba(QColor("#FF000000"), ToastAlpha * 0.20f),
                            Radius + 2.0f);
        const QColor Body = MixColor(QColor("#FF17181C"), Background, 0.25f);
        Draw->AddRectFilled({X0, Y0}, {X1, Y1}, Rgba(Body, ToastAlpha * 0.62f),
                            Radius);
        Draw->AddRect({X0, Y0}, {X1, Y1},
                      Rgba(QColor("#FFFFFFFF"), ToastAlpha * 0.12f), Radius, 0,
                      1.0f);
      }
      const float IconR = std::round(11.0f * Scale);
      const float IconCx = X0 + 13.0f * Scale + IconR;
      const float IconCy = Y0 + (ToastH - 2.0f * Scale) * 0.5f;
      Draw->AddCircleFilled({IconCx, IconCy}, IconR, Rgba(Tone, ToastAlpha),
                            24);
      DrawVectorGlyph(Item.Kind, IconCx, IconCy, IconR * 0.44f,
                      std::max(1.5f, 1.8f * Scale),
                      Rgba(QColor("#FF14161A"), ToastAlpha));

      const float TextX = IconCx + IconR + 11.0f * Scale;
      const float MaxTextW = std::max(40.0f, X1 - TextX - 12.0f * Scale);
      const float ContentH = Item.Detail.isEmpty()
                                 ? FontSize
                                 : (FontSize + DetailSize + 2.5f * Scale);
      const float TextTop = Y0 + (ToastH - 3.0f * Scale - ContentH) * 0.5f;
      DrawGlassText(TextX, TextTop, FontSize, QColor("#FFF4F6FA"), ToastAlpha,
                    Elide(Measure, Item.Title, FontSize, MaxTextW));
      if (!Item.Detail.isEmpty()) {
        DrawGlassText(TextX, TextTop + FontSize + 2.5f * Scale, DetailSize,
                      QColor("#FFD2DCED"), ToastAlpha * 0.96f,
                      Elide(Measure, Item.Detail, DetailSize, MaxTextW));
      }

      const float BarH = std::max(1.5f, 1.6f * Scale);
      const float BarPadX = std::round(6.0f * Scale);
      const float BarY0 = Y1 - BarH;
      const float TrackW = std::max(10.0f, ToastW - 2.0f * BarPadX);
      Draw->AddRectFilled({X0 + BarPadX, BarY0}, {X0 + BarPadX + TrackW, Y1},
                          Rgba(QColor("#FFFFFFFF"), ToastAlpha * 0.06f), 0.0f);
      const float FillW = TrackW * Remain;
      if (FillW > 1.0f) {
        Draw->AddRectFilled({X0 + BarPadX, BarY0},
                            {X0 + BarPadX + FillW, Y1},
                            Rgba(Tone, ToastAlpha * 0.96f), 0.0f);
      }
    } else if (Style == 1) {
      // Neverlose：午夜蓝色玻璃，蓝色发光边缘，发光图标环，右上角标签丸，亮尖条。
      const float Radius = std::round(8.0f * Scale);
      const QColor RimTone = MixColor(QColor("#FF4FA8FF"), Tone, 0.45f);
      if (ShowBg) {
        Draw->AddRectFilled({X0 - 3.0f, Y0 - 2.0f}, {X1 + 3.0f, Y1 + 4.0f},
                            Rgba(RimTone, ToastAlpha * 0.10f), Radius + 3.0f);
        Draw->AddRectFilled({X0 - 1.5f, Y0 - 0.5f}, {X1 + 1.5f, Y1 + 2.5f},
                            Rgba(QColor("#FF000000"), ToastAlpha * 0.20f),
                            Radius + 1.5f);
        const QColor Body = MixColor(QColor("#FF0A1120"), Background, 0.28f);
        Draw->AddRectFilled({X0, Y0}, {X1, Y1}, Rgba(Body, ToastAlpha * 0.56f),
                            Radius);
        Draw->AddRectFilled({X0 + 1.0f, Y0 + 1.0f},
                            {X1 - 1.0f, Y0 + ToastH * 0.44f},
                            Rgba(QColor("#FF1C2D4A"), ToastAlpha * 0.18f),
                            std::max(1.0f, Radius - 1.0f),
                            ImDrawFlags_RoundCornersTop);
        Draw->AddRect({X0, Y0}, {X1, Y1}, Rgba(RimTone, ToastAlpha * 0.42f),
                      Radius, 0, 1.0f);
      }

      const float IconR = std::round(12.0f * Scale);
      const float IconCx = X0 + 14.0f * Scale + IconR;
      const float IconCy = Y0 + (ToastH - 4.0f * Scale) * 0.5f;
      Draw->AddCircleFilled({IconCx, IconCy}, IconR + 3.0f * Scale,
                            Rgba(Tone, ToastAlpha * 0.11f), 24);
      Draw->AddCircleFilled({IconCx, IconCy}, IconR,
                            Rgba(QColor("#FF0B1424"), ToastAlpha * 0.58f), 24);
      Draw->AddCircle({IconCx, IconCy}, IconR, Rgba(Tone, ToastAlpha * 0.82f),
                      24, std::max(1.2f, 1.4f * Scale));
      DrawVectorGlyph(Item.Kind, IconCx, IconCy, IconR * 0.42f,
                      std::max(1.4f, 1.6f * Scale),
                      Rgba(MixColor(Tone, QColor("#FFFFFFFF"), 0.35f),
                           ToastAlpha));

      QString Tag = QStringLiteral("INFO");
      switch (Item.Kind) {
      case VisualNotificationKind::Success:
        Tag = QStringLiteral("OK");
        break;
      case VisualNotificationKind::Warning:
        Tag = QStringLiteral("WARN");
        break;
      case VisualNotificationKind::Error:
        Tag = QStringLiteral("ERR");
        break;
      case VisualNotificationKind::Info:
        break;
      }
      const float TagFont = std::max(10.5f, std::round(FontSize * 0.76f));
      const float TagTextW = Measure(TagFont, Tag);
      const float TagPadX = 6.0f * Scale;
      const float TagH = std::round(TagFont + 5.0f * Scale);
      const float TagW = TagTextW + 2.0f * TagPadX;
      const float TagX1 = X1 - 11.0f * Scale;
      const float TagX0 = TagX1 - TagW;
      const float TagY0 = Y0 + 9.0f * Scale;
      Draw->AddRectFilled({TagX0, TagY0}, {TagX1, TagY0 + TagH},
                          Rgba(Tone, ToastAlpha * 0.16f), TagH * 0.5f);
      Draw->AddRect({TagX0, TagY0}, {TagX1, TagY0 + TagH},
                    Rgba(Tone, ToastAlpha * 0.44f), TagH * 0.5f, 0, 1.0f);
      Label(Draw, TagX0 + TagPadX, TagY0 + (TagH - TagFont) * 0.5f - 0.5f,
            TagFont, Rgba(MixColor(Tone, QColor("#FFFFFFFF"), 0.35f), ToastAlpha),
            Tag);

      const float TextX = IconCx + IconR + 11.0f * Scale;
      const float MaxTitleW = std::max(36.0f, TagX0 - TextX - 8.0f * Scale);
      const float MaxDetailW = std::max(40.0f, X1 - TextX - 12.0f * Scale);
      const float ContentH = Item.Detail.isEmpty()
                                 ? FontSize
                                 : (FontSize + DetailSize + 3.5f * Scale);
      const float TextTop = Y0 + (ToastH - 5.0f * Scale - ContentH) * 0.5f;
      DrawGlassText(TextX, TextTop, FontSize, QColor("#FFF2F7FF"), ToastAlpha,
                    Elide(Measure, Item.Title, FontSize, MaxTitleW));
      if (!Item.Detail.isEmpty()) {
        DrawGlassText(TextX, TextTop + FontSize + 3.5f * Scale, DetailSize,
                      QColor("#FFC7DBF2"), ToastAlpha * 0.96f,
                      Elide(Measure, Item.Detail, DetailSize, MaxDetailW));
      }

      const float BarPadX = 12.0f * Scale;
      const float BarH = std::max(2.0f, 2.4f * Scale);
      const float BarY0 = Y1 - BarH - 4.0f * Scale;
      const float BarY1 = BarY0 + BarH;
      const float TrackW = std::max(10.0f, ToastW - 2.0f * BarPadX);
      Draw->AddRectFilled({X0 + BarPadX, BarY0}, {X0 + BarPadX + TrackW, BarY1},
                          Rgba(QColor("#FFFFFFFF"), ToastAlpha * 0.08f),
                          BarH * 0.5f);
      const float FillW = TrackW * Remain;
      if (FillW > 1.5f) {
        const ImU32 ColL = Rgba(Tone, ToastAlpha * 0.85f);
        const ImU32 ColR =
            Rgba(MixColor(Tone, QColor("#FFFFFFFF"), 0.50f), ToastAlpha);
        Draw->AddRectFilledMultiColor({X0 + BarPadX, BarY0},
                                      {X0 + BarPadX + FillW, BarY1}, ColL, ColR,
                                      ColR, ColL);
        Draw->AddCircleFilled({X0 + BarPadX + FillW, (BarY0 + BarY1) * 0.5f},
                              BarH * 0.95f,
                              Rgba(QColor("#FFFFFFFF"), ToastAlpha * 0.85f),
                              12);
      }
    } else if (Style == 2) {
      // Skeet / GameSense：尖角 0px，双金属斜角，标志性 2px 青色 -> 洋红色 -> 黄色顶栏。
      if (ShowBg) {
        Draw->AddRectFilled({X0, Y0}, {X1, Y1},
                            Rgba(QColor("#FF171717"), ToastAlpha * 0.95f),
                            0.0f);
        Draw->AddRect({X0, Y0}, {X1, Y1},
                      Rgba(QColor("#FF0A0A0A"), ToastAlpha), 0.0f, 0, 1.0f);
        Draw->AddRect({X0 + 1.0f, Y0 + 1.0f}, {X1 - 1.0f, Y1 - 1.0f},
                      Rgba(QColor("#FF3C3C3C"), ToastAlpha * 0.92f), 0.0f, 0,
                      1.0f);
        Draw->AddRect({X0 + 2.0f, Y0 + 2.0f}, {X1 - 2.0f, Y1 - 2.0f},
                      Rgba(QColor("#FF242424"), ToastAlpha), 0.0f, 0, 1.0f);
      }
      // 沿顶部内边缘的标志性 2px 飞碟彩虹渐变条。
      const float GradX0 = X0 + 2.0f;
      const float GradX1 = X1 - 2.0f;
      const float GradMid = (GradX0 + GradX1) * 0.5f;
      const float GradY0 = Y0 + 2.0f;
      const float GradY1 = GradY0 + std::max(2.0f, std::round(2.0f * Scale));
      const ImU32 SkeetCyan = Rgba(QColor("#FF37B1DA"), ToastAlpha);
      const ImU32 SkeetPink = Rgba(QColor("#FFC94A9E"), ToastAlpha);
      const ImU32 SkeetLime = Rgba(QColor("#FFCDE04E"), ToastAlpha);
      Draw->AddRectFilledMultiColor({GradX0, GradY0}, {GradMid, GradY1},
                                    SkeetCyan, SkeetPink, SkeetPink, SkeetCyan);
      Draw->AddRectFilledMultiColor({GradMid, GradY0}, {GradX1, GradY1},
                                    SkeetPink, SkeetLime, SkeetLime, SkeetPink);

      QString Prefix = QStringLiteral("[i]");
      switch (Item.Kind) {
      case VisualNotificationKind::Success:
        Prefix = QStringLiteral("[+]");
        break;
      case VisualNotificationKind::Warning:
        Prefix = QStringLiteral("[!]");
        break;
      case VisualNotificationKind::Error:
        Prefix = QStringLiteral("[x]");
        break;
      case VisualNotificationKind::Info:
        break;
      }
      const float PadX = 10.0f * Scale;
      const float PrefixW = Measure(FontSize, Prefix);
      const float TextX = X0 + PadX;
      const float ContentH = Item.Detail.isEmpty()
                                 ? FontSize
                                 : (FontSize + DetailSize + 2.0f * Scale);
      const float TextTop =
          GradY1 + (Y1 - GradY1 - 2.5f * Scale - ContentH) * 0.5f;
      DrawGlassText(TextX, TextTop, FontSize, Tone, ToastAlpha, Prefix);
      const float TitleX = TextX + PrefixW + 6.0f * Scale;
      const float MaxTitleW = std::max(36.0f, X1 - TitleX - PadX);
      DrawGlassText(TitleX, TextTop, FontSize, QColor("#FFE8E8E8"), ToastAlpha,
                    Elide(Measure, Item.Title, FontSize, MaxTitleW));
      if (!Item.Detail.isEmpty()) {
        const float MaxDetailW = std::max(40.0f, X1 - TextX - PadX);
        DrawGlassText(TextX, TextTop + FontSize + 2.0f * Scale, DetailSize,
                      QColor("#FFD4DAE4"), ToastAlpha * 0.96f,
                      Elide(Measure, Item.Detail, DetailSize, MaxDetailW));
      }

      const float BarH = std::max(1.5f, 1.5f * Scale);
      const float BarY0 = Y1 - 2.0f - BarH;
      const float TrackW = std::max(10.0f, (X1 - 2.0f) - (X0 + 2.0f));
      const float FillW = TrackW * Remain;
      if (FillW > 1.0f) {
        Draw->AddRectFilled({X0 + 2.0f, BarY0}, {X0 + 2.0f + FillW, Y1 - 2.0f},
                            Rgba(Tone, ToastAlpha * 0.95f), 0.0f);
      }
    } else if (Style == 3) {
      // Rise 6：12px 药丸玻璃、动画流动双音左口音胶囊、渐变胶囊条。
      const float Radius = std::round(12.0f * Scale);
      const QColor FlowPartner =
          (Item.Kind == VisualNotificationKind::Info)
              ? QColor("#FFBA6BFF")
              : MixColor(Accent, QColor("#FF9B7BFF"), 0.45f);
      const float PhaseA = FlowBasePhase + float(I) * 0.17f;
      const QColor FlowA = SampleFlowAccent(Tone, FlowPartner, PhaseA);
      const QColor FlowB = SampleFlowAccent(Tone, FlowPartner, PhaseA + 0.35f);

      if (ShowBg) {
        Draw->AddRectFilled({X0 - 3.5f, Y0 - 1.5f}, {X1 + 3.5f, Y1 + 4.5f},
                            Rgba(QColor("#FF000000"), ToastAlpha * 0.28f),
                            Radius + 3.5f);
        const QColor Body = MixColor(QColor("#FF0E121C"), Background, 0.30f);
        Draw->AddRectFilled({X0, Y0}, {X1, Y1}, Rgba(Body, ToastAlpha * 0.82f),
                            Radius);
        Draw->AddRect({X0, Y0}, {X1, Y1},
                      Rgba(QColor("#FFFFFFFF"), ToastAlpha * 0.12f), Radius, 0,
                      1.0f);
      }

      // 流动双音左音头。
      const float CapW = std::max(3.5f, 4.0f * Scale);
      const float CapX0 = X0 + 7.0f * Scale;
      const float CapY0 = Y0 + 9.0f * Scale;
      const float CapY1 = Y1 - 9.0f * Scale;
      Draw->AddRectFilled({CapX0 - 1.5f, CapY0 - 1.5f},
                          {CapX0 + CapW + 1.5f, CapY1 + 1.5f},
                          Rgba(FlowA, ToastAlpha * 0.22f), CapW);
      Draw->AddRectFilled({CapX0, CapY0}, {CapX0 + CapW, CapY1},
                          Rgba(FlowA, ToastAlpha * 0.96f), CapW * 0.5f);

      const float IconR = std::round(11.5f * Scale);
      const float IconCx = CapX0 + CapW + 10.0f * Scale + IconR;
      const float IconCy = Y0 + (ToastH - 4.0f * Scale) * 0.5f;
      Draw->AddCircleFilled({IconCx, IconCy}, IconR,
                            Rgba(FlowA, ToastAlpha * 0.18f), 24);
      Draw->AddCircle({IconCx, IconCy}, IconR, Rgba(FlowB, ToastAlpha * 0.50f),
                      24, 1.1f);
      DrawVectorGlyph(Item.Kind, IconCx, IconCy, IconR * 0.42f,
                      std::max(1.5f, 1.7f * Scale),
                      Rgba(QColor("#FFF6FAFF"), ToastAlpha));

      const float TextX = IconCx + IconR + 10.0f * Scale;
      const float MaxTextW = std::max(40.0f, X1 - TextX - 14.0f * Scale);
      const float ContentH = Item.Detail.isEmpty()
                                 ? FontSize
                                 : (FontSize + DetailSize + 3.0f * Scale);
      const float TextTop = Y0 + (ToastH - 5.0f * Scale - ContentH) * 0.5f;
      DrawGlassText(TextX, TextTop, FontSize, QColor("#FFF6F9FF"), ToastAlpha,
                    Elide(Measure, Item.Title, FontSize, MaxTextW));
      if (!Item.Detail.isEmpty()) {
        DrawGlassText(TextX, TextTop + FontSize + 3.0f * Scale, DetailSize,
                      QColor("#FFD3E1F5"), ToastAlpha * 0.96f,
                      Elide(Measure, Item.Detail, DetailSize, MaxTextW));
      }

      const float BarPadX = 14.0f * Scale;
      const float BarH = std::max(2.6f, 3.0f * Scale);
      const float BarY0 = Y1 - BarH - 4.0f * Scale;
      const float BarY1 = BarY0 + BarH;
      const float TrackW = std::max(10.0f, ToastW - 2.0f * BarPadX);
      Draw->AddRectFilled({X0 + BarPadX, BarY0}, {X0 + BarPadX + TrackW, BarY1},
                          Rgba(QColor("#FFFFFFFF"), ToastAlpha * 0.08f),
                          BarH * 0.5f);
      const float FillW = TrackW * Remain;
      if (FillW > 2.0f) {
        Draw->AddRectFilled({X0 + BarPadX, BarY0},
                            {X0 + BarPadX + FillW, BarY1},
                            Rgba(FlowA, ToastAlpha * 0.94f), BarH * 0.5f);
        const float TipW = std::min(FillW, 18.0f * Scale);
        Draw->AddRectFilled({X0 + BarPadX + FillW - TipW, BarY0},
                            {X0 + BarPadX + FillW, BarY1},
                            Rgba(FlowB, ToastAlpha * 0.96f), BarH * 0.5f);
      }
    } else {
      // Tenacity：紧凑的暗条，带有全高纯色左图标块，向上发光+底部计时器条。
      const float Radius = std::round(5.0f * Scale);
      const float BlockW = std::round(38.0f * Scale);
      if (ShowBg) {
        Draw->AddRectFilled({X0 - 2.5f, Y0 - 1.0f}, {X1 + 2.5f, Y1 + 3.0f},
                            Rgba(QColor("#FF000000"), ToastAlpha * 0.32f),
                            Radius + 2.5f);
        const QColor Body = MixColor(QColor("#FF14161D"), Background, 0.25f);
        Draw->AddRectFilled({X0, Y0}, {X1, Y1}, Rgba(Body, ToastAlpha * 0.90f),
                            Radius);
      }

      // Full-height solid colored left icon block.
      Draw->AddRectFilled({X0, Y0}, {X0 + BlockW, Y1},
                          Rgba(Tone, ToastAlpha * 0.95f), Radius,
                          ImDrawFlags_RoundCornersLeft);
      Draw->AddRectFilled(
          {X0, Y0}, {X0 + BlockW, Y0 + ToastH * 0.45f},
          Rgba(QColor("#FFFFFFFF"), ToastAlpha * 0.14f), Radius,
          ImDrawFlags_RoundCornersTopLeft);
      DrawVectorGlyph(Item.Kind, X0 + BlockW * 0.5f, Y0 + ToastH * 0.5f,
                      std::round(8.0f * Scale), std::max(1.7f, 2.0f * Scale),
                      Rgba(QColor("#FFFFFFFF"), ToastAlpha));

      // Upward subtle glow from bottom timer strip.
      const float BarH = std::max(2.2f, 2.5f * Scale);
      const float GlowH = std::round(14.0f * Scale);
      const float RightX0 = X0 + BlockW;
      const float TrackW = std::max(10.0f, X1 - RightX0);
      const float FillW = TrackW * Remain;
      if (FillW > 1.0f) {
        const ImU32 GlowTop = Rgba(Tone, 0.0f);
        const ImU32 GlowBot = Rgba(Tone, ToastAlpha * 0.16f);
        Draw->AddRectFilledMultiColor({RightX0, Y1 - BarH - GlowH},
                                      {RightX0 + FillW, Y1 - BarH}, GlowTop,
                                      GlowTop, GlowBot, GlowBot);
        Draw->AddRectFilled({RightX0, Y1 - BarH}, {RightX0 + FillW, Y1},
                            Rgba(Tone, ToastAlpha * 0.96f), 0.0f);
      }

      if (ShowBg) {
        Draw->AddRect({X0, Y0}, {X1, Y1},
                      Rgba(QColor("#FFFFFFFF"), ToastAlpha * 0.08f), Radius, 0,
                      1.0f);
      }

      const float TextX = RightX0 + 11.0f * Scale;
      const float MaxTextW = std::max(40.0f, X1 - TextX - 11.0f * Scale);
      const float ContentH = Item.Detail.isEmpty()
                                 ? FontSize
                                 : (FontSize + DetailSize + 2.5f * Scale);
      const float TextTop = Y0 + (ToastH - BarH - ContentH) * 0.5f;
      DrawGlassText(TextX, TextTop, FontSize, QColor("#FFF4F7FC"), ToastAlpha,
                    Elide(Measure, Item.Title, FontSize, MaxTextW));
      if (!Item.Detail.isEmpty()) {
        DrawGlassText(TextX, TextTop + FontSize + 2.5f * Scale, DetailSize,
                      QColor("#FFD3DEEE"), ToastAlpha * 0.96f,
                      Elide(Measure, Item.Detail, DetailSize, MaxTextW));
      }
    }
  }
}

} // namespace AegisNT
