#include "DynamicIsland.h"
#include "../../../AppContext.h"
#include "../RuntimeLanguage.h"
#include "../../../../Platform/CpuUsageSampler.h"

#include "imgui.h"
#include "ImGuiFrameRenderer.h"
#include <QCursor>
#include <QDateTime>
#include <QEvent>
#include <QFileInfo>
#include <QGuiApplication>
#include <QLocale>
#include <QPainter>
#include <QPointer>
#include <QScreen>
#include <algorithm>
#include <array>
#include <d3d11.h>
#include <wrl/client.h>

namespace AegisNT {
namespace {

using Microsoft::WRL::ComPtr;
constexpr int KIdleInterval = 120;
constexpr int KAnimationInterval = 16;
constexpr int KPreviewDuration = 5000;
constexpr ImU32 KClockColor = IM_COL32(131, 207, 255, 255);
constexpr ImU32 KCpuColor = IM_COL32(255, 187, 108, 255);
constexpr ImU32 KMemoryColor = IM_COL32(112, 224, 185, 255);
constexpr ImU32 KTextColor = IM_COL32(194, 169, 255, 255);
using Face = IslandOptions::Face;

struct IslandLayout {
  explicit IslandLayout(const IslandOptions &Options) {
    switch (Options.Compact) {
    case Face::Clock: CompactWidth = Options.Seconds ? 120 : 98; break;
    case Face::Text: CompactWidth = 184; break;
    default: CompactWidth = 126; break;
    }
    const bool Meters = Options.Cpu || Options.Memory;
    const int Height = 32 + (Options.Date ? 20 : 0) + (Meters ? 36 : 0) + (Meters && Options.History ? 28 : 0);
    Canvas = QSize(Height == 32 ? CompactWidth + 8 : 264, Height + 8);
  }

