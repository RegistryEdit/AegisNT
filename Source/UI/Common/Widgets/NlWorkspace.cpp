#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "NlWorkspace.h"
#include "../../../AppContext.h"
#include "../../../Core/Configuration/ServerEndpoints.h"
#include "../../../Services/SystemOperations.h"
#include "../../../Services/FileOperationService.h"
#include "../../Pages/PageRegistry.h"
#include "../RuntimeLanguage.h"
#include "ImGuiFrameRenderer.h"
#include "NlDrawing.h"
#include "NlQtBridge.h"
#ifdef IMGUI_ENABLE_TEST_ENGINE
#include "imgui_internal.h"
#endif
#include <QClipboard>
#include <QCryptographicHash>
#include <QDesktopServices>
#include <QDir>
#include <QGuiApplication>
#include <QInputMethod>
#include <QInputMethodEvent>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QKeySequence>
#include <QMouseEvent>
#include <QNetworkReply>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QPromise>
#include <QRegion>
#include <QSaveFile>
#include <QScreen>
#include <QSettings>
#include <QStorageInfo>
#include <QSysInfo>
#include <QSurfaceFormat>
#include <QThread>
#include <QUrl>
#include <algorithm>
#include <cfloat>
#include <span>
#include <string_view>
#include <vector>

namespace AegisNT {
namespace {
using namespace NlDrawing;
namespace P = Palette;
constexpr int Toolbar = 72;
constexpr float RowHeight = 38;
constexpr qreal WindowRadius = 16;
struct Tab {
  const char *Page;
  const char *Label;
  bool Details = false;
};
struct Group {
  const char *Section;
  const char *Label;
  Icon Glyph;
  std::vector<Tab> Tabs;
};

const std::array<Group, 10> Groups{
    {{"Workspace",
      "Overview",
      Icon::Target,
      {{"Information", "General"}, {"Information", "Details", true}}},
     {"Workspace",
      "Settings",
      Icon::Sliders,
      {{"Settings", "General"},
       {"Settings", "All settings", true},
       {"Visual", "Visual"}}},
     {"Workspace",
      "Account",
      Icon::Person,
      {{"Account", "Account"}, {"Chat", "Chat"}}},
     {"System",
      "Processes",
      Icon::World,
      {{"Task", "Task"}, {"Window", "Window"}, {"ServiceManager", "Services"}}},
     {"System",
      "Monitor",
      Icon::Eye,
      {{"Monitor", "Monitor"},
       {"Network", "Network"},
       {"Snapshot", "Snapshot"}}},
     {"System",
      "Storage",
      Icon::Layers,
      {{"File", "File"}, {"Registry", "Registry"}, {"Disk", "Disk"}}},
     {"Tools",
      "Kernel",
      Icon::Shield,
      {{"Driver", "Driver"}, {"Table", "Table"}, {"Callback", "Callback"},
       {"KernelInspector", "KernelInspector"}, {"KernelResearch", "KernelResearch"},
       {"Kernel diagnostics", "Diagnostics"}}},
     {"Tools", "Memory", Icon::Layers, {{"Memory", "Memory"}}},
     {"Tools", "Extensions", Icon::Code, {{"ModuleRun", "ModuleRun"},
       {"ModuleManager", "ModuleManager"}, {"Payload", "Payload"}, {"Hook", "Hook"}}},
     {"Tools", "Utilities", Icon::Tool, {{"Console", "Console"}, {"HotKeys", "HotKeys"}}}}};
QJsonValue Setting(const QString &Section, const QString &Key,
                   const QJsonValue &Default = {}) {
  const auto Values =
      ApplicationContext().Configuration.value(Section).toObject();
  return Values.contains(Key) ? Values.value(Key) : Default;
}
template <size_t N>
void SetText(std::array<char, N> &Buffer, const QString &Text) {
  qstrncpy(Buffer.data(), Text.toUtf8().constData(), N);
}
int PageIndex(std::string_view Name) {
  const auto &Pages = PageDefinitions();
  auto It = std::find_if(Pages.begin(), Pages.end(), [Name](const auto &Page) {
    return Name == Page.Title;
  });
  return It == Pages.end() ? -1 : int(It - Pages.begin());
}
const Group &GroupFor(int Index) {
  const std::string_view Name = PageDefinitions().at(Index).Title;
  for (const auto &Group : Groups)
    for (const auto &Tab : Group.Tabs)
      if (Tab.Page == Name)
        return Group;
  return Groups.front();
}
void CenterLabel(const Canvas &C, float X, float Y, float Width, ImU32 Color,
                 const QByteArray &Text) {
  constexpr float Size = 13.4f;
  const float Length =
      ImGui::GetFont()->CalcTextSizeA(Size, FLT_MAX, 0, Text.constData()).x;
  C.DrawList->PushClipRect({X + 2, Y - 12}, {X + Width - 2, Y + 13}, true);
  C.DrawLabel(Size, X + std::max(4.f, (Width - Length) / 2), Y, Color,
              Text.constData());
  C.DrawList->PopClipRect();
  if (Length > Width - 8 && ImGui::IsItemHovered())
    ImGui::SetTooltip("%s", Text.constData());
}
void WorkspaceBrand(const Canvas &C, float X, float CenterY, float Size,
                    ImFont *Font) {
  Font = Font ? Font : ImGui::GetFont();
  C.DrawLabel(Size, X, CenterY, P::Text, "AEGIS", Font);
  const float Advance = Font->CalcTextSizeA(Size, FLT_MAX, 0, "AEGIS").x;
  C.DrawLabel(Size, X + Advance + Size * .16f, CenterY, P::Blue, "NT", Font);
}
bool Segment(const QByteArray &Label, bool Active) {
  ImGui::PushStyleColor(ImGuiCol_Button, Active ? P::Active : P::Field);
  ImGui::PushStyleColor(ImGuiCol_Text, Active ? P::LightBlue : P::Muted);
  const bool Clicked = ImGui::Button(Label);
  ImGui::PopStyleColor(2);
  return Clicked;
}
struct Card {
  struct Flow {
    ImVec2 Origin;
    float Next[2]{}, Width = 0, Bottom = 0;
    bool Stacked = false;
  };
  static inline Flow Layout;
  static void Begin(ImVec2 Origin, float Width, bool Stacked) {
    Layout.Origin = Origin; Layout.Next[0] = Layout.Next[1] = Origin.y;
    Layout.Width = Width; Layout.Bottom = Origin.y; Layout.Stacked = Stacked;
  }
  Canvas C{{0, 0}, 1};
  float X, Y, Width;
  bool Open = true;
  float ClipBottom = 0;
  struct ContentClip {
    ImDrawList *Draw;
    ContentClip(const Card &Card) : Draw(Card.C.DrawList) {
      Draw->PushClipRect({Card.X, Card.Y - 4},
                        {Card.X + Card.Width, std::max(Card.Y - 4, Card.ClipBottom)}, true);
    }
    ~ContentClip() { Draw->PopClipRect(); }
  };
  Card(float Left, float Top, float W, int Rows, Icon Glyph,
       const QByteArray &Title)
      : X(Left), Y(Top + 26), Width(W) {
    const int Column = !Layout.Stacked && Left > Layout.Origin.x + 2 ? 1 : 0;
    Top = Layout.Next[Column]; X = Layout.Origin.x + Column * (W + 18);
    Y = Top + 40;
    const auto Id = QByteArray("##card-") + Title;
    auto *State = ImGui::GetStateStorage();
    const auto Key = ImGui::GetID(Id.constData());
    Open = State->GetBool(Key, true);
    if (C.HitArea(Id, X, Top, Width, 36)) { Open = !Open; State->SetBool(Key, Open); }
    const bool Hovered = ImGui::IsItemHovered();
    const float Expansion = NlDrawing::Animate(Key ^ 0x72u, Open ? 1.f : 0.f);
    const float Height = 36 + (Rows * RowHeight + 12) * Expansion;
    ClipBottom = Top + Height - 4;
    const float Radius = NlDrawing::Preferences.CardRadius;
    if (Height > 38) {
      C.FillRect(X, Top + 31, Width, Height - 31, P::Panel, Radius);
      C.DrawBorder(X, Top + 31, Width, Height - 31, NlDrawing::WithAlpha(P::Line, .8f), Radius);
    }
    C.DrawIconGlyph(Glyph, X + 2, Top + 7, 13, P::Blue);
    C.DrawLabel(12.5f, X + 24, Top + 14, Hovered ? P::Text : P::Muted, Title.constData());
    C.DrawChevron(X + Width - 17, Top + 8, 11, P::Muted,
        NlDrawing::Animate(Key ^ 0x71u, Open ? 0.f : .5f));
    Layout.Next[Column] = Top + Height + 18;
    Layout.Bottom = std::max(Layout.Bottom, Layout.Next[Column]);
    if (!Open) return;
    ContentClip Clip(*this);
    for (int I = 1; I < Rows; ++I)
      C.DrawLine(X + 14, Y + I * RowHeight, X + Width - 14, Y + I * RowHeight,
                 NlDrawing::WithAlpha(P::Line, .65f));
  }
  void Label(const QByteArray &Text, float Right) const {
    C.DrawList->PushClipRect({X + 8, Y}, {Right, Y + RowHeight}, true);
    C.DrawLabel(13.4f, X + 12, Y + RowHeight / 2, P::Text, Text.constData());
    C.DrawList->PopClipRect();
  }
  void Value(const QByteArray &Title, const QString &Value) {
    if (!Open) return;
    ContentClip Clip(*this);
    const auto Bytes = Value.toUtf8();
    auto *Font = ImGui::GetFont();
    const float LabelWidth =
        Font->CalcTextSizeA(13.4f, FLT_MAX, 0, Title.constData()).x;
    const float Start = X + std::min(Width * .54f, LabelWidth + 24);
    Label(Title, Start - 4);
    const float Left = std::max(
        Start, X + Width - 12 -
                   Font->CalcTextSizeA(13.4f, FLT_MAX, 0, Bytes.constData()).x);
    C.DrawList->PushClipRect({Start, Y}, {X + Width - 10, Y + RowHeight}, true);
    C.DrawLabel(13.4f, Left, Y + RowHeight / 2, P::Muted, Bytes.constData());
    C.DrawList->PopClipRect();
    if (ImGui::IsMouseHoveringRect({X, Y}, {X + Width, Y + RowHeight}))
      ImGui::SetTooltip("%s", Bytes.constData());
    Y += RowHeight;
  }
  int Choice(const char *Id, const QByteArray &Title, const QStringList &Items,
             int Index, int DisabledIndex = -1,
             const QByteArray &DisabledHint = {}) {
    if (!Open) return Index;
    ContentClip Clip(*this);
    const float ControlWidth = std::clamp(Width * .45f, 108.f, 200.f);
    const float Left = X + Width - ControlWidth - 12;
    Label(Title, Left - 4);
    ImGui::PushID(Id);
    const float Center = Y + RowHeight / 2;
    if (C.HitArea(Id, Left, Center - 12, ControlWidth, 24))
      ImGui::OpenPopup("Options");
    const bool Open = ImGui::IsPopupOpen("Options");
    C.FillRect(Left, Center - 12, ControlWidth, 24, P::Field, 6);
    C.DrawBorder(Left, Center - 12, ControlWidth, 24,
                 Open || ImGui::IsItemHovered() ? P::Dim : P::Line, 6);
    C.DrawList->PushClipRect({Left + 5, Y}, {Left + ControlWidth - 18, Y + RowHeight}, true);
    C.DrawLabel(14, Left + 8, Center, P::Text,
                Items.value(Index).toUtf8().constData());
    C.DrawList->PopClipRect();
    C.DrawChevron(Left + ControlWidth - 16, Center - 5, 10, P::Muted, Open ? 1.f : 0.f);
    ImGui::SetNextWindowPos({Left, Center + 14});
    ImGui::SetNextWindowSize({ControlWidth, 0});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {6, 5});
    if (ImGui::BeginPopup("Options")) {
      for (int I = 0; I < Items.size(); ++I) {
        ImGui::BeginDisabled(I == DisabledIndex);
        if (NlDrawing::ComboItem(Items.at(I).toUtf8().constData(), Index == I))
          Index = I;
        ImGui::EndDisabled();
        if (I == DisabledIndex && !DisabledHint.isEmpty() &&
            ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
          ImGui::SetTooltip("%s", DisabledHint.constData());
      }
      ImGui::EndPopup();
    }
    ImGui::PopStyleVar();
    ImGui::PopID();
    Y += RowHeight;
    return Index;
  }
  bool Toggle(const char *Id, const QByteArray &Title, bool On) {
    if (!Open) return On;
    ContentClip Clip(*this);
    const float Left = X + Width - 44, Center = Y + RowHeight / 2;
    Label(Title, Left - 4);
    if (C.HitArea(Id, Left - 3, Center - 14, 36, 28))
      On = !On;
    const float Amount = NlDrawing::Animate(ImGui::GetID(Id) ^ 0x4512u, On ? 1.f : 0.f);
    C.FillRect(Left, Center - 10, 32, 20,
               NlDrawing::Mix(P::Field, P::Blue, Amount), 10);
    C.DrawBorder(Left, Center - 10, 32, 20,
                 NlDrawing::Mix(P::Line, P::Blue, Amount), 10);
    C.FillCircle(Left + 10 + Amount * 12, Center, 7, On ? P::Text : P::Muted);
    Y += RowHeight;
    return On;
  }
  bool ButtonRow(const char *Id, const QByteArray &Caption) {
    if (!Open) return false;
    ContentClip Clip(*this);
    const float Left = X + 12, ButtonWidth = Width - 24;
    const float Center = Y + RowHeight * .5f;
    const bool Pressed = C.HitArea(Id, Left, Center - 14, ButtonWidth, 28);
    C.FillRect(Left, Center - 14, ButtonWidth, 28,
               ImGui::IsItemHovered() ? P::Active : P::Field, 6);
    C.DrawBorder(Left, Center - 14, ButtonWidth, 28, P::Line, 6);
    CenterLabel(C, Left, Center, ButtonWidth, P::Text, Caption);
    Y += RowHeight;
    return Pressed;
  }
  int Slider(const char *Id, const QByteArray &Title, int Value, int Minimum,
             int Maximum, const char *Unit = "%") {
    if (!Open) return Value;
    ContentClip Clip(*this);
    const auto MeasureValue = [Unit](int Number) {
      const auto Text = QByteArray::number(Number) + Unit;
      return ImGui::GetFont()->CalcTextSizeA(13.4f, FLT_MAX, 0, Text.constData()).x + 14.f;
    };
    const float ValueWidth = std::max({34.f, MeasureValue(Value),
                                      MeasureValue(Minimum), MeasureValue(Maximum)});
    const float ValueLeft = X + Width - 12 - ValueWidth;
    const float Track = std::clamp(Width * .34f, 64.f, 158.f);
    const float Left = ValueLeft - Track - 12;
    Label(Title, Left - 4);
    ImGui::SetCursorScreenPos({Left, Y + (RowHeight - ImGui::GetFontSize() - 6.f) * .5f});
    ImGui::SetNextItemWidth(Track);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {0, 3});
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, 0);
    ImGui::SliderInt(Id, &Value, Minimum, Maximum, "",
                     ImGuiSliderFlags_AlwaysClamp);
    ImGui::PopStyleVar(2);
    const float Center = Y + RowHeight / 2;
    const float Fraction = float(Value - Minimum) / float(Maximum - Minimum);
    const float Thumb = Left + Track * Fraction;
    C.FillRect(Left, Center - 2, Track, 4, NlDrawing::Mix(P::Line, P::Muted, .12f), 2);
    C.FillRect(Left, Center - 2, Thumb - Left, 4, P::Blue, 2);
    C.FillCircle(Thumb, Center, 5.5f, P::Blue);
    if (ImGui::IsItemFocused() && ImGui::GetIO().NavVisible)
      C.DrawBorder(Left - 5, Center - 10, Track + 10, 20, P::Blue, 3);
    C.FillRect(ValueLeft, Center - 11, ValueWidth, 22, P::Field, 6);
    C.DrawBorder(ValueLeft, Center - 11, ValueWidth, 22, P::Line, 6);
    CenterLabel(C, ValueLeft, Center, ValueWidth, P::Muted,
                QByteArray::number(Value) + Unit);
    Y += RowHeight;
    return Value;
  }
};
ImGuiKey NavigationKey(int Key) {
  if (Key >= Qt::Key_A && Key <= Qt::Key_Z)
    return ImGuiKey(ImGuiKey_A + Key - Qt::Key_A);
  if (Key >= Qt::Key_0 && Key <= Qt::Key_9)
    return ImGuiKey(ImGuiKey_0 + Key - Qt::Key_0);
  switch (Key) {
  case Qt::Key_Backspace:
    return ImGuiKey_Backspace;
  case Qt::Key_Delete:
    return ImGuiKey_Delete;
  case Qt::Key_Insert:
    return ImGuiKey_Insert;
  case Qt::Key_Home:
    return ImGuiKey_Home;
  case Qt::Key_End:
    return ImGuiKey_End;
  case Qt::Key_PageUp:
    return ImGuiKey_PageUp;
  case Qt::Key_PageDown:
    return ImGuiKey_PageDown;
  case Qt::Key_Up:
    return ImGuiKey_UpArrow;
  case Qt::Key_Down:
    return ImGuiKey_DownArrow;
  case Qt::Key_Left:
    return ImGuiKey_LeftArrow;
  case Qt::Key_Right:
    return ImGuiKey_RightArrow;
  case Qt::Key_Space:
    return ImGuiKey_Space;
  case Qt::Key_Return:
  case Qt::Key_Enter:
    return ImGuiKey_Enter;
  case Qt::Key_Escape:
    return ImGuiKey_Escape;
  case Qt::Key_Backtab:
  case Qt::Key_Tab:
    return ImGuiKey_Tab;
  default:
    return ImGuiKey_None;
  }
}
} // namespace

