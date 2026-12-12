// ============================================================
// 配置 / 主题 / 语言（.inc，并入 ZZKEEP0003300000ZZ.cpp）
// ------------------------------------------------------------
// 配置：Data/Config.json 的读写，按 Section/Key 索引，
// 每次写入递增"配置代数"供高频绘制路径做缓存失效判断。
// 主题：预置配色、壁纸、背景材质（Backdrop）的解析与样式表生成。
// 语言：中英文运行时切换，按 key 对照 zh_CN.json 翻译。
// ============================================================
bool SaveConfiguration();

void LoadConfiguration() {
  // 从磁盘加载配置；文件不存在时回落到内嵌的默认 JSON。
  const QString Path = ConfigurationPath();
  if (QFile::exists(Path)) {
    QFile File(Path);
    if (!File.open(QIODevice::ReadOnly)) {
      AppendConsoleOutput("[!] Configuration: Failed to open " + Path + ": " +
                          File.errorString() + "\n");
      return;
    }
    QJsonParseError ParseError;
    const QJsonDocument Document =
        QJsonDocument::fromJson(File.readAll(), &ParseError);
    if (Document.isObject()) {
      Configuration = Document.object();
      auto Application = Configuration.value("Application").toObject();
      const QString Renderer = Application.value("InterfaceRenderer").toString();
      if (Renderer != "Qt" && Renderer != "ImGui") {
        Application.insert("InterfaceRenderer", "Qt");
        Configuration.insert("Application", Application);
        File.close();
        SaveConfiguration();
      }
    } else
      AppendConsoleOutput(
          QString("[!] Configuration: Invalid JSON in %1 at offset %2: %3\n")
              .arg(Path)
              .arg(ParseError.offset)
              .arg(ParseError.errorString()));
    return;
  }
  const QString DefaultConfig = QStringLiteral(R"({
    "Application": {
        "FPS": 90,
        "Height": 1000,
        "InterfaceRenderer": "Qt",
        "Language": "en_US",
        "Opacity": 1,
        "Title": "AegisNT",
        "Width": 1600
    },
    "Performance": {
        "Policy": "balanced",
        "AggressiveOptimization": false,
        "MsdfThreads": 0
    },
    "Chat": {
        "UserName": ""
    },
    "Drivers": {
        "AutoLoad": true,
        "Paths": [
            "./Drivers"
        ]
    },
    "Modules": {
        "AutoLoad": true,
        "Paths": [
            "./Modules"
        ]
    },
    "Payload": {
        "Encoder": [],
        "Nop": []
    },
    "PayloadShell": {
        "Host": "127.0.0.1",
        "Hosts": [
            {
                "Host": "127.0.0.1",
                "Port": "4444"
            }
        ],
        "Port": "4444",
        "SelectedHost": 0
    },
    "Visual": {
        "DynamicIsland": false,
        "ModuleList": false,
        "ModuleListAppearance": {
            "FontSize": 30,
            "Opacity": 92,
            "Margin": 24,
            "SortByWidth": true,
            "TextColorMode": "Gradient",
            "TextColor": "#FF77F2FE",
            "GradientStartColor": "#FF77F2FE",
            "GradientEndColor": "#FF54ACFF",
            "GradientDirection": "Horizontal",
            "StatusColor": "#FFFFAC9B",
            "TextGlowEnabled": false,
            "GlowColor": "#FF54ACFF",
            "GlowIntensity": 55,
            "OutlineColor": "#FF050C15",
            "RailColor": "#FFE4F5F1"
        },
        "IslandAppearance": {
            "Scale": 100,
            "CompactContent": "clock",
            "CustomText": "",
            "ShowSeconds": false,
            "ShowDate": true,
            "ShowCpu": true,
            "ShowMemory": true,
            "ShowFps": false,
            "ShowBattery": false,
            "ShowNetwork": false,
            "ShowUptime": false,
            "MusicLyricsEnabled": true,
            "LyricsOffsetMs": 0
        }
    },
    "Theme": {
        "AccentColor": "#2E6CFF",
        "AccentHoverColor": "#3E7BFF",
        "AccentPressedColor": "#2458D9",
        "BackgroundColor": "#F4F6FA",
        "BackgroundMaterial": 0,
        "BorderColor": "#D7DDE8",
        "CardSurfaceColor": "#FFFFFF",
        "CornerRadius": 4,
        "DangerColor": "#C53D32",
        "DarkMode": false,
        "Density": 99,
        "DividerColor": "#E6EBF2",
        "EnablePageTransition": true,
        "FontFamily": "",
        "FontScale": 100,
        "ImGuiFontFile": "",
        "ImGuiLogoFontFile": "",
        "InputSurfaceColor": "#FFFFFF",
        "MutedTextColor": "#667287",
        "PageBackgroundColor": "#F4F6FA",
        "Preset": "default_blue",
        "PopupSurfaceColor": "#FFFFFF",
        "SelectionTextColor": "#FFFFFF",
        "SuccessColor": "#1E8A5D",
        "SurfaceColor": "#FFFFFF",
        "SurfaceElevatedColor": "#F8FAFD",
        "SurfaceSunkenColor": "#EDF1F7",
        "TableSurfaceColor": "#FFFFFF",
        "TextColor": "#18212F",
        "UseMonoForTechnicalFields": true,
        "WallpaperMode": 0,
        "WallpaperOpacity": 28,
        "WallpaperPath": "",
        "WarningColor": "#D98A14"
    }
})");
  QDir().mkpath(QFileInfo(Path).absolutePath());
  QSaveFile DefaultOut(Path);
  if (DefaultOut.open(QIODevice::WriteOnly)) {
    const QByteArray Bytes = DefaultConfig.toUtf8();
    if (DefaultOut.write(Bytes) != Bytes.size() || !DefaultOut.commit())
      AppendConsoleOutput("[!] Configuration: Failed to create " + Path + ": " +
                          DefaultOut.errorString() + "\n");
  } else
    AppendConsoleOutput("[!] Configuration: Failed to create " + Path + ": " +
                        DefaultOut.errorString() + "\n");
  const QJsonDocument DefaultDocument =
      QJsonDocument::fromJson(DefaultConfig.toUtf8());
  if (DefaultDocument.isObject())
    Configuration = DefaultDocument.object();
}

// 主题/配置代数计数：绘制路径（仪表盘、壁纸）用代数判断是否需要
// 重新读配置，避免每帧走 QJson 查找。任何配置写入都会递增。
std::atomic<int> G_ConfigurationGeneration{0};
void BumpConfigurationGeneration() {
  G_ConfigurationGeneration.fetch_add(1, std::memory_order_relaxed);
  // 配置变更同时是跨前端同步信号：GUI 改了设置，控制台需要刷新当前页。
  AegisNT::Tui::MarkMutated();
}
int CurrentConfigurationGeneration() {
  return G_ConfigurationGeneration.load(std::memory_order_relaxed);
}

bool SaveConfiguration() {
  // 原子落盘：QSaveFile 先写临时文件再提交，
  // 同时递增配置代数使绘制缓存失效。
  BumpConfigurationGeneration();
  QDir().mkpath(QFileInfo(ConfigurationPath()).absolutePath());
  QSaveFile File(ConfigurationPath());
  if (!File.open(QIODevice::WriteOnly)) {
    AppendConsoleOutput("[!] Configuration: Failed to save " +
                        ConfigurationPath() + ": " + File.errorString() + "\n");
    return false;
  }
  const QByteArray Bytes =
      QJsonDocument(Configuration).toJson(QJsonDocument::Indented);
  if (File.write(Bytes) != Bytes.size() || !File.commit()) {
    AppendConsoleOutput("[!] Configuration: Failed to save " +
                        ConfigurationPath() + ": " + File.errorString() + "\n");
    return false;
  }
  return true;
}

QJsonValue ConfigurationValue(const QString &Section, const QString &Key,
                              const QJsonValue &Fallback);
QColor ConfiguredColor(const QString &Key, const QColor &Fallback);
QStringList InstalledFontFamilies();
PushButton *MakeButton(const QString &Text, bool Primary = false);
FluentLabelBase *MakeLabel(const QString &Text, int PixelSize,
                           const QColor &Color,
                           QFont::Weight Weight = QFont::Normal);
void ConfigureToolbarLayout(QHBoxLayout *Layout, int Spacing = 6);
void ConfigureSearchLineEdit(SearchLineEdit *Edit, const QString &Placeholder,
                             int MaximumWidth = 0);
void ConfigureLineEdit(LineEdit *Edit, const QString &Placeholder,
                       int MaximumWidth = 0);
void ConfigureActionButton(PushButton *Button, int Width = 92, int Height = 32);
void SetTableRefreshEnabled(QTableWidget *Table, bool Enabled,
                            bool SortingEnabled = false);
void SetRefreshUiState(PushButton *Button, IndeterminateProgressRing *Indicator,
                       BodyLabel *StatusLabel, bool Refreshing,
                       const QString &IdleText = "Refresh",
                       const QString &RefreshingText = "Refreshing...",
                       const QString &IdleStatus = QString(),
                       const QString &RefreshingStatus = QString());
void InstallFluentScrollBar(QAbstractScrollArea *Area,
                            Qt::Orientation Orientation);
void ApplyDialogTheme(QWidget *Dialog);
QFrame *CreateDialogTitleBar(QDialog *Dialog, const QString &Title);
QString ApplicationStyleSheet(int MaterialOverride = -1);
void ShowSuccessNotice(QWidget *Parent, const QString &Title,
                       const QString &Content);
bool ShowConfirmDialog(QWidget *Parent, const QString &Title,
                       const QString &Content,
                       const QString &ConfirmText = "Confirm",
                       const QString &CancelText = "Cancel");
void QueueThemeApply(QWidget *Window, bool SaveChanges = false,
                     bool UpdateWindow = false);

struct ThemePalette {
  QColor Accent;
  QColor AccentHover;
  QColor AccentPressed;
  QColor PageBackground;
  QColor CardSurface;
  QColor ElevatedSurface;
  QColor SunkenSurface;
  QColor InputSurface;
  QColor TableSurface;
  QColor PopupSurface;
  QColor Border;
  QColor Divider;
  QColor Text;
  QColor MutedText;
  QColor SelectionText;
  QColor Danger;
  QColor Warning;
  QColor Success;
};

struct ThemePresetDefinition {
  const char *Id;
  const char *Label;
  ThemePalette Light;
  ThemePalette Dark;
  ThemeShaders::Style Shader = ThemeShaders::Style::Plain;
};

constexpr bool KDefaultThemeDarkMode = false;
constexpr int KCompactToolbarSpacing = 6;
constexpr int KCompactPageSpacing = 10;
constexpr int KCompactTableRowHeight = 32;
constexpr int KSearchDebounceMs = 150;
constexpr int KStandardSearchWidth = 340;
constexpr int KStandardWideSearchWidth = 380;
constexpr int KStandardButtonWidth = 92;
constexpr int KStandardButtonHeight = 32;
constexpr int KDefaultThemeCornerRadius = 8;
constexpr int KDefaultThemeDensity = 98;
constexpr int KDefaultThemeFontScale = 100;
constexpr int KDefaultThemeWallpaperOpacity = 28;
constexpr int KDefaultThemeBackgroundMaterial = 1;
constexpr const char *KDefaultThemePreset = "default_blue";
constexpr const char *KCustomThemePreset = "custom";

QStringList InstalledFontFamilies() {
  QStringList Families = QFontDatabase::families();
  Families.removeDuplicates();
  Families.sort(Qt::CaseInsensitive);
  return Families;
}

const ThemePalette &DefaultLightThemePalette() {
  static const ThemePalette Palette{
      QColor("#2E6CFF"), QColor("#3E7BFF"), QColor("#2458D9"),
      QColor("#F4F6FA"), QColor("#FFFFFF"), QColor("#F8FAFD"),
      QColor("#EDF1F7"), QColor("#FFFFFF"), QColor("#FFFFFF"),
      QColor("#FFFFFF"), QColor("#D7DDE8"), QColor("#E6EBF2"),
      QColor("#18212F"), QColor("#667287"), QColor("#FFFFFF"),
      QColor("#C53D32"), QColor("#D98A14"), QColor("#1E8A5D")};
  return Palette;
}

