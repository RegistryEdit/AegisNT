#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>
#include <netioapi.h>
#include <tlhelp32.h>
#include "DynamicIsland.h"
#include "../../../Services/MusicLyricsService.h"
#include "../../../../Platform/NetEaseMusicBridge/MusicPlayback.h"
#include "../../../AppContext.h"
#include "../FontSettings.h"
#include "../RuntimeLanguage.h"
#include "../../../../Platform/AegisCoreClient.h"
#include "../../../../Platform/CpuUsageSampler.h"

#include "imgui.h"
#include "ImGuiFrameRenderer.h"
#include <QCursor>
#include <QDateTime>
#include <QEvent>
#include <QGuiApplication>
#include <QLocale>
#include <QMutex>
#include <QMutexLocker>
#include <QPainter>
#include <QPointer>
#include <QRunnable>
#include <QScreen>
#include <QThreadPool>
#include <QTextBoundaryFinder>
#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <functional>
#include <limits>
#include <memory>
#include <unordered_map>
#include <utility>
#include <vector>

namespace AegisNT {
namespace {

constexpr int KHoverInterval = 60;
constexpr int KReadbackInterval = 4;
constexpr int KFastReadbackInterval = 2;
constexpr int KSoftwareReadbackInterval = 8;
constexpr int KFrameResumeInterval = 8;
constexpr int KScreenRetryInterval = 250;
constexpr int KPreviewDuration = 5000;
constexpr qint64 KNsPerMs = 1'000'000;
constexpr qint64 KNsPerSecond = 1'000'000'000;
constexpr qint64 KNoDeadline = std::numeric_limits<qint64>::max();
constexpr qint64 KAnimationNs = 200 * KNsPerMs;
constexpr qint64 KFpsWindowNs = 1'000'000'000;
constexpr qint64 KFpsUpdateNs = 250 * KNsPerMs;
constexpr qint64 KFpsMinimumSpanNs = 200 * KNsPerMs;
constexpr float KDetailsThreshold = 0.45f;
constexpr float KDetailRowHeight = 24.0f;
constexpr ImU32 KClockColor = IM_COL32(131, 207, 255, 255);
constexpr ImU32 KCpuColor = IM_COL32(255, 187, 108, 255);
constexpr ImU32 KMemoryColor = IM_COL32(112, 224, 185, 255);
constexpr ImU32 KFpsColor = IM_COL32(157, 181, 255, 255);
constexpr ImU32 KTextColor = IM_COL32(194, 169, 255, 255);
constexpr ImU32 KBatteryColor = IM_COL32(161, 218, 119, 255);
constexpr ImU32 KNetworkColor = IM_COL32(118, 222, 228, 255);
constexpr ImU32 KUptimeColor = IM_COL32(231, 183, 249, 255);
constexpr ImU32 KDiskColor = IM_COL32(255, 214, 132, 255);
constexpr ImU32 KProcessColor = IM_COL32(163, 226, 255, 255);
constexpr ImU32 KDriverColor = IM_COL32(154, 240, 196, 255);
constexpr ImU32 KLyricsColor = IM_COL32(124, 219, 255, 255);
constexpr int KLyricsCompactWidth = 440;
constexpr int KLyricsExpandedWidth = 560;
constexpr int KMaximumRotateFaces = 10;
using Face = IslandOptions::Face;

qint64 FramePeriodNs(const QScreen &Screen) {
  const double Hz = Screen.refreshRate();
  const double Target = std::isfinite(Hz) && Hz >= 1.0 && Hz <= 1000.0 ? Hz : 60.0;
  return qRound64(KNsPerSecond / Target);
}

struct IslandLayout {
  IslandLayout(const IslandOptions &Options, bool LyricsActive) {
    switch (Options.Compact) {
    case Face::Clock: CompactWidth = Options.Seconds ? 120 : 98; break;
    case Face::Text: CompactWidth = 184; break;
    case Face::FrameRate: CompactWidth = 212; break;
    case Face::Battery: CompactWidth = 220; break;
    case Face::Network: CompactWidth = 284; break;
    case Face::Uptime: CompactWidth = 208; break;
    case Face::Disk: CompactWidth = 176; break;
    case Face::Processes: CompactWidth = 190; break;
    case Face::Driver: CompactWidth = 196; break;
    case Face::Lyrics:
      CompactWidth = KLyricsCompactWidth;
      break;
    default: CompactWidth = 126; break;
    }
    const bool Meters = Options.Cpu || Options.Memory;
    const int Rows = int(Options.Fps) + int(Options.Battery) +
        int(Options.Network) + int(Options.Uptime) + int(Options.Disk) +
        int(Options.Processes) + int(Options.Driver) +
        2 * int(Options.Compact == Face::Lyrics && LyricsActive);
    const int Height = 32 + (Options.Date ? 20 : 0) + (Meters ? 36 : 0) +
        (Meters && Options.History ? 28 : 0) + Rows * int(KDetailRowHeight);
    const int ExpandedWidth = Options.Network ? 304 :
        (Options.Compact == Face::Lyrics ? KLyricsExpandedWidth : std::max(256, CompactWidth));
    Canvas = QSize((Height == 32 ? CompactWidth : ExpandedWidth) + 8, Height + 8);
  }

  QRectF Capsule(float Expansion) const {
    // UpdateFrame 提供已经缓和的值，包括反转时的值。
    const float Width = CompactWidth + (Canvas.width() - 8 - CompactWidth) * Expansion;
    return {(Canvas.width() - Width) / 2.0f, 2.0f, Width,
            32.0f + (Canvas.height() - 8 - 32) * Expansion};
  }
  QSize Canvas;
  int CompactWidth = 0;
};

QRect ResolveIslandPlacement(const IslandOptions &Options, const QRect &Available,
                             const QSize &Size) {
  const int FreeWidth = std::max(0, Available.width() - Size.width());
  const int FreeHeight = std::max(0, Available.height() - Size.height());
  const int Horizontal = Options.Alignment == 0 ? std::min(16, FreeWidth) :
      Options.Alignment == 2 ? std::max(0, FreeWidth - 16) : FreeWidth / 2;
  const int Vertical = std::min(Options.Margin, FreeHeight);
  // 使用扩展算术：JSON 偏移量可以包含任何带符号的 32 位值。
  const int X = int(std::clamp<qint64>(qint64(Horizontal) + Options.OffsetX,
                                     0, FreeWidth));
  const int Y = int(std::clamp<qint64>(qint64(Vertical) + Options.OffsetY,
                                     0, FreeHeight));
  return QRect(Available.topLeft() + QPoint(X, Y), Size);
}

ImU32 WithAlpha(ImU32 Color, float Opacity) {
  return (Color & ~IM_COL32_A_MASK) | (ImU32(255 * Opacity) << IM_COL32_A_SHIFT);
}

QByteArray Percent(int Value) {
  return Value < 0 ? QByteArray("--") : QByteArray::number(Value) + '%';
}

QByteArray FormatRate(double Rate) {
  constexpr const char *Units[] = {" B/s", " KiB/s", " MiB/s", " GiB/s", " TiB/s"};
  int Unit = 0;
  while (Rate >= 1024 && Unit < 4) {
    Rate /= 1024;
    ++Unit;
  }
  return QByteArray::number(Rate, 'f', Unit == 0 ? 0 : 1) + Units[Unit];
}

QByteArray FormatUptime() {
  const quint64 Seconds = GetTickCount64() / 1000;
  const auto Number = [](quint64 Part) { return QByteArray::number(Part).rightJustified(2, '0'); };
  const auto Time = Number((Seconds / 3600) % 24) + ':' + Number((Seconds / 60) % 60) + ':' + Number(Seconds % 60);
  const quint64 Days = Seconds / 86400;
  return Days ? QByteArray::number(Days) + "d " + Time : Time;
}

// 系统卷使用情况。无效的计数器和失败的查询读取为“--”，因此
//岛从未显示捏造的百分比。
QByteArray FormatDiskUsage() {
  wchar_t WindowsDirectory[MAX_PATH]{};
  if (!GetWindowsDirectoryW(WindowsDirectory, MAX_PATH))
    return "--";
  const wchar_t Root[4]{WindowsDirectory[0], L':', L'\\', 0};
  ULARGE_INTEGER Available{}, Total{}, Free{};
  if (!GetDiskFreeSpaceExW(Root, &Available, &Total, &Free) ||
      Total.QuadPart == 0)
    return "--";
  const int Used = int(100.0 * double(Total.QuadPart - Free.QuadPart) /
                           double(Total.QuadPart) + 0.5);
  return QByteArray::number(std::clamp(Used, 0, 100)) + '%';
}

int CountProcesses() {
  const HANDLE Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
  if (Snapshot == INVALID_HANDLE_VALUE)
    return -1;
  PROCESSENTRY32W Entry{};
  Entry.dwSize = sizeof(Entry);
  int Count = 0;
  if (Process32FirstW(Snapshot, &Entry)) {
    do {
      ++Count;
    } while (Process32NextW(Snapshot, &Entry));
  }
  CloseHandle(Snapshot);
  return Count;
}

QByteArray FormatProcessCount(int Count) {
  return Count < 0 ? QByteArray("--") : QByteArray::number(Count);
}

struct IslandText {
  QByteArray Clock, Date, Custom;
  QByteArray Cpu = "--", Memory = "--";
  QByteArray CpuHeadline = "CPU  --", MemoryHeadline = "RAM  --";
  QByteArray Fps = "--", FpsHeadline = "FPS  --", Battery = "--", Network = "--", Uptime = "--";
  QByteArray BatteryHeadline, UptimeHeadline;
  QByteArray Disk = "--", DiskHeadline = "DISK  --";
  QByteArray Process = "--", ProcessHeadline = "PROC  --";
  QByteArray Driver = "--", DriverHeadline = "RING0  --";
  QByteArray FpsLabel, BatteryLabel, NetworkLabel, UptimeLabel;
  QByteArray DiskLabel, ProcessLabel, DriverLabel;
  QByteArray ChargingLabel, Unavailable, DriverOn, DriverOff;
};

class IslandNetworkSampler {
public:
  QByteArray Sample(const QByteArray &Unavailable) {
    if (!Clock.isValid())
      Clock.start();
    MIB_IF_TABLE2 *Entries = nullptr;
    if (GetIfTable2(&Entries) != NO_ERROR || !Entries) {
      Reset();
      return Unavailable;
    }
    const qint64 Now = Clock.nsecsElapsed();
    const std::unique_ptr<MIB_IF_TABLE2, decltype(&FreeMibTable)> Table(Entries, FreeMibTable);
    std::unordered_map<quint64, Counters> Current;
    Current.reserve(Table->NumEntries);
    const qint64 Elapsed = Now - PreviousSample;
    bool Comparable = PreviousSample >= 0 && Elapsed > 0 && Elapsed <= 3 * KNsPerSecond;
    double Down = 0, Up = 0;
    for (ULONG Index = 0; Index < Table->NumEntries; ++Index) {
      const auto &Row = Table->Table[Index];
      if (Row.OperStatus != IfOperStatusUp || Row.Type == IF_TYPE_SOFTWARE_LOOPBACK ||
          Row.Type == IF_TYPE_TUNNEL || Row.TunnelType != TUNNEL_TYPE_NONE)
        continue;
      const quint64 Id = Row.InterfaceLuid.Value;
      Current.emplace(Id, Counters{Row.InOctets, Row.OutOctets});
      const auto It = Previous.find(Id);
      if (It == Previous.end() || Row.InOctets < It->second.In || Row.OutOctets < It->second.Out) {
        Comparable = false;
        continue;
      }
      Down += double(Row.InOctets - It->second.In);
      Up += double(Row.OutOctets - It->second.Out);
    }
    const bool HasAdapters = !Current.empty();
    Comparable &= Current.size() == Previous.size();
    Previous = std::move(Current);
    PreviousSample = Now;
    if (!HasAdapters)
      return Unavailable;
    if (!Comparable)
      return "...";
    const double Factor = double(KNsPerSecond) / Elapsed;
    return QByteArray("RX ") + FormatRate(Down * Factor) + "  TX " + FormatRate(Up * Factor);
  }