NlWorkspace::NlWorkspace(WorkspaceActions Services)
    : Actions(std::move(Services)) {
  Bridge = std::make_unique<NlQtBridge>(this, [this](int Index) {
    return Actions.CreatePage ? Actions.CreatePage(Index, Island) : nullptr;
  }, [this](const QString &Text) { Notice(Text); });
  Bridge->SetIconResolver([this](const QIcon &Icon, int Pixels) {
    return Graphics ? Graphics->IconTexture(Icon, Pixels) : quint64(0);
  });
  setTitle("AegisNT");
  setFlags(Qt::Window | Qt::FramelessWindowHint);
  // A raster window needs an alpha surface before its native handle is created.
  // Otherwise transparent corners in the rendered image become black on Windows.
  auto Surface = format();
  Surface.setAlphaBufferSize(8);
  setFormat(Surface);
  const QRect Area = screen()->availableGeometry();
  const QSize Available = (Area.size() - QSize(32, 32)).expandedTo({1, 1});
  setMinimumSize(QSize(760, 520).boundedTo(Available));
  const QSize Preferred(Setting("Application", "Width", 1280).toInt(1280),
                        Setting("Application", "Height", 800).toInt(800));
  resize(Preferred.expandedTo(minimumSize()).boundedTo(Available));
  setPosition(Area.center() - QPoint(width() / 2, height() / 2));
  RepaintTimer.setInterval(33);
  connect(&RepaintTimer, &QTimer::timeout, this, [this] {
    if (isExposed())
      update();
  });
  connect(&Island, &DynamicIsland::EnabledChanged, this,
          [this](bool On) {
            // Permission revocation stops the overlay without erasing the
            // member's saved preference for their next Premium session.
            if (HasPremiumAccess())
              Set("Visual", "DynamicIsland", On);
          });
  const QPointer<NlWorkspace> Guard(this);
  ApplicationContext().AccountSessionListeners.push_back([Guard] {
    if (!Guard)
      return false;
    QTimer::singleShot(0, Guard.data(), [Guard] {
      if (Guard) {
        Guard->RefreshPremiumAccess();
        Guard->update();
      }
    });
    return true;
  });
  connect(&Island, &DynamicIsland::RenderFailed, this, [this] {
    Notice(
        TranslateText("Could not render the desktop overlay with DirectX 11."));
  });
  ChatModel.OnError = [this](const QString &Error) { Notice(Error); };
  ChatModel.OnLocalTitleChanged = [](const QString &Title) {
    ApplicationContext().Account.Title = Title;
    NotifyUserTitleChanged(ApplicationContext().Account.UserName, Title);
  };
  Workers.setMaxThreadCount(1);
  connect(&SnapshotWatch, &QTimer::timeout, this, [this] { CaptureSnapshotInto(1, true); });
  connect(&FileInspection, &QFutureWatcher<QJsonObject>::finished, this, [this] {
    if (CurrentPage == PageIndex("File")) DetailRecord = FileInspection.result();
    update();
  });
  connect(&SnapshotQuery, &QFutureWatcher<QJsonObject>::finished, this, [this] {
    const auto Result = SnapshotQuery.result();
    SnapshotMessage = Result["message"].toString();
    Snapshots[CaptureSlot] = Result["document"].toObject();
    ShowDiff = CompareAfterCapture;
    HasComparison = ShowDiff;
    Differences = {};
    if (ShowDiff) {
      QString Warnings;
      Differences = Actions.CompareSnapshots(Snapshots[0], Snapshots[1], Warnings);
      if (!Warnings.isEmpty()) SnapshotMessage += "\n" + Warnings;
    }
    if (CurrentPage == PageIndex("Snapshot")) ShowSnapshotRecords();
    update();
  });
  connect(&Query, &QFutureWatcher<QJsonArray>::finished, this, [this] {
    QueryPending = false;
    if (RefreshQueued) {
      RefreshQueued = false;
      RefreshRecords();
      return;
    }
    if (QueryGeneration != PageGeneration) return;
    ReplaceRecords(Query.result());
    update();
  });
}
NlWorkspace::~NlWorkspace() { Bridge.reset(); Workers.waitForDone(); }
qreal NlWorkspace::WindowCornerRadius() const {
  if (windowStates() & (Qt::WindowMaximized | Qt::WindowFullScreen))
    return 0;
  return std::max(qreal(0), std::min({WindowRadius, width() * .5, height() * .5}));
}
void NlWorkspace::UpdateWindowShape() {
  const qreal Radius = WindowCornerRadius();
  const qreal Scale = devicePixelRatio();
  if (WindowShapeSize == size() && WindowShapeRadius == Radius &&
      qFuzzyCompare(WindowShapeScale, Scale))
    return;
  WindowShapeSize = size();
  WindowShapeScale = Scale;
  WindowShapeRadius = Radius;
  if (Radius <= 0 || size().isEmpty()) {
    ResizeEdges = {};
    setMask(QRegion());
    return;
  }
  // QWindow converts this logical-pixel input region to the current screen's
  // native pixels. Leave one logical pixel around the visible curve so the
  // integer region cannot trim its antialiased edge at fractional DPI scales.
  QPainterPath InputShape;
  InputShape.addRoundedRect(QRectF(QPointF(), QSizeF(size())).adjusted(-1, -1, 1, 1),
                            Radius + 1, Radius + 1);
  setMask(QRegion(InputShape.toFillPolygon().toPolygon()) &
          QRegion(QRect(QPoint(), size())));
}
void NlWorkspace::FinishWindowFrame() {
  const qreal Radius = WindowCornerRadius();
  if (Radius <= 0 || Frame.isNull() || size().isEmpty())
    return;
  QPainter Painter(&Frame);
  Painter.setRenderHint(QPainter::Antialiasing);
  // Use the actual render-target dimensions rather than rounding DPR ourselves.
  // This keeps the curve aligned at 125/150/175% and during cross-screen resize.
  Painter.scale(qreal(Frame.width()) / width(), qreal(Frame.height()) / height());
  QPainterPath Outside;
  Outside.setFillRule(Qt::OddEvenFill);
  Outside.addRect(QRectF(QPointF(), QSizeF(size())));
  Outside.addRoundedRect(QRectF(QPointF(), QSizeF(size())), Radius, Radius);
  Painter.setCompositionMode(QPainter::CompositionMode_DestinationOut);
  Painter.fillPath(Outside, Qt::white);
  Painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
  const auto Edge = ImGui::ColorConvertU32ToFloat4(P::Line);
  Painter.setPen(QPen(QColor::fromRgbF(Edge.x, Edge.y, Edge.z, .9), 1));
  Painter.setBrush(Qt::NoBrush);
  Painter.drawRoundedRect(QRectF(.5, .5, width() - 1., height() - 1.),
                           std::max(qreal(0), Radius - .5),
                           std::max(qreal(0), Radius - .5));
}
QByteArray NlWorkspace::T(const char *Key) const {
  return TranslateText(QString::fromUtf8(Key)).toUtf8();
}
QString NlWorkspace::AccountName() const {
  const auto &Account = ApplicationContext().Account;
  return Account.IsLoggedIn ? Account.UserName : TranslateText("Guest");
}
QString NlWorkspace::EditionName() const {
  const auto &Account = ApplicationContext().Account;
  return Account.IsLoggedIn
             ? TranslateText(Account.Premium ? "Premium edition"
                                             : "Standard edition")
             : QString();
}
bool NlWorkspace::CanOpen(int Index) const {
  if (Index < 0 || Index >= int(PageDefinitions().size()) ||
      (Index == KVisualPageIndex && !HasPremiumAccess()) ||
      (Index == PageIndex("Chat") && !ApplicationContext().Account.IsLoggedIn))
    return false;
  const auto &Tabs = GroupFor(Index).Tabs;
  return std::any_of(Tabs.begin(), Tabs.end(), [Index](const Tab &Entry) {
    return PageIndex(Entry.Page) == Index;
  });
}

bool NlWorkspace::Initialize(bool RequireLogin) {
  Graphics = std::make_unique<ImGuiFrameRenderer>();
  if (!Graphics->Initialize()) {
    Graphics.reset();
    return false;
  }
  Graphics->Input([this](ImGuiIO &Io) {
    Io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
#ifdef IMGUI_ENABLE_TEST_ENGINE
    ImGui::GetCurrentContext()->TestEngineHookItems = true;
#endif
    auto &S = ImGui::GetStyle();
    S.FontSizeBase = 14.f;
    S.WindowPadding = {16, 14};
    S.FramePadding = {10, 8};
    S.CellPadding = {10, 4};
    S.ItemSpacing = {10, 10};
    S.WindowBorderSize = 0;
    S.PopupRounding = 9;
    S.FrameRounding = 5;
    S.ChildRounding = 9;
    S.ChildBorderSize = 1;
    S.SeparatorTextBorderSize = 1;
    S.SeparatorTextPadding = {0, 3};
    S.GrabRounding = 6;
    S.FrameBorderSize = 1;
    S.ScrollbarSize = 11;
    auto Set = [&](ImGuiCol Slot, ImU32 Color) {
      S.Colors[Slot] = ImGui::ColorConvertU32ToFloat4(Color);
    };
    Set(ImGuiCol_WindowBg, P::Background);
    Set(ImGuiCol_PopupBg, P::MenuBackground);
    Set(ImGuiCol_TitleBg, P::Panel);
    Set(ImGuiCol_TitleBgActive, P::Active);
    Set(ImGuiCol_ModalWindowDimBg, IM_COL32(0, 0, 0, 150));
    Set(ImGuiCol_Border, P::Line);
    Set(ImGuiCol_Separator, P::Line);
    Set(ImGuiCol_Text, P::Text);
    Set(ImGuiCol_TextDisabled, P::Dim);
    Set(ImGuiCol_FrameBg, P::Field);
    Set(ImGuiCol_FrameBgHovered, P::Active);
    Set(ImGuiCol_FrameBgActive, P::Active);
    Set(ImGuiCol_Button, P::Field);
    Set(ImGuiCol_ButtonHovered, P::Active);
    Set(ImGuiCol_ButtonActive, IM_COL32(38, 54, 85, 255));
    Set(ImGuiCol_TableHeaderBg, P::Active);
    Set(ImGuiCol_TableRowBgAlt, IM_COL32(14, 19, 28, 255));
    Set(ImGuiCol_TableBorderLight, P::Line);
    Set(ImGuiCol_TableBorderStrong, P::Line);
    Set(ImGuiCol_ScrollbarBg, P::Panel);
    Set(ImGuiCol_ScrollbarGrab, IM_COL32(49, 54, 68, 255));
    Set(ImGuiCol_ScrollbarGrabHovered, IM_COL32(70, 80, 101, 255));
    Set(ImGuiCol_ScrollbarGrabActive, P::Blue);
    Set(ImGuiCol_CheckMark, P::LightBlue);
    Set(ImGuiCol_Header, P::Active);
    Set(ImGuiCol_HeaderHovered, IM_COL32(32, 48, 77, 255));
    Set(ImGuiCol_SliderGrab, P::Blue);
    Set(ImGuiCol_SliderGrabActive, P::LightBlue);
    Set(ImGuiCol_NavCursor, P::Blue);
    const QString File = qEnvironmentVariable("WINDIR") + "/Fonts/segoeuib.ttf";
    if (QFileInfo::exists(File))
      Logo = Io.Fonts->AddFontFromFileTTF(File.toUtf8().constData(), 26.5f);
    if (Logo) {
      ImFontConfig Fallback;
      Fallback.MergeMode = true;
      for (const char *Name : {"msyhbd.ttc", "msyh.ttc", "Deng.ttf", "simsun.ttc"}) {
        const QString Path = qEnvironmentVariable("WINDIR") + "/Fonts/" + Name;
        if (QFileInfo::exists(Path) && Io.Fonts->AddFontFromFileTTF(Path.toUtf8().constData(), 26.5f, &Fallback)) break;
      }
    }
  });
  Graphics->Input([this](ImGuiIO &Io) {
    Io.BackendPlatformUserData = this;
    ImGui::GetPlatformIO().Platform_SetImeDataFn =
        [](ImGuiContext *, ImGuiViewport *, ImGuiPlatformImeData *Data) {
          auto *Window = static_cast<NlWorkspace *>(
              ImGui::GetIO().BackendPlatformUserData);
          Window->InputRect = QRectF(Data->InputPos.x, Data->InputPos.y, 1,
                                     Data->InputLineHeight);
          QGuiApplication::inputMethod()->update(Qt::ImCursorRectangle |
                                                 Qt::ImEnabled);
        };
  });
  Ready = true;
  Clock.start();
  StartupLogin = RequireLogin && !ApplicationContext().Account.IsLoggedIn;
  SetText(User, Setting("Account", "UserName").toString());
  Remember = Setting("Account", "SaveCredentials", false).toBool();
  AutoLogin = Remember && Setting("Account", "AutoLogin", false).toBool();
  if (Remember && StartupLogin)
    SetText(Password, Actions.SavedPassword());
  if (StartupLogin && AutoLogin && User[0] && Password[0])
    SubmitAccount("/Login");
  setOpacity(
      std::clamp(Setting("Application", "Opacity", 1.).toDouble(), .35, 1.));
  Island.SetOptions(IslandOptions::FromJson(
      Setting("Visual", "IslandAppearance").toObject()));
  if (!StartupLogin)
    FinishStartup();
  RepaintTimer.start();
  return true;
}
void NlWorkspace::FinishStartup() {
  StartupLogin = false;
  if (StartupFinished)
    return;
  StartupFinished = true;
  Island.SetEnabled(Setting("Visual", "DynamicIsland", false).toBool());
  SyncChat();
  if (Actions.Started)
    QTimer::singleShot(0, this, Actions.Started);
}
void NlWorkspace::RequestPage(int Index, bool Details) {
  if (Index == KVisualPageIndex && !HasPremiumAccess()) {
    Notice(TranslateText("Visual features require Premium edition."));
    return;
  }
  if (!CanOpen(Index) || StartupLogin)
    return;
  if (Index == CurrentPage && Details == DetailsOpen)
    return;
  ++PageGeneration;
  RefreshQueued = false;
  CurrentPage = Index;
  DetailsOpen = Details;
  const bool NativePage = Index == PageIndex("Account") || Index == PageIndex("Chat") ||
      Index == KVisualPageIndex ||
      (!Details && (Index == 0 || Index == PageIndex("Settings")));
  Bridge->Activate(NativePage ? -1 : Index);
  SearchRequested = false;
  Filter.fill(0);
  Records = {};
  FilterDirty = true;
  Columns.clear();
  QueryPath.fill(0);
  if (Index == PageIndex("Settings")) {
    SetText(WallpaperPath, Setting("Theme", "WallpaperPath").toString());
    SetText(Shortcuts[0], Setting("Application", "HotkeyToggle").toString());
    SetText(Shortcuts[1], Setting("Application", "HotkeyChat").toString());
    ShortcutMessages = {};
    ShortcutErrors = {};
  }
  PendingFileAction = FileAction::None;
  OpenRecordDetails = false;
  ThreadProcess = 0;
  FileSelection.clear();
  if (Index == PageIndex("File")) {
    if (FileHistory.isEmpty()) {
      FileHistory.append(QDir::homePath());
      HistoryPosition = 0;
    }
    SetText(QueryPath, QDir::toNativeSeparators(FileHistory.at(HistoryPosition)));
  }
  if (Index == PageIndex("Registry"))
    SetText(QueryPath, "HKCU\\Software");
  ChatModel.SetViewActive(Index == PageIndex("Chat"));
  if (Index == PageIndex("Account") &&
      ApplicationContext().Account.IsLoggedIn && !AuthBusy)
    SubmitAccount("/QueryUserType");
  if (Index == PageIndex("Snapshot"))
    ShowSnapshotRecords();
  else
    RefreshRecords();
  update();
}
void NlWorkspace::RefreshPremiumAccess() {
  if (!HasPremiumAccess() && CurrentPage == KVisualPageIndex) {
    RequestPage(PageIndex("Settings"));
    Notice(TranslateText("Visual features require Premium edition."));
  }
}
void NlWorkspace::Notice(const QString &Text) {
  NoticeText = Text;
  NoticeClock.start();
  update();
}
void NlWorkspace::SaveSettings() {
  Notice(TranslateText(Actions.Save(windowState() == Qt::WindowNoState ? size() : QSize()) ? "Settings saved"
                                      : "Could not save settings"));
}
void NlWorkspace::Set(const QString &Section, const QString &Key,
                      const QJsonValue &Value) {
  if (!HasPremiumAccess() &&
      (Section == "Visual" ||
       (Section == "Application" && Key == "InterfaceRenderer" &&
        Value.toString() == "Qt")))
    return;
  if (Setting(Section, Key) != Value)
    Actions.Configure(Section, Key, Value);
}
void NlWorkspace::SetVisual(const QString &Key, const QJsonValue &Value) {
  if (!HasPremiumAccess())
    return;
  auto Object = Setting("Visual", "IslandAppearance").toObject();
  Object[Key] = Value;
  Set("Visual", "IslandAppearance", Object);
  Island.SetOptions(IslandOptions::FromJson(Object));
}

