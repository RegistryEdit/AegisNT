#include <QAbstractButton>
#include <QColor>
#include <QDialog>
#include <QLabel>
#include <QPainter>
#include <QPixmap>
#include <QScreen>
#include <QFluent/Navigation/Pivot.h>
#include "../Common/Widgets/VisualHudPreview.h"

namespace {

void SetVisualContainerTransparent(QWidget *Container) {
  if (!Container)
    return;
  Container->setProperty("VisualTransparentContainer", true);
  Container->setAutoFillBackground(false);
  Container->setAttribute(Qt::WA_OpaquePaintEvent, false);
}

void ConfigureVisualScrollArea(ScrollArea *Scroll, QWidget *Content) {
  Scroll->setWidgetResizable(true);
  Scroll->setFrameShape(QFrame::NoFrame);
  Scroll->setWidget(Content);
  // ZZKEEP0003640000ZZ::setWidget() enables autoFillBackground on its content.
  // Apply transparency after attaching it so the page backdrop stays visible.
  SetVisualContainerTransparent(Scroll);
  SetVisualContainerTransparent(Scroll->viewport());
  SetVisualContainerTransparent(Content);
  InstallFluentScrollBar(Scroll, Qt::Vertical);
}

// The ZZKEEP0003660000ZZ editor writes complete appearance objects. Keep the settings panel
// in sync without emitting control signals that would overwrite that object.
void SyncVisualPlacementControls(QWidget *Page, const QString &Prefix,
                                 const QJsonObject &Values) {
  const bool IsModuleList = Prefix == QLatin1String("VisualModuleList");
  const auto ListOptions = AegisNT::VisualModuleListOptions::FromJson(Values);
  for (const char *Key : {"Anchor", "Alignment"}) {
    if (auto *Control = Page->findChild<ComboBox *>(Prefix + QLatin1String(Key))) {
      const QSignalBlocker Blocker(Control);
      const int Default = QLatin1String(Key) == QLatin1String("Alignment") ? 1
          : IsModuleList ? 2 : 4;
      Control->setCurrentIndex(Values.value(QLatin1String(Key)).toInt(Default));
    }
  }
  for (const char *Key : {"OffsetX", "OffsetY", "Margin"}) {
    if (!Values.contains(QLatin1String(Key)) &&
        QLatin1String(Key) == QLatin1String("Margin"))
      continue;
    const QString Name = Prefix + QLatin1String(Key);
    int Default = 0;
    if (IsModuleList) {
      if (QLatin1String(Key) == QLatin1String("OffsetX"))
        Default = ListOptions.HasPlacement ? ListOptions.OffsetX : -ListOptions.Margin;
      else if (QLatin1String(Key) == QLatin1String("OffsetY"))
        Default = ListOptions.HasPlacement ? ListOptions.OffsetY : ListOptions.Margin;
    }
    const int Number = Values.value(QLatin1String(Key)).toInt(Default);
    if (auto *Control = Page->findChild<QSlider *>(Name)) {
      const QSignalBlocker Blocker(Control);
      Control->setValue(Number);
      Control->setToolTip(QString::number(Number));
      if (auto *Value = Page->findChild<QLabel *>(Name + "Value"))
        Value->setText(QString::number(Number) + " px");
    }
  }
}

// Keep module settings out of the overview and size every dialog against
// the visible host window, never against the scroll area's full document.
class VisualSettingsPanel final : public QDialog {
public:
  VisualSettingsPanel(QWidget *Owner, const QString &Title) : QDialog(Owner) {
    setWindowModality(Qt::WindowModal);
    setProperty("VisualSettingsPanel", true);
    setProperty("LanguageOriginal_windowTitle", Title);
    setWindowTitle(TranslateText(Title));
    auto *Root = new QVBoxLayout(this);
    Root->setSpacing(0);
    Root->addWidget(CreateDialogTitleBar(this, Title));
    auto *Body = new QVBoxLayout;
    Body->setContentsMargins(24, 12, 24, 20);
    Body->setSpacing(12);
    Root->addLayout(Body, 1);
    Body->addWidget(MakeLabel(Title, 20, KTextPrimary, QFont::DemiBold));
    auto *Hint = MakeLabel("Visual.SettingsHint", 11, KTextMuted);
    Hint->setWordWrap(true);
    Body->addWidget(Hint);
    Navigation = new Pivot(this);
    Navigation->setObjectName("VisualSettingsNavigation");
    Body->addWidget(Navigation);
    Pages = new QStackedWidget(this);
    Pages->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Ignored);
    SetVisualContainerTransparent(Pages);
    Body->addWidget(Pages, 1);
    auto *Close = MakeButton("Close", true);
    Close->setMinimumWidth(96);
    Close->setAutoDefault(false);
    Body->addWidget(Close, 0, Qt::AlignRight);
    connect(Close, &QPushButton::clicked, this, &QDialog::accept);
    connect(Navigation, &Pivot::currentItemChanged, this,
        [this](const QString &Route) {
          Pages->setCurrentIndex(Route.toInt());
          if (isVisible())
            FitToContent();
        });
    ApplyDialogTheme(this);
    Root->setContentsMargins(0, 0, 0, 0);
  }

  QVBoxLayout *AddTab(const QString &Title) {
    auto *Content = new QWidget;
    auto *Box = new QVBoxLayout(Content);
    Box->setContentsMargins(12, 10, 12, 10);
    Box->setSpacing(4);
    Box->setAlignment(Qt::AlignTop);
    auto *Scroll = new ScrollArea;
    ConfigureVisualScrollArea(Scroll, Content);
    const int Index = Pages->addWidget(Scroll);
    const QString Route = QString::number(Index);
    Navigation->addItem(Route, TranslateText(Title));
    for (auto *Item : Navigation->findChildren<QAbstractButton *>()) {
      if (Item->property("routeKey").toString() == Route)
        AegisNT::SetLocalizedText(Item, Title);
    }
    Navigation->setItemFontSize(14);
    if (Index == 0)
      Navigation->setCurrentItem(Route);
    return Box;
  }

  void Present() {
    if (isVisible()) {
      raise();
      activateWindow();
      return;
    }
    QWidget *Host = parentWidget()->window();
    const QRect Available = Host->screen()->availableGeometry();
    resize(qMin(680, Available.width() - 40), 420);
    FitToContent();
    open();
  }

private:
  void FitToContent() {
    QWidget *Host = parentWidget()->window();
    const QRect Available = Host->screen()->availableGeometry();
    const QRect Visible = Host->frameGeometry().intersected(Available);
    const QPoint Center = Visible.isEmpty() ? Available.center() : Visible.center();
    auto *Scroll = qobject_cast<QScrollArea *>(Pages->currentWidget());
    const int ContentHeight = Scroll && Scroll->widget()
        ? Scroll->widget()->sizeHint().height() : 200;
    const int MaxHeight = qMax(300, qMin(Available.height() - 48,
                                        Host->height() - 32));
    resize(width(), qBound(360, ContentHeight + 204, qMax(360, MaxHeight)));
    move(qBound(Available.left(), Center.x() - width() / 2,
                qMax(Available.left(), Available.right() - width() + 1)),
         qBound(Available.top(), Center.y() - height() / 2,
                qMax(Available.top(), Available.bottom() - height() + 1)));
  }

  Pivot *Navigation = nullptr;
  QStackedWidget *Pages = nullptr;
};

