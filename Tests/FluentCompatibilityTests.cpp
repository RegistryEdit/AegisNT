#include "../Source/UI/Common/Widgets/FluentCompatibility.h"
#include "../Source/UI/Common/Widgets/FluentTitleBar.h"
#include <QDir>
#include <QTemporaryDir>
#include <QFileSystemModel>
#include <QComboBox>
#include <QFluent/ComboBox.h>
#include <QFile>
#include <QFontDatabase>
#include <QTest>
#include <QTimer>
#include <cstdio>
#include <cstdlib>

using namespace AegisNT;
static int Checks = 0;
static void Check(bool Passed, const char *Message) {
  ++Checks;
  if (!Passed) {
    std::fprintf(stderr, "FAIL: %s\n", Message);
    std::exit(1);
  }
}

int main(int argc, char **argv) {
  qputenv("QT_QPA_PLATFORM", "offscreen");
  QApplication App(argc, argv);
  const int FontId = QFontDatabase::addApplicationFont("C:/Windows/Fonts/segoeui.ttf");
  Check(FontId >= 0, "load UI font for offscreen screenshots");
  App.setFont(QFont("Segoe UI", 10));
  App.setQuitOnLastWindowClosed(false);
  InstallFluentCompatibility(App);
  const QString Out = argc > 1 ? QString::fromLocal8Bit(argv[1]) : QDir::currentPath();
  QDir().mkpath(Out);
  for (const auto Mode : {Fluent::ThemeMode::LIGHT, Fluent::ThemeMode::DARK}) {
    Theme::setThemeMode(Mode);
    const QString Suffix = Theme::isDark() ? "dark" : "light";
    QWidget Host;
    QPalette Palette = Host.palette();
    Palette.setColor(QPalette::Window, Theme::isDark() ? QColor("#202020") : QColor("#f9f9f9"));
    Palette.setColor(QPalette::WindowText, Theme::isDark() ? Qt::white : Qt::black);
    Palette.setColor(QPalette::Text, Theme::isDark() ? Qt::white : Qt::black);
    Palette.setColor(QPalette::Base, Theme::isDark() ? QColor("#2b2b2b") : Qt::white);
    Palette.setColor(QPalette::Button, Theme::isDark() ? QColor("#2b2b2b") : Qt::white);
    Palette.setColor(QPalette::ButtonText, Theme::isDark() ? Qt::white : Qt::black);
    App.setPalette(Palette);
    Host.setPalette(Palette);
    Host.resize(640, 420);
    auto *Layout = new QVBoxLayout(&Host);
    Layout->addWidget(new SubtitleLabel("AegisNT controls"));
    auto *TitleBar = new QWidget;
    TitleBar->setFixedHeight(36);
    auto *TitleLayout = new QHBoxLayout(TitleBar);
    TitleLayout->setContentsMargins(0, 0, 0, 0);
    TitleLayout->setSpacing(0);
    auto *Icon = MakeTitleBarButton("TitleBarIcon", "System menu", 36, TitleBar);
    QPixmap TestIcon(16, 16);
    TestIcon.fill(QColor("#ff00ff"));
    Icon->setIcon(QIcon(TestIcon));
    TitleLayout->addWidget(Icon);
    TitleLayout->addWidget(new BodyLabel("AegisNT", TitleBar));
    TitleLayout->addStretch();
    for (auto Type : {QStyle::SP_TitleBarMinButton, QStyle::SP_TitleBarMaxButton,
                      QStyle::SP_TitleBarCloseButton}) {
      auto *Button = MakeTitleBarButton("TitleBarControl", "Window control", 36, TitleBar);
      Button->setSystemIcon(Type);
      TitleLayout->addWidget(Button);
    }
    Layout->insertWidget(0, TitleBar);
    auto *Tree = new FluentTreeWidget;
    Tree->setHeaderLabels({"Object", "Status"});
    auto *Root = new QTreeWidgetItem(Tree, {"Process", "Ready"});
    new QTreeWidgetItem(Root, {"Thread", "Running"});
    Tree->expandAll();
    Tree->setCurrentItem(Root);
    Layout->addWidget(Tree);
    auto *Shortcut = new FluentKeySequenceEdit;
    Shortcut->setKeySequence(QKeySequence("Ctrl+Shift+A"));
    Layout->addWidget(Shortcut);
    Host.show();
    QTest::qWait(30);
    Check(StyleSheet::isRegistered(Tree), "tree registered with QFluent");
    Check(Tree->property("FluentCompatibilityScrollBars").toBool(), "tree uses Fluent scroll bars");
    Check(Shortcut->keySequence() == QKeySequence("Ctrl+Shift+A"), "shortcut preserved");
    const QImage RenderedIcon = Icon->grab().toImage();
    int Left = 40, Right = -1;
    for (int Y = 0; Y < RenderedIcon.height(); ++Y)
      for (int X = 0; X < RenderedIcon.width(); ++X) {
        const QColor Color = RenderedIcon.pixelColor(X, Y);
        if (Color.red() > 240 && Color.blue() > 240 && Color.green() < 20) {
          Left = qMin(Left, X);
          Right = qMax(Right, X);
        }
      }
    Check(Left == 12 && Right == 27, "title icon centered without clipping");
    Check(Icon->text().isEmpty() && Icon->size() == QSize(40, 36), "stable icon-only title button");
    Theme::setThemeColor(QColor("#008080"));
    Check(!Tree->styleSheet().isEmpty(), "accent change retains styling");
    Check(Host.grab().save(Out + "/controls-" + Suffix + ".png"), "controls screenshot");

    bool Ok = false;
    QTimer::singleShot(20, [&] {
      auto *Dialog = qobject_cast<QDialog *>(App.activeModalWidget());
      Check(Dialog != nullptr, "input dialog modal");
      auto *Edit = Dialog->findChild<LineEdit *>();
      Check(Edit && Edit->echoMode() == QLineEdit::Password, "Fluent password input");
      Check(Edit->text() == "initial", "initial text preserved");
      Edit->setText("accepted");
      Check(Dialog->findChild<PrimaryPushButton *>() != nullptr, "Fluent accept button");
      Check(Dialog->grab().save(Out + "/input-" + Suffix + ".png"), "input screenshot");
      QTest::keyClick(Edit, Qt::Key_Return);
    });
    Check(FluentInputDialog::getText(&Host, "Password", "Enter value:",
          QLineEdit::Password, "initial", &Ok) == "accepted" && Ok, "input accepted on Enter");
    QTimer::singleShot(20, [&] {
      auto *Dialog = qobject_cast<QDialog *>(App.activeModalWidget());
      QTest::keyClick(Dialog, Qt::Key_Escape);
    });
    Check(FluentInputDialog::getText(&Host, "Cancel", "Value:",
          QLineEdit::Normal, "initial", &Ok).isEmpty() && !Ok, "Escape cancels input");
    QTimer::singleShot(20, [&] {
      auto *Dialog = qobject_cast<QDialog *>(App.activeModalWidget());
      auto *Edit = Dialog->findChild<PlainTextEdit *>();
      Check(Edit != nullptr, "Fluent multiline editor");
      Edit->setPlainText("first\nsecond");
      Dialog->accept();
    });
    Check(FluentInputDialog::getMultiLineText(&Host, "Multiline", "Bytes:", {}, &Ok)
          == "first\nsecond" && Ok, "multiline text preserved");

    QTemporaryDir Temp;
    QFile File(Temp.filePath("test.json"));
    Check(File.open(QIODevice::WriteOnly), "create test file");
    File.write("{}");
    File.close();
    FluentFileDialog Files(&Host, "Open file", Temp.path(), "JSON (*.json);;All files (*)");
    Files.setFileMode(QFileDialog::ExistingFile);
    Files.selectFile(File.fileName());
    Files.show();
    QTest::qWait(60);
    Check(Files.findChildren<QComboBox *>().isEmpty() && Files.findChild<ComboBox *>(),
          "filter uses the Fluent combo");
    Check(Files.nameFilters().size() == 2, "file filters preserved");
    Check(Files.selectedFiles().contains(File.fileName()), "selected file preserved");
    Check(Files.grab().save(Out + "/files-" + Suffix + ".png"), "file dialog screenshot");
    Check(Files.findChild<QFileSystemModel *>() && Files.findChild<QTreeView *>()->model() ==
          Files.findChild<QFileSystemModel *>(), "file tree uses live filesystem model");
    Check(Files.findChild<PrimaryPushButton *>() && Files.findChild<LineEdit *>(),
          "Fluent file actions and inputs");
    const auto Tools = Files.findChildren<TransparentToolButton *>("", Qt::FindDirectChildrenOnly);
    Check(Tools.size() == 5, "five Fluent toolbar actions");
    for (auto *Tool : Tools) {
      const QImage Icon = Tool->grab().toImage();
      const QColor Background = Icon.pixelColor(Icon.width() / 4, Icon.height() / 4);
      int Ink = 0;
      for (int Y = Icon.height() / 4; Y < Icon.height() * 3 / 4; ++Y)
        for (int X = Icon.width() / 4; X < Icon.width() * 3 / 4; ++X) {
          const QColor Pixel = Icon.pixelColor(X, Y);
          if (std::abs(qGray(Pixel.rgb()) - qGray(Background.rgb())) > 18 ||
              std::abs(Pixel.alpha() - Background.alpha()) > 24)
            ++Ink;
        }
      Check(Ink > 6 && !Tool->accessibleName().isEmpty(), "toolbar glyph is painted and named");
    }
    Check(QDir(Temp.path()).mkdir("sub"), "create navigation target");
    QFile Other(Temp.filePath("notes.txt"));
    Check(Other.open(QIODevice::WriteOnly), "create second file type");
    Other.close();
    auto *Model = Files.findChild<QFileSystemModel *>();
    auto Listed = [&](const QString &FileName) {
      const QModelIndex Root = Model->index(Temp.path());
      for (int I = 0; I < Model->rowCount(Root); ++I)
        if (Model->fileName(Model->index(I, 0, Root)) == FileName)
          return true;
      return false;
    };
    Files.findChild<ComboBox *>()->setCurrentIndex(1);
    Check(QTest::qWaitFor([&] { return Listed("notes.txt"); }), "All files exposes other file types");
    Files.findChild<ComboBox *>()->setCurrentIndex(0);
    Check(QTest::qWaitFor([&] { return !Listed("notes.txt") && Listed("test.json"); }),
          "JSON filter changes the actual file listing");
    auto *Location = Files.findChildren<LineEdit *>().front();
    Location->setText(Temp.filePath("sub"));
    QTest::keyClick(Location, Qt::Key_Return);
    Check(Files.isVisible() && Files.findChild<QFileSystemModel *>()->rootPath() == Temp.filePath("sub"),
          "Enter in location navigates without accepting");
    Tools.front()->click();
    Check(Files.findChild<QFileSystemModel *>()->rootPath() == Temp.path(), "Back restores directory");
    Tools.at(1)->click();
    Check(Model->rootPath() == Temp.filePath("sub"), "Forward revisits the folder");
    Tools.at(2)->click();
    Check(Model->rootPath() == Temp.path(), "Up opens parent");
    QTimer::singleShot(30, [&] {
      auto *Input = App.activeModalWidget()->findChild<LineEdit *>();
      Input->setText("new folder");
      QTest::keyClick(Input, Qt::Key_Return);
    });
    Tools.at(3)->click();
    Check(QDir(Temp.filePath("new folder")).exists() && Model->rootPath() == Temp.filePath("new folder"),
          "New folder creates and opens the requested directory");
    Tools.at(4)->click();
    Check(Files.findChild<QTreeView *>()->isColumnHidden(1), "view toggle switches to names only");
    Files.selectFile(File.fileName());
    Files.accept();
    Check(Files.result() == QDialog::Accepted && Files.selectedFiles().first() == File.fileName(), "file accepted");
    QTimer::singleShot(50, [&] {
      auto *Picker = App.activeModalWidget();
      Check(Picker && !Picker->findChild<ComboBox *>()->isVisible(), "directory hides file filters");
      Picker->findChild<PrimaryPushButton *>()->click();
    });
    Check(FluentFileDialog::getExistingDirectory(&Host, "Choose", Temp.path()) == Temp.path(),
          "choose current directory");
    QString SelectedFilter = "All files (*)";
    QTimer::singleShot(50, [&] { App.activeModalWidget()->findChild<PrimaryPushButton *>()->click(); });
    Check(FluentFileDialog::getSaveFileName(&Host, "Save", Temp.filePath("new.json"),
          "JSON (*.json);;All files (*)", &SelectedFilter) == Temp.filePath("new.json") &&
          SelectedFilter == "All files (*)", "save preserves suggested filename and active filter");
    QTimer::singleShot(50, [&] {
      auto *Picker = qobject_cast<QDialog *>(App.activeModalWidget());
      QTimer::singleShot(50, [&] { qobject_cast<QDialog *>(App.activeModalWidget())->reject(); });
      Picker->findChild<PrimaryPushButton *>()->click();
      Check(Picker->isVisible(), "declining overwrite preserves the file chooser");
      Picker->reject();
    });
    Check(FluentFileDialog::getSaveFileName(&Host, "Save", File.fileName()).isEmpty(), "cancel save");
    Host.close();
  }
  FluentTreeWidget ThemeTree;
  Theme::setThemeMode(Fluent::ThemeMode::LIGHT);
  const QString LightStyle = ThemeTree.styleSheet();
  Theme::setThemeMode(Fluent::ThemeMode::DARK);
  Check(ThemeTree.styleSheet() != LightStyle, "existing tree follows theme changes");
  auto *Primary = new PrimaryPushButton;
  const QString PrimaryStyle = Primary->styleSheet();
  FluentCompatibilityFilter::Apply(Primary);
  Check(Primary->styleSheet() == PrimaryStyle, "native adapter leaves Fluent widgets unchanged");
  delete Primary;
  QTimer::singleShot(20, [&] {
    auto *Dialog = qobject_cast<QDialog *>(App.activeModalWidget());
    Check(Dialog && Dialog->findChild<PrimaryPushButton *>(), "Fluent message dialog");
    Dialog->accept();
  });
  ShowFluentMessage(nullptr, "Result", "Operation completed.");
  std::printf("PASS: %d Fluent UI assertions\n", Checks);
}