  void Reset() {
    Previous.clear();
    PreviousSample = -1;
  }

private:
  struct Counters { quint64 In, Out; };
  QElapsedTimer Clock;
  std::unordered_map<quint64, Counters> Previous;
  qint64 PreviousSample = -1;
};

struct IslandNetworkWork {
  QMutex Mutex;
  IslandNetworkSampler Sampler;
  QByteArray Latest = "--";
  quint64 Generation = 0;
  bool Pending = false;
};

QThreadPool *IslandNetworkWorkerPool() {
  static QThreadPool Pool;
  static const bool Initialized = [] {
    Pool.setMaxThreadCount(1);
    Pool.setExpiryTimeout(30000);
    return true;
  }();
  Q_UNUSED(Initialized);
  return &Pool;
}

QByteArray FormatBattery(const QByteArray &Charging, const QByteArray &Unavailable) {
  SYSTEM_POWER_STATUS Power{};
  if (!GetSystemPowerStatus(&Power) || Power.BatteryLifePercent > 100 ||
      (Power.BatteryFlag != 255 && (Power.BatteryFlag & 128)))
    return Unavailable;
  auto Value = Percent(Power.BatteryLifePercent);
  if (Power.BatteryFlag != 255 && (Power.BatteryFlag & 8))
    Value += QByteArray("  ") + Charging;
  return Value;
}

void DrawFittedText(ImDrawList *Draw, ImVec2 Pos, ImU32 Color,
                    const QByteArray &Text, float Width,
                    const std::function<bool(const ImVec2 &, ImU32, const QString &)> &MsdfDraw = {},
                    const std::function<float(const QString &)> &MeasureMsdf = {}) {
  const QString Unicode = QString::fromUtf8(Text);
  const auto MeasureBitmap = [&](const QString &Value) {
    const QByteArray Utf8 = Value.toUtf8();
    return ImGui::CalcTextSize(Utf8.constData()).x;
  };
  const auto Measure = [&](const QString &Value) {
    return MeasureMsdf ? MeasureMsdf(Value) : MeasureBitmap(Value);
  };
  if (MeasureMsdf && MsdfDraw && Measure(Unicode) <= Width &&
      MsdfDraw(Pos, Color, Unicode))
    return;

  const auto DrawBitmapFitted = [&] {
    if (MeasureBitmap(Unicode) <= Width) {
      Draw->AddText(Pos, Color, Text.constData());
      return;
    }
    const char *End = nullptr;
    const float Limit = Width - ImGui::CalcTextSize("...").x;
    if (Limit <= 0.0f) {
      Draw->AddText(Pos, Color, "...");
      return;
    }
    const ImVec2 Size = ImGui::GetFont()->CalcTextSizeA(ImGui::GetFontSize(), Limit, 0,
                                                        Text.constData(), nullptr, &End);
    Draw->AddText(Pos, Color, Text.constData(), End);
    Draw->AddText({Pos.x + Size.x, Pos.y}, Color, "...");
  };

  if (MeasureMsdf && MsdfDraw) {
    QTextBoundaryFinder Boundaries(QTextBoundaryFinder::Grapheme, Unicode);
    std::vector<qsizetype> Ends{0};
    Boundaries.toStart();
    for (qsizetype End = Boundaries.toNextBoundary(); End >= 0; End = Boundaries.toNextBoundary())
      Ends.push_back(End);
    const QString Ellipsis(QChar(0x2026));
    QString Best = Ellipsis;
    size_t First = 1, Last = Ends.size();
    while (First < Last) {
      const size_t Mid = First + (Last - First) / 2;
      const QString Candidate = Unicode.left(Ends[Mid]) + Ellipsis;
      if (Measure(Candidate) <= Width)
        First = Mid + 1;
      else
        Last = Mid;
    }
    if (First > 1)
      Best = Unicode.left(Ends[First - 1]) + Ellipsis;
    if (MsdfDraw(Pos, Color, Best))
      return;
  }
  DrawBitmapFitted();
}

void DrawMeter(ImDrawList *Draw, float X, float Y, float Width, const char *Name,
               int Value, const QByteArray &Number, ImU32 Color, float Fade,
               const std::function<bool(const ImVec2 &, ImU32, const QString &)> &MsdfDraw,
               const std::function<float(const QString &)> &MsdfMeasure) {
  const ImU32 LabelColor = WithAlpha(IM_COL32_WHITE, Fade * 0.72f);
  const ImU32 ValueColor = WithAlpha(Color, Fade);
  const QString Label = QString::fromLatin1(Name);
  if (!MsdfDraw || !MsdfDraw({X, Y}, LabelColor, Label))
    Draw->AddText({X, Y}, LabelColor, Name);
  const QString ValueText = QString::fromUtf8(Number);
  const float ValueWidth = MsdfMeasure ? MsdfMeasure(ValueText) : ImGui::CalcTextSize(Number.constData()).x;
  const ImVec2 ValuePos(X + Width - ValueWidth, Y);
  if (!MsdfDraw || !MsdfDraw(ValuePos, ValueColor, ValueText))
    Draw->AddText(ValuePos, ValueColor, Number.constData());
  const float BarY = Y + 18;
  Draw->AddRectFilled({X, BarY}, {X + Width, BarY + 3},
                      WithAlpha(IM_COL32_WHITE, Fade * 0.13f), 1.5f);
  if (Value > 0)
    Draw->AddRectFilled({X, BarY}, {X + Width * Value / 100.0f, BarY + 3},
                        WithAlpha(Color, Fade), 1.5f);
}

void DrawTrackLine(ImDrawList *Draw, ImVec2 Position, ImU32 Color,
                   const QString &Text, float Width,
                   const std::function<bool(const ImVec2 &, ImU32, const QString &)> &MsdfDraw) {
  const QByteArray Encoded = Text.toUtf8();
  if (MsdfDraw) {
    const QString Unicode = Text;
    if (ImGui::CalcTextSize(Encoded.constData()).x <= Width &&
        MsdfDraw(Position, Color, Unicode))
      return;
    QTextBoundaryFinder Boundaries(QTextBoundaryFinder::Grapheme, Unicode);
    std::vector<qsizetype> Ends{0};
    Boundaries.toStart();
    for (qsizetype End = Boundaries.toNextBoundary(); End >= 0;
         End = Boundaries.toNextBoundary())
      Ends.push_back(End);
    const QString Ellipsis(QChar(0x2026));
    QString Best = Ellipsis;
    size_t First = 1, Last = Ends.size();
    while (First < Last) {
      const size_t Mid = First + (Last - First) / 2;
      const QString Candidate = Unicode.left(Ends[Mid]) + Ellipsis;
      if (ImGui::CalcTextSize(Candidate.toUtf8().constData()).x <= Width) {
        First = Mid + 1;
      } else {
        Last = Mid;
      }
    }
    if (First > 1)
      Best = Unicode.left(Ends[First - 1]) + Ellipsis;
    if (MsdfDraw(Position, Color, Best))
      return;
  }
  const char *End = nullptr;
  const float Limit = Width - ImGui::CalcTextSize("...").x;
  if (Limit <= 0.0f) {
    Draw->AddText(Position, Color, "...");
    return;
  }
  const ImVec2 Size = ImGui::GetFont()->CalcTextSizeA(
      ImGui::GetFontSize(), Limit, 0, Encoded.constData(), nullptr, &End);
  Draw->AddText(Position, Color, Encoded.constData(), End);
  Draw->AddText({Position.x + Size.x, Position.y}, Color, "...");
}

void DrawLyricLine(ImDrawList *Draw, ImVec2 Position, float Size, ImU32 BaseColor,
                   ImU32 SungColor, const QString &Line, qsizetype Start,
                   qsizetype End, double Progress, float Left, float Right,
                   const std::function<bool(const ImVec2 &, float, ImU32, const QString &)> &MsdfDraw,
                   const std::function<float(float, const QString &)> &MsdfMeasure) {
  const auto Width = [&](const QString &Text) {
    return MsdfMeasure ? MsdfMeasure(Size, Text)
                       : ImGui::CalcTextSize(Text.toUtf8().constData()).x;
  };
  const qsizetype SafeStart = std::clamp<qsizetype>(Start, 0, Line.size());
  const qsizetype SafeEnd = std::clamp<qsizetype>(End, SafeStart, Line.size());
  const QString Prefix = Line.left(SafeStart);
  const QString Grapheme = Line.mid(SafeStart, SafeEnd - SafeStart);
  const float FullWidth = Width(Line);
  const float ViewWidth = std::max(1.0f, Right - Left - 48.0f);
  const float Follow = std::clamp(Width(Prefix) - ViewWidth * 0.34f,
                                  0.0f, std::max(0.0f, FullWidth - ViewWidth));
  const ImVec2 TextPos(Left + 33.0f - Follow, Position.y);
  const QByteArray Encoded = Line.toUtf8();
  Draw->PushClipRect({Left + 33, Position.y - 2},
                     {Right - 15, Position.y + 22}, true);
  if (!MsdfDraw || !MsdfDraw(TextPos, Size, BaseColor, Line))
    Draw->AddText(TextPos, BaseColor, Encoded.constData());
  const float ClipX = TextPos.x + Width(Prefix) +
      Width(Grapheme) * float(std::clamp(Progress, 0.0, 1.0));
  Draw->PushClipRect({Left + 33, Position.y - 2},
                     {ClipX, Position.y + 22}, true);
  if (!MsdfDraw || !MsdfDraw(TextPos, Size, SungColor, Line))
    Draw->AddText(TextPos, SungColor, Encoded.constData());
  Draw->PopClipRect();
  Draw->PopClipRect();
}

void DrawIsland(const IslandOptions &Options, const QRectF &Pill, float Expansion,
                const IslandText &Text, int Cpu, int Memory,
                const std::array<int, 48> &CpuHistory, const std::array<int, 48> &MemoryHistory,
                const MusicLyricsFrame &Lyrics,
                const std::function<bool(const ImVec2 &, float, ImU32, const QString &)> &MsdfDraw = {},
                const std::function<float(float, const QString &)> &MsdfMeasure = {}) {
  ImDrawList *Draw = ImGui::GetBackgroundDrawList();
  const auto MeasureTextWidth = [&](const QByteArray &Utf8, float Size) {
    const QString Value = QString::fromUtf8(Utf8);
    if (MsdfMeasure) return MsdfMeasure(Size, Value);
    return ImGui::CalcTextSize(Utf8.constData()).x;
  };
  const auto AddText = [&](ImVec2 Position, ImU32 Color, const QString &Value, float Size = -1.f) {
    if (MsdfDraw && MsdfDraw(Position, Size > 0 ? Size : ImGui::GetFontSize(), Color, Value))
      return;
    const QByteArray Utf8 = Value.toUtf8();
    Draw->AddText(Position, Color, Utf8.constData());
  };
  const float Left = float(Pill.left());
  const float Right = float(Pill.right());
  const ImVec2 Start(Left, float(Pill.top()));
  const ImVec2 End(Right, float(Pill.bottom()));
  const float Radius = std::min(23.0f, float(Pill.height()) * 0.5f);
  Draw->AddRectFilled({Start.x, Start.y + 2}, {End.x, End.y + 2},
                      IM_COL32(0, 0, 0, 52), Radius);
  Draw->AddRectFilled(Start, End, WithAlpha(IM_COL32(9, 14, 23, 255), Options.Opacity / 100.f), Radius);
  Draw->AddRect(Start, End, IM_COL32(55, 104, 148, 95), Radius);

  const QByteArray *Headline = &Text.Clock;
  ImU32 Accent = KClockColor;
  switch (Options.Compact) {
  case Face::Clock: break;
  case Face::Cpu: Headline = &Text.CpuHeadline; Accent = KCpuColor; break;
  case Face::Memory: Headline = &Text.MemoryHeadline; Accent = KMemoryColor; break;
  case Face::FrameRate: Headline = &Text.FpsHeadline; Accent = KFpsColor; break;
  case Face::Text: Headline = &Text.Custom; Accent = KTextColor; break;
  case Face::Battery: Headline = &Text.BatteryHeadline; Accent = KBatteryColor; break;
  case Face::Network: Headline = &Text.Network; Accent = KNetworkColor; break;
  case Face::Uptime: Headline = &Text.UptimeHeadline; Accent = KUptimeColor; break;
  case Face::Disk: Headline = &Text.DiskHeadline; Accent = KDiskColor; break;
  case Face::Processes: Headline = &Text.ProcessHeadline; Accent = KProcessColor; break;
  case Face::Driver: Headline = &Text.DriverHeadline; Accent = KDriverColor; break;
  case Face::Lyrics:
    Accent = KLyricsColor;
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
  const float Fade = std::clamp((Expansion - KDetailsThreshold) / (1.0f - KDetailsThreshold), 0.0f, 1.0f);
  ImGui::PushFont(nullptr, 16.0f);
  if (Options.Compact == Face::Lyrics) {
    const float LyricLeft = Lyrics.Estimated ? Left + 59.0f : Left + 33.0f;
    if (Lyrics.Estimated && !Lyrics.Line.isEmpty()) {
      const QByteArray Estimate = TranslateText("EST").toUtf8();
      ImGui::PushFont(nullptr, 10.0f);
      Draw->AddText({Left + 34, RowY - 3}, KLyricsColor, Estimate.constData());
      ImGui::PopFont();
    }
    if (Lyrics.Line.isEmpty() && !Lyrics.Status.isEmpty()) {
      DrawFittedText(Draw, {Left + 33, RowY - 8}, KLyricsColor,
                     TranslateText(Lyrics.Status).toUtf8(), Right - Left - 48);
    } else if (!Lyrics.Line.isEmpty()) {
      DrawLyricLine(Draw, {LyricLeft, RowY - 8}, 16.0f,
                    WithAlpha(IM_COL32(195, 207, 220, 255), 0.58f),
                    IM_COL32_WHITE, Lyrics.Line, Lyrics.HighlightStart,
                    Lyrics.HighlightEnd, Lyrics.Progress,
                    LyricLeft - 33.0f, Right,
                    MsdfDraw, MsdfMeasure);
    }
  } else if (Options.Compact == Face::Text) {
    const auto DrawCallback = MsdfDraw ? std::function<bool(const ImVec2 &, ImU32, const QString &)>(
        [&](const ImVec2 &Position, ImU32 Color, const QString &Value) {
          return MsdfDraw(Position, 16.0f, Color, Value);
        }) : std::function<bool(const ImVec2 &, ImU32, const QString &)>{};
    DrawFittedText(Draw, {Left + 33, RowY - 8}, IM_COL32_WHITE,
                   *Headline, Right - Left - 48, DrawCallback,
                   MsdfMeasure ? std::function<float(const QString &)>([&](const QString &Value) { return MsdfMeasure(16.0f, Value); }) : std::function<float(const QString &)>{});
  } else {
    const float HeadlineWidth = MeasureTextWidth(*Headline, 16.0f);
    const float AvailableTextWidth = Right - Left - 48;
    const ImVec2 HeadlinePos(HeadlineWidth <= AvailableTextWidth ? Right - 15 - HeadlineWidth : Left + 33, RowY - 8);
    const auto DrawCallback = MsdfDraw ? std::function<bool(const ImVec2 &, ImU32, const QString &)>(
        [&](const ImVec2 &Position, ImU32 Color, const QString &Value) {
          return MsdfDraw(Position, 16.0f, Color, Value);
        }) : std::function<bool(const ImVec2 &, ImU32, const QString &)>{};
    if (HeadlineWidth <= AvailableTextWidth) {
      const QString Value = QString::fromUtf8(*Headline);
      if (!MsdfDraw || !MsdfDraw(HeadlinePos, 16.0f, IM_COL32_WHITE, Value))
        Draw->AddText(HeadlinePos, IM_COL32_WHITE, Headline->constData());
    } else {
      DrawFittedText(Draw, HeadlinePos, IM_COL32_WHITE, *Headline, AvailableTextWidth,
                     DrawCallback,
                     MsdfMeasure ? std::function<float(const QString &)>([&](const QString &Value) { return MsdfMeasure(16.0f, Value); }) : std::function<float(const QString &)>{});
    }
    if (Fade > 0 && Options.Compact != Face::FrameRate && Options.Compact != Face::Battery &&
        Options.Compact != Face::Network && Options.Compact != Face::Uptime &&
        Options.Compact != Face::Disk && Options.Compact != Face::Processes &&
        Options.Compact != Face::Driver &&
        HeadlineWidth + MeasureTextWidth(QByteArray("AegisNT"), 16.0f) + 12 < AvailableTextWidth)
      AddText({Left + 33, RowY - 8}, WithAlpha(IM_COL32_WHITE, Fade), QStringLiteral("AegisNT"), 16.0f);
  }
  ImGui::PopFont();
  if (Fade <= 0)
    return;
  Draw->PushClipRect({Left + 12, 30}, {Right - 12, End.y - 5}, true);
  ImGui::PushFont(nullptr, 13.0f);
  float Y = 32;
  if (Options.Date) {
    AddText({Left + 18, Y}, WithAlpha(IM_COL32(175, 188, 205, 255), Fade), QString::fromUtf8(Text.Date));
    Y += 20;
  }
  const float Width = Right - Left - 36;
  const float MeterWidth = Options.Cpu && Options.Memory ? (Width - 18) * 0.5f : Width;
  if (Options.Cpu)
    DrawMeter(Draw, Left + 18, Y + 3, MeterWidth, "CPU", Cpu, Text.Cpu, KCpuColor, Fade, MsdfDraw ?
        std::function<bool(const ImVec2 &, ImU32, const QString &)>([&](const ImVec2 &P, ImU32 C, const QString &V) { return MsdfDraw(P, 13.0f, C, V); }) : std::function<bool(const ImVec2 &, ImU32, const QString &)>{},
        MsdfMeasure ? std::function<float(const QString &)>([&](const QString &V) { return MsdfMeasure(13.0f, V); }) : std::function<float(const QString &)>{});
  if (Options.Memory)
    DrawMeter(Draw, Right - 18 - MeterWidth, Y + 3, MeterWidth, "RAM", Memory, Text.Memory, KMemoryColor, Fade, MsdfDraw ?
        std::function<bool(const ImVec2 &, ImU32, const QString &)>([&](const ImVec2 &P, ImU32 C, const QString &V) { return MsdfDraw(P, 13.0f, C, V); }) : std::function<bool(const ImVec2 &, ImU32, const QString &)>{},
        MsdfMeasure ? std::function<float(const QString &)>([&](const QString &V) { return MsdfMeasure(13.0f, V); }) : std::function<float(const QString &)>{});
  if (Options.History) {
    const auto Graph = [&](float X, const std::array<int, 48> &History, ImU32 Color) {
      const float Bottom = Y + 52;
      Draw->AddLine({X, Bottom}, {X + MeterWidth, Bottom}, WithAlpha(IM_COL32_WHITE, Fade * .1f));
      std::array<ImVec2, 48> Points;
      int Count = 0;
      const auto Stroke = [&] {
        if (Count > 1) Draw->AddPolyline(Points.data(), Count, WithAlpha(Color, Fade), ImDrawFlags_None, 1.4f);
        Count = 0;
      };
      for (int I = 0; I < int(History.size()); ++I) {
        if (History[I] < 0) { Stroke(); continue; }
        Points[Count++] = {X + I * MeterWidth / 47, Bottom - History[I] * .22f};
      }
      Stroke();
    };
    if (Options.Cpu) Graph(Left + 18, CpuHistory, KCpuColor);
    if (Options.Memory) Graph(Right - 18 - MeterWidth, MemoryHistory, KMemoryColor);
  }
  if (Options.Cpu || Options.Memory)
    Y += 36 + (Options.History ? 28 : 0);
  const auto DetailRow = [&](const QByteArray &Label, const QByteArray &Value, ImU32 Color) {
    const ImU32 LabelColor = WithAlpha(IM_COL32_WHITE, Fade * .72f);
    const ImU32 ValueColor = WithAlpha(Color, Fade);
    const QString LabelText = QString::fromUtf8(Label);
    const QString ValueText = QString::fromUtf8(Value);
    const float LabelWidth = MeasureTextWidth(Label, 13.0f);
    const float ValueWidth = MeasureTextWidth(Value, 13.0f);
    const float ValueLeft = Left + 28 + LabelWidth;
    const ImVec2 LabelPos(Left + 18, Y + 3);
    if (!MsdfDraw || !MsdfDraw(LabelPos, 13.0f, LabelColor, LabelText))
      Draw->AddText(LabelPos, LabelColor, Label.constData());
    if (Right - 18 - ValueWidth >= ValueLeft) {
      const ImVec2 ValuePos(Right - 18 - ValueWidth, Y + 3);
      if (!MsdfDraw || !MsdfDraw(ValuePos, 13.0f, ValueColor, ValueText))
        Draw->AddText(ValuePos, ValueColor, Value.constData());
    } else if (Right - 18 - ValueLeft >= 20) {
      const auto DrawCallback = MsdfDraw ? std::function<bool(const ImVec2 &, ImU32, const QString &)>(
          [&](const ImVec2 &Position, ImU32 TextColor, const QString &Fitted) {
            return MsdfDraw(Position, 13.0f, TextColor, Fitted);
          }) : std::function<bool(const ImVec2 &, ImU32, const QString &)>{};
      DrawFittedText(Draw, {ValueLeft, Y + 3}, ValueColor, Value, Right - 18 - ValueLeft,
                     DrawCallback,
                     MsdfMeasure ? std::function<float(const QString &)>([&](const QString &Fitted) { return MsdfMeasure(13.0f, Fitted); }) : std::function<float(const QString &)>{});
    }
    Y += KDetailRowHeight;
  };
  if (Options.Compact == Face::Lyrics && Lyrics.Active) {
    const QString Track = Lyrics.Artist.isEmpty()
        ? Lyrics.Title : Lyrics.Title + QStringLiteral(" - ") + Lyrics.Artist;
    const auto DrawSmall = MsdfDraw
        ? std::function<bool(const ImVec2 &, ImU32, const QString &)>(
              [&](const ImVec2 &Position, ImU32 Color, const QString &Value) {
                return MsdfDraw(Position, 13.0f, Color, Value);
              })
        : std::function<bool(const ImVec2 &, ImU32, const QString &)>{};
    DrawTrackLine(Draw, {Left + 18, Y + 1}, WithAlpha(IM_COL32_WHITE, Fade),
                  Track, Right - Left - 36, DrawSmall);
    Y += KDetailRowHeight;
    const QString Next = Lyrics.Estimated
        ? TranslateText("Estimated · ") + Lyrics.NextLine : Lyrics.NextLine;
    DrawTrackLine(Draw, {Left + 18, Y + 1},
                  WithAlpha(KLyricsColor, Fade * 0.78f), Next,
                  Right - Left - 36, DrawSmall);
    Y += KDetailRowHeight;
  }
  if (Options.Fps) DetailRow(Text.FpsLabel, Text.Fps, KFpsColor);
  if (Options.Battery) DetailRow(Text.BatteryLabel, Text.Battery, KBatteryColor);
  if (Options.Network) DetailRow(Text.NetworkLabel, Text.Network, KNetworkColor);
  if (Options.Uptime) DetailRow(Text.UptimeLabel, Text.Uptime, KUptimeColor);
  ImGui::PopFont();
  Draw->PopClipRect();
}

} // 匿名命名空间

IslandOptions IslandOptions::FromJson(const QJsonObject &Object) {
  IslandOptions Result;
  Result.Scale = std::clamp(Object.value("Scale").toInt(Result.Scale), MinScale, MaxScale);
  const QString Mode = Object.value("CompactContent").toString();
  if (Mode == "clock") Result.Compact = Face::Clock;
  else if (Mode == "cpu") Result.Compact = Face::Cpu;
  else if (Mode == "memory") Result.Compact = Face::Memory;
  else if (Mode == "text") Result.Compact = Face::Text;
  else if (Mode == "fps") Result.Compact = Face::FrameRate;
  else if (Mode == "battery") Result.Compact = Face::Battery;
  else if (Mode == "network") Result.Compact = Face::Network;
  else if (Mode == "uptime") Result.Compact = Face::Uptime;
  Result.Text = Object.value("CustomText").toString().left(MaxTextLength).simplified();
  Result.Seconds = Object.value("ShowSeconds").toBool(Result.Seconds);
  Result.Date = Object.value("ShowDate").toBool(Result.Date);
  Result.Cpu = Object.value("ShowCpu").toBool(Result.Cpu);
  Result.Memory = Object.value("ShowMemory").toBool(Result.Memory);
  Result.Fps = Object.value("ShowFps").toBool(Result.Fps);
  Result.Battery = Object.value("ShowBattery").toBool(Result.Battery);
  Result.Network = Object.value("ShowNetwork").toBool(Result.Network);
  Result.Uptime = Object.value("ShowUptime").toBool(Result.Uptime);
  Result.MusicLyricsEnabled =
      Object.value("MusicLyricsEnabled").toBool(Result.MusicLyricsEnabled);
  Result.LyricsOffsetMs =
      std::clamp(Object.value("LyricsOffsetMs").toInt(Result.LyricsOffsetMs),
                 -3000, 3000);
  Result.Alignment = std::clamp(Object.value("Alignment").toInt(Result.Alignment), 0, 2);
  Result.Margin = std::clamp(Object.value("Margin").toInt(Result.Margin), 0, 160);
  Result.OffsetX = Object.value("OffsetX").toInt(Result.OffsetX);
  Result.OffsetY = Object.value("OffsetY").toInt(Result.OffsetY);
  Result.Opacity = std::clamp(Object.value("Opacity").toInt(Result.Opacity), 40, 100);
  Result.HoverExpand = Object.value("HoverExpand").toBool(Result.HoverExpand);
  Result.AlwaysExpanded = Object.value("AlwaysExpanded").toBool(Result.AlwaysExpanded);
  Result.Motion = Object.value("Motion").toBool(Result.Motion);
  Result.History = Object.value("History").toBool(Result.History);
  return Result;
}

class DynamicIsland::Renderer : public ImGuiFrameRenderer {
public:
  Renderer() {
    CpuHistory.fill(-1);
    MemoryHistory.fill(-1);
    RefreshLabels();
  }