const ThemePalette &DefaultDarkThemePalette() {
  static const ThemePalette Palette{
      QColor("#5B8CFF"), QColor("#79A2FF"), QColor("#3F72F0"),
      QColor("#11161F"), QColor("#18212F"), QColor("#202B3A"),
      QColor("#121A26"), QColor("#18212F"), QColor("#141D2A"),
      QColor("#202B3A"), QColor("#2A3547"), QColor("#243043"),
      QColor("#F3F6FB"), QColor("#93A3BC"), QColor("#FFFFFF"),
      QColor("#FF6B5E"), QColor("#FFB347"), QColor("#39C98A")};
  return Palette;
}

const ThemePalette &DefaultThemePalette(bool DarkMode) {
  return DarkMode ? DefaultDarkThemePalette() : DefaultLightThemePalette();
}

const std::array<ThemePresetDefinition, 7> &BuiltInThemePresets() {
  static const std::array<ThemePresetDefinition, 7> Presets{{
      {"default_blue",
       "Default Blue",
       DefaultLightThemePalette(),
       DefaultDarkThemePalette()},
      {"cyan",
       "Cyan",
       {QColor("#0FA3B1"), QColor("#26B7C4"), QColor("#0C8794"),
        QColor("#F2FBFC"), QColor("#FFFFFF"), QColor("#F4FDFE"),
        QColor("#E2F3F6"), QColor("#FFFFFF"), QColor("#FFFFFF"),
        QColor("#FFFFFF"), QColor("#C6E2E7"), QColor("#D7EEF1"),
        QColor("#14212A"), QColor("#5D7484"), QColor("#FFFFFF"),
        QColor("#C53D32"), QColor("#D98A14"), QColor("#1E8A5D")},
       {QColor("#39C5D1"), QColor("#54D3DE"), QColor("#1FAAB8"),
        QColor("#0F171D"), QColor("#15232D"), QColor("#1C2E3A"),
        QColor("#101A22"), QColor("#15232D"), QColor("#12202A"),
        QColor("#1C2E3A"), QColor("#284150"), QColor("#213744"),
        QColor("#ECF7FB"), QColor("#8FAABC"), QColor("#FFFFFF"),
        QColor("#FF6B5E"), QColor("#FFB347"), QColor("#39C98A")}},
      {"indigo",
       "Indigo",
       {QColor("#5B5CE6"), QColor("#7072F0"), QColor("#4546C7"),
        QColor("#F3F4FE"), QColor("#FFFFFF"), QColor("#F7F7FF"),
        QColor("#E9EBFA"), QColor("#FFFFFF"), QColor("#FFFFFF"),
        QColor("#FFFFFF"), QColor("#D3D8F1"), QColor("#E3E6F8"),
        QColor("#171C32"), QColor("#697392"), QColor("#FFFFFF"),
        QColor("#C53D32"), QColor("#D98A14"), QColor("#1E8A5D")},
       {QColor("#8A8CFF"), QColor("#A0A2FF"), QColor("#6D6FF4"),
        QColor("#11131F"), QColor("#191D33"), QColor("#232845"),
        QColor("#13172A"), QColor("#191D33"), QColor("#15192D"),
        QColor("#232845"), QColor("#2B3152"), QColor("#252B48"),
        QColor("#F4F5FF"), QColor("#9CA5CB"), QColor("#FFFFFF"),
        QColor("#FF6B5E"), QColor("#FFB347"), QColor("#39C98A")}},
      {"graphite",
       "Graphite",
       {QColor("#4E6A91"), QColor("#5E7CA6"), QColor("#3F597D"),
        QColor("#F2F4F7"), QColor("#FFFFFF"), QColor("#F7F8FA"),
        QColor("#E7EBF0"), QColor("#FFFFFF"), QColor("#FFFFFF"),
        QColor("#FFFFFF"), QColor("#D2D8E0"), QColor("#E0E5EC"),
        QColor("#1B222C"), QColor("#677587"), QColor("#FFFFFF"),
        QColor("#C53D32"), QColor("#D98A14"), QColor("#1E8A5D")},
       {QColor("#7F9BC3"), QColor("#98B1D4"), QColor("#627EA6"),
        QColor("#101317"), QColor("#181D24"), QColor("#212730"),
        QColor("#12161C"), QColor("#181D24"), QColor("#141920"),
        QColor("#212730"), QColor("#2C3440"), QColor("#252C36"),
        QColor("#EFF3F8"), QColor("#95A2B4"), QColor("#FFFFFF"),
        QColor("#FF6B5E"), QColor("#FFB347"), QColor("#39C98A")}},
      {"aurora", "Aurora",
       {QColor("#176F69"), QColor("#205F66"), QColor("#104E50"),
        QColor("#E7F3F4"), QColor("#F1F9F8"), QColor("#F8FCFC"),
        QColor("#DBEAEF"), QColor("#F7FCFC"), QColor("#F3FAFA"),
        QColor("#F8FCFC"), QColor("#AFCACB"), QColor("#C4DBDA"),
        QColor("#183137"), QColor("#435F66"), QColor("#FFFFFF"),
        QColor("#AC3937"), QColor("#805409"), QColor("#286A46")},
       {QColor("#6DDCC5"), QColor("#91E8D4"), QColor("#54BEAA"),
        QColor("#182238"), QColor("#1F3044"), QColor("#2B3B51"),
        QColor("#19283B"), QColor("#243549"), QColor("#1E2D40"),
        QColor("#26384D"), QColor("#425770"), QColor("#34475F"),
        QColor("#F0FAFC"), QColor("#B0C7D2"), QColor("#102A31"),
        QColor("#FF827A"), QColor("#F2BD76"), QColor("#70CFA1")},
       ThemeShaders::Style::Aurora},
      {"silk", "Silk",
       {QColor("#8A4F3D"), QColor("#784232"), QColor("#673529"),
        QColor("#F3EBE3"), QColor("#FBF5ED"), QColor("#FFF9F0"),
        QColor("#E8DCD4"), QColor("#FDF7F0"), QColor("#FCF6EF"),
        QColor("#FFF9F1"), QColor("#D2BBAD"), QColor("#E1CFC2"),
        QColor("#382723"), QColor("#6B564D"), QColor("#FFFFFF"),
        QColor("#AC3937"), QColor("#805409"), QColor("#286A46")},
       {QColor("#E6AE87"), QColor("#EFBF9E"), QColor("#CC956E"),
        QColor("#322927"), QColor("#3C312E"), QColor("#493B36"),
        QColor("#302724"), QColor("#433632"), QColor("#392F2C"),
        QColor("#493B36"), QColor("#69574F"), QColor("#53453E"),
        QColor("#FCF4EB"), QColor("#CCB9AA"), QColor("#30241F"),
        QColor("#FF827A"), QColor("#F2BD76"), QColor("#70CFA1")},
       ThemeShaders::Style::Silk},
      {"contour", "Contour",
       {QColor("#35694E"), QColor("#295C42"), QColor("#214C37"),
        QColor("#EFEEE0"), QColor("#F6F5E9"), QColor("#FBF9EF"),
        QColor("#E3E4D4"), QColor("#F8F8EB"), QColor("#F6F5E9"),
        QColor("#FAF9EC"), QColor("#B9C4AC"), QColor("#D1D6C1"),
        QColor("#233729"), QColor("#546451"), QColor("#FFFFFF"),
        QColor("#AC3937"), QColor("#805409"), QColor("#286A46")},
       {QColor("#92C6A6"), QColor("#ABD7BA"), QColor("#79AC8D"),
        QColor("#152D29"), QColor("#203A32"), QColor("#2A433B"),
        QColor("#192F28"), QColor("#233C34"), QColor("#203730"),
        QColor("#2A433B"), QColor("#446456"), QColor("#365145"),
        QColor("#EAF5E9"), QColor("#B0C8B7"), QColor("#162D24"),
        QColor("#FF827A"), QColor("#F2BD76"), QColor("#70CFA1")},
       ThemeShaders::Style::Contour},
  }};
  return Presets;
}

const ThemePresetDefinition *FindThemePreset(const QString &Id) {
  for (const ThemePresetDefinition &Preset : BuiltInThemePresets()) {
    if (Id.compare(QLatin1String(Preset.Id), Qt::CaseInsensitive) == 0)
      return &Preset;
  }
  return nullptr;
}

QString NormalizeThemePresetId(const QString &Id) {
  const ThemePresetDefinition *Preset = FindThemePreset(Id);
  if (Preset)
    return QString::fromLatin1(Preset->Id);
  return Id.compare(QLatin1String(KCustomThemePreset), Qt::CaseInsensitive) ==
                 0
             ? QString::fromLatin1(KCustomThemePreset)
             : QString();
}

const ThemePalette &PaletteForPreset(const ThemePresetDefinition &Preset,
                                     bool DarkMode) {
  return DarkMode ? Preset.Dark : Preset.Light;
}

void ApplyThemeColorValues(QJsonObject &ThemeObject,
                           const ThemePalette &Palette) {
  ThemeObject.insert("AccentColor",
                     Palette.Accent.name(QColor::HexRgb).toUpper());
  ThemeObject.insert("AccentHoverColor",
                     Palette.AccentHover.name(QColor::HexRgb).toUpper());
  ThemeObject.insert("AccentPressedColor",
                     Palette.AccentPressed.name(QColor::HexRgb).toUpper());
  ThemeObject.insert("PageBackgroundColor",
                     Palette.PageBackground.name(QColor::HexRgb).toUpper());
  ThemeObject.insert("CardSurfaceColor",
                     Palette.CardSurface.name(QColor::HexRgb).toUpper());
  ThemeObject.insert("SurfaceElevatedColor",
                     Palette.ElevatedSurface.name(QColor::HexRgb).toUpper());
  ThemeObject.insert("SurfaceSunkenColor",
                     Palette.SunkenSurface.name(QColor::HexRgb).toUpper());
  ThemeObject.insert("InputSurfaceColor",
                     Palette.InputSurface.name(QColor::HexRgb).toUpper());
  ThemeObject.insert("TableSurfaceColor",
                     Palette.TableSurface.name(QColor::HexRgb).toUpper());
  ThemeObject.insert("PopupSurfaceColor",
                     Palette.PopupSurface.name(QColor::HexRgb).toUpper());
  ThemeObject.insert("BorderColor",
                     Palette.Border.name(QColor::HexRgb).toUpper());
  ThemeObject.insert("DividerColor",
                     Palette.Divider.name(QColor::HexRgb).toUpper());
  ThemeObject.insert("TextColor", Palette.Text.name(QColor::HexRgb).toUpper());
  ThemeObject.insert("MutedTextColor",
                     Palette.MutedText.name(QColor::HexRgb).toUpper());
  ThemeObject.insert("SelectionTextColor",
                     Palette.SelectionText.name(QColor::HexRgb).toUpper());
  ThemeObject.insert("DangerColor",
                     Palette.Danger.name(QColor::HexRgb).toUpper());
  ThemeObject.insert("WarningColor",
                     Palette.Warning.name(QColor::HexRgb).toUpper());
  ThemeObject.insert("SuccessColor",
                     Palette.Success.name(QColor::HexRgb).toUpper());
  ThemeObject.insert("CornerRadius", KDefaultThemeCornerRadius);
  ThemeObject.insert("FontScale", KDefaultThemeFontScale);
  ThemeObject.insert("Density", KDefaultThemeDensity);
  ThemeObject.insert("BackgroundColor",
                     Palette.PageBackground.name(QColor::HexRgb).toUpper());
  ThemeObject.insert("SurfaceColor",
                     Palette.CardSurface.name(QColor::HexRgb).toUpper());
}

void ApplyPaletteValues(QJsonObject &ThemeObject, const ThemePalette &Palette) {
  ThemeObject.insert("DarkMode", KDefaultThemeDarkMode);
  ThemeObject.insert("BackgroundMaterial", KDefaultThemeBackgroundMaterial);
  ThemeObject.insert("WallpaperOpacity", KDefaultThemeWallpaperOpacity);
  ThemeObject.insert("Preset", KDefaultThemePreset);
  ApplyThemeColorValues(ThemeObject, Palette);
}

void ApplyThemePreset(QJsonObject &ThemeObject, const QString &PresetId,
                      bool DarkMode) {
  const ThemePresetDefinition *Preset = FindThemePreset(PresetId);
  if (!Preset)
    return;
  ThemeObject.insert("Preset", Preset->Id);
  if (Preset->Shader == ThemeShaders::Style::Plain)
    ThemeObject.remove("ShaderPreset");
  else
    ThemeObject.insert("ShaderPreset", Preset->Id);
  ApplyThemeColorValues(ThemeObject, PaletteForPreset(*Preset, DarkMode));
}

