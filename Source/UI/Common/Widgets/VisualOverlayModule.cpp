#include "VisualOverlayModule.h"

#include "../../../AppContext.h"
#include "../FontSettings.h"
#include "../RuntimeLanguage.h"
#include "ImGuiFrameRenderer.h"
#include "VisualModuleList.h"
#include "VisualModules.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QEvent>
#include <QGuiApplication>
#include <QPaintEvent>
#include <QPainter>
#include <QPointer>
#include <QScreen>

#include <algorithm>
#include <cmath>

namespace AegisNT {
namespace {

constexpr int KPreviewDurationMs = 5000;
constexpr int KRendererRetryDelayMs = 1500;
constexpr int KDefaultTickMs = 250;
constexpr qint64 KNsPerSecond = 1'000'000'000;

ImU32 ToImColor(const QColor &Color) {
  return (ImU32(std::clamp(Color.alpha(), 0, 255)) << 24) |
         (ImU32(std::clamp(Color.blue(), 0, 255)) << 16) |
         (ImU32(std::clamp(Color.green(), 0, 255)) << 8) |
         ImU32(std::clamp(Color.red(), 0, 255));
}

} // namespace

QRect VisualModulePlacement::Resolve(const QRect &Available,
                                     const QSize &Size) const {
  if (Available.isEmpty() || Size.isEmpty())
    return {};
  const int Column = std::clamp(Anchor, 0, 8) % 3;
  const int Row = std::clamp(Anchor, 0, 8) / 3;
  const int Left = Available.left();
  const int Top = Available.top();
  const int X = Column == 0 ? Left
      : Column == 1 ? Left + (Available.width() - Size.width()) / 2
                    : Available.right() + 1 - Size.width();
  const int Y = Row == 0 ? Top
      : Row == 1 ? Top + (Available.height() - Size.height()) / 2
                 : Available.bottom() + 1 - Size.height();
  const int MaxX = std::max(Available.left(), Available.right() + 1 - Size.width());
  const int MaxY = std::max(Available.top(), Available.bottom() + 1 - Size.height());
  const int FinalX = std::clamp(X + OffsetX, Available.left(), MaxX);
  const int FinalY = std::clamp(Y + OffsetY, Available.top(), MaxY);
  return QRect(QPoint(FinalX, FinalY), Size);
}

VisualOverlayModule::VisualOverlayModule(QString Id, QString Title,
                                         QString Description)
    : ModuleId(std::move(Id)), ModuleTitle(std::move(Title)),
      ModuleDescription(std::move(Description)) {
  setFlags(Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint |
           Qt::WindowDoesNotAcceptFocus | Qt::WindowTransparentForInput);
  auto Surface = format();
  Surface.setAlphaBufferSize(8);
  setFormat(Surface);
  setObjectName(QStringLiteral("VisualOverlay_") + ModuleId);

  PreviewTimer.setSingleShot(true);
  PreviewTimer.setTimerType(Qt::PreciseTimer);
  PreviewTimer.setInterval(KPreviewDurationMs);
  connect(&PreviewTimer, &QTimer::timeout, this,
          [this] { ApplyPremiumAccess(); });
  RetryTimer.setSingleShot(true);
  RetryTimer.setInterval(KRendererRetryDelayMs);
  connect(&RetryTimer, &QTimer::timeout, this,
          [this] { ApplyPremiumAccess(); });
  TickTimer.setSingleShot(true);
  connect(&TickTimer, &QTimer::timeout, this, [this] { RunTick(); });
  connect(qGuiApp, &QCoreApplication::aboutToQuit, this, [this] {
    ShuttingDown = true;
    StopOverlay();
  });
  connect(qGuiApp, &QGuiApplication::primaryScreenChanged, this,
          [this](QScreen *Display) {
            if (Display)
              setScreen(Display);
            ConnectScreenSignals();
            QueueRefresh();
          });
  ConnectScreenSignals();
}

VisualOverlayModule::~VisualOverlayModule() = default;

bool VisualOverlayModule::IsEnabled() const {
  return RequestedEnabled && !ShuttingDown && HasPremiumAccess();
}

void VisualOverlayModule::SetEnabled(bool Value) {
  RequestedEnabled = Value;
  if (!Value)
    PreviewTimer.stop();
  ApplyPremiumAccess();
}

void VisualOverlayModule::SetAppearance(const QJsonObject &Values) {
  RequestedAppearance = Values;
  Dirty = true;
  ApplyPremiumAccess();
  // 轮询间隔在外观中实时显示 (PollMs/PollSeconds)。重新启动
  // 活动定时器，因此更短的间隔立即生效，而不是
  // 在先前安排的价格变动之后。
  if (Enabled && (Graphics || DirectRasterPaint()) && !ShuttingDown)
    TickTimer.start(CurrentTickIntervalMs());
}

void VisualOverlayModule::Preview() {
  if (ShuttingDown || !HasPremiumAccess())
    return;
  PreviewTimer.start();
  ApplyPremiumAccess();
}

void VisualOverlayModule::RefreshRenderer() {
  Dirty = true;
  QueueRefresh();
}

void VisualOverlayModule::ReapplyAccess() {
  ApplyPremiumAccess();
}

void VisualOverlayModule::ApplyPremiumAccess() {
  const bool Allowed = !ShuttingDown && HasPremiumAccess();
  const bool ShouldShow = Allowed && (PreviewTimer.isActive() || RequestedEnabled);
  if (!ShouldShow) {
    StopOverlay();
    return;
  }
  if (Enabled && (Graphics || DirectRasterPaint())) {
    Dirty = true;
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

void VisualOverlayModule::ScheduleRetry() {
  if (ShuttingDown || !HasPremiumAccess() ||
      (!RequestedEnabled && !PreviewTimer.isActive()))
    return;
  if (!RetryTimer.isActive())
    RetryTimer.start();
}

bool VisualOverlayModule::StartOverlay() {
  if (!DirectRasterPaint() && !Graphics) {
    Graphics = std::make_unique<ImGuiFrameRenderer>();
    if (!Graphics->Initialize(RenderFonts::ConfiguredOptions()))
      return false;
    const QPointer<VisualOverlayModule> Guard(this);
    Graphics->SetMsdfReadyCallback([Guard] {
      if (Guard)
        Guard->QueueRefresh();
    });
  }
  // 在第一次绘制之前播种模块状态：仅生成的模块
  // 内容（窗口 ESP，窗口信息）不得保持为空，直到
  // 第一次轮询，Preview() 必须立即渲染。首先启用启用，以便
  // Tick()/IsPreviewing() 看到的状态与计划的刻度相同。
  Enabled = true;
  const qint64 NowNs = QDateTime::currentMSecsSinceEpoch() * 1'000'000;
  if (Tick(NowNs, RequestedAppearance))
    Dirty = true;
  if (!UpdateFrame()) {
    StopOverlay(false);
    return false;
  }
  show();
  TickTimer.start(CurrentTickIntervalMs());
  return true;
}

int VisualOverlayModule::CurrentTickIntervalMs() const {
  return std::clamp(TickIntervalMs(RequestedAppearance), 16, 5000);
}

void VisualOverlayModule::StopOverlay(bool CancelPreview) {
  Enabled = false;
  if (CancelPreview)
    PreviewTimer.stop();
  RetryTimer.stop();
  TickTimer.stop();
  hide();
  Frame = {};
  Graphics.reset();
}

void VisualOverlayModule::RunTick() {
  if (ShuttingDown || !Enabled || (!DirectRasterPaint() && !Graphics))
    return;
  const qint64 NowNs = QDateTime::currentMSecsSinceEpoch() * 1'000'000;
  const bool Changed = Tick(NowNs, RequestedAppearance);
  if (Changed)
    Dirty = true;
  const bool NeedUpdate = !DirectRasterPaint() || Dirty;
  if (NeedUpdate && !UpdateFrame()) {
    StopOverlay(false);
    ScheduleRetry();
    return;
  }
  if (Enabled && (Graphics || DirectRasterPaint()))
    TickTimer.start(CurrentTickIntervalMs());
}

bool VisualOverlayModule::UpdateFrame() {
  if (ShuttingDown || !HasPremiumAccess() ||
      (!DirectRasterPaint() && !Graphics))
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

  QSize Logical;
  if (AutoPlace()) {
    Logical = DesignSize(RequestedAppearance).expandedTo({1, 1});
    VisualModulePlacement Placement = ReadPlacement(RequestedAppearance);
    const float VScale = ViewportScale();
    Placement.OffsetX = int(std::lround(Placement.OffsetX * VScale));
    Placement.OffsetY = int(std::lround(Placement.OffsetY * VScale));
    const QRect Target = Placement.Resolve(Available, Logical);
    if (size() != Logical)
      resize(Logical);
    if (position() != Target.topLeft())
      setPosition(Target.topLeft());
  } else {
    PositionSelf(Available, RequestedAppearance);
    Logical = size().expandedTo({1, 1});
  }

  if (DirectRasterPaint()) {
    LastRenderNs = QDateTime::currentMSecsSinceEpoch() * 1'000'000;
    Dirty = false;
    if (isVisible())
      update();
    return true;
  }

  const qreal Dpi = EffectiveDpr();
  const QSize Pixels(qMax(1, qRound(Logical.width() * Dpi)),
                     qMax(1, qRound(Logical.height() * Dpi)));
  const qint64 NowNs = QDateTime::currentMSecsSinceEpoch() * 1'000'000;
  const float Delta = LastRenderNs < 0
      ? 1.0f / 30.0f
      : std::clamp(float(NowNs - LastRenderNs) / float(KNsPerSecond), .001f, .5f);
  const float Alpha = std::clamp(ReadInt(RequestedAppearance, "Opacity", 100, 0, 100) / 100.0f,
                                 0.0f, 1.0f);
  Graphics->SetOptions(RenderFonts::ConfiguredOptions());
  const QImage Rendered = Graphics->Frame(Pixels, Logical, Delta, [&] {
    MsdfTextRoutes.clear();
    DrawContent(ImGui::GetBackgroundDrawList(), Alpha, RequestedAppearance);
  });
  if (Rendered.isNull())
    return false;
  Frame = Rendered;
  Frame.setDevicePixelRatio(Dpi);
  LastRenderNs = NowNs;
  Dirty = false;
  if (isVisible())
    update();
  return true;
}

void VisualOverlayModule::QueueRefresh() {
  if (ShuttingDown || RefreshQueued)
    return;
  RefreshQueued = true;
  const QPointer<VisualOverlayModule> Guard(this);
  QTimer::singleShot(0, this, [Guard] {
    if (!Guard)
      return;
    Guard->RefreshQueued = false;
    if (Guard->ShuttingDown)
      return;
    if (!Guard->Enabled) {
      Guard->ApplyPremiumAccess();
      return;
    }
    if (!Guard->UpdateFrame()) {
      Guard->StopOverlay(false);
      Guard->ScheduleRetry();
    }
  });
}

void VisualOverlayModule::ConnectScreenSignals() {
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

qreal VisualOverlayModule::EffectiveDpr() const {
  QScreen *Display = screen();
  if (!Display)
    Display = QGuiApplication::primaryScreen();
  if (Display && Display->devicePixelRatio() > 0.0)
    return Display->devicePixelRatio();
  return devicePixelRatio() > 0.0 ? devicePixelRatio() : 1.0;
}

float VisualOverlayModule::ViewportScale() const {
  QScreen *Display = screen();
  if (!Display)
    Display = QGuiApplication::primaryScreen();
  if (!Display)
    return 1.0f;
  const QRect Available = Display->availableGeometry();
  if (Available.isEmpty())
    return 1.0f;
  const float Ratio =
      std::sqrt(std::max(360.0f, float(Available.height())) / 1040.0f);
  return std::clamp(Ratio, 0.74f, 1.32f);
}

bool VisualOverlayModule::event(QEvent *Event) {
  const QEvent::Type Type = Event->type();
  const bool Result = QRasterWindow::event(Event);
  if (Type == QEvent::ScreenChangeInternal)
    ConnectScreenSignals();
  if (Type == QEvent::ScreenChangeInternal ||
      Type == QEvent::DevicePixelRatioChange || Type == QEvent::LanguageChange)
    QueueRefresh();
  return Result;
}

void VisualOverlayModule::paintEvent(QPaintEvent *) {
  if (Frame.isNull())
    return;
  QPainter Painter(this);
  Painter.setCompositionMode(QPainter::CompositionMode_Source);
  Painter.drawImage(QRect(QPoint(), size()), Frame);
}

float VisualOverlayModule::MeasureText(float Size, const QString &Text) {
  if (!Graphics || Text.isEmpty())
    return 0.0f;
  bool UseMsdf = false;
  auto It = MsdfTextRoutes.constFind(Text);
  if (It != MsdfTextRoutes.constEnd()) {
    UseMsdf = It.value();
  } else {
    UseMsdf = Graphics->IsMsdfTextReady(Text);
    MsdfTextRoutes.insert(Text, UseMsdf);
  }
  return UseMsdf ? Graphics->MeasureMsdfText(Size, Text)
                 : Graphics->MeasureBitmapText(Size, Text);
}

void VisualOverlayModule::DrawLabel(ImDrawList *Draw, float X, float Y,
                                    float Size, unsigned Color,
                                    const QString &Text, unsigned OutlineColor,
                                    float OutlineRadius,
                                    float OutlineSoftness) {
  if (!Draw || Text.isEmpty())
    return;
  const ImVec2 At(std::round(X), std::round(Y));
  bool UseMsdf = false;
  if (Graphics) {
    auto It = MsdfTextRoutes.constFind(Text);
    if (It != MsdfTextRoutes.constEnd()) {
      UseMsdf = It.value();
    } else {
      UseMsdf = Graphics->IsMsdfTextReady(Text);
      MsdfTextRoutes.insert(Text, UseMsdf);
    }
  }
  if (UseMsdf) {
    std::optional<MsdfTextGradient> Style;
    if (OutlineRadius > 0.0f && (OutlineColor & IM_COL32_A_MASK) != 0) {
      MsdfTextGradient OutlineStyle{Color, 0.0f};
      OutlineStyle.OutlineColor = OutlineColor;
      OutlineStyle.OutlineRadius = OutlineRadius;
      OutlineStyle.OutlineSoftness = OutlineSoftness;
      Style = OutlineStyle;
    }
    if (Graphics->DrawMsdfText(Draw, At, Size, Color, Text, Style))
      return;
  }
  ImGui::PushFont(nullptr, Size);
  const QByteArray Utf8 = Text.toUtf8();
  const char *Begin = Utf8.constData();
  const char *End = Begin + Utf8.size();
  if (OutlineRadius > 0.0f && (OutlineColor & IM_COL32_A_MASK) != 0) {
    const unsigned RawAlpha = (OutlineColor >> 24) & 0xFFu;
    const unsigned DropAlpha = std::min(255u, (RawAlpha * 78u) / 100u);
    const unsigned DropColor =
        (OutlineColor & 0x00FFFFFFu) | (DropAlpha << 24);
    Draw->AddText(ImVec2(At.x + 1.0f, At.y + 1.0f), DropColor, Begin, End);
    const unsigned BaseAlpha = std::min(255u, (RawAlpha * 38u) / 100u);
    const unsigned BaseColor =
        (OutlineColor & 0x00FFFFFFu) | (BaseAlpha << 24);
    Draw->AddText(ImVec2(At.x, At.y + 1.0f), BaseColor, Begin, End);
  }
  Draw->AddText(At, Color, Begin, End);
  ImGui::PopFont();
}

QColor VisualOverlayModule::ReadColor(const QJsonObject &Values, const char *Key,
                                      const QColor &Fallback) {
  const QColor Parsed(Values.value(QLatin1String(Key)).toString());
  return Parsed.isValid() ? Parsed : Fallback;
}

int VisualOverlayModule::ReadInt(const QJsonObject &Values, const char *Key,
                                 int Fallback, int Minimum, int Maximum) {
  return std::clamp(Values.value(QLatin1String(Key)).toInt(Fallback), Minimum,
                    Maximum);
}

bool VisualOverlayModule::ReadBool(const QJsonObject &Values, const char *Key,
                                   bool Fallback) {
  return Values.value(QLatin1String(Key)).toBool(Fallback);
}

VisualModulePlacement VisualOverlayModule::ReadPlacement(
    const QJsonObject &Values) {
  VisualModulePlacement Result;
  Result.Anchor = ReadInt(Values, "Anchor", Result.Anchor, 0, 8);
  Result.OffsetX = ReadInt(Values, "OffsetX", Result.OffsetX, -2000, 2000);
  Result.OffsetY = ReadInt(Values, "OffsetY", Result.OffsetY, -2000, 2000);
  return Result;
}

VisualModuleRegistry::VisualModuleRegistry(Loader Load, Saver Save)
    : LoaderFn(std::move(Load)), SaverFn(std::move(Save)) {
  Add(new KernelBadgeModule());
  Add(new GuardTickerModule());
  Add(new IntegrityModule());
  Add(new WindowEspModule());
  Add(new WindowInfoModule());
  Add(new WatermarkModule());
  Add(new VtStatusModule());
  Add(new ProcNetHudModule());
  Add(new CursorProbeModule());
  Add(new KeystrokesModule());
  Add(new NotificationFeedModule());
}

VisualModuleRegistry::~VisualModuleRegistry() {
  for (auto *Module : Instances)
    delete Module;
  Instances.clear();
}

void VisualModuleRegistry::Add(VisualOverlayModule *Module) {
  if (Module)
    Instances.append(Module);
}

VisualOverlayModule *VisualModuleRegistry::Find(const QString &Id) const {
  for (auto *Module : Instances)
    if (Module->Id() == Id)
      return Module;
  return nullptr;
}

void VisualModuleRegistry::Load() {
  for (auto *Module : Instances) {
    QJsonObject State;
    if (LoaderFn)
      State = LoaderFn(Module->Id());
    QJsonObject Appearance = Module->DefaultAppearance();
    const QJsonObject Stored = State.value("Appearance").toObject();
    for (auto It = Stored.begin(); It != Stored.end(); ++It)
      Appearance.insert(It.key(), It.value());
    Module->SetAppearance(Appearance);
    const bool DefaultEnabled =
        Module->Id() == QLatin1String("notifications");
    Module->SetEnabled(
        State.contains("Enabled") ? State.value("Enabled").toBool(false)
                                  : DefaultEnabled);
  }
}

void VisualModuleRegistry::SetEnabled(const QString &Id, bool Value,
                                      bool Persist) {
  auto *Module = Find(Id);
  if (!Module)
    return;
  const bool WasEnabled = Module->IsRequestedEnabled();
  Module->SetEnabled(Value);
  if (Persist && SaverFn)
    SaverFn(Id, QJsonObject{{"Enabled", Value},
                            {"Appearance", Module->Appearance()}});
  if (Persist && WasEnabled != Value) {
    PushVisualNotification(
        Value ? VisualNotificationKind::Success : VisualNotificationKind::Info,
        TranslateText(Module->Title()),
        Value ? TranslateText("Enabled") : TranslateText("Disabled"));
  }
  if (Changed)
    Changed();
}

void VisualModuleRegistry::SaveAppearance(const QString &Id,
                                         const QJsonObject &Values) {
  auto *Module = Find(Id);
  if (!Module)
    return;
  Module->SetAppearance(Values);
  if (SaverFn)
    SaverFn(Id, QJsonObject{{"Enabled", Module->IsRequestedEnabled()},
                            {"Appearance", Values}});
  if (Changed)
    Changed();
}

void VisualModuleRegistry::ReapplyAccess() {
  for (auto *Module : Instances)
    Module->ReapplyAccess();
}

QList<VisualModuleListEntry> VisualModuleRegistry::Entries() const {
  QList<VisualModuleListEntry> Result;
  for (auto *Module : Instances) {
    if (!Module->IsEnabled())
      continue;
    const QString Tag = Module->StatusTag();
    Result.append({Module->Id(), TranslateText(Module->Title()),
                   Tag.isEmpty() ? TranslateText("On") : Tag});
  }
  return Result;
}

int VisualModuleRegistry::EnabledCount() const {
  int Count = 0;
  for (auto *Module : Instances)
    if (Module->IsEnabled())
      ++Count;
  return Count;
}

} // namespace AegisNT
