#include "Source/UI/Common/RuntimeLanguage.h"
#include "Source/UI/Common/Widgets/FluentTabs.h"
#include "Source/UI/Common/Widgets/LiquidGlassFrame.h"
#include "Source/UI/Common/Widgets/SettingsSearch.h"
#include <QApplication>
#include <QFluent/ComboBox.h>
#include <QFluent/SwitchButton.h>
#include <QLabel>
#include <QScrollArea>
#include <QScrollBar>
#include <QVBoxLayout>

using namespace AegisNT;

int main(int Argc, char **Argv) {
  QApplication App(Argc, Argv);
  ApplicationContext().LanguageResources = {
      {"en_US", {}},
      {"zh_CN", {{"Settings", "设置"}, {"Search settings", "搜索设置项"},
                 {"No matching settings", "未找到匹配的设置项"},
                 {"Language", "语言"}, {"Display language", "显示语言"},
                 {"Theme", "主题"}, {"Dark mode", "深色模式"},
                 {"Liquid glass", "液态玻璃"}, {"Window opacity", "窗口透明度"}}}};
  RuntimeLanguageFilter Filter;
  App.installEventFilter(&Filter);
  FluentMaterial::Install(App);

  QWidget Window;
  Window.setWindowTitle("AegisNT | Standard UI");
  Window.resize(680, 540);
  auto *Root = new QVBoxLayout(&Window);
  Root->setContentsMargins(24, 20, 24, 20);
  Root->setSpacing(12);
  auto *Title = new QLabel("Settings");
  Title->setObjectName("Title");
  Root->addWidget(Title);
  auto *Empty = new QLabel("No matching settings");
  Empty->setAlignment(Qt::AlignCenter);
  auto *Search = new SettingsSearch(Empty);
  Root->addWidget(Search);
  Root->addWidget(Empty);
  auto *Scroll = new QScrollArea;
  Scroll->setWidgetResizable(true);
  Scroll->setFrameShape(QFrame::NoFrame);
  Scroll->viewport()->setAutoFillBackground(false);
  auto *Content = new QWidget;
  auto *Rows = new QVBoxLayout(Content);
  Rows->setContentsMargins(0, 0, 0, 0);
  Rows->setSpacing(10);
  Scroll->setWidget(Content);
  Content->setAutoFillBackground(false);
  Root->addWidget(Scroll, 1);
  QObject::connect(Search, &QLineEdit::textChanged, Scroll, [Scroll] {
    Scroll->verticalScrollBar()->setValue(0);
  });
  const auto Section = [Rows, Search](const QString &Text) {
    auto *Heading = new QLabel(Text);
    Heading->setObjectName("GroupTitle");
    Rows->addWidget(Heading);
    Search->AddSection(Heading, Text);
  };
  const auto Row = [Rows, Search](const QString &Text, QWidget *Control) {
    auto *Card = new LiquidGlassFrame;
    Card->setObjectName("Setting");
    auto *Line = new QHBoxLayout(Card);
    Line->setContentsMargins(16, 12, 16, 12);
    Line->addWidget(new QLabel(Text), 1);
    Control->setAccessibleName(Text);
    Line->addWidget(Control);
    Rows->addWidget(Card);
    Search->AddRow(Card, Text);
    return Card;
  };
  Section("Language");
  auto *Language = new ComboBox;
  Language->addItems({"English", "简体中文"});
  Language->setMinimumWidth(144);
  Language->setCurrentIndex(1);
  auto *LanguageRow = Row("Display language", Language);
  QObject::connect(Language, &ComboBox::currentIndexChanged, &Window, [](int Index) {
    ApplyWorkspaceLanguage(Index == 1 ? "zh_CN" : "en_US");
  });
  Section("Theme");
  auto *Dark = new SwitchButton;
  auto *DarkRow = Row("Dark mode", Dark);
  auto *Glass = new SwitchButton;
  auto *GlassRow = Row("Liquid glass", Glass);
  auto *Opacity = new QSlider(Qt::Horizontal);
  Opacity->setRange(60, 100);
  Opacity->setValue(100);
  Opacity->setMinimumWidth(144);
  Row("Window opacity", Opacity);
  QObject::connect(Opacity, &QSlider::valueChanged, &Window, [&Window](int Value) {
    Window.setWindowOpacity(Value / 100.0);
  });
  Rows->addStretch();
  const auto UpdateTheme = [&Window, Dark, Glass] {
    const bool Night = Dark->isChecked();
    const int Material = Glass->isChecked() ? 3 : 0;
    Theme::setThemeMode(Night ? Fluent::ThemeMode::DARK : Fluent::ThemeMode::LIGHT);
    Window.setProperty("ThemeBackdropEffectiveMaterial", Material);
    Window.setProperty("LiquidGlassDarkMode", Night);
    const auto Style = QStringLiteral(
        "QWidget#Standard { background:%1; } QLabel { color:%2; }"
        "#Title { font-size:22px; font-weight:600; } #GroupTitle { font-weight:600; }"
        "#Setting { background:%3; border-radius:8px; } QScrollArea { background:transparent; }")
        .arg(Night ? "#202124" : "#f3f5f7", Night ? "#f1f2f4" : "#16181b",
             Material ? "transparent" : Night ? "#303236" : "white");
    FluentMaterial::ApplyWindowStyle(&Window, Style, Material);
    LiquidGlass::RefreshSurfaces(&Window);
  };
  Window.setObjectName("Standard");
  QObject::connect(Dark, &SwitchButton::checkedChanged, &Window, UpdateTheme);
  QObject::connect(Glass, &SwitchButton::checkedChanged, &Window, UpdateTheme);
  UpdateTheme();
  ApplyApplicationLanguage("zh_CN");
  Window.show();
  if (!App.arguments().contains("--test"))
    return App.exec();

  App.processEvents();
  Search->setText("  主题   DARK ");
  if (!DarkRow->isVisible() || LanguageRow->isVisible() || GlassRow->isVisible()) return 1;
  Search->clear();
  Language->setCurrentIndex(0);
  if (Search->placeholderText() != "Search settings" || Title->text() != "Settings") return 2;
  Search->setText("显示语言");
  if (!LanguageRow->isVisible() || DarkRow->isVisible()) return 3;
  Search->setText("no-such-setting");
  if (!Empty->isVisible()) return 4;
  Search->clear();
  Dark->setChecked(true);
  Glass->setChecked(true);
  App.processEvents();
  if (!Theme::isDark() || !FluentMaterial::IsGlass(GlassRow) || Empty->isVisible()) return 5;
  return 0;
}