void NlWorkspace::DrawSidebar() {
  Canvas C{{0, 0}, 1};
  const float W = float(width()), H = float(height());
  C.FillGradientV(0, 0, W, H, P::SidebarTop, P::SidebarBottom);
  const auto SurfaceCorners = WindowCornerRadius() > 0
      ? ImDrawFlags_RoundCornersAll : ImDrawFlags_RoundCornersLeft;
  C.FillRect(Sidebar, 0, W - Sidebar, H, P::Background,
             float(WindowRadius), SurfaceCorners);
  C.DrawList->AddRect({Sidebar + .5f, .5f}, {W - .5f, H - .5f},
      NlDrawing::Modulate(NlDrawing::WithAlpha(P::Line, .7f)),
      float(WindowRadius) - .5f, SurfaceCorners);
  const float WordmarkWidth = (Logo ? Logo : ImGui::GetFont())->CalcTextSizeA(24.f, FLT_MAX, 0, "NEVERLOSE").x;
  const float WordmarkSize = 24.f * std::min(1.f, (Sidebar - 44.f) / std::max(1.f, WordmarkWidth));
  NlDrawing::DrawWordmark(C, 22.f, 30, WordmarkSize, Logo);
  C.DrawLabel(10.5f, 23, 52, P::Dim, "SYSTEM WORKSPACE");
  C.DrawLine(20, 71, Sidebar - 20, 71, P::Line);
  ImGui::SetCursorScreenPos({0, 88});
  ImGui::BeginChild("##navigation", {Sidebar - 1.f, H - 164}, ImGuiChildFlags_None);
  C.DrawList = ImGui::GetWindowDrawList();
  float Y = ImGui::GetCursorScreenPos().y;
  std::string_view Section;
  const auto &Active = GroupFor(CurrentPage);
  float TargetY = Y;
  std::string_view PreviousSection;
  for (const auto &Entry : Groups) {
    if (PreviousSection != Entry.Section) {
      if (!PreviousSection.empty()) TargetY += 12;
      TargetY += 21; PreviousSection = Entry.Section;
    }
    if (&Entry == &Active) break;
    TargetY += 40;
  }
  const float IndicatorY = NlDrawing::Animate(ImGui::GetID("##nav-indicator"),
      TargetY - ImGui::GetWindowPos().y) + ImGui::GetWindowPos().y;
  C.FillRect(12, IndicatorY, Sidebar - 24, 34,
             NlDrawing::Mix(P::SidebarTop, P::Muted, .18f), 7);
  for (const auto &Group : Groups) {
    if (Section != Group.Section) {
      if (!Section.empty())
        Y += 12;
      Section = Group.Section;
      C.DrawLabel(10.5f, 24, Y + 10, P::Dim, T(Group.Section).constData());
      Y += 21;
    }
    const bool Selected = &Active == &Group;
    const int Route = PageIndex(Group.Tabs.front().Page);
    ImGui::BeginDisabled(!CanOpen(Route));
    if (C.HitArea(Group.Label, 12, Y, Sidebar - 24, 34))
      RequestPage(Route);
    const float Highlight = NlDrawing::Animate(ImGui::GetID(Group.Label) ^ 0x91u,
        Selected ? 1.f : ImGui::IsItemHovered() ? .6f : 0.f);
    if (!Selected && Highlight > .001f)
      C.FillRect(12, Y, Sidebar - 24, 34, NlDrawing::Mix(P::SidebarTop, P::Active, Highlight), 6);
    C.DrawIconGlyph(Group.Glyph, 27, Y + 10, 14,
                    Selected ? P::Blue : P::Muted);
    C.DrawLabel(13.4f, 52, Y + 17, CanOpen(Route) ? (Selected ? P::Text : P::Muted) : P::Dim,
                T(Group.Label).constData());
    ImGui::EndDisabled();
    Y += 40;
  }
  ImGui::SetCursorScreenPos({12, Y}); ImGui::Dummy({Sidebar - 24, 1});
  ImGui::EndChild(); C.DrawList = ImGui::GetWindowDrawList();
  C.DrawLine(20, H - 65, Sidebar - 20, H - 65, P::Line);
  if (C.HitArea("##profile", 12, H - 58, Sidebar - 24, 48))
    ImGui::OpenPopup("##profile-menu");
  if (ImGui::IsItemHovered()) C.FillRect(12, H - 58, Sidebar - 24, 48, P::FieldHover, 7);
  DrawAvatar(C, 33.f, H - 34);
  C.DrawList->PushClipRect({55, H - 57}, {Sidebar - 28, H - 8}, true);
  C.DrawLabel(13.4f, 57, H - 41, P::Text, AccountName().toUtf8().constData());
  const QString Edition = EditionName();
  C.DrawLabel(11.5f, 57, H - 25, P::LightBlue,
              Edition.isEmpty() ? T("Local profile").constData()
                                : Edition.toUtf8().constData());
  C.DrawList->PopClipRect();
  C.DrawChevron(Sidebar - 27, H - 39, 11, P::Dim,
                ImGui::IsPopupOpen("##profile-menu") ? 1.f : 0.f);
  ImGui::SetNextWindowPos({10, H - 53}, ImGuiCond_Always, {0, 1});
  if (ImGui::BeginPopup("##profile-menu")) {
    for (const char *Name : {"Account", "Settings"}) {
      const int Route = PageIndex(Name);
      if (NlDrawing::MenuItem(T(Name).constData(), nullptr, false, CanOpen(Route)))
        RequestPage(Route);
    }
    if (NlDrawing::MenuItem(T("Minimize").constData()))
      showMinimized();
    ImGui::EndPopup();
  }
}
void NlWorkspace::DrawToolbar() {
  Canvas C{{0, 0}, 1};
  const float W = float(width());
  constexpr float Y = 18.f, Height = 36.f, CenterY = Y + Height * .5f;
  const auto TopCorners = WindowCornerRadius() > 0
      ? ImDrawFlags_RoundCornersTop : ImDrawFlags_RoundCornersTopLeft;
  C.FillRect(Sidebar + 1, 1, W - Sidebar - 2, Toolbar - 1, P::Toolbar,
             float(WindowRadius) - 1, TopCorners);
  C.DrawLine(Sidebar + 20, Toolbar, W - 20, Toolbar,
             NlDrawing::WithAlpha(P::Line, .7f));

  const float SaveX = Sidebar + 24.f, SaveWidth = 92.f;
  if (C.HitArea("##save", SaveX, Y, SaveWidth, Height))
    QTimer::singleShot(0, this, &NlWorkspace::SaveSettings);
  const bool SaveHovered = ImGui::IsItemHovered();
  C.FillRect(SaveX, Y, SaveWidth, Height, SaveHovered ? P::Active : P::Field, 6);
  C.DrawBorder(SaveX, Y, SaveWidth, Height, SaveHovered ? P::LineBright : P::Line, 6);
  C.DrawIconGlyph(Icon::Save, SaveX + 14, CenterY - 6, 12, SaveHovered ? P::LightBlue : P::Muted);
  C.DrawLabel(13.4f, SaveX + 35, CenterY, SaveHovered ? P::Text : P::Muted, T("Save"));

  const auto &Tabs = GroupFor(CurrentPage).Tabs;
  const float TabStart = SaveX + SaveWidth + 14.f;
  const float Space = std::max(48.f, W - TabStart - 166.f);
  float Desired = 88.f;
  for (const auto &Tab : Tabs)
    Desired = std::max(Desired, std::min(154.f, ImGui::CalcTextSize(T(Tab.Label)).x + 32.f));
  const int Slots = std::clamp(int(Space / Desired), 1, int(Tabs.size()));
  const bool HasOverflow = Slots < int(Tabs.size());
  const int Visible = HasOverflow ? Slots - 1 : Slots;
  const float TabWidth = std::min(Desired, Space / Slots);
  float X = TabStart;
  C.FillRect(X, Y, TabWidth * Slots, Height, P::Field, 6);
  int SelectedTab = 0;
  for (int I = 0; I < int(Tabs.size()); ++I)
    if (PageIndex(Tabs[I].Page) == CurrentPage && Tabs[I].Details == DetailsOpen)
      SelectedTab = std::min(I, Slots - 1);
  ImGui::PushID(GroupFor(CurrentPage).Label);
  const float TabPosition = NlDrawing::Animate(ImGui::GetID("##tab-indicator"), float(SelectedTab));
  ImGui::PopID();
  C.FillRect(X + TabPosition * TabWidth + 3, Y + 3, TabWidth - 6, Height - 6, P::Active, 4);
  C.DrawBorder(X + TabPosition * TabWidth + 3, Y + 3, TabWidth - 6, Height - 6,
                NlDrawing::WithAlpha(P::Blue, .16f), 4);
  for (const auto &Tab : std::span(Tabs).first(Visible)) {
    const int Route = PageIndex(Tab.Page);
    ImGui::PushID(Tab.Label);
    ImGui::BeginDisabled(!CanOpen(Route));
    if (C.HitArea(Tab.Label, X, Y, TabWidth, Height)) RequestPage(Route, Tab.Details);
    const bool Active = Route == CurrentPage && Tab.Details == DetailsOpen;
    if (!Active && ImGui::IsItemHovered()) C.FillRect(X + 3, Y + 3, TabWidth - 6, Height - 6, P::FieldHover, 4);
    CenterLabel(C, X, CenterY, TabWidth, Active ? P::Text : P::Muted, T(Tab.Label));
    ImGui::EndDisabled();
    if (Route == KVisualPageIndex && !HasPremiumAccess() &&
        ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
      ImGui::SetTooltip("%s", T("Visual features require Premium edition.").constData());
    ImGui::PopID();
    X += TabWidth;
  }
  if (HasOverflow) {
    if (C.HitArea("##more-tabs", X, Y, TabWidth, Height)) ImGui::OpenPopup("##more");
    if (ImGui::IsItemHovered()) C.FillRect(X + 3, Y + 3, TabWidth - 6, Height - 6, P::FieldHover, 4);
    ImGui::SetNextWindowPos({X, Y + Height + 6});
    if (ImGui::BeginPopup("##more")) {
      for (const auto &Tab : std::span(Tabs).subspan(Visible)) {
        const int Route = PageIndex(Tab.Page);
        const bool Locked = Route == KVisualPageIndex && !HasPremiumAccess();
        const auto Hint = Locked ? T("Premium required") : QByteArray();
        if (NlDrawing::MenuItem(T(Tab.Label), Hint.constData(), Route == CurrentPage && Tab.Details == DetailsOpen, CanOpen(Route)))
          RequestPage(Route, Tab.Details);
        if (Locked && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
          ImGui::SetTooltip("%s", T("Visual features require Premium edition.").constData());
      }
      ImGui::EndPopup();
    }
    QByteArray Label = T("More");
    for (const auto &Tab : std::span(Tabs).subspan(Visible))
      if (PageIndex(Tab.Page) == CurrentPage && Tab.Details == DetailsOpen) Label = T(Tab.Label);
    CenterLabel(C, X + 2, CenterY, TabWidth - 16, P::Muted, Label);
    C.DrawChevron(X + TabWidth - 17, CenterY - 5, 10, P::Muted, 0);
    X += TabWidth;
  }
  C.DrawBorder(TabStart, Y, X - TabStart, Height, P::Line, 6);
  ToolbarDragArea = QRectF(X + 4, 0, std::max(0.f, W - 156 - X), Toolbar);

  const auto WindowButton = [&](const char *Id, float Left) {
    const bool Pressed = C.HitArea(Id, Left, Y, 32, Height);
    if (ImGui::IsItemHovered()) C.FillRect(Left, Y + 2, 32, Height - 4, P::FieldHover, 5);
    return Pressed;
  };
  if (WindowButton("##search", W - 150)) SearchRequested = true;
  C.DrawIconGlyph(Icon::Search, W - 141, CenterY - 7, 14, ImGui::IsItemHovered() ? P::Text : P::Muted);
  C.DrawLine(W - 113, Y + 9, W - 113, Y + Height - 9, P::Line);
  if (WindowButton("##minimize", W - 108)) showMinimized();
  C.DrawLine(W - 98, CenterY, W - 86, CenterY, ImGui::IsItemHovered() ? P::Text : P::Muted);
  if (WindowButton("##maximize", W - 73))
    windowState() == Qt::WindowMaximized ? showNormal() : showMaximized();
  if (windowState() == Qt::WindowMaximized) C.DrawBorder(W - 60, CenterY - 7, 9, 9, P::Muted, 1);
  C.FillRect(W - 63, CenterY - 4, 10, 9, P::Toolbar, 1);
  C.DrawBorder(W - 63, CenterY - 4, 10, 9, ImGui::IsItemHovered() ? P::Text : P::Muted, 1);
  if (WindowButton("##close", W - 38)) QTimer::singleShot(0, this, [this] { close(); });
  C.DrawIconGlyph(Icon::Close, W - 28, CenterY - 6, 12, ImGui::IsItemHovered() ? P::Danger : P::Dim);
}
void NlWorkspace::DrawCards() {
  const float Available = ImGui::GetContentRegionAvail().x;
  const bool Stacked = Available < 660;
  const float W = Stacked ? Available : (Available - 18.f) / 2;
  const ImVec2 Origin = ImGui::GetCursorScreenPos();
  const float Left = Origin.x, Top = Origin.y, Right = Stacked ? Left : Left + W + 14;
  Card::Begin(Origin, W, Stacked);
  if (CurrentPage == PageIndex("Settings")) {
    Card Interface(Left, Top, W, 2, Icon::Sliders, T("Interface"));
    if (Interface.Choice("renderer", T("Interface renderer"), {"Qt", "ImGui"},
                         1, HasPremiumAccess() ? -1 : 0,
                         T("The Qt interface requires Premium edition.")) == 0)
      QTimer::singleShot(0, this, [this] {
        if (!HasPremiumAccess()) {
          Notice(TranslateText("The Qt interface requires Premium edition."));
          return;
        }
        if (Actions.UseQt)
          Actions.UseQt();
      });
    const int Lang = ApplicationContext().ActiveLanguage == "zh_CN" ? 1 : 0;
    const int Choice = Interface.Choice(
        "language", T("Display language"),
        {TranslateText("English"), TranslateText("Chinese")}, Lang);
    if (Lang != Choice)
      Set("Application", "Language", Choice ? "zh_CN" : "en_US");
    Card Display(Right, Top + (Stacked ? 144 : 0), W, 2, Icon::Layers, T("Appearance"));
    const int Opacity = qRound(opacity() * 100);
    const int NewOpacity =
        Display.Slider("##opacity", T("Window opacity"), Opacity, 35, 100);
    if (Opacity != NewOpacity) {
      setOpacity(NewOpacity / 100.);
      Set("Application", "Opacity", NewOpacity / 100.);
    }
    ImGui::BeginDisabled(!HasPremiumAccess());
    if (Display.ButtonRow("##visual-settings", T("Customize workspace")))
      RequestPage(KVisualPageIndex);
    ImGui::EndDisabled();
    if (Display.Open && !HasPremiumAccess() &&
        ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
      ImGui::SetTooltip("%s", T("Visual features require Premium edition.").constData());
    DrawHotkeyCard(Left, Top, W, 0);
    DrawHotkeyCard(Right, Top, W, 1);
    Card Shortcuts(Left, Top, W, 1, Icon::Sliders, T("Application"));
    if (Shortcuts.ButtonRow("##hotkey", T("Details")))
      RequestPage(CurrentPage, true);
    Card About(Right, Top, W, 2, Icon::World, T("About"));
    About.Value(T("Version"), Actions.Version);
    About.Value("Qt", qVersion());
  } else if (CurrentPage == KVisualPageIndex) {
    DrawVisualCards(Left, Right, Top, W, Stacked);
  } else {
    Card System(Left, Top, W, 4, Icon::World, T("System"));
    System.Value(T("Operating System"), QSysInfo::prettyProductName());
    System.Value(T("Host name"), QSysInfo::machineHostName());
    System.Value(T("Architecture"), QSysInfo::currentCpuArchitecture());
    System.Value(T("Logical Processors"),
                 QString::number(QThread::idealThreadCount()));
    Card Identity(Right, Top + (Stacked ? 174 : 0), W, 2, Icon::Person, T("Account"));
    Identity.Value(T("Username"), AccountName());
    const QString Edition = EditionName();
    Identity.Value(T("Edition"),
                   Edition.isEmpty() ? TranslateText("Guest") : Edition);
    Card Build(Left, Top + (Stacked ? 286 : 174), W, 2, Icon::Layers, T("Application"));
    Build.Value(T("Version"), Actions.Version);
    Build.Value(T("Interface renderer"), "ImGui");
    Card Runtime(Right, Top + (Stacked ? 398 : 112), W, 2, Icon::Code, T("Runtime"));
    Runtime.Value("Qt", qVersion());
    Runtime.Value("Dear ImGui", IMGUI_VERSION);
  }
  ImGui::SetCursorScreenPos(Origin);
  ImGui::Dummy({Available, Card::Layout.Bottom - Origin.y});
}
void NlWorkspace::DrawHotkeyCard(float Left, float Top, float Width, int Index) {
  const bool ForChat = Index == 1;
  const QString Key = ForChat ? "HotkeyChat" : "HotkeyToggle";
  const char *Title = ForChat ? "Chat window hotkey" : "Toggle window hotkey";
  Card Group(Left, Top, Width, 4, Icon::Bolt, T(Title));
  if (!Group.Open)
    return;
  ImGui::PushID(Index);
  bool Submit = false, Clear = false;
  {
    Card::ContentClip Clip(Group);
    ImGui::SetCursorScreenPos({Group.X + 12, Group.Y + 4});
    ImGui::SetNextItemWidth(Width - 24);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {10, 5});
    Submit = ImGui::InputTextWithHint(
        ForChat ? "##ChatWindowHotkeyEdit" : "##MainWindowHotkeyEdit",
        ForChat ? "Ctrl+Alt+C" : "Ctrl+Alt+A", Shortcuts[Index].data(),
        Shortcuts[Index].size(), ImGuiInputTextFlags_EnterReturnsTrue);
    NlDrawing::DecorateInput();
    ImGui::PopStyleVar();
    if (ImGui::IsItemHovered())
      ImGui::SetTooltip("%s", T(ForChat
          ? "Global shortcut that opens or restores Chat (for example Ctrl+Alt+C). Requires sign-in and at least one modifier."
          : "Global shortcut that shows or hides the window (for example Ctrl+Alt+A). Requires at least one modifier.").constData());
  }
  Group.Y += RowHeight;
  {
    Card::ContentClip Clip(Group);
    const float ButtonWidth = (Width - 32) * .5f;
    ImGui::SetCursorScreenPos({Group.X + 12, Group.Y + 4});
    const auto ApplyId = T("Apply") + (ForChat ? "###ChatWindowHotkeyApply" : "###MainWindowHotkeyApply");
    Submit |= NlDrawing::Button(ApplyId, {ButtonWidth, 30}, true);
    ImGui::SetCursorScreenPos({Group.X + 20 + ButtonWidth, Group.Y + 4});
    const auto ClearId = T("Clear") + (ForChat ? "###ChatWindowHotkeyClear" : "###MainWindowHotkeyClear");
    Clear = NlDrawing::Button(ClearId, {ButtonWidth, 30});
  }
  Group.Y += RowHeight;
  if (Clear)
    Shortcuts[Index].fill(0);
  if (Submit || Clear)
    ApplyShortcut(Index);
  const bool Enabled = Setting("Application", Key + "Enabled",
      !Setting("Application", Key).toString().trimmed().isEmpty()).toBool();
  const bool NextEnabled = Group.Toggle(
      ForChat ? "##ChatWindowHotkeyEnabled" : "##MainWindowHotkeyEnabled",
      T(ForChat ? "Enable Chat hotkey" : "Enable toggle hotkey"), Enabled);
  if (NextEnabled != Enabled)
    EnableShortcut(Index, NextEnabled);
  {
    Card::ContentClip Clip(Group);
    const bool IsEnabled = Setting("Application", Key + "Enabled",
        !Setting("Application", Key).toString().trimmed().isEmpty()).toBool();
    const QString Status = !ShortcutMessages[Index].isEmpty() ? ShortcutMessages[Index]
        : TranslateText(Setting("Application", Key).toString().trimmed().isEmpty()
                            ? "None" : IsEnabled ? "Enabled" : "Disabled");
    const auto Bytes = Status.toUtf8();
    Group.C.DrawList->PushClipRect({Group.X + 12, Group.Y},
                                  {Group.X + Width - 12, Group.Y + RowHeight}, true);
    Group.C.DrawLabel(12.5f, Group.X + 12, Group.Y + RowHeight * .5f,
                      ShortcutErrors[Index] ? P::Danger : P::Muted, Bytes);
    Group.C.DrawList->PopClipRect();
    if (ImGui::IsMouseHoveringRect({Group.X + 12, Group.Y},
                                   {Group.X + Width - 12, Group.Y + RowHeight}))
      ImGui::SetTooltip("%s", Bytes.constData());
  }
  ImGui::PopID();
}
void NlWorkspace::ReportShortcut(int Index, const QString &Message, bool Error) {
  ShortcutMessages[Index] = Message;
  ShortcutErrors[Index] = Error;
  Notice(Message);
}
void NlWorkspace::ApplyShortcut(int Index) {
  const bool ForChat = Index == 1;
  const QString Key = ForChat ? "HotkeyChat" : "HotkeyToggle";
  const QString Input = QString::fromUtf8(Shortcuts[Index].data()).trimmed();
  const auto Sequence = QKeySequence::fromString(Input, QKeySequence::PortableText);
  if (!Input.isEmpty() && (Sequence.isEmpty() || Sequence.count() != 1 ||
      Sequence[0].key() == Qt::Key_unknown || int(Sequence[0].key()) == 0)) {
    ReportShortcut(Index, TranslateText("Global hotkey must contain exactly one key combination."), true);
    return;
  }
  const QString Normalized = Sequence.toString(QKeySequence::PortableText);
  const auto Before = ApplicationContext().Configuration.value("Application").toObject().value(Key);
  Set("Application", Key, Normalized);
  // Retry the OS registration even when the stored sequence did not change.
  const QString Error = Actions.ApplyHotkey ? Actions.ApplyHotkey(ForChat)
      : QStringLiteral("The main window is not ready to register a hotkey.");
  if (!Error.isEmpty()) {
    Actions.Configure("Application", Key, Before);
    ReportShortcut(Index, TranslateText(Error), true);
    return;
  }
  SetText(Shortcuts[Index], Normalized);
  ReportShortcut(Index, Normalized.isEmpty()
      ? TranslateText(ForChat ? "Chat hotkey cleared." : "Toggle hotkey cleared.")
      : TranslateText(ForChat ? "Chat hotkey set to %1." : "Toggle hotkey set to %1.").arg(Normalized), false);
}
void NlWorkspace::EnableShortcut(int Index, bool Enabled) {
  const bool ForChat = Index == 1;
  const QString Key = ForChat ? "HotkeyChatEnabled" : "HotkeyToggleEnabled";
  const auto Before = ApplicationContext().Configuration.value("Application").toObject().value(Key);
  Set("Application", Key, Enabled);
  const QString Error = Actions.ApplyHotkey ? Actions.ApplyHotkey(ForChat)
      : QStringLiteral("The main window is not ready to register a hotkey.");
  if (!Error.isEmpty()) {
    Actions.Configure("Application", Key, Before);
    ReportShortcut(Index, TranslateText(Error), true);
    return;
  }
  ReportShortcut(Index, TranslateText(ForChat
      ? (Enabled ? "Chat hotkey enabled." : "Chat hotkey disabled.")
      : (Enabled ? "Toggle hotkey enabled." : "Toggle hotkey disabled.")), false);
}
void NlWorkspace::DrawVisualCards(float Left, float Right, float Top, float Width, bool Stacked) {
  if (!HasPremiumAccess())
    return;
  const auto Options = this->Island.Options();
  const auto Style = Setting("Visual", "WorkspaceAppearance").toObject();
  const auto ChangeStyle = [&](const char *Key, const QJsonValue &Value) {
    auto Updated = Setting("Visual", "WorkspaceAppearance").toObject();
    Updated.insert(Key, Value);
    Set("Visual", "WorkspaceAppearance", Updated);
  };
  const auto WorkspaceToggle = [&](Card &Group, const char *Id, const char *Key, const char *Name, bool Default) {
    const bool On = Style.value(Key).toBool(Default);
    if (Group.Toggle(Id, T(Name), On) != On) ChangeStyle(Key, !On);
  };
  const auto Toggle = [&](Card &Group, const char *Key, const char *Name, bool On) {
    if (Group.Toggle(Key, T(Name), On) != On) SetVisual(Key, !On);
  };

  Card Workspace(Left, Top, Width, 4, Icon::Sliders, T("Workspace appearance"));
  const int Accent = std::clamp(Style.value("Accent").toInt(), 0, 3);
  const int NewAccent = Workspace.Choice("workspace-accent", T("Accent palette"),
      {TranslateText("Azure"), TranslateText("Violet"), TranslateText("Mint"), TranslateText("Amber")}, Accent);
  if (NewAccent != Accent) ChangeStyle("Accent", NewAccent);
  const int SidebarWidth = std::clamp(Style.value("SidebarWidth").toInt(220), 180, 260);
  const int NewSidebar = Workspace.Slider("##sidebar-width", T("Sidebar width"), SidebarWidth, 180, 260, "");
  if (NewSidebar != SidebarWidth) ChangeStyle("SidebarWidth", NewSidebar);
  const int Radius = std::clamp(Style.value("CardRadius").toInt(10), 0, 14);
  const int NewRadius = Workspace.Slider("##card-radius", T("Panel corners"), Radius, 0, 14, "");
  if (NewRadius != Radius) ChangeStyle("CardRadius", NewRadius);
  WorkspaceToggle(Workspace, "##page-descriptions", "ShowDescriptions", "Page descriptions", true);

  Card Tables(Right, Top, Width, 6, Icon::Layers, T("Table appearance"));
  const int Density = std::clamp(Style.value("Density").toInt(1), 0, 2);
  const int NewDensity = Tables.Choice("table-density", T("Row density"),
      {TranslateText("Compact"), TranslateText("Comfortable"), TranslateText("Spacious")}, Density);
  if (NewDensity != Density) ChangeStyle("Density", NewDensity);
  WorkspaceToggle(Tables, "##table-stripes", "Stripes", "Alternating rows", true);
  WorkspaceToggle(Tables, "##table-lines", "RowLines", "Row separators", true);
  WorkspaceToggle(Tables, "##table-headers", "TableHeaders", "Column headers", true);
  WorkspaceToggle(Tables, "##cell-tooltips", "CellTooltips", "Full text on hover", true);
  WorkspaceToggle(Tables, "##row-hover", "RowHover", "Row hover highlight", true);

  Card IslandCard(Left, Top, Width, 3, Icon::Eye, T("Dynamic Island"));
  const bool Enabled = this->Island.IsEnabled();
  if (IslandCard.Toggle("##island-enabled", T("Dynamic Island"), Enabled) != Enabled)
    this->Island.SetEnabled(!Enabled);
  const int Scale = IslandCard.Slider("##island-scale", T("Island size"), Options.Scale,
                        IslandOptions::MinScale, IslandOptions::MaxScale);
  if (Scale != Options.Scale) SetVisual("Scale", Scale);
  if (IslandCard.ButtonRow("##preview", T("Preview for 5 seconds"))) this->Island.Preview();

  Card Expanded(Right, Top, Width, 3, Icon::Layers, T("Expanded content"));
  Toggle(Expanded, "ShowDate", "Date", Options.Date);
  Toggle(Expanded, "ShowCpu", "CPU", Options.Cpu);
  Toggle(Expanded, "ShowMemory", "Memory", Options.Memory);

  const int Face = int(Options.Compact);
  Card Compact(Left, Top, Width, Face == 0 || Face == 3 ? 2 : 1, Icon::Sliders, T("Compact content"));
  const int Next = Compact.Choice("island-face", T("Compact content"),
      {TranslateText("Clock"), TranslateText("CPU usage"), TranslateText("Memory usage"), TranslateText("Custom text")}, Face);
  constexpr const char *Faces[] = {"clock", "cpu", "memory", "text"};
  if (Next != Face) SetVisual("CompactContent", Faces[Next]);
  if (Face == 0) Toggle(Compact, "ShowSeconds", "Show seconds", Options.Seconds);
  if (Face == 3 && Compact.ButtonRow("##edit", Options.Text.isEmpty() ? T("Custom text") : Options.Text.toUtf8())) {
    SetText(IslandText, Options.Text);
    ImGui::OpenPopup("##custom-text");
  }

  Card Placement(Right, Top, Width, 3, Icon::Crosshair, T("Island placement"));
  const int Alignment = Placement.Choice("island-alignment", T("Alignment"),
      {TranslateText("Left"), TranslateText("Center"), TranslateText("Right")}, Options.Alignment);
  if (Alignment != Options.Alignment) SetVisual("Alignment", Alignment);
  const int Margin = Placement.Slider("##island-margin", T("Top margin"), Options.Margin, 0, 160, "");
  if (Margin != Options.Margin) SetVisual("Margin", Margin);
  const int Opacity = Placement.Slider("##island-opacity", T("Opacity"), Options.Opacity, 40, 100);
  if (Opacity != Options.Opacity) SetVisual("Opacity", Opacity);

  Card Behavior(Left, Top, Width, 4, Icon::Mouse, T("Island behavior"));
  Toggle(Behavior, "HoverExpand", "Expand on hover", Options.HoverExpand);
  Toggle(Behavior, "AlwaysExpanded", "Keep expanded", Options.AlwaysExpanded);
  Toggle(Behavior, "History", "Usage history", Options.History);
  Toggle(Behavior, "Motion", "Island animation", Options.Motion);

  Card Motion(Right, Top, Width, 2, Icon::Bolt, T("Interface motion"));
  WorkspaceToggle(Motion, "##ui-motion", "Motion", "Transition effects", true);
  const int Duration = std::clamp(Style.value("Duration").toInt(180), 80, 400);
  const int NewDuration = Motion.Slider("##ui-duration", T("Duration (ms)"), Duration, 80, 400, "");
  if (NewDuration != Duration) ChangeStyle("Duration", NewDuration);

  if (ImGui::BeginPopup("##custom-text")) {
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    const bool Enter = ImGui::InputText(T("Custom text"), IslandText.data(), IslandText.size(), ImGuiInputTextFlags_EnterReturnsTrue);
    if (NlDrawing::Button(T("Apply")) || Enter) {
      SetVisual("CustomText", QString::fromUtf8(IslandText.data()).left(IslandOptions::MaxTextLength));
      ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
  }
}
void NlWorkspace::SyncChat() {
  const auto &Account = ApplicationContext().Account;
  ChatModel.SetEndpoint(ServerEndpoints::ChatHost(), ServerEndpoints::ChatPort());
  ChatModel.SetLocalUser({Account.UserName, Account.Title}, Account.UserType,
                         Account.IsLoggedIn);
  ChatModel.SetAutoReconnect(Setting("Chat", "AutoReconnect", false).toBool());
  SetText(Draft, ChatModel.Current().Draft);
}

void NlWorkspace::SubmitAccount(const QString &Path) {
  if (AuthBusy)
    return;
  auto &Account = ApplicationContext().Account;
  const bool Login = Path == "/Login", Register = Path == "/Register";
  const bool Redeem = Path == "/RedeemLicense",
             Refresh = Path == "/QueryUserType";
  const QString Name = Login || Register
                           ? QString::fromUtf8(User.data()).trimmed()
                           : Account.UserName;
  const QString Pass = QString::fromUtf8(Password.data()),
                Next = QString::fromUtf8(NewPassword.data());
  const QString Key = QString::fromUtf8(CardKey.data()).trimmed(),
                Token = Account.Token;
  if (!(Login || Register) && (!Account.IsLoggedIn || Token.isEmpty()))
    return;
  if ((Login || Register) && (Name.isEmpty() || Pass.isEmpty())) {
    AuthMessage = TranslateText("Username and password cannot be empty");
    return;
  }
  if ((Register && Pass != QString::fromUtf8(Confirm.data())) ||
      (Path == "/ChangePassword" &&
       (Pass.isEmpty() || Next.isEmpty() ||
        Next != QString::fromUtf8(Confirm.data())))) {
    AuthMessage = TranslateText("Check the password and confirmation.");
    return;
  }
  auto Hash = [](const QString &Value) {
    return QString::fromLatin1(
        QCryptographicHash::hash(Value.toUtf8(), QCryptographicHash::Sha256)
            .toHex());
  };
  QJsonObject Body;
  if (Login || Register) {
    Body = {{"UserName", Name}, {"Password", Hash(Pass)}};
  } else if (Redeem) {
    if (Key.isEmpty())
      return;
    Body["CardKey"] = Key;
  } else if (!Refresh) {
    Body = {{"UserName", Name},
            {"OldPassword", Hash(Pass)},
            {"NewPassword", Hash(Next)}};
  }
  QNetworkRequest Request(QUrl(Actions.ServerAddress() + Path));
  Request.setTransferTimeout(6000);
  Request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
  if (Redeem || Refresh)
    Request.setRawHeader("Authorization", ("Bearer " + Token).toUtf8());
  AuthBusy = true;
  AuthMessage.clear();
  auto *Reply = Refresh ? Network.get(Request)
                        : Network.post(Request, QJsonDocument(Body).toJson(
                                                    QJsonDocument::Compact));
  connect(Reply, &QNetworkReply::finished, this, [=, this] {
    AuthBusy = false;
    Reply->deleteLater();
    auto &Session = ApplicationContext().Account;
    if (!(Login || Register) && (!Session.IsLoggedIn || Session.Token != Token))
      return;
    const auto Result = QJsonDocument::fromJson(Reply->readAll()).object();
    const auto Data = Result.value("data").toObject();
    if (Reply->error() != QNetworkReply::NoError ||
        !Result.value("success").toBool()) {
      AuthMessage = Result.value("message").toString(Reply->errorString());
      if (Refresh &&
          Reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() ==
              401) {
        Actions.Logout();
        SyncChat();
      }
      return;
    }
    if (Redeem && Data.value("Edition").toString() != "premium") {
      AuthMessage =
          TranslateText("The server did not confirm the license redemption.");
      return;
    }
    if (Login) {
      Actions.Login(Data, Name, Pass, Remember, AutoLogin);
      if (!Session.IsLoggedIn) {
        AuthMessage =
            TranslateText("Server returned an invalid login session.");
        return;
      }
      if (StartupLogin)
        FinishStartup();
      else
        SyncChat();
    } else if (Refresh || Redeem) {
      Session.Premium = Data.value("Edition").toString() == "premium";
      if (Refresh) {
        Session.Title = Data.value("Title").toString();
        Session.UserType = Data.value("UserType").toInt();
        Set("Account", "Title", Session.Title);
        Set("Account", "UserType", Session.UserType);
        SyncChat();
      }
      NotifyAccountSessionChanged();
    } else if (Register) {
      Registering = false;
    } else {
      Actions.PasswordChanged(Next);
    }
    Password.fill(0);
    NewPassword.fill(0);
    Confirm.fill(0);
    CardKey.fill(0);
    if (!Refresh)
      AuthMessage = Redeem ? TranslateText("License redeemed successfully.")
                           : Result.value("message").toString(TranslateText("Success"));
  });
}

void NlWorkspace::DrawAccount() {
  const auto &Account = ApplicationContext().Account;
  auto Field = [this](const char *Key, auto &Buffer, bool Secret = false) {
    ImGui::PushID(Key);
    ImGui::TextUnformatted(T(Key));
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
    const bool Enter =
        ImGui::InputText((QByteArray("##") + Key).constData(), Buffer.data(), Buffer.size(),
                         ImGuiInputTextFlags_EnterReturnsTrue |
                             (Secret ? ImGuiInputTextFlags_Password : 0));
    NlDrawing::DecorateInput();
    if (Secret && ImGui::IsItemActive())
      SecretActive = true;
    ImGui::PopID();
    return Enter;
  };
  ImGui::BeginDisabled(AuthBusy);
  if (!Account.IsLoggedIn) {
    const auto Start = ImGui::GetCursorScreenPos();
    const float Available = ImGui::GetContentRegionAvail().x;
    Canvas C{{0, 0}, 1};
    WorkspaceBrand(C, Start.x + std::max(0.f, (Available - (Logo ? Logo : ImGui::GetFont())->CalcTextSizeA(28.f, FLT_MAX, 0, "AEGIS NT").x) * .5f),
                   Start.y + 18, 28.f, Logo);
    ImGui::Dummy({Available, 54});
    const auto Seg = ImGui::GetCursorScreenPos();
    C.FillRect(Seg.x, Seg.y, Available, 32, P::Field, 6);
    const float Amount = NlDrawing::Animate(ImGui::GetID("##auth-tab"), Registering ? 1.f : 0.f);
    C.FillRect(Seg.x + 3 + Amount * (Available * .5f), Seg.y + 3, Available * .5f - 6, 26, P::Active, 4);
    for (int I = 0; I < 2; ++I) {
      if (C.HitArea(I ? "##register-tab" : "##login-tab", Seg.x + I * Available * .5f, Seg.y, Available * .5f, 32)) {
        Registering = I != 0; Confirm.fill(0); AuthMessage.clear();
      }
      CenterLabel(C, Seg.x + I * Available * .5f, Seg.y + 16, Available * .5f,
                  Registering == (I != 0) ? P::LightBlue : P::Muted, T(I ? "Register" : "Login"));
    }
    ImGui::SetCursorScreenPos({Seg.x, Seg.y + 44});
    Field("Username", User);
    bool Enter = Field("Password", Password, true);
    if (Registering)
      Enter |= Field("Confirm Password", Confirm, true);
    else {
      if (NlDrawing::Checkbox(T("Remember Me"), &Remember) && !Remember)
        AutoLogin = false;
      ImGui::SameLine();
      if (NlDrawing::Checkbox(T("Auto Login"), &AutoLogin) && AutoLogin)
        Remember = true;
    }
    ImGui::Spacing();
    if (NlDrawing::Button(T(Registering ? "Register" : "Login"), {ImGui::GetContentRegionAvail().x, 36}, true) ||
        Enter)
      SubmitAccount(Registering ? "/Register" : "/Login");
    if (StartupLogin) {
      if (NlDrawing::Button(T("Skip"), {ImGui::GetContentRegionAvail().x, 30})) {
        ApplicationContext().Account = {};
        NotifyAccountSessionChanged();
        Registering = false;
        AuthMessage.clear();
        Password.fill(0);
        CardKey.fill(0);
        Confirm.fill(0);
        FinishStartup();
      }
    }
  } else {
    const auto Start = ImGui::GetCursorScreenPos();
    const float Available = ImGui::GetContentRegionAvail().x;
    Canvas C{{0,0},1};
    C.FillRect(Start.x, Start.y, Available, 70, P::CardHeader, 7);
    DrawAvatar(C, Start.x + 30, Start.y + 35);
    C.DrawLabel(19, Start.x + 58, Start.y + 26, P::Text, Account.UserName.toUtf8(), Logo);
    C.DrawLabel(12, Start.x + 58, Start.y + 49, P::LightBlue, EditionName().toUtf8());
    ImGui::Dummy({Available, 82});
    const bool TwoColumns = Available >= 650;
    const float PanelWidth = TwoColumns ? (Available - 18) * .5f : Available;
    ImGui::BeginGroup();
    ImGui::BeginChild("##membership", {PanelWidth, 0}, ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::SeparatorText(T("Membership"));
    ImGui::TextDisabled("%s", EditionName().toUtf8().constData());
    if (!Account.Title.isEmpty()) ImGui::TextUnformatted(Account.Title.toUtf8());
    ImGui::Spacing();
    ImGui::PushStyleColor(ImGuiCol_Text, P::Muted);
    ImGui::TextWrapped("%s", T("Redeem a license key for this account.").constData());
    ImGui::PopStyleColor();
    const bool Enter = Field("License key", CardKey, true);
    ImGui::BeginDisabled(!CardKey[0]);
    if (NlDrawing::Button(T("Redeem license"), {ImGui::GetContentRegionAvail().x, 34}, true) || Enter)
      SubmitAccount("/RedeemLicense");
    ImGui::EndDisabled();
    if (NlDrawing::Button(T("Refresh"), {ImGui::GetContentRegionAvail().x, 30})) SubmitAccount("/QueryUserType");
    const auto Portal = [this](bool Admin) {
      QUrl Url(Actions.ServerAddress(), QUrl::StrictMode);
      if (Url.isValid() && !Url.host().isEmpty() &&
          (Url.scheme() == "http" || Url.scheme() == "https")) {
        Url = Url.adjusted(QUrl::RemoveUserInfo | QUrl::RemoveQuery |
                           QUrl::RemoveFragment | QUrl::StripTrailingSlash);
        Url.setPath(Url.path() + (Admin ? "/admin" : "/account"));
        if (QDesktopServices::openUrl(Url)) return;
      }
      AuthMessage = TranslateText("Could not open the account website.");
    };
    ImGui::Spacing();
    if (NlDrawing::Button(T("Account center"), {ImGui::GetContentRegionAvail().x, 30})) Portal(false);
    if (Account.UserType == 1 && NlDrawing::Button(T("Manage users and license keys"), {ImGui::GetContentRegionAvail().x, 30})) Portal(true);
    ImGui::EndChild();
    ImGui::EndGroup();
    if (TwoColumns) ImGui::SameLine(0, 18);
    ImGui::BeginGroup();
    ImGui::BeginChild("##security", {PanelWidth, 0}, ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::SeparatorText(T("Change password"));
    Field("Old password", Password, true);
    Field("New password", NewPassword, true);
    const bool Apply = Field("Confirm Password", Confirm, true);
    if (NlDrawing::Button(T("Apply"), {0, 30}, true) || Apply) SubmitAccount("/ChangePassword");
    ImGui::EndChild();
    ImGui::EndGroup();
    ImGui::Spacing();
    if (NlDrawing::Button(T("Logout"))) {
      Actions.Logout(); SyncChat();
      Password.fill(0); NewPassword.fill(0); Confirm.fill(0); CardKey.fill(0);
      AutoLogin = Remember = false;
      AuthMessage.clear(); RequestPage(0);
    }
  }
  ImGui::EndDisabled();
  if (AuthBusy)
    ImGui::TextDisabled("%s", T("Loading...").constData());
  else if (!AuthMessage.isEmpty())
    ImGui::TextWrapped("%s", AuthMessage.toUtf8().constData());
}

void NlWorkspace::DrawChat() {
  const bool Active = ChatModel.IsConnected() || ChatModel.IsConnecting();
  if (NlDrawing::Button(T(Active ? "Disconnect" : "Connect"))) {
    if (Active)
      ChatModel.Disconnect();
    else
      ChatModel.Connect();
  }
  ImGui::SameLine();
  ImGui::TextUnformatted(ChatModel.Endpoint().toUtf8());
  bool Auto = ChatModel.AutoReconnect();
  ImGui::SameLine();
  if (NlDrawing::Checkbox(T("Auto reconnect"), &Auto)) {
    ChatModel.SetAutoReconnect(Auto);
    Set("Chat", "AutoReconnect", Auto);
  }
  const bool Wide = ImGui::GetContentRegionAvail().x >= 680;
  const auto Conversations = [&] {
    for (int I = 0; I < ChatModel.Conversations().size(); ++I) {
      ImGui::PushID(I);
      const auto &Entry = ChatModel.Conversations()[I];
      auto Name = Entry.Peer.Name == "0" ? T("Public chat") : Entry.Peer.DisplayName().toUtf8();
      if (Entry.Unread) Name += " (" + QByteArray::number(Entry.Unread) + ")";
      if (ImGui::Selectable((Name + "###conversation").constData(),
                            I == ChatModel.CurrentIndex())) {
        ChatModel.Select(I);
        SetText(Draft, ChatModel.Current().Draft);
      }
      ImGui::PopID();
    }
  };
  if (Wide) {
    ImGui::BeginChild("##conversations", {std::clamp(ImGui::GetContentRegionAvail().x * .23f, 155.f, 250.f), 0},
                      ImGuiChildFlags_Borders);
    ImGui::SeparatorText(T("Conversation"));
    Conversations();
    ImGui::EndChild();
    ImGui::SameLine();
  } else if (ImGui::BeginCombo(T("Conversation"), ChatModel.Current().Peer.Name == "0"
                                                   ? T("Public chat") : ChatModel.Current().Peer.DisplayName().toUtf8())) {
    Conversations();
    ImGui::EndCombo();
  }
  ImGui::BeginChild("##conversation-body");
  ImGui::TextUnformatted(ChatModel.Current().Peer.Name == "0" ? T("Public chat") : ChatModel.Current().Peer.DisplayName().toUtf8());
  ImGui::SameLine();
  ImGui::TextDisabled("%s", TranslateText("%1 online").arg(ChatModel.OnlineCount()).toUtf8().constData());
  const float ComposerHeight = ImGui::GetTextLineHeight() * 3 + 18;
  ImGui::BeginChild("##history", {0, -ComposerHeight - 6}, ImGuiChildFlags_Borders);
  const bool AtEnd = ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 2;
  int MessageIndex = 0;
  for (const auto &Line : ChatModel.Current().Messages) {
    ImGui::PushID(MessageIndex++);
    ImGui::BeginGroup();
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(Line.Own ? P::LightBlue : P::Muted),
                       "%s   %s", Line.Sender.DisplayName().toUtf8().constData(),
                       Line.ReceivedAt.toLocalTime().toString("HH:mm").toUtf8().constData());
    ImGui::TextWrapped("%s", Line.Content.toUtf8().constData());
    ImGui::EndGroup();
    // A text group has no stable interactive item. Give the whole message row
    // its own hit target so the context menu also works between wrapped lines.
    const auto MessageMin = ImGui::GetItemRectMin(), MessageMax = ImGui::GetItemRectMax();
    const auto NextMessage = ImGui::GetCursorScreenPos();
    ImGui::SetCursorScreenPos(MessageMin);
    ImGui::InvisibleButton("##chat-message", {std::max(1.f, ImGui::GetContentRegionAvail().x),
                                             std::max(1.f, MessageMax.y - MessageMin.y)});
    if (ImGui::BeginPopupContextItem("##message-actions")) {
      if (NlDrawing::MenuItem(T("Copy message"))) QGuiApplication::clipboard()->setText(Line.Content);
      ImGui::EndPopup();
    }
    ImGui::SetCursorScreenPos(NextMessage);
    ImGui::Spacing();
    ImGui::PopID();
  }
  if (AtEnd)
    ImGui::SetScrollHereY();
  ImGui::EndChild();
  const bool NewLine = Preedit.isEmpty() && ImGui::GetIO().KeyShift &&
      (ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter));
  ImGuiInputTextFlags ComposerFlags = ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CallbackAlways;
  // ImGui's built-in Enter shortcuts exclude Shift. Insert at the current
  // cursor/selection through its public editing callback to match Qt.
  if (!ImGui::GetIO().KeyCtrl) ComposerFlags |= ImGuiInputTextFlags_CtrlEnterForNewLine;
  const auto ComposerCallback = [](ImGuiInputTextCallbackData *Data) {
    if (*static_cast<const bool *>(Data->UserData)) {
      const int Start = std::min(Data->SelectionStart, Data->SelectionEnd);
      const int End = std::max(Data->SelectionStart, Data->SelectionEnd);
      if (End > Start) Data->DeleteChars(Start, End - Start);
      Data->InsertChars(Data->CursorPos, "\n");
    }
    return 0;
  };
  const bool Send = ImGui::InputTextMultiline(
      "##message", Draft.data(), Draft.size(), {-70, ComposerHeight}, ComposerFlags,
      ComposerCallback, const_cast<bool *>(&NewLine));
  if (ImGui::IsItemEdited())
    ChatModel.SetDraft(QString::fromUtf8(Draft.data()));
  ImGui::SameLine();
  if (NlDrawing::Button(T("Send")) || (Send && Preedit.isEmpty())) {
    if (ChatModel.SendChatMessage(QString::fromUtf8(Draft.data())))
      Draft.fill(0);
  }
  ImGui::EndChild();
}

namespace {
QJsonArray Inventory(const QString &Route, const QString &Path) {
  if (Route == "Task" || Route == "Monitor")
    return SystemDetail::Processes(nullptr);
  if (Route == "Window")
    return SystemDetail::Windows(nullptr);
  if (Route == "ServiceManager")
    return SystemDetail::Services(nullptr);
  if (Route == "Driver") {
    QJsonArray Drivers;
    for (const auto &Row : SystemDetail::Services(nullptr))
      if ((Row.toObject().value("type").toInt() & SERVICE_DRIVER) != 0)
        Drivers.append(Row);
    return Drivers;
  }
  if (Route == "Network")
    return SystemDetail::FirewallRules();
  if (Route == "Information" || Route == "Kernel diagnostics")
    return SystemDetail::Diagnostics();
  QJsonArray Result;
  if (Route == "Disk") {
    for (const auto &Volume : QStorageInfo::mountedVolumes())
      Result.append(
          QJsonObject{{"path", Volume.rootPath()},
                      {"name", Volume.displayName()},
                      {"format", QString::fromLatin1(Volume.fileSystemType())},
                      {"available", Volume.bytesAvailable()},
                      {"total", Volume.bytesTotal()}});
  } else if (Route == "File") {
    const QDir Dir(Path);
    if (!Dir.exists() || !Dir.isReadable())
      return {QJsonObject{{"error", "Cannot read directory"}, {"path", Path}}};
    for (const auto &File : Dir.entryInfoList(
             QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden,
             QDir::DirsFirst | QDir::Name))
      Result.append(
          QJsonObject{{"name", File.fileName()},
                      {"type", File.isDir() ? "Directory" : "File"},
                      {"size", File.size()},
                      {"modified", File.lastModified().toString(Qt::ISODate)},
                      {"path", File.absoluteFilePath()}});
  } else if (Route == "Registry") {
    QString Root = Path.section('\\', 0, 0).toUpper();
    const QMap<QString, QString> Hives{{"HKCU", "HKEY_CURRENT_USER"},
                                       {"HKLM", "HKEY_LOCAL_MACHINE"},
                                       {"HKCR", "HKEY_CLASSES_ROOT"},
                                       {"HKU", "HKEY_USERS"},
                                       {"HKCC", "HKEY_CURRENT_CONFIG"}};
    if (!Hives.contains(Root))
      return {QJsonObject{{"error", "Expected HKCU, HKLM, HKCR, HKU or HKCC"}}};
    QSettings Key(Hives.value(Root) + Path.mid(Root.size()),
                  QSettings::NativeFormat);
    for (const auto &Name : Key.childGroups())
      Result.append(QJsonObject{
          {"name", Name}, {"type", "Key"}, {"path", Path + "\\" + Name}});
    for (const auto &Name : Key.childKeys())
      Result.append(QJsonObject{{"name", Name},
                                {"type", "Value"},
                                {"value", Key.value(Name).toString()}});
    if (Key.status() != QSettings::NoError)
      Result.append(QJsonObject{{"error", "Cannot read registry key"}});
  }
  return Result;
}
} // namespace

void NlWorkspace::RefreshRecords() {
  if (Actions.CreatePage && CurrentPage != PageIndex("Console")) return;
  const QString Route = PageDefinitions()[CurrentPage].Title;
  if (CurrentPage == PageIndex("Snapshot") || CurrentPage == PageIndex("Console") || CurrentPage == PageIndex("Chat") ||
      CurrentPage == PageIndex("Account") ||
      CurrentPage == PageIndex("Settings") || CurrentPage == KVisualPageIndex ||
      (CurrentPage == 0 && !DetailsOpen))
    return;
  if (QueryPending) {
    RefreshQueued = true;
    return;
  }
  RecordRoute = Route;
  QueryGeneration = PageGeneration;
  QueryPending = true;
  MonitorClock.start();
  const QString Path = Route == "File" ? FileHistory.value(HistoryPosition)
                                      : QString::fromUtf8(QueryPath.data());
  QPromise<QJsonArray> Promise;
  Promise.start();
  Query.setFuture(Promise.future());
  auto Collector = Route == "Network" && !FirewallView ? Actions.Connections
                   : Route == "Disk" && ShowDiskProtection ? Actions.DiskProtection
                   : Route == "HotKeys" ? Actions.Hotkeys : std::function<QJsonArray()>{};
  if (Route == "Task" && ThreadProcess)
    Collector = [Pid = ThreadProcess, Created = ThreadProcessCreated]() -> QJsonArray {
      if (Created && ProcessCreationTime(Pid) != Created)
        return {QJsonObject{{"error", TranslateText("The selected process has exited.")}}};
      return SystemDetail::Threads({{"pid", QString::number(Pid)}}, nullptr);
    };
  Workers.start([Route, Path, Collector, Promise = std::move(Promise)]() mutable {
    Promise.addResult(Collector ? Collector() : Inventory(Route, Path));
    Promise.finish();
  });
}

void NlWorkspace::ReplaceRecords(QJsonArray Rows) {
  Records = std::move(Rows);
  Columns.clear();
  for (const auto &Entry : Records) {
    const auto Object = Entry.toObject();
    for (auto It = Object.begin(); It != Object.end(); ++It)
      if (!Columns.contains(It.key())) Columns.append(It.key());
  }
  const QString Route = PageDefinitions()[CurrentPage].Title;
  QStringList Preferred{"pid", "name", "title", "state", "path"};
  if (Route == "File") Preferred = {"name", "type", "size", "modified", "path"};
  if (Route == "Network" && !FirewallView)
    Preferred = {"protocol", "local", "remote", "state", "pid", "process"};
  if (Route == "Snapshot")
    Preferred = {"category", "state", "name", "summary", "ImageName", "Pid", "ServiceName", "Type"};
  for (auto It = Preferred.crbegin(); It != Preferred.crend(); ++It)
    if (Columns.removeOne(*It)) Columns.prepend(*It);
  FilterDirty = true;
}

void NlWorkspace::NavigateDirectory(const QString &Path, int Position) {
  const QFileInfo Folder(QDir(FileHistory.value(HistoryPosition)),
                         QDir::fromNativeSeparators(Path.trimmed()));
  if (Path.trimmed().isEmpty() || !Folder.isDir() || !Folder.isReadable()) {
    Notice(TranslateText("Cannot read directory") + "  " + Path);
    return;
  }
  const QString Destination = QDir::cleanPath(Folder.absoluteFilePath());
  if (Position >= 0)
    HistoryPosition = Position;
  else if (Destination.compare(FileHistory.value(HistoryPosition), Qt::CaseInsensitive) != 0) {
    FileHistory.resize(HistoryPosition + 1);
    FileHistory.append(Destination);
    HistoryPosition = FileHistory.size() - 1;
  }
  SetText(QueryPath, QDir::toNativeSeparators(Destination));
  FileSelection.clear();
  Filter.fill(0);
  ++PageGeneration;
  ReplaceRecords({});
  RefreshRecords();
}

void NlWorkspace::DrawFileToolbar() {
  const auto Step = [this](const char *Label, int Offset) {
    const int Position = HistoryPosition + Offset;
    ImGui::BeginDisabled(Position < 0 || Position >= FileHistory.size());
    if (NlDrawing::Button(T(Label))) NavigateDirectory(FileHistory.value(Position), Position);
    ImGui::EndDisabled();
    ImGui::SameLine();
  };
  Step("Back", -1);
  Step("Forward", 1);
  QDir Parent(FileHistory.value(HistoryPosition));
  ImGui::BeginDisabled(!Parent.cdUp());
  if (NlDrawing::Button(T("Up"))) NavigateDirectory(Parent.absolutePath());
  ImGui::EndDisabled();
  ImGui::SameLine();
  ImGui::SetNextItemWidth(-1);
  if (ImGui::InputTextWithHint("##directory", T("Path"), QueryPath.data(), QueryPath.size(),
                               ImGuiInputTextFlags_EnterReturnsTrue))
    NavigateDirectory(QString::fromUtf8(QueryPath.data()));
  if (NlDrawing::Button(T("New folder"))) PendingFileAction = FileAction::CreateFolder;
  ImGui::SameLine();
  ImGui::BeginDisabled(FileSelection.isEmpty());
  if (NlDrawing::Button(T("Rename"))) PendingFileAction = FileAction::Rename;
  ImGui::SameLine();
  if (NlDrawing::Button(T("Move to Recycle Bin"))) PendingFileAction = FileAction::Trash;
  ImGui::EndDisabled();
}

void NlWorkspace::DrawFileDialog() {
  if (PendingFileAction == FileAction::None) return;
  const bool Create = PendingFileAction == FileAction::CreateFolder;
  const bool Trash = PendingFileAction == FileAction::Trash;
  const QByteArray Title = T(Create ? "New folder" : Trash ? "Move to Recycle Bin" : "Rename") + "###file-operation";
  if (!ImGui::IsPopupOpen(Title)) {
    FileTarget = Create ? FileHistory.value(HistoryPosition) : FileSelection;
    FileDialogError.clear();
    SetText(FileName, Create ? QString() : QFileInfo(FileTarget).fileName());
    ImGui::OpenPopup(Title);
  }
  ImGui::SetNextWindowSize({std::min(440.f, float(width()) - 32), 0});
  if (!ImGui::BeginPopupModal(Title, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
  ImGui::TextWrapped("%s", QDir::toNativeSeparators(FileTarget).toUtf8().constData());
  bool Submit = false;
  if (!Trash) {
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    ImGui::SetNextItemWidth(-1);
    Submit = ImGui::InputText("##name", FileName.data(), FileName.size(),
                              ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
  }
  if (!FileDialogError.isEmpty()) ImGui::TextWrapped("%s", FileDialogError.toUtf8().constData());
  if (NlDrawing::Button(T("Apply")) || Submit) {
    const QString Name = QString::fromUtf8(FileName.data()).trimmed();
    QDir Parent = Create ? QDir(FileTarget) : QFileInfo(FileTarget).dir();
    const bool Leaf = !Name.isEmpty() && Name != "." && Name != ".." && !Name.endsWith('.') &&
                      !Name.contains('/') && !Name.contains('\\') && !Name.contains(':');
    bool Done = false;
    if (Trash) Done = QFile::moveToTrash(FileTarget);
    else if (Leaf) Done = Create ? Parent.mkdir(Name) : Parent.rename(QFileInfo(FileTarget).fileName(), Name);
    if (Done) {
      FileSelection = Trash ? QString() : Parent.absoluteFilePath(Name);
      PendingFileAction = FileAction::None;
      RefreshRecords();
      ImGui::CloseCurrentPopup();
    } else FileDialogError = TranslateText(Trash ? "Failed to move item to Recycle Bin." :
                                      Create ? "Failed to create the folder." : "Failed to rename the selected item.");
  }
  ImGui::SameLine();
  if (NlDrawing::Button(T("Cancel")) || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
    PendingFileAction = FileAction::None;
    ImGui::CloseCurrentPopup();
  }
  ImGui::EndPopup();
}

void NlWorkspace::ShowSnapshotRecords() {
  constexpr const char *Categories[]{"Processes", "Drivers", "Callbacks"};
  ReplaceRecords(ShowDiff ? Differences : Snapshots[SnapshotSlot][Categories[SnapshotCategory]].toArray());
}

void NlWorkspace::CaptureSnapshotInto(int Slot, bool Compare) {
  if (SnapshotQuery.isRunning()) return;
  CaptureSlot = Slot;
  CompareAfterCapture = Compare;
  QPromise<QJsonObject> Promise;
  Promise.start();
  SnapshotQuery.setFuture(Promise.future());
  Workers.start([Capture = Actions.CaptureSnapshot, Promise = std::move(Promise)]() mutable {
    QString Message;
    const auto Document = Capture(Message);
    Promise.addResult(QJsonObject{{"document", Document}, {"message", Message}});
    Promise.finish();
  });
}

void NlWorkspace::DrawSnapshotToolbar() {
  ImGui::BeginDisabled(SnapshotQuery.isRunning());
  for (int I = 0; I < 2; ++I) {
    if (Segment(I ? "B" : "A", SnapshotSlot == I)) {
      SnapshotSlot = I;
      ShowDiff = false;
      ShowSnapshotRecords();
    }
    ImGui::SameLine();
  }
  if (NlDrawing::Button(T("Capture"))) CaptureSnapshotInto(SnapshotSlot, false);
  ImGui::SameLine();
  ImGui::BeginDisabled(Snapshots[0].isEmpty() || Snapshots[1].isEmpty());
  if (NlDrawing::Button(T("Compare A/B"))) {
    SnapshotMessage.clear();
    Differences = Actions.CompareSnapshots(Snapshots[0], Snapshots[1], SnapshotMessage);
    ShowDiff = true;
    HasComparison = true;
    ShowSnapshotRecords();
  }
  ImGui::EndDisabled();
  ImGui::SameLine();
  if (NlDrawing::Button(T("Clear"))) {
    if (SnapshotSlot == 0) SnapshotWatch.stop();
    Snapshots[SnapshotSlot] = {};
    SnapshotMessage.clear();
    Differences = {};
    HasComparison = ShowDiff = false;
    ShowSnapshotRecords();
  }
  ImGui::SameLine();
  ImGui::BeginDisabled(Snapshots[SnapshotSlot].isEmpty());
  if (NlDrawing::Button(T("Set Baseline"))) {
    Snapshots[0] = Snapshots[SnapshotSlot];
    Differences = {};
    HasComparison = ShowDiff = false;
    ShowSnapshotRecords();
    SnapshotMessage = TranslateText("Baseline saved");
  }
  ImGui::EndDisabled();
  ImGui::SameLine();
  ImGui::SetNextItemWidth(125);
  ImGui::BeginDisabled(Snapshots[0].isEmpty());
  const int Minutes = SnapshotWatch.isActive() ? SnapshotWatch.interval() / 60000 : 0;
  const auto WatchLabel = [this](int M) { return M ? T("Watch %1 min").replace("%1", QByteArray::number(M)) : T("Watch off"); };
  if (ImGui::BeginCombo("##watch", WatchLabel(Minutes))) {
    for (int M : {0, 5, 15, 60})
      if (ImGui::Selectable(WatchLabel(M), Minutes == M)) {
        if (M) SnapshotWatch.start(M * 60000);
        else SnapshotWatch.stop();
      }
    ImGui::EndCombo();
  }
  ImGui::EndDisabled();
  ImGui::SetNextItemWidth(std::min(460.f, ImGui::GetContentRegionAvail().x - 190));
  ImGui::InputTextWithHint("##snapshot-path", T("JSON file path"), SnapshotPath.data(), SnapshotPath.size());
  ImGui::SameLine();
  const QString Path = QString::fromUtf8(SnapshotPath.data()).trimmed();
  ImGui::BeginDisabled(Path.isEmpty());
  if (NlDrawing::Button(T("Load JSON"))) {
    QFile File(Path);
    QString Error;
    if (!File.open(QIODevice::ReadOnly)) Error = File.errorString();
    else if (File.size() > 128 * 1024 * 1024) Error = TranslateText("Snapshot exceeds 128 MiB.");
    else {
      const auto Parsed = Actions.ParseSnapshot(File.readAll(), Error);
      if (!Parsed.isEmpty()) {
        Snapshots[SnapshotSlot] = Parsed;
        Differences = {};
        HasComparison = ShowDiff = false;
        ShowSnapshotRecords();
      }
    }
    SnapshotMessage = Error;
  }
  ImGui::SameLine();
  ImGui::BeginDisabled(Snapshots[SnapshotSlot].isEmpty());
  const auto Save = [&] {
    QSaveFile File(Path);
    const auto Bytes = QJsonDocument(Snapshots[SnapshotSlot]).toJson();
    SnapshotMessage = File.open(QIODevice::WriteOnly) && File.write(Bytes) == Bytes.size() && File.commit()
                        ? QDir::toNativeSeparators(Path) : File.errorString();
  };
  if (NlDrawing::Button(T("Save JSON"))) {
    if (QFileInfo::exists(Path)) ImGui::OpenPopup("##overwrite");
    else Save();
  }
  ImGui::EndDisabled();
  ImGui::EndDisabled();
  if (ImGui::BeginPopup("##overwrite")) {
    ImGui::TextWrapped("%s", QDir::toNativeSeparators(Path).toUtf8().constData());
    if (NlDrawing::Button(T("Overwrite"))) {
      ImGui::CloseCurrentPopup();
      Save();
    } else {
      ImGui::SameLine();
      if (NlDrawing::Button(T("Cancel"))) ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
  }
  ImGui::EndDisabled();
  constexpr const char *Categories[]{"Processes", "Drivers", "Callbacks"};
  for (int I = 0; I < 3; ++I) {
    if (Segment(T(Categories[I]), !ShowDiff && SnapshotCategory == I)) {
      SnapshotCategory = I;
      ShowDiff = false;
      ShowSnapshotRecords();
    }
    ImGui::SameLine();
  }
  ImGui::BeginDisabled(!HasComparison);
  if (Segment(T("Differences"), ShowDiff)) {
    ShowDiff = true;
    ShowSnapshotRecords();
  }
  ImGui::EndDisabled();
  ImGui::SameLine();
  ImGui::TextDisabled("%s", Snapshots[SnapshotSlot]["Meta"].toObject()["CapturedAtUtc"].toString().toUtf8().constData());
  if (!SnapshotMessage.isEmpty()) ImGui::TextWrapped("%s", SnapshotMessage.toUtf8().constData());
}

void NlWorkspace::DrawInspector() {
  const QString Route = PageDefinitions()[CurrentPage].Title;
  DrawRecordDetails();
  ImGui::SeparatorText(
      T(CurrentPage == 0 ? "Details" : PageDefinitions()[CurrentPage].Title));
  if (Route == "Settings") {
    ImGui::TextUnformatted(T("License server"));
    ImGui::TextWrapped("%s", Actions.ServerAddress().toUtf8().constData());
    ImGui::SeparatorText(T("Chat"));
    ImGui::TextWrapped("%s", QString("%1:%2").arg(ServerEndpoints::ChatHost())
                                  .arg(ServerEndpoints::ChatPort()).toUtf8().constData());
    ImGui::SeparatorText(T("HotKeys"));
    for (int I = 0; I < 2; ++I) {
      ImGui::PushID(I);
      const QString Key = I ? "HotkeyChat" : "HotkeyToggle";
      auto &Buffer = Shortcuts[I];
      ImGui::TextUnformatted(
          T(I ? "Chat window hotkey" : "Toggle window hotkey"));
      const bool Submit = ImGui::InputTextWithHint(
          "##shortcut", "Ctrl+Alt+A", Buffer.data(), Buffer.size(),
          ImGuiInputTextFlags_EnterReturnsTrue);
      ImGui::SameLine();
      if (NlDrawing::Button(T("Apply")) || Submit)
        ApplyShortcut(I);
      ImGui::SameLine();
      if (NlDrawing::Button(T("Clear"))) {
        Buffer.fill(0);
        ApplyShortcut(I);
      }
      bool Enabled = Setting("Application", Key + "Enabled",
                             !Setting("Application", Key).toString().trimmed().isEmpty())
                         .toBool();
      if (NlDrawing::Checkbox(T(I ? "Enable Chat hotkey" : "Enable toggle hotkey"),
                          &Enabled))
        EnableShortcut(I, Enabled);
      if (!ShortcutMessages[I].isEmpty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, ShortcutErrors[I] ? P::Danger : P::Muted);
        ImGui::TextWrapped("%s", ShortcutMessages[I].toUtf8().constData());
        ImGui::PopStyleColor();
      }
      ImGui::Spacing();
      ImGui::PopID();
    }
    return;
  }
  if (Route == "Console") {
    const QString Log = Actions.ConsoleSnapshot();
    if (ConsoleBytes.isNull() || ConsoleText != Log) {
      if (!Log.startsWith(ConsoleText))
        SelectionStart = SelectionEnd = 0;
      ConsoleText = Log;
      ConsoleBytes = Log.toUtf8();
    }
    if (NlDrawing::Button(T("Copy")))
      QGuiApplication::clipboard()->setText(Log);
    ImGui::SameLine();
    if (NlDrawing::Button(T("Clear")))
      Actions.ClearConsole();
    if (SelectConsoleText)
      ImGui::SetKeyboardFocusHere();
    const auto RememberSelection = [](ImGuiInputTextCallbackData *Data) {
      auto &View = *static_cast<NlWorkspace *>(Data->UserData);
      if (View.SelectConsoleText) {
        Data->SelectAll();
        View.SelectConsoleText = false;
      }
      View.SelectionStart = std::min(Data->SelectionStart, Data->SelectionEnd);
      View.SelectionEnd = std::max(Data->SelectionStart, Data->SelectionEnd);
      return 0;
    };
    ImGui::InputTextMultiline(
        "##log", ConsoleBytes.data(), size_t(ConsoleBytes.size()) + 1,
        ImGui::GetContentRegionAvail(),
        ImGuiInputTextFlags_ReadOnly | ImGuiInputTextFlags_CallbackAlways,
        RememberSelection, this);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {8, 6});
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {10, 6});
    if (ImGui::BeginPopupContextItem("##console-menu")) {
      if (NlDrawing::MenuItem(T("Copy"), "Ctrl+C", false,
                          SelectionEnd > SelectionStart)) {
        QGuiApplication::clipboard()->setText(QString::fromUtf8(
            ConsoleBytes.mid(SelectionStart, SelectionEnd - SelectionStart)));
      }
      if (NlDrawing::MenuItem(T("Select All"), "Ctrl+A", false, !Log.isEmpty()))
        SelectConsoleText = true;
      ImGui::EndPopup();
    }
    ImGui::PopStyleVar(2);
    return;
  }
  if (Route == "File") {
    DrawFileToolbar();
    DrawFileDialog();
  }
  if (Route == "Task" && ThreadProcess) {
    if (NlDrawing::Button(T("Back"))) {
      ThreadProcess = 0;
      Filter.fill(0);
      ReplaceRecords({});
      RefreshRecords();
    }
    ImGui::SameLine();
    ImGui::Text("PID %u", ThreadProcess);
  }
  if (Route == "Disk") {
    for (int I = 0; I < 2; ++I) {
      if (I) ImGui::SameLine();
      if (Segment(T(I ? "Volumes" : "Protection"), ShowDiskProtection == !I)) {
        ShowDiskProtection = !I;
        ReplaceRecords({});
        RefreshRecords();
      }
    }
  }
  if (Route == "Registry") {
    ImGui::SetNextItemWidth(-76);
    if (ImGui::InputTextWithHint("##path", T("Path"), QueryPath.data(), QueryPath.size(),
                                 ImGuiInputTextFlags_EnterReturnsTrue))
      RefreshRecords();
    ImGui::SameLine();
    if (NlDrawing::Button(T("Up"))) {
      const QString Path = QString::fromUtf8(QueryPath.data());
      const auto Parent = Path.lastIndexOf(QChar(92));
      if (Parent >= 0) {
        SetText(QueryPath, Path.left(Parent));
        RefreshRecords();
      }
    }
  }
  if (Route == "Network") {
    for (int I = 0; I < 2; ++I) {
      if (Segment(T(I ? "Firewall rules" : "Connections"), FirewallView == bool(I))) {
        FirewallView = bool(I);
        ReplaceRecords({});
        RefreshRecords();
      }
      ImGui::SameLine();
    }
    NlDrawing::Checkbox(T("Auto refresh"), &NetworkAuto);
    if (!FirewallView) {
      constexpr const char *Protocols[]{"All", "TCP", "UDP"};
      for (int I = 0; I < 3; ++I) {
        if (I) ImGui::SameLine();
        if (Segment(T(Protocols[I]), ProtocolFilter == I)) {
          ProtocolFilter = I;
          FilterDirty = true;
        }
      }
    }
  }
  if (Route == "Snapshot")
    DrawSnapshotToolbar();
  else {
    if ((Route == "Monitor" || (Route == "Network" && NetworkAuto)) &&
        MonitorClock.elapsed() >= 3000 && !QueryPending)
      RefreshRecords();
    ImGui::BeginDisabled(QueryPending);
    if (NlDrawing::Button(T("Refresh"))) RefreshRecords();
    ImGui::EndDisabled();
    ImGui::SameLine();
  }
  ImGui::SetNextItemWidth(std::clamp(ImGui::GetContentRegionAvail().x * .4f, 160.f, 320.f));
  ImGui::InputTextWithHint("##filter", T("Search"), Filter.data(), Filter.size());
  const QByteArray Needle(Filter.data());
  if (FilterDirty || LastFilter != Needle) {
    LastFilter = Needle;
    FilterDirty = false;
    MatchingRows.clear();
    for (int I = 0; I < Records.size(); ++I) {
      if (Route == "Network" && !FirewallView && ProtocolFilter &&
          !Records[I].toObject()["protocol"].toString().startsWith(ProtocolFilter == 1 ? "TCP" : "UDP"))
        continue;
      if (Needle.isEmpty() ||
          QString::fromUtf8(QJsonDocument(Records[I].toObject())
                                .toJson(QJsonDocument::Compact))
              .contains(QString::fromUtf8(Needle), Qt::CaseInsensitive))
        MatchingRows.append(I);
    }
  }
  if (Columns.isEmpty()) {
    ImGui::TextDisabled(
        "%s", T(QueryPending ? "Loading..." : "No results").constData());
    return;
  }
  ImGui::SameLine();
  ImGui::TextDisabled("%d / %d", int(MatchingRows.size()), int(Records.size()));
  const int Count = std::min(32, int(Columns.size()));
  ImGuiTableFlags TableFlags = ImGuiTableFlags_ScrollX | ImGuiTableFlags_ScrollY |
      ImGuiTableFlags_Resizable | ImGuiTableFlags_SizingFixedFit;
  if (NlDrawing::Preferences.Stripes) TableFlags |= ImGuiTableFlags_RowBg;
  if (NlDrawing::Preferences.RowLines) TableFlags |= ImGuiTableFlags_BordersInnerH;
  ImGui::PushStyleColor(ImGuiCol_HeaderHovered,
      NlDrawing::Preferences.RowHover ? P::FieldHover : IM_COL32(0, 0, 0, 0));
  if (ImGui::BeginTable(
          "##records", Count, TableFlags)) {
    ImGui::TableSetupScrollFreeze(0, NlDrawing::Preferences.TableHeaders ? 1 : 0);
    for (int I = 0; I < Count; ++I) {
      const QString Key = Columns[I];
      QString Title = Key;
      Title[0] = Title[0].toUpper();
      const auto Header = (TranslateText(Title) + "###" + Key).toUtf8();
      const float Width = Key == "path" || Key == "summary" ? 325.f :
                          Key == "pid" || Key == "size" || Key == "tid" ? 80.f :
                          Key == "name" || Key == "title" || Key == "local" ||
                          Key == "remote" || Key == "modified" ? 185.f : 128.f;
      ImGui::TableSetupColumn(Header, ImGuiTableColumnFlags_WidthFixed, Width);
    }
    if (NlDrawing::Preferences.TableHeaders) ImGui::TableHeadersRow();
    ImGuiListClipper Clip;
    Clip.Begin(MatchingRows.size());
    while (Clip.Step())
      for (int I = Clip.DisplayStart; I < Clip.DisplayEnd; ++I) {
        const auto Row = Records[MatchingRows[I]].toObject();
        ImGui::TableNextRow(0, 28.f + NlDrawing::Preferences.Density * 6.f);
        ImGui::PushID(I);
        for (int J = 0; J < Count; ++J) {
          if (!ImGui::TableSetColumnIndex(J))
            continue;
          ImGui::PushID(J);
          const auto Value = Row.value(Columns[J]);
          QByteArray Bytes = Value.isObject() ? QJsonDocument(Value.toObject()).toJson(QJsonDocument::Compact) :
                             Value.isArray()
                                 ? QJsonDocument(Value.toArray())
                                       .toJson(QJsonDocument::Compact)
                                 : Value.toVariant().toString().toUtf8();
          Bytes.replace('\n', ' ').replace('\r', ' ');
          const QString Path = Row["path"].toString();
          const bool Selected = Route == "File" && !Path.isEmpty() && FileSelection == Path;
          if (ImGui::Selectable("##cell", Selected) && Route == "File") FileSelection = Path;
          const auto Pos = ImGui::GetItemRectMin();
          NlDrawing::FittedText(ImGui::GetWindowDrawList(), {Pos.x + 4, Pos.y + 2},
              ImGui::GetContentRegionAvail().x - 8, P::Text, Bytes.constData());
          if (NlDrawing::Preferences.CellTooltips && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
            ImGui::SetTooltip("%s", Bytes.constData());
          if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0) &&
              !QueryPending &&
              (Row["type"] == "Directory" || Row["type"] == "Key")) {
            QTimer::singleShot(0, this, [this, Path, Route, Generation = PageGeneration] {
              if (Generation != PageGeneration) return;
              if (Route == "File") NavigateDirectory(Path);
              else {
                SetText(QueryPath, Path);
                RefreshRecords();
              }
            });
          }
          if (ImGui::BeginPopupContextItem("##row-actions")) {
            if (NlDrawing::MenuItem(T("Details"))) {
              DetailTitle = TranslateText("Details");
              DetailRecord = Row;
              OpenRecordDetails = true;
            }
            if (Route == "Task" && !ThreadProcess && Row["pid"].toInteger() > 0 &&
                NlDrawing::MenuItem(T("Threads"))) {
              ThreadProcess = quint32(Row["pid"].toInteger());
              ThreadProcessCreated = Row["creationTime"].toString().toULongLong();
              Filter.fill(0);
              RefreshRecords();
            }
            if (Route == "File" && !Row.contains("error")) {
              FileSelection = Path;
              for (const bool Occupants : {false, true}) {
                const auto Label = T(Occupants ? "Find file occupants" : "File details");
                if (NlDrawing::MenuItem(Label, nullptr, false, !FileInspection.isRunning())) {
                  DetailTitle = QString::fromUtf8(Label);
                  DetailRecord = {};
                  OpenRecordDetails = true;
                  QPromise<QJsonObject> Promise;
                  Promise.start();
                  FileInspection.setFuture(Promise.future());
                  Workers.start([Path, Occupants, Promise = std::move(Promise)]() mutable {
                    const auto Result = Occupants ? FileOperations().Occupants(Path, nullptr)
                                                  : FileOperations().Inspect(Path, true, nullptr);
                    Promise.addResult(Result.ToJson());
                    Promise.finish();
                  });
                }
              }
              if (NlDrawing::MenuItem(T("Rename"))) PendingFileAction = FileAction::Rename;
              if (NlDrawing::MenuItem(T("Move to Recycle Bin"))) PendingFileAction = FileAction::Trash;
              if (NlDrawing::MenuItem(T("Copy path")))
                QGuiApplication::clipboard()->setText(QDir::toNativeSeparators(Path));
              ImGui::Separator();
            }
            if (Route == "Window") {
              const auto Handle = reinterpret_cast<HWND>(Row["hwnd"].toString().toULongLong(nullptr, 16));
              DWORD Owner = 0;
              const DWORD Thread = GetWindowThreadProcessId(Handle, &Owner);
              const bool Valid = Thread && Owner == Row["pid"].toInteger() && Thread == Row["tid"].toInteger() &&
                  ProcessCreationTime(Owner) == Row["creationTime"].toString().toULongLong();
              ImGui::BeginDisabled(!Valid);
              for (const auto &[Label, Command] : {std::pair{"Minimize", SW_MINIMIZE},
                                                   {"Maximize", SW_MAXIMIZE}, {"Restore", SW_RESTORE}}) {
                if (NlDrawing::MenuItem(T(Label))) {
                  if (ShowWindowAsync(Handle, Command)) RefreshRecords();
                  else Notice(TranslateText("Window operation failed."));
                }
              }
              ImGui::EndDisabled();
              ImGui::Separator();
            }
            if (NlDrawing::MenuItem(T("Copy")))
              QGuiApplication::clipboard()->setText(QString::fromUtf8(Bytes));
            if (NlDrawing::MenuItem(T("Copy Row")))
              QGuiApplication::clipboard()->setText(
                  QJsonDocument(Row).toJson(QJsonDocument::Compact));
            ImGui::EndPopup();
          }
          ImGui::PopID();
        }
        ImGui::PopID();
      }
    ImGui::EndTable();
  }
  ImGui::PopStyleColor();
}

void NlWorkspace::DrawRecordDetails() {
  const auto Title = DetailTitle.toUtf8() + "###record-details";
  if (OpenRecordDetails) {
    ImGui::OpenPopup(Title);
    OpenRecordDetails = false;
  }
  ImGui::SetNextWindowSize({std::min(680.f, float(width() - 48)),
                            std::min(440.f, float(height() - 64))}, ImGuiCond_Appearing);
  bool Open = true;
  if (!ImGui::BeginPopupModal(Title, &Open)) return;
  ImGui::BeginChild("##properties", {0, -ImGui::GetFrameHeightWithSpacing()});
  if (DetailRecord.isEmpty() && FileInspection.isRunning())
    ImGui::TextDisabled("%s", T("Loading...").constData());
  for (auto It = DetailRecord.begin(); It != DetailRecord.end(); ++It) {
    const auto V = It.value();
    const auto Text = V.isArray() ? QJsonDocument(V.toArray()).toJson(QJsonDocument::Indented) :
                      V.isObject() ? QJsonDocument(V.toObject()).toJson(QJsonDocument::Indented) :
                      V.toVariant().toString().toUtf8();
    ImGui::TextDisabled("%s", It.key().toUtf8().constData());
    ImGui::TextWrapped("%s", Text.constData());
  }
  ImGui::EndChild();
  if (NlDrawing::Button(T("Copy"))) QGuiApplication::clipboard()->setText(
      QString::fromUtf8(QJsonDocument(DetailRecord).toJson(QJsonDocument::Indented)));
  ImGui::SameLine();
  if (NlDrawing::Button(T("Close")) || ImGui::IsKeyPressed(ImGuiKey_Escape))
    ImGui::CloseCurrentPopup();
  ImGui::EndPopup();
}

void NlWorkspace::DrawSearch() {
  if (SearchRequested) {
    SearchText.fill(0);
    ImGui::OpenPopup("##search-pages");
    SearchRequested = false;
  }
  ImGui::SetNextWindowPos({float(width() - 294), 49}, ImGuiCond_Appearing);
  ImGui::SetNextWindowSize({280, 295});
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {8, 7});
  bool Open = ImGui::BeginPopup("##search-pages");
  ImGui::PopStyleVar();
  if (!Open)
    return;
  if (ImGui::IsWindowAppearing())
    ImGui::SetKeyboardFocusHere();
  ImGui::SetNextItemWidth(-1);
  const bool Enter = ImGui::InputTextWithHint(
      "##query", T("Search pages"), SearchText.data(), SearchText.size(),
      ImGuiInputTextFlags_EnterReturnsTrue);
  const QString Needle = QString::fromUtf8(SearchText.data()).trimmed();
  for (const auto &Group : Groups)
    for (const auto &Tab : Group.Tabs) {
      const int Route = PageIndex(Tab.Page);
      const auto PageTitle = TranslateText(Tab.Page),
                 Label = TranslateText(Tab.Label);
      const QString Title =
          PageTitle == Label ? Label : PageTitle + " / " + Label;
      if (!CanOpen(Route) || !(Title.contains(Needle, Qt::CaseInsensitive) ||
                               QString::fromLatin1(Tab.Page).contains(
                                   Needle, Qt::CaseInsensitive)))
        continue;
      if (ImGui::Selectable(Title.toUtf8()) || Enter) {
        RequestPage(Route, Tab.Details);
        ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        return;
      }
    }
  ImGui::EndPopup();
}

void NlWorkspace::Draw() {
  RefreshPremiumAccess();
  NlDrawing::BeginMotionFrame();
  // Saved customization remains intact; only Premium sessions apply it.
  const auto ViewStyle = HasPremiumAccess()
      ? Setting("Visual", "WorkspaceAppearance").toObject() : QJsonObject{};
  NlDrawing::Preferences.Motion = ViewStyle.value("Motion").toBool(true);
  NlDrawing::Preferences.Duration = std::clamp(ViewStyle.value("Duration").toInt(180), 80, 400) / 1000.f;
  NlDrawing::Preferences.Density = std::clamp(ViewStyle.value("Density").toInt(1), 0, 2);
  NlDrawing::Preferences.Stripes = ViewStyle.value("Stripes").toBool(true);
  NlDrawing::Preferences.RowLines = ViewStyle.value("RowLines").toBool(true);
  NlDrawing::Preferences.TableHeaders = ViewStyle.value("TableHeaders").toBool(true);
  NlDrawing::Preferences.CellTooltips = ViewStyle.value("CellTooltips").toBool(true);
  NlDrawing::Preferences.RowHover = ViewStyle.value("RowHover").toBool(true);
  NlDrawing::Preferences.CardRadius = float(std::clamp(ViewStyle.value("CardRadius").toInt(10), 0, 14));
  Sidebar = float(std::clamp(ViewStyle.value("SidebarWidth").toInt(220), 180, 260));
  const bool Descriptions = ViewStyle.value("ShowDescriptions").toBool(true);
  NlDrawing::Preferences.ShowDescriptions = Descriptions;
  constexpr ImU32 Accents[]{IM_COL32(0, 168, 255, 255), IM_COL32(156, 127, 245, 255),
                           IM_COL32(57, 204, 165, 255), IM_COL32(235, 173, 65, 255)};
  P::Blue = Accents[std::clamp(ViewStyle.value("Accent").toInt(), 0, 3)];
  P::BlueDeep = NlDrawing::Mix(P::Blue, P::Background, .28f);
  P::BlueSoft = NlDrawing::WithAlpha(P::Blue, .15f);
  P::BlueGlow = NlDrawing::WithAlpha(P::Blue, .3f);
  P::LightBlue = NlDrawing::Mix(P::Blue, P::Text, .44f);
  auto &Style = ImGui::GetStyle();
  Style.ChildRounding = NlDrawing::Preferences.CardRadius;
  Style.Colors[ImGuiCol_CheckMark] = ImGui::ColorConvertU32ToFloat4(P::LightBlue);
  Style.Colors[ImGuiCol_SliderGrab] = ImGui::ColorConvertU32ToFloat4(P::Blue);
  Style.Colors[ImGuiCol_SliderGrabActive] = ImGui::ColorConvertU32ToFloat4(P::LightBlue);
  Style.Colors[ImGuiCol_NavCursor] = ImGui::ColorConvertU32ToFloat4(P::Blue);
  Style.Colors[ImGuiCol_ScrollbarGrabActive] = ImGui::ColorConvertU32ToFloat4(P::Blue);
  ImGui::SetNextWindowPos({0, 0});
  ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);
  ImGui::Begin("##workspace", nullptr,
               ImGuiWindowFlags_NoDecoration |
                   ImGuiWindowFlags_NoSavedSettings |
                   ImGuiWindowFlags_NoScrollWithMouse);
  SecretActive = false;
  ImGui::BeginDisabled(StartupLogin || Bridge->HasModal());
  DrawSidebar();
  if (!StartupLogin)
    DrawToolbar();
  ImGui::EndDisabled();
  if (StartupLogin) {
    Canvas C{{0, 0}, 1};
    C.DrawLabel(15, Sidebar + 16, 32, P::Text, T("Account"));
    if (C.HitArea("##close-login", float(width() - 37), 18, 29, 28))
      QTimer::singleShot(0, this, [this] { close(); });
    C.DrawIconGlyph(Icon::Close, float(width() - 29), 25, 13, P::Muted);
  }
  const float PageProgress = NlDrawing::StepTransition(ImGui::GetID("##page-transition"),
      CurrentPage * 4 + (DetailsOpen ? 2 : 0) + (StartupLogin ? 1 : 0));
  const float ContentTop = (StartupLogin ? Toolbar + 14.f : Toolbar + (Descriptions ? 78.f : 57.f)) + (1.f - PageProgress) * 4.f;
  if (!StartupLogin) {
    Canvas C{{0, 0}, 1};
    C.DrawLabel(21, Sidebar + 24, Toolbar + 29, P::Text, T(PageDefinitions()[CurrentPage].Title), Logo);
    if (Descriptions) {
      C.DrawList->PushClipRect({Sidebar + 24.f, Toolbar + 42.f}, {float(width() - 22), Toolbar + 64.f}, true);
      C.DrawLabel(12, Sidebar + 24, Toolbar + 53, P::Dim, T(PageDefinitions()[CurrentPage].Subtitle));
      C.DrawList->PopClipRect();
    }
  }
  ImGui::BeginDisabled(Bridge->HasModal());
  ImGui::PushStyleVar(ImGuiStyleVar_Alpha, .3f + .7f * PageProgress);
  if (!StartupLogin && !DetailsOpen &&
      (CurrentPage == 0 || CurrentPage == PageIndex("Settings") ||
       CurrentPage == KVisualPageIndex)) {
    ImGui::SetCursorScreenPos({Sidebar + 24.f, ContentTop});
    ImGui::PushID(CurrentPage);
    if (ImGui::BeginChild("##cards", {float(width() - Sidebar - 48), float(height() - ContentTop - 22)}))
      DrawCards();
    ImGui::EndChild();
    ImGui::PopID();
  } else {
    ImVec2 Pos{Sidebar + 24.f, ContentTop};
    ImVec2 Body{float(width() - Sidebar - 48), float(height() - ContentTop - 22)};
    if (StartupLogin || (CurrentPage == PageIndex("Account") && !ApplicationContext().Account.IsLoggedIn)) {
      Canvas Ambient{{0,0},1};
      const float CenterX = Pos.x + Body.x * .5f;
      for (int I = 8; I >= 1; --I)
        Ambient.FillCircle(CenterX, Pos.y + Body.y * .4f, 40.f + I * 23.f,
                           IM_COL32(0, 132, 235, 2));
      const ImVec2 CardSize{std::min(430.f, Body.x), std::min(408.f, Body.y)};
      Pos.x += (Body.x - CardSize.x) * .5f;
      Pos.y += (Body.y - CardSize.y) * .45f;
      Body = CardSize;
    }
    ImGui::SetCursorScreenPos(Pos);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,
        (StartupLogin || CurrentPage == PageIndex("Account")) ? ImVec2{24, 20} : ImVec2{14, 12});
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {8, 6});
    ImGui::PushStyleColor(ImGuiCol_ChildBg,
        (StartupLogin || CurrentPage == PageIndex("Account")) ? P::Panel : P::Background);
    ImGui::PushID(CurrentPage);
    ImGui::BeginChild(
        "##body",
        Body,
        ImGuiChildFlags_Borders);
    if (StartupLogin || CurrentPage == PageIndex("Account"))
      DrawAccount();
    else if (CurrentPage == PageIndex("Chat"))
      DrawChat();
    else if (!Actions.CreatePage)
      DrawInspector();
    else {
      Bridge->Resize(QSize(int(Body.x - 28), int(Body.y - 24)));
      Bridge->Render();
    }
    ImGui::EndChild();
    ImGui::PopID();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
  }
  ImGui::PopStyleVar();
  ImGui::EndDisabled();
  Bridge->RenderOverlays();
  if (!StartupLogin)
    DrawSearch();
  if (NoticeClock.isValid() && NoticeClock.elapsed() < 3200) {
    const auto Bytes = NoticeText.toUtf8();
    const auto Size = ImGui::CalcTextSize(Bytes);
    const ImVec2 Pos{Sidebar + 15.f, float(height() - 31)};
    auto *List = ImGui::GetForegroundDrawList();
    List->AddRectFilled(
        Pos, {std::min(float(width() - 6), Pos.x + Size.x + 18), Pos.y + 24},
        P::Active, 4);
    List->AddText({Pos.x + 8, Pos.y + 4}, P::Text, Bytes);
  }
  if (!Preedit.isEmpty() && !SecretActive) {
    ImGui::SetNextWindowPos(
        {float(InputRect.x()), float(InputRect.bottom() + 2)});
    ImGui::BeginTooltip();
    ImGui::TextUnformatted(Preedit.toUtf8());
    ImGui::EndTooltip();
  }
  ImGui::End();
  const int Interval = NlDrawing::HasActiveMotion() ? 16 : 33;
  if (RepaintTimer.interval() != Interval) RepaintTimer.setInterval(Interval);
}

