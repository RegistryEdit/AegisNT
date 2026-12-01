// ============================================================
// 设置页：应用/主题/语言/托盘/驱动与模块路径等全局配置，
// 修改即时生效并持久化到 Data/Config.json。
// ============================================================
static bool SettingsPageUsesImGui(QWidget *Content) {
  if (!AegisNT::HasPremiumAccess())
    return true;
  if (auto *Renderer = Content->findChild<ComboBox *>("InterfaceRenderer"))
    return Renderer->currentIndex() == 1;
  // Bridged pages are parented after their factory returns. Their owner is
  // authoritative even before a renderer switch has persisted its setting.
  for (auto *Parent = Content; Parent; Parent = Parent->parentWidget())
    if (Parent->property("NlPageControllerOwner").value<QObject *>())
      return true;
  return ConfigurationValue("Application", "InterfaceRenderer", "ImGui") == "ImGui";
}

class SettingsPageLayoutFilter final : public QObject {
public:
  SettingsPageLayoutFilter(QScrollArea *Scroll, QWidget *Content,
                          std::function<void()> SyncRenderer = {})
      : QObject(Scroll), Content(Content), Viewport(Scroll->viewport()),
        SyncRenderer(std::move(SyncRenderer)) {
    Viewport->installEventFilter(this);
    Content->installEventFilter(this);
    if (auto *Renderer = Content->findChild<ComboBox *>("InterfaceRenderer"))
      Renderer->installEventFilter(this);
  }
protected:
  bool eventFilter(QObject *Object, QEvent *Event) override {
    // Renderer switches can restore the selector with signals blocked (for
    // example when DirectX initialization fails). Sync those changes on show
    // or paint as well as the normal currentIndexChanged path.
    if (SyncRenderer && (Event->type() == QEvent::Show ||
                         Event->type() == QEvent::Paint))
      SyncRenderer();
    if (Object == Viewport &&
        (Event->type() == QEvent::Resize || Event->type() == QEvent::Show)) {
      const bool Compact = Viewport->width() < 640;
      if (!LastCompact.has_value() || *LastCompact != Compact) {
        LastCompact = Compact;
        for (auto *Row : Content->findChildren<QFrame *>("settingRow"))
          if (auto *Box = qobject_cast<QBoxLayout *>(Row->layout()))
            Box->setDirection(Compact ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
      }
    }
    return false;
  }
private:
  QWidget *Content;
  QWidget *Viewport;
  std::function<void()> SyncRenderer;
  std::optional<bool> LastCompact;
};

QWidget *CreateSettingsPage() {
  auto *Content = new AegisNT::PageBase(nullptr);
  Content->setObjectName("SettingsContent");
  auto *Layout = static_cast<AegisNT::PageBase *>(Content)->GetMainLayout();
  Layout->setContentsMargins(0, 0, 0, 0);
  Layout->setSpacing(12);
  const auto ThemeUiSyncing = std::make_shared<bool>(false);

  const auto AddSection = [Layout](const QString &Title) {
    auto *Label = MakeLabel(Title, 15, KAccent, QFont::DemiBold);
    Label->setContentsMargins(2, 10, 0, 2);
    Layout->addWidget(Label);
  };

  const auto AddSetting = [Layout](const QString &Title, const QString &Description,
                                   QWidget *Control) {
    return AddSettingRow(Layout, Title, Description, Control);
  };

  AddSection("Interface");
  auto *Renderer = new ComboBox;
  Renderer->setObjectName("InterfaceRenderer");
  Renderer->addItems({"Qt", "ImGui"});
  Renderer->setMinimumWidth(154);
  Renderer->setCurrentIndex(!AegisNT::HasPremiumAccess() ||
      ConfigurationValue("Application", "InterfaceRenderer", "ImGui").toString() == "ImGui" ? 1 : 0);
  Renderer->setEnabled(AegisNT::HasPremiumAccess());
  AddSetting("Interface renderer", "Choose the main window interface.", Renderer);
  auto *RendererAccessNotice = AddSetting("Premium required",
      "The Qt interface requires Premium edition.", new StrongBodyLabel("Premium"));
  RendererAccessNotice->setProperty("PremiumNotice", "QtRenderer");
  RendererAccessNotice->setVisible(!AegisNT::HasPremiumAccess());
  QObject::connect(Renderer, &ComboBox::currentIndexChanged, Content,
                   [Content, Renderer](int Index) {
                     if (Index != 0 || AegisNT::HasPremiumAccess())
                       return;
                     {
                       const QSignalBlocker Blocker(Renderer);
                       Renderer->setCurrentIndex(1);
                     }
                     ShowWarningNotice(Content, "Premium required",
                                       "The Qt interface requires Premium edition.");
                   });

  AddSection("Language");

  auto *Language = new ComboBox;
  Language->setObjectName("SettingsLanguage");
  Language->addItems({"English", "Chinese"});
  Language->setItemData(0, "en_US", Qt::UserRole);
  Language->setItemData(1, "zh_CN", Qt::UserRole);
  Language->setProperty("LanguageOriginal_items",
                        QStringList{"English", "Chinese"});
  Language->setProperty("ApplicationLanguageSelector", true);
  Language->setItemText(0, TranslateText("English"));
  Language->setItemText(1, TranslateText("Chinese"));
  Language->setCurrentIndex(ActiveLanguage == "zh_CN" ? 1 : 0);
  Language->setMinimumWidth(154);
  AddSetting("Display language",
             "Choose the language used by the application interface.",
             Language);
  QObject::connect(
      Language, &ComboBox::currentIndexChanged, Content,
      [Content, Language](int Index) {
        const QString LanguageCode =
            Language->itemData(Index, Qt::UserRole).toString() == "zh_CN"
                ? "zh_CN"
                : "en_US";
        SetConfigurationValue("Application", "Language", LanguageCode);
        ApplyApplicationLanguage(LanguageCode);
        {
          const QSignalBlocker Blocker(Language);
          Language->setItemText(0, TranslateText("English"));
          Language->setItemText(1, TranslateText("Chinese"));
          Language->setCurrentIndex(-1);
          Language->setCurrentIndex(LanguageCode == "zh_CN" ? 1 : 0);
          Language->update();
        }
        ShowSuccessNotice(Content, TranslateText("Settings"),
                          TranslateText("Display language updated."));
      });

  const int QtThemeStart = Layout->count();
  AddSection("Theme");

  const auto ThemeColorButtons =
      std::make_shared<QMap<QString, PushButton *>>();
  const auto SyncThemeColorButtons = std::make_shared<std::function<void()>>();

  auto *DarkMode = new SwitchButton;
  DarkMode->setObjectName("SettingsDarkMode");
  DarkMode->setChecked(
      ConfigurationValue("Theme", "DarkMode", KDefaultThemeDarkMode).toBool());
  AddSetting("Dark mode", "Switch between the light and dark QFluent themes.",
             DarkMode);
  QObject::connect(DarkMode, &SwitchButton::checkedChanged, Content,
                   [Content, ThemeUiSyncing, SyncThemeColorButtons](bool Checked) {
                     if (*ThemeUiSyncing || !AegisNT::HasPremiumAccess())
                       return;
                     QJsonObject ThemeObject = ConfigurationSection("Theme");
                     SyncThemeDefaultsForMode(ThemeObject, Checked);
                     Configuration.insert("Theme", ThemeObject);
                     if (*SyncThemeColorButtons)
                       (*SyncThemeColorButtons)();
                     QueueThemeApply(Content->window(), true, true);
                   });

  auto *ThemePreset = new ComboBox;
  for (const auto &Preset : BuiltInThemePresets())
    ThemePreset->addItem(QString::fromLatin1(Preset.Label), QString::fromLatin1(Preset.Id));
  ThemePreset->addItem("Custom", QString::fromLatin1(KCustomThemePreset));
  ThemePreset->setMinimumWidth(170);
  const auto PresetIndexForId = [ThemePreset](const QString &Id) {
    return std::max(0, ThemePreset->findData(Id));
  };
  ThemePreset->setCurrentIndex(PresetIndexForId(
      NormalizeThemePresetId(
          ConfigurationValue("Theme", "Preset", KDefaultThemePreset)
              .toString())));
  AddSetting("Preset theme", "Apply a color palette or an animated theme.", ThemePreset);
  auto *BackgroundMaterial = new ComboBox;
  BackgroundMaterial->setObjectName("SettingsBackgroundMaterial");
  BackgroundMaterial->addItems({"Off", "Mica", "Acrylic", "Liquid glass"});
  BackgroundMaterial->setCurrentIndex(
      std::clamp(ConfigurationValue("Theme", "BackgroundMaterial",
                                    KDefaultThemeBackgroundMaterial)
                     .toInt(),
                 0, 3));
  BackgroundMaterial->setMinimumWidth(174);
  auto *MaterialRow = AddSetting("Background material",
             "Choose a Mica, Acrylic or Liquid glass background.",
             BackgroundMaterial);
  QObject::connect(BackgroundMaterial, &ComboBox::currentIndexChanged, Content,
                   [Content, ThemeUiSyncing](int Index) {
                     if (*ThemeUiSyncing || !AegisNT::HasPremiumAccess())
                       return;
                     SetConfigurationValueTransient(
                         "Theme", "BackgroundMaterial", Index);
                     QueueThemeApply(Content->window(), true, true);
                   });

  auto *BackgroundAnimation = new SwitchButton;
  BackgroundAnimation->setObjectName("SettingsBackgroundAnimation");
  BackgroundAnimation->setChecked(ConfigurationValue("Theme", "BackgroundAnimation", true).toBool());
  auto *AnimationRow = AddSetting("Background animation", "Animate the selected theme.",
                                  BackgroundAnimation);
  const auto SyncShaderControls = [Renderer, MaterialRow, AnimationRow] {
    const bool Active = ConfiguredShaderStyle() != ThemeShaders::Style::Plain;
    const bool QtThemeVisible = AegisNT::HasPremiumAccess() && Renderer->currentIndex() == 0;
    MaterialRow->setVisible(QtThemeVisible && !Active);
    AnimationRow->setVisible(QtThemeVisible && Active);
  };
  SyncShaderControls();
  QObject::connect(BackgroundAnimation, &SwitchButton::checkedChanged, Content,
                   [Content, ThemeUiSyncing](bool Checked) {
                     if (*ThemeUiSyncing || !AegisNT::HasPremiumAccess())
                       return;
                     SetConfigurationValueTransient("Theme", "BackgroundAnimation", Checked);
                     QueueThemeApply(Content->window(), true, true);
                   });
  QObject::connect(
      ThemePreset, &ComboBox::currentIndexChanged, Content,
      [Content, DarkMode, ThemePreset, PresetIndexForId, SyncShaderControls,
       ThemeUiSyncing, SyncThemeColorButtons](int Index) {
        if (*ThemeUiSyncing || !AegisNT::HasPremiumAccess())
          return;
        const QString PresetId = ThemePreset->itemData(Index).toString();
        if (PresetId.isEmpty())
          return;
        if (PresetId == "custom") {
          *ThemeUiSyncing = true;
          const QSignalBlocker BlockPreset(ThemePreset);
          ThemePreset->setCurrentIndex(PresetIndexForId(
              NormalizeThemePresetId(
                  ConfigurationValue("Theme", "Preset", KDefaultThemePreset)
                      .toString())));
          *ThemeUiSyncing = false;
          return;
        }
        QJsonObject ThemeObject = ConfigurationSection("Theme");
        ApplyThemePreset(ThemeObject, PresetId, DarkMode->isChecked());
        Configuration.insert("Theme", ThemeObject);
        SyncShaderControls();
        if (*SyncThemeColorButtons)
          (*SyncThemeColorButtons)();
        QueueThemeApply(Content->window(), true, true);
      });

  auto *WallpaperControl = new QWidget;
  auto *WallpaperLayout = new QHBoxLayout(WallpaperControl);
  WallpaperLayout->setContentsMargins(0, 0, 0, 0);
  auto *WallpaperPath = new LineEdit;
  WallpaperPath->setReadOnly(true);
  WallpaperPath->setMinimumWidth(280);
  WallpaperPath->setPlaceholderText("No wallpaper selected");
  WallpaperPath->setText(
      ConfigurationValue("Theme", "WallpaperPath", "").toString());
  auto *SelectWallpaper = new PushButton("Browse", Fluent::IconType::FOLDER);
  auto *ClearWallpaper = MakeButton("Clear");
  ClearWallpaper->setEnabled(!WallpaperPath->text().isEmpty());
  WallpaperLayout->addWidget(WallpaperPath, 1);
  WallpaperLayout->addWidget(SelectWallpaper);
  WallpaperLayout->addWidget(ClearWallpaper);
  AddSetting("Wallpaper",
             "Display a local image behind the window background and large "
             "panel layers.",
             WallpaperControl);
  QObject::connect(
      SelectWallpaper, &QPushButton::clicked, Content,
      [Content, WallpaperPath, ClearWallpaper] {
        if (!AegisNT::HasPremiumAccess())
          return;
        const QString Path = FluentFileDialog::getOpenFileName(
            Content->window(), "Select wallpaper", WallpaperPath->text(),
            "Images (*.png *.jpg *.jpeg *.bmp *.webp);;All files (*.*)");
        if (Path.isEmpty() || !AegisNT::HasPremiumAccess())
          return;
        const QString AbsolutePath =
            QDir::toNativeSeparators(QFileInfo(Path).absoluteFilePath());
        SetConfigurationValueTransient("Theme", "WallpaperPath", AbsolutePath);
        WallpaperPath->setText(AbsolutePath);
        ClearWallpaper->setEnabled(true);
        QueueThemeApply(Content->window(), true, true);
      });
  QObject::connect(ClearWallpaper, &QPushButton::clicked, Content,
                   [Content, WallpaperPath, ClearWallpaper] {
                     if (!AegisNT::HasPremiumAccess())
                       return;
                     SetConfigurationValueTransient("Theme", "WallpaperPath",
                                                    "");
                     WallpaperPath->clear();
                     ClearWallpaper->setEnabled(false);
                     QueueThemeApply(Content->window(), true, true);
                   });

  auto *WallpaperMode = new ComboBox;
  WallpaperMode->addItems({"Fill", "Fit", "Stretch", "Tile"});
  WallpaperMode->setCurrentIndex(std::clamp(
      ConfigurationValue("Theme", "WallpaperMode", 0).toInt(), 0, 3));
  WallpaperMode->setMinimumWidth(154);
  AddSetting("Wallpaper mode",
             "Choose how the image is fitted to the application window.",
             WallpaperMode);
  QObject::connect(WallpaperMode, &ComboBox::currentIndexChanged, Content,
                   [Content, ThemeUiSyncing](int Index) {
                     if (*ThemeUiSyncing || !AegisNT::HasPremiumAccess())
                       return;
                     SetConfigurationValueTransient("Theme", "WallpaperMode",
                                                    Index);
                     QueueThemeApply(Content->window(), true, true);
                   });

  const auto UpdateColorButton = [](PushButton *Button, const QColor &Color) {
    QPixmap Swatch(16, 16);
    Swatch.fill(Color);
    Button->setIcon(QIcon(Swatch));
    Button->setIconSize(QSize(16, 16));
    Button->setText(Color.name(QColor::HexRgb).toUpper());
  };
  const auto ResolveThemeColor = [](const QString &Key) -> QColor {
    const ThemePalette Palette = CurrentThemePalette();
    if (Key == "AccentColor")
      return Palette.Accent;
    if (Key == "AccentHoverColor")
      return Palette.AccentHover;
    if (Key == "AccentPressedColor")
      return Palette.AccentPressed;
    if (Key == "PageBackgroundColor")
      return Palette.PageBackground;
    if (Key == "CardSurfaceColor")
      return Palette.CardSurface;
    if (Key == "SurfaceElevatedColor")
      return Palette.ElevatedSurface;
    if (Key == "SurfaceSunkenColor")
      return Palette.SunkenSurface;
    if (Key == "InputSurfaceColor")
      return Palette.InputSurface;
    if (Key == "TableSurfaceColor")
      return Palette.TableSurface;
    if (Key == "PopupSurfaceColor")
      return Palette.PopupSurface;
    if (Key == "BorderColor")
      return Palette.Border;
    if (Key == "DividerColor")
      return Palette.Divider;
    if (Key == "TextColor")
      return Palette.Text;
    if (Key == "MutedTextColor")
      return Palette.MutedText;
    if (Key == "SelectionTextColor")
      return Palette.SelectionText;
    if (Key == "DangerColor")
      return Palette.Danger;
    if (Key == "WarningColor")
      return Palette.Warning;
    if (Key == "SuccessColor")
      return Palette.Success;
    return QColor();
  };
  const auto AddColorSetting = [AddSetting, Content, UpdateColorButton,
                                ThemeUiSyncing, ThemePreset,
                                PresetIndexForId](const QString &Title,
                                                const QString &Description,
                                                const QString &Key,
                                                const QColor &Fallback) {
    const QColor CurrentColor = ConfiguredColor(Key, Fallback);
    auto *ColorButton =
        new PushButton(CurrentColor.name(QColor::HexRgb).toUpper());
    ColorButton->setMinimumWidth(154);
    ColorButton->setMinimumHeight(36);
    ColorButton->setStyleSheet(
        "PushButton { padding-left: 12px; padding-right: 14px; }");
    UpdateColorButton(ColorButton, CurrentColor);
    AddSetting(Title, Description, ColorButton);
    QObject::connect(
        ColorButton, &QPushButton::clicked, Content,
        [Content, ColorButton, UpdateColorButton, Key, Fallback, Title,
         ThemeUiSyncing, ThemePreset, PresetIndexForId] {
          if (*ThemeUiSyncing || !AegisNT::HasPremiumAccess())
            return;
          ColorDialog Dialog(ConfiguredColor(Key, Fallback), "Select " + Title,
                             Content->window(), true);
          const QMap<QString, QString> ColorDialogTranslations{
              {QStringLiteral("\u7f16\u8f91\u989c\u8272"), "Edit color"},
              {QStringLiteral("\u65b0\u989c\u8272"), "New color"},
              {QStringLiteral("\u539f\u989c\u8272"), "Original color"},
              {QStringLiteral("\u5f53\u524d\u989c\u8272"), "Current color"},
              {QStringLiteral("\u7ea2\u8272"), "Red"},
              {QStringLiteral("\u7eff\u8272"), "Green"},
              {QStringLiteral("\u84dd\u8272"), "Blue"},
              {QStringLiteral("\u4e0d\u900f\u660e\u5ea6"), "Opacity"},
              {QStringLiteral("\u900f\u660e\u5ea6"), "Opacity"},
              {QStringLiteral("\u900f\u660e"), "Opacity"},
              {QStringLiteral("\u786e\u5b9a"), "OK"},
              {QStringLiteral("\u53d6\u6d88"), "Cancel"},
          };
          const auto TranslateColorDialog = [&Dialog,
                                             &ColorDialogTranslations] {
            for (QLabel *Label : Dialog.findChildren<QLabel *>()) {
              const auto It =
                  ColorDialogTranslations.constFind(Label->text().trimmed());
              if (It != ColorDialogTranslations.cend())
                Label->setText(*It);
            }
            for (QAbstractButton *Button :
                 Dialog.findChildren<QAbstractButton *>()) {
              const auto It =
                  ColorDialogTranslations.constFind(Button->text().trimmed());
              if (It != ColorDialogTranslations.cend())
                Button->setText(*It);
            }
          };
          TranslateColorDialog();
          QTimer::singleShot(0, &Dialog, TranslateColorDialog);
          if (Dialog.exec() != QDialog::Accepted || !AegisNT::HasPremiumAccess())
            return;
          const QColor Selected = Dialog.color();
          QJsonObject ThemeObject = ConfigurationSection("Theme");
          ThemeObject.insert(Key, Selected.name(QColor::HexRgb).toUpper());
          ThemeObject.insert("Preset", KCustomThemePreset);
          Configuration.insert("Theme", ThemeObject);
          UpdateColorButton(ColorButton, Selected);
          *ThemeUiSyncing = true;
          const QSignalBlocker BlockPreset(ThemePreset);
          ThemePreset->setCurrentIndex(PresetIndexForId("custom"));
          *ThemeUiSyncing = false;
          QueueThemeApply(Content->window(), true, true);
        });
    return ColorButton;
  };

  AddSection("Theme preview");
  auto *PreviewCard = new LiquidGlassFrame;
  PreviewCard->EnableHighlight();
  PreviewCard->setObjectName("ThemePreviewCard");
  auto *PreviewLayout = new QVBoxLayout(PreviewCard);
  PreviewLayout->setContentsMargins(16, 16, 16, 16);
  PreviewLayout->setSpacing(12);
  auto *PreviewNav = new QFrame;
  PreviewNav->setObjectName("ThemePreviewNavItem");
  auto *PreviewNavLayout = new QHBoxLayout(PreviewNav);
  PreviewNavLayout->setContentsMargins(12, 8, 12, 8);
  PreviewNavLayout->addWidget(
      MakeLabel("Navigation item", 11, KTextPrimary, QFont::DemiBold));
  PreviewNavLayout->addStretch();
  PreviewNavLayout->addWidget(MakeLabel("Active", 10, KTextMuted));
  PreviewLayout->addWidget(PreviewNav);
  auto *PreviewRow = new QFrame;
  PreviewRow->setObjectName("ThemePreviewTableRow");
  auto *PreviewRowLayout = new QHBoxLayout(PreviewRow);
  PreviewRowLayout->setContentsMargins(12, 8, 12, 8);
  PreviewRowLayout->addWidget(
      MakeLabel("Table row / entry", 10, KTextPrimary, QFont::Normal), 1);
  auto *Good = new QFrame;
  Good->setObjectName("ThemePreviewStatusGood");
  Good->setFixedSize(44, 24);
  auto *Warn = new QFrame;
  Warn->setObjectName("ThemePreviewStatusWarn");
  Warn->setFixedSize(44, 24);
  auto *Danger = new QFrame;
  Danger->setObjectName("ThemePreviewStatusDanger");
  Danger->setFixedSize(44, 24);
  PreviewRowLayout->addWidget(Good);
  PreviewRowLayout->addWidget(Warn);
  PreviewRowLayout->addWidget(Danger);
  PreviewLayout->addWidget(PreviewRow);
  auto *PreviewControls = new QHBoxLayout;
  PreviewControls->setContentsMargins(0, 0, 0, 0);
  PreviewControls->setSpacing(8);
  auto *PreviewInput = new LineEdit;
  PreviewInput->setPlaceholderText("Input field");
  auto *PreviewButton = MakeButton("Primary", true);
  auto *PreviewGhost = MakeButton("Secondary");
  PreviewControls->addWidget(PreviewInput, 1);
  PreviewControls->addWidget(PreviewGhost);
  PreviewControls->addWidget(PreviewButton);
  PreviewLayout->addLayout(PreviewControls);
  Layout->addWidget(PreviewCard);

  const auto RegisterColorSetting =
      [&](const QString &Title, const QString &Description, const QString &Key,
          const QColor &Fallback) -> PushButton * {
    PushButton *Button = AddColorSetting(Title, Description, Key, Fallback);
    ThemeColorButtons->insert(Key, Button);
    return Button;
  };
  *SyncThemeColorButtons = [ThemeColorButtons, UpdateColorButton,
                            ResolveThemeColor] {
    for (auto It = ThemeColorButtons->begin(); It != ThemeColorButtons->end();
         ++It)
      UpdateColorButton(It.value(), ResolveThemeColor(It.key()));
  };

  AddSection("Brand colors");
  auto *AccentColor = RegisterColorSetting(
      "Accent", "Primary brand color for selected navigation and main actions.",
      "AccentColor", ResolveThemeColor("AccentColor"));
  auto *AccentHoverColor = RegisterColorSetting(
      "Accent hover", "Hover state for primary interactive elements.",
      "AccentHoverColor", ResolveThemeColor("AccentHoverColor"));
  auto *AccentPressedColor = RegisterColorSetting(
      "Accent pressed", "Pressed state for primary interactive elements.",
      "AccentPressedColor", ResolveThemeColor("AccentPressedColor"));

  AddSection("Background layers");
  auto *PageBackgroundColor = RegisterColorSetting(
      "Page background", "Window content background under panels.",
      "PageBackgroundColor", ResolveThemeColor("PageBackgroundColor"));
  auto *CardSurfaceColor = RegisterColorSetting(
      "Card background", "Primary card and panel surface.", "CardSurfaceColor",
      ResolveThemeColor("CardSurfaceColor"));
  auto *ElevatedSurfaceColor = RegisterColorSetting(
      "Elevated surface", "Dialogs, previews, and higher-level panels.",
      "SurfaceElevatedColor", ResolveThemeColor("SurfaceElevatedColor"));
  auto *SunkenSurfaceColor = RegisterColorSetting(
      "Sunken surface", "Header, separators, and recessed layers.",
      "SurfaceSunkenColor", ResolveThemeColor("SurfaceSunkenColor"));
  auto *InputSurfaceColor = RegisterColorSetting(
      "Input background", "Line edit, combo, and editor backgrounds.",
      "InputSurfaceColor", ResolveThemeColor("InputSurfaceColor"));
  auto *TableSurfaceColor = RegisterColorSetting(
      "Table background", "List and table rows without wallpaper bleed.",
      "TableSurfaceColor", ResolveThemeColor("TableSurfaceColor"));
  auto *PopupSurfaceColor = RegisterColorSetting(
      "Popup background", "Menu, preview, and floating surface background.",
      "PopupSurfaceColor", ResolveThemeColor("PopupSurfaceColor"));
  auto *BorderColor =
      RegisterColorSetting("Border", "Primary outline for cards and controls.",
                           "BorderColor", ResolveThemeColor("BorderColor"));
  auto *DividerColor =
      RegisterColorSetting("Divider", "Subtle separators and table grid lines.",
                           "DividerColor", ResolveThemeColor("DividerColor"));

  AddSection("Text layers");
  auto *TextColor = RegisterColorSetting(
      "Primary text", "Main labels, values, and control text.", "TextColor",
      ResolveThemeColor("TextColor"));
  auto *MutedColor = RegisterColorSetting(
      "Secondary text", "Descriptions, status text, and placeholders.",
      "MutedTextColor", ResolveThemeColor("MutedTextColor"));
  auto *SelectionTextColor = RegisterColorSetting(
      "Selected text", "Text color shown over accent selections.",
      "SelectionTextColor", ResolveThemeColor("SelectionTextColor"));

  AddSection("Feedback colors");
  auto *DangerColor =
      RegisterColorSetting("Danger", "Destructive operations and alert states.",
                           "DangerColor", ResolveThemeColor("DangerColor"));
  auto *WarningColor =
      RegisterColorSetting("Warning", "Caution states and degraded status.",
                           "WarningColor", ResolveThemeColor("WarningColor"));
  auto *SuccessColor =
      RegisterColorSetting("Success", "Healthy state and successful actions.",
                           "SuccessColor", ResolveThemeColor("SuccessColor"));
  const auto AddThemeSlider =
      [AddSetting, Content, ThemeUiSyncing](
          const QString &Title, const QString &Description, const QString &Key,
          int Minimum, int Maximum, int DefaultValue, const QString &Suffix) {
        auto *Control = new QWidget;
        auto *ControlLayout = new QHBoxLayout(Control);
        ControlLayout->setContentsMargins(0, 0, 0, 0);
        auto *ValueSlider = new Slider(Qt::Horizontal);
        ValueSlider->setObjectName(Key);
        ValueSlider->setRange(Minimum, Maximum);
        ValueSlider->setValue(
            std::clamp(ConfigurationValue("Theme", Key, DefaultValue).toInt(),
                       Minimum, Maximum));
        ValueSlider->setMinimumWidth(220);
        auto *ValueLabel =
            new StrongBodyLabel(QString::number(ValueSlider->value()) + Suffix);
        ValueLabel->setMinimumWidth(58);
        ValueLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        ControlLayout->addWidget(ValueSlider);
        ControlLayout->addWidget(ValueLabel);
        AddSetting(Title, Description, Control);
        auto *PreviewTimer = new QTimer(ValueSlider);
        PreviewTimer->setSingleShot(true);
        PreviewTimer->setInterval(60);
        auto *SaveTimer = new QTimer(ValueSlider);
        SaveTimer->setSingleShot(true);
        SaveTimer->setInterval(250);
        QObject::connect(PreviewTimer, &QTimer::timeout, Content,
                         [Content, ThemeUiSyncing] {
                           if (*ThemeUiSyncing || !AegisNT::HasPremiumAccess())
                             return;
                           QueueThemeApply(Content->window(), false, true);
                         });
        QObject::connect(SaveTimer, &QTimer::timeout, Content,
                         [] {
                           if (AegisNT::HasPremiumAccess())
                             SaveConfiguration();
                         });
        QObject::connect(ValueSlider, &QSlider::valueChanged, Content,
                         [ValueLabel, Key, Suffix, PreviewTimer, SaveTimer,
                          ThemeUiSyncing](int Value) {
                           ValueLabel->setText(QString::number(Value) + Suffix);
                           if (*ThemeUiSyncing || !AegisNT::HasPremiumAccess())
                             return;
                           SetConfigurationValueTransient("Theme", Key, Value);
                           PreviewTimer->start();
                           SaveTimer->start();
                         });
        return ValueSlider;
      };

  auto *CornerRadius =
      AddThemeSlider("Corner radius", "Roundness of panels and setting rows.",
                     "CornerRadius", 0, 12, KDefaultThemeCornerRadius, " px");
  auto *FontScale = AddThemeSlider(
      "Font scale",
      "Scale application text without changing window dimensions.", "FontScale",
      85, 125, KDefaultThemeFontScale, "%");
  auto *Density = AddThemeSlider("Interface density",
                                 "Adjust menu and table header spacing.",
                                 "Density", 80, 120, KDefaultThemeDensity, "%");
  auto *WallpaperOpacity = AddThemeSlider(
      "Wallpaper opacity",
      "Control wallpaper visibility behind panels and content.",
      "WallpaperOpacity", 5, 100, KDefaultThemeWallpaperOpacity, "%");

  auto *ResetTheme =
      new PushButton("Restore default theme", Fluent::IconType::RETURN);
  AddSetting("Restore defaults", "Reset theme mode and all custom colors.",
             ResetTheme);
  QObject::connect(
      ResetTheme, &QPushButton::clicked, Content,
      [Content, DarkMode, ThemePreset, PresetIndexForId, BackgroundMaterial,
       WallpaperPath, ClearWallpaper, WallpaperMode, CornerRadius, FontScale,
       Density, WallpaperOpacity, BackgroundAnimation, SyncShaderControls, SyncThemeColorButtons, ThemeUiSyncing] {
        if (!AegisNT::HasPremiumAccess())
          return;
        QJsonObject ThemeObject = ConfigurationSection("Theme");
        ApplyDefaultThemeValues(ThemeObject, DarkMode->isChecked());
        ThemeObject.insert("WallpaperPath", "");
        ThemeObject.insert("WallpaperMode", 0);
        Configuration.insert("Theme", ThemeObject);
        *ThemeUiSyncing = true;
        const QSignalBlocker BlockDarkMode(DarkMode);
        const QSignalBlocker BlockThemePreset(ThemePreset);
        const QSignalBlocker BlockBackgroundMaterial(BackgroundMaterial);
        const QSignalBlocker BlockWallpaperMode(WallpaperMode);
        const QSignalBlocker BlockCornerRadius(CornerRadius);
        const QSignalBlocker BlockFontScale(FontScale);
        const QSignalBlocker BlockDensity(Density);
        const QSignalBlocker BlockWallpaperOpacity(WallpaperOpacity);
        DarkMode->setChecked(
            ConfigurationValue("Theme", "DarkMode", KDefaultThemeDarkMode)
                .toBool());
        BackgroundMaterial->setCurrentIndex(
            ConfigurationValue("Theme", "BackgroundMaterial",
                               KDefaultThemeBackgroundMaterial)
                .toInt());
        ThemePreset->setCurrentIndex(PresetIndexForId("default_blue"));
        BackgroundAnimation->setChecked(true);
        SyncShaderControls();
        WallpaperPath->clear();
        ClearWallpaper->setEnabled(false);
        WallpaperMode->setCurrentIndex(0);
        if (*SyncThemeColorButtons)
          (*SyncThemeColorButtons)();
        CornerRadius->setValue(ConfigurationValue("Theme", "CornerRadius",
                                                  KDefaultThemeCornerRadius)
                                   .toInt());
        FontScale->setValue(
            ConfigurationValue("Theme", "FontScale", KDefaultThemeFontScale)
                .toInt());
        Density->setValue(
            ConfigurationValue("Theme", "Density", KDefaultThemeDensity)
                .toInt());
        WallpaperOpacity->setValue(
            ConfigurationValue("Theme", "WallpaperOpacity",
                               KDefaultThemeWallpaperOpacity)
                .toInt());
        *ThemeUiSyncing = false;
        QueueThemeApply(Content->window(), true, true);
      });

  QList<QWidget *> QtThemeWidgets;
  for (int Index = QtThemeStart; Index < Layout->count(); ++Index) {
    if (auto *Widget = Layout->itemAt(Index)->widget()) {
      Widget->setProperty("QtThemeOnly", true);
      QtThemeWidgets.append(Widget);
    }
  }
  const auto LastThemeRenderer = std::make_shared<int>(-1);
  const auto LastPremiumAccess = std::make_shared<int>(-1);
  const auto SyncQtThemeVisibility = [Renderer, QtThemeWidgets, LastThemeRenderer,
                                      LastPremiumAccess, RendererAccessNotice, SyncShaderControls] {
    const bool Premium = AegisNT::HasPremiumAccess();
    Renderer->setEnabled(Premium);
    RendererAccessNotice->setVisible(!Premium);
    if (!Premium && Renderer->currentIndex() != 1) {
      const QSignalBlocker Blocker(Renderer);
      Renderer->setCurrentIndex(1);
    }
    const int Choice = Renderer->currentIndex();
    if (*LastThemeRenderer == Choice && *LastPremiumAccess == int(Premium))
      return;
    *LastThemeRenderer = Choice;
    *LastPremiumAccess = int(Premium);
    for (auto *Widget : QtThemeWidgets) {
      Widget->setEnabled(Premium);
      Widget->setVisible(Premium && Choice == 0);
      if (!Premium)
        for (auto *Timer : Widget->findChildren<QTimer *>())
          Timer->stop();
    }
    SyncShaderControls();
  };
  QObject::connect(Renderer, &ComboBox::currentIndexChanged, Content,
                   SyncQtThemeVisibility);
  SyncQtThemeVisibility();
  // The window owner may set its actual renderer with QSignalBlocker after
  // this factory returns, before the first frame is produced.
  QTimer::singleShot(0, Content, SyncQtThemeVisibility);
  const QPointer<QWidget> SettingsAccessGuard(Content);
  AegisNT::ApplicationContext().AccountSessionListeners.push_back(
      [SettingsAccessGuard, SyncQtThemeVisibility]() -> bool {
        if (!SettingsAccessGuard)
          return false;
        SyncQtThemeVisibility();
        return true;
      });

  AddSection("Module paths");

  auto *ModulePath =
      new BodyLabel(ConfigurationPaths("Modules", "./Modules").join("; "));
  ModulePath->setMinimumWidth(260);
  ModulePath->setWordWrap(true);
  auto *BrowseModules = new PushButton("Browse", Fluent::IconType::FOLDER);
  auto *ModulePathControl = new QWidget;
  auto *ModulePathLayout = new QHBoxLayout(ModulePathControl);
  ModulePathLayout->setContentsMargins(0, 0, 0, 0);
  ModulePathLayout->addWidget(ModulePath, 1);
  ModulePathLayout->addWidget(BrowseModules);
  AddSetting("Modules", "Select the DLL module directory.", ModulePathControl);
  QObject::connect(
      BrowseModules, &QPushButton::clicked, Content, [Content, ModulePath] {
        const QString Directory = FluentFileDialog::getExistingDirectory(
            Content->window(), "Select module directory",
            ConfigurationPaths("Modules", "./Modules").first());
        if (Directory.isEmpty())
          return;
        SetConfigurationPath("Modules", QDir::toNativeSeparators(Directory));
        ModulePath->setText(QDir::toNativeSeparators(Directory));
        ShowSuccessNotice(Content, "Settings", "Module path updated.");
      });

  auto *ModuleAutoLoad = new SwitchButton;
  ModuleAutoLoad->setChecked(
      ConfigurationValue("Modules", "AutoLoad", true).toBool());
  AddSetting("Load modules after scan",
             "Automatically enable discovered DLL modules.", ModuleAutoLoad);
  QObject::connect(ModuleAutoLoad, &SwitchButton::checkedChanged, Content,
                   [Content](bool Checked) {
                     SetConfigurationValue("Modules", "AutoLoad", Checked);
                     ShowSuccessNotice(Content, "Settings",
                                       Checked ? "Module auto-load enabled."
                                               : "Module auto-load disabled.");
                   });

  auto *DriverPath =
      new BodyLabel(ConfigurationPaths("Drivers", "./Drivers").join("; "));
  DriverPath->setMinimumWidth(260);
  DriverPath->setWordWrap(true);
  auto *BrowseDrivers = new PushButton("Browse", Fluent::IconType::FOLDER);
  auto *DriverPathControl = new QWidget;
  auto *DriverPathLayout = new QHBoxLayout(DriverPathControl);
  DriverPathLayout->setContentsMargins(0, 0, 0, 0);
  DriverPathLayout->addWidget(DriverPath, 1);
  DriverPathLayout->addWidget(BrowseDrivers);
  AddSetting("Drivers", "Select the kernel driver directory.",
             DriverPathControl);
  QObject::connect(
      BrowseDrivers, &QPushButton::clicked, Content, [Content, DriverPath] {
        const QString Directory = FluentFileDialog::getExistingDirectory(
            Content->window(), "Select driver directory",
            ConfigurationPaths("Drivers", "./Drivers").first());
        if (Directory.isEmpty())
          return;
        SetConfigurationPath("Drivers", QDir::toNativeSeparators(Directory));
        DriverPath->setText(QDir::toNativeSeparators(Directory));
        ShowSuccessNotice(Content, "Settings", "Driver path updated.");
      });

  auto *DriverAutoLoad = new SwitchButton;
  DriverAutoLoad->setChecked(
      ConfigurationValue("Drivers", "AutoLoad", true).toBool());
  AddSetting("Load drivers after scan",
             "Automatically enable discovered kernel drivers.", DriverAutoLoad);
  QObject::connect(DriverAutoLoad, &SwitchButton::checkedChanged, Content,
                   [Content](bool Checked) {
                     SetConfigurationValue("Drivers", "AutoLoad", Checked);
                     ShowSuccessNotice(Content, "Settings",
                                       Checked ? "Driver auto-load enabled."
                                               : "Driver auto-load disabled.");
                   });

  AddSection("Console");

  // 控制台窗口：默认隐藏；此处可即时显隐。开关值存 Application/ConsoleVisible，
  // 真正的显示/隐藏通过 TuiCore 的钩子完成（窗口未就绪时钩子为空）。
  auto *ConsoleVisible = new SwitchButton;
  ConsoleVisible->setChecked(
      ConfigurationValue("Application", "ConsoleVisible", false).toBool());
  AddSetting("Show console window",
             "Reveal the integrated console front-end window.", ConsoleVisible);
  QObject::connect(ConsoleVisible, &SwitchButton::checkedChanged, Content,
                   [Content](bool Checked) {
                     SetConfigurationValue("Application", "ConsoleVisible",
                                           Checked);
                     if (!AegisNT::Tui::G_ConsoleVisibilityApplier) {
                       ShowWarningNotice(Content, "Console",
                                         "The main window is not ready.");
                       return;
                     }
                     AegisNT::Tui::G_ConsoleVisibilityApplier();
                     ShowSuccessNotice(Content, "Console",
                                       Checked ? "Console shown."
                                               : "Console hidden.");
                   });
  // 用户直接点控制台窗口的关闭按钮时，主窗口会把它当成“隐藏”，
  // 这里把开关同步回关闭状态（不重复触发上面的显隐逻辑）。
  const QPointer<SwitchButton> ConsoleVisibleGuard(ConsoleVisible);
  AegisNT::Tui::G_ConsoleVisibleChanged = [ConsoleVisibleGuard](bool Visible) {
    if (!ConsoleVisibleGuard ||
        ConsoleVisibleGuard->isChecked() == Visible)
      return;
    const QSignalBlocker Blocker(ConsoleVisibleGuard);
    ConsoleVisibleGuard->setChecked(Visible);
  };

  AddSection("Application");

  const int Width = ConfigurationValue("Application", "Width", 1600).toInt();
  const int Height = ConfigurationValue("Application", "Height", 1000).toInt();
  const int Fps =
      qRound(ConfigurationValue("Application", "FPS", 90.0).toDouble());
  AddSetting("Window size", "Configured startup dimensions.",
             new StrongBodyLabel(QString("%1 x %2").arg(Width).arg(Height)));
  AddSetting("Frame rate", "Configured rendering frame rate.",
             new StrongBodyLabel(QString::number(Fps) + " FPS"));

  // 全局热键：切换主窗口显示/隐藏。按键存 Application/HotkeyToggle，
  // 总开关存 Application/HotkeyToggleEnabled。改完即时重新注册，无需重启；
  // 注册失败会显示错误提示并记录到控制台。
  auto *HotkeyControl = new QWidget;
  auto *HotkeyLayout = new QHBoxLayout(HotkeyControl);
  HotkeyLayout->setContentsMargins(0, 0, 0, 0);
  HotkeyLayout->setSpacing(8);
  auto *HotkeyEdit = new FluentKeySequenceEdit;
  HotkeyEdit->setObjectName("MainWindowHotkeyEdit");
  HotkeyEdit->setMaximumSequenceLength(1);
  HotkeyEdit->setMinimumWidth(180);
  HotkeyEdit->setKeySequence(QKeySequence(
      ConfigurationValue("Application", "HotkeyToggle", "").toString(),
      QKeySequence::PortableText));
  auto *HotkeyApply = MakeButton("Apply");
  HotkeyApply->setObjectName("MainWindowHotkeyApply");
  auto *HotkeyClear = MakeButton("Clear");
  HotkeyClear->setObjectName("MainWindowHotkeyClear");
  HotkeyClear->setProperty("NlKeySequenceClear", true);
  HotkeyLayout->addWidget(HotkeyEdit);
  HotkeyLayout->addWidget(HotkeyApply);
  HotkeyLayout->addWidget(HotkeyClear);
  AddSetting("Toggle window hotkey",
             "Global shortcut that shows or hides the window (for example "
             "Ctrl+Alt+A). Requires at least one modifier.",
             HotkeyControl);

  auto *HotkeyEnabled = new SwitchButton;
  HotkeyEnabled->setObjectName("MainWindowHotkeyEnabled");
  HotkeyEnabled->setChecked(IsToggleHotkeyEnabled());
  AddSetting("Enable toggle hotkey",
             "Register the shortcut above as a system-wide hotkey.",
             HotkeyEnabled);
  QObject::connect(HotkeyEnabled, &SwitchButton::checkedChanged, Content,
                   [Content, HotkeyEnabled](bool Checked) {
                     const auto Before = ConfigurationSection("Application").value("HotkeyToggleEnabled");
                     SetConfigurationValue("Application",
                                           "HotkeyToggleEnabled", Checked);
                     const QString Error = ApplyRuntimeHotkeyConfiguration();
                     if (!Error.isEmpty()) {
                       SetConfigurationValue("Application", "HotkeyToggleEnabled", Before);
                       const QSignalBlocker Blocker(HotkeyEnabled);
                       HotkeyEnabled->setChecked(IsToggleHotkeyEnabled());
                       ShowErrorNotice(Content, "Settings", Error);
                       return;
                     }
                     ShowSuccessNotice(Content, "Settings",
                                       Checked ? "Toggle hotkey enabled."
                                               : "Toggle hotkey disabled.");
                   });
  const auto ApplyToggleShortcut = [Content, HotkeyEdit, HotkeyEnabled] {
    const QString Sequence =
        HotkeyEdit->keySequence().toString(QKeySequence::PortableText);
    const auto Before = ConfigurationSection("Application").value("HotkeyToggle");
    SetConfigurationValue("Application", "HotkeyToggle", Sequence);
    const QString Error = ApplyRuntimeHotkeyConfiguration();
    if (!Error.isEmpty())
      SetConfigurationValue("Application", "HotkeyToggle", Before);
    {
      const QSignalBlocker Blocker(HotkeyEnabled);
      HotkeyEnabled->setChecked(IsToggleHotkeyEnabled());
    }
    if (!Error.isEmpty()) {
      ShowErrorNotice(Content, "Settings", Error);
      return;
    }
    ShowSuccessNotice(Content, "Settings", Sequence.isEmpty()
        ? QString("Toggle hotkey cleared.")
        : QString("Toggle hotkey set to %1.").arg(Sequence));
  };
  QObject::connect(HotkeyApply, &QPushButton::clicked, Content, ApplyToggleShortcut);
  QObject::connect(HotkeyClear, &QPushButton::clicked, Content,
                   [HotkeyEdit, ApplyToggleShortcut] {
                     HotkeyEdit->clear();
                     ApplyToggleShortcut();
                   });

  auto *ChatHotkeyControl = new QWidget;
  auto *ChatHotkeyLayout = new QHBoxLayout(ChatHotkeyControl);
  ChatHotkeyLayout->setContentsMargins(0, 0, 0, 0);
  ChatHotkeyLayout->setSpacing(8);
  auto *ChatHotkeyEdit = new FluentKeySequenceEdit;
  ChatHotkeyEdit->setObjectName("ChatWindowHotkeyEdit");
  ChatHotkeyEdit->setMaximumSequenceLength(1);
  ChatHotkeyEdit->setMinimumWidth(180);
  ChatHotkeyEdit->setKeySequence(QKeySequence(
      ConfigurationValue("Application", "HotkeyChat", "").toString(),
      QKeySequence::PortableText));
  auto *ChatHotkeyApply = MakeButton("Apply");
  ChatHotkeyApply->setObjectName("ChatWindowHotkeyApply");
  auto *ChatHotkeyClear = MakeButton("Clear");
  ChatHotkeyClear->setObjectName("ChatWindowHotkeyClear");
  ChatHotkeyClear->setProperty("NlKeySequenceClear", true);
  ChatHotkeyLayout->addWidget(ChatHotkeyEdit);
  ChatHotkeyLayout->addWidget(ChatHotkeyApply);
  ChatHotkeyLayout->addWidget(ChatHotkeyClear);
  AddSetting("Chat window hotkey",
             "Global shortcut that opens or restores Chat (for example Ctrl+Alt+C). Requires sign-in and at least one modifier.",
             ChatHotkeyControl);

  auto *ChatHotkeyEnabled = new SwitchButton;
  ChatHotkeyEnabled->setObjectName("ChatWindowHotkeyEnabled");
  ChatHotkeyEnabled->setChecked(IsChatHotkeyEnabled());
  AddSetting("Enable Chat hotkey",
             "Register the shortcut above as a system-wide hotkey.",
             ChatHotkeyEnabled);
  QObject::connect(ChatHotkeyEnabled, &SwitchButton::checkedChanged, Content,
                   [Content, ChatHotkeyEnabled](bool Checked) {
                     const auto Before = ConfigurationSection("Application").value("HotkeyChatEnabled");
                     SetConfigurationValue("Application", "HotkeyChatEnabled", Checked);
                     const QString Error = ApplyRuntimeChatHotkeyConfiguration();
                     if (!Error.isEmpty()) {
                       SetConfigurationValue("Application", "HotkeyChatEnabled", Before);
                       const QSignalBlocker Blocker(ChatHotkeyEnabled);
                       ChatHotkeyEnabled->setChecked(IsChatHotkeyEnabled());
                       ShowErrorNotice(Content, "Settings", Error);
                       return;
                     }
                     ShowSuccessNotice(Content, "Settings",
                                       Checked ? "Chat hotkey enabled." : "Chat hotkey disabled.");
                   });
  const auto ApplyChatShortcut = [Content, ChatHotkeyEdit, ChatHotkeyEnabled] {
    const QString Sequence =
        ChatHotkeyEdit->keySequence().toString(QKeySequence::PortableText);
    const auto Before = ConfigurationSection("Application").value("HotkeyChat");
    SetConfigurationValue("Application", "HotkeyChat", Sequence);
    const QString Error = ApplyRuntimeChatHotkeyConfiguration();
    if (!Error.isEmpty())
      SetConfigurationValue("Application", "HotkeyChat", Before);
    {
      const QSignalBlocker Blocker(ChatHotkeyEnabled);
      ChatHotkeyEnabled->setChecked(IsChatHotkeyEnabled());
    }
    if (!Error.isEmpty()) {
      ShowErrorNotice(Content, "Settings", Error);
      return;
    }
    ShowSuccessNotice(Content, "Settings", Sequence.isEmpty()
        ? QString("Chat hotkey cleared.")
        : QString("Chat hotkey set to %1.").arg(Sequence));
  };
  QObject::connect(ChatHotkeyApply, &QPushButton::clicked, Content, ApplyChatShortcut);
  QObject::connect(ChatHotkeyClear, &QPushButton::clicked, Content,
                   [ChatHotkeyEdit, ApplyChatShortcut] {
                     ChatHotkeyEdit->clear();
                     ApplyChatShortcut();
                   });

  auto *OpacityControl = new QWidget;
  auto *OpacityLayout = new QHBoxLayout(OpacityControl);
  OpacityLayout->setContentsMargins(0, 0, 0, 0);
  auto *Opacity = new Slider(Qt::Horizontal);
  Opacity->setObjectName("SettingsOpacity");
  Opacity->setRange(35, 100);
  Opacity->setValue(qRound(
      ConfigurationValue("Application", "Opacity", 1.0).toDouble() * 100.0));
  Opacity->setMinimumWidth(220);
  auto *OpacityValue =
      new StrongBodyLabel(QString::number(Opacity->value()) + "%");
  OpacityValue->setMinimumWidth(48);
  OpacityValue->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
  OpacityLayout->addWidget(Opacity);
  OpacityLayout->addWidget(OpacityValue);
  AddSetting("Window opacity",
             "Adjust the current window transparency from 35% to 100%.",
             OpacityControl);
  auto *OpacitySaveTimer = new QTimer(Opacity);
  OpacitySaveTimer->setSingleShot(true);
  OpacitySaveTimer->setInterval(250);
  QObject::connect(OpacitySaveTimer, &QTimer::timeout, Content,
                   [] { SaveConfiguration(); });
  QObject::connect(Opacity, &QSlider::valueChanged, Content,
                   [Content, OpacityValue, OpacitySaveTimer](int Value) {
                     OpacityValue->setText(QString::number(Value) + "%");
                     SetConfigurationValueTransient("Application", "Opacity",
                                                    Value / 100.0);
                     Content->window()->setWindowOpacity(Value / 100.0);
                     OpacitySaveTimer->start();
                   });

  AddSection("About");
  AddSetting("Version", "Current AegisNT release.",
             new StrongBodyLabel(KApplicationVersion));
  AddSetting("Author", "Application author.",
             new StrongBodyLabel("RegistryEdit"));

  const auto LocalVersion = []() -> QString {
    return KApplicationVersion;
  };
  struct UpdateCheckState {
    QString CloudVersion;
    QUrl DownloadUrl;
    bool CheckSucceeded = false;
    bool HasUpdate = false;
  };
  const auto UpdateState = std::make_shared<UpdateCheckState>();

  auto *CloudVersionLabel = new StrongBodyLabel("-");
  CloudVersionLabel->setMinimumWidth(154);
  AddSetting("Cloud version",
             "Latest release available on the update server.",
             CloudVersionLabel);

  auto *CheckUpdateButton = MakeButton("CheckUpdate");
  auto *UpdateButton = MakeButton("Update", true);
  UpdateButton->setEnabled(false);
  auto *UpdateControl = new QWidget;
  auto *UpdateControlLayout = new QHBoxLayout(UpdateControl);
  UpdateControlLayout->setContentsMargins(0, 0, 0, 0);
  UpdateControlLayout->setSpacing(8);
  UpdateControlLayout->addWidget(CheckUpdateButton);
  UpdateControlLayout->addWidget(UpdateButton);
  AddSetting("Software update",
             "Check for and install the newest release.", UpdateControl);

  const auto ShowVersionNotice =
      [Content](const QString &CloudVersion, bool HasUpdate) {
        if (HasUpdate)
          ShowWarningNotice(Content, TranslateText("Update"),
                            TranslateText("A new version %1 is available.")
                                .arg(CloudVersion));
        else
          ShowSuccessNotice(Content, TranslateText("Update"),
                            TranslateText("You are running the latest version."));
      };

  QObject::connect(
      CheckUpdateButton, &QPushButton::clicked, Content,
      [Content, CloudVersionLabel, UpdateButton, CheckUpdateButton,
       ShowVersionNotice, LocalVersion,
       UpdateState] {
        *UpdateState = {};
        CloudVersionLabel->setText("-");
        UpdateButton->setEnabled(false);
        CheckUpdateButton->setEnabled(false);
        QNetworkAccessManager *Manager = new QNetworkAccessManager(Content);
        QNetworkRequest VersionRequest{
            QUrl(AuthServerAddress() + "/GetLatestVersion")};
        VersionRequest.setTransferTimeout(15000);
        QNetworkReply *Reply = Manager->get(VersionRequest);
        QObject::connect(
            Reply, &QNetworkReply::finished, Content,
            [Content, CloudVersionLabel, UpdateButton, Manager, Reply,
             ShowVersionNotice, CheckUpdateButton, LocalVersion,
             UpdateState] {
              Reply->deleteLater();
              Manager->deleteLater();
              CheckUpdateButton->setEnabled(true);
              if (Reply->error() != QNetworkReply::NoError) {
                CloudVersionLabel->setText("-");
                UpdateButton->setEnabled(false);
                ShowErrorNotice(Content, TranslateText("Update"),
                                TranslateText("Failed to query the update "
                                              "server: %1")
                                    .arg(Reply->errorString()));
                return;
              }
              const QJsonDocument Doc =
                  QJsonDocument::fromJson(Reply->readAll());
              const QJsonObject Obj = Doc.object();
              if (!Obj["success"].toBool() || !Obj["data"].isObject()) {
                CloudVersionLabel->setText("-");
                UpdateButton->setEnabled(false);
                ShowErrorNotice(Content, TranslateText("Update"),
                                TranslateText(Obj["message"]
                                                  .toString("Invalid response.")));
                return;
              }
              const QJsonObject UpdateData = Obj["data"].toObject();
              const QString CloudVersion =
                  UpdateData["version"].toString().trimmed();
              QString DownloadUrlText =
                  UpdateData["DownloadURL"].toString().trimmed();
              if (DownloadUrlText.isEmpty())
                DownloadUrlText =
                    UpdateData["downloadUrl"].toString().trimmed();
              if (CloudVersion.isEmpty()) {
                CloudVersionLabel->setText("-");
                UpdateButton->setEnabled(false);
                ShowErrorNotice(Content, TranslateText("Update"),
                                TranslateText("The update server returned an "
                                              "empty version."));
                return;
              }
              if (DownloadUrlText.isEmpty()) {
                CloudVersionLabel->setText("-");
                UpdateButton->setEnabled(false);
                ShowErrorNotice(Content, TranslateText("Update"),
                                TranslateText("The update server returned no "
                                              "download address."));
                return;
              }
              QUrl DownloadUrl(DownloadUrlText);
              if (DownloadUrl.isRelative())
                DownloadUrl = QUrl(AuthServerAddress()).resolved(
                    DownloadUrl);
              const QString Scheme = DownloadUrl.scheme().toLower();
              if (!DownloadUrl.isValid() || DownloadUrl.host().isEmpty() ||
                  (Scheme != "http" && Scheme != "https")) {
                CloudVersionLabel->setText("-");
                UpdateButton->setEnabled(false);
                ShowErrorNotice(Content, TranslateText("Update"),
                                TranslateText("The update server returned an "
                                              "invalid download address."));
                return;
              }
              CloudVersionLabel->setText(CloudVersion);
              qsizetype LocalSuffix = 0;
              qsizetype CloudSuffix = 0;
              const QVersionNumber Local = QVersionNumber::fromString(
                  LocalVersion(), &LocalSuffix);
              const QVersionNumber Cloud =
                  QVersionNumber::fromString(CloudVersion, &CloudSuffix);
              const bool HasUpdate = Cloud > Local && Cloud > QVersionNumber{};
              UpdateState->CloudVersion = CloudVersion;
              UpdateState->DownloadUrl = DownloadUrl;
              UpdateState->CheckSucceeded = true;
              UpdateState->HasUpdate = HasUpdate;
              UpdateButton->setEnabled(HasUpdate);
              ShowVersionNotice(CloudVersion, HasUpdate);
            });
      });

  QObject::connect(
      UpdateButton, &QPushButton::clicked, Content,
      [Content, UpdateButton, CheckUpdateButton, UpdateState] {
        if (!UpdateState->CheckSucceeded) {
          ShowWarningNotice(Content, TranslateText("Update"),
                            TranslateText("Check for updates first."));
          return;
        }
        if (!UpdateState->HasUpdate) {
          ShowSuccessNotice(Content, TranslateText("Update"),
                            TranslateText("You are running the latest version."));
          return;
        }
        if (!ShowConfirmDialog(
                Content->window(), TranslateText("Update"),
                TranslateText("Version %1 is available. Download and restart "
                              "AegisNT now?")
                    .arg(UpdateState->CloudVersion),
                TranslateText("Yes"), TranslateText("No")))
          return;
        UpdateButton->setEnabled(false);
        CheckUpdateButton->setEnabled(false);
        if (!UpdateState->DownloadUrl.isValid()) {
          UpdateButton->setEnabled(UpdateState->HasUpdate);
          CheckUpdateButton->setEnabled(true);
          ShowErrorNotice(Content, TranslateText("Update"),
                          TranslateText("No valid download address is "
                                        "available. Check for updates again."));
          return;
        }
        const QString UpdateArchive =
            QDir(QStandardPaths::writableLocation(
                     QStandardPaths::TempLocation))
                .filePath("AegisNT.update.zip");
        QFile::remove(UpdateArchive);
        QNetworkAccessManager *Manager = new QNetworkAccessManager(Content);
        QNetworkRequest DownloadRequest{UpdateState->DownloadUrl};
        DownloadRequest.setTransferTimeout(120000);
        QNetworkReply *Reply = Manager->get(DownloadRequest);
        QObject::connect(
            Reply, &QNetworkReply::finished, Content,
            [Content, Reply, Manager, UpdateArchive, UpdateButton,
             CheckUpdateButton, UpdateState] {
              Reply->deleteLater();
              Manager->deleteLater();
              UpdateButton->setEnabled(UpdateState->HasUpdate);
              CheckUpdateButton->setEnabled(true);
              if (Reply->error() != QNetworkReply::NoError) {
                ShowErrorNotice(Content, TranslateText("Update"),
                                TranslateText("Download failed: %1")
                                    .arg(Reply->errorString()));
                return;
              }
              QSaveFile File(UpdateArchive);
              const QByteArray ArchiveData = Reply->readAll();
              if (!File.open(QIODevice::WriteOnly) ||
                  File.write(ArchiveData) != ArchiveData.size() ||
                  !File.commit()) {
                ShowErrorNotice(Content, TranslateText("Update"),
                                TranslateText("Failed to save the downloaded "
                                              "package."));
                return;
              }
              const QString Executable =
                  QCoreApplication::applicationFilePath();
              const QString ExecutableName =
                  QFileInfo(Executable).fileName();
              const QString BatchPath =
                  QDir(QStandardPaths::writableLocation(
                           QStandardPaths::TempLocation))
                      .filePath("AegisNT_updater.bat");
              const QString ExtractDirectory =
                  QDir(QStandardPaths::writableLocation(
                           QStandardPaths::TempLocation))
                      .filePath("AegisNT_update");
              const QString DriverDirectory =
                  QFileInfo(Executable).dir().filePath("Drivers");
              QString Batch;
              QTextStream Stream(&Batch);
              Stream << "@echo off\r\n";
              Stream << "setlocal\r\n";
              Stream << "set \"ARCHIVE=" << UpdateArchive << "\"\r\n";
              Stream << "set \"EXTRACT_DIR=" << ExtractDirectory
                     << "\"\r\n";
              Stream << "set \"EXECUTABLE=" << Executable << "\"\r\n";
              Stream << "set \"EXECUTABLE_NAME=" << ExecutableName
                     << "\"\r\n";
              Stream << "set \"DRIVER_DIR=" << DriverDirectory << "\"\r\n";
              Stream << "set \"APP_STOPPED=0\"\r\n";
              Stream << "ping 127.0.0.1 -n 4 > nul\r\n";
              Stream << "powershell.exe -NoProfile -NonInteractive "
                        "-ExecutionPolicy Bypass -Command \""
                        "$ErrorActionPreference='Stop'; "
                        "if (Test-Path -LiteralPath $env:EXTRACT_DIR) "
                        "{ Remove-Item -LiteralPath $env:EXTRACT_DIR -Recurse -Force }; "
                        "Expand-Archive -LiteralPath $env:ARCHIVE "
                        "-DestinationPath $env:EXTRACT_DIR -Force\"\r\n";
              Stream << "if errorlevel 1 goto :update_failed\r\n";
              Stream << "if not exist \"%EXTRACT_DIR%\\AegisNT.exe\" "
                        "goto :update_failed\r\n";
              Stream << "if not exist \"%EXTRACT_DIR%\\*.sys\" "
                        "if not exist \"%EXTRACT_DIR%\\Drivers\\*.sys\" "
                        "goto :update_failed\r\n";
              Stream << "taskkill /f /im \"%EXECUTABLE_NAME%\" > nul 2>&1\r\n";
              Stream << "set \"APP_STOPPED=1\"\r\n";
              Stream << "for %%D in (\"%EXTRACT_DIR%\\*.sys\") "
                        "do sc.exe stop \"%%~nD\" > nul 2>&1\r\n";
              Stream << "for %%D in (\"%EXTRACT_DIR%\\Drivers\\*.sys\") "
                        "do sc.exe stop \"%%~nD\" > nul 2>&1\r\n";
              Stream << "ping 127.0.0.1 -n 3 > nul\r\n";
              Stream << "copy /Y \"%EXTRACT_DIR%\\AegisNT.exe\" "
                        "\"%EXECUTABLE%\" > nul\r\n";
              Stream << "if errorlevel 1 goto :update_failed\r\n";
              Stream << "if not exist \"%DRIVER_DIR%\" mkdir \"%DRIVER_DIR%\"\r\n";
              Stream << "powershell.exe -NoProfile -NonInteractive "
                        "-ExecutionPolicy Bypass -Command \""
                        "$ErrorActionPreference='Stop'; "
                        "$drivers=@(Get-ChildItem -LiteralPath "
                        "$env:EXTRACT_DIR -Filter '*.sys' -File); "
                        "$nested=Join-Path $env:EXTRACT_DIR 'Drivers'; "
                        "if (Test-Path -LiteralPath $nested) "
                        "{ $drivers += @(Get-ChildItem -LiteralPath $nested "
                        "-Filter '*.sys' -File) }; "
                        "if ($drivers.Count -eq 0) { throw 'No drivers' }; "
                        "foreach ($driver in $drivers) "
                        "{ Copy-Item -LiteralPath $driver.FullName "
                        "-Destination $env:DRIVER_DIR -Force }\"\r\n";
              Stream << "if errorlevel 1 goto :update_failed\r\n";
              Stream << "rmdir /s /q \"%EXTRACT_DIR%\" > nul 2>&1\r\n";
              Stream << "del /q \"%ARCHIVE%\" > nul 2>&1\r\n";
              Stream << "start \"\" \"%EXECUTABLE%\"\r\n";
              Stream << "goto :cleanup\r\n";
              Stream << ":update_failed\r\n";
              Stream << "rmdir /s /q \"%EXTRACT_DIR%\" > nul 2>&1\r\n";
              Stream << "del /q \"%ARCHIVE%\" > nul 2>&1\r\n";
              Stream << "if \"%APP_STOPPED%\"==\"1\" start \"\" "
                        "\"%EXECUTABLE%\"\r\n";
              Stream << ":cleanup\r\n";
              Stream << "del \"%~f0\"\r\n";
              QFile BatchFile(BatchPath);
              const QByteArray BatchData = Batch.toLocal8Bit();
              if (!BatchFile.open(QIODevice::WriteOnly) ||
                  BatchFile.write(BatchData) != BatchData.size()) {
                ShowErrorNotice(Content, TranslateText("Update"),
                                TranslateText("Failed to prepare the updater "
                                              "script."));
                return;
              }
              BatchFile.close();
              if (!QProcess::startDetached(BatchPath)) {
                ShowErrorNotice(Content, TranslateText("Update"),
                                TranslateText("Failed to launch the updater."));
                return;
              }
              qApp->quit();
            });
      });

  Layout->addStretch();
  auto *Scroll = new ScrollArea;
  InstallFluentScrollBar(Scroll, Qt::Vertical);
  Scroll->setObjectName("SettingsScroll");
  Scroll->setWidgetResizable(true);
  Scroll->setFrameShape(QFrame::NoFrame);
  Scroll->viewport()->setAutoFillBackground(false);
  Scroll->setWidget(Content);
  new SettingsPageLayoutFilter(Scroll, Content, SyncQtThemeVisibility);
  return WrapPage(Scroll);
}