void ApplyDefaultThemeValues(QJsonObject &ThemeObject,
                             bool DarkMode = KDefaultThemeDarkMode) {
  ThemeObject.remove("ShaderPreset");
  ThemeObject.insert("BackgroundAnimation", true);
  ThemeObject.insert("DarkMode", DarkMode);
  ThemeObject.insert("BackgroundMaterial", KDefaultThemeBackgroundMaterial);
  ThemeObject.insert("WallpaperOpacity", KDefaultThemeWallpaperOpacity);
  ThemeObject.insert("FontFamily", "");
  ThemeObject.insert("ImGuiFontFile", "");
  ThemeObject.insert("ImGuiLogoFontFile", "");
  ThemeObject.insert("Preset", KDefaultThemePreset);
  ApplyThemeColorValues(ThemeObject, DefaultThemePalette(DarkMode));
}

bool ThemeObjectMatchesPalette(const QJsonObject &ThemeObject,
                               const ThemePalette &Palette) {
  const std::array<std::pair<const char *, QColor>, 18> Entries{{
      {"AccentColor", Palette.Accent},
      {"AccentHoverColor", Palette.AccentHover},
      {"AccentPressedColor", Palette.AccentPressed},
      {"PageBackgroundColor", Palette.PageBackground},
      {"CardSurfaceColor", Palette.CardSurface},
      {"SurfaceElevatedColor", Palette.ElevatedSurface},
      {"SurfaceSunkenColor", Palette.SunkenSurface},
      {"InputSurfaceColor", Palette.InputSurface},
      {"TableSurfaceColor", Palette.TableSurface},
      {"PopupSurfaceColor", Palette.PopupSurface},
      {"BorderColor", Palette.Border},
      {"DividerColor", Palette.Divider},
      {"TextColor", Palette.Text},
      {"MutedTextColor", Palette.MutedText},
      {"SelectionTextColor", Palette.SelectionText},
      {"DangerColor", Palette.Danger},
      {"WarningColor", Palette.Warning},
      {"SuccessColor", Palette.Success},
  }};
  for (const auto &[Key, Color] : Entries) {
    if (ThemeObject.value(Key).toString().toUpper() !=
        Color.name(QColor::HexRgb).toUpper())
      return false;
  }
  return ThemeObject.value("BackgroundColor").toString().toUpper() ==
             Palette.PageBackground.name(QColor::HexRgb).toUpper() &&
         ThemeObject.value("SurfaceColor").toString().toUpper() ==
             Palette.CardSurface.name(QColor::HexRgb).toUpper();
}

QString InferThemePresetId(const QJsonObject &ThemeObject, bool DarkMode) {
  for (const ThemePresetDefinition &Preset : BuiltInThemePresets()) {
    if (ThemeObjectMatchesPalette(ThemeObject, PaletteForPreset(Preset, DarkMode)))
      return QString::fromLatin1(Preset.Id);
  }
  return QString::fromLatin1(KCustomThemePreset);
}

QColor BlendColors(const QColor &Base, const QColor &Overlay, qreal Amount) {
  const qreal Ratio = std::clamp(Amount, 0.0, 1.0);
  return QColor::fromRgbF(
      Base.redF() * (1.0 - Ratio) + Overlay.redF() * Ratio,
      Base.greenF() * (1.0 - Ratio) + Overlay.greenF() * Ratio,
      Base.blueF() * (1.0 - Ratio) + Overlay.blueF() * Ratio,
      Base.alphaF() * (1.0 - Ratio) + Overlay.alphaF() * Ratio);
}

QColor WithAlpha(const QColor &Color, int Alpha) {
  QColor Result = Color;
  Result.setAlpha(std::clamp(Alpha, 0, 255));
  return Result;
}

ThemePalette CurrentThemePalette() {
  const bool DarkMode =
      ConfigurationValue("Theme", "DarkMode", KDefaultThemeDarkMode).toBool();
  const ThemePalette &Defaults = DefaultThemePalette(DarkMode);
  ThemePalette Palette;
  Palette.Accent = ConfiguredColor("AccentColor", Defaults.Accent);
  Palette.AccentHover =
      ConfiguredColor("AccentHoverColor", Defaults.AccentHover);
  Palette.AccentPressed =
      ConfiguredColor("AccentPressedColor", Defaults.AccentPressed);
  Palette.PageBackground = ConfiguredColor(
      "PageBackgroundColor",
      ConfiguredColor("BackgroundColor", Defaults.PageBackground));
  Palette.CardSurface =
      ConfiguredColor("CardSurfaceColor",
                      ConfiguredColor("SurfaceColor", Defaults.CardSurface));
  Palette.ElevatedSurface =
      ConfiguredColor("SurfaceElevatedColor", Defaults.ElevatedSurface);
  Palette.SunkenSurface =
      ConfiguredColor("SurfaceSunkenColor", Defaults.SunkenSurface);
  Palette.InputSurface =
      ConfiguredColor("InputSurfaceColor",
                      ConfiguredColor("SurfaceColor", Defaults.InputSurface));
  Palette.TableSurface =
      ConfiguredColor("TableSurfaceColor",
                      ConfiguredColor("SurfaceColor", Defaults.TableSurface));
  Palette.PopupSurface =
      ConfiguredColor("PopupSurfaceColor", Defaults.PopupSurface);
  Palette.Border = ConfiguredColor("BorderColor", Defaults.Border);
  Palette.Divider = ConfiguredColor("DividerColor", Defaults.Divider);
  Palette.Text = ConfiguredColor("TextColor", Defaults.Text);
  Palette.MutedText = ConfiguredColor("MutedTextColor", Defaults.MutedText);
  Palette.SelectionText =
      ConfiguredColor("SelectionTextColor", Defaults.SelectionText);
  Palette.Danger = ConfiguredColor("DangerColor", Defaults.Danger);
  Palette.Warning = ConfiguredColor("WarningColor", Defaults.Warning);
  Palette.Success = ConfiguredColor("SuccessColor", Defaults.Success);
  return Palette;
}

void EnsureThemeConfiguration() {
  // 主题配置兜底：缺失的 Theme 键逐一用当前明暗模式的默认值补齐，
  // 保证后续所有读取 Theme.* 的地方都有确定值。
  QJsonObject ThemeObject = Configuration.value("Theme").toObject();
  const bool DarkMode =
      ThemeObject.value("DarkMode").toBool(KDefaultThemeDarkMode);
  const QString Id = ThemeObject.value("Preset").toString();
  const auto *Preset = FindThemePreset(Id == KCustomThemePreset
      ? ThemeObject.value("ShaderPreset").toString() : Id);
  const ThemePalette &Defaults = Preset ? PaletteForPreset(*Preset, DarkMode) : DefaultThemePalette(DarkMode);
  if (Preset && Preset->Shader != ThemeShaders::Style::Plain && Id != KCustomThemePreset)
    ThemeObject.insert("ShaderPreset", Preset->Id);
  const std::array<std::pair<const char *, QJsonValue>, 28> DefaultEntries{
      {{"DarkMode", KDefaultThemeDarkMode},
       {"Preset", KDefaultThemePreset},
       {"BackgroundAnimation", true},
       {"BackgroundMaterial", KDefaultThemeBackgroundMaterial},
       {"WallpaperPath", ""},
       {"WallpaperMode", 0},
       {"WallpaperOpacity", KDefaultThemeWallpaperOpacity},
       {"FontFamily", ""},
       {"ImGuiFontFile", ""},
       {"ImGuiLogoFontFile", ""},
       {"AccentColor", Defaults.Accent.name(QColor::HexRgb).toUpper()},
       {"AccentHoverColor",
        Defaults.AccentHover.name(QColor::HexRgb).toUpper()},
       {"AccentPressedColor",
        Defaults.AccentPressed.name(QColor::HexRgb).toUpper()},
       {"PageBackgroundColor",
        Defaults.PageBackground.name(QColor::HexRgb).toUpper()},
       {"CardSurfaceColor",
        Defaults.CardSurface.name(QColor::HexRgb).toUpper()},
       {"SurfaceElevatedColor",
        Defaults.ElevatedSurface.name(QColor::HexRgb).toUpper()},
       {"SurfaceSunkenColor",
        Defaults.SunkenSurface.name(QColor::HexRgb).toUpper()},
       {"InputSurfaceColor",
        Defaults.InputSurface.name(QColor::HexRgb).toUpper()},
       {"TableSurfaceColor",
        Defaults.TableSurface.name(QColor::HexRgb).toUpper()},
       {"PopupSurfaceColor",
        Defaults.PopupSurface.name(QColor::HexRgb).toUpper()},
       {"TextColor", Defaults.Text.name(QColor::HexRgb).toUpper()},
       {"MutedTextColor", Defaults.MutedText.name(QColor::HexRgb).toUpper()},
       {"BorderColor", Defaults.Border.name(QColor::HexRgb).toUpper()},
       {"DividerColor", Defaults.Divider.name(QColor::HexRgb).toUpper()},
       {"SelectionTextColor",
        Defaults.SelectionText.name(QColor::HexRgb).toUpper()},
       {"DangerColor", Defaults.Danger.name(QColor::HexRgb).toUpper()},
       {"WarningColor", Defaults.Warning.name(QColor::HexRgb).toUpper()},
       {"SuccessColor", Defaults.Success.name(QColor::HexRgb).toUpper()}}};
  bool Changed = ThemeObject != Configuration.value("Theme").toObject();
  for (const auto &[Key, Value] : DefaultEntries) {
    if (!ThemeObject.contains(Key)) {
      ThemeObject.insert(Key, Value);
      Changed = true;
    }
  }
  const QString NormalizedPreset =
      NormalizeThemePresetId(ThemeObject.value("Preset").toString());
  if (NormalizedPreset.isEmpty()) {
    ThemeObject.insert("Preset", InferThemePresetId(ThemeObject, DarkMode));
    Changed = true;
  } else if (ThemeObject.value("Preset").toString() != NormalizedPreset) {
    ThemeObject.insert("Preset", NormalizedPreset);
    Changed = true;
  }
  if (ThemeObject.contains("MenuCornerRadius")) {
    ThemeObject.remove("MenuCornerRadius");
    Changed = true;
  }
  if (!ThemeObject.contains("Density")) {
    ThemeObject.insert("Density", KDefaultThemeDensity);
    Changed = true;
  }
  if (!ThemeObject.contains("CornerRadius")) {
    ThemeObject.insert("CornerRadius", KDefaultThemeCornerRadius);
    Changed = true;
  }
  if (!ThemeObject.contains("FontScale")) {
    ThemeObject.insert("FontScale", KDefaultThemeFontScale);
    Changed = true;
  }
  if (ThemeObject.value("BackgroundColor").toString().isEmpty()) {
    ThemeObject.insert("BackgroundColor",
                       ThemeObject.value("PageBackgroundColor").toString());
    Changed = true;
  }
  if (ThemeObject.value("SurfaceColor").toString().isEmpty()) {
    ThemeObject.insert("SurfaceColor",
                       ThemeObject.value("CardSurfaceColor").toString());
    Changed = true;
  }
  if (Changed || !Configuration.contains("Theme")) {
    Configuration.insert("Theme", ThemeObject);
    Changed = true;
  }

  QJsonObject PerformanceObject = Configuration.value("Performance").toObject();
  const std::array<std::pair<const char *, QJsonValue>, 4> PerformanceDefaults{{
      {"Policy", "balanced"},
      {"AggressiveOptimization", false},
      {"MsdfThreads", 0},
      {"CpuCapacityOverride", 0},
  }};
  for (const auto &[Key, Value] : PerformanceDefaults) {
    if (!PerformanceObject.contains(Key)) {
      PerformanceObject.insert(Key, Value);
      Changed = true;
    }
  }
  if (PerformanceObject.value("MsdfThreads").toInt() < 0 ||
      PerformanceObject.value("MsdfThreads").toInt() > 8) {
    PerformanceObject.insert("MsdfThreads", std::clamp(
        PerformanceObject.value("MsdfThreads").toInt(), 0, 8));
    Changed = true;
  }
  if (PerformanceObject.value("CpuCapacityOverride").toInt() < 0 ||
      PerformanceObject.value("CpuCapacityOverride").toInt() >
          AegisNT::KPerformancePolicyMaxCpuCapacity) {
    PerformanceObject.insert("CpuCapacityOverride", std::clamp(
      PerformanceObject.value("CpuCapacityOverride").toInt(), 0,
        AegisNT::KPerformancePolicyMaxCpuCapacity));
    Changed = true;
  }
  if (PerformanceObject != Configuration.value("Performance").toObject()) {
    Configuration.insert("Performance", PerformanceObject);
    Changed = true;
  }

  QJsonObject VisualObject = Configuration.value("Visual").toObject();
  if (!VisualObject.contains("ModuleList")) {
    VisualObject.insert("ModuleList", false);
    Changed = true;
  }
  QJsonObject ModuleListAppearance = VisualObject.value("ModuleListAppearance").toObject();
  const std::array<std::pair<const char *, QJsonValue>, 15> ModuleListDefaults{{
      {"FontSize", 30}, {"Opacity", 92}, {"Margin", 24}, {"SortByWidth", true},
      {"TextColorMode", "Gradient"}, {"TextColor", "#FF77F2FE"},
      {"GradientStartColor", "#FF77F2FE"}, {"GradientEndColor", "#FF54ACFF"},
      {"GradientDirection", "Horizontal"}, {"StatusColor", "#FFFFAC9B"},
      {"TextGlowEnabled", false}, {"GlowColor", "#FF54ACFF"},
      {"GlowIntensity", 55}, {"OutlineColor", "#FF050C15"},
      {"RailColor", "#FFE4F5F1"},
  }};
  for (const auto &[Key, Value] : ModuleListDefaults) {
    if (!ModuleListAppearance.contains(Key)) {
      ModuleListAppearance.insert(Key, Value);
      Changed = true;
    }
  }
  if (ModuleListAppearance != VisualObject.value("ModuleListAppearance").toObject()) {
    VisualObject.insert("ModuleListAppearance", ModuleListAppearance);
    Changed = true;
  }
  QJsonObject IslandAppearance = VisualObject.value("IslandAppearance").toObject();
  const std::array<std::pair<const char *, QJsonValue>, 6> IslandDefaults{{
      {"ShowFps", false}, {"ShowBattery", false}, {"ShowNetwork", false},
      {"ShowUptime", false}, {"MusicLyricsEnabled", true},
      {"LyricsOffsetMs", 0},
  }};
  for (const auto &[Key, Value] : IslandDefaults) {
    if (!IslandAppearance.contains(Key)) {
      IslandAppearance.insert(Key, Value);
      Changed = true;
    }
  }
  if (IslandAppearance != VisualObject.value("IslandAppearance").toObject()) {
    VisualObject.insert("IslandAppearance", IslandAppearance);
    Changed = true;
  }
  if (VisualObject != Configuration.value("Visual").toObject()) {
    Configuration.insert("Visual", VisualObject);
    Changed = true;
  }
  if (Changed)
    SaveConfiguration();
}