  QRectF Capsule(float Expansion) const {
    const float Ease = Expansion * Expansion * (3.0f - 2.0f * Expansion);
    const float Width = CompactWidth + (Canvas.width() - 8 - CompactWidth) * Ease;
    return {(Canvas.width() - Width) / 2.0f, 2.0f, Width,
            32.0f + (Canvas.height() - 8 - 32) * Ease};
  }
  QSize Canvas;
  int CompactWidth = 0;
};

// 一个进程可以同时有多个 ImGui 使用者，渲染结束后归还原上下文。


ImU32 WithAlpha(ImU32 Color, float Opacity) {
  return (Color & ~IM_COL32_A_MASK) | (ImU32(255 * Opacity) << IM_COL32_A_SHIFT);
}

QByteArray Percent(int Value) {
  return Value < 0 ? QByteArray("--") : QByteArray::number(Value) + '%';
}

void DrawFittedText(ImDrawList *Draw, ImVec2 Pos, ImU32 Color,
                    const QByteArray &Text, float Width) {
  if (ImGui::CalcTextSize(Text.constData()).x <= Width) {
    Draw->AddText(Pos, Color, Text.constData());
    return;
  }
  const char *End = nullptr;
  const float Limit = Width - ImGui::CalcTextSize("...").x;
  const ImVec2 Size = ImGui::GetFont()->CalcTextSizeA(ImGui::GetFontSize(), Limit, 0,
                                                      Text.constData(), nullptr, &End);
  Draw->AddText(Pos, Color, Text.constData(), End);
  Draw->AddText({Pos.x + Size.x, Pos.y}, Color, "...");
}

void DrawMeter(ImDrawList *Draw, float X, float Y, float Width, const char *Name,
               int Value, ImU32 Color, float Fade) {
  const QByteArray Number = Percent(Value);
  Draw->AddText({X, Y}, WithAlpha(IM_COL32_WHITE, Fade * 0.72f), Name);
  Draw->AddText({X + Width - ImGui::CalcTextSize(Number.constData()).x, Y},
                WithAlpha(Color, Fade), Number.constData());
  const float BarY = Y + 18;
  Draw->AddRectFilled({X, BarY}, {X + Width, BarY + 3},
                      WithAlpha(IM_COL32_WHITE, Fade * 0.13f), 1.5f);
  if (Value > 0)
    Draw->AddRectFilled({X, BarY}, {X + Width * Value / 100.0f, BarY + 3},
                        WithAlpha(Color, Fade), 1.5f);
}

void DrawIsland(const IslandOptions &Options, const QRectF &Pill, float Expansion,
                const QDateTime &Now, int Cpu, int Memory,
                const std::array<int, 48> &CpuHistory, const std::array<int, 48> &MemoryHistory) {
  const float Left = float(Pill.left());
  const float Right = float(Pill.right());
  const ImVec2 Start(Left, float(Pill.top()));
  const ImVec2 End(Right, float(Pill.bottom()));
  const float Radius = std::min(23.0f, float(Pill.height()) * 0.5f);
  ImDrawList *Draw = ImGui::GetBackgroundDrawList();
  Draw->AddRectFilled({Start.x, Start.y + 2}, {End.x, End.y + 2},
                      IM_COL32(0, 0, 0, 52), Radius);
  Draw->AddRectFilled(Start, End, WithAlpha(IM_COL32(9, 14, 23, 255), Options.Opacity / 100.f), Radius);
  Draw->AddRect(Start, End, IM_COL32(55, 104, 148, 95), Radius);

  QByteArray Headline;
  ImU32 Accent = KClockColor;
  switch (Options.Compact) {
  case Face::Clock:
    Headline = Now.time().toString(Options.Seconds ? "HH:mm:ss" : "HH:mm").toLatin1();
    break;
  case Face::Cpu: Headline = "CPU  " + Percent(Cpu); Accent = KCpuColor; break;
  case Face::Memory: Headline = "RAM  " + Percent(Memory); Accent = KMemoryColor; break;
  case Face::Text:
    Headline = Options.Text.isEmpty() ? QByteArray("AegisNT") : Options.Text.toUtf8();
    Accent = KTextColor;
    break;
  }
  const float RowY = 18.0f + 2.0f * Expansion;
  const ImVec2 Dot(Left + 18, RowY);
  Draw->AddCircleFilled(Dot, 8, WithAlpha(Accent, 0.16f));
  if (Options.Compact == Face::Clock) {
    Draw->AddCircle(Dot, 5, Accent);
    Draw->AddLine({Dot.x, Dot.y - 3}, Dot, Accent);
    Draw->AddLine(Dot, {Dot.x + 2.5f, Dot.y + 1}, Accent);
  } else {
    Draw->AddCircleFilled(Dot, 3.2f, Accent);
  }
  const float Fade = std::clamp((Expansion - 0.45f) / 0.55f, 0.0f, 1.0f);
  ImGui::PushFont(nullptr, 16.0f);
  if (Options.Compact == Face::Text) {
    DrawFittedText(Draw, {Left + 33, RowY - 8}, IM_COL32_WHITE,
                   Headline, Right - Left - 48);
  } else {
    Draw->AddText({Right - 15 - ImGui::CalcTextSize(Headline.constData()).x, RowY - 8},
                  IM_COL32_WHITE, Headline.constData());
    if (Fade > 0)
      Draw->AddText({Left + 33, RowY - 8}, WithAlpha(IM_COL32_WHITE, Fade), "AegisNT");
  }
  ImGui::PopFont();
  if (Fade <= 0)
    return;
  Draw->PushClipRect({Left + 12, 30}, {Right - 12, End.y - 5}, true);
  ImGui::PushFont(nullptr, 13.0f);
  float Y = 32;
  if (Options.Date) {
    const QString Day = QLocale::c().dayName(Now.date().dayOfWeek(), QLocale::LongFormat);
    const QByteArray Date = (Now.date().toString(Qt::ISODate) + "  ·  " + TranslateText(Day)).toUtf8();
    Draw->AddText({Left + 18, Y}, WithAlpha(IM_COL32(175, 188, 205, 255), Fade), Date.constData());
    Y += 20;
  }
  const float Width = Right - Left - 36;
  const float MeterWidth = Options.Cpu && Options.Memory ? (Width - 18) * 0.5f : Width;
  if (Options.Cpu)
    DrawMeter(Draw, Left + 18, Y + 3, MeterWidth, "CPU", Cpu, KCpuColor, Fade);
  if (Options.Memory)
    DrawMeter(Draw, Right - 18 - MeterWidth, Y + 3, MeterWidth, "RAM", Memory, KMemoryColor, Fade);
  if (Options.History) {
    const auto Graph = [&](float X, const std::array<int, 48> &History, ImU32 Color) {
      const float Bottom = Y + 52;
      Draw->AddLine({X, Bottom}, {X + MeterWidth, Bottom}, WithAlpha(IM_COL32_WHITE, Fade * .1f));
      for (int I = 1; I < int(History.size()); ++I) {
        if (History[I-1] < 0 || History[I] < 0) continue;
        Draw->AddLine({X + (I-1) * MeterWidth / 47, Bottom - History[I-1] * .22f},
                      {X + I * MeterWidth / 47, Bottom - History[I] * .22f}, WithAlpha(Color, Fade), 1.4f);
      }
    };
    if (Options.Cpu) Graph(Left + 18, CpuHistory, KCpuColor);
    if (Options.Memory) Graph(Right - 18 - MeterWidth, MemoryHistory, KMemoryColor);
  }
  ImGui::PopFont();
  Draw->PopClipRect();
}

} // 匿名命名空间

IslandOptions IslandOptions::FromJson(const QJsonObject &Object) {
  IslandOptions Result;
  Result.Scale = std::clamp(Object.value("Scale").toInt(Result.Scale), MinScale, MaxScale);
  const QString Mode = Object.value("CompactContent").toString();
  if (Mode == "cpu") Result.Compact = Face::Cpu;
  else if (Mode == "memory") Result.Compact = Face::Memory;
  else if (Mode == "text") Result.Compact = Face::Text;
  Result.Text = Object.value("CustomText").toString().left(MaxTextLength).simplified();
  Result.Seconds = Object.value("ShowSeconds").toBool(Result.Seconds);
  Result.Date = Object.value("ShowDate").toBool(Result.Date);
  Result.Cpu = Object.value("ShowCpu").toBool(Result.Cpu);
  Result.Memory = Object.value("ShowMemory").toBool(Result.Memory);
  Result.Alignment = std::clamp(Object.value("Alignment").toInt(Result.Alignment), 0, 2);
  Result.Margin = std::clamp(Object.value("Margin").toInt(Result.Margin), 0, 160);
  Result.Opacity = std::clamp(Object.value("Opacity").toInt(Result.Opacity), 40, 100);
  Result.HoverExpand = Object.value("HoverExpand").toBool(Result.HoverExpand);
  Result.AlwaysExpanded = Object.value("AlwaysExpanded").toBool(Result.AlwaysExpanded);
  Result.Motion = Object.value("Motion").toBool(Result.Motion);
  Result.History = Object.value("History").toBool(Result.History);
  return Result;
}

class DynamicIsland::Renderer : public ImGuiFrameRenderer {
public:
  Renderer() { CpuHistory.fill(-1); MemoryHistory.fill(-1); }
  bool SampleUsage(bool NeedCpu, bool NeedMemory) {
    if (!NeedCpu) {
      CpuSampler = {};
      Cpu = -1;
    }
    if (!NeedMemory)
      Memory = -1;
    if (!NeedCpu && !NeedMemory) {
      SampleClock.invalidate();
      return false;
    }
    if (SampleClock.isValid() && SampleClock.elapsed() < 1000)
      return false;
    SampleClock.start();
    const int OldCpu = Cpu, OldMemory = Memory;
    if (NeedCpu)
      Cpu = CpuSampler.Sample();
    if (NeedMemory) {
      MEMORYSTATUSEX Status{};
      Status.dwLength = sizeof(Status);
      Memory = GlobalMemoryStatusEx(&Status) ? int(Status.dwMemoryLoad) : -1;
    }
    std::move(CpuHistory.begin() + 1, CpuHistory.end(), CpuHistory.begin()); CpuHistory.back() = Cpu;
    std::move(MemoryHistory.begin() + 1, MemoryHistory.end(), MemoryHistory.begin()); MemoryHistory.back() = Memory;
    return OldCpu != Cpu || OldMemory != Memory || NeedCpu || NeedMemory;
  }