bool NlWorkspace::event(QEvent *E) {
  switch (E->type()) {
  case QEvent::Show:
  case QEvent::Resize:
  case QEvent::WindowStateChange:
  case QEvent::ScreenChangeInternal:
  case QEvent::DevicePixelRatioChange: {
    const bool Handled = QRasterWindow::event(E);
    UpdateWindowShape();
    update();
    return Handled;
  }
  default:
    break;
  }
  if (!Ready)
    return QRasterWindow::event(E);
  switch (E->type()) {
  case QEvent::MouseMove:
  case QEvent::MouseButtonPress:
  case QEvent::MouseButtonRelease:
  case QEvent::MouseButtonDblClick: {
    auto *M = static_cast<QMouseEvent *>(E);
    const auto Pos = M->position();
    ResizeEdges = {};
    if (windowState() == Qt::WindowNoState) {
      if (Pos.x() < 6) ResizeEdges |= Qt::LeftEdge;
      else if (Pos.x() >= width() - 6) ResizeEdges |= Qt::RightEdge;
      if (Pos.y() < 6) ResizeEdges |= Qt::TopEdge;
      else if (Pos.y() >= height() - 6) ResizeEdges |= Qt::BottomEdge;
      // The visible corner is an arc. Extend diagonal resize along that arc
      // while keeping the interior (including title-bar buttons) interactive.
      const qreal Corner = std::max(qreal(12), WindowCornerRadius());
      if (ResizeEdges & (Qt::TopEdge | Qt::BottomEdge)) {
        if (Pos.x() < Corner) ResizeEdges |= Qt::LeftEdge;
        else if (Pos.x() >= width() - Corner) ResizeEdges |= Qt::RightEdge;
      }
      if (ResizeEdges & (Qt::LeftEdge | Qt::RightEdge)) {
        if (Pos.y() < Corner) ResizeEdges |= Qt::TopEdge;
        else if (Pos.y() >= height() - Corner) ResizeEdges |= Qt::BottomEdge;
      }
    }
    if (ResizeEdges && E->type() == QEvent::MouseButtonPress &&
        M->button() == Qt::LeftButton && startSystemResize(ResizeEdges))
      return true;
    if (M->button() == Qt::LeftButton &&
        ((Pos.x() < Sidebar && Pos.y() < Toolbar) || ToolbarDragArea.contains(Pos))) {
      if (E->type() == QEvent::MouseButtonDblClick) {
        windowState() == Qt::WindowMaximized ? showNormal() : showMaximized();
        return true;
      }
      if (E->type() == QEvent::MouseButtonPress && startSystemMove())
        return true;
    }
    Graphics->Input([&](ImGuiIO &Io) {
      Io.AddMousePosEvent(float(M->position().x()), float(M->position().y()));
      int Button = M->button() == Qt::LeftButton     ? 0
                   : M->button() == Qt::RightButton  ? 1
                   : M->button() == Qt::MiddleButton ? 2
                                                     : -1;
      if (Button >= 0 && E->type() != QEvent::MouseMove)
        Io.AddMouseButtonEvent(Button, E->type() != QEvent::MouseButtonRelease);
    });
    break;
  }
  case QEvent::Leave:
    ResizeEdges = {};
    Graphics->Input(
        [](ImGuiIO &Io) { Io.AddMousePosEvent(-FLT_MAX, -FLT_MAX); });
    break;
  case QEvent::FocusIn:
  case QEvent::FocusOut:
    Graphics->Input(
        [&](ImGuiIO &Io) { Io.AddFocusEvent(E->type() == QEvent::FocusIn); });
    Preedit.clear();
    return QRasterWindow::event(E);
  case QEvent::Wheel: {
    const auto Delta = static_cast<QWheelEvent *>(E)->angleDelta();
    Graphics->Input([&](ImGuiIO &Io) {
      Io.AddMouseWheelEvent(Delta.x() / 120.f, Delta.y() / 120.f);
    });
    break;
  }
  case QEvent::KeyPress:
  case QEvent::KeyRelease: {
    const auto *K = static_cast<QKeyEvent *>(E);
    const bool Down = E->type() == QEvent::KeyPress;
    if (Down && !StartupLogin && K->matches(QKeySequence::Find)) {
      SearchRequested = true;
      break;
    }
    if (Down && !StartupLogin && K->matches(QKeySequence::Save)) {
      SaveSettings();
      break;
    }
    Graphics->Input([&](ImGuiIO &Io) {
      auto Mods = K->modifiers();
      // QKeyEvent includes the modifier key itself; use the transition for its
      // final state.
      if (K->key() == Qt::Key_Control)
        Mods.setFlag(Qt::ControlModifier, Down);
      if (K->key() == Qt::Key_Shift)
        Mods.setFlag(Qt::ShiftModifier, Down);
      if (K->key() == Qt::Key_Alt)
        Mods.setFlag(Qt::AltModifier, Down);
      if (K->key() == Qt::Key_Meta)
        Mods.setFlag(Qt::MetaModifier, Down);
      Io.AddKeyEvent(ImGuiMod_Ctrl, Mods.testFlag(Qt::ControlModifier));
      Io.AddKeyEvent(ImGuiMod_Shift, Mods.testFlag(Qt::ShiftModifier));
      Io.AddKeyEvent(ImGuiMod_Alt, Mods.testFlag(Qt::AltModifier));
      Io.AddKeyEvent(ImGuiMod_Super, Mods.testFlag(Qt::MetaModifier));
      const auto Key = NavigationKey(K->key());
      if (Key != ImGuiKey_None && !K->isAutoRepeat())
        Io.AddKeyEvent(Key, Down);
      if (Down &&
          (!Mods.testFlag(Qt::ControlModifier) ||
           Mods.testFlag(Qt::AltModifier)) &&
          !K->text().isEmpty() && K->text().front().unicode() >= 32)
        Io.AddInputCharactersUTF8(K->text().toUtf8());
    });
    break;
  }
  case QEvent::InputMethod: {
    auto *Input = static_cast<QInputMethodEvent *>(E);
    Preedit = Input->preeditString();
    Graphics->Input([&](ImGuiIO &Io) {
      Io.AddInputCharactersUTF8(Input->commitString().toUtf8());
    });
    break;
  }
  case QEvent::InputMethodQuery: {
    auto *QueryEvent = static_cast<QInputMethodQueryEvent *>(E);
    QueryEvent->setValue(Qt::ImEnabled, TextActive);
    QueryEvent->setValue(
        Qt::ImHints, int(SecretActive ? Qt::ImhHiddenText | Qt::ImhSensitiveData
                                      : Qt::ImhNone));
    QueryEvent->setValue(Qt::ImCursorRectangle, InputRect);
    E->accept();
    return true;
  }
  default:
    return QRasterWindow::event(E);
  }
  update();
  E->accept();
  return true;
}