QJsonObject ConfigurationSection(const QString &Section) {
  return Configuration.value(Section).toObject();
}

QJsonValue ConfigurationValue(const QString &Section, const QString &Key,
                              const QJsonValue &Fallback) {
  return ConfigurationSection(Section).value(Key).isUndefined()
             ? Fallback
             : ConfigurationSection(Section).value(Key);
}

ThemeShaders::Style ConfiguredShaderStyle() {
  const QString Id = ConfigurationValue("Theme", "Preset", KDefaultThemePreset).toString();
  const auto *Preset = FindThemePreset(Id == KCustomThemePreset
      ? ConfigurationValue("Theme", "ShaderPreset", "").toString() : Id);
  return Preset ? Preset->Shader : ThemeShaders::Style::Plain;
}

void ConfigureThemeBackdrop(QWidget *Window) {
  if (!Window->isWindow() || Window->objectName() == "AegisChatWindow")
    return;
  const ThemePalette Palette = CurrentThemePalette();
  ThemeBackdrop::Configure(Window, ConfiguredShaderStyle(),
      ConfigurationValue("Theme", "DarkMode", KDefaultThemeDarkMode).toBool(),
      Palette.PageBackground, Palette.Accent,
      ConfigurationValue("Theme", "BackgroundAnimation", true).toBool());
}

void SetConfigurationValue(const QString &Section, const QString &Key,
                           const QJsonValue &Value) {
  QJsonObject Object = ConfigurationSection(Section);
  Object.insert(Key, Value);
  Configuration.insert(Section, Object);
  SaveConfiguration();
}

void SetConfigurationValueTransient(const QString &Section, const QString &Key,
                                    const QJsonValue &Value) {
  QJsonObject Object = ConfigurationSection(Section);
  Object.insert(Key, Value);
  Configuration.insert(Section, Object);
  BumpConfigurationGeneration();
}

QStringList ConfigurationPaths(const QString &Section,
                               const QString &Fallback) {
  QStringList Paths;
  for (const QJsonValue &Value :
       ConfigurationValue(Section, "Paths", QJsonArray()).toArray())
    Paths.append(Value.toString());
  if (Paths.isEmpty())
    Paths.append(Fallback);
  return Paths;
}

void SetConfigurationPath(const QString &Section, const QString &Path) {
  QJsonArray Paths;
  Paths.append(Path);
  SetConfigurationValue(Section, "Paths", Paths);
}

QColor ConfiguredColor(const QString &Key, const QColor &Fallback) {
  const QColor Color(ConfigurationValue("Theme", Key, "").toString());
  return Color.isValid() ? Color : Fallback;
}

void ReplaceThemeColorIfMatchesDefault(QJsonObject &ThemeObject,
                                       const char *Key,
                                       const QColor &From,
                                       const QColor &To) {
  const QString Current = ThemeObject.value(Key).toString().toUpper();
  if (Current.isEmpty() || Current == From.name(QColor::HexRgb).toUpper())
    ThemeObject.insert(Key, To.name(QColor::HexRgb).toUpper());
}

void SyncThemeDefaultsForMode(QJsonObject &ThemeObject, bool DarkMode) {
  const QString PresetId =
      NormalizeThemePresetId(ThemeObject.value("Preset").toString());
  if (const ThemePresetDefinition *Preset = FindThemePreset(PresetId)) {
    ThemeObject.insert("DarkMode", DarkMode);
    ApplyThemePreset(ThemeObject, Preset->Id, DarkMode);
    return;
  }
  const auto *BasePreset = FindThemePreset(ThemeObject.value("ShaderPreset").toString());
  const ThemePalette &From = BasePreset ? PaletteForPreset(*BasePreset, !DarkMode) : DefaultThemePalette(!DarkMode);
  const ThemePalette &To = BasePreset ? PaletteForPreset(*BasePreset, DarkMode) : DefaultThemePalette(DarkMode);
  ThemeObject.insert("DarkMode", DarkMode);
  ThemeObject.insert("Preset", KCustomThemePreset);
  ReplaceThemeColorIfMatchesDefault(ThemeObject, "AccentColor", From.Accent,
                                    To.Accent);
  ReplaceThemeColorIfMatchesDefault(ThemeObject, "AccentHoverColor",
                                    From.AccentHover, To.AccentHover);
  ReplaceThemeColorIfMatchesDefault(ThemeObject, "AccentPressedColor",
                                    From.AccentPressed, To.AccentPressed);
  ReplaceThemeColorIfMatchesDefault(ThemeObject, "PageBackgroundColor",
                                    From.PageBackground, To.PageBackground);
  ReplaceThemeColorIfMatchesDefault(ThemeObject, "CardSurfaceColor",
                                    From.CardSurface, To.CardSurface);
  ReplaceThemeColorIfMatchesDefault(ThemeObject, "SurfaceElevatedColor",
                                    From.ElevatedSurface, To.ElevatedSurface);
  ReplaceThemeColorIfMatchesDefault(ThemeObject, "SurfaceSunkenColor",
                                    From.SunkenSurface, To.SunkenSurface);
  ReplaceThemeColorIfMatchesDefault(ThemeObject, "InputSurfaceColor",
                                    From.InputSurface, To.InputSurface);
  ReplaceThemeColorIfMatchesDefault(ThemeObject, "TableSurfaceColor",
                                    From.TableSurface, To.TableSurface);
  ReplaceThemeColorIfMatchesDefault(ThemeObject, "PopupSurfaceColor",
                                    From.PopupSurface, To.PopupSurface);
  ReplaceThemeColorIfMatchesDefault(ThemeObject, "BorderColor", From.Border,
                                    To.Border);
  ReplaceThemeColorIfMatchesDefault(ThemeObject, "DividerColor", From.Divider,
                                    To.Divider);
  ReplaceThemeColorIfMatchesDefault(ThemeObject, "TextColor", From.Text,
                                    To.Text);
  ReplaceThemeColorIfMatchesDefault(ThemeObject, "MutedTextColor",
                                    From.MutedText, To.MutedText);
  ReplaceThemeColorIfMatchesDefault(ThemeObject, "SelectionTextColor",
                                    From.SelectionText, To.SelectionText);
  ReplaceThemeColorIfMatchesDefault(ThemeObject, "DangerColor", From.Danger,
                                    To.Danger);
  ReplaceThemeColorIfMatchesDefault(ThemeObject, "WarningColor", From.Warning,
                                    To.Warning);
  ReplaceThemeColorIfMatchesDefault(ThemeObject, "SuccessColor", From.Success,
                                    To.Success);
  ReplaceThemeColorIfMatchesDefault(ThemeObject, "BackgroundColor",
                                    From.PageBackground, To.PageBackground);
  ReplaceThemeColorIfMatchesDefault(ThemeObject, "SurfaceColor",
                                    From.CardSurface, To.CardSurface);
}

QColor PrimaryTextColor() { return CurrentThemePalette().Text; }

QColor MutedTextColor() { return CurrentThemePalette().MutedText; }

QString CssColor(const QColor &Color) {
  return QString("rgba(%1, %2, %3, %4)")
      .arg(Color.red())
      .arg(Color.green())
      .arg(Color.blue())
      .arg(Color.alpha());
}

QColor WindowBackdropFill(const QWidget *Window) {
  const int Material = Window->property("ThemeBackdropEffectiveMaterial").toInt();
  if (Material == 0 || !Window->property("ThemeBackdropSupported").toBool())
    return Window->palette().color(QPalette::Window);
  // 深色 Mica Alt 的暗部可能降到纯黑，只在窗口底层叠一次主题色。
  if (Material == 1 && Window->property("ThemeNativeDarkMode").toBool()) {
    const QColor Base = Window->palette().color(QPalette::Window);
    return WithAlpha(BlendColors(Base, Qt::white, 0.20), 68);
  }
  return Qt::transparent;
}

bool ApplyWindowBackdrop(QWidget *Window, int Material) {
  if (!Window)
    return false;
  if (ConfiguredShaderStyle() != ThemeShaders::Style::Plain)
    Material = 0;
  const WId Id = Window->winId();
  const HWND Handle = reinterpret_cast<HWND>(Id);
  const bool DarkMode = ConfigurationValue("Theme", "DarkMode", KDefaultThemeDarkMode).toBool();
  if (Window->property("ThemeBackdropHandle").toULongLong() == quint64(Id) &&
      Window->property("ThemeBackdropRequest").toInt() == Material &&
      Window->property("ThemeNativeDarkMode").toBool() == DarkMode)
    return Window->property("ThemeBackdropSupported").toBool();

  auto *WindowAgent = Window->findChild<QWK::WidgetWindowAgent *>(
      QString(), Qt::FindDirectChildrenOnly);
  Platform::ApplyLiquidGlassBackdrop(Handle, DarkMode, false);
  bool Supported = Material == 0;
  if (WindowAgent) {
    WindowAgent->setWindowAttribute("dark-mode", DarkMode);
    for (const QString &Attribute : {QStringLiteral("dwm-blur"), QStringLiteral("acrylic-material"),
                                    QStringLiteral("mica"), QStringLiteral("mica-alt")})
      WindowAgent->setWindowAttribute(Attribute, false);
    if (Material == 1)
      Supported = WindowAgent->setWindowAttribute("mica-alt", true) ||
                  WindowAgent->setWindowAttribute("mica", true);
    else if (Material == 2)
      Supported = WindowAgent->setWindowAttribute("acrylic-material", true) ||
                  WindowAgent->setWindowAttribute("dwm-blur", true);
  } else {
    const bool Native = Platform::ApplyDialogBackdrop(Handle, Material, DarkMode);
    Supported = Material == 0 || Native;
    if (Material == 2 && !Supported)
      Supported = Platform::ApplyLiquidGlassBackdrop(Handle, DarkMode, true);
  }
  if (Material == 3)
    Supported = Platform::ApplyLiquidGlassBackdrop(Handle, DarkMode, true);
  const int EffectiveMaterial = Supported || Material == 3 ? Material : 0;
  Window->setAttribute(Qt::WA_StyledBackground, true);
  const bool MaterialActive = Supported && EffectiveMaterial != 0;
  Window->setAttribute(Qt::WA_NoSystemBackground, MaterialActive);
  Window->setAutoFillBackground(!MaterialActive);
  Window->setProperty("ThemeBackdropHandle", quint64(Id));
  Window->setProperty("ThemeBackdropRequest", Material);
  Window->setProperty("ThemeNativeDarkMode", DarkMode);
  Window->setProperty("ThemeBackdropSupported", Supported);
  Window->setProperty("ThemeBackdropEffectiveMaterial", EffectiveMaterial);
  Window->setProperty("LiquidGlassDarkMode", DarkMode);
  Window->setProperty("LiquidGlassNativeBackend", Material == 3 && Supported
                      ? "desktop-blur" : QVariant());
  Window->update();
  return Supported;
}

