#include "VisualHudPreview.h"

#include "DynamicIsland.h"
#include "VisualModuleList.h"
#include "VisualOverlayModule.h"
#include "../../../AppContext.h"
#include "../RuntimeLanguage.h"

#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QScreen>
#include <QShortcut>
#include <QSignalBlocker>
#include <QVariant>
#include <QVBoxLayout>
#include <QWindow>

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace AegisNT {
namespace {

constexpr int KSnapDistance = 8;
constexpr int KGridSpacing = 32;
const QString KIsland = QStringLiteral("dynamic-island");
const QString KList = QStringLiteral("module-list");
const QString KWindowInfo = QStringLiteral("window-info");

template <class Options>
constexpr bool HasNativePlacement = requires(const Options &Value) {
  Value.Anchor;
  Value.OffsetX;
  Value.OffsetY;
  Value.HasPlacement;
};

int BoundedInt(const QJsonObject &Values, const char *Key, int Default,
               int Low, int High) {
  return std::clamp(Values.value(QLatin1String(Key)).toInt(Default), Low, High);
}

QPoint ClampPosition(const QPoint &Position, const QRect &Bounds,
                     const QSize &Size) {
  return {std::clamp(Position.x(), Bounds.left(),
                     std::max(Bounds.left(), Bounds.x() + Bounds.width() - Size.width())),
          std::clamp(Position.y(), Bounds.top(),
                     std::max(Bounds.top(), Bounds.y() + Bounds.height() - Size.height()))};
}

QPoint AnchorOrigin(const QRect &Bounds, const QSize &Size, int Anchor) {
  const int Column = std::clamp(Anchor, 0, 8) % 3;
  const int Row = std::clamp(Anchor, 0, 8) / 3;
  const int FreeX = std::max(0, Bounds.width() - Size.width());
  const int FreeY = std::max(0, Bounds.height() - Size.height());
  return Bounds.topLeft() + QPoint(Column == 0 ? 0 : Column == 1 ? FreeX / 2 : FreeX,
                                   Row == 0 ? 0 : Row == 1 ? FreeY / 2 : FreeY);
}

QPoint OffsetPosition(const QPoint &Origin, const QJsonObject &Values,
                      const QRect &Bounds, const QSize &Size) {
  // 在转换回屏幕坐标之前以 64 位饱和。
  const qint64 X = qint64(Origin.x()) + Values.value("OffsetX").toInt();
  const qint64 Y = qint64(Origin.y()) + Values.value("OffsetY").toInt();
  return {int(std::clamp(X, qint64(Bounds.left()),
                         qint64(std::max(Bounds.left(), Bounds.x() + Bounds.width() - Size.width())))),
          int(std::clamp(Y, qint64(Bounds.top()),
                         qint64(std::max(Bounds.top(), Bounds.y() + Bounds.height() - Size.height()))))};
}

int ReservedTop(QScreen *Display) {
  for (QWindow *Window : QGuiApplication::allWindows())
    if (auto *Island = dynamic_cast<DynamicIsland *>(Window);
        Island && Island->screen() == Display)
      return Island->ReservedTopForRightOverlay();
  return 0;
}

QPoint ListOrigin(const QRect &Bounds, const QSize &Size,
                  const QJsonObject &Values, QScreen *Display) {
  if (Values.contains("Anchor") || Values.contains("OffsetX") || Values.contains("OffsetY"))
    return AnchorOrigin(Bounds, Size, BoundedInt(Values, "Anchor", 2, 0, 8));
  const int Margin = BoundedInt(Values, "Margin", 24, 0, 160);
  const int XMargin = std::min(Margin, std::max(0, Bounds.width() - Size.width()));
  const int YMargin = std::min(Margin, std::max(0, Bounds.height() - Size.height()));
  const int Anchor = BoundedInt(Values, "Anchor", 2, 0, 8);
  QPoint Origin = AnchorOrigin(Bounds, Size, Anchor);
  if (Anchor % 3 == 0)
    Origin.rx() += XMargin;
  else if (Anchor % 3 == 2)
    Origin.rx() -= XMargin;
  if (Anchor / 3 == 0)
    Origin.ry() += YMargin;
  else if (Anchor / 3 == 2)
    Origin.ry() -= YMargin;
  if (Anchor == 2)
    Origin.ry() += ReservedTop(Display);
  return ClampPosition(Origin, Bounds, Size);
}

QJsonObject EffectiveListPlacement(QJsonObject Values) {
  if (Values.contains("Anchor") || Values.contains("OffsetX") || Values.contains("OffsetY")) {
    if (!Values.contains("Anchor")) Values.insert("Anchor", 2);
    if (!Values.contains("OffsetX")) Values.insert("OffsetX", -24);
    if (!Values.contains("OffsetY")) Values.insert("OffsetY", 24);
  }
  return Values;
}

QJsonObject DefaultLoad(const QString &Id) {
  const auto Visual = ApplicationContext().Configuration.value("Visual").toObject();
  return Visual.value(Id == KIsland ? "IslandAppearance" : "ModuleListAppearance").toObject();
}

QScreen *PreviewScreen(QWidget *Owner) {
  // ImGui 页面位于隐藏的 QWidget 控制器下。它的屏幕不是
  // 必然是真实 DX11 工作区窗口的屏幕。
  for (QObject *Object = Owner; Object; Object = Object->parent()) {
    if (QObject *Bridge = Object->property("NlPageControllerOwner").value<QObject *>())
      if (auto *Window = qobject_cast<QWindow *>(Bridge->parent()); Window && Window->screen())
        return Window->screen();
  }
  return Owner && Owner->window()->screen() ? Owner->window()->screen()
                                           : QGuiApplication::primaryScreen();
}

// 将此适配器与绘画分开：渲染保留在每个模块中。
// 在Qt交付之前同步校正自定位窗口
// 接下来绘制，带有递归保护以避免竞争移动事件循环。
class PlacementAdapter final : public QObject {
public:
  explicit PlacementAdapter(QWindow *Window,
                            VisualHudPreview::AppearanceLoader Load = {})
      : QObject(Window), Surface(Window), Loader(std::move(Load)) {
    setObjectName(QStringLiteral("VisualHudPlacementSupport"));
    Window->installEventFilter(this);
  }

  void SetLoader(VisualHudPreview::AppearanceLoader Load) {
    Loader = std::move(Load);
    Apply();
  }

  void Apply() {
    if (Applying || !Surface || !HasPremiumAccess())
      return;
    QJsonObject Values;
    const bool IsList = dynamic_cast<VisualModuleList *>(Surface.data()) != nullptr;
    const bool IsIsland = dynamic_cast<DynamicIsland *>(Surface.data()) != nullptr;
    auto *Module = dynamic_cast<VisualOverlayModule *>(Surface.data());
    if (IsList)
      Values = Loader ? Loader(KList) : DefaultLoad(KList);
    else if (IsIsland)
      Values = Loader ? Loader(KIsland) : DefaultLoad(KIsland);
    else if (Module)
      Values = Module->Appearance();
    else
      return;

    const QString Editing = Surface->property("HudEditingScreen").toString();
    const QString ScreenName = Editing.isEmpty() ? Values.value("Screen").toString() : Editing;
    for (QScreen *Candidate : QGuiApplication::screens())
      if (!ScreenName.isEmpty() && Candidate->name() == ScreenName && Surface->screen() != Candidate) {
        Applying = true;
        Surface->setScreen(Candidate);
        Applying = false;
        break;
      }
    QScreen *Display = Surface->screen();
    if (!Display)
      Display = QGuiApplication::primaryScreen();
    if (!Display || Display->availableGeometry().isEmpty())
      return;
    QPoint Origin;
    const QRect Bounds = Display->availableGeometry();
    const QSize Size = Surface->size().expandedTo(QSize(1, 1));
    if (IsList) {
      if (HasNativePlacement<VisualModuleListOptions>)
        return;
      Values = EffectiveListPlacement(Values);
      if (!Values.contains("Anchor") && !Values.contains("OffsetX") &&
          !Values.contains("OffsetY"))
        return; // 保留旧的预订行为，直到编辑布局。
      Origin = ListOrigin(Bounds, Size, Values, Display);
    } else if (Module && Module->Id() == KWindowInfo) {
      if (!Values.contains("Anchor") && !Values.contains("OffsetX") &&
          !Values.contains("OffsetY"))
        return; // 默认/重置保留原始跟随窗口行为。
      Origin = AnchorOrigin(Bounds, Size, BoundedInt(Values, "Anchor", 4, 0, 8));
    } else {
      return;
    }
    const QPoint Position = OffsetPosition(Origin, Values, Bounds, Size);
    if (Surface->position() != Position) {
      Applying = true;
      Surface->setPosition(Position);
      Applying = false;
    }
  }

protected:
  bool eventFilter(QObject *, QEvent *Event) override {
    if (Event->type() == QEvent::Move || Event->type() == QEvent::Resize ||
        Event->type() == QEvent::Show || Event->type() == QEvent::Expose ||
        Event->type() == QEvent::UpdateRequest ||
        Event->type() == QEvent::ScreenChangeInternal)
      Apply();
    return false;
  }

private:
  QPointer<QWindow> Surface;
  VisualHudPreview::AppearanceLoader Loader;
  bool Applying = false;
};

PlacementAdapter *EnsureAdapter(QWindow *Window) {
  if (!Window)
    return nullptr;
  for (QObject *Child : Window->children())
    if (auto *Adapter = dynamic_cast<PlacementAdapter *>(Child))
      return Adapter;
  return new PlacementAdapter(Window);
}

class PlacementDiscovery final : public QObject {
public:
  using QObject::QObject;
protected:
  bool eventFilter(QObject *Object, QEvent *Event) override {
    if (Event->type() != QEvent::Show && Event->type() != QEvent::Move &&
        Event->type() != QEvent::Resize)
      return false;
    if (Object->objectName() != QLatin1String("VisualModuleListOverlay") &&
        Object->objectName() != QLatin1String("DynamicIslandOverlay") &&
        !Object->objectName().startsWith(QLatin1String("VisualOverlay_")))
      return false;
    if (auto *Window = qobject_cast<QWindow *>(Object))
      EnsureAdapter(Window)->Apply();
    return false;
  }
};

void InstallDiscovery() {
  if (QCoreApplication *Application = QCoreApplication::instance()) {
    auto *Discovery = new PlacementDiscovery(Application);
    Application->installEventFilter(Discovery);
  }
}
Q_COREAPP_STARTUP_FUNCTION(InstallDiscovery)

QStringList PlacementKeys(bool IsIsland, bool IsList) {
  QStringList Keys{QStringLiteral("Anchor"), QStringLiteral("OffsetX"),
                   QStringLiteral("OffsetY"), QStringLiteral("Screen")};
  if (IsIsland) {
    Keys.removeFirst();
    Keys.append(QStringLiteral("Alignment"));
    Keys.append(QStringLiteral("Margin"));
  } else if (IsList) {
    Keys.append(QStringLiteral("Margin"));
  }
  return Keys;
}

int NearestAnchor(const QRect &Bounds, const QRect &Card) {
  int Best = 4;
  qint64 Distance = std::numeric_limits<qint64>::max();
  for (int Anchor = 0; Anchor != 9; ++Anchor) {
    const QPoint Delta = Card.topLeft() - AnchorOrigin(Bounds, Card.size(), Anchor);
    const qint64 Current = qint64(Delta.x()) * Delta.x() + qint64(Delta.y()) * Delta.y();
    if (Current < Distance) {
      Distance = Current;
      Best = Anchor;
    }
  }
  return Best;
}

} // namespace

VisualHudPreview::VisualHudPreview(DynamicIsland &IslandValue,
    VisualModuleList *ListValue, VisualModuleRegistry *Registry,
    AppearanceLoader Load, AppearanceSaver Save, QWidget *Owner)
    : QWidget(Owner, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint),
      Island(&IslandValue), ModuleList(ListValue), Modules(Registry),
      LoadAppearance(std::move(Load)), SaveAppearance(std::move(Save)) {
  setObjectName(QStringLiteral("VisualHudPreview"));
  setAttribute(Qt::WA_DeleteOnClose);
  setAttribute(Qt::WA_TranslucentBackground);
  setFocusPolicy(Qt::StrongFocus);
  setMouseTracking(true);
  setWindowTitle(TranslateText("Visual.HudPreview.Title"));
  setAccessibleName(windowTitle());

  Toolbar = new QWidget(this);
  Toolbar->setObjectName(QStringLiteral("HudToolbar"));
  Toolbar->setStyleSheet(QStringLiteral(
      "#HudToolbar { background: rgba(15,24,38,245); border: 1px solid #304658; border-radius: 12px; }"
      "#HudToolbar QLabel, #HudToolbar QCheckBox { color: #d9e9f2; background: transparent; border: none; }"
      "#HudToolbar QPushButton { background: #21384a; color: #e2f3fc; border: 1px solid #3a566b; border-radius: 6px; padding: 7px 12px; }"
      "#HudToolbar QPushButton:hover { background: #30536b; }"
      "#HudToolbar #HudSave { background: #137e96; border-color: #55d5e4; }"));
  auto *Box = new QVBoxLayout(Toolbar);
  Box->setContentsMargins(16, 10, 16, 10);
  Box->setSpacing(7);
  ScreenLabel = new QLabel(Toolbar);
  ScreenLabel->setWordWrap(true);
  Box->addWidget(ScreenLabel);
  auto *Buttons = new QHBoxLayout;
  Buttons->setSpacing(8);
  SnapEnabled = new QCheckBox(Toolbar);
  SnapEnabled->setObjectName(QStringLiteral("HudSnap"));
  SnapEnabled->setProperty("FluentCompatibilityStyled", true);
  SnapEnabled->setChecked(true);
  SetLocalizedText(SnapEnabled, "Visual.HudPreview.Snap");
  SnapEnabled->setStyleSheet(QStringLiteral(
      "QCheckBox { color: #d9e9f2; background: transparent; spacing: 6px; }"
      "QCheckBox::indicator { width: 15px; height: 15px; border: 1px solid #5a8297; border-radius: 3px; background: #152b3a; }"
      "QCheckBox::indicator:checked { background: #46bacf; border: 1px solid #98efff; }"));
  Buttons->addWidget(SnapEnabled);
  ModuleSelector = new QComboBox(Toolbar);
  ModuleSelector->setObjectName(QStringLiteral("HudModuleSelector"));
  ModuleSelector->setProperty("FluentCompatibilityStyled", true);
  ModuleSelector->setAccessibleName(TranslateText("Visual.HudPreview.Selection").arg(QString()));
  ModuleSelector->setMinimumWidth(120);
  ModuleSelector->setMaximumWidth(190);
  ModuleSelector->setStyleSheet(QStringLiteral(
      "QComboBox { background: #152b3a; color: #d9e9f2; border: 1px solid #3a566b; border-radius: 5px; padding: 5px; }"
      "QComboBox QAbstractItemView { background: #152b3a; color: #d9e9f2; selection-background-color: #137e96; }"));
  Buttons->addWidget(ModuleSelector);
  connect(ModuleSelector, &QComboBox::currentIndexChanged, this, [this](int Index) {
    if (Index < 0 || Index >= Cards.size())
      return;
    FinishDrag();
    Selected = Index;
    ArrangeToolbar();
    setFocus(Qt::OtherFocusReason);
    update();
  });
  Buttons->addStretch();
  const auto AddButton = [&](const char *Name, const char *Text, auto Handler) {
    auto *Button = new QPushButton(Toolbar);
    Button->setObjectName(QLatin1String(Name));
    Button->setProperty("FluentCompatibilityStyled", true);
    SetLocalizedText(Button, QLatin1String(Text));
    Button->setStyleSheet(QStringLiteral(
        "QPushButton { background: #21384a; color: #e2f3fc; border: 1px solid #3a566b; border-radius: 6px; padding: 7px 10px; }"
        "QPushButton:hover { background: #30536b; }"
        "QPushButton#HudSave { background: #137e96; border-color: #55d5e4; }"));
    Buttons->addWidget(Button);
    connect(Button, &QPushButton::clicked, this, Handler);
  };
  AddButton("HudReset", "Visual.HudPreview.Reset", [this] { ResetLayout(); });
  AddButton("HudCancel", "Visual.HudPreview.Cancel", [this] { CancelAndClose(); });
  AddButton("HudSave", "Visual.HudPreview.Save", [this] { SaveAndClose(); });
  Box->addLayout(Buttons);
  auto *Hint = new QLabel(TranslateText("Visual.HudPreview.Instructions"), Toolbar);
  Hint->setText(Hint->text() + QStringLiteral("  ·  ") +
                TranslateText("Visual.HudPreview.SnapHint"));
  Hint->setWordWrap(true);
  Box->addWidget(Hint);
  connect(SnapEnabled, &QCheckBox::toggled, this, [this] {
    VerticalGuides.clear();
    HorizontalGuides.clear();
    PublishGeometry();
    update();
  });
  const auto Shortcut = [&](int Key, auto Handler) {
    auto *Action = new QShortcut(QKeySequence(Key), this);
    connect(Action, &QShortcut::activated, this, Handler);
  };
  Shortcut(Qt::Key_Return, [this] { SaveAndClose(); });
  Shortcut(Qt::Key_Enter, [this] { SaveAndClose(); });
  Shortcut(Qt::Key_Escape, [this] { CancelAndClose(); });
  Shortcut(Qt::Key_S, [this] { SnapEnabled->toggle(); });
  FrameTimer.setInterval(33);
  FrameTimer.setTimerType(Qt::PreciseTimer);
  connect(&FrameTimer, &QTimer::timeout, this, [this] {
    if (!HasPremiumAccess()) {
      CancelAndClose();
      return;
    }
    RefreshFrames();
  });
}

VisualHudPreview::~VisualHudPreview() {
  // 父级拆卸可以删除工具窗口而不发送 closeEvent。
  if (Initialized && !Finished)
    Restore();
}

void VisualHudPreview::InstallPlacementSupport(DynamicIsland &IslandValue,
    VisualModuleList *ListValue, VisualModuleRegistry *Registry,
    AppearanceLoader Load) {
  EnsureAdapter(&IslandValue)->SetLoader(Load);
  if (auto *Adapter = EnsureAdapter(ListValue))
    Adapter->SetLoader(std::move(Load));
  if (Registry)
    for (auto *Module : Registry->Modules())
      EnsureAdapter(Module)->Apply();
}

void VisualHudPreview::Present() {
  if (!HasPremiumAccess() || Finished)
    return;
  if (!Initialized) {
    Display = PreviewScreen(parentWidget());
    if (!Display)
      Display = QGuiApplication::primaryScreen();
    if (!Display || Display->availableGeometry().isEmpty())
      return;
    Available = Display->availableGeometry();
    winId();
    windowHandle()->setScreen(Display);
    setGeometry(Available);
    BuildCards();
    Initialized = true;
    ScreenConnection = connect(Display, &QScreen::availableGeometryChanged,
                               this, [this] { UpdateBounds(); });
    connect(qGuiApp, &QGuiApplication::screenRemoved, this, [this](QScreen *Removed) {
      if (Removed == Display)
        CancelAndClose();
    });
    InstallPlacementSupport(*Island, ModuleList, Modules, LoadAppearance);
  }
  ArrangeToolbar();
  show();
  raise();
  activateWindow();
  setFocus(Qt::OtherFocusReason);
  FrameTimer.start();
}

QJsonObject VisualHudPreview::Read(const Card &Item) const {
  if (Item.Type == Kind::Module)
    return Item.Module ? Item.Module->Appearance() : Item.Values;
  return LoadAppearance ? LoadAppearance(Item.Id) : DefaultLoad(Item.Id);
}

void VisualHudPreview::Write(Card &Item, const QJsonObject &Values) {
  Item.Values = Values;
  if (Item.Type == Kind::Module) {
    if (Item.Module && Modules) {
      Modules->SaveAppearance(Item.Id, Values);
      Item.Module->RefreshRenderer();
      if (Item.Id == KWindowInfo)
        EnsureAdapter(Item.Module)->Apply();
    }
  } else if (SaveAppearance) {
    SaveAppearance(Item.Id, Values);
    if (Item.Type == Kind::List && ModuleList)
      EnsureAdapter(ModuleList)->Apply();
  }
}

void VisualHudPreview::BuildCards() {
  const auto Add = [&](Kind Type, const QString &Id, const QString &Title,
                       VisualOverlayModule *Module = nullptr) {
    Card Item;
    Item.Type = Type;
    Item.Id = Id;
    Item.Title = TranslateText(Title);
    Item.Module = Module;
    Item.Values = Read(Item);
    Item.Original = Item.Values;
    QWindow *Surface = Type == Kind::Island ? static_cast<QWindow *>(Island.data())
        : Type == Kind::List ? static_cast<QWindow *>(ModuleList.data()) : Module;
    if (Surface) {
      Item.OriginalScreen = Surface->screen();
      Surface->setProperty("HudEditingScreen", Display->name());
      Surface->setScreen(Display);
    }
    Item.Geometry.setSize(CardSize(Item));
    Item.Geometry.moveTopLeft(ResolvePosition(Item));
    Item.Geometry = Clamp(Item.Geometry);
    Cards.append(std::move(Item));
  };
  if (Island) {
    Add(Kind::Island, KIsland, QStringLiteral("Dynamic Island"));
    Island->RefreshRenderer();
  }
  if (ModuleList) {
    Add(Kind::List, KList, QStringLiteral("Module List"));
    ModuleList->RefreshRenderer();
  }
  if (Modules)
    for (auto *Module : Modules->Modules()) {
      if (!Module)
        continue;
      if (Module->Id() == QLatin1String("window-esp")) {
        HasFullscreenLayer = true;
        continue;
      }
      if (Module->AutoPlace() || Module->Id() == KWindowInfo) {
        Add(Kind::Module, Module->Id(), Module->Title(), Module);
        Module->RefreshRenderer();
      }
    }
  RefreshFrames();
  {
    const QSignalBlocker Blocker(ModuleSelector);
    for (const Card &Item : Cards)
      ModuleSelector->addItem(Item.Title);
    ModuleSelector->setCurrentIndex(-1);
  }
  PublishGeometry();
}

QSize VisualHudPreview::CardSize(const Card &Item) const {
  QSize Size;
  if (Item.Type == Kind::Island && Island) {
    Size = Island->DesignSize(Available);
  } else if (Item.Type == Kind::List && ModuleList) {
    if (!ModuleList->CurrentFrame().isNull()) {
      Size = ModuleList->size();
    } else {
      const int FontSize = BoundedInt(Item.Values, "FontSize", 30, 14, 42);
      QFont Face = font();
      Face.setPixelSize(FontSize);
      const QFontMetrics Metrics(Face);
      int Width = Metrics.horizontalAdvance(TranslateText("Dynamic Island"));
      for (const auto &Entry : ModuleList->ActiveEntries())
        Width = std::max(Width, Metrics.horizontalAdvance(Entry.Name + "  " + Entry.Tag));
      const int Rows = std::clamp(int(ModuleList->ActiveEntries().size()), 1, 24);
      const int RowHeight = int(std::ceil(FontSize * 1.38));
      Size = QSize(Width + 32, RowHeight * Rows + (Rows - 1) * 3 + 12);
    }
  } else if (Item.Module) {
    Size = Item.Module->DesignSize(Item.Values);
    if (Item.Id == KWindowInfo && Size.width() < 2)
      Size = QSize(320, 146);
  }
  return Size.expandedTo(QSize(1, 1)).boundedTo(Available.size());
}

QPoint VisualHudPreview::ResolvePosition(const Card &Item) const {
  const QRect Bounds(QPoint(), Available.size());
  const QSize Size = Item.Geometry.size();
  if (Item.Type == Kind::Island) {
    const int FreeX = std::max(0, Bounds.width() - Size.width());
    const int FreeY = std::max(0, Bounds.height() - Size.height());
    const int Alignment = BoundedInt(Item.Values, "Alignment", 1, 0, 2);
    const QPoint Base(Alignment == 0 ? std::min(16, FreeX)
                      : Alignment == 2 ? std::max(0, FreeX - 16) : FreeX / 2,
                      std::min(BoundedInt(Item.Values, "Margin", 8, 0, 160), FreeY));
    return OffsetPosition(Base, Item.Values, Bounds, Size);
  }
  if (Item.Type == Kind::List)
    return OffsetPosition(ListOrigin(Bounds, Size, Item.Values, Display),
                          EffectiveListPlacement(Item.Values), Bounds, Size);
  const int DefaultAnchor = Item.Id == KWindowInfo ? 5 : 4;
  return OffsetPosition(AnchorOrigin(Bounds, Size,
      BoundedInt(Item.Values, "Anchor", DefaultAnchor, 0, 8)),
      Item.Values, Bounds, Size);
}

void VisualHudPreview::RefreshFrames() {
  bool Changed = false;
  for (int Index = 0; Index < Cards.size(); ++Index) {
    Card &Item = Cards[Index];
    const QImage Next = Item.Type == Kind::Island && Island ? Island->CurrentFrame()
        : Item.Type == Kind::List && ModuleList ? ModuleList->CurrentFrame()
        : Item.Module ? Item.Module->CurrentFrame() : QImage();
    if (!Next.isNull() && Next.cacheKey() != Item.Frame.cacheKey()) {
      Item.Frame = Next;
      Changed = true;
    }
    if (Index != Dragging && !Item.Pending) {
      const QSize Size = CardSize(Item);
      if (Size != Item.Geometry.size()) {
        Item.Geometry.setSize(Size);
        Item.Geometry.moveTopLeft(ResolvePosition(Item));
        Item.Geometry = Clamp(Item.Geometry);
        Changed = true;
      }
    }
  }
  if (Changed) {
    PublishGeometry();
    update();
  }
}

void VisualHudPreview::UpdateBounds() {
  if (!Display || Finished)
    return;
  FinishDrag();
  Available = Display->availableGeometry();
  if (Available.isEmpty()) {
    CancelAndClose();
    return;
  }
  setGeometry(Available);
  for (Card &Item : Cards) {
    Item.Geometry.setSize(CardSize(Item));
    Item.Geometry.moveTopLeft(ResolvePosition(Item));
    Item.Geometry = Clamp(Item.Geometry);
  }
  ArrangeToolbar();
  PublishGeometry();
  update();
}

void VisualHudPreview::ArrangeToolbar() {
  const QString Layer = HasFullscreenLayer
      ? QStringLiteral("  ·  ") + TranslateText("Visual.HudPreview.FullscreenLayer") : QString();
  ScreenLabel->setText(windowTitle() + QStringLiteral("  ·  ") +
      (Display ? Display->name() : QString()) +
      QStringLiteral("  %1 × %2").arg(width()).arg(height()) + Layer);
  const int Width = std::max(1, std::min(width() - 24, 1080));
  Toolbar->setFixedWidth(Width);
  Toolbar->adjustSize();
  const int X = (width() - Width) / 2;
  int Y = std::max(0, height() - Toolbar->height() - 16);
  if (Selected >= 0 && Cards[Selected].Geometry.intersects(QRect(X, Y, Width, Toolbar->height())))
    Y = 16;
  Toolbar->move(X, Y);
  Toolbar->raise();
}

void VisualHudPreview::PublishGeometry() {
  {
    const QSignalBlocker Blocker(ModuleSelector);
    ModuleSelector->setCurrentIndex(Selected);
  }
  QVariantList Items;
  for (const Card &Item : Cards)
    Items.append(QVariantMap{{"id", Item.Id}, {"geometry", Item.Geometry}});
  setProperty("HudCards", Items);
  setProperty("HudSnapLines", VerticalGuides.size() + HorizontalGuides.size());
}

QRect VisualHudPreview::Clamp(const QRect &Geometry) const {
  return QRect(ClampPosition(Geometry.topLeft(), QRect(QPoint(), Available.size()),
                             Geometry.size()), Geometry.size());
}

QRect VisualHudPreview::Snap(const QRect &Geometry) {
  VerticalGuides.clear();
  HorizontalGuides.clear();
  QRect Result = Clamp(Geometry);
  if (!SnapEnabled->isChecked() || QApplication::keyboardModifiers().testFlag(Qt::AltModifier))
    return Result;
  QVector<qreal> XTargets{0.0, width() / 2.0, double(width())};
  QVector<qreal> YTargets{0.0, height() / 2.0, double(height())};
  for (int Index = 0; Index < Cards.size(); ++Index) {
    if (Index == Selected)
      continue;
    const QRect &Other = Cards[Index].Geometry;
    XTargets << double(Other.x()) << Other.x() + Other.width() / 2.0
             << double(Other.x() + Other.width());
    YTargets << double(Other.y()) << Other.y() + Other.height() / 2.0
             << double(Other.y() + Other.height());
  }
  const auto FindDelta = [](int Start, int Size, const QVector<qreal> &Targets,
                            int &Guide) {
    qreal Best = KSnapDistance + 1;
    qreal Delta = 0;
    for (const qreal Edge : {qreal(Start), Start + Size / 2.0, qreal(Start + Size)})
      for (qreal Target : Targets) {
        const qreal Distance = std::abs(Target - Edge);
        if (Distance <= KSnapDistance && Distance < Best) {
          Best = Distance;
          Delta = Target - Edge;
          Guide = qRound(Target);
        }
      }
    return qRound(Delta);
  };
  int XGuide = -1, YGuide = -1;
  const int DeltaX = FindDelta(Result.x(), Result.width(), XTargets, XGuide);
  const int DeltaY = FindDelta(Result.y(), Result.height(), YTargets, YGuide);
  const QPoint Before = Result.topLeft();
  Result.translate(DeltaX, DeltaY);
  Result = Clamp(Result);
  if (XGuide >= 0 && Result.x() == Before.x() + DeltaX)
    VerticalGuides.append(XGuide);
  if (YGuide >= 0 && Result.y() == Before.y() + DeltaY)
    HorizontalGuides.append(YGuide);
  return Result;
}

void VisualHudPreview::DragTo(const QPoint &Position) {
  if (Dragging < 0 || !HasPremiumAccess())
    return;
  Card &Item = Cards[Dragging];
  if (!Item.Pending && Position - GrabOffset == Item.Geometry.topLeft())
    return;
  const QRect Next = Snap(QRect(Position - GrabOffset, Item.Geometry.size()));
  if (Next != Item.Geometry) {
    Item.Geometry = Next;
    Item.Pending = true;
  }
  PublishGeometry();
  update();
}

void VisualHudPreview::Commit(Card &Item) {
  if (!Item.Pending || !HasPremiumAccess())
    return;
  QJsonObject Values = Read(Item);
  Item.Geometry.setSize(CardSize(Item));
  Item.Geometry = Clamp(Item.Geometry);
  if (Display)
    Values.insert("Screen", Display->name());
  const QRect Bounds(QPoint(), Available.size());
  QPoint Base;
  if (Item.Type == Kind::Island) {
    const int FreeX = std::max(0, width() - Item.Geometry.width());
    const int Alignment = BoundedInt(Values, "Alignment", 1, 0, 2);
    Base = QPoint(Alignment == 0 ? std::min(16, FreeX)
                   : Alignment == 2 ? std::max(0, FreeX - 16) : FreeX / 2,
                   std::min(BoundedInt(Values, "Margin", 8, 0, 160),
                            std::max(0, height() - Item.Geometry.height())));
  } else if (Item.Type == Kind::List) {
    Values.insert("Anchor", NearestAnchor(Bounds, Item.Geometry));
    Base = AnchorOrigin(Bounds, Item.Geometry.size(), Values.value("Anchor").toInt(2));
  } else {
    // 标准化到最近的网格单元甚至可以保持 8K 桌面偏移
    // 范围。
    const int Anchor = NearestAnchor(Bounds, Item.Geometry);
    Values.insert("Anchor", Anchor);
    Base = AnchorOrigin(Bounds, Item.Geometry.size(), Anchor);
  }
  const QPoint Offset = Item.Geometry.topLeft() - Base;
  Values.insert("OffsetX", Offset.x());
  Values.insert("OffsetY", Offset.y());
  Write(Item, Values);
  Item.Pending = false;
  Item.Touched = true;
}

void VisualHudPreview::FinishDrag() {
  if (Dragging < 0)
    return;
  const int Index = Dragging;
  const bool Moved = Cards[Index].Pending;
  Dragging = -1;
  if (QWidget::mouseGrabber() == this)
    releaseMouse();
  unsetCursor();
  Commit(Cards[Index]);
  // 移动岛屿可以更改旧的右上角列表保留。保留
  // 将列表卡保留在其显示位置，而不是让它稍后跳转。
  if (Moved && Cards[Index].Type == Kind::Island)
    KeepListPosition();
  VerticalGuides.clear();
  HorizontalGuides.clear();
  ArrangeToolbar();
  PublishGeometry();
  update();
}

void VisualHudPreview::KeepListPosition() {
  for (Card &Item : Cards)
    if (Item.Type == Kind::List &&
        !Item.Values.contains("Anchor") && !Item.Values.contains("OffsetX") &&
        !Item.Values.contains("OffsetY")) {
      Item.Pending = true;
      Commit(Item);
    }
}

void VisualHudPreview::ResetLayout() {
  if (!HasPremiumAccess())
    return;
  FinishDrag();
  for (Card &Item : Cards) {
    QJsonObject Values = Read(Item);
    for (const QString &Key : PlacementKeys(Item.Type == Kind::Island, Item.Type == Kind::List))
      Values.remove(Key);
    if (Item.Type == Kind::Island) {
      Values.insert("Alignment", 1);
      Values.insert("Margin", 8);
      Values.insert("OffsetX", 0);
      Values.insert("OffsetY", 0);
    } else if (Item.Type == Kind::List) {
      Values.insert("Anchor", 2);
      Values.insert("Margin", 24);
      Values.insert("OffsetX", -24);
      Values.insert("OffsetY", 24);
    } else if (Item.Module) {
      const auto Defaults = Item.Module->DefaultAppearance();
      for (const QString &Key : PlacementKeys(false, false))
        if (Defaults.contains(Key))
          Values.insert(Key, Defaults.value(Key));
    }
    if (Display)
      Values.insert("Screen", Display->name());
    Write(Item, Values);
    Item.Touched = true;
    Item.Pending = false;
    Item.Geometry.setSize(CardSize(Item));
    Item.Geometry.moveTopLeft(ResolvePosition(Item));
    Item.Geometry = Clamp(Item.Geometry);
  }
  Selected = -1;
  ArrangeToolbar();
  PublishGeometry();
  update();
}

void VisualHudPreview::Restore() {
  Dragging = -1;
  if (QWidget::mouseGrabber() == this)
    releaseMouse();
  for (Card &Item : Cards) {
    if (Item.Touched) {
      QJsonObject Values = Read(Item);
      for (const QString &Key : PlacementKeys(Item.Type == Kind::Island, Item.Type == Kind::List)) {
        Values.remove(Key);
        if (Item.Original.contains(Key))
          Values.insert(Key, Item.Original.value(Key));
      }
      Write(Item, Values);
    }
  }
  ReleaseScreens(true);
}

void VisualHudPreview::ReleaseScreens(bool Cancelled) {
  for (Card &Item : Cards) {
    QWindow *Surface = Item.Type == Kind::Island ? static_cast<QWindow *>(Island.data())
        : Item.Type == Kind::List ? static_cast<QWindow *>(ModuleList.data()) : Item.Module.data();
    if (!Surface)
      continue;
    Surface->setProperty("HudEditingScreen", QVariant());
    if ((Cancelled || !Item.Touched) && Item.OriginalScreen)
      Surface->setScreen(Item.OriginalScreen);
    if (Item.Type == Kind::Island && Island)
      Island->RefreshRenderer();
    else if (Item.Type == Kind::List && ModuleList)
      ModuleList->RefreshRenderer();
    else if (Item.Module)
      Item.Module->RefreshRenderer();
  }
}

void VisualHudPreview::SaveAndClose() {
  if (!HasPremiumAccess()) {
    CancelAndClose();
    return;
  }
  FinishDrag();
  for (Card &Item : Cards)
    Commit(Item);
  ReleaseScreens(false);
  Finished = true;
  FrameTimer.stop();
  close();
}

void VisualHudPreview::CancelAndClose() {
  if (!Finished) {
    Restore();
    Finished = true;
  }
  FrameTimer.stop();
  close();
}

void VisualHudPreview::closeEvent(QCloseEvent *Event) {
  if (!Finished) {
    Restore();
    Finished = true;
  }
  FrameTimer.stop();
  QWidget::closeEvent(Event);
}

void VisualHudPreview::mousePressEvent(QMouseEvent *Event) {
  if (Event->button() != Qt::LeftButton || !HasPremiumAccess())
    return;
  const QPoint Position = Event->position().toPoint();
  int Hit = Selected >= 0 && Cards[Selected].Geometry.contains(Position) ? Selected : -1;
  for (int Index = int(Cards.size()) - 1; Hit < 0 && Index >= 0; --Index)
    if (Cards[Index].Geometry.contains(Position))
      Hit = Index;
  Selected = Hit;
  {
    const QSignalBlocker Blocker(ModuleSelector);
    ModuleSelector->setCurrentIndex(Selected);
  }
  if (Hit >= 0) {
    Dragging = Hit;
    GrabOffset = Position - Cards[Hit].Geometry.topLeft();
    setCursor(Qt::ClosedHandCursor);
    setFocus(Qt::MouseFocusReason);
    grabMouse();
  }
  ArrangeToolbar();
  update();
  Event->accept();
}

void VisualHudPreview::mouseMoveEvent(QMouseEvent *Event) {
  if (Dragging >= 0) {
    DragTo(Event->position().toPoint());
  } else {
    const bool Hover = std::any_of(Cards.cbegin(), Cards.cend(), [&](const Card &Item) {
      return Item.Geometry.contains(Event->position().toPoint());
    });
    setCursor(Hover ? Qt::OpenHandCursor : Qt::ArrowCursor);
  }
  Event->accept();
}

void VisualHudPreview::mouseReleaseEvent(QMouseEvent *Event) {
  if (Event->button() == Qt::LeftButton && Dragging >= 0) {
    DragTo(Event->position().toPoint());
    FinishDrag();
    Event->accept();
  }
}

void VisualHudPreview::keyPressEvent(QKeyEvent *Event) {
  if (Event->key() == Qt::Key_Escape) { CancelAndClose(); return; }
  if (Event->key() == Qt::Key_Return || Event->key() == Qt::Key_Enter) { SaveAndClose(); return; }
  if (Selected >= 0 && Dragging < 0 && HasPremiumAccess()) {
    const int Step = Event->modifiers().testFlag(Qt::ShiftModifier) ? 10 : 1;
    QPoint Delta;
    switch (Event->key()) {
    case Qt::Key_Left: Delta.setX(-Step); break;
    case Qt::Key_Right: Delta.setX(Step); break;
    case Qt::Key_Up: Delta.setY(-Step); break;
    case Qt::Key_Down: Delta.setY(Step); break;
    default: QWidget::keyPressEvent(Event); return;
    }
    Card &Item = Cards[Selected];
    Item.Geometry = Clamp(Item.Geometry.translated(Delta));
    Item.Pending = true;
    Commit(Item);
    if (Item.Type == Kind::Island)
      KeepListPosition();
    PublishGeometry();
    update();
    Event->accept();
    return;
  }
  QWidget::keyPressEvent(Event);
}

void VisualHudPreview::paintEvent(QPaintEvent *) {
  QPainter Painter(this);
  Painter.setRenderHint(QPainter::Antialiasing);
  Painter.fillRect(rect(), QColor(5, 11, 21, 207));
  for (int X = 0; X < width(); X += KGridSpacing) {
    Painter.setPen(QColor(98, 158, 190, X % 128 == 0 ? 31 : 15));
    Painter.drawLine(X, 0, X, height());
  }
  for (int Y = 0; Y < height(); Y += KGridSpacing) {
    Painter.setPen(QColor(98, 158, 190, Y % 128 == 0 ? 31 : 15));
    Painter.drawLine(0, Y, width(), Y);
  }
  if (HasFullscreenLayer) {
    Painter.setPen(QPen(QColor(85, 177, 210, 110), 1, Qt::DashLine));
    Painter.drawRect(rect().adjusted(5, 5, -6, -6));
  }
  const auto DrawCard = [&](int Index) {
    const Card &Item = Cards[Index];
    const QRectF Bounds(Item.Geometry);
    const bool Active = Index == Selected;
    Painter.setPen(QPen(Active ? QColor(91, 231, 245) : QColor(103, 149, 174, 210), Active ? 2 : 1));
    Painter.setBrush(QColor(13, 29, 44, Item.Frame.isNull() ? 220 : 135));
    Painter.drawRoundedRect(Bounds.adjusted(.5, .5, -.5, -.5), 7, 7);
    if (!Item.Frame.isNull()) {
      Painter.drawImage(Bounds, Item.Frame);
    } else {
      Painter.setPen(QColor(141, 176, 196));
      const QString Placeholder = Item.Id == KWindowInfo
          ? TranslateText("Visual.HudPreview.WindowInfoHint") : TranslateText("Visual.HudPreview.NoFrame");
      Painter.drawText(Bounds.adjusted(12, 25, -12, -8), Qt::AlignCenter | Qt::TextWordWrap, Placeholder);
    }
    QFont CaptionFont = font();
    CaptionFont.setPixelSize(12);
    CaptionFont.setWeight(Active ? QFont::DemiBold : QFont::Normal);
    Painter.setFont(CaptionFont);
    const QString Caption = Item.Title + QStringLiteral("  ·  ") +
        TranslateText("Visual.HudPreview.Size").arg(Item.Geometry.width()).arg(Item.Geometry.height()) +
        QStringLiteral("  ·  ") + TranslateText("Visual.HudPreview.Position")
            .arg(Item.Geometry.x()).arg(Item.Geometry.y());
    const int CaptionWidth = std::min(width() - 8, Painter.fontMetrics().horizontalAdvance(Caption) + 18);
    const int CaptionX = std::clamp(Item.Geometry.x(), 4, std::max(4, width() - CaptionWidth - 4));
    const int CaptionY = Item.Geometry.y() >= 28 ? Item.Geometry.y() - 25
                                                : std::min(height() - 23, Item.Geometry.y() + Item.Geometry.height() + 3);
    const QRect CaptionRect(CaptionX, CaptionY, CaptionWidth, 22);
    Painter.setPen(Qt::NoPen);
    Painter.setBrush(QColor(10, 24, 36, 235));
    Painter.drawRoundedRect(CaptionRect, 4, 4);
    Painter.setPen(Active ? QColor(126, 241, 251) : QColor(204, 223, 235));
    Painter.drawText(CaptionRect.adjusted(8, 0, -6, 0), Qt::AlignVCenter,
                     Painter.fontMetrics().elidedText(Caption, Qt::ElideRight, CaptionWidth - 14));
  };
  for (int Index = 0; Index < Cards.size(); ++Index)
    if (Index != Selected)
      DrawCard(Index);
  if (Selected >= 0)
    DrawCard(Selected);
  Painter.setPen(QPen(QColor(80, 233, 248, 235), 1, Qt::DashLine));
  for (int X : VerticalGuides)
    Painter.drawLine(X, 0, X, height());
  for (int Y : HorizontalGuides)
    Painter.drawLine(0, Y, width(), Y);
}

} // namespace AegisNT