  bool Pending() const { return HasPendingReadback(); }
  qint64 TextDeadline() const { return NextTextNs; }

  void SetRedrawCallback(std::function<void()> Callback) {
    RedrawCallback = Callback;
    SetMsdfReadyCallback(std::move(Callback));
  }

  bool UsesMsdf() const { return ImGuiFrameRenderer::UsesMsdfText(); }

  float Measure(float Size, const QString &Text) {
    return MeasureMsdfText(Size, Text);
  }

  bool DrawMsdf(ImDrawList *Draw, const ImVec2 &Position, float Size,
                ImU32 Color, const QString &Text) {
    return DrawMsdfText(Draw, Position, Size, Color, Text);
  }

  bool Collect(QImage &Image) {
    if (!Pending()) return true;
    auto Result = CollectFrame();
    if (Result.Failed) return false;
    if (!Result.Ready) return true;
    if (!Result.Image.isNull()) {
      Image = std::move(Result.Image);
    }
    return true;
  }

  bool Render(QSize Pixels, const IslandLayout &Layout, const IslandOptions &Options,
              const MusicLyricsFrame &Lyrics, float Expansion, float Delta,
              bool Sync, QImage &Image,
              bool &Accepted) {
    const auto Draw = [&] {
      const bool UseMsdf = UsesMsdf();
      const auto DrawText = UseMsdf ? std::function<bool(const ImVec2 &, float, ImU32, const QString &)>(
          [this](const ImVec2 &Position, float Size, ImU32 Color, const QString &Value) {
            return DrawMsdf(ImGui::GetBackgroundDrawList(), Position, Size, Color, Value);
          }) : std::function<bool(const ImVec2 &, float, ImU32, const QString &)>{};
      const auto MeasureText = UseMsdf ? std::function<float(float, const QString &)>(
          [this](float Size, const QString &Value) { return Measure(Size, Value); })
          : std::function<float(float, const QString &)>{};
      DrawIsland(Options, Layout.Capsule(Expansion), Expansion, Text, Cpu, Memory,
                 CpuHistory, MemoryHistory, Lyrics, DrawText, MeasureText);
    };
    if (Sync) {
      Image = Frame(Pixels, Layout.Canvas, Delta, Draw);
      if (Image.isNull()) return false;
      Accepted = true;
      return true;
    }
    const auto Result = FrameNonBlocking(Pixels, Layout.Canvas, Delta, Draw);
    Accepted = Result.Submitted;
    return !Result.Failed;
  }

