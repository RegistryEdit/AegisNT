#include "VisualModuleList.h"

#include "../../../AppContext.h"
#include "../FontSettings.h"
#include "../RuntimeLanguage.h"
#include "ImGuiFrameRenderer.h"

#include "imgui.h"
#include "imgui_internal.h"

#include <QCoreApplication>
#include <QEvent>
#include <QGuiApplication>
#include <QHash>
#include <QPaintEvent>
#include <QPainter>
#include <QPointer>
#include <QScreen>
#include <QTextBoundaryFinder>

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace AegisNT {
namespace {

constexpr int KPreviewDurationMs = 5000;
constexpr int KRendererRetryDelayMs = 1500;
constexpr int KAnimationIntervalMs = 25;
constexpr int KMaximumVisibleEntries = 24;
constexpr int KVerticalPadding = 4;
constexpr int KLeftPadding = 11;
constexpr int KRightPadding = 16;
constexpr float KRailInset = 4.5f;
constexpr float KRailWidth = 2.2f;
constexpr float KRowGap = 0.0f;
constexpr float KNameTagGap = 8.0f;
constexpr float KTwoPi = 6.28318530718f;
constexpr float KRowPhaseStep = 0.065f;

RenderFonts::Options ListFontOptions() {
  auto Options = RenderFonts::ConfiguredOptions();
  // 参考列表使用浅色面。尊重选定的自定义字体；
  // 模块列表默认仅选择灯面 Windows。
  if (Options.ImGuiFontFile.isEmpty()) {
    const QString Light = qEnvironmentVariable("WINDIR") + "/Fonts/segoeuil.ttf";
    if (QFileInfo::exists(Light))
      Options.ImGuiFontFile = Light;
  }
  return Options;
}

struct Layout {
  explicit Layout(int FontSize)
      : NameSize(float(FontSize)),
        TagSize(std::max(10.0f, std::round(NameSize * 0.80f))),
        RowHeight(int(std::ceil(NameSize * 1.30f))),
        LineHeight(RowHeight + int(KRowGap)) {}

  int Height(int Rows) const {
    if (Rows <= 0)
      return 2 * KVerticalPadding;
    return Rows * RowHeight + (Rows - 1) * int(KRowGap) + 2 * KVerticalPadding;
  }
  float NameSize, TagSize;
  int RowHeight;
  int LineHeight;
};

struct DrawEntry {
  QString Name;
  QString Tag;
  QString Overflow;
  float NameWidth = 0;
  float TagWidth = 0;
  float OverflowWidth = 0;

  float TagSpan() const { return Tag.isEmpty() ? 0.0f : KNameTagGap + TagWidth; }
  float OverflowSpan() const {
    return Overflow.isEmpty() ? 0.0f : KNameTagGap + OverflowWidth;
  }
  float Width() const { return NameWidth + TagSpan() + OverflowSpan(); }
};

ImU32 WithAlpha(ImU32 Color, float Alpha) {
  const float Existing = float((Color & IM_COL32_A_MASK) >> IM_COL32_A_SHIFT) /
                         float(IM_COL32_A_MASK >> IM_COL32_A_SHIFT);
  const auto Channel = static_cast<ImU32>(std::clamp(Existing * Alpha, 0.0f, 1.0f) *
                                          float(IM_COL32_A_MASK >> IM_COL32_A_SHIFT));
  return (Color & ~IM_COL32_A_MASK) | (Channel << IM_COL32_A_SHIFT);
}

// 平滑 HSV 最短弧周期颜色采样器（开始 -> 结束 -> 开始）
// 避免了浑浊的灰色中点，同时优雅地回退到 RGB lerp
// 低饱和度/中性色。
ImU32 SampleFlowColor(const QColor &StartColor, const QColor &EndColor,
                      float Phase) {
  const float Wrapped = Phase - std::floor(Phase);
  const float Wave = 0.5f - 0.5f * std::cos(Wrapped * KTwoPi);

  float H0 = 0.0f, S0 = 0.0f, V0 = 0.0f, A0 = 1.0f;
  float H1 = 0.0f, S1 = 0.0f, V1 = 0.0f, A1 = 1.0f;
  StartColor.getHsvF(&H0, &S0, &V0, &A0);
  EndColor.getHsvF(&H1, &S1, &V1, &A1);

  QColor Blended;
  if (H0 < 0.0f || H1 < 0.0f || S0 < 0.08f || S1 < 0.08f) {
    const auto LerpF = [Wave](float A, float B) {
      return std::clamp(A + (B - A) * Wave, 0.0f, 1.0f);
    };
    Blended.setRgbF(LerpF(float(StartColor.redF()), float(EndColor.redF())),
                    LerpF(float(StartColor.greenF()), float(EndColor.greenF())),
                    LerpF(float(StartColor.blueF()), float(EndColor.blueF())),
                    LerpF(A0, A1));
  } else {
    float DeltaH = H1 - H0;
    if (DeltaH > 0.5f)
      DeltaH -= 1.0f;
    else if (DeltaH < -0.5f)
      DeltaH += 1.0f;
    float H = std::fmod(H0 + DeltaH * Wave + 1.0f, 1.0f);
    const float S = std::clamp(S0 + (S1 - S0) * Wave, 0.0f, 1.0f);
    const float V = std::clamp(V0 + (V1 - V0) * Wave, 0.0f, 1.0f);
    const float A = std::clamp(A0 + (A1 - A0) * Wave, 0.0f, 1.0f);
    Blended = QColor::fromHsvF(H, S, V, A);
  }
  return ImGui::ColorConvertFloat4ToU32(
      ImVec4(float(Blended.redF()), float(Blended.greenF()),
             float(Blended.blueF()), float(Blended.alphaF())));
}

void ShadeGradient(ImDrawList *Draw, int First, int Last,
                   const ImVec2 &StartPoint, const ImVec2 &EndPoint,
                   ImU32 StartColor, ImU32 EndColor) {
  if (!Draw || Last <= First)
    return;
  const ImVec2 Extent{EndPoint.x - StartPoint.x,
                      EndPoint.y - StartPoint.y};
  const float LengthSquared = Extent.x * Extent.x + Extent.y * Extent.y;
  if (LengthSquared <= 0.0f)
    return;
  const ImVec4 From = ImGui::ColorConvertU32ToFloat4(StartColor);
  const ImVec4 To = ImGui::ColorConvertU32ToFloat4(EndColor);
  for (int Index = First; Index < Last; ++Index) {
    ImDrawVert &Vertex = Draw->VtxBuffer[Index];
    const ImVec2 Relative{Vertex.pos.x - StartPoint.x,
                          Vertex.pos.y - StartPoint.y};
    const float Amount = std::clamp(
        (Relative.x * Extent.x + Relative.y * Extent.y) / LengthSquared,
        0.0f, 1.0f);
    Vertex.col = ImGui::ColorConvertFloat4ToU32(ImLerp(From, To, Amount));
  }
}

QList<VisualModuleListEntry> EntriesForDisplay(
    const QList<VisualModuleListEntry> &Entries, bool Preview) {
  if (Preview) {
    const QString Sample = TranslateText("SAMPLE");
    return {{QStringLiteral("preview.dynamic-island"),
             TranslateText("Dynamic Island"), Sample},
            {QStringLiteral("preview.clock"), TranslateText("Clock"), {}},
            {QStringLiteral("preview.network"), TranslateText("Network speed"), {}},
            {QStringLiteral("preview.uptime"), TranslateText("System uptime"), {}}};
  }
  QList<VisualModuleListEntry> Result;
  for (const auto &Entry : Entries) {
    if (!Entry.Name.trimmed().isEmpty())
      Result.append(Entry);
  }
  return Result;
}

} // namespace

VisualModuleListOptions VisualModuleListOptions::FromJson(
    const QJsonObject &Object) {
  VisualModuleListOptions Result;
  Result.FontSize = std::clamp(Object.value("FontSize").toInt(Result.FontSize),
                               14, 42);
  Result.Opacity = std::clamp(Object.value("Opacity").toInt(Result.Opacity),
                              35, 100);
  Result.Margin = std::clamp(Object.value("Margin").toInt(Result.Margin),
                             0, 160);
  Result.SortByWidth = Object.value("SortByWidth").toBool(Result.SortByWidth);
  if (Object.value("TextColorMode").toString() == QLatin1String("Solid"))
    Result.ColorMode = TextColorMode::Solid;
  else
    Result.ColorMode = TextColorMode::Gradient;
  const auto ReadColor = [&Object](const char *Key, const QColor &Fallback) {
    const QColor Parsed(Object.value(QLatin1String(Key)).toString());
    return Parsed.isValid() ? Parsed : Fallback;
  };
  Result.TextColor = ReadColor("TextColor", Result.TextColor);
  Result.GradientStartColor =
      ReadColor("GradientStartColor", Result.GradientStartColor);
  Result.GradientEndColor =
      ReadColor("GradientEndColor", Result.GradientEndColor);
  Result.StatusColor = ReadColor("StatusColor", Result.StatusColor);
  Result.TextGlowEnabled =
      Object.value("TextGlowEnabled").toBool(Result.TextGlowEnabled);
  Result.GlowColor = ReadColor("GlowColor", Result.GlowColor);
  Result.GlowIntensity = std::clamp(
      Object.value("GlowIntensity").toInt(Result.GlowIntensity), 0, 100);
  Result.OutlineColor = ReadColor("OutlineColor", Result.OutlineColor);
  Result.RailColor = ReadColor("RailColor", Result.RailColor);
  const QString Direction = Object.value("GradientDirection").toString();
  if (Direction == QLatin1String("Vertical"))
    Result.Direction = GradientDirection::Vertical;
  else if (Direction == QLatin1String("Diagonal"))
    Result.Direction = GradientDirection::Diagonal;
  else
    Result.Direction = GradientDirection::Horizontal;
  Result.AnimatedGradient =
      Object.value("AnimatedGradient").toBool(Result.AnimatedGradient);
  Result.GradientSpeed = std::clamp(
      Object.value("GradientSpeed").toInt(Result.GradientSpeed), 0, 100);
  const bool HasPlacementKeys = Object.contains("Anchor") ||
                                Object.contains("OffsetX") ||
                                Object.contains("OffsetY");
  Result.HasPlacement = HasPlacementKeys;
  if (HasPlacementKeys) {
    Result.Anchor =
        std::clamp(Object.value("Anchor").toInt(Result.Anchor), 0, 8);
    Result.OffsetX =
        std::clamp(Object.value("OffsetX").toInt(Result.OffsetX), -2000, 2000);
    Result.OffsetY =
        std::clamp(Object.value("OffsetY").toInt(Result.OffsetY), -2000, 2000);
  }
  return Result;
}

class VisualModuleList::Renderer : public ImGuiFrameRenderer {
public:
  void BeginLayout() {
    PrepareTextForLayout();
    MsdfTextRoutes.clear();
  }

  float Measure(const QString &Text, float Size) {
    if (Text.isEmpty())
      return 0.0f;
    const bool Msdf = IsMsdfTextReady(Text);
    MsdfTextRoutes.insert(Text, Msdf);
    return Msdf ? MeasureMsdfText(Size, Text) : MeasureBitmapText(Size, Text);
  }

  void Fit(QString &Text, float &Width, float Size, float Limit,
           bool Bracketed = false) {
    const auto Decorate = [Bracketed](const QString &Label) {
      return Bracketed ? QStringLiteral("[%1]").arg(Label) : Label;
    };
    Width = 0.0f;
    if (Text.isEmpty())
      return;
    const QString Full = Decorate(Text);
    Width = Measure(Full, Size);
    if (Width <= Limit) {
      Text = Full;
      return;
    }
    const QString Ellipsis = Decorate(QStringLiteral("\u2026"));
    const float EllipsisWidth = Measure(Ellipsis, Size);
    if (EllipsisWidth > Limit) {
      Text.clear();
      Width = 0.0f;
      return;
    }
    QTextBoundaryFinder Boundary(QTextBoundaryFinder::Grapheme, Text);
    Boundary.toStart();
    std::vector<qsizetype> Ends{0};
    for (qsizetype End = Boundary.toNextBoundary(); End >= 0;
         End = Boundary.toNextBoundary()) {
      Ends.push_back(End);
    }
    QString Best = Ellipsis;
    Width = EllipsisWidth;
    size_t First = 1, Last = Ends.size();
    while (First < Last) {
      const size_t Mid = First + (Last - First) / 2;
      const QString Candidate =
          Decorate(Text.left(Ends[Mid]) + QStringLiteral("\u2026"));
      const float CandidateWidth = Measure(Candidate, Size);
      if (CandidateWidth <= Limit) {
        Best = Candidate;
        Width = CandidateWidth;
        First = Mid + 1;
      } else {
        Last = Mid;
      }
    }
    Text = std::move(Best);
  }

  QImage Render(QSize Pixels, QSize Logical,
                const std::vector<DrawEntry> &Entries, const Layout &Metrics,
                const VisualModuleListOptions &Appearance, float GradientPhase,
                bool LeftAligned) {
    return Frame(Pixels, Logical, 1.0f / 60.0f, [&] {
      ImDrawList *Draw = ImGui::GetBackgroundDrawList();
      const float Fade = std::clamp(float(Appearance.Opacity) / 100.0f,
                                    0.0f, 1.0f);
      const bool IsGradient =
          Appearance.ColorMode == VisualModuleListOptions::TextColorMode::Gradient;
      const bool Animate = IsGradient && Appearance.AnimatedGradient &&
                           Appearance.GradientSpeed > 0;
      const ImU32 SolidRail = ToImColor(Appearance.RailColor);
      const float EffectivePhase = Animate ? GradientPhase : 0.0f;

      const float CanvasW = float(Logical.width());
      const float RightEdge = CanvasW - KRightPadding;
      const float LeftEdge = float(KRightPadding);

      for (size_t Index = 0; Index < Entries.size(); ++Index) {
        const DrawEntry &Item = Entries[Index];
        const float Y = KVerticalPadding + float(Index) * Metrics.LineHeight;
        const float RowTop = Y;
        const float RowBottom = Y + float(Metrics.RowHeight);
        const float NameTop =
            RowTop + (float(Metrics.RowHeight) - Metrics.NameSize) * 0.5f;
        const float TagTop =
            RowTop + (float(Metrics.RowHeight) - Metrics.TagSize) * 0.5f;

        // 连续列宽丝流梯度：每行无缝手
        // 将其底部颜色更改为下一行的顶部颜色。
        const float RowPhaseTop = EffectivePhase - float(Index) * KRowPhaseStep;
        const float RowPhaseBot = RowPhaseTop - KRowPhaseStep;
        const ImU32 RowTopCol = SampleFlowColor(Appearance.GradientStartColor,
                                                Appearance.GradientEndColor,
                                                RowPhaseTop);
        const ImU32 RowBotCol = SampleFlowColor(Appearance.GradientStartColor,
                                                Appearance.GradientEndColor,
                                                RowPhaseBot);
        const ImU32 RailTopCol = IsGradient ? RowTopCol : SolidRail;
        const ImU32 RailBotCol =
            IsGradient ? RowBotCol : WithAlpha(SolidRail, 0.85f);

        // 透明背景：仅绘制光滑的发光垂直导轨。
        const float RailX =
            LeftAligned ? KRailInset : (CanvasW - KRailInset);
        const float RailY0 = RowTop;
        const float RailY1 = RowBottom;
        if (RailY1 > RailY0) {
          Draw->AddRectFilledMultiColor(
              {RailX - KRailWidth * 1.45f, RailY0},
              {RailX + KRailWidth * 1.45f, RailY1},
              WithAlpha(RailTopCol, Fade * 0.16f),
              WithAlpha(RailTopCol, Fade * 0.16f),
              WithAlpha(RailBotCol, Fade * 0.16f),
              WithAlpha(RailBotCol, Fade * 0.16f));
          Draw->AddRectFilledMultiColor(
              {RailX - KRailWidth * 0.5f, RailY0},
              {RailX + KRailWidth * 0.5f, RailY1},
              WithAlpha(RailTopCol, Fade * 0.96f),
              WithAlpha(RailTopCol, Fade * 0.96f),
              WithAlpha(RailBotCol, Fade * 0.96f),
              WithAlpha(RailBotCol, Fade * 0.96f));
        }

        // 行文本布局（支持右对齐和左对齐锚点）。
        float NameX = 0.0f;
        float TagX = 0.0f;
        float OverflowX = 0.0f;
        if (LeftAligned) {
          NameX = LeftEdge;
          TagX = NameX + Item.NameWidth + KNameTagGap;
          OverflowX = NameX + Item.NameWidth + Item.TagSpan() + KNameTagGap;
        } else {
          OverflowX = RightEdge - Item.OverflowWidth;
          TagX = RightEdge - Item.OverflowSpan() - Item.TagWidth;
          NameX = RightEdge - Item.Width();
        }

        if (!Item.Overflow.isEmpty()) {
          DrawStyledText(Draw, {OverflowX, TagTop}, Item.Overflow,
                         Item.OverflowWidth, Metrics.TagSize, Fade * 0.78f,
                         Appearance, RowTopCol, RowBotCol, true, false);
        }
        if (!Item.Tag.isEmpty()) {
          DrawStyledText(Draw, {TagX, TagTop}, Item.Tag, Item.TagWidth,
                         Metrics.TagSize, Fade * 0.72f, Appearance, RowTopCol,
                         RowBotCol, true, true);
        }
        DrawStyledText(Draw, {NameX, NameTop}, Item.Name, Item.NameWidth,
                       Metrics.NameSize, Fade, Appearance, RowTopCol, RowBotCol,
                       false, false);
      }
    });
  }

private:
  QHash<QString, bool> MsdfTextRoutes;

  static ImU32 ToImColor(const QColor &Color) {
    return ImGui::ColorConvertFloat4ToU32(
        ImVec4(float(Color.redF()), float(Color.greenF()),
               float(Color.blueF()), float(Color.alphaF())));
  }

  void DrawStyledText(ImDrawList *Draw, const ImVec2 &Position,
                      const QString &Text, float Width, float Size,
                      float Alpha, const VisualModuleListOptions &Appearance,
                      ImU32 GradientStart, ImU32 GradientEndColor,
                      bool IsStatus = false, bool IsTag = false) {
    if (Text.isEmpty() || Width <= 0.0f)
      return;
    const QByteArray Utf8 = Text.toUtf8();
    const ImU32 Outline = WithAlpha(ToImColor(Appearance.OutlineColor),
                                    Alpha * .48f);
    const auto Paint = [&](ImVec2 At, float PaintSize, ImU32 Color,
                           std::optional<MsdfTextGradient> Gradient,
                           bool GlowPass = false, bool AllowOutline = true) {
      MsdfTextGradient Style = Gradient.value_or(MsdfTextGradient{Color, 0.0f});
      const bool DrawOutline = AllowOutline && !IsTag && !IsStatus && !GlowPass;
      if (DrawOutline) {
        Style.OutlineColor = Outline;
        Style.OutlineRadius = .6f;
      } else if (!GlowPass) {
        Style.OutlineColor = 0;
        Style.OutlineRadius = 0.0f;
      }
      if (MsdfTextRoutes.value(Text) &&
          DrawMsdfText(Draw, At, PaintSize, Color, Text, Style))
        return;
      if (GlowPass) {
        // 当 MSDF 字形仍在加载时，也会使用位图路径。
        // 将相同大小的字形分布在两个软环上，以便发光
        // 不会消失。
        static constexpr std::array<ImVec2, 8> Directions{{
            {1.0f, 0.0f}, {.7071f, .7071f}, {0.0f, 1.0f},
            {-.7071f, .7071f}, {-1.0f, 0.0f}, {-.7071f, -.7071f},
            {0.0f, -1.0f}, {.7071f, -.7071f}}};
        for (const float Ring : {.5f, 1.0f}) {
          const float Radius = Style.OutlineRadius * Ring;
          const ImU32 Tint = WithAlpha(Color, Ring < 1.0f ? .18f : .08f);
          for (const ImVec2 &Direction : Directions) {
            Draw->AddText(ImGui::GetFont(), PaintSize,
                {At.x + Direction.x * Radius, At.y + Direction.y * Radius},
                Tint, Utf8.constData(), Utf8.constData() + Utf8.size());
          }
        }
        return;
      }
      if (DrawOutline && (Outline & IM_COL32_A_MASK) != 0) {
        // 放大的副本缩放每个字形前进并留下第二个字形
        // 字在前景后面。保持准确的字体大小和进度。
        constexpr float Radius = .55f;
        const ImU32 Edge = WithAlpha(Outline, .30f);
        for (const ImVec2 Offset : {ImVec2{-Radius, 0}, ImVec2{Radius, 0},
                                    ImVec2{0, -Radius}, ImVec2{0, Radius}})
          Draw->AddText(ImGui::GetFont(), PaintSize,
                        {At.x + Offset.x, At.y + Offset.y}, Edge,
                        Utf8.constData(), Utf8.constData() + Utf8.size());
      }
      std::optional<MsdfTextGradient> BitmapGradient = Gradient;
      if (BitmapGradient) {
        BitmapGradient->OutlineRadius = 0.0f;
        BitmapGradient->OutlineColor = 0;
      }
      const int First = Draw->VtxBuffer.Size;
      Draw->AddText(ImGui::GetFont(), PaintSize, At, Color, Utf8.constData(),
                    Utf8.constData() + Utf8.size());
      if (!BitmapGradient || Draw->VtxBuffer.Size <= First)
        return;
      const ImVec2 EndPoint = BitmapGradient->UseEndPoint
                                  ? BitmapGradient->EndPoint
                                  : ImVec2{At.x + BitmapGradient->Width, At.y};
      ShadeGradient(Draw, First, Draw->VtxBuffer.Size, At, EndPoint, Color,
                    BitmapGradient->EndColor);
    };
    ImU32 StartColor = IsStatus
                           ? ToImColor(Appearance.StatusColor)
                           : Appearance.ColorMode ==
                                     VisualModuleListOptions::TextColorMode::Solid
                                 ? ToImColor(Appearance.TextColor)
                                 : GradientStart;
    ImU32 EndColor = GradientEndColor;
    if (IsTag && !IsStatus) {
      StartColor = ToImColor(Appearance.StatusColor);
      EndColor = StartColor;
    }
    const ImU32 StartTint = WithAlpha(StartColor, Alpha);
    // 全柱平滑垂直流动：每条线的顶部无缝过渡
    // 进入该行的底部（与下一行的顶部颜色和导轨匹配）。
    const ImVec2 GradientEnd{Position.x, Position.y + Size};

    // 干净的 1px 深色阴影，使透明背景文本保持清晰
    // 适用于任何明亮或复杂的桌面壁纸。
    const ImU32 ShadowCol = WithAlpha(IM_COL32(3, 6, 12, 255), Alpha * 0.55f);
    Paint({Position.x + 1.0f, Position.y + 1.0f}, Size, ShadowCol,
          std::nullopt, false, false);

    if (Appearance.TextGlowEnabled && !IsTag && !IsStatus &&
        Appearance.GlowIntensity > 0) {
      const ImU32 GlowBase =
          Appearance.ColorMode ==
                  VisualModuleListOptions::TextColorMode::Gradient
              ? StartColor
              : ToImColor(Appearance.GlowColor);
      const ImU32 Glow = WithAlpha(GlowBase,
          Alpha * std::clamp(float(Appearance.GlowIntensity) / 100.0f, 0.0f,
                             1.0f) * .52f);
      const float Radius = std::min(
          .75f + 4.25f * float(Appearance.GlowIntensity) / 100.0f,
          Size * float(MsdfGlyphs::DistanceRange) /
              float(MsdfGlyphs::PixelSize) * .5f);
      MsdfTextGradient Halo{Glow, 0.0f};
      Halo.OutlineColor = Glow;
      Halo.OutlineRadius = Radius;
      Halo.OutlineSoftness = std::max(1.0f, Radius);
      Halo.OutlineOnly = true;
      Paint(Position, Size, Glow, Halo, true);
    }

    if (Appearance.ColorMode == VisualModuleListOptions::TextColorMode::Solid ||
        (IsStatus || IsTag)) {
      const ImU32 Tint = IsStatus || IsTag ? WithAlpha(StartColor, Alpha)
                                            : WithAlpha(ToImColor(Appearance.TextColor), Alpha);
      Paint(Position, Size, Tint, std::nullopt);
      return;
    }

    const ImU32 EndTint = WithAlpha(EndColor, Alpha);
    MsdfTextGradient Gradient{EndTint, Width, GradientEnd, true};
    if (!IsTag && !IsStatus) {
      Gradient.OutlineColor = Outline;
      Gradient.OutlineRadius = .6f;
    }
    Paint(Position, Size, StartTint, Gradient);
  }
};

VisualModuleList::VisualModuleList() : QRasterWindow() {
  setFlags(Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint |
           Qt::WindowDoesNotAcceptFocus | Qt::WindowTransparentForInput);
  auto Surface = format();
  Surface.setAlphaBufferSize(8);
  setFormat(Surface);
  setObjectName(QStringLiteral("VisualModuleListOverlay"));

  const QPointer<VisualModuleList> Guard(this);
  ApplicationContext().AccountSessionListeners.push_back([Guard] {
    if (!Guard)
      return false;
    if (!HasPremiumAccess())
      Guard->ApplyPremiumAccess();
    else
      QTimer::singleShot(0, Guard.data(), [Guard] {
        if (Guard)
          Guard->ApplyPremiumAccess();
      });
    return true;
  });

  PreviewTimer.setSingleShot(true);
  PreviewTimer.setTimerType(Qt::PreciseTimer);
  PreviewTimer.setInterval(KPreviewDurationMs);
  connect(&PreviewTimer, &QTimer::timeout, this,
          [this] { ApplyPremiumAccess(); });
  RetryTimer.setSingleShot(true);
  RetryTimer.setInterval(KRendererRetryDelayMs);
  connect(&RetryTimer, &QTimer::timeout, this,
          [this] { ApplyPremiumAccess(); });
  AnimationTimer.setTimerType(Qt::PreciseTimer);
  AnimationTimer.setInterval(KAnimationIntervalMs);
  connect(&AnimationTimer, &QTimer::timeout, this,
          [this] { OnAnimationTick(); });
  connect(qGuiApp, &QCoreApplication::aboutToQuit, this, [this] {
    ShuttingDown = true;
    StopOverlay();
  });
  connect(qGuiApp, &QGuiApplication::primaryScreenChanged, this,
          [this](QScreen *Display) {
            if (Display) {
              setScreen(Display);
              ConnectScreenSignals();
            }
            QueueRefresh();
          });
  ConnectScreenSignals();
}

VisualModuleList::~VisualModuleList() = default;

bool VisualModuleList::IsEnabled() const {
  return RequestedEnabled && !ShuttingDown && HasPremiumAccess();
}

void VisualModuleList::RefreshRenderer() {
  QueueRefresh();
}

void VisualModuleList::SetEnabled(bool Value) {
  RequestedEnabled = Value;
  if (!Value)
    PreviewTimer.stop();
  ApplyPremiumAccess();
}

void VisualModuleList::SetOptions(const VisualModuleListOptions &Value) {
  RequestedAppearance = Value;
  ApplyPremiumAccess();
}

void VisualModuleList::SetEntries(QList<VisualModuleListEntry> Value) {
  if (Entries == Value)
    return;
  Entries = std::move(Value);
  ApplyPremiumAccess();
}

void VisualModuleList::SetReservedTop(int LogicalPixels) {
  const int Value = std::clamp(LogicalPixels, 0, 2000);
  if (ReservedTop == Value)
    return;
  ReservedTop = Value;
  QueueRefresh();
}

void VisualModuleList::Preview() {
  if (ShuttingDown || !HasPremiumAccess())
    return;
  PreviewTimer.start();
  ApplyPremiumAccess();
}

void VisualModuleList::ApplyPremiumAccess() {
  const bool Allowed = !ShuttingDown && HasPremiumAccess();
  const VisualModuleListOptions EffectiveAppearance =
      Allowed ? RequestedAppearance : VisualModuleListOptions{};
  Appearance = EffectiveAppearance;

  const bool ShouldShow = Allowed && (PreviewTimer.isActive() ||
      (RequestedEnabled && std::any_of(Entries.cbegin(), Entries.cend(),
          [](const VisualModuleListEntry &Entry) {
            return !Entry.Name.trimmed().isEmpty();
          })));
  if (!ShouldShow) {
    StopOverlay();
    return;
  }
  if (Enabled && Graphics) {
    UpdateAnimationTimer();
    QueueRefresh();
    return;
  }
  if (!StartOverlay()) {
    StopOverlay(false);
    ScheduleRetry();
  } else {
    RetryTimer.stop();
  }
}

void VisualModuleList::ScheduleRetry() {
  if (ShuttingDown || !HasPremiumAccess() ||
      (!RequestedEnabled && !PreviewTimer.isActive()))
    return;
  if (!RetryTimer.isActive())
    RetryTimer.start();
}

bool VisualModuleList::StartOverlay() {
  if (!Graphics) {
    Graphics = std::make_unique<Renderer>();
    if (!Graphics->Initialize(ListFontOptions()))
      return false;
    const QPointer<VisualModuleList> Guard(this);
    Graphics->SetMsdfReadyCallback([Guard] {
      if (Guard)
        Guard->QueueRefresh();
    });
  }
  if (!UpdateFrame())
    return false;
  Enabled = true;
  show();
  UpdateAnimationTimer();
  return true;
}

void VisualModuleList::StopOverlay(bool CancelPreview) {
  Enabled = false;
  AnimationTimer.stop();
  if (CancelPreview)
    PreviewTimer.stop();
  RetryTimer.stop();
  hide();
  Frame = {};
  LastResolvedBounds = {};
  Graphics.reset();
}

bool VisualModuleList::ShouldAnimateGradient() const {
  return Enabled && !ShuttingDown && isVisible() && Graphics != nullptr &&
         Appearance.ColorMode ==
             VisualModuleListOptions::TextColorMode::Gradient &&
         Appearance.AnimatedGradient && Appearance.GradientSpeed > 0;
}

void VisualModuleList::UpdateAnimationTimer() {
  if (ShouldAnimateGradient()) {
    if (!AnimationTimer.isActive()) {
      AnimationClock.restart();
      AnimationTimer.start(KAnimationIntervalMs);
    }
  } else if (AnimationTimer.isActive()) {
    AnimationTimer.stop();
  }
}

void VisualModuleList::OnAnimationTick() {
  if (!ShouldAnimateGradient()) {
    AnimationTimer.stop();
    return;
  }
  const qint64 ElapsedMs =
      AnimationClock.isValid() ? AnimationClock.restart() : KAnimationIntervalMs;
  const float Dt = std::clamp(float(ElapsedMs) / 1000.0f, 0.0f, 0.1f);
  const float CyclesPerSec =
      (float(std::clamp(Appearance.GradientSpeed, 0, 100)) / 100.0f) * 0.85f;
  GradientPhase = std::fmod(GradientPhase + Dt * CyclesPerSec, 1.0f);
  if (!UpdateFrame()) {
    StopOverlay(false);
    ScheduleRetry();
  }
}

bool VisualModuleList::UpdateFrame() {
  if (ShuttingDown || !HasPremiumAccess() || !Graphics)
    return false;
  QScreen *Display = screen();
  if (!Display)
    Display = QGuiApplication::primaryScreen();
  if (!Display)
    return false;
  if (screen() != Display)
    setScreen(Display);

  const QRect Available = Display->availableGeometry();
  if (Available.isEmpty())
    return false;
  const qreal Dpi =
      Display->devicePixelRatio() > 0.0 ? Display->devicePixelRatio() : 1.0;
  const float ViewportScale = std::clamp(
      std::sqrt(std::max(360.0f, float(Available.height())) / 1040.0f),
      0.74f, 1.32f);
  const int ScaledFont = std::clamp(
      int(std::lround(Appearance.FontSize * ViewportScale)), 10, 32);
  const int ScaledMargin = int(std::lround(Appearance.Margin * ViewportScale));
  const int Margin = std::clamp(ScaledMargin, 0,
      std::max(0, std::min(Available.width(), Available.height()) - 1));
  const Layout Metrics(ScaledFont);
  const int MinimumVisibleHeight =
      Metrics.LineHeight + 2 * KVerticalPadding;
  const int MaximumTopOffset =
      std::max(0, Available.height() - MinimumVisibleHeight);
  const int TopOffset = std::clamp(Margin + ReservedTop, 0,
                                   MaximumTopOffset);
  const int UsableHeight =
      Appearance.HasPlacement ? Available.height() : (Available.height() - TopOffset);
  const int MaximumRows = std::max(1, std::min(KMaximumVisibleEntries,
      (UsableHeight - 2 * KVerticalPadding) / Metrics.LineHeight));
  const int HorizontalMargin = std::min(Margin,
      std::max(0, Available.width() - KRightPadding - KLeftPadding - 1));
  const int UsableWidth =
      Appearance.HasPlacement ? Available.width() : (Available.width() - HorizontalMargin);
  const float TextLimit = float(std::max(1, UsableWidth -
      KRightPadding - KLeftPadding));
  Graphics->SetOptions(ListFontOptions());
  Graphics->BeginLayout();
  std::vector<DrawEntry> RenderEntries;
  const auto Items = EntriesForDisplay(Entries, PreviewTimer.isActive());
  RenderEntries.reserve(Items.size());
  for (const auto &Entry : Items) {
    DrawEntry Item;
    Item.Name = Entry.Name;
    Item.Tag = Entry.Tag;
    Graphics->Fit(Item.Tag, Item.TagWidth, Metrics.TagSize, TextLimit * .34f,
                  true);
    Graphics->Fit(Item.Name, Item.NameWidth, Metrics.NameSize,
                  std::max(0.0f, TextLimit - Item.TagSpan()));
    RenderEntries.push_back(std::move(Item));
  }
  if (Appearance.SortByWidth) {
    std::stable_sort(RenderEntries.begin(), RenderEntries.end(),
        [](const DrawEntry &Left, const DrawEntry &Right) {
          return Left.Width() > Right.Width();
        });
  }

  if (MaximumRows == 1 && RenderEntries.size() > 1) {
    // 保留名字和状态，同时保留足够的宽度
    // 溢出计数。在窄显示屏上，首先缩写名称。
    DrawEntry &First = RenderEntries.front();
    First.Overflow = QStringLiteral("+%1").arg(RenderEntries.size() - 1);
    Graphics->Fit(First.Overflow, First.OverflowWidth, Metrics.TagSize,
                  TextLimit * .4f, true);
    const float OverflowSpan = First.OverflowSpan();
    if (OverflowSpan >= TextLimit) {
      First.Name.clear();
      First.NameWidth = 0.0f;
      First.Tag.clear();
      First.TagWidth = 0.0f;
      First.Overflow.clear();
      First.OverflowWidth = 0.0f;
      Graphics->Fit(First.Overflow, First.OverflowWidth, Metrics.TagSize,
                    TextLimit);
    } else {
      const float ContentLimit = TextLimit - OverflowSpan - KNameTagGap;
      if (First.TagSpan() > ContentLimit) {
        First.Tag.clear();
        First.TagWidth = 0.0f;
      }
      Graphics->Fit(First.Name, First.NameWidth, Metrics.NameSize,
                    std::max(0.0f, ContentLimit - First.TagSpan()));
    }
    RenderEntries.resize(1);
  } else if (RenderEntries.size() > size_t(MaximumRows)) {
    DrawEntry More;
    More.Name = TranslateText("+ %1 more modules").arg(
        RenderEntries.size() - MaximumRows + 1);
    Graphics->Fit(More.Name, More.NameWidth, Metrics.NameSize, TextLimit);
    RenderEntries.resize(MaximumRows - 1);
    RenderEntries.push_back(std::move(More));
  }

  float Width = 0.0f;
  for (const auto &Item : RenderEntries) {
    Width = std::max(Width, Item.Width());
  }
  Width = std::min(Width + KRightPadding + KLeftPadding + 4.0f,
                   float(UsableWidth));
  const QSize FrameLogical(std::max(1, int(std::ceil(Width))),
      std::max(1, Metrics.Height(int(RenderEntries.size()))));
  const QSize Pixels(qMax(1, qRound(FrameLogical.width() * Dpi)),
                     qMax(1, qRound(FrameLogical.height() * Dpi)));
  const bool LeftAligned =
      Appearance.HasPlacement && (std::clamp(Appearance.Anchor, 0, 8) % 3) == 0;
  Frame = Graphics->Render(Pixels, FrameLogical, RenderEntries, Metrics,
                           Appearance, GradientPhase, LeftAligned);
  if (Frame.isNull())
    return false;
  Frame.setDevicePixelRatio(Dpi);

  resize(FrameLogical);
  int X = Available.right() + 1 - HorizontalMargin - FrameLogical.width();
  int Y = std::clamp(Available.top() + TopOffset, Available.top(),
      std::max(Available.top(), Available.bottom() - FrameLogical.height() + 1));
  if (Appearance.HasPlacement) {
    const int Anchor = std::clamp(Appearance.Anchor, 0, 8);
    const int Column = Anchor % 3;
    const int Row = Anchor / 3;
    const int BaseX = Column == 0 ? Available.left()
        : Column == 1 ? Available.left() + (Available.width() - FrameLogical.width()) / 2
                      : Available.right() + 1 - FrameLogical.width();
    const int BaseY = Row == 0 ? Available.top()
        : Row == 1 ? Available.top() + (Available.height() - FrameLogical.height()) / 2
                   : Available.bottom() + 1 - FrameLogical.height();
    const int ScaledOffX = int(std::lround(Appearance.OffsetX * ViewportScale));
    const int ScaledOffY = int(std::lround(Appearance.OffsetY * ViewportScale));
    X = std::clamp(BaseX + ScaledOffX, Available.left(),
                   std::max(Available.left(),
                            Available.right() + 1 - FrameLogical.width()));
    Y = std::clamp(BaseY + ScaledOffY, Available.top(),
                   std::max(Available.top(),
                            Available.bottom() + 1 - FrameLogical.height()));
  }
  setPosition(QPoint(X, Y));
  LastResolvedBounds = QRect(QPoint(X, Y), FrameLogical);
  if (isVisible())
    update();
  return true;
}

void VisualModuleList::QueueRefresh() {
  if (ShuttingDown || RefreshQueued ||
      (!RequestedEnabled && !PreviewTimer.isActive()))
    return;
  RefreshQueued = true;
  const QPointer<VisualModuleList> Guard(this);
  QTimer::singleShot(0, this, [Guard] {
    if (!Guard)
      return;
    Guard->RefreshQueued = false;
    if (Guard->ShuttingDown)
      return;
    if (!Guard->Enabled)
      Guard->ApplyPremiumAccess();
    else if (!Guard->UpdateFrame()) {
      Guard->StopOverlay(false);
      Guard->ScheduleRetry();
    }
  });
}

void VisualModuleList::ConnectScreenSignals() {
  for (const auto &Connection : ScreenConnections)
    disconnect(Connection);
  ScreenConnections.clear();
  QScreen *Display = screen();
  if (!Display)
    Display = QGuiApplication::primaryScreen();
  if (!Display)
    return;
  ScreenConnections.append(connect(Display, &QScreen::geometryChanged,
      this, [this] { QueueRefresh(); }));
  ScreenConnections.append(connect(Display, &QScreen::availableGeometryChanged,
      this, [this] { QueueRefresh(); }));
  ScreenConnections.append(connect(Display, &QScreen::logicalDotsPerInchChanged,
      this, [this] { QueueRefresh(); }));
  ScreenConnections.append(connect(Display, &QScreen::physicalDotsPerInchChanged,
      this, [this] { QueueRefresh(); }));
}

bool VisualModuleList::event(QEvent *Event) {
  const QEvent::Type Type = Event->type();
  const bool Result = QRasterWindow::event(Event);
  if (Type == QEvent::ScreenChangeInternal)
    ConnectScreenSignals();
  if (Type == QEvent::Hide || Type == QEvent::Show)
    UpdateAnimationTimer();
  if (Type == QEvent::LanguageChange) {
    for (auto &Entry : Entries) {
      if (Entry.Id == QLatin1String("dynamic-island")) {
        Entry.Name = TranslateText("Dynamic Island");
        Entry.Tag = TranslateText("On");
      }
    }
  }
  if (Type == QEvent::ScreenChangeInternal ||
      Type == QEvent::DevicePixelRatioChange ||
      Type == QEvent::LanguageChange) {
    QueueRefresh();
  }
  return Result;
}

void VisualModuleList::paintEvent(QPaintEvent *) {
  if (Frame.isNull())
    return;
  QPainter Painter(this);
  Painter.setCompositionMode(QPainter::CompositionMode_Source);
  Painter.drawImage(QRect(QPoint(), size()), Frame);
}

} // namespace AegisNT