class VisualColorDialog final : public QDialog {
public:
  VisualColorDialog(const QColor &Color, QWidget *Owner)
      : QDialog(Owner), Selected(Color) {
    setWindowModality(Qt::WindowModal);
    setWindowTitle(TranslateText("Visual.ModuleList.PickColor"));
    auto *Root = new QVBoxLayout(this);
    Root->setSpacing(0);
    Root->addWidget(CreateDialogTitleBar(this, "Visual.ModuleList.PickColor"));
    auto *Body = new QVBoxLayout;
    Body->setContentsMargins(24, 16, 24, 24);
    Body->setSpacing(16);
    Root->addLayout(Body);
    auto *Columns = new QHBoxLayout;
    Columns->setSpacing(24);
    Body->addLayout(Columns);

    auto *Picker = new QVBoxLayout;
    Spectrum = new HuePanel(Color, this);
    Picker->addWidget(Spectrum);
    Picker->addWidget(MakeLabel("Visual.Color.Brightness", 11, KTextMuted));
    Brightness = new BrightnessSlider(Color, this);
    Picker->addWidget(Brightness);
    Columns->addLayout(Picker);

    auto *Fields = new QVBoxLayout;
    Fields->setSpacing(8);
    auto *Swatches = new QHBoxLayout;
    const auto AddSwatch = [&](const char *Label) {
      auto *Column = new QVBoxLayout;
      Column->addWidget(MakeLabel(Label, 11, KTextMuted));
      auto *Swatch = new ColorCard(Color, this, true);
      Swatch->setFixedSize(86, 32);
      Column->addWidget(Swatch);
      Swatches->addLayout(Column);
      return Swatch;
    };
    AddSwatch("Visual.Color.Original");
    Preview = AddSwatch("Visual.Color.New");
    Fields->addLayout(Swatches);
    auto *ChannelGrid = new QGridLayout;
    constexpr const char *Names[]{"Visual.Color.Red", "Visual.Color.Green",
                                  "Visual.Color.Blue", "Visual.Color.Alpha"};
    for (int Index = 0; Index < 4; ++Index) {
      auto *Label = MakeLabel(Names[Index], 11, KTextPrimary);
      auto *Field = new SpinBox(this);
      Field->setRange(0, 255);
      Field->setMinimumWidth(104);
      Field->setAccessibleName(TranslateText(Names[Index]));
      Channels[Index] = Field;
      ChannelGrid->addWidget(Label, Index, 0);
      ChannelGrid->addWidget(Field, Index, 1);
      connect(Field, &QSpinBox::valueChanged, this, [this](int) {
        if (!Updating)
          UpdateColor(QColor(Channels[0]->value(), Channels[1]->value(),
                             Channels[2]->value(), Channels[3]->value()));
      });
    }
    Fields->addLayout(ChannelGrid);
    Hex = new LineEdit(this);
    Hex->setMaxLength(9);
    Hex->setAccessibleName(TranslateText("Visual.ModuleList.HEX"));
    Fields->addWidget(Hex);
    auto *HexHint = MakeLabel("Visual.ModuleList.HEXFormatHint", 10, KTextMuted);
    HexHint->setWordWrap(true);
    Fields->addWidget(HexHint);
    Fields->addStretch();
    Columns->addLayout(Fields);

    auto *Buttons = new QHBoxLayout;
    Buttons->addStretch();
    auto *Cancel = MakeButton("Cancel");
    Apply = MakeButton("Apply", true);
    Cancel->setAutoDefault(false);
    Apply->setDefault(true);
    Cancel->setMinimumWidth(96);
    Apply->setMinimumWidth(96);
    Buttons->addWidget(Cancel);
    Buttons->addWidget(Apply);
    Body->addLayout(Buttons);
    connect(Cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(Apply, &QPushButton::clicked, this, &QDialog::accept);
    connect(Spectrum, &HuePanel::colorChanged, this, [this](const QColor &Color) {
      if (Updating)
        return;
      QColor Next;
      Next.setHsv(Color.hue(), Color.saturation(), Selected.value(), Selected.alpha());
      UpdateColor(Next);
    });
    connect(Brightness, &BrightnessSlider::colorChanged, this,
        [this](const QColor &Color) {
          if (Updating)
            return;
          QColor Next = Color;
          Next.setAlpha(Selected.alpha());
          UpdateColor(Next);
        });
    connect(Hex, &QLineEdit::textEdited, this, [this](const QString &Text) {
      const QColor Parsed(Text);
      Apply->setEnabled(Parsed.isValid());
      if (Parsed.isValid())
        UpdateColor(Parsed, false);
    });
    UpdateColor(Color);
    ApplyDialogTheme(this);
    Root->setContentsMargins(0, 0, 0, 0);
    adjustSize();
    const QRect Bounds = Owner->screen()->availableGeometry();
    const QPoint Center = Owner->frameGeometry().center();
    move(qBound(Bounds.left(), Center.x() - width() / 2,
                qMax(Bounds.left(), Bounds.right() - width() + 1)),
         qBound(Bounds.top(), Center.y() - height() / 2,
                qMax(Bounds.top(), Bounds.bottom() - height() + 1)));
  }

  QColor color() const { return Selected; }

private:
  void UpdateColor(const QColor &Color, bool UpdateHex = true) {
    Updating = true;
    Selected = Color;
    Channels[0]->setValue(Color.red());
    Channels[1]->setValue(Color.green());
    Channels[2]->setValue(Color.blue());
    Channels[3]->setValue(Color.alpha());
    QColor PickerColor = Color;
    if (PickerColor.hue() < 0)
      PickerColor.setHsv(0, 0, Color.value(), Color.alpha());
    Spectrum->setColor(PickerColor);
    Brightness->setColor(PickerColor);
    Preview->setColor(Color);
    if (UpdateHex)
      Hex->setText(Color.name(QColor::HexArgb).toUpper());
    Apply->setEnabled(true);
    Updating = false;
  }

  QColor Selected;
  bool Updating = false;
  HuePanel *Spectrum = nullptr;
  BrightnessSlider *Brightness = nullptr;
  ColorCard *Preview = nullptr;
  LineEdit *Hex = nullptr;
  SpinBox *Channels[4]{};
  QPushButton *Apply = nullptr;
};

QWidget *AddVisualOption(QVBoxLayout *Layout, const QString &Title,
                        const QString &Description, QWidget *Control) {
  auto *Row = new QWidget;
  SetVisualContainerTransparent(Row);
  if (Control->metaObject() == &QWidget::staticMetaObject)
    SetVisualContainerTransparent(Control);
  Row->setObjectName("visualOptionRow");
  Row->setMinimumHeight(Description.isEmpty() ? 46 : 62);
  auto *Box = new QHBoxLayout(Row);
  Box->setContentsMargins(6, 6, 6, 6);
  Box->setSpacing(20);
  auto *Text = new QVBoxLayout;
  Text->setSpacing(3);
  Text->addWidget(MakeLabel(Title, 12, KTextPrimary));
  if (!Description.isEmpty()) {
    auto *Caption = MakeLabel(Description, 10, KTextMuted);
    Caption->setWordWrap(true);
    Text->addWidget(Caption);
  }
  Box->addLayout(Text, 1);
  Control->setMaximumWidth(300);
  Box->addWidget(Control);
  Layout->addWidget(Row);
  return Row;
}

} // namespace