  bool UpdateText(const IslandOptions &Options, bool Details, bool FpsVisible,
                  qint64 NowNs, bool Invalidate) {
    bool Changed = false;
    NextTextNs = KNoDeadline;
    const bool ClockVisible = Options.Compact == Face::Clock;
    const bool DateVisible = Details && Options.Date;
    if ((ClockVisible || DateVisible) &&
        (Invalidate || DateVisible != DateWasVisible || NowNs >= WallRefreshNs)) {
      const QDateTime Now = QDateTime::currentDateTime();
      const auto Time = Now.time();
      const int WallIntervalMs = ClockVisible && Options.Seconds ? 1'000 : 60'000;
      WallRefreshNs = NowNs + (WallIntervalMs - Time.msecsSinceStartOfDay() % WallIntervalMs) * KNsPerMs;
      if (ClockVisible) {
        const qint64 Tick = Now.toSecsSinceEpoch() / (Options.Seconds ? 1 : 60);
        if (Invalidate || ClockTick != Tick || Time.hour() != ClockHour || Time.minute() != ClockMinute) {
          ClockTick = Tick;
          ClockHour = Time.hour();
          ClockMinute = Time.minute();
          Changed |= Replace(Text.Clock, Time.toString(Options.Seconds ? "HH:mm:ss" : "HH:mm").toLatin1());
        }
      }
      if (DateVisible && (Invalidate || Date != Now.date())) {
        Date = Now.date();
        const QString Day = QLocale::c().dayName(Date.dayOfWeek(), QLocale::LongFormat);
        Changed |= Replace(Text.Date, (Date.toString(Qt::ISODate) + QStringLiteral("  \u00b7  ") +
                                      TranslateText(Day)).toUtf8());
      }
    }
    DateWasVisible = DateVisible;
    if (ClockVisible || DateVisible)
      NextTextNs = WallRefreshNs;
    if (Invalidate && Options.Compact == Face::Text)
      Changed |= Replace(Text.Custom, Options.Text.isEmpty() ? QByteArray("AegisNT") : Options.Text.toUtf8());

    const bool CpuVisible = Options.Compact == Face::Cpu || (Details && Options.Cpu);
    if (CpuVisible && SampleDue(CpuSampleNs, NowNs)) {
      const int Value = CpuSampler.Sample();
      if (Value != Cpu) {
        Cpu = Value;
        Text.Cpu = Percent(Cpu);
        Text.CpuHeadline = "CPU  " + Text.Cpu;
        Changed = true;
      }
      if (Options.Cpu && Options.History)
        Changed |= PushHistory(CpuHistory, Value) && Details;
    } else if (!CpuVisible && CpuSampleNs >= 0) {
      CpuSampler = {};
      CpuSampleNs = -1;
      Cpu = -1;
      Text.Cpu = "--";
      Text.CpuHeadline = "CPU  --";
    }
    const bool MemoryVisible = Options.Compact == Face::Memory || (Details && Options.Memory);
    if (MemoryVisible && SampleDue(MemorySampleNs, NowNs)) {
      MEMORYSTATUSEX Status{};
      Status.dwLength = sizeof(Status);
      const int Value = GlobalMemoryStatusEx(&Status) ? int(Status.dwMemoryLoad) : -1;
      if (Value != Memory) {
        Memory = Value;
        Text.Memory = Percent(Memory);
        Text.MemoryHeadline = "RAM  " + Text.Memory;
        Changed = true;
      }
      if (Options.Memory && Options.History)
        Changed |= PushHistory(MemoryHistory, Value) && Details;
    }
    const bool BatteryVisible = Options.Compact == Face::Battery || (Details && Options.Battery);
    if (BatteryVisible && SampleDue(BatterySampleNs, NowNs)) {
      Changed |= Replace(Text.Battery, FormatBattery(Text.ChargingLabel, Text.Unavailable));
      Text.BatteryHeadline = Text.BatteryLabel + "  " + Text.Battery;
    }
    const bool NetworkVisible = Options.Compact == Face::Network || (Details && Options.Network);
    if (NetworkVisible) {
      if (SampleDue(NetworkSampleNs, NowNs))
        RequestNetworkSample(Text.Unavailable);
      QMutexLocker Lock(&NetworkWork->Mutex);
      Changed |= Replace(Text.Network, NetworkWork->Latest);
    } else if (!NetworkVisible && NetworkSampleNs >= 0) {
      NetworkSampleNs = -1;
      {
        QMutexLocker Lock(&NetworkWork->Mutex);
        ++NetworkWork->Generation;
        NetworkWork->Latest = "--";
      }
      Text.Network = "--";
    }
    const bool UptimeVisible = Options.Compact == Face::Uptime || (Details && Options.Uptime);
    if (UptimeVisible && SampleDue(UptimeSampleNs, NowNs)) {
      Changed |= Replace(Text.Uptime, FormatUptime());
      Text.UptimeHeadline = Text.UptimeLabel + "  " + Text.Uptime;
    }
    const QByteArray PreviousFps = Text.Fps;
    const QByteArray PreviousFpsHeadline = Text.FpsHeadline;
    if (FpsVisible != MeasureFps) {
      MeasureFps = FpsVisible;
      Changed |= ResetStats();
    }
    Changed |= Text.Fps != PreviousFps || Text.FpsHeadline != PreviousFpsHeadline;
    return Changed;
  }