void ApplyWorkspaceStyle(QWidget *Window, int Material) {
  AegisNT::FluentMaterial::ApplyWindowStyle(Window, ApplicationStyleSheet(Material), Material);
}

void ScheduleBackdropRefresh(QWidget *Window) {
  if (!Window || Window->property("ThemeBackdropRefreshPending").toBool() ||
      Window->property("ThemeAppearanceFinalizePending").toBool() ||
      Window->property("ThemeBackdropApplying").toBool() ||
      Window->property("ThemeApplyQueued").toBool())
    return;

  Window->setProperty("ThemeBackdropRefreshPending", true);
  QPointer<QWidget> Guard(Window);
  QTimer::singleShot(30, Window, [Guard] {
    if (!Guard)
      return;
    Guard->setProperty("ThemeBackdropRefreshPending", false);
    // 外观更新会负责最终重绘，不在更新期间重复设置材质。
    if (Guard->property("ThemeAppearanceFinalizePending").toBool() ||
        Guard->property("ThemeBackdropApplying").toBool())
      return;
    const int Material =
        std::clamp(ConfigurationValue("Theme", "BackgroundMaterial",
                                      KDefaultThemeBackgroundMaterial)
                       .toInt(),
                   0, 3);
    const int PreviousMaterial =
        Guard->property("ThemeBackdropEffectiveMaterial").toInt();
    ApplyWindowBackdrop(Guard, Material);
    const int EffectiveMaterial =
        Guard->property("ThemeBackdropEffectiveMaterial").toInt();
    // 移动/恢复窗口只刷新背景，不重设所有子控件的样式表。
    if (EffectiveMaterial != PreviousMaterial) {
      ApplyWorkspaceStyle(Guard, EffectiveMaterial);
      LiquidGlass::RefreshSurfaces(Guard);
    }
    if (EffectiveMaterial != 3 || EffectiveMaterial != PreviousMaterial)
      Guard->update();
  });
}

void RefreshOpenDialogMaterials(int Material);

void ScheduleAppearanceFinalize(QWidget *Window, int RequestedMaterial) {
  if (!Window)
    return;

  Window->setProperty("ThemeRequestedMaterial", RequestedMaterial);
  if (Window->property("ThemeAppearanceFinalizePending").toBool())
    return;

  Window->setProperty("ThemeAppearanceFinalizePending", true);
  QPointer<QWidget> Guard(Window);
  QTimer::singleShot(180, Window, [Guard] {
    if (!Guard)
      return;
    const int Material =
        std::clamp(Guard->property("ThemeRequestedMaterial").toInt(), 0, 3);
    Guard->setProperty("ThemeBackdropApplying", true);

    // 样式跟随实际生效的材质，包括系统不支持时的不透明回退。
    ApplyWindowBackdrop(Guard, Material);

    const int EffectiveMaterial =
        Guard->property("ThemeBackdropEffectiveMaterial").toInt();
    if (Guard->property("ThemeStyledMaterial").toInt() != EffectiveMaterial) {
      ApplyWorkspaceStyle(Guard, EffectiveMaterial);
      LiquidGlass::RefreshSurfaces(Guard);
    }

    Guard->setProperty("ThemeBackdropApplying", false);
    Guard->setProperty("ThemeAppearanceFinalizePending", false);
    RefreshOpenDialogMaterials(Material);
    Guard->update();
  });
}