// 视觉设置与桌面浮层共用状态，临时预览不改变常驻开关。
QWidget *CreateVisualPage(AegisNT::DynamicIsland &Island,
                          AegisNT::VisualModuleList *ModuleList = nullptr,
                          AegisNT::VisualModuleRegistry *VisualModules = nullptr) {
  auto *Page = new AegisNT::PageBase(nullptr);
  Page->setObjectName("VisualContent");
  auto *Layout = Page->GetMainLayout();
  auto *OverviewLayout = Layout;
  ConfigurePageLayout(Layout, 12);
  auto *PremiumNotice = AddSettingRow(Layout, "Premium required",
      "Visual features require Premium edition.", new StrongBodyLabel("Premium"));
  PremiumNotice->setProperty("PremiumNotice", "Visual");
  const int PremiumFeaturesStart = Layout->count();
  auto *HudPreviewButton = MakeButton("Visual.HudPreview.Title", true);
  AegisNT::SetLocalizedText(HudPreviewButton, "Visual.HudPreview.Title");
  HudPreviewButton->setObjectName("VisualHudPreviewButton");
  HudPreviewButton->setMinimumWidth(190);
  HudPreviewButton->setProperty("LanguageOriginal_accessibleName",
                                "Visual.HudPreview.Title");
  HudPreviewButton->setAccessibleName(TranslateText("Visual.HudPreview.Title"));
  AddSettingRow(Layout, "Visual.HudPreview.Title",
                "Visual.HudPreview.Description", HudPreviewButton);
  auto *IslandSettings = new VisualSettingsPanel(Page, "Dynamic Island");
  IslandSettings->setObjectName("IslandSettingsDialog");
  auto *IslandContentLayout = IslandSettings->AddTab("Content");
  auto *IslandAppearanceLayout = IslandSettings->AddTab("Appearance");
  auto *IslandBehaviorLayout = IslandSettings->AddTab("Behavior");
  VisualSettingsPanel *ListSettings = nullptr;
  const auto &Options = Island.Options();
  auto *SaveTimer = new QTimer(Page);
  SaveTimer->setSingleShot(true);
  SaveTimer->setInterval(250);
  QObject::connect(SaveTimer, &QTimer::timeout, Page, [] {
    if (AegisNT::HasPremiumAccess())
      SaveConfiguration();
  });
  QObject::connect(Page, &QObject::destroyed, SaveTimer, [SaveTimer] {
    if (SaveTimer->isActive() && AegisNT::HasPremiumAccess())
      SaveConfiguration();
  });
  const auto Change = [&Island, SaveTimer](const QString &Key, const QJsonValue &Value) {
    if (!AegisNT::HasPremiumAccess())
      return;
    auto Values = ConfigurationSection("Visual").value("IslandAppearance").toObject();
    Values.insert(Key, Value);
    SetConfigurationValueTransient("Visual", "IslandAppearance", Values);
    Island.SetOptions(AegisNT::IslandOptions::FromJson(Values));
    SaveTimer->start();
  };
  const QPointer<AegisNT::VisualModuleList> ModuleListGuard(ModuleList);
  const QPointer<AegisNT::DynamicIsland> HudIslandGuard(&Island);
  const QPointer<QWidget> HudPageGuard(Page);
  QList<QPointer<AegisNT::VisualOverlayModule>> HudModuleGuards;
  if (VisualModules)
    for (auto *Module : VisualModules->Modules())
      HudModuleGuards.append(QPointer<AegisNT::VisualOverlayModule>(Module));
  const auto LoadHudAppearance = [](const QString &Id) {
    const char *Key = Id == QLatin1String("dynamic-island")
        ? "IslandAppearance" : "ModuleListAppearance";
    return ConfigurationSection("Visual").value(QLatin1String(Key)).toObject();
  };
  // The editor handles entitlement checks on new edits. Restoration on Esc
  // also uses this callback, including when Premium expires while it is open.
  const auto SaveHudAppearance = [HudIslandGuard, ModuleListGuard, HudPageGuard](
      const QString &Id, const QJsonObject &Values) {
    if (Id == QLatin1String("dynamic-island")) {
      SetConfigurationValue("Visual", "IslandAppearance", Values);
      if (HudIslandGuard) {
        HudIslandGuard->SetOptions(AegisNT::IslandOptions::FromJson(Values));
        HudIslandGuard->RefreshRenderer();
      }
      if (HudPageGuard)
        SyncVisualPlacementControls(HudPageGuard, "Island", Values);
    } else if (Id == QLatin1String("module-list")) {
      SetConfigurationValue("Visual", "ModuleListAppearance", Values);
      if (ModuleListGuard) {
        ModuleListGuard->SetOptions(AegisNT::VisualModuleListOptions::FromJson(Values));
        ModuleListGuard->RefreshRenderer();
      }
      if (HudPageGuard)
        SyncVisualPlacementControls(HudPageGuard, "VisualModuleList", Values);
    }
  };
  AegisNT::VisualHudPreview::InstallPlacementSupport(
      Island, ModuleList, VisualModules, LoadHudAppearance);
  const auto HudPreview = std::make_shared<QPointer<AegisNT::VisualHudPreview>>();
  QObject::connect(HudPreviewButton, &QPushButton::clicked, Page,
      [Page, HudPageGuard, HudIslandGuard, HudModuleGuards, ModuleListGuard,
       VisualModules, LoadHudAppearance, SaveHudAppearance, HudPreview] {
        if (!HudIslandGuard || !AegisNT::HasPremiumAccess())
          return;
        if (*HudPreview) {
          (*HudPreview)->Present();
          return;
        }
        auto *Editor = new AegisNT::VisualHudPreview(
            *HudIslandGuard, ModuleListGuard.data(), VisualModules, LoadHudAppearance,
            SaveHudAppearance, Page);
        *HudPreview = Editor;
        QObject::connect(Editor, &QObject::destroyed, Page,
            [HudPageGuard, HudModuleGuards, ModuleListGuard, LoadHudAppearance] {
              if (!HudPageGuard)
                return;
              SyncVisualPlacementControls(HudPageGuard, "Island",
                                           LoadHudAppearance("dynamic-island"));
              if (ModuleListGuard)
                SyncVisualPlacementControls(HudPageGuard, "VisualModuleList",
                                             LoadHudAppearance("module-list"));
              for (const auto &Module : HudModuleGuards)
                if (Module)
                  SyncVisualPlacementControls(HudPageGuard, "Module" + Module->Id(),
                                               Module->Appearance());
            });
        Editor->Present();
      });

  auto *Actions = new QWidget;
  SetVisualContainerTransparent(Actions);
  auto *ActionLayout = new QHBoxLayout(Actions);
  ActionLayout->setContentsMargins(0, 0, 0, 0);
  auto *Preview = MakeButton("Preview for 5 seconds");
  Preview->setObjectName("IslandPreview");
  ActionLayout->addWidget(Preview);
  auto *IslandConfigure = MakeButton(TranslateText("Visual.Configure"));
  AegisNT::SetLocalizedText(IslandConfigure, "Visual.Configure");
  IslandConfigure->setObjectName("IslandConfigure");
  ActionLayout->addWidget(IslandConfigure);
  QObject::connect(IslandConfigure, &QPushButton::clicked, Page,
                   [IslandSettings, Page] {
                     SyncVisualPlacementControls(Page, "Island",
                         ConfigurationSection("Visual").value("IslandAppearance").toObject());
                     IslandSettings->Present();
                   });
  auto *Toggle = new SwitchButton;
  Toggle->setObjectName("DynamicIslandSwitch");
  Toggle->setProperty("LanguageOriginal_accessibleName", "Dynamic Island");
  Toggle->setAccessibleName(TranslateText("Dynamic Island"));
  Toggle->setChecked(Island.IsEnabled());
  ActionLayout->addWidget(Toggle);
  AddSettingRow(Layout, "Dynamic Island", "Show a capsule at the top of the desktop.", Actions);
  QObject::connect(Preview, &QPushButton::clicked, Page, [&Island] {
    if (AegisNT::HasPremiumAccess())
      Island.Preview();
  });
  QObject::connect(Toggle, &SwitchButton::checkedChanged, Page,
                   [Toggle, &Island](bool Enabled) {
                     if (!AegisNT::HasPremiumAccess()) {
                       const QSignalBlocker Blocker(Toggle);
                       Toggle->setChecked(false);
                       return;
                     }
                     Island.SetEnabled(Enabled);
                     AegisNT::PushVisualNotification(
                         Enabled ? AegisNT::VisualNotificationKind::Success
                                 : AegisNT::VisualNotificationKind::Info,
                         TranslateText("Dynamic Island"),
                         Enabled ? TranslateText("Enabled")
                                 : TranslateText("Disabled"));
                   });
  QObject::connect(&Island, &AegisNT::DynamicIsland::EnabledChanged, Toggle,
                   [Toggle](bool Enabled) {
                     const QSignalBlocker Blocker(Toggle);
                     Toggle->setChecked(Enabled && AegisNT::HasPremiumAccess());
                   });
  SwitchButton *ModuleListToggle = nullptr;
  if (ModuleList) {
    auto *Controls = new QWidget;
    SetVisualContainerTransparent(Controls);
    auto *ControlsLayout = new QHBoxLayout(Controls);
    ControlsLayout->setContentsMargins(0, 0, 0, 0);
    auto *ModulePreview = MakeButton("Preview module list");
    ModulePreview->setObjectName("VisualModuleListPreview");
    ModulePreview->setProperty("LanguageOriginal_toolTip", "Preview for 5 seconds");
    ModulePreview->setToolTip(TranslateText("Preview for 5 seconds"));
    ControlsLayout->addWidget(ModulePreview);
    ListSettings = new VisualSettingsPanel(Page, "Module List");
    ListSettings->setObjectName("VisualModuleListSettingsDialog");
    auto *ListGeneralLayout = ListSettings->AddTab("General");
    auto *ListColorsLayout = ListSettings->AddTab("Colors");
    auto *ListEffectsLayout = ListSettings->AddTab("Visual.TextEffects");
    auto *ListConfigure = MakeButton(TranslateText("Visual.Configure"));
    AegisNT::SetLocalizedText(ListConfigure, "Visual.Configure");
    ListConfigure->setObjectName("VisualModuleListConfigure");
    ControlsLayout->addWidget(ListConfigure);
    QObject::connect(ListConfigure, &QPushButton::clicked, Page,
                     [ListSettings, Page] {
                       SyncVisualPlacementControls(Page, "VisualModuleList",
                           ConfigurationSection("Visual").value("ModuleListAppearance").toObject());
                       ListSettings->Present();
                     });
    ModuleListToggle = new SwitchButton;
    ModuleListToggle->setObjectName("VisualModuleListSwitch");
    ModuleListToggle->setProperty("LanguageOriginal_accessibleName", "Module List");
    ModuleListToggle->setAccessibleName(TranslateText("Module List"));
    ModuleListToggle->setChecked(ModuleList->IsRequestedEnabled());
    ControlsLayout->addWidget(ModuleListToggle);
    AddSettingRow(Layout, "Module List", "Show active Visual modules at the top right of the desktop.", Controls);
    auto *Layout = ListGeneralLayout;
    QObject::connect(ModulePreview, &QPushButton::clicked, Page, [ModuleListGuard] {
      if (ModuleListGuard && AegisNT::HasPremiumAccess())
        ModuleListGuard->Preview();
    });
    QObject::connect(ModuleListToggle, &SwitchButton::checkedChanged, Page,
        [ModuleListGuard, ModuleListToggle](bool Enabled) {
          if (!ModuleListGuard || !AegisNT::HasPremiumAccess()) {
            const QSignalBlocker Blocker(ModuleListToggle);
            ModuleListToggle->setChecked(false);
            return;
          }
          ModuleListGuard->SetEnabled(Enabled);
          SetConfigurationValue("Visual", "ModuleList", Enabled);
          AegisNT::PushVisualNotification(
              Enabled ? AegisNT::VisualNotificationKind::Success
                      : AegisNT::VisualNotificationKind::Info,
              TranslateText("Module List"),
              Enabled ? TranslateText("Enabled")
                      : TranslateText("Disabled"));
        });

    const auto ListOptions = AegisNT::VisualModuleListOptions::FromJson(
        ConfigurationSection("Visual").value("ModuleListAppearance").toObject());
    const auto ChangeList = [ModuleListGuard, SaveTimer, HudPageGuard](
        const QString &Key, const QJsonValue &Value) {
      if (!ModuleListGuard || !AegisNT::HasPremiumAccess())
        return;
      auto Values = ConfigurationSection("Visual").value("ModuleListAppearance").toObject();
      const bool PlacementChange = Key == QLatin1String("Anchor") ||
          Key == QLatin1String("OffsetX") || Key == QLatin1String("OffsetY");
      const auto Before = AegisNT::VisualModuleListOptions::FromJson(Values);
      if (PlacementChange && !Before.HasPlacement) {
        Values.insert("Anchor", 2);
        Values.insert("OffsetX", -Before.Margin);
        Values.insert("OffsetY", Before.Margin);
      }
      Values.insert(Key, Value);
      SetConfigurationValueTransient("Visual", "ModuleListAppearance", Values);
      ModuleListGuard->SetOptions(AegisNT::VisualModuleListOptions::FromJson(Values));
      ModuleListGuard->RefreshRenderer();
      if (HudPageGuard && (PlacementChange || Key == QLatin1String("Margin")))
        SyncVisualPlacementControls(HudPageGuard, "VisualModuleList", Values);
      SaveTimer->start();
    };
    const auto AddListSlider = [&](const char *Name, const char *Key, int Initial,
                                   int Min, int Max, const char *Unit) {
      auto *Container = new QWidget;
      auto *Row = new QHBoxLayout(Container);
      Row->setContentsMargins(0, 0, 0, 0);
      auto *Control = new Slider(Qt::Horizontal);
      Control->setObjectName("VisualModuleList" + QString::fromLatin1(Key));
      Control->setProperty("LanguageOriginal_accessibleName", Name);
      Control->setAccessibleName(TranslateText(Name));
      Control->setMinimumWidth(150);
      Control->setRange(Min, Max);
      Control->setValue(Initial);
      auto *Value = new StrongBodyLabel(QString::number(Initial) + Unit);
      Value->setObjectName("VisualModuleList" + QString::fromLatin1(Key) + "Value");
      Value->setMinimumWidth(54);
      Value->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
      Row->addWidget(Control);
      Row->addWidget(Value);
      AddVisualOption(Layout, Name, "", Container);
      QObject::connect(Control, &QSlider::valueChanged, Page,
          [ChangeList, Key, Value, Unit](int Number) {
            if (!AegisNT::HasPremiumAccess())
              return;
            Value->setText(QString::number(Number) + Unit);
            ChangeList(Key, Number);
          });
      return Control;
    };
    AddListSlider("Module list font size", "FontSize", ListOptions.FontSize, 14, 42, " px");
    AddListSlider("Module list opacity", "Opacity", ListOptions.Opacity, 35, 100, "%");
    AddListSlider("Module list margin", "Margin", ListOptions.Margin, 0, 160, " px");
    const auto ListPlacement = ConfigurationSection("Visual")
        .value("ModuleListAppearance").toObject();
    auto *ListAnchor = new ComboBox;
    ListAnchor->setObjectName("VisualModuleListAnchor");
    const QStringList AnchorNames{"Top left", "Top", "Top right", "Left",
                                  "Center", "Right", "Bottom left", "Bottom",
                                  "Bottom right"};
    ListAnchor->setProperty("LanguageOriginal_items", AnchorNames);
    for (const QString &Name : AnchorNames)
      ListAnchor->addItem(TranslateText(Name));
    ListAnchor->setCurrentIndex((std::clamp)(ListPlacement.value("Anchor").toInt(2), 0, 8));
    AddVisualOption(Layout, "Anchor", "", ListAnchor);
    QObject::connect(ListAnchor, &ComboBox::currentIndexChanged, Page,
        [ChangeList](int Index) {
          if (Index >= 0)
            ChangeList("Anchor", Index);
        });
    AddListSlider("Horizontal offset", "OffsetX",
                  ListOptions.HasPlacement ? ListOptions.OffsetX : -ListOptions.Margin,
                  -2000, 2000, " px");
    AddListSlider("Vertical offset", "OffsetY",
                  ListOptions.HasPlacement ? ListOptions.OffsetY : ListOptions.Margin,
                  -2000, 2000, " px");
    auto *Sort = new SwitchButton;
    Sort->setObjectName("VisualModuleListSortByWidth");
    Sort->setProperty("LanguageOriginal_accessibleName", "Sort by text width");
    Sort->setAccessibleName(TranslateText("Sort by text width"));
    Sort->setChecked(ListOptions.SortByWidth);
    AddVisualOption(Layout, "Sort by text width", "", Sort);
    QObject::connect(Sort, &SwitchButton::checkedChanged, Page,
        [ChangeList](bool On) { ChangeList("SortByWidth", On); });

    const auto ListSettingText = [](const char *Key) {
      return TranslateText(QStringLiteral("Visual.ModuleList.") +
                           QString::fromLatin1(Key));
    };
    const auto CurrentListValues = [&] {
      return ConfigurationSection("Visual")
          .value("ModuleListAppearance").toObject();
    };
    const auto ApplyListLabel = [](QLabel *Label, const char *Key) {
      if (Label)
        AegisNT::SetLocalizedText(
            Label, QStringLiteral("Visual.ModuleList.") +
                       QString::fromLatin1(Key));
    };
    auto ColorButton = [Page, ModuleListGuard, ChangeList, ListSettingText,
                        ApplyListLabel](QVBoxLayout *TargetLayout,
                                        const char *LabelKey, const char *Key,
                                        const QColor &DefaultColor) {
      const QString ConfigKey = QString::fromLatin1(Key);
      const auto CurrentColor = [ConfigKey, DefaultColor] {
        const QString Stored = ConfigurationSection("Visual")
            .value("ModuleListAppearance").toObject()
            .value(ConfigKey).toString();
        const QColor Color(Stored);
        return Color.isValid() ? Color : DefaultColor;
      };
      const auto FormatColor = [](const QColor &Color) {
        return Color.name(QColor::HexArgb).toUpper();
      };
      const auto ColorIcon = [](const QColor &Color) {
        QPixmap Swatch(20, 20);
        Swatch.fill(Qt::white);
        QPainter Painter(&Swatch);
        for (int Y = 0; Y < 20; Y += 5)
          for (int X = 0; X < 20; X += 5)
            if ((X / 5 + Y / 5) % 2)
              Painter.fillRect(X, Y, 5, 5, QColor(180, 180, 180));
        Painter.fillRect(Swatch.rect(), Color);
        Painter.setPen(QColor(110, 110, 110));
        Painter.drawRect(0, 0, 19, 19);
        return QIcon(Swatch);
      };
      auto *Button = MakeButton(FormatColor(CurrentColor()));
      Button->setObjectName("VisualModuleListColor" + ConfigKey);
      Button->setProperty("LanguageOriginal_accessibleName",
          QStringLiteral("Visual.ModuleList.") + QString::fromLatin1(LabelKey));
      Button->setAccessibleName(ListSettingText(LabelKey));
      Button->setMinimumWidth(152);
      Button->setIcon(ColorIcon(CurrentColor()));
      Button->setIconSize(QSize(20, 20));
      QObject::connect(Button, &QPushButton::clicked, Page,
          [Button, CurrentColor, FormatColor, ColorIcon, ConfigKey, ModuleListGuard,
           ChangeList, ListSettingText] {
            if (!ModuleListGuard || !AegisNT::HasPremiumAccess())
              return;
            QWidget *Host = Button->window();
            VisualColorDialog Dialog(CurrentColor(), Host);
            if (Dialog.exec() != QDialog::Accepted)
              return;
            const QColor Selected = Dialog.color();
            if (!Selected.isValid())
              return;
            ChangeList(ConfigKey, FormatColor(Selected));
            Button->setText(FormatColor(Selected));
            Button->setIcon(ColorIcon(Selected));
          });
      auto *Row = AddVisualOption(
          TargetLayout, ListSettingText(LabelKey), QString(), Button);
      Row->setProperty("LanguageOriginal_text",
          QStringLiteral("Visual.ModuleList.") + QString::fromLatin1(LabelKey));
      ApplyListLabel(Row->findChild<QLabel *>(), LabelKey);
      return Button;
    };
    auto *ColorMode = new ComboBox;
    ColorMode->setObjectName("VisualModuleListColorMode");
    ColorMode->addItem(ListSettingText("Gradient"), "Gradient");
    ColorMode->addItem(ListSettingText("Solid"), "Solid");
    for (int Index = 0; Index < ColorMode->count(); ++Index) {
      const QString Key = QStringLiteral("Visual.ModuleList.") +
          QString::fromLatin1(Index == 0 ? "Gradient" : "Solid");
      ColorMode->setItemData(Index, Key, Qt::UserRole + 310);
      ColorMode->setItemData(Index, ColorMode->itemText(Index),
                             Qt::UserRole + 311);
    }
    const int ColorModeIndex = ColorMode->findData(
        CurrentListValues().value("TextColorMode").toString("Gradient"));
    ColorMode->setCurrentIndex(ColorModeIndex < 0 ? 0 : ColorModeIndex);
    auto *ColorModeRow = AddVisualOption(ListColorsLayout, ListSettingText("ColorMode"),
                                       QString(), ColorMode);
    ColorModeRow->setProperty("LanguageOriginal_text", QStringLiteral("Visual.ModuleList.ColorMode"));
    ApplyListLabel(ColorModeRow->findChild<QLabel *>(), "ColorMode");

    auto *SolidColor = ColorButton(ListColorsLayout, "TextColor", "TextColor",
                                   ListOptions.TextColor);
    auto *GradientStart = ColorButton(ListColorsLayout, "GradientStart", "GradientStartColor",
                                      ListOptions.GradientStartColor);
    auto *GradientEnd = ColorButton(ListColorsLayout, "GradientEnd", "GradientEndColor",
                                    ListOptions.GradientEndColor);
    auto *Direction = new ComboBox;
    Direction->setObjectName("VisualModuleListGradientDirection");
    Direction->addItem(ListSettingText("Horizontal"), "Horizontal");
    Direction->addItem(ListSettingText("Vertical"), "Vertical");
    Direction->addItem(ListSettingText("Diagonal"), "Diagonal");
    static constexpr const char *DirectionKeys[]{
        "Horizontal", "Vertical", "Diagonal"};
    for (int Index = 0; Index < Direction->count(); ++Index) {
      const QString Key = QStringLiteral("Visual.ModuleList.") +
                          QLatin1String(DirectionKeys[Index]);
      Direction->setItemData(Index, Key, Qt::UserRole + 310);
      Direction->setItemData(Index, Direction->itemText(Index),
                             Qt::UserRole + 311);
    }
    const QString DirectionValue = CurrentListValues()
        .value("GradientDirection").toString("Horizontal");
    const int DirectionIndex = Direction->findData(DirectionValue);
    Direction->setCurrentIndex(DirectionIndex < 0 ? 0 : DirectionIndex);
    auto *DirectionRow = AddVisualOption(
        ListColorsLayout, ListSettingText("GradientDirection"), QString(), Direction);
    DirectionRow->setProperty("LanguageOriginal_text", QStringLiteral("Visual.ModuleList.GradientDirection"));
    ApplyListLabel(DirectionRow->findChild<QLabel *>(), "GradientDirection");
    auto *AnimatedGradient = new SwitchButton;
    AnimatedGradient->setObjectName("VisualModuleListAnimatedGradient");
    AnimatedGradient->setProperty("LanguageOriginal_accessibleName",
                                  "Visual.ModuleList.AnimatedGradient");
    AnimatedGradient->setAccessibleName(ListSettingText("AnimatedGradient"));
    AnimatedGradient->setChecked(ListOptions.AnimatedGradient);
    auto *AnimatedGradientRow = AddVisualOption(
        ListColorsLayout, "Visual.ModuleList.AnimatedGradient",
        "Visual.ModuleList.AnimatedGradientHint", AnimatedGradient);
    const auto PreviousListLayout = Layout;
    Layout = ListColorsLayout;
    auto *GradientSpeed = AddListSlider("Visual.ModuleList.GradientSpeed", "GradientSpeed",
        ListOptions.GradientSpeed,
        0, 100, "%");
    Layout = PreviousListLayout;
    auto *GradientSpeedRow = GradientSpeed->parentWidget()->parentWidget();
    auto *StatusColor = ColorButton(ListColorsLayout, "StatusColor", "StatusColor",
                                    ListOptions.StatusColor);
    auto *OutlineColor = ColorButton(ListEffectsLayout, "OutlineColor", "OutlineColor",
                                     ListOptions.OutlineColor);
    auto *RailColor = ColorButton(ListColorsLayout, "RailColor", "RailColor",
                                  ListOptions.RailColor);

    auto *Glow = new SwitchButton;
    Glow->setObjectName("VisualModuleListTextGlowEnabled");
    Glow->setProperty("LanguageOriginal_accessibleName",
                      QStringLiteral("Visual.ModuleList.TextGlow"));
    Glow->setAccessibleName(ListSettingText("TextGlow"));
    Glow->setChecked(CurrentListValues().value("TextGlowEnabled").toBool(false));
    auto *GlowRow = AddVisualOption(ListEffectsLayout, ListSettingText("TextGlow"),
                                  QString(), Glow);
    GlowRow->setProperty("LanguageOriginal_text",
                         QStringLiteral("Visual.ModuleList.TextGlow"));
    ApplyListLabel(GlowRow->findChild<QLabel *>(), "TextGlow");
    auto *GlowColor = ColorButton(ListEffectsLayout, "GlowColor", "GlowColor",
                                  ListOptions.GlowColor);
    const int GlowIntensityValue = (std::clamp)(CurrentListValues()
        .value("GlowIntensity").toInt(55), 0, 100);
    auto *GlowIntensityControl = new QWidget;
    auto *GlowIntensityLayout = new QHBoxLayout(GlowIntensityControl);
    GlowIntensityLayout->setContentsMargins(0, 0, 0, 0);
    auto *GlowIntensitySlider = new Slider(Qt::Horizontal);
    GlowIntensitySlider->setObjectName("VisualModuleListGlowIntensity");
    GlowIntensitySlider->setAccessibleName(ListSettingText("GlowIntensity"));
    GlowIntensitySlider->setRange(0, 100);
    GlowIntensitySlider->setValue(GlowIntensityValue);
    GlowIntensitySlider->setMinimumWidth(150);
    auto *GlowIntensityValueLabel = new StrongBodyLabel(
        QString::number(GlowIntensityValue) + "%");
    GlowIntensityValueLabel->setMinimumWidth(54);
    GlowIntensityValueLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    GlowIntensityLayout->addWidget(GlowIntensitySlider);
    GlowIntensityLayout->addWidget(GlowIntensityValueLabel);
    auto *GlowIntensityRow = AddVisualOption(
        ListEffectsLayout, ListSettingText("GlowIntensity"), QString(),
        GlowIntensityControl);
    GlowIntensityRow->setProperty("LanguageOriginal_text",
                                  QStringLiteral("Visual.ModuleList.GlowIntensity"));
    ApplyListLabel(GlowIntensityRow->findChild<QLabel *>(), "GlowIntensity");
    QObject::connect(GlowIntensitySlider, &QSlider::valueChanged, Page,
        [ChangeList, GlowIntensityValueLabel](int Value) {
          GlowIntensityValueLabel->setText(QString::number(Value) + "%");
          ChangeList("GlowIntensity", Value);
        });

    const auto SyncTextColorControls = [ColorMode, SolidColor, GradientStart,
        GradientEnd, Direction, AnimatedGradient, AnimatedGradientRow,
        GradientSpeedRow, Glow, GlowColor, GlowIntensitySlider,
        StatusColor, OutlineColor, RailColor] {
      const bool IsGradient = ColorMode->currentData().toString() != "Solid";
      SolidColor->parentWidget()->setVisible(!IsGradient);
      GradientStart->parentWidget()->setVisible(IsGradient);
      GradientEnd->parentWidget()->setVisible(IsGradient);
      Direction->parentWidget()->setVisible(IsGradient);
      AnimatedGradientRow->setVisible(IsGradient);
      GradientSpeedRow->setVisible(IsGradient && AnimatedGradient->isChecked());
      GlowColor->parentWidget()->setVisible(Glow->isChecked());
      GlowIntensitySlider->parentWidget()->parentWidget()->setVisible(Glow->isChecked());
      StatusColor->setEnabled(true);
      OutlineColor->setEnabled(true);
      RailColor->setEnabled(true);
    };
    QObject::connect(ColorMode, &ComboBox::currentIndexChanged, Page,
        [ColorMode, ChangeList, SyncTextColorControls](int Index) {
          if (Index < 0)
            return;
          ChangeList("TextColorMode", ColorMode->itemData(Index).toString());
          SyncTextColorControls();
        });
    QObject::connect(Direction, &ComboBox::currentIndexChanged, Page,
        [Direction, ChangeList](int Index) {
          if (Index >= 0)
            ChangeList("GradientDirection",
                       Direction->itemData(Index).toString());
        });
    QObject::connect(AnimatedGradient, &SwitchButton::checkedChanged, Page,
        [ChangeList, SyncTextColorControls](bool Enabled) {
          ChangeList("AnimatedGradient", Enabled);
          SyncTextColorControls();
        });
    QObject::connect(Glow, &SwitchButton::checkedChanged, Page,
        [ChangeList, SyncTextColorControls](bool Enabled) {
          ChangeList("TextGlowEnabled", Enabled);
          SyncTextColorControls();
        });
    SyncTextColorControls();
  }

  // 桌面覆盖模块：每个注册模块一行。添加一个模块到
  // 注册表足以获得切换、预览和设置面板。
  if (VisualModules) {
    const auto ModuleAnchorLabels = [] {
      return QStringList{TranslateText("Top left"), TranslateText("Top"),
                         TranslateText("Top right"), TranslateText("Left"),
                         TranslateText("Center"), TranslateText("Right"),
                         TranslateText("Bottom left"), TranslateText("Bottom"),
                         TranslateText("Bottom right")};
    };
    for (auto *Module : VisualModules->Modules()) {
      const QString Id = Module->Id();
      const QPointer<AegisNT::VisualOverlayModule> ModuleGuard(Module);
      auto *Controls = new QWidget;
      SetVisualContainerTransparent(Controls);
      auto *ControlsLayout = new QHBoxLayout(Controls);
      ControlsLayout->setContentsMargins(0, 0, 0, 0);
      auto *ModulePreview = MakeButton("Preview for 5 seconds");
      ModulePreview->setObjectName("Module" + Id + "Preview");
      ModulePreview->setProperty("LanguageOriginal_toolTip",
                                 "Preview for 5 seconds");
      ModulePreview->setToolTip(TranslateText("Preview for 5 seconds"));
      ControlsLayout->addWidget(ModulePreview);
      auto *ModuleConfigure = MakeButton(TranslateText("Visual.Configure"));
      AegisNT::SetLocalizedText(ModuleConfigure, "Visual.Configure");
      ModuleConfigure->setObjectName("Module" + Id + "Configure");
      ControlsLayout->addWidget(ModuleConfigure);
      auto *ModuleToggle = new SwitchButton;
      ModuleToggle->setObjectName("Module" + Id + "Switch");
      ModuleToggle->setProperty("LanguageOriginal_accessibleName",
                                Module->Title());
      ModuleToggle->setAccessibleName(TranslateText(Module->Title()));
      ModuleToggle->setChecked(Module->IsRequestedEnabled());
      ControlsLayout->addWidget(ModuleToggle);

      auto *ModuleRow = AddSettingRow(OverviewLayout, Module->Title(),
                                      Module->Description(), Controls);
      ModuleRow->setProperty("VisualModuleRow", Id);

      QObject::connect(ModulePreview, &QPushButton::clicked, Page,
          [ModuleGuard] {
            if (ModuleGuard && AegisNT::HasPremiumAccess())
              ModuleGuard->Preview();
          });
      QObject::connect(ModuleToggle, &SwitchButton::checkedChanged, Page,
          [ModuleGuard, ModuleToggle, VisualModules, Id](bool Enabled) {
            if (!ModuleGuard || !VisualModules ||
                !AegisNT::HasPremiumAccess()) {
              const QSignalBlocker Blocker(ModuleToggle);
              ModuleToggle->setChecked(false);
              return;
            }
            VisualModules->SetEnabled(Id, Enabled);
          });

      auto *Panel = new VisualSettingsPanel(Page, Module->Title());
      Panel->setObjectName("VisualModuleSettings" + Id);
      auto *ModuleAppearanceLayout = Panel->AddTab("Appearance");
      auto *ModuleBehaviorLayout = Panel->AddTab("Behavior");
      QObject::connect(ModuleConfigure, &QPushButton::clicked, Page,
                       [Panel, Page, ModuleGuard, Id] {
                         if (ModuleGuard)
                           SyncVisualPlacementControls(Page, "Module" + Id,
                                                        ModuleGuard->Appearance());
                         Panel->Present();
                       });

      const auto ChangeModule = [VisualModules, ModuleGuard](const char *Key,
                                                             const QJsonValue &Value) {
        if (!ModuleGuard || !VisualModules || !AegisNT::HasPremiumAccess())
          return;
        QJsonObject Values = ModuleGuard->Appearance();
        Values.insert(QLatin1String(Key), Value);
        VisualModules->SaveAppearance(ModuleGuard->Id(), Values);
      };
      const auto ModuleValue = [ModuleGuard](const char *Key) {
        return ModuleGuard ? ModuleGuard->Appearance().value(QLatin1String(Key))
                           : QJsonValue();
      };
      const auto AddModuleSlider = [&](QVBoxLayout *Target, const char *Label,
                                       const char *Key, int Fallback, int Min,
                                       int Max, const char *Unit) {
        auto *Container = new QWidget;
        auto *RowLayout = new QHBoxLayout(Container);
        RowLayout->setContentsMargins(0, 0, 0, 0);
        auto *Control = new Slider(Qt::Horizontal);
        Control->setObjectName("Module" + Id + QString::fromLatin1(Key));
        Control->setAccessibleName(TranslateText(Label));
        Control->setMinimumWidth(150);
        Control->setRange(Min, Max);
        const int Value = std::clamp(ModuleValue(Key).toInt(Fallback), Min, Max);
        Control->setValue(Value);
        auto *ValueLabel = new StrongBodyLabel(QString::number(Value) + Unit);
        ValueLabel->setObjectName("Module" + Id + QString::fromLatin1(Key) + "Value");
        ValueLabel->setMinimumWidth(54);
        ValueLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        RowLayout->addWidget(Control);
        RowLayout->addWidget(ValueLabel);
        AddVisualOption(Target, Label, "", Container);
        QObject::connect(Control, &QSlider::valueChanged, Page,
            [ChangeModule, Key, ValueLabel, Unit](int Number) {
              ValueLabel->setText(QString::number(Number) + Unit);
              ChangeModule(Key, Number);
            });
      };
      const auto AddModuleSwitch = [&](QVBoxLayout *Target, const char *Label,
                                       const char *Key, bool Fallback) {
        auto *Control = new SwitchButton;
        Control->setObjectName("Module" + Id + QString::fromLatin1(Key));
        Control->setAccessibleName(TranslateText(Label));
        Control->setChecked(ModuleValue(Key).toBool(Fallback));
        AddVisualOption(Target, Label, "", Control);
        QObject::connect(Control, &SwitchButton::checkedChanged, Page,
            [ChangeModule, Key](bool On) { ChangeModule(Key, On); });
      };
      const auto AddModuleColor = [&](QVBoxLayout *Target, const char *Label,
                                      const char *Key, const char *Fallback) {
        const auto CurrentColor = [ModuleValue, Key, Fallback] {
          const QColor Stored(ModuleValue(Key).toString());
          return Stored.isValid() ? Stored : QColor(QLatin1String(Fallback));
        };
        auto *Button = MakeButton(CurrentColor().name(QColor::HexArgb).toUpper());
        Button->setObjectName("Module" + Id + QString::fromLatin1(Key));
        Button->setAccessibleName(TranslateText(Label));
        Button->setMinimumWidth(152);
        AddVisualOption(Target, Label, "", Button);
        QObject::connect(Button, &QPushButton::clicked, Page,
            [Button, CurrentColor, ChangeModule, Key] {
              if (!AegisNT::HasPremiumAccess())
                return;
              VisualColorDialog Dialog(CurrentColor(), Button->window());
              if (Dialog.exec() != QDialog::Accepted)
                return;
              const QColor Selected = Dialog.color();
              if (!Selected.isValid())
                return;
              ChangeModule(Key, Selected.name(QColor::HexArgb).toUpper());
              Button->setText(Selected.name(QColor::HexArgb).toUpper());
            });
      };

      AddModuleSlider(ModuleAppearanceLayout, "Opacity", "Opacity", 100, 0, 100,
                      "%");
      AddModuleSlider(ModuleAppearanceLayout, "Font size", "FontSize", 14, 10,
                      28, " px");
      AddModuleSwitch(ModuleAppearanceLayout, "Background", "Background", true);
      AddModuleColor(ModuleAppearanceLayout, "Background color",
                     "BackgroundColor", "#FF0B1119");
      auto *Anchor = new ComboBox;
      Anchor->setObjectName("Module" + Id + "Anchor");
      const QStringList Anchors = ModuleAnchorLabels();
      Anchor->setProperty("LanguageOriginal_items", Anchors);
      for (const QString &Label : Anchors)
        Anchor->addItem(Label);
      Anchor->setCurrentIndex(std::clamp(ModuleValue("Anchor").toInt(4), 0, 8));
      AddVisualOption(ModuleAppearanceLayout, "Anchor", "", Anchor);
      QObject::connect(Anchor, &ComboBox::currentIndexChanged, Page,
          [ChangeModule](int Index) {
            if (Index >= 0)
              ChangeModule("Anchor", Index);
          });
      AddModuleSlider(ModuleAppearanceLayout, "Horizontal offset", "OffsetX", 0,
                      -2000, 2000, " px");
      AddModuleSlider(ModuleAppearanceLayout, "Vertical offset", "OffsetY", 0,
                      -2000, 2000, " px");

      if (Id == QLatin1String("kernel-badge")) {
        AddModuleSwitch(ModuleBehaviorLayout, "Show hook count", "ShowHooks",
                        true);
        AddModuleSwitch(ModuleBehaviorLayout, "Show monitor rules", "ShowRules",
                        true);
        AddModuleSlider(ModuleBehaviorLayout, "Refresh interval", "PollSeconds",
                        3, 1, 60, " s");
        AddModuleColor(ModuleBehaviorLayout, "Accent color", "AccentColor",
                       "#FF9AF0C4");
      } else if (Id == QLatin1String("guard-ticker")) {
        AddModuleSwitch(ModuleBehaviorLayout, "Show disk guard", "ShowDisk",
                        true);
        AddModuleSwitch(ModuleBehaviorLayout, "Show monitor queue",
                        "ShowSentinel", true);
        AddModuleSlider(ModuleBehaviorLayout, "Refresh interval", "PollSeconds",
                        2, 1, 60, " s");
        AddModuleColor(ModuleBehaviorLayout, "Accent color", "AccentColor",
                       "#FFFFD684");
      } else if (Id == QLatin1String("integrity")) {
        AddModuleSwitch(ModuleBehaviorLayout, "Only show problems",
                        "OnlyProblems", false);
        AddModuleSlider(ModuleBehaviorLayout, "Refresh interval", "PollSeconds",
                        5, 1, 120, " s");
        AddModuleColor(ModuleBehaviorLayout, "Accent color", "AccentColor",
                       "#FFB6C6FF");
      } else if (Id == QLatin1String("window-esp")) {
        AddModuleColor(ModuleAppearanceLayout, "Outline color", "Color",
                       "#FF54ACFF");
        AddModuleSlider(ModuleAppearanceLayout, "Outline width", "Thickness", 1,
                        1, 6, " px");
        AddModuleSwitch(ModuleAppearanceLayout, "Show window titles",
                        "ShowTitle", true);
        AddModuleSwitch(ModuleBehaviorLayout, "Include tool windows",
                        "ShowToolWindows", false);
        AddModuleSlider(ModuleBehaviorLayout, "Minimum width", "MinWidth", 80,
                        0, 2000, " px");
        AddModuleSlider(ModuleBehaviorLayout, "Minimum height", "MinHeight", 48,
                        0, 2000, " px");
        AddModuleSlider(ModuleBehaviorLayout, "Refresh interval", "PollMs", 100,
                        33, 1000, " ms");
      } else if (Id == QLatin1String("window-info")) {
        auto *Follow = new ComboBox;
        Follow->setObjectName("Module" + Id + "Follow");
        const QStringList FollowItems{TranslateText("Foreground window"),
                                      TranslateText("Window under cursor")};
        Follow->setProperty("LanguageOriginal_items", FollowItems);
        for (const QString &Label : FollowItems)
          Follow->addItem(Label);
        Follow->setCurrentIndex(std::clamp(ModuleValue("Follow").toInt(0), 0, 1));
        AddVisualOption(ModuleBehaviorLayout, "Follow", "", Follow);
        QObject::connect(Follow, &ComboBox::currentIndexChanged, Page,
            [ChangeModule](int Index) {
              if (Index >= 0)
                ChangeModule("Follow", Index);
            });
        auto *Side = new ComboBox;
        Side->setObjectName("Module" + Id + "Side");
        const QStringList SideItems{TranslateText("Right"),
                                    TranslateText("Left"),
                                    TranslateText("Below")};
        Side->setProperty("LanguageOriginal_items", SideItems);
        for (const QString &Label : SideItems)
          Side->addItem(Label);
        Side->setCurrentIndex(std::clamp(ModuleValue("Side").toInt(0), 0, 2));
        AddVisualOption(ModuleBehaviorLayout, "Card side", "", Side);
        QObject::connect(Side, &ComboBox::currentIndexChanged, Page,
            [ChangeModule](int Index) {
              if (Index >= 0)
                ChangeModule("Side", Index);
            });
        AddModuleSwitch(ModuleBehaviorLayout, "Show process", "ShowProcess",
                        true);
        AddModuleSwitch(ModuleBehaviorLayout, "Show style flags", "ShowFlags",
                        true);
        AddModuleSlider(ModuleBehaviorLayout, "Card gap", "Gap", 8, 0, 64,
                        " px");
        AddModuleSlider(ModuleBehaviorLayout, "Refresh interval", "PollMs", 50,
                        16, 1000, " ms");
        AddModuleColor(ModuleAppearanceLayout, "Accent color", "AccentColor",
                       "#FF54ACFF");
      } else if (Id == QLatin1String("watermark")) {
        auto *TagEdit = new LineEdit;
        TagEdit->setObjectName("Module" + Id + "CustomText");
        TagEdit->setMaximumWidth(180);
        TagEdit->setText(ModuleValue("CustomText").toString(QStringLiteral("AEGISNT")));
        AddVisualOption(ModuleBehaviorLayout, "Brand text", "", TagEdit);
        QObject::connect(TagEdit, &QLineEdit::textEdited, Page,
            [ChangeModule](const QString &Text) {
              ChangeModule("CustomText", Text.left(32));
            });
        AddModuleSwitch(ModuleAppearanceLayout, "Animated gradient",
                        "AnimatedGradient", true);
        AddModuleColor(ModuleAppearanceLayout, "Accent color", "AccentColor",
                       "#FF54ACFF");
        AddModuleSwitch(ModuleBehaviorLayout, "Show driver state", "ShowDriver",
                        true);
        AddModuleSwitch(ModuleBehaviorLayout, "Show CPU usage", "ShowCpu", true);
        AddModuleSwitch(ModuleBehaviorLayout, "Show memory usage", "ShowRam",
                        true);
        AddModuleSwitch(ModuleBehaviorLayout, "Show clock", "ShowClock", true);
      } else if (Id == QLatin1String("vt-status")) {
        AddModuleSwitch(ModuleBehaviorLayout, "Show core matrix",
                        "ShowCoreGrid", true);
        AddModuleSlider(ModuleBehaviorLayout, "Refresh interval", "PollSeconds",
                        2, 1, 30, " s");
        AddModuleColor(ModuleAppearanceLayout, "Accent color", "AccentColor",
                       "#FF77E5FF");
      } else if (Id == QLatin1String("proc-net-hud")) {
        AddModuleSwitch(ModuleBehaviorLayout, "Show top processes",
                        "ShowProcesses", true);
        AddModuleSlider(ModuleBehaviorLayout, "Process rows", "MaxProcesses", 4,
                        1, 8, "");
        AddModuleSwitch(ModuleBehaviorLayout, "Show top connections",
                        "ShowConnections", true);
        AddModuleSlider(ModuleBehaviorLayout, "Connection rows",
                        "MaxConnections", 4, 1, 8, "");
        AddModuleSlider(ModuleBehaviorLayout, "Refresh interval", "PollSeconds",
                        2, 1, 30, " s");
        AddModuleColor(ModuleAppearanceLayout, "Accent color", "AccentColor",
                       "#FF54ACFF");
      } else if (Id == QLatin1String("cursor-probe")) {
        AddModuleSwitch(ModuleBehaviorLayout, "Show center crosshair",
                        "ShowCrosshair", true);
        AddModuleSwitch(ModuleBehaviorLayout, "Show cursor pixel probe",
                        "ShowProbe", true);
        AddModuleSlider(ModuleAppearanceLayout, "Crosshair size",
                        "CrosshairSize", 8, 3, 28, " px");
        AddModuleSlider(ModuleAppearanceLayout, "Crosshair gap", "CrosshairGap",
                        4, 0, 16, " px");
        AddModuleSlider(ModuleAppearanceLayout, "Crosshair width",
                        "CrosshairThickness", 2, 1, 5, " px");
        AddModuleColor(ModuleAppearanceLayout, "Crosshair color", "Color",
                       "#FF5CE6B8");
        AddModuleColor(ModuleAppearanceLayout, "Accent color", "AccentColor",
                       "#FF54ACFF");
      } else if (Id == QLatin1String("keystrokes")) {
        AddModuleSwitch(ModuleBehaviorLayout, "Show space bar", "ShowSpace",
                        true);
        AddModuleSwitch(ModuleBehaviorLayout, "Show mouse buttons", "ShowMouse",
                        true);
        AddModuleSwitch(ModuleBehaviorLayout, "Show CPS", "ShowCps", true);
        AddModuleColor(ModuleAppearanceLayout, "Accent color", "AccentColor",
                       "#FF54ACFF");
      } else if (Id == QLatin1String("notifications")) {
        auto *StyleBox = new ComboBox;
        StyleBox->setObjectName("Module" + Id + "Style");
        const QStringList StyleItems{QStringLiteral("Vape V4"),
                                     QStringLiteral("Neverlose"),
                                     QStringLiteral("Skeet / GameSense"),
                                     QStringLiteral("Rise 6"),
                                     QStringLiteral("Tenacity")};
        StyleBox->setProperty("LanguageOriginal_items", StyleItems);
        for (const QString &Label : StyleItems)
          StyleBox->addItem(Label);
        StyleBox->setCurrentIndex(
            std::clamp(ModuleValue("Style").toInt(0), 0, 4));
        AddVisualOption(ModuleAppearanceLayout, "Notification style", "",
                        StyleBox);
        QObject::connect(StyleBox, &ComboBox::currentIndexChanged, Page,
            [ChangeModule, StyleItems](int Index) {
              if (Index < 0 || Index >= StyleItems.size())
                return;
              ChangeModule("Style", Index);
              AegisNT::PushVisualNotification(
                  AegisNT::VisualNotificationKind::Success,
                  QStringLiteral("Notification Style"),
                  StyleItems[Index]);
            });
        AddModuleSlider(ModuleBehaviorLayout, "Maximum notifications",
                        "MaxItems", 5, 1, 8, "");
        AddModuleSlider(ModuleBehaviorLayout, "Display duration",
                        "DurationSeconds", 4, 2, 15, " s");
        AddModuleSwitch(ModuleBehaviorLayout, "Module toggle events",
                        "ShowModuleEvents", true);
        AddModuleSwitch(ModuleBehaviorLayout, "Security & system events",
                        "ShowSecurityEvents", true);
        auto *TestBtn = MakeButton(TranslateText("Send test notification"));
        TestBtn->setObjectName("Module" + Id + "TestButton");
        AddVisualOption(ModuleBehaviorLayout, "Preview toast", "", TestBtn);
        QObject::connect(TestBtn, &QPushButton::clicked, Page, [] {
          AegisNT::PushVisualNotification(
              AegisNT::VisualNotificationKind::Error,
              QStringLiteral("Hook Integrity"),
              QStringLiteral("1 hook(s) failed"));
          AegisNT::PushVisualNotification(
              AegisNT::VisualNotificationKind::Warning,
              QStringLiteral("Disk Guard"),
              QStringLiteral("Blocked +1 write(s)"));
          AegisNT::PushVisualNotification(
              AegisNT::VisualNotificationKind::Success,
              QStringLiteral("Window ESP"), QStringLiteral("Enabled"));
        });
        AddModuleColor(ModuleAppearanceLayout, "Accent color", "AccentColor",
                       "#FF4FA8FF");
      }
    }
  }

  Layout = IslandAppearanceLayout;
  auto *SizeControl = new QWidget;
  auto *SizeLayout = new QHBoxLayout(SizeControl);
  SizeLayout->setContentsMargins(0, 0, 0, 0);
  auto *Size = new Slider(Qt::Horizontal);
  Size->setObjectName("IslandScale");
  Size->setAccessibleName(TranslateText("Island size"));
  Size->setRange(AegisNT::IslandOptions::MinScale, AegisNT::IslandOptions::MaxScale);
  Size->setPageStep(10);
  Size->setMinimumWidth(150);
  Size->setValue(Options.Scale);
  auto *ScaleValue = new StrongBodyLabel(QString::number(Options.Scale) + "%");
  ScaleValue->setMinimumWidth(46);
  ScaleValue->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
  SizeLayout->addWidget(Size);
  SizeLayout->addWidget(ScaleValue);
  AddVisualOption(Layout, "Island size", "Scale the capsule, text and meters together.", SizeControl);
  QObject::connect(Size, &QSlider::valueChanged, Page, [Change, ScaleValue](int Value) {
    if (!AegisNT::HasPremiumAccess())
      return;
    ScaleValue->setText(QString::number(Value) + "%");
    Change("Scale", Value);
  });

  Layout = IslandContentLayout;
  auto *Mode = new ComboBox;
  Mode->setObjectName("IslandCompactContent");
  Mode->setMinimumWidth(160);
  Mode->setProperty("LanguageOriginal_items", QStringList{"Clock", "CPU usage", "Memory usage", "Custom text", "Frame rate", "Battery level", "Network speed", "System uptime"});
  Mode->addItem(TranslateText("Clock"), "clock");
  Mode->addItem(TranslateText("CPU usage"), "cpu");
  Mode->addItem(TranslateText("Memory usage"), "memory");
  Mode->addItem(TranslateText("Custom text"), "text");
  Mode->addItem(TranslateText("Frame rate"), "fps");
  Mode->addItem(TranslateText("Battery level"), "battery");
  Mode->addItem(TranslateText("Network speed"), "network");
  Mode->addItem(TranslateText("System uptime"), "uptime");
  Mode->setCurrentIndex(static_cast<int>(Options.Compact));
  AddVisualOption(Layout, "Compact content", "Choose what stays visible when the island is collapsed.", Mode);

  auto *Seconds = new SwitchButton;
  Seconds->setObjectName("IslandShowSeconds");
  Seconds->setAccessibleName(TranslateText("Show seconds"));
  Seconds->setChecked(Options.Seconds);
  auto *SecondsRow = AddVisualOption(Layout, "Show seconds", "Use a clock with hours, minutes and seconds.", Seconds);
  QObject::connect(Seconds, &SwitchButton::checkedChanged, Page,
                   [Change](bool Checked) { Change("ShowSeconds", Checked); });

  auto *Custom = new LineEdit;
  Custom->setObjectName("IslandCustomText");
  Custom->setAccessibleName(TranslateText("Custom text"));
  Custom->setPlaceholderText("AegisNT");
  Custom->setMaxLength(AegisNT::IslandOptions::MaxTextLength);
  Custom->setMinimumWidth(190);
  Custom->setText(Options.Text);
  auto *TextRow = AddVisualOption(Layout, "Custom text", "Display a short message in the capsule.", Custom);
  QObject::connect(Custom, &QLineEdit::textChanged, Page,
                   [Change](const QString &Text) { Change("CustomText", Text); });

  const auto SyncMode = [Mode, SecondsRow, TextRow] {
    const QString Id = Mode->itemData(Mode->currentIndex(), Qt::UserRole).toString();
    SecondsRow->setVisible(Id == "clock");
    TextRow->setVisible(Id == "text");
    return Id;
  };
  SyncMode();
  QObject::connect(Mode, &ComboBox::currentIndexChanged, Page, [SyncMode, Change](int Index) {
    if (Index >= 0 && AegisNT::HasPremiumAccess())
      Change("CompactContent", SyncMode());
  });

  auto *Details = new QWidget;
  auto *DetailLayout = new QGridLayout(Details);
  DetailLayout->setContentsMargins(0, 0, 0, 0);
  DetailLayout->setSpacing(12);
  const auto AddDetail = [DetailLayout, Change, Page](const char *Label, const char *Key, bool On) {
    auto *Box = new CheckBox;
    AegisNT::SetLocalizedText(Box, QString::fromLatin1(Label));
    Box->setObjectName("Island" + QString::fromLatin1(Key));
    Box->setChecked(On);
    const int Index = DetailLayout->count();
    DetailLayout->addWidget(Box, Index / 2, Index % 2);
    QObject::connect(Box, &QCheckBox::toggled, Page, [Change, Key](bool Checked) { Change(Key, Checked); });
  };
  AddDetail("Date", "ShowDate", Options.Date);
  AddDetail("CPU", "ShowCpu", Options.Cpu);
  AddDetail("Memory", "ShowMemory", Options.Memory);
  AddDetail("FPS", "ShowFps", Options.Fps);
  AddDetail("Battery level", "ShowBattery", Options.Battery);
  AddDetail("Network speed", "ShowNetwork", Options.Network);
  AddDetail("System uptime", "ShowUptime", Options.Uptime);
  AddVisualOption(Layout, "Expanded content", "Choose the details shown on hover.", Details);
  auto *FpsHint = MakeLabel("FPS measures this island's rendering, not game frame rate.", 12, KTextMuted);
  FpsHint->setObjectName("IslandFpsDescription");
  FpsHint->setWordWrap(true);
  FpsHint->setContentsMargins(14, 0, 14, 4);
  Layout->addWidget(FpsHint);

  const auto AddSwitch = [&](const char *Name, const char *Key, bool Value) {
    auto *Control = new SwitchButton;
    Control->setObjectName("Island" + QString::fromLatin1(Key));
    Control->setChecked(Value);
    AddVisualOption(Layout, Name, "", Control);
    QObject::connect(Control, &SwitchButton::checkedChanged, Page,
        [Change, Key](bool On) { Change(Key, On); });
  };
  const auto AddSlider = [&](const char *Name, const char *Key, int Value, int Min, int Max) {
    auto *Control = new Slider(Qt::Horizontal);
    Control->setObjectName("Island" + QString::fromLatin1(Key));
    Control->setMinimumWidth(190);
    Control->setRange(Min, Max); Control->setValue(Value);
    AddVisualOption(Layout, Name, "", Control);
    QObject::connect(Control, &QSlider::valueChanged, Page,
        [Change, Key, Control](int Value) {
          if (!AegisNT::HasPremiumAccess())
            return;
          Control->setToolTip(QString::number(Value));
          Change(Key, Value);
        });
  };
  Layout = IslandAppearanceLayout;
  auto *Alignment = new ComboBox;
  Alignment->setObjectName("IslandAlignment");
  Alignment->setProperty("LanguageOriginal_items", QStringList{"Left", "Center", "Right"});
  for (const char *Name : {"Left", "Center", "Right"}) Alignment->addItem(TranslateText(Name));
  Alignment->setCurrentIndex(Options.Alignment);
  AddVisualOption(Layout, "Island placement", "", Alignment);
  QObject::connect(Alignment, &ComboBox::currentIndexChanged, Page,
      [Change](int Value) { Change("Alignment", Value); });
  AddSlider("Top margin", "Margin", Options.Margin, 0, 160);
  AddSlider("Horizontal offset", "OffsetX", Options.OffsetX, -32768, 32768);
  AddSlider("Vertical offset", "OffsetY", Options.OffsetY, -32768, 32768);
  AddSlider("Opacity", "Opacity", Options.Opacity, 40, 100);
  Layout = IslandBehaviorLayout;
  auto *MusicLyrics = new SwitchButton;
  MusicLyrics->setObjectName("IslandMusicLyricsEnabled");
  MusicLyrics->setAccessibleName(TranslateText("Music lyrics"));
  MusicLyrics->setChecked(Options.MusicLyricsEnabled);
  AddVisualOption(Layout, "Music lyrics",
                  "Show synced lyrics while NetEase Cloud Music is playing.",
                  MusicLyrics);
  QObject::connect(MusicLyrics, &SwitchButton::checkedChanged, Page,
      [Change](bool On) { Change("MusicLyricsEnabled", On); });
  auto *LyricsOffset = new QWidget;
  auto *LyricsOffsetLayout = new QHBoxLayout(LyricsOffset);
  LyricsOffsetLayout->setContentsMargins(0, 0, 0, 0);
  auto *LyricsOffsetSlider = new Slider(Qt::Horizontal);
  LyricsOffsetSlider->setObjectName("IslandLyricsOffsetMs");
  LyricsOffsetSlider->setAccessibleName(TranslateText("Lyrics offset"));
  LyricsOffsetSlider->setMinimumWidth(190);
  LyricsOffsetSlider->setRange(-3000, 3000);
  LyricsOffsetSlider->setValue(Options.LyricsOffsetMs);
  auto *LyricsOffsetValue = new StrongBodyLabel(
      QString::number(Options.LyricsOffsetMs) + " ms");
  LyricsOffsetValue->setObjectName("IslandLyricsOffsetValue");
  LyricsOffsetValue->setMinimumWidth(64);
  LyricsOffsetValue->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
  LyricsOffsetLayout->addWidget(LyricsOffsetSlider);
  LyricsOffsetLayout->addWidget(LyricsOffsetValue);
  AddVisualOption(Layout, "Lyrics offset",
                  "Positive values show lyrics ahead of playback.",
                  LyricsOffset);
  QObject::connect(LyricsOffsetSlider, &QSlider::valueChanged, Page,
      [Change, LyricsOffsetValue](int Value) {
        LyricsOffsetValue->setText(QString::number(Value) + " ms");
        Change("LyricsOffsetMs", Value);
      });
  auto *LyricsStatus = new StrongBodyLabel;
  LyricsStatus->setObjectName("IslandLyricsStatus");
  LyricsStatus->setWordWrap(true);
  AddVisualOption(Layout, "Lyrics connection",
                  "Current plugin and lyric-source status.", LyricsStatus);
  const auto SyncLyricsStatus = [&Island, LyricsStatus] {
    const QString Diagnostic = Island.LyricsDiagnostic();
    LyricsStatus->setText(Diagnostic.isEmpty()
                              ? TranslateText("Lyrics unavailable")
                              : TranslateText(Diagnostic));
  };
  SyncLyricsStatus();
  QObject::connect(&Island, &AegisNT::DynamicIsland::LyricsChanged,
                   Page, SyncLyricsStatus);
  AddSwitch("Expand on hover", "HoverExpand", Options.HoverExpand);
  AddSwitch("Keep expanded", "AlwaysExpanded", Options.AlwaysExpanded);
  AddSwitch("Usage history", "History", Options.History);
  AddSwitch("Island animation", "Motion", Options.Motion);

  auto *WorkspaceSettings = new VisualSettingsPanel(Page, "ImGui workspace");
  WorkspaceSettings->setObjectName("WorkspaceAppearanceDialog");
  auto *WorkspaceAppearanceLayout = WorkspaceSettings->AddTab("Appearance");
  auto *WorkspaceTablesLayout = WorkspaceSettings->AddTab("Visual.Tables");
  auto *WorkspaceMotionLayout = WorkspaceSettings->AddTab("Behavior");
  auto *WorkspaceConfigure = MakeButton(TranslateText("Visual.Configure"));
  AegisNT::SetLocalizedText(WorkspaceConfigure, "Visual.Configure");
  auto *WorkspaceRow = AddSettingRow(OverviewLayout, "ImGui workspace",
      "Visual.WorkspaceDescription", WorkspaceConfigure);
  WorkspaceRow->setProperty("ImGuiThemeOnly", true);
  QObject::connect(WorkspaceConfigure, &QPushButton::clicked, Page,
                   [WorkspaceSettings] { WorkspaceSettings->Present(); });
  Layout = WorkspaceAppearanceLayout;
  const auto WorkspaceStyle = ConfigurationSection("Visual").value("WorkspaceAppearance").toObject();
  const auto ChangeStyle = [SaveTimer](const QString &Key, const QJsonValue &Value) {
    if (!AegisNT::HasPremiumAccess())
      return;
    auto Values = ConfigurationSection("Visual").value("WorkspaceAppearance").toObject();
    Values.insert(Key, Value);
    SetConfigurationValueTransient("Visual", "WorkspaceAppearance", Values);
    SaveTimer->start();
  };
  auto *Accent = new ComboBox;
  Accent->setObjectName("WorkspaceAccent");
  Accent->setProperty("LanguageOriginal_items", QStringList{"Azure", "Violet", "Mint", "Amber"});
  for (const char *Name : {"Azure", "Violet", "Mint", "Amber"}) Accent->addItem(TranslateText(Name));
  Accent->setCurrentIndex(std::clamp(WorkspaceStyle.value("Accent").toInt(), 0, 3));
  AddVisualOption(Layout, "Accent palette", "", Accent);
  QObject::connect(Accent, &ComboBox::currentIndexChanged, Page,
      [ChangeStyle](int Value) { ChangeStyle("Accent", Value); });
  const auto AddWorkspaceSlider = [&](const char *Name, const char *Key, int Default, int Min, int Max, const char *Unit) {
    auto *Container = new QWidget;
    auto *Row = new QHBoxLayout(Container);
    Row->setContentsMargins(0, 0, 0, 0);
    auto *Control = new Slider(Qt::Horizontal);
    Control->setObjectName("Workspace" + QString::fromLatin1(Key));
    Control->setAccessibleName(TranslateText(Name));
    Control->setMinimumWidth(150);
    Control->setRange(Min, Max);
    Control->setValue(std::clamp(WorkspaceStyle.value(Key).toInt(Default), Min, Max));
    auto *Value = new StrongBodyLabel(QString::number(Control->value()) + Unit);
    Value->setMinimumWidth(54);
    Value->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    Row->addWidget(Control); Row->addWidget(Value);
    AddVisualOption(Layout, Name, "", Container);
    QObject::connect(Control, &QSlider::valueChanged, Page,
        [ChangeStyle, Key, Value, Unit](int Number) {
          if (!AegisNT::HasPremiumAccess())
            return;
          Value->setText(QString::number(Number) + Unit);
          ChangeStyle(Key, Number);
        });
  };
  AddWorkspaceSlider("Sidebar width", "SidebarWidth", 196, 180, 260, " px");
  AddWorkspaceSlider("Panel corners", "CardRadius", 12, 0, 14, " px");
  auto *Density = new ComboBox;
  Density->setObjectName("WorkspaceDensity");
  Density->setProperty("LanguageOriginal_items", QStringList{"Compact", "Comfortable", "Spacious"});
  for (const char *Name : {"Compact", "Comfortable", "Spacious"}) Density->addItem(TranslateText(Name));
  Density->setCurrentIndex(std::clamp(WorkspaceStyle.value("Density").toInt(1), 0, 2));
  AddVisualOption(Layout, "Row density", "", Density);
  QObject::connect(Density, &ComboBox::currentIndexChanged, Page,
      [ChangeStyle](int Value) { ChangeStyle("Density", Value); });
  const auto AddWorkspaceSwitch = [&](const char *Name, const char *Key, bool Default) {
    auto *Control = new SwitchButton;
    Control->setObjectName("Workspace" + QString::fromLatin1(Key));
    Control->setChecked(WorkspaceStyle.value(Key).toBool(Default));
    AddVisualOption(Layout, Name, "", Control);
    QObject::connect(Control, &SwitchButton::checkedChanged, Page,
        [ChangeStyle, Key](bool On) { ChangeStyle(Key, On); });
  };
  Layout = WorkspaceTablesLayout;
  AddWorkspaceSwitch("Alternating rows", "Stripes", true);
  AddWorkspaceSwitch("Row separators", "RowLines", true);
  AddWorkspaceSwitch("Column headers", "TableHeaders", true);
  AddWorkspaceSwitch("Full text on hover", "CellTooltips", true);
  AddWorkspaceSwitch("Row hover highlight", "RowHover", true);
  AddWorkspaceSwitch("Page descriptions", "ShowDescriptions", true);
  Layout = WorkspaceMotionLayout;
  AddWorkspaceSwitch("Transition effects", "Motion", true);
  auto *Duration = new Slider(Qt::Horizontal);
  Duration->setObjectName("WorkspaceDuration"); Duration->setMinimumWidth(190);
  Duration->setRange(80, 400); Duration->setValue(WorkspaceStyle.value("Duration").toInt(180));
  AddVisualOption(Layout, "Duration (ms)", "", Duration);
  QObject::connect(Duration, &QSlider::valueChanged, Page,
      [ChangeStyle](int Value) { ChangeStyle("Duration", Value); });

  QList<QWidget *> ImGuiThemeWidgets{WorkspaceRow};
  QList<QWidget *> PremiumWidgets;
  for (int Index = PremiumFeaturesStart; Index < OverviewLayout->count(); ++Index)
    if (auto *Widget = OverviewLayout->itemAt(Index)->widget())
      PremiumWidgets.append(Widget);
  const auto LastThemeRenderer = std::make_shared<int>(-1);
  const auto LastPremiumAccess = std::make_shared<int>(-1);
  const auto SyncImGuiThemeVisibility = [Page, ImGuiThemeWidgets, LastThemeRenderer,
      PremiumWidgets, PremiumNotice, LastPremiumAccess, SaveTimer, Toggle, &Island, SyncMode,
      ModuleListGuard, ModuleListToggle, IslandSettings, ListSettings, WorkspaceSettings,
      HudPreview] {
    const bool Premium = AegisNT::HasPremiumAccess();
    const int Choice = SettingsPageUsesImGui(Page) ? 1 : 0;
    if (*LastThemeRenderer == Choice && *LastPremiumAccess == int(Premium))
      return;
    *LastThemeRenderer = Choice;
    *LastPremiumAccess = int(Premium);
    PremiumNotice->setVisible(!Premium);
    for (auto *Widget : PremiumWidgets) {
      Widget->setEnabled(Premium);
      Widget->setVisible(Premium);
    }
    if (Premium)
      SyncMode();
    else {
      SaveTimer->stop();
      if (*HudPreview)
        (*HudPreview)->CancelAndClose();
      IslandSettings->reject();
      if (ListSettings)
        ListSettings->reject();
      WorkspaceSettings->reject();
    }
    {
      const QSignalBlocker Blocker(Toggle);
      Toggle->setChecked(Premium && Island.IsEnabled());
    }
    if (ModuleListToggle && ModuleListGuard) {
      const QSignalBlocker Blocker(ModuleListToggle);
      ModuleListToggle->setChecked(Premium && ModuleListGuard->IsRequestedEnabled());
    }
    for (auto *Widget : ImGuiThemeWidgets)
      Widget->setVisible(Premium && Choice == 1);
  };
  SyncImGuiThemeVisibility();
  // 解析父子关系后的最终主机，包括隐藏的 ImGui 控制器。
  QTimer::singleShot(0, Page, SyncImGuiThemeVisibility);
  const QPointer<QWidget> VisualAccessGuard(Page);
  AegisNT::ApplicationContext().AccountSessionListeners.push_back(
      [VisualAccessGuard, SyncImGuiThemeVisibility]() -> bool {
        if (!VisualAccessGuard)
          return false;
        SyncImGuiThemeVisibility();
        return true;
      });

  OverviewLayout->addStretch();
  auto *Scroll = new ScrollArea;
  Scroll->setObjectName("VisualScroll");
  ConfigureVisualScrollArea(Scroll, Page);
  new SettingsPageLayoutFilter(Scroll, Page, SyncImGuiThemeVisibility);
  auto *Wrapper = WrapPage(Scroll);
  SetVisualContainerTransparent(Wrapper);
  return Wrapper;
}