  QImage Render(QSize Pixels, const IslandLayout &Layout, const IslandOptions &Options,
                float Expansion, const QDateTime &Now, float Delta) {
    return Frame(Pixels, Layout.Canvas, Delta, [&] {
      DrawIsland(Options, Layout.Capsule(Expansion), Expansion, Now, Cpu, Memory, CpuHistory, MemoryHistory);
    });
  }

private:
  CpuUsageSampler CpuSampler;
  QElapsedTimer SampleClock;
  int Cpu = -1, Memory = -1;
  std::array<int, 48> CpuHistory, MemoryHistory;
};

DynamicIsland::DynamicIsland()
    : QRasterWindow() {
  setFlags(Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint |
           Qt::WindowDoesNotAcceptFocus | Qt::WindowTransparentForInput);
  auto Surface = format();
  Surface.setAlphaBufferSize(8);
  setFormat(Surface);
  setObjectName("DynamicIslandOverlay");
  const QPointer<DynamicIsland> Guard(this);
  ApplicationContext().AccountSessionListeners.push_back([Guard] {
    if (!Guard)
      return false;
    // Revoke immediately; grant on the event loop after the account callback.
    if (!HasPremiumAccess())
      Guard->ApplyPremiumAccess();
    else
      QTimer::singleShot(0, Guard.data(), [Guard] {
        if (Guard) Guard->ApplyPremiumAccess();
      });
    return true;
  });
  connect(&Timer, &QTimer::timeout, this, [this] {
    if (!HasPremiumAccess()) {
      ApplyPremiumAccess();
      return;
    }
    if (PreviewClock.isValid() && PreviewClock.elapsed() >= KPreviewDuration) {
      PreviewClock.invalidate();
      if (!Enabled) {
        StopOverlay();
        return;
      }
    }
    if (!UpdateFrame())
      ReportFailure();
  });
}

DynamicIsland::~DynamicIsland() = default;

void DynamicIsland::SetOptions(const IslandOptions &Value) {
  RequestedAppearance = Value;
  ApplyPremiumAccess();
}

bool DynamicIsland::StartOverlay() {
  if (!HasPremiumAccess())
    return false;
  if (!Graphics) {
    Graphics = std::make_unique<Renderer>();
    Clock.start();
    if (!Graphics->Initialize())
      return false;
  }
  if (!UpdateFrame())
    return false;
  show();
  Timer.start();
  return true;
}

void DynamicIsland::StopOverlay() {
  Timer.stop();
  PreviewClock.invalidate();
  hide();
  Frame = {};
  Graphics.reset();
  Expansion = 0.0f;
  Dirty = true;
}

void DynamicIsland::ReportFailure() {
  StopOverlay();
  RequestedEnabled = false;
  Enabled = false;
  emit EnabledChanged(false);
  emit RenderFailed();
}

void DynamicIsland::SetEnabled(bool Value) {
  RequestedEnabled = Value;
  ApplyPremiumAccess();
}

void DynamicIsland::ApplyPremiumAccess() {
  const bool Allowed = HasPremiumAccess();
  const auto EffectiveAppearance = Allowed ? RequestedAppearance : IslandOptions{};
  if (Appearance != EffectiveAppearance) {
    Appearance = EffectiveAppearance;
    Dirty = true;
    if (Timer.isActive() && Timer.interval() != KAnimationInterval)
      Timer.setInterval(KAnimationInterval);
  }
  const bool Value = Allowed && RequestedEnabled;
  if (Value == Enabled) {
    // Preview is independent of Enabled and must also stop on revocation.
    if (!Allowed && (Timer.isActive() || isVisible()))
      StopOverlay();
    return;
  }
  PreviewClock.invalidate();
  if (Value && !StartOverlay()) {
    ReportFailure();
    return;
  }
  if (!Value)
    StopOverlay();
  Enabled = Value;
  emit EnabledChanged(Value);
}

void DynamicIsland::Preview() {
  if (!HasPremiumAccess())
    return;
  PreviewClock.start();
  if (!StartOverlay())
    ReportFailure();
}

bool DynamicIsland::UpdateFrame() {
  QScreen *Primary = QGuiApplication::primaryScreen();
  if (!Primary)
    return false;
  if (screen() != Primary)
    setScreen(Primary);
  const QRect Desktop = Primary->availableGeometry();
  const IslandLayout Layout(Appearance);
  const qreal Scale = std::min(Appearance.Scale / 100.0,
      double(Desktop.width()) / Layout.Canvas.width());
  const QSize WindowSize = Layout.Canvas * Scale;
  if (size() != WindowSize)
    resize(WindowSize);
  const int FreeWidth = std::max(0, Desktop.width() - width());
  const int Horizontal = Appearance.Alignment == 0 ? std::min(16, FreeWidth) :
      Appearance.Alignment == 2 ? std::max(0, FreeWidth - 16) : FreeWidth / 2;
  const QPoint Origin(Desktop.x() + Horizontal,
      Desktop.y() + std::min(Appearance.Margin, std::max(0, Desktop.height() - height())));
  if (position() != Origin)
    setPosition(Origin);
  const QPoint Local = QCursor::pos() - Origin;
  const QPointF DesignPos(qreal(Local.x()) * Layout.Canvas.width() / width(),
                          qreal(Local.y()) * Layout.Canvas.height() / height());
  const bool HasDetails = Appearance.Date || Appearance.Cpu || Appearance.Memory;
  const bool Hover = Appearance.HoverExpand && Layout.Capsule(Expansion).contains(DesignPos);
  if (Hover) HoverLeaveClock.start();
  const bool HoverHeld = Appearance.HoverExpand && HoverLeaveClock.isValid() && HoverLeaveClock.elapsed() < 160;
  const bool Expand = HasDetails &&
      (PreviewClock.isValid() || Appearance.AlwaysExpanded || Hover || HoverHeld);
  const float Goal = Expand ? 1.0f : 0.0f;
  const float Delta = std::clamp(float(Clock.restart()) / 1000.0f, 0.001f, 0.032f);
  const float Next = !Appearance.Motion ? Goal : HasDetails ? std::clamp(Expansion + (Expand ? Delta : -Delta) / 0.20f,
                                            0.0f, 1.0f) : 0.0f;
  const int Interval = Next == Goal ? KIdleInterval : KAnimationInterval;
  if (Timer.interval() != Interval)
    Timer.setInterval(Interval);
  const QDateTime Now = QDateTime::currentDateTime();
  const bool Detail = Expand || Next > 0.0f;
  const bool UsageChanged = Graphics->SampleUsage(
      Appearance.Compact == Face::Cpu || (Detail && Appearance.Cpu),
      Appearance.Compact == Face::Memory || (Detail && Appearance.Memory));
  const qint64 Tick = Appearance.Compact == Face::Clock
      ? Now.toSecsSinceEpoch() / (Appearance.Seconds ? 1 : 60)
      : Now.date().toJulianDay();
  const QSize Pixels = size() * Primary->devicePixelRatio();
  if (!Dirty && !UsageChanged && Next == Expansion && Tick == LastTick && Frame.size() == Pixels)
    return true;
  Expansion = Next;
  LastTick = Tick;
  Dirty = false;
  Frame = Graphics->Render(Pixels, Layout, Appearance, Expansion, Now, Delta);
  if (Frame.isNull())
    return false;
  update();
  return true;
}

bool DynamicIsland::event(QEvent *Event) {
  if (Event->type() == QEvent::LanguageChange)
    Dirty = true;
  return QRasterWindow::event(Event);
}

void DynamicIsland::paintEvent(QPaintEvent *) {
  QPainter Painter(this);
  Painter.setCompositionMode(QPainter::CompositionMode_Source);
  Painter.drawImage(QRect(QPoint(), size()), Frame);
}

} // 命名空间 AegisNT