QString ApplicationStyleSheet(int MaterialOverride) {
  ThemePalette Palette = CurrentThemePalette();
  QColor PageBackground = Palette.PageBackground;
  QColor CardSurface = Palette.CardSurface;
  QColor ElevatedSurface = Palette.ElevatedSurface;
  QColor SunkenSurface = Palette.SunkenSurface;
  QColor InputSurface = Palette.InputSurface;
  QColor TableSurface = Palette.TableSurface;
  QColor PopupSurface = Palette.PopupSurface;
  const QColor Text = Palette.Text;
  const QColor MutedText = Palette.MutedText;
  QColor Border = Palette.Border;
  QColor Divider = Palette.Divider;
  const QColor Accent = Palette.Accent;
  const QColor AccentHover = Palette.AccentHover;
  const QColor AccentPressed = Palette.AccentPressed;
  const QColor SelectionText = Palette.SelectionText;
  const QColor Danger = Palette.Danger;
  const QColor Warning = Palette.Warning;
  const QColor Success = Palette.Success;
  const int CornerRadius = std::clamp(
      ConfigurationValue("Theme", "CornerRadius", KDefaultThemeCornerRadius)
          .toInt(),
      0, 12);
  const int Density = std::clamp(
      ConfigurationValue("Theme", "Density", KDefaultThemeDensity).toInt(), 80,
      120);
  const int Material =
      MaterialOverride >= 0
          ? std::clamp(MaterialOverride, 0, 3)
          : std::clamp(ConfigurationValue("Theme", "BackgroundMaterial",
                                          KDefaultThemeBackgroundMaterial)
                           .toInt(),
                       0, 3);
  const bool DarkMode =
      ConfigurationValue("Theme", "DarkMode", KDefaultThemeDarkMode).toBool();
  const bool WallpaperEnabled =
      !ConfigurationValue("Theme", "WallpaperPath", "").toString().isEmpty();
  // 内容区统一着色，页面容器保持透明，避免切页动画改变底色叠加层数。
  const bool Shader = ConfiguredShaderStyle() != ThemeShaders::Style::Plain;
  if (Shader) {
    PageBackground.setAlpha(0);
    CardSurface.setAlpha(DarkMode ? 190 : 184);
    ElevatedSurface.setAlpha(222);
  } else if (Material == 1) {
    // 系统云母已经带有壁纸色调，嵌套页面直接透出同一层 DWM 背景。
    PageBackground.setAlpha(0);
    CardSurface.setAlpha(DarkMode ? 80 : 92);
    ElevatedSurface.setAlpha(DarkMode ? 112 : 124);
    SunkenSurface.setAlpha(DarkMode ? 84 : 96);
    InputSurface = WithAlpha(InputSurface, 170);
    TableSurface = WithAlpha(TableSurface, 166);
    PopupSurface = WithAlpha(PopupSurface, 208);
    Border.setAlpha(136);
  } else if (Material == 2) {
    PageBackground = WithAlpha(PageBackground, 148);
    CardSurface = WithAlpha(CardSurface, 220);
    ElevatedSurface = WithAlpha(ElevatedSurface, 232);
    SunkenSurface = WithAlpha(SunkenSurface, 206);
    InputSurface = WithAlpha(InputSurface, 216);
    TableSurface = WithAlpha(TableSurface, 210);
    PopupSurface = WithAlpha(PopupSurface, 234);
  } else if (Material == 3) {
    const QColor Glint = DarkMode ? QColor("#B9D1F2") : QColor(Qt::white);
    PageBackground = WithAlpha(PageBackground, 0);
    CardSurface = WithAlpha(BlendColors(CardSurface, Glint, 0.02), DarkMode ? 42 : 48);
    ElevatedSurface = WithAlpha(ElevatedSurface, DarkMode ? 48 : 64);
    SunkenSurface = WithAlpha(SunkenSurface, DarkMode ? 24 : 48);
    InputSurface = WithAlpha(InputSurface, DarkMode ? 40 : 72);
    TableSurface = WithAlpha(TableSurface, DarkMode ? 32 : 72);
    PopupSurface = WithAlpha(PopupSurface, DarkMode ? 242 : 248);
    Border = WithAlpha(Glint, DarkMode ? 24 : 62);
    Divider = WithAlpha(Divider, DarkMode ? 18 : 36);
  }
  if (WallpaperEnabled) {
    PageBackground.setAlpha(std::min(PageBackground.alpha(), 92));
    CardSurface.setAlpha(std::min(CardSurface.alpha(), 206));
    ElevatedSurface.setAlpha(std::min(ElevatedSurface.alpha(), 220));
    SunkenSurface.setAlpha(std::min(SunkenSurface.alpha(), 184));
    InputSurface.setAlpha(std::min(InputSurface.alpha(), 202));
    TableSurface.setAlpha(std::min(TableSurface.alpha(), 196));
    PopupSurface.setAlpha(std::min(PopupSurface.alpha(), 224));
  }
  const int HeaderPadding = std::clamp(qRound(6.0 * Density / 100.0), 4, 8);
  const int MenuVerticalPadding =
      std::clamp(qRound(7.0 * Density / 100.0), 5, 9);
  const QColor HoverOverlay = BlendColors(
      CardSurface, AccentHover, Material == 1 ? 0.08 : 0.12);
  const QColor PressedOverlay = BlendColors(
      CardSurface, AccentPressed, Material == 1 ? 0.12 : 0.18);
  const QColor InputBorder = BlendColors(Border, Accent, 0.18);
  QColor SidebarSurface = BlendColors(CardSurface, ElevatedSurface, 0.35);
  // 侧边栏保留半透明色调。
  if (Shader)
    SidebarSurface.setAlpha(126);
  else if (Material == 1)
    SidebarSurface.setAlpha(DarkMode ? 48 : 56);
  else if (Material == 2)
    SidebarSurface.setAlpha(std::min(SidebarSurface.alpha(), 130));
  else if (Material == 3)
    SidebarSurface.setAlpha(std::min(SidebarSurface.alpha(), 110));
  QString Style = R"QSS(
        QFrame#Sidebar, QWidget#Brand { background: {{SIDEBAR_SURFACE}}; border: none; }
        QWidget#WindowBody { background: transparent; }
        QWidget[VisualTransparentContainer="true"] {
            background: transparent;
            border: none;
        }
        QTabWidget[VisualTransparentContainer="true"]::pane {
            background: transparent;
            border: none;
        }
        QFrame#TitleBar { background: transparent; border: none; }
        QPushButton#TitleBarIcon,
        QPushButton#TitleBarMinimize,
        QPushButton#TitleBarMaximize,
        QPushButton#TitleBarClose {
            background: transparent;
            border: none;
            border-radius: 0;
            padding: 0;
        }
        QPushButton#TitleBarIcon:hover,
        QPushButton#TitleBarMinimize:hover,
        QPushButton#TitleBarMaximize:hover { background: rgba(128, 128, 128, 32); }
        QPushButton#TitleBarClose:hover { background: #C42B1C; color: white; }
        QPushButton#TitleBarClose:pressed { background: #A4261A; color: white; }
        QWidget#Content { background: {{PAGE_BACKGROUND}}; }
        QWidget#InformationContent,
        QWidget#SettingsContent,
        QScrollArea#InformationScroll,
        QScrollArea#SettingsScroll {
            background: {{PAGE_BACKGROUND}};
            border: none;
        }
        QFrame#toolPanel, QFrame#settingRow {
            background: {{CARD_SURFACE}};
            border: 1px solid {{BORDER}};
            border-radius: {{CARD_RADIUS}}px;
        }
        QFrame#ThemePreviewCard {
            background: {{POPUP_SURFACE}};
            border: 1px solid {{BORDER}};
            border-radius: {{CARD_RADIUS}}px;
        }
        QFrame#ThemePreviewNavItem,
        QFrame#ThemePreviewTableRow,
        QFrame#ThemePreviewStatusGood,
        QFrame#ThemePreviewStatusWarn,
        QFrame#ThemePreviewStatusDanger {
            border-radius: {{SMALL_RADIUS}}px;
        }
        QFrame#ThemePreviewNavItem {
            background: {{HOVER_SURFACE}};
            border: 1px solid {{PRESSED_SURFACE}};
        }
        QFrame#ThemePreviewTableRow {
            background: {{TABLE_SURFACE}};
            border: 1px solid {{DIVIDER}};
        }
        QFrame#ThemePreviewStatusGood { background: {{SUCCESS_TINT}}; }
        QFrame#ThemePreviewStatusWarn { background: {{WARNING_TINT}}; }
        QFrame#ThemePreviewStatusDanger { background: {{DANGER_TINT}}; }
        QFrame#settingRow QLabel { color: {{TEXT}}; }
        QLabel[TextRole="Muted"] { color: {{MUTED_TEXT}}; }
        QLabel, QAbstractButton, QLineEdit, QTextEdit, QPlainTextEdit,
        QTreeView, QTableView, QTableWidget, QListWidget { color: {{TEXT}}; }
        QTreeView, QTableView, QTableWidget, QListWidget, QLineEdit, QTextEdit, QPlainTextEdit {
            selection-background-color: {{ACCENT}};
            selection-color: {{SELECTION_TEXT}};
        }
        QLineEdit, QTextEdit, QPlainTextEdit, QAbstractSpinBox, QComboBox {
            background: {{INPUT_SURFACE}};
            border: 1px solid {{INPUT_BORDER}};
            border-radius: {{SMALL_RADIUS}}px;
            padding: 5px 8px;
        }
        QLineEdit:focus, QTextEdit:focus, QPlainTextEdit:focus, QAbstractSpinBox:focus, QComboBox:focus {
            border: 1px solid {{ACCENT}};
        }
        QTreeView, QTableView, QTableWidget, QListWidget {
            background: {{TABLE_SURFACE}};
            alternate-background-color: {{TABLE_ALT_SURFACE}};
            border: 1px solid {{DIVIDER}};
            border-radius: {{SMALL_RADIUS}}px;
            gridline-color: {{DIVIDER}};
        }
        QTreeView, QTreeWidget {
            alternate-background-color: {{TABLE_ALT_SURFACE}};
            outline: 0;
        }
        QListWidget#PayloadShellHostList {
            padding: 6px;
        }
        QListWidget#HandleLabViewList {
            padding: 6px;
            background: {{CARD_SURFACE}};
        }
        QListWidget#HandleLabViewList::item {
            border: 1px solid transparent;
            border-radius: {{SMALL_RADIUS}}px;
            padding: 9px 12px;
            margin: 1px 0;
            font-weight: 500;
        }
        QListWidget#HandleLabViewList::item:hover {
            background: {{HOVER_SURFACE}};
            border: 1px solid {{BORDER}};
        }
        QListWidget#HandleLabViewList::item:selected {
            background: {{ACCENT}};
            color: {{SELECTION_TEXT}};
            border: 1px solid {{ACCENT}};
        }
        QListWidget#PayloadShellHostList::item {
            border: 1px solid transparent;
            border-radius: {{SMALL_RADIUS}}px;
            padding: 8px 10px;
            margin: 0;
        }
        QListWidget#PayloadShellHostList::item:hover {
            background: {{HOVER_SURFACE}};
            border: 1px solid {{BORDER}};
        }
        QListWidget#PayloadShellHostList::item:selected {
            background: {{ACCENT}};
            color: {{SELECTION_TEXT}};
            border: 1px solid {{ACCENT}};
        }
        QHeaderView::section {
            color: {{TEXT}};
            background: {{HEADER_SURFACE}};
            border: none;
            border-bottom: 1px solid {{DIVIDER}};
            padding: {{HEADER_PADDING}}px;
        }
        QMenu {
            color: {{TEXT}};
            background: {{POPUP_SURFACE}};
            border: 1px solid {{BORDER}};
            border-radius: 6px;
        }
        QMenu::item { padding: {{MENU_PADDING}}px 24px; }
        QMenu::item:selected { background: {{ACCENT}}; color: {{SELECTION_TEXT}}; }
        QMenu#ConsoleOutputMenu {
            padding: 4px;
            background: {{CONSOLE_MENU_SURFACE}};
        }
        QMenu#ConsoleOutputMenu::item {
            padding: {{MENU_PADDING}}px 12px {{MENU_PADDING}}px 16px;
            border-radius: 4px;
        }
        QMenu#ConsoleOutputMenu::icon {
            subcontrol-origin: padding;
            left: 7px;
        }
        QMenu#ConsoleOutputMenu::item:selected:enabled {
            background: {{HOVER_SURFACE}};
            color: {{TEXT}};
        }
        QMenu#ConsoleOutputMenu::item:disabled { color: {{MUTED_TEXT}}; }
        QPushButton {
            border-radius: {{SMALL_RADIUS}}px;
            border: 1px solid {{BORDER}};
            background: {{CARD_SURFACE}};
            padding: 6px 12px;
        }
        QPushButton:hover { background: {{HOVER_SURFACE}}; }
        QPushButton:pressed { background: {{PRESSED_SURFACE}}; }
        PrimaryPushButton {
            border-radius: {{SMALL_RADIUS}}px;
            border: 1px solid {{ACCENT}};
            background: {{ACCENT}};
            color: {{SELECTION_TEXT}};
            padding: 6px 12px;
        }
        PrimaryPushButton:hover { background: {{ACCENT_HOVER}}; border-color: {{ACCENT_HOVER}}; }
        PrimaryPushButton:pressed { background: {{ACCENT_PRESSED}}; border-color: {{ACCENT_PRESSED}}; }
        QAbstractScrollArea::corner { background: transparent; }
    )QSS";
  const std::pair<QString, QString> Tokens[]{
      {QStringLiteral("{{SIDEBAR_SURFACE}}"), CssColor(SidebarSurface)},
      {QStringLiteral("{{PAGE_BACKGROUND}}"), CssColor(PageBackground)},
      {QStringLiteral("{{CARD_SURFACE}}"), CssColor(CardSurface)},
      {QStringLiteral("{{BORDER}}"), CssColor(Border)},
      {QStringLiteral("{{CARD_RADIUS}}"), QString::number(CornerRadius)},
      {QStringLiteral("{{POPUP_SURFACE}}"), CssColor(PopupSurface)},
      {QStringLiteral("{{CONSOLE_MENU_SURFACE}}"), PopupSurface.name()},
      {QStringLiteral("{{SMALL_RADIUS}}"),
       QString::number(std::max(4, CornerRadius - 2))},
      {QStringLiteral("{{HOVER_SURFACE}}"), CssColor(HoverOverlay)},
      {QStringLiteral("{{PRESSED_SURFACE}}"), CssColor(PressedOverlay)},
      {QStringLiteral("{{TABLE_SURFACE}}"), CssColor(TableSurface)},
      {QStringLiteral("{{DIVIDER}}"), CssColor(Divider)},
      {QStringLiteral("{{SUCCESS_TINT}}"), CssColor(WithAlpha(Success, 34))},
      {QStringLiteral("{{WARNING_TINT}}"), CssColor(WithAlpha(Warning, 34))},
      {QStringLiteral("{{DANGER_TINT}}"), CssColor(WithAlpha(Danger, 34))},
      {QStringLiteral("{{MUTED_TEXT}}"), MutedText.name()},
      {QStringLiteral("{{TEXT}}"), CssColor(Text)},
      {QStringLiteral("{{SELECTION_TEXT}}"), SelectionText.name()},
      {QStringLiteral("{{INPUT_SURFACE}}"), CssColor(InputSurface)},
      {QStringLiteral("{{INPUT_BORDER}}"), CssColor(InputBorder)},
      {QStringLiteral("{{TABLE_ALT_SURFACE}}"),
       CssColor(BlendColors(TableSurface, SunkenSurface, 0.55))},
      {QStringLiteral("{{HEADER_SURFACE}}"), CssColor(SunkenSurface)},
  };
  for (const auto &[Token, Value] : Tokens)
    Style.replace(Token, Value);
  Style.replace(QStringLiteral("{{ACCENT}}"), CssColor(Accent));
  Style.replace(QStringLiteral("{{ACCENT_HOVER}}"), CssColor(AccentHover));
  Style.replace(QStringLiteral("{{ACCENT_PRESSED}}"), CssColor(AccentPressed));
  Style.replace(QStringLiteral("{{HEADER_PADDING}}"),
                QString::number(HeaderPadding));
  Style.replace(QStringLiteral("{{MENU_PADDING}}"),
                QString::number(MenuVerticalPadding));
  if (Shader || Material == 1) {
    Style += QStringLiteral(R"QSS(
        NavigationPanel, NavigationInterface, QWidget#Brand { background: transparent; }
        QFrame#ThemePreviewCard { background: %1; }
    )QSS").arg(CssColor(ElevatedSurface));
  } else if (Material == 3) {
    const QColor Rim = DarkMode ? QColor(232, 242, 255, 86)
                                : QColor(255, 255, 255, 176);
    const QColor ButtonTop = WithAlpha(BlendColors(ElevatedSurface, DarkMode ? QColor("#CFE2FF") : QColor(Qt::white), DarkMode ? 0.10 : 0.25),
                                       DarkMode ? 96 : 138);
    const QColor ButtonBottom = WithAlpha(SunkenSurface, DarkMode ? 68 : 82);
    const QColor AccentTop = BlendColors(Accent, QColor(Qt::white), 0.16);
    const QColor AccentRim = WithAlpha(QColor(Qt::white), DarkMode ? 118 : 168);
    const QColor ScrollHandle = DarkMode ? QColor(218, 232, 255, 58)
                                         : QColor(56, 74, 102, 54);
    const QColor ScrollHandleHover = DarkMode ? QColor(230, 240, 255, 108)
                                              : QColor(56, 74, 102, 98);
    Style += QStringLiteral(R"QSS(
        QWidget#Content, QWidget#InformationContent, QWidget#SettingsContent,
        QScrollArea#InformationScroll, QScrollArea#SettingsScroll,
        QFrame#Sidebar, QWidget#Brand, NavigationPanel, NavigationInterface {
            background: transparent;
            border: none;
        }
        QFrame#settingRow[LiquidGlassSurface="true"],
        QFrame#ThemePreviewCard[LiquidGlassSurface="true"] {
            background: transparent;
            border: none;
        }
        QPushButton, QToolButton, PushButton, ToolButton {
            background: qlineargradient(x1:0, y1:0, x2:0, y2:1,
                                        stop:0 %3, stop:1 %4);
            border: 1px solid %1;
            border-top-color: %2;
            border-radius: %5px;
        }
        QPushButton:hover, QToolButton:hover, PushButton:hover, ToolButton:hover {
            background: %6;
            border-color: %2;
        }
        QPushButton:pressed, QToolButton:pressed, PushButton:pressed, ToolButton:pressed {
            background: %7;
            border-color: %1;
        }
        QPushButton:disabled, QToolButton:disabled, PushButton:disabled, ToolButton:disabled {
            background: %4;
            color: %8;
        }
        PrimaryPushButton {
            background: qlineargradient(x1:0, y1:0, x2:0, y2:1,
                                        stop:0 %9, stop:1 {{ACCENT}});
            border: 1px solid {{ACCENT}};
            border-top-color: %10;
            color: {{SELECTION_TEXT}};
        }
        PrimaryPushButton:hover {
            background: {{ACCENT_HOVER}};
            border-color: {{ACCENT_HOVER}};
            border-top-color: %10;
        }
        PrimaryPushButton:pressed { background: {{ACCENT_PRESSED}};
                                    border-color: {{ACCENT_PRESSED}}; }
        QLineEdit, QTextEdit, QPlainTextEdit, QAbstractSpinBox, QComboBox {
            border-top-color: %2;
        }
        QScrollBar:vertical, QScrollBar:horizontal {
            background: transparent;
            margin: 2px;
        }
        QScrollBar::handle:vertical, QScrollBar::handle:horizontal {
            background: %11;
            border-radius: 4px;
            min-height: 28px;
            min-width: 28px;
        }
        QScrollBar::handle:vertical:hover, QScrollBar::handle:horizontal:hover {
            background: %12;
        }
        QScrollBar::add-line, QScrollBar::sub-line,
        QScrollBar::add-page, QScrollBar::sub-page {
            background: transparent;
            border: none;
        }
        QFrame#TitleBar { background: transparent; }
        QPushButton#TitleBarIcon, QPushButton#TitleBarMinimize,
        QPushButton#TitleBarMaximize, QPushButton#TitleBarClose {
            background: transparent;
            border: none;
            border-radius: 0;
        }
        QPushButton#TitleBarIcon:hover, QPushButton#TitleBarMinimize:hover,
        QPushButton#TitleBarMaximize:hover { background: %6; }
        QPushButton#TitleBarClose:hover { background: #C42B1C; }
        QPushButton#TitleBarClose:pressed { background: #A4261A; }
    )QSS").arg(CssColor(Border), CssColor(Rim), CssColor(ButtonTop),
                CssColor(ButtonBottom), QString::number(std::max(6, CornerRadius)),
                CssColor(HoverOverlay), CssColor(PressedOverlay), CssColor(MutedText))
           .arg(CssColor(AccentTop), CssColor(AccentRim),
                CssColor(ScrollHandle), CssColor(ScrollHandleHover));
    Style.replace(QStringLiteral("{{ACCENT}}"), CssColor(Accent));
    Style.replace(QStringLiteral("{{ACCENT_HOVER}}"), CssColor(AccentHover));
    Style.replace(QStringLiteral("{{ACCENT_PRESSED}}"), CssColor(AccentPressed));
    Style.replace(QStringLiteral("{{SELECTION_TEXT}}"), CssColor(SelectionText));
  }
  return Style;
}