  void RefreshLabels() {
    Text.FpsLabel = TranslateText("Island FPS").toUtf8();
    Text.BatteryLabel = TranslateText("Battery level").toUtf8();
    Text.NetworkLabel = TranslateText("Network").toUtf8();
    Text.UptimeLabel = TranslateText("Uptime").toUtf8();
    const QByteArray Charging = TranslateText("Charging").toUtf8();
    const QByteArray Unavailable = TranslateText("Unavailable").toUtf8();
    {
      QMutexLocker Lock(&NetworkWork->Mutex);
      ++NetworkWork->Generation;
      if (NetworkWork->Latest == Text.Unavailable)
        NetworkWork->Latest = Unavailable;
    }
    if (Text.Network == Text.Unavailable)
      Text.Network = Unavailable;
    if (Text.ChargingLabel != Charging || Text.Unavailable != Unavailable)
      BatterySampleNs = -1;
    Text.ChargingLabel = Charging;
    Text.Unavailable = Unavailable;
    Text.BatteryHeadline = Text.BatteryLabel + "  " + Text.Battery;
    Text.UptimeHeadline = Text.UptimeLabel + "  " + Text.Uptime;
  }

  void InvalidateIslandReadbacks() { ImGuiFrameRenderer::InvalidateReadbacks(); }