void NlWorkspace::paintEvent(QPaintEvent *) {
  if (!Ready || size().isEmpty())
    return;
  UpdateWindowShape();
  Frame = Graphics->Frame(size() * QWindow::devicePixelRatio(), size(),
                          std::clamp(Clock.restart() / 1000.f, .001f, .1f),
                          [this] { Draw(); });
  if (Frame.isNull()) {
    Ready = false;
    RepaintTimer.stop();
    qCritical("AegisNT: ImGui DirectX frame failed");
    QTimer::singleShot(0, this, [this] { close(); });
    return;
  }
  FinishWindowFrame();
  Graphics->Input([this](ImGuiIO &Io) {
    if (TextActive != Io.WantTextInput) {
      TextActive = Io.WantTextInput;
      QGuiApplication::inputMethod()->update(Qt::ImEnabled |
                                             Qt::ImCursorRectangle);
    }
    const auto Shape = ImGui::GetMouseCursor();
    const bool Side = ResizeEdges & (Qt::LeftEdge | Qt::RightEdge);
    const bool End = ResizeEdges & (Qt::TopEdge | Qt::BottomEdge);
    setCursor(Side && End ? ((ResizeEdges == (Qt::LeftEdge | Qt::TopEdge) ||
                              ResizeEdges == (Qt::RightEdge | Qt::BottomEdge))
                                 ? Qt::SizeFDiagCursor : Qt::SizeBDiagCursor)
              : Side || Shape == ImGuiMouseCursor_ResizeEW ? Qt::SizeHorCursor
              : End || Shape == ImGuiMouseCursor_ResizeNS ? Qt::SizeVerCursor
              : Shape == ImGuiMouseCursor_Hand        ? Qt::PointingHandCursor
              : Shape == ImGuiMouseCursor_TextInput ? Qt::IBeamCursor
                                                    : Qt::ArrowCursor);
  });
  QPainter Painter(this);
  // Replace the backing-store alpha too: SourceOver would retain the previous
  // opaque corners after restoring from a maximized window or changing screens.
  Painter.setCompositionMode(QPainter::CompositionMode_Source);
  Painter.drawImage(QRect(QPoint(), size()), Frame);
}
} // namespace AegisNT