// QFluent 的遮罩对话框也可能是嵌入父窗口的子控件，此时沿用父窗口的合成结果。
bool IsMaterialDialog(QWidget *Widget) {
  if (Widget->window()->objectName() == "AegisChatWindow")
    return false;
  return qobject_cast<QDialog *>(Widget) ||
         (Widget->isWindow() && Widget->parentWidget() &&
          (Widget->windowType() == Qt::Window || Widget->windowType() == Qt::Tool));
}

void ApplyDialogMaterial(QWidget *Dialog, int RequestedMaterial) {
  const bool Dark = ConfigurationValue("Theme", "DarkMode", KDefaultThemeDarkMode).toBool();
  auto *Mask = qobject_cast<MaskDialogBase *>(Dialog);
  if (Dialog->isWindow()) {
    ConfigureThemeBackdrop(Dialog);
    ApplyWindowBackdrop(Dialog, RequestedMaterial);
  } else {
    const QWidget *Owner = Dialog->window();
    Dialog->setProperty("ThemeBackdropEffectiveMaterial", Owner->property("ThemeBackdropEffectiveMaterial"));
    Dialog->setProperty("ThemeBackdropSupported", Owner->property("ThemeBackdropSupported"));
  }
  const int Material = Dialog->property("ThemeBackdropEffectiveMaterial").toInt();
  const ThemePalette Colors = CurrentThemePalette();
  Dialog->setProperty("LiquidGlassDarkMode", Dark);
  Dialog->setProperty("LiquidGlassBaseColor", Colors.PageBackground);
  Dialog->setProperty("LiquidGlassAccentColor", Colors.Accent);

  // 保留 QFileDialog / MessageBoxBase 自身的样式与调用方设置的局部规则。
  if (!Dialog->property("ThemeOriginalDialogStyle").isValid())
    Dialog->setProperty("ThemeOriginalDialogStyle", Dialog->styleSheet());
  const auto Source = StyleSheet::source(Dialog);
  QString Style = Source ? StyleSheet::styleSheet(Source)
                         : Dialog->property("ThemeOriginalDialogStyle").toString();
  Style += ApplicationStyleSheet(Material);
  if (Material != 0 || Mask || ConfiguredShaderStyle() != ThemeShaders::Style::Plain)
    Style += QStringLiteral("\nQDialog, QDialog[FluentSurface=\"true\"] { background: transparent; }");
  if (Mask) {
    // 遮罩透出父页面，表单与按钮区必须遮住其下方的行和文字。
    Style += QStringLiteral("\nQFrame#centerWidget { background: %1; border: 1px solid %2; "
                            "border-radius: 10px; } QFrame#buttonGroup { background: %3; "
                            "border-top: 1px solid %2; border-bottom-left-radius: 9px; "
                            "border-bottom-right-radius: 9px; }")
                 .arg(Colors.CardSurface.name(), CssColor(Colors.Divider), Colors.SunkenSurface.name());
  }
  if (Dialog->styleSheet() != Style)
    Dialog->setStyleSheet(Style);
  LiquidGlass::RefreshSurfaces(Dialog);
  Dialog->update();
}

void RefreshOpenDialogMaterials(int Material) {
  for (QWidget *Top : QApplication::topLevelWidgets()) {
    if (!Top->isVisible())
      continue;
    if (IsMaterialDialog(Top))
      ApplyDialogMaterial(Top, Material);
    for (auto *Mask : Top->findChildren<MaskDialogBase *>())
      if (!Mask->isWindow() && Mask->window() == Top && Mask->isVisible())
        ApplyDialogMaterial(Mask, Material);
  }
}

class DialogMaterialFilter final : public QObject {
public:
  using QObject::QObject;
protected:
  bool eventFilter(QObject *Object, QEvent *Event) override {
    const auto Type = Event->type();
    if (Type != QEvent::Create && Type != QEvent::Show && Type != QEvent::Paint)
      return false;
    auto *Widget = qobject_cast<QWidget *>(Object);
    if (!Widget)
      return false;
    if (Type == QEvent::Create) {
      // ZZKEEP0003330000ZZ 构造期间按窗口标志识别对话框，在第一个 HWND 创建前请求 alpha。
      if (Widget->windowType() == Qt::Dialog || Widget->windowType() == Qt::Sheet ||
          (Widget->parentWidget() &&
           (Widget->windowType() == Qt::Tool || Widget->windowType() == Qt::Window)))
        Widget->setAttribute(Qt::WA_TranslucentBackground);
    } else if (Type == QEvent::Show && IsMaterialDialog(Widget)) {
      ApplyDialogMaterial(Widget, std::clamp(ConfigurationValue("Theme", "BackgroundMaterial",
                              KDefaultThemeBackgroundMaterial).toInt(), 0, 3));
    } else if (Type == QEvent::Paint && Widget->isWindow() && IsMaterialDialog(Widget) &&
               (Widget->property("ThemeBackdropEffectiveMaterial").toInt() != 0 || ThemeBackdrop::For(Widget))) {
      QPainter Painter(Widget);
      Painter.setCompositionMode(QPainter::CompositionMode_Source);
      Painter.fillRect(Widget->rect(), WindowBackdropFill(Widget));
      if (auto *Backdrop = ThemeBackdrop::For(Widget))
        Backdrop->Paint(Painter);
      if (Widget->property("ThemeBackdropEffectiveMaterial").toInt() == 3) {
        Painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
        LiquidGlass::PaintBackdrop(Painter, Widget->rect(),
            Widget->property("LiquidGlassBaseColor").value<QColor>(),
            Widget->property("LiquidGlassAccentColor").value<QColor>(),
            Widget->property("LiquidGlassDarkMode").toBool());
      }
    }
    return false;
  }
};

void ApplyConfiguredApplicationFont() {
  if (!qApp)
    return;

  const int FontScale = std::clamp(
      ConfigurationValue("Theme", "FontScale", KDefaultThemeFontScale).toInt(),
      85, 125);
  const QString RequestedFamily =
      ConfigurationValue("Theme", "FontFamily", "").toString().trimmed();
  const QString Family = !RequestedFamily.isEmpty() &&
                                 QFontDatabase::hasFamily(RequestedFamily)
                             ? RequestedFamily
                             : QString();

  const QString BaselineFamily =
      qApp->property("AegisThemeBaselineFontFamily").toString();
  qreal BaselinePointSize =
      qApp->property("AegisThemeBaselineFontPointSize").toDouble();
  if (BaselineFamily.isEmpty() || BaselinePointSize <= 0) {
    const QFont Baseline = QFontDatabase::systemFont(QFontDatabase::GeneralFont);
    qApp->setProperty("AegisThemeBaselineFontFamily", Baseline.family());
    BaselinePointSize = Baseline.pointSizeF() > 0 ? Baseline.pointSizeF() : 9.0;
    qApp->setProperty("AegisThemeBaselineFontPointSize", BaselinePointSize);
  }

  QFont Font = qApp->font();
  Font.setFamily(Family.isEmpty() ? BaselineFamily : Family);
  Font.setPointSizeF(BaselinePointSize * FontScale / 100.0);
  if (qApp->font() != Font)
    qApp->setFont(Font);
  if (qApp->property("AegisThemeFontScale").toInt() != FontScale)
    qApp->setProperty("AegisThemeFontScale", FontScale);
}

void ApplyConfiguredAppearance(QWidget *Window) {
  static QPointer<DialogMaterialFilter> MaterialFilter;
  if (!MaterialFilter) {
    MaterialFilter = new DialogMaterialFilter(qApp);
    qApp->installEventFilter(MaterialFilter);
  }
  // 按配置落地全局外观：明暗模式、强调色、字号缩放，
  // 并对指定窗口应用背景材质与调色板。
  const bool DarkMode =
      ConfigurationValue("Theme", "DarkMode", KDefaultThemeDarkMode).toBool();
  const ThemePalette PaletteColors = CurrentThemePalette();
  const int RequestedMaterial = ConfiguredShaderStyle() != ThemeShaders::Style::Plain ? 0 :
      std::clamp(ConfigurationValue("Theme", "BackgroundMaterial",
                                    KDefaultThemeBackgroundMaterial)
                     .toInt(),
                 0, 3);
  const QColor GlassGlint = DarkMode ? QColor("#A9C9FF") : QColor(Qt::white);
  qApp->setProperty("ThemeGlassTint", WithAlpha(BlendColors(PaletteColors.CardSurface,
                                 GlassGlint, 0.04), DarkMode ? 42 : 48));
  qApp->setProperty("ThemeGlassAccent", PaletteColors.Accent);
  qApp->setProperty("ThemeGlassRadius", std::clamp(ConfigurationValue("Theme", "CornerRadius",
                                  KDefaultThemeCornerRadius).toInt(), 0, 12));
  const QColor ControlRim = DarkMode ? QColor(218, 231, 250, 38) : QColor(255, 255, 255, 88);
  const QColor ControlTopRim = DarkMode ? QColor(235, 244, 255, 92) : QColor(255, 255, 255, 176);
  qApp->setProperty("AegisGlassControlPalette", QVariantMap{
      {"text", PaletteColors.Text}, {"muted", PaletteColors.MutedText},
      {"border", ControlRim}, {"topRim", ControlTopRim}, {"accent", PaletteColors.Accent},
      {"input", WithAlpha(PaletteColors.InputSurface, DarkMode ? 40 : 72)},
      {"hover", WithAlpha(BlendColors(PaletteColors.InputSurface, PaletteColors.AccentHover, .10), DarkMode ? 72 : 104)},
      {"focus", WithAlpha(PaletteColors.InputSurface, DarkMode ? 106 : 132)},
      {"table", WithAlpha(PaletteColors.TableSurface, DarkMode ? 32 : 72)},
      {"header", WithAlpha(PaletteColors.SunkenSurface, DarkMode ? 100 : 112)},
      {"popup", WithAlpha(PaletteColors.PopupSurface, DarkMode ? 226 : 238)},
      {"selection", WithAlpha(PaletteColors.Accent, DarkMode ? 84 : 62)},
      {"pressed", WithAlpha(BlendColors(PaletteColors.InputSurface, PaletteColors.AccentPressed, .16), DarkMode ? 112 : 136)}
  });
  Theme::setThemeMode(DarkMode ? Fluent::ThemeMode::DARK
                               : Fluent::ThemeMode::LIGHT);
  Theme::setThemeColor(PaletteColors.Accent);
  ApplyConfiguredApplicationFont();
  const int FontScale = std::clamp(
      ConfigurationValue("Theme", "FontScale", KDefaultThemeFontScale).toInt(),
      85, 125);
  if (Window) {
    ConfigureThemeBackdrop(Window);
    if (ThemeBackdrop::For(Window) && Window->property("ThemeBackdropEffectiveMaterial").toInt() != 0)
      ApplyWindowBackdrop(Window, RequestedMaterial);
    Window->setProperty("LiquidGlassBaseColor", PaletteColors.PageBackground);
    Window->setProperty("LiquidGlassAccentColor", PaletteColors.Accent);
    QPalette Palette = Window->palette();
    Palette.setColor(QPalette::Window, PaletteColors.PageBackground);
    Palette.setColor(QPalette::WindowText, PaletteColors.Text);
    Palette.setColor(QPalette::Text, PaletteColors.Text);
    Palette.setColor(QPalette::ButtonText, PaletteColors.Text);
    Palette.setColor(QPalette::PlaceholderText, PaletteColors.MutedText);
    Palette.setColor(QPalette::Base, PaletteColors.InputSurface);
    Palette.setColor(QPalette::Button, PaletteColors.CardSurface);
    Palette.setColor(QPalette::Highlight, PaletteColors.Accent);
    Palette.setColor(QPalette::HighlightedText, PaletteColors.SelectionText);
    if (qApp->palette() != Palette)
      qApp->setPalette(Palette);
    if (Window->palette() != Palette)
      Window->setPalette(Palette);
    const bool IsDialog = IsMaterialDialog(Window);
    if (!IsDialog) {
      const bool KnownMaterial = Window->property("ThemeBackdropRequest").isValid() &&
          Window->property("ThemeBackdropRequest").toInt() == RequestedMaterial;
      ApplyWorkspaceStyle(Window, KnownMaterial
          ? Window->property("ThemeBackdropEffectiveMaterial").toInt()
          : (RequestedMaterial == 3 ? 3 : 0));
    }
    Window->setProperty("LiquidGlassDarkMode", DarkMode);
    LiquidGlass::RefreshSurfaces(Window);
    if (QWidget *Body = Window->findChild<QWidget *>("WindowBody")) {
      if (QLayout *Layout = Body->layout()) {
        const bool Inset = RequestedMaterial == 3 || ConfiguredShaderStyle() != ThemeShaders::Style::Plain;
        Layout->setContentsMargins(Inset ? 12 : 0, Inset ? 8 : 0, Inset ? 12 : 0, Inset ? 12 : 0);
        Layout->setSpacing(Inset ? 12 : 0);
      }
    }
    for (FluentLabelBase *Label : Window->findChildren<FluentLabelBase *>()) {
      const QString Role = Label->property("TextRole").toString();
      const QColor Color = Role == "Primary" ? PaletteColors.Text :
          Role == "Muted" ? PaletteColors.MutedText :
          Role == "Accent" ? PaletteColors.Accent : QColor();
      if (Color.isValid() && Label->property("ThemeAppliedTextColor").value<QColor>() != Color) {
        Label->setTextColor(Color, Color);
        Label->setProperty("ThemeAppliedTextColor", Color);
      }
      const int BasePixelSize = Label->property("ThemeBasePixelSize").toInt();
      if (BasePixelSize > 0) {
        QFont Font = Label->font();
        const int Pixels = std::max(8, qRound(BasePixelSize * FontScale / 100.0));
        if (Font.pixelSize() != Pixels) {
          Font.setPixelSize(Pixels);
          Label->setFont(Font);
        }
      }
    }
    Window->setWindowOpacity(
        std::clamp(ConfigurationValue("Application", "Opacity", 1.0).toDouble(),
                   0.35, 1.0));
    if (!IsDialog)
      ScheduleAppearanceFinalize(Window, RequestedMaterial);
  }
}