  bool RecordPaint(qint64 Now) {
    if (!MeasureFps) return false;
    if (!FrameTimes.empty() && Now - FrameTimes.back() >= KFpsWindowNs)
      return ResetStats();
    FrameTimes.push_back(Now);
    while (FrameTimes.size() > 1 && Now - FrameTimes.front() > KFpsWindowNs)
      FrameTimes.pop_front();
    const qint64 Span = Now - FrameTimes.front();
    if (Span < KFpsMinimumSpanNs ||
        (LastFpsRefreshNs >= 0 && Now - LastFpsRefreshNs < KFpsUpdateNs))
      return false;

    const double Interval = double(Span) / (FrameTimes.size() - 1);
    const QByteArray Rate = QByteArray::number(KNsPerSecond / Interval, 'f', 1);
    const QByteArray Ms = QByteArray::number(Interval / KNsPerMs, 'f', 1);
    if (Replace(Text.Fps, Rate + "  \xc2\xb7  " + Ms + " ms")) {
      Text.FpsHeadline = "FPS  " + Text.Fps;
    }
    LastFpsRefreshNs = Now;
    NextTextNs = std::min(NextTextNs, LastFpsRefreshNs + KFpsUpdateNs);
    return true;
  }

private:
  void RequestNetworkSample(const QByteArray &Unavailable) {
    const auto State = NetworkWork;
    quint64 Generation = 0;
    {
      QMutexLocker Lock(&State->Mutex);
      if (State->Pending)
        return;
      State->Pending = true;
      Generation = State->Generation;
    }
    const auto Ready = RedrawCallback;
    IslandNetworkWorkerPool()->start(QRunnable::create(
        [State, Generation, Unavailable, Ready] {
          QByteArray Value = State->Sampler.Sample(Unavailable);
          {
            QMutexLocker Lock(&State->Mutex);
            State->Pending = false;
            if (State->Generation != Generation) {
              State->Sampler.Reset();
              return;
            }
            if (!Replace(State->Latest, std::move(Value)))
              return;
          }
          if (auto *Application = QCoreApplication::instance(); Application && Ready) {
            QMetaObject::invokeMethod(Application, [State, Generation, Ready] {
              {
                QMutexLocker Lock(&State->Mutex);
                if (State->Generation != Generation)
                  return;
              }
              Ready();
            }, Qt::QueuedConnection);
          }
        }));
  }

  static bool Replace(QByteArray &Current, QByteArray Value) {
    if (Current == Value) return false;
    Current = std::move(Value);
    return true;
  }

  bool SampleDue(qint64 &Previous, qint64 Now) {
    const bool Due = Previous < 0 || Now - Previous >= KNsPerSecond;
    if (Due) Previous = Now;
    NextTextNs = std::min(NextTextNs, Previous + KNsPerSecond);
    return Due;
  }

  static bool PushHistory(std::array<int, 48> &History, int Value) {
    if (std::all_of(History.begin(), History.end(), [Value](int Entry) { return Entry == Value; }))
      return false;
    std::move(History.begin() + 1, History.end(), History.begin());
    History.back() = Value;
    return true;
  }

  bool ResetStats() {
    FrameTimes.clear();
    LastFpsRefreshNs = -1;
    bool Changed = Replace(Text.Fps, "--  \xc2\xb7  -- ms");
    Changed |= Replace(Text.FpsHeadline, "FPS  " + Text.Fps);
    return Changed;
  }

