// 视觉设置与桌面浮层共用状态，临时预览不改变常驻开关。
QWidget *CreateVisualPage(AegisNT::DynamicIsland &Island) {
  auto *Page = new AegisNT::PageBase(nullptr);
  Page->setObjectName("VisualContent");
  auto *Layout = Page->GetMainLayout();
  ConfigurePageLayout(Layout, 12);
  auto *PremiumNotice = AddSettingRow(Layout, "Premium required",
      "Visual features require Premium edition.", new StrongBodyLabel("Premium"));
  PremiumNotice->setProperty("PremiumNotice", "Visual");
  const int PremiumFeaturesStart = Layout->count();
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

  auto *Actions = new QWidget;
  auto *ActionLayout = new QHBoxLayout(Actions);
  ActionLayout->setContentsMargins(0, 0, 0, 0);
  auto *Preview = MakeButton("Preview for 5 seconds");
  Preview->setObjectName("IslandPreview");
  ActionLayout->addWidget(Preview);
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
                   });
  QObject::connect(&Island, &AegisNT::DynamicIsland::EnabledChanged, Toggle,
                   [Toggle](bool Enabled) {
                     const QSignalBlocker Blocker(Toggle);
                     Toggle->setChecked(Enabled && AegisNT::HasPremiumAccess());
                   });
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
  AddSettingRow(Layout, "Island size", "Scale the capsule, text and meters together.", SizeControl);
  QObject::connect(Size, &QSlider::valueChanged, Page, [Change, ScaleValue](int Value) {
    if (!AegisNT::HasPremiumAccess())
      return;
    ScaleValue->setText(QString::number(Value) + "%");
    Change("Scale", Value);
  });

  auto *Mode = new ComboBox;
  Mode->setObjectName("IslandCompactContent");
  Mode->setMinimumWidth(160);
  Mode->setProperty("LanguageOriginal_items", QStringList{"Clock", "CPU usage", "Memory usage", "Custom text"});
  Mode->addItem(TranslateText("Clock"), "clock");
  Mode->addItem(TranslateText("CPU usage"), "cpu");
  Mode->addItem(TranslateText("Memory usage"), "memory");
  Mode->addItem(TranslateText("Custom text"), "text");
  Mode->setCurrentIndex(static_cast<int>(Options.Compact));
  AddSettingRow(Layout, "Compact content", "Choose what stays visible when the island is collapsed.", Mode);

  auto *Seconds = new SwitchButton;
  Seconds->setObjectName("IslandShowSeconds");
  Seconds->setAccessibleName(TranslateText("Show seconds"));
  Seconds->setChecked(Options.Seconds);
  auto *SecondsRow = AddSettingRow(Layout, "Show seconds", "Use a clock with hours, minutes and seconds.", Seconds);
  QObject::connect(Seconds, &SwitchButton::checkedChanged, Page,
                   [Change](bool Checked) { Change("ShowSeconds", Checked); });

  auto *Custom = new LineEdit;
  Custom->setObjectName("IslandCustomText");
  Custom->setAccessibleName(TranslateText("Custom text"));
  Custom->setPlaceholderText("AegisNT");
  Custom->setMaxLength(AegisNT::IslandOptions::MaxTextLength);
  Custom->setMinimumWidth(190);
  Custom->setText(Options.Text);
  auto *TextRow = AddSettingRow(Layout, "Custom text", "Display a short message in the capsule.", Custom);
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
  auto *DetailLayout = new QHBoxLayout(Details);
  DetailLayout->setContentsMargins(0, 0, 0, 0);
  DetailLayout->setSpacing(12);
  const auto AddDetail = [DetailLayout, Change, Page](const char *Label, const char *Key, bool On) {
    auto *Box = new CheckBox;
    AegisNT::SetLocalizedText(Box, QString::fromLatin1(Label));
    Box->setObjectName("Island" + QString::fromLatin1(Key));
    Box->setChecked(On);
    DetailLayout->addWidget(Box);
    QObject::connect(Box, &QCheckBox::toggled, Page, [Change, Key](bool Checked) { Change(Key, Checked); });
  };
  AddDetail("Date", "ShowDate", Options.Date);
  AddDetail("CPU", "ShowCpu", Options.Cpu);
  AddDetail("Memory", "ShowMemory", Options.Memory);
  AddSettingRow(Layout, "Expanded content", "Choose the details shown on hover.", Details);

  const auto AddSwitch = [&](const char *Name, const char *Key, bool Value) {
    auto *Control = new SwitchButton;
    Control->setObjectName("Island" + QString::fromLatin1(Key));
    Control->setChecked(Value);
    AddSettingRow(Layout, Name, "", Control);
    QObject::connect(Control, &SwitchButton::checkedChanged, Page,
        [Change, Key](bool On) { Change(Key, On); });
  };
  const auto AddSlider = [&](const char *Name, const char *Key, int Value, int Min, int Max) {
    auto *Control = new Slider(Qt::Horizontal);
    Control->setObjectName("Island" + QString::fromLatin1(Key));
    Control->setMinimumWidth(190);
    Control->setRange(Min, Max); Control->setValue(Value);
    AddSettingRow(Layout, Name, "", Control);
    QObject::connect(Control, &QSlider::valueChanged, Page,
        [Change, Key, Control](int Value) {
          if (!AegisNT::HasPremiumAccess())
            return;
          Control->setToolTip(QString::number(Value));
          Change(Key, Value);
        });
  };
  auto *Alignment = new ComboBox;
  Alignment->setObjectName("IslandAlignment");
  Alignment->setProperty("LanguageOriginal_items", QStringList{"Left", "Center", "Right"});
  for (const char *Name : {"Left", "Center", "Right"}) Alignment->addItem(TranslateText(Name));
  Alignment->setCurrentIndex(Options.Alignment);
  AddSettingRow(Layout, "Island placement", "", Alignment);
  QObject::connect(Alignment, &ComboBox::currentIndexChanged, Page,
      [Change](int Value) { Change("Alignment", Value); });
  AddSlider("Top margin", "Margin", Options.Margin, 0, 160);
  AddSlider("Opacity", "Opacity", Options.Opacity, 40, 100);
  AddSwitch("Expand on hover", "HoverExpand", Options.HoverExpand);
  AddSwitch("Keep expanded", "AlwaysExpanded", Options.AlwaysExpanded);
  AddSwitch("Usage history", "History", Options.History);
  AddSwitch("Island animation", "Motion", Options.Motion);

  const int WorkspaceThemeStart = Layout->count();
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
  AddSettingRow(Layout, "Accent palette", "ImGui workspace", Accent);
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
    AddSettingRow(Layout, Name, "ImGui workspace", Container);
    QObject::connect(Control, &QSlider::valueChanged, Page,
        [ChangeStyle, Key, Value, Unit](int Number) {
          if (!AegisNT::HasPremiumAccess())
            return;
          Value->setText(QString::number(Number) + Unit);
          ChangeStyle(Key, Number);
        });
  };
  AddWorkspaceSlider("Sidebar width", "SidebarWidth", 220, 180, 260, " px");
  AddWorkspaceSlider("Panel corners", "CardRadius", 10, 0, 14, " px");
  auto *Density = new ComboBox;
  Density->setObjectName("WorkspaceDensity");
  Density->setProperty("LanguageOriginal_items", QStringList{"Compact", "Comfortable", "Spacious"});
  for (const char *Name : {"Compact", "Comfortable", "Spacious"}) Density->addItem(TranslateText(Name));
  Density->setCurrentIndex(std::clamp(WorkspaceStyle.value("Density").toInt(1), 0, 2));
  AddSettingRow(Layout, "Row density", "ImGui workspace", Density);
  QObject::connect(Density, &ComboBox::currentIndexChanged, Page,
      [ChangeStyle](int Value) { ChangeStyle("Density", Value); });
  const auto AddWorkspaceSwitch = [&](const char *Name, const char *Key, bool Default) {
    auto *Control = new SwitchButton;
    Control->setObjectName("Workspace" + QString::fromLatin1(Key));
    Control->setChecked(WorkspaceStyle.value(Key).toBool(Default));
    AddSettingRow(Layout, Name, "ImGui workspace", Control);
    QObject::connect(Control, &SwitchButton::checkedChanged, Page,
        [ChangeStyle, Key](bool On) { ChangeStyle(Key, On); });
  };
  AddWorkspaceSwitch("Alternating rows", "Stripes", true);
  AddWorkspaceSwitch("Row separators", "RowLines", true);
  AddWorkspaceSwitch("Column headers", "TableHeaders", true);
  AddWorkspaceSwitch("Full text on hover", "CellTooltips", true);
  AddWorkspaceSwitch("Row hover highlight", "RowHover", true);
  AddWorkspaceSwitch("Page descriptions", "ShowDescriptions", true);
  AddWorkspaceSwitch("Transition effects", "Motion", true);
  auto *Duration = new Slider(Qt::Horizontal);
  Duration->setObjectName("WorkspaceDuration"); Duration->setMinimumWidth(190);
  Duration->setRange(80, 400); Duration->setValue(WorkspaceStyle.value("Duration").toInt(180));
  AddSettingRow(Layout, "Duration (ms)", "ImGui workspace", Duration);
  QObject::connect(Duration, &QSlider::valueChanged, Page,
      [ChangeStyle](int Value) { ChangeStyle("Duration", Value); });

  QList<QWidget *> ImGuiThemeWidgets;
  for (int Index = WorkspaceThemeStart; Index < Layout->count(); ++Index) {
    if (auto *Widget = Layout->itemAt(Index)->widget()) {
      Widget->setProperty("ImGuiThemeOnly", true);
      ImGuiThemeWidgets.append(Widget);
    }
  }
  QList<QWidget *> PremiumWidgets;
  for (int Index = PremiumFeaturesStart; Index < Layout->count(); ++Index)
    if (auto *Widget = Layout->itemAt(Index)->widget())
      PremiumWidgets.append(Widget);
  const auto LastThemeRenderer = std::make_shared<int>(-1);
  const auto LastPremiumAccess = std::make_shared<int>(-1);
  const auto SyncImGuiThemeVisibility = [Page, ImGuiThemeWidgets, LastThemeRenderer,
      PremiumWidgets, PremiumNotice, LastPremiumAccess, SaveTimer, Toggle, &Island, SyncMode] {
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
    else
      SaveTimer->stop();
    {
      const QSignalBlocker Blocker(Toggle);
      Toggle->setChecked(Premium && Island.IsEnabled());
    }
    for (auto *Widget : ImGuiThemeWidgets)
      Widget->setVisible(Premium && Choice == 1);
  };
  SyncImGuiThemeVisibility();
  // Resolve the final host after parenting, including hidden ImGui controllers.
  QTimer::singleShot(0, Page, SyncImGuiThemeVisibility);
  const QPointer<QWidget> VisualAccessGuard(Page);
  AegisNT::ApplicationContext().AccountSessionListeners.push_back(
      [VisualAccessGuard, SyncImGuiThemeVisibility]() -> bool {
        if (!VisualAccessGuard)
          return false;
        SyncImGuiThemeVisibility();
        return true;
      });

  Layout->addStretch();
  auto *Scroll = new ScrollArea;
  InstallFluentScrollBar(Scroll, Qt::Vertical);
  Scroll->setWidgetResizable(true);
  Scroll->setFrameShape(QFrame::NoFrame);
  Scroll->viewport()->setAutoFillBackground(false);
  Scroll->setWidget(Page);
  new SettingsPageLayoutFilter(Scroll, Page, SyncImGuiThemeVisibility);
  return WrapPage(Scroll);
}