void QueueThemeApply(QWidget *Window, bool SaveChanges, bool UpdateWindow) {
  if (!Window)
    return;

  Window->setProperty("ThemeApplyNeedsSave",
                      Window->property("ThemeApplyNeedsSave").toBool() ||
                          SaveChanges);
  Window->setProperty("ThemeApplyNeedsUpdate",
                      Window->property("ThemeApplyNeedsUpdate").toBool() ||
                          UpdateWindow);
  if (Window->property("ThemeApplyQueued").toBool())
    return;

  Window->setProperty("ThemeApplyQueued", true);
  QPointer<QWidget> Guard(Window);
  QTimer::singleShot(0, Window, [Guard] {
    if (!Guard)
      return;
    const bool Save = Guard->property("ThemeApplyNeedsSave").toBool();
    const bool Update = Guard->property("ThemeApplyNeedsUpdate").toBool();
    Guard->setProperty("ThemeApplyQueued", false);
    Guard->setProperty("ThemeApplyNeedsSave", false);
    Guard->setProperty("ThemeApplyNeedsUpdate", false);
    if (Save)
      SaveConfiguration();
    ApplyConfiguredAppearance(Guard);
    if (Update)
      Guard->update();
  });
}

std::vector<ModuleEntry> DllModules;
std::vector<ModuleEntry> DriverModules;
QPointer<PlainTextEdit> ConsoleOutputWidget;
QPointer<PlainTextEdit> ModuleOutputWidget;
QPointer<QProcess> ActiveConsoleProcess;
std::mutex OutputMutex;

QString ResolveRuntimePath(const QString &Path) {
  const QFileInfo Info(Path);
  return QDir::cleanPath(Info.isAbsolute()
                             ? Info.absoluteFilePath()
                             : QDir(AegisRuntimeDirPath())
                                   .absoluteFilePath(Path));
}

QString Utf8Text(const std::string &Text) {
  return QString::fromUtf8(Text.data(), static_cast<qsizetype>(Text.size()));
}

std::string Utf8Bytes(const QString &Text) {
  const QByteArray Bytes = Text.toUtf8();
  return std::string(Bytes.constData(), static_cast<size_t>(Bytes.size()));
}

QString TranslationPath(const QString &FileName) {
  const QString InstalledPath =
      AegisRuntimeDirPath() + "/Data/" + FileName;
  if (QFileInfo::exists(InstalledPath))
    return InstalledPath;
  return QDir(AegisRuntimeDirPath())
      .absoluteFilePath("../Data/" + FileName);
}

void LoadLanguageResources() {
  LanguageResources.clear();
  for (const QString &Language : QStringList{"en_US", "zh_CN"}) {
    QJsonObject Translations;
    // 内嵌默认值始终可用；外部文件可逐项覆盖。
    for (const QString &Path : QStringList{":/translations/" + Language + ".json",
                                          TranslationPath(Language + ".json")}) {
      QFile File(Path);
      if (!File.exists()) continue;
      if (!File.open(QIODevice::ReadOnly)) {
        AppendConsoleOutput("[!] Language: Failed to open " + Path + ": " + File.errorString() + "\n");
        continue;
      }
      QJsonParseError Error;
      const QJsonDocument Document = QJsonDocument::fromJson(File.readAll(), &Error);
      if (!Document.isObject() || !Document.object().value("translations").isObject()) {
        AppendConsoleOutput(QString("[!] Language: Invalid JSON in %1: %2\n").arg(Path, Error.errorString()));
        continue;
      }
      const auto Overrides = Document.object().value("translations").toObject();
      for (auto Entry = Overrides.begin(); Entry != Overrides.end(); ++Entry)
        if (Entry.value().isString()) Translations.insert(Entry.key(), Entry.value());
    }
    if (!Translations.isEmpty()) LanguageResources.insert(Language, Translations);
  }
}

using AegisNT::TranslateText;
using AegisNT::CanonicalComboText;
using AegisNT::TranslateObjectTree;
using AegisNT::ScheduleLanguageRefresh;
using AegisNT::ApplyApplicationLanguage;
using AegisNT::RuntimeLanguageFilter;
RuntimeLanguageFilter *LanguageFilter = nullptr;

QString DecodeMultiByteText(UINT CodePage, DWORD Flags,
                            const QByteArray &Bytes) {
  if (Bytes.isEmpty())
    return {};
  const int WideLength = MultiByteToWideChar(CodePage, Flags, Bytes.constData(),
                                             Bytes.size(), nullptr, 0);
  if (WideLength <= 0)
    return {};
  std::wstring Wide(static_cast<size_t>(WideLength), L'\0');
  if (MultiByteToWideChar(CodePage, Flags, Bytes.constData(), Bytes.size(),
                          Wide.data(), WideLength) <= 0)
    return {};
  return QString::fromWCharArray(Wide.data(), WideLength);
}

QString DecodeConsoleProcessOutput(const QByteArray &Bytes) {
  if (Bytes.isEmpty())
    return {};

  if (Bytes.size() >= 2) {
    const uchar B0 = static_cast<uchar>(Bytes[0]);
    const uchar B1 = static_cast<uchar>(Bytes[1]);
    if ((B0 == 0xFF && B1 == 0xFE) || (B0 == 0xFE && B1 == 0xFF))
      return QString::fromUtf16(
          reinterpret_cast<const char16_t *>(Bytes.constData() + 2),
          (Bytes.size() - 2) / 2);
  }

  int ZeroCount = 0;
  for (char Byte : Bytes)
    ZeroCount += (Byte == '\0');
  if (ZeroCount >= Bytes.size() / 4)
    return QString::fromUtf16(
        reinterpret_cast<const char16_t *>(Bytes.constData()),
        Bytes.size() / 2);

  if (const QString Utf8 =
          DecodeMultiByteText(CP_UTF8, MB_ERR_INVALID_CHARS, Bytes);
      !Utf8.isEmpty())
    return Utf8;
  if (const QString Oem = DecodeMultiByteText(CP_OEMCP, 0, Bytes);
      !Oem.isEmpty())
    return Oem;
  if (const QString Ansi = DecodeMultiByteText(CP_ACP, 0, Bytes);
      !Ansi.isEmpty())
    return Ansi;
  return QString::fromLatin1(Bytes);
}

// 返回 Bytes 末尾因管道切块而被打断的 UTF-8 序列字节数（0..3）。
// 仅当最后一段是"以合法首字节开头、续字节不足"时才视为需要跨块携带，
// 避免把 GBK/其他编码的尾字节误吞进跨块暂存区导致输出滞留。
int IncompleteUtf8TailLength(const QByteArray &Bytes) {
  const int Size = Bytes.size();
  if (Size == 0)
    return 0;
  int Continuations = 0;
  int Index = Size - 1;
  while (Index >= 0 &&
         ((static_cast<uchar>(Bytes[Index]) & 0xC0) == 0x80)) {
    ++Continuations;
    --Index;
  }
  if (Index < 0)
    return Continuations > 3 ? 3 : Continuations;
  const uchar Lead = static_cast<uchar>(Bytes[Index]);
  int Expected = 0;
  if ((Lead & 0xE0) == 0xC0)
    Expected = 2;
  else if ((Lead & 0xF0) == 0xE0)
    Expected = 3;
  else if ((Lead & 0xF8) == 0xF0)
    Expected = 4;
  else
    return 0;
  const int Missing = Expected - 1 - Continuations;
  if (Missing <= 0)
    return 0;
  const int Carry = Continuations + 1;
  return Carry > 3 ? 3 : Carry;
}

// 跨块增量解码 stdout 捕获流。生产者统一输出 UTF-8 后，多字节字符可能被
// 4096 字节切块从中间打断：本函数把未完成的尾序列暂存 Carry，与下一块拼接
// 后再解码；同时剥掉文本模式的 CR 与可能出现的 ZZKEEP0003340000ZZ BOM。
// 非 ZZKEEP0003350000ZZ 数据（如历史遗留的 GBK 窄输出）仍回退到 ZZKEEP0003350001ZZ。
QString DecodeConsoleChunk(QByteArray &Carry, QByteArray Bytes) {
  if (!Bytes.isEmpty()) {
    QByteArray Cleaned(Bytes.size(), Qt::Uninitialized);
    int Count = 0;
    for (const char ChunkByte : Bytes) {
      if (ChunkByte != '\r')
        Cleaned[Count++] = ChunkByte;
    }
    Cleaned.truncate(Count);
    if (Cleaned.startsWith("\xEF\xBB\xBF"))
      Cleaned.remove(0, 3);
    if (!Cleaned.isEmpty())
      Bytes = std::move(Cleaned);
    else
      Bytes.clear();
  }

  QByteArray Combined = Carry + Bytes;
  if (Combined.isEmpty())
    return {};

  if (const QString Utf8 =
          DecodeMultiByteText(CP_UTF8, MB_ERR_INVALID_CHARS, Combined);
      !Utf8.isEmpty()) {
    Carry.clear();
    return Utf8;
  }

  const int Tail = IncompleteUtf8TailLength(Combined);
  const int HeadLength = Combined.size() - Tail;
  if (Tail > 0 && HeadLength > 0) {
    if (const QString Utf8 = DecodeMultiByteText(
            CP_UTF8, MB_ERR_INVALID_CHARS, Combined.left(HeadLength));
        !Utf8.isEmpty()) {
      Carry = Combined.right(Tail);
      return Utf8;
    }
  }

  Carry.clear();
  return DecodeConsoleProcessOutput(Combined);
}