  CpuUsageSampler CpuSampler;
  std::shared_ptr<IslandNetworkWork> NetworkWork =
      std::make_shared<IslandNetworkWork>();
  std::function<void()> RedrawCallback;
  IslandText Text;
  std::deque<qint64> FrameTimes;
  QDate Date;
  qint64 NextTextNs = KNoDeadline, WallRefreshNs = 0;
  qint64 LastFpsRefreshNs = -1, ClockTick = -1;
  qint64 CpuSampleNs = -1, MemorySampleNs = -1, BatterySampleNs = -1;
  qint64 NetworkSampleNs = -1, UptimeSampleNs = -1;
  int ClockHour = -1, ClockMinute = -1;
  int Cpu = -1, Memory = -1;
  bool MeasureFps = false, DateWasVisible = false;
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
  LyricsService = std::make_unique<MusicLyricsService>();
  LyricsStatus = LyricsService->Diagnostic();
  connect(LyricsService.get(), &MusicLyricsService::Changed, this,
          [this] { RefreshLyrics(); });
  Timer.setTimerType(Qt::PreciseTimer);
  Timer.setSingleShot(true);
  FrameResumeTimer.setTimerType(Qt::PreciseTimer);
  FrameResumeTimer.setSingleShot(true);
  FrameResumeTimer.setInterval(KFrameResumeInterval);
  connect(&FrameResumeTimer, &QTimer::timeout, this, [this] {
    // 单次定时器在这里已经处于非活动状态；即使没有油漆也能恢复。
    if (Graphics)
      Timer.start(0);
  });
  connect(qGuiApp, &QGuiApplication::primaryScreenChanged, this,
      [this](QScreen *Screen) {
        if (Screen && screen() != Screen)
          setScreen(Screen);
        BindScreenSignals(Screen);
        QueueRedraw();
      });
  const QPointer<DynamicIsland> Guard(this);
  ApplicationContext().AccountSessionListeners.push_back([Guard] {
    if (!Guard)
      return false;
    // 立即撤销；在帐户回调后在事件循环上授予。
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
    if (FrameResumeTimer.isActive()) {
      // 帧传送门始终有自己的看门狗。不要在这里旋转；
      // PaintEvent 或看门狗将恢复 UpdateFrame。
      return;
    }
    if (!UpdateFrame())
      ReportFailure();
  });
}

DynamicIsland::~DynamicIsland() = default;

void DynamicIsland::SetFrame(QImage Image) {
  Frame = std::move(Image);
  if (Frame.isNull()) {
    FramePendingPaint = false;
    return;
  }
  FramePendingPaint = true;
  update();
}

void DynamicIsland::SetOptions(const IslandOptions &Value) {
  RequestedAppearance = Value;
  ApplyPremiumAccess();
  if (LyricsService && (Enabled || PreviewClock.isValid()))
    LyricsService->SetEnabled(RequestedAppearance.MusicLyricsEnabled);
  RefreshLyrics();
}

void DynamicIsland::RefreshRenderer() {
  if (!Graphics) {
    Dirty = true;
    return;
  }
  Graphics->SetOptions(RenderFonts::ConfiguredOptions());
  Graphics->RefreshLabels();
  QueueRedraw();
}

void DynamicIsland::RefreshLyrics() {
  if (!LyricsService)
    return;
  const MusicLyricsFrame Next =
      LyricsService->Frame(RequestedAppearance.LyricsOffsetMs);
  const QString NextStatus = LyricsService->Diagnostic();
  const bool WasActive = LatestLyrics.Active;
  const bool StatusChanged = LyricsStatus != NextStatus;
  if (LatestLyrics != Next) {
    LatestLyrics = Next;
    Dirty = true;
    if (Graphics && WasActive != LatestLyrics.Active)
      Graphics->InvalidateIslandReadbacks();
    if (Graphics && !FrameResumeTimer.isActive())
      Timer.start(0);
  }
  if (StatusChanged) {
    LyricsStatus = NextStatus;
    emit LyricsChanged();
  }
}

IslandOptions DynamicIsland::MusicAppearance() const {
  IslandOptions Result = Appearance;
  if (Result.MusicLyricsEnabled && LatestLyrics.Active)
    Result.Compact = Face::Lyrics;
  return Result;
}

QSize DynamicIsland::DesignSize(const QRect &Available) const {
  if (Available.isEmpty())
    return {};
  const IslandOptions Music = MusicAppearance();
  const IslandLayout Layout(Music, LatestLyrics.Active);
  const qreal Scale = std::min({Music.Scale / 100.0,
      double(Available.width()) / Layout.Canvas.width(),
      double(Available.height()) / Layout.Canvas.height()});
  return (Layout.Canvas * Scale).expandedTo({1, 1});
}

QRect DynamicIsland::Placement(const QRect &Available) const {
  if (Available.isEmpty())
    return {};
  return ResolveIslandPlacement(MusicAppearance(), Available, DesignSize(Available));
}

void DynamicIsland::BindScreenSignals(QScreen *Display) {
  for (const auto &Connection : ScreenConnections)
    disconnect(Connection);
  ScreenConnections.fill({});
  ObservedScreen = Display;
  if (!Display)
    return;
  ScreenConnections[0] = connect(Display, &QScreen::availableGeometryChanged, this,
      [this](const QRect &) { QueueRedraw(); });
  ScreenConnections[1] = connect(Display, &QScreen::physicalDotsPerInchChanged, this,
      [this](qreal) { QueueRedraw(); });
  ScreenConnections[2] = connect(Display, &QScreen::refreshRateChanged, this,
      [this](qreal) {
        LastFramePeriodNs = -1;
        QueueRedraw(false);
      });
  ScreenConnections[3] = connect(Display, &QScreen::logicalDotsPerInchChanged, this,
      [this](qreal) { QueueRedraw(); });
}

void DynamicIsland::QueueRedraw(bool InvalidateReadback) {
  Dirty = true;
  if (Graphics && InvalidateReadback) {
    Graphics->InvalidateIslandReadbacks();
    InvalidateReadbacksOnNextFrame = true;
  }
  if (Graphics && !FrameResumeTimer.isActive())
    Timer.start(0);
}

bool DynamicIsland::StartOverlay() {
  if (!HasPremiumAccess())
    return false;
  if (!Graphics) {
    Graphics = std::make_unique<Renderer>();
    Clock.start();
    if (!Graphics->Initialize(RenderFonts::ConfiguredOptions()))
      return false;
    const QPointer<DynamicIsland> Guard(this);
    const quint64 Generation = ++RendererGeneration;
    Graphics->SetRedrawCallback([Guard, Generation] {
      if (Guard && Guard->Graphics && Guard->RendererGeneration == Generation)
        Guard->QueueRedraw(false);
    });
  }
  LyricsService->SetEnabled(Appearance.MusicLyricsEnabled);
  RefreshLyrics();
  if (!UpdateFrame())
    return false;
  if (!Frame.isNull()) show();
  return true;
}

void DynamicIsland::StopOverlay() {
  const bool HadPlacement = !LastGeometry.isNull();
  Timer.stop();
  FrameResumeTimer.stop();
  PreviewClock.invalidate();
  HoverLeaveClock.invalidate();
  if (LyricsService)
    LyricsService->SetEnabled(false);
  LatestLyrics = {};
  Timer.stop();
  hide();
  Frame = {};
  FramePendingPaint = false;
  Graphics.reset();
  Expansion = 0.0f;
  AnimationFrom = 0.0f;
  ExpansionGoal = 0.0f;
  AnimationStartNs = 0;
  NextFrameNs = 0;
  LastRenderNs = -1;
  LastFramePeriodNs = -1;
  LastDevicePixelRatio = 0.0;
  LastLogicalSize = {};
  LastCanvas = {};
  LastPixelSize = {};
  LastGeometry = {};
  InvalidateReadbacksOnNextFrame = false;
  Dirty = true;
  if (HadPlacement)
    emit PlacementChanged();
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
    QueueRedraw(true);
  }
  const bool Value = Allowed && RequestedEnabled;
  if (Value == Enabled) {
    // Preview 独立于 Enabled，并且也必须在撤销时停止。
    if (!Allowed && Graphics)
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
  const QRect PreviousGeometry = LastGeometry;
  const int PreviousReservedTop = ReservedTopForRightOverlay();
  PreviewClock.start();
  if (!StartOverlay()) {
    ReportFailure();
    return;
  }
  // UpdateFrame 已发出几何形状更改的信号。新鲜预览还可以
  // 从相同位置开始，仅更改右侧覆盖保留。
  if (LastGeometry == PreviousGeometry &&
      ReservedTopForRightOverlay() != PreviousReservedTop)
    emit PlacementChanged();
}

bool DynamicIsland::UpdateFrame() {
  if (FrameResumeTimer.isActive())
    return true;
  RefreshLyrics();
  QScreen *Display = screen();
  if (!Display)
    Display = QGuiApplication::primaryScreen();
  if (!Display || Display->availableGeometry().isEmpty()) {
    // 显示重新配置可能会暂时留下不可用的屏幕。
    hide();
    Frame = {};
    FramePendingPaint = false;
    Dirty = true;
    Timer.start(KScreenRetryInterval);
    return true;
  }
  if (screen() != Display)
    setScreen(Display);
  if (ObservedScreen != Display)
    BindScreenSignals(Display);
  const QRect Desktop = Display->availableGeometry();
  const IslandOptions Music = MusicAppearance();
  const IslandLayout Layout(Music, LatestLyrics.Active);
  const QSize WindowSize = DesignSize(Desktop);
  const bool SizeChanged = size() != WindowSize;
  if (SizeChanged)
    resize(WindowSize);
  const QRect EffectiveGeometry = ResolveIslandPlacement(Music, Desktop,
                                                         WindowSize);
  const QPoint Origin = EffectiveGeometry.topLeft();
  if (position() != Origin)
    setPosition(Origin);
  if (LastGeometry != EffectiveGeometry) {
    LastGeometry = EffectiveGeometry;
    emit PlacementChanged();
  }

  const bool HasDetails = Music.Date || Music.Cpu || Music.Memory || Music.Fps ||
      Music.Battery || Music.Network || Music.Uptime || LatestLyrics.Active;
  const bool ForcedOpen = HasDetails &&
      (PreviewClock.isValid() || Music.AlwaysExpanded);
  const bool PollHover = HasDetails && Music.HoverExpand && !ForcedOpen;
  bool Hover = false;
  if (PollHover) {
    const QPoint Local = QCursor::pos() - Origin;
    if (QRect(QPoint(), WindowSize).contains(Local)) {
      const QPointF DesignPos(qreal(Local.x()) * Layout.Canvas.width() / WindowSize.width(),
                              qreal(Local.y()) * Layout.Canvas.height() / WindowSize.height());
      Hover = Layout.Capsule(Expansion).contains(DesignPos);
    }
  }
  if (Hover)
    HoverLeaveClock.start();
  else if (!PollHover || (HoverLeaveClock.isValid() && HoverLeaveClock.elapsed() >= 160))
    HoverLeaveClock.invalidate();
  const bool HoverHeld = PollHover && HoverLeaveClock.isValid();
  const float Goal = ForcedOpen || HoverHeld ? 1.0f : 0.0f;
  const qint64 NowNs = Clock.nsecsElapsed();
  if (Goal != ExpansionGoal) {
    ExpansionGoal = Goal;
    AnimationFrom = Expansion;
    AnimationStartNs = NowNs;
  }
  float Next = Goal;
  if (Music.Motion && HasDetails && Expansion != Goal) {
    const float Progress = std::clamp(float(NowNs - AnimationStartNs) / float(KAnimationNs), 0.0f, 1.0f);
    const float Ease = Progress * Progress * (3.0f - 2.0f * Progress);
    Next = Progress >= 1.0f ? Goal : AnimationFrom + (Goal - AnimationFrom) * Ease;
  }
  const bool Detail = Goal > 0.0f || Next > 0.0f;
  const bool FpsVisible = Music.Compact == Face::FrameRate ||
      (Next > KDetailsThreshold && Music.Fps);
  const bool Active = Next != Goal || FpsVisible || LatestLyrics.Animate;
  const bool Software = Graphics->UsesSoftwareRendering();
  const qint64 FramePeriod = Active ? FramePeriodNs(*Display) : 0;
  if (LastFramePeriodNs != FramePeriod) {
    LastFramePeriodNs = FramePeriod;
    NextFrameNs = NowNs;
  }

  const qreal Dpr = devicePixelRatio();
  const QSize Pixels = (WindowSize * Dpr).expandedTo({1, 1});
  const bool DprChanged = Dpr != LastDevicePixelRatio;
  const bool PixelSizeChanged = LastPixelSize != Pixels;
  const QSize Canvas = Layout.Canvas;
  const bool CanvasChanged = LastCanvas != Canvas;
  const bool LogicalSizeChanged = LastLogicalSize != WindowSize;
  const bool Sync = Frame.isNull() || PixelSizeChanged || CanvasChanged ||
      LogicalSizeChanged || DprChanged || InvalidateReadbacksOnNextFrame;
  if (DprChanged) {
    LastDevicePixelRatio = Dpr;
    Dirty = true;
  }
  if (Sync) {
    if (!InvalidateReadbacksOnNextFrame)
      Graphics->InvalidateIslandReadbacks();
  } else {
    QImage Completed;
    if (!Graphics->Collect(Completed)) return false;
    if (!Completed.isNull()) {
      // 产生 GUI 循环，以便 Qt 可以在下一次渲染之前绘制此帧。
      // 看门狗覆盖遮挡/曝光路径，没有提示绘制事件。
      FrameResumeTimer.start();
      SetFrame(std::move(Completed));
      return true;
    }
  }
  const qint64 PreviousTextDeadline = Graphics->TextDeadline();
  if (Graphics->UpdateText(Music, Detail, FpsVisible, NowNs, Dirty)) {
    Dirty = true;
  }
  const bool NeedRender = Sync || Dirty || Next != Expansion ||
      FpsVisible || LatestLyrics.Animate;
  bool WaitingOnReadback = false;
  if (!NeedRender && Active && NowNs >= NextFrameNs) {
    // 在动画开始时，第一个样本可能等于显示的帧。
    NextFrameNs = NowNs + FramePeriod;
  } else if (NeedRender && (Sync || NowNs >= NextFrameNs)) {
    const float Delta = LastRenderNs < 0 ? 1.f / 60.f :
        std::clamp(float(NowNs - LastRenderNs) / KNsPerSecond, .001f, .1f);
    QImage Rendered;
    bool Accepted = false;
    if (!Graphics->Render(Pixels, Layout, Music, LatestLyrics, Next, Delta, Sync,
                          Rendered, Accepted))
      return false;
    WaitingOnReadback = !Accepted && Graphics->Pending();
    if (Accepted) {
      LastPixelSize = Pixels;
      LastLogicalSize = WindowSize;
      LastCanvas = Canvas;
      InvalidateReadbacksOnNextFrame = false;
    }
    if (!Rendered.isNull()) {
      SetFrame(std::move(Rendered));
      if (!isVisible() && (Enabled || PreviewClock.isValid()))
        show();
    }
    if (Accepted) {
      Dirty = false;
      LastRenderNs = NowNs;
      Expansion = Next;
    }
    if (Active && Accepted) {
      // 提前截止日期，同时跳过错过的刻度并保留显示速率平均值。
      NextFrameNs += (1 + std::max<qint64>(0, NowNs - NextFrameNs) / FramePeriod) * FramePeriod;
    }
  }

  const qint64 EndNs = Clock.nsecsElapsed();
  qint64 WakeNs = Graphics->TextDeadline();
  if (PreviousTextDeadline != WakeNs && WakeNs <= EndNs)
    WakeNs = EndNs;
  if (PollHover)
    WakeNs = std::min(WakeNs, EndNs + KHoverInterval * KNsPerMs);
  if (Graphics->Pending()) {
    // 在快速显示器上，4 毫秒轮询可以在另一帧到期后到达。
    // 仅对活动硬件渲染使用短间隔。
    const bool FastDisplay = Active && FramePeriod < 10 * KNsPerMs;
    const int PollMs = Software ? KSoftwareReadbackInterval
        : (FastDisplay ? KFastReadbackInterval : KReadbackInterval);
    WakeNs = std::min(WakeNs, EndNs + PollMs * KNsPerMs);
  }
  if (Active && !WaitingOnReadback)
    WakeNs = std::min(WakeNs, NextFrameNs);
  if (PreviewClock.isValid())
    WakeNs = std::min(WakeNs, EndNs + (KPreviewDuration - PreviewClock.elapsed()) * KNsPerMs);
  if (WakeNs == KNoDeadline) {
    Timer.stop();
  } else {
    const qint64 DelayNs = std::max<qint64>(0, WakeNs - EndNs);
    Timer.start(int(std::max<qint64>(1, (DelayNs + KNsPerMs - 1) / KNsPerMs)));
  }
  return true;
}

int DynamicIsland::ReservedTopForRightOverlay() const {
  const bool PreviewActive = PreviewClock.isValid() &&
                            PreviewClock.elapsed() < KPreviewDuration;
  if (!Graphics || !HasPremiumAccess() || (!Enabled && !PreviewActive))
    return 0;
  const IslandOptions Music = MusicAppearance();
  // 保留旧的零偏移预订政策。一旦用户移动了
  //岛，其实际位置决定是否能覆盖轨道。
  if (Music.OffsetX == 0 && Music.OffsetY == 0 &&
      Music.Alignment != 2)
    return 0;
  QScreen *Display = screen();
  if (!Display)
    Display = QGuiApplication::primaryScreen();
  if (!Display)
    return 0;

  const QRect Available = Display->availableGeometry();
  if (Available.isEmpty())
    return 0;
  const QRect Island = Placement(Available);

  // 右轨从右边距开始，宽度等于最宽的行。
  // 仅当水平跨度重叠时才保留。
  constexpr int RightRailWidth = 420;
  const int RailRight = Available.right() - 24;
  const int RailLeft = RailRight - RightRailWidth + 1;
  if (Island.right() < RailLeft || Island.left() > RailRight)
    return 0;
  return std::min(2000, Island.bottom() - Available.top() + 1 + 12);
}

bool DynamicIsland::event(QEvent *Event) {
  if (Event->type() == QEvent::LanguageChange) {
    if (Graphics) Graphics->RefreshLabels();
    QueueRedraw(true);
  } else if (Event->type() == QEvent::DevicePixelRatioChange) {
    QueueRedraw(true);
  } else if (Event->type() == QEvent::ScreenChangeInternal) {
    BindScreenSignals(screen());
    QueueRedraw(true);
  }
  return QRasterWindow::event(Event);
}

void DynamicIsland::paintEvent(QPaintEvent *) {
  const bool NewFrame = FramePendingPaint;
  QPainter Painter(this);
  Painter.setCompositionMode(QPainter::CompositionMode_Source);
  Painter.drawImage(QRect(QPoint(), size()), Frame);
  FramePendingPaint = false;
  if (NewFrame && Graphics && Graphics->RecordPaint(Clock.nsecsElapsed()))
    QueueRedraw(false);
  if (NewFrame && FrameResumeTimer.isActive()) {
    FrameResumeTimer.stop();
    Timer.start(0);
  }
}

} // 命名空间 AegisNT
