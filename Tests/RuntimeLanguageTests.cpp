#include "../Source/AppContext.h"
#include "../Source/UI/Common/RuntimeLanguage.h"
#include "../Source/UI/Common/Widgets/OperationModeDialog.h"
#include "../Source/UI/Common/Widgets/FluentCompatibility.h"
#include <QApplication>
#include <QFile>
#include <QFontDatabase>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QComboBox>
#include <QEvent>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QRegularExpression>
#include <QFluent/ComboBox.h>
#include <QFluent/PushButton.h>
#include <QFluent/TableView.h>
#include <QtTest/QTest>
#include <algorithm>
#include <iostream>

using namespace AegisNT;
static int Checks = 0;
static void Check(bool Value, const char *Description) {
    ++Checks;
    if (!Value) { std::cerr << "FAIL: " << Description << '\n'; std::exit(1); }
}
class LanguageLayoutCounter final : public QObject {
public:
    int LayoutRequests = 0;
protected:
    bool eventFilter(QObject *, QEvent *Event) override {
        if (Event->type() == QEvent::LayoutRequest) ++LayoutRequests;
        return false;
    }
};
int main(int ArgCount, char **Arguments) {
    QApplication Application(ArgCount, Arguments);
    const int FontId = QFontDatabase::addApplicationFont("C:/Windows/Fonts/msyh.ttc");
    if (FontId >= 0) Application.setFont(QFont(QFontDatabase::applicationFontFamilies(FontId).first(), 10));
    for (const QString &Language : {QString("en_US"), QString("zh_CN")}) {
        QFile File("Data/" + Language + ".json");
        Check(File.open(QIODevice::ReadOnly), "load language dictionary");
        ApplicationContext().LanguageResources[Language] = QJsonDocument::fromJson(File.readAll()).object().value("translations").toObject();
    }
    const auto Chinese = ApplicationContext().LanguageResources.value("zh_CN");
    const auto English = ApplicationContext().LanguageResources.value("en_US");
    Check(Chinese.keys() == English.keys(), "language key parity");
    const QRegularExpression Placeholder("%L?[1-9][0-9]?");
    const auto Placeholders = [&Placeholder](const QString &Text) {
        QStringList Values;
        auto Matches = Placeholder.globalMatch(Text);
        while (Matches.hasNext()) Values.append(Matches.next().captured());
        Values.sort(); return Values;
    };
    for (auto Entry = Chinese.begin(); Entry != Chinese.end(); ++Entry) {
        if (Placeholders(Entry.key()) != Placeholders(Entry.value().toString())) std::cerr << Entry.key().toStdString() << '\n';
        Check(Placeholders(Entry.key()) == Placeholders(Entry.value().toString()), "translation placeholder parity");
    }
    ApplicationContext().ActiveLanguage = "zh_CN";
    const auto FillTemplate = [&Placeholder](const QString &Text) {
        QString Result;
        qsizetype Position = 0;
        auto Matches = Placeholder.globalMatch(Text);
        while (Matches.hasNext()) {
            const auto Match = Matches.next();
            Result += Text.mid(Position, Match.capturedStart() - Position);
            Result += "[argument" + Match.captured().mid(Match.captured().startsWith("%L") ? 2 : 1) + "]";
            Position = Match.capturedEnd();
        }
        return Result + Text.mid(Position);
    };
    for (auto Entry = Chinese.begin(); Entry != Chinese.end(); ++Entry) {
        QString Literal = Entry.key(); Literal.remove(Placeholder);
        if (!Entry.key().contains(Placeholder) || Entry.value() == Entry.key() ||
            !Literal.contains(QRegularExpression("[A-Za-z]{2}"))) continue;
        const QString Source = FillTemplate(Entry.key()), Expected = FillTemplate(Entry.value().toString());
        if (TranslateText(Source) != Expected) std::cerr << "Template: " << Entry.key().toStdString() << '\n';
        Check(TranslateText(Source) == Expected, "formatted dictionary template translation");
    }
    Check(TranslateText("Read 32 byte(s).") == QString::fromUtf8("已读取 32 字节。"), "formatted dynamic status");
    Check(TranslateText("Read 64 byte(s).") == QString::fromUtf8("已读取 64 字节。"), "changed status is not cached by template alone");
    Check(TranslateText("Output: D:/data/%10.txt") == QString::fromUtf8("输出： D:/data/%10.txt"), "percent signs in arguments stay literal");
    const QString Event = "%1\n\nProcess: %2\nPID: %3\nTID: %4\nOperation: %5\nPath: %6\nExtra: %7\nMajor: %8\nMinor: %9 (0x%10)";
    const QString Formatted = Event.arg("event", "sample.exe", "12", "34", "Read", "D:/%1.txt", "extra", "5", "6", "ab");
    const QString Translated = TranslateText(Formatted);
    Check(Translated.contains(QString::fromUtf8("次功能码：6（0xab）")) && Translated.contains("D:/%1.txt"), "ten placeholders and literal argument tokens");
    Check(TranslateText("D:/folder/Read 32 byte(s).txt") == "D:/folder/Read 32 byte(s).txt", "arbitrary paths are not translated");
    Check(TranslateText("Select an operation.\nSelect an operation.") == QString::fromUtf8("请选择操作方式。\n请选择操作方式。"), "generic prefix does not consume multiline content");
    Check(TranslateText("Read 32 byte(s). | Read 64 byte(s).") == QString::fromUtf8("已读取 32 字节。 | 已读取 64 字节。"), "generic template does not consume delimited statuses");

    QWidget Window;
    Window.resize(620, 450);
    auto *Layout = new QVBoxLayout(&Window);
    auto *Label = new QLabel("Read 32 byte(s).", &Window); Layout->addWidget(Label);
    auto *Input = new QLineEdit("Read 32 byte(s).", &Window); Layout->addWidget(Input);
    Input->setPlaceholderText("Enter a valid address and size.");
    auto *Document = new QPlainTextEdit("Read 32 byte(s).", &Window); Layout->addWidget(Document);
    auto *Combo = new ComboBox(&Window); Layout->addWidget(Combo);
    Combo->addItem("ETWMode", "etw"); Combo->addItem("KernelMode", "kernel"); Combo->setCurrentIndex(1);
    Combo->setToolTip("Select an operation.");
    auto *Native = new QComboBox(&Window); Layout->addWidget(Native);
    Native->addItems({"Custom", "Default"}); Native->setCurrentIndex(0);
    auto *Table = new TableWidget(&Window); Table->setRowCount(1); Table->setColumnCount(1); Layout->addWidget(Table);
    InstallTableTranslation(Table);
    Table->setHorizontalHeaderLabels({"Process name"}); Table->setItem(0, 0, new QTableWidgetItem("Process name"));
    RuntimeLanguageFilter Filter;
    Application.installEventFilter(&Filter);
    Window.show(); QTest::qWait(40);
    Check(Label->text() == QString::fromUtf8("已读取 32 字节。"), "initial automatic translation");
    Check(Combo->currentIndex() == 1 && Combo->currentData() == "kernel" && CanonicalComboText(Combo) == "KernelMode", "translated mode keeps identity");
    Check(CanonicalComboText(Native) == "Custom", "native combo keeps identity");
    Check(Combo->toolTip() == QString::fromUtf8("请选择操作方式。"), "tooltip translation");
    Check(Input->text() == "Read 32 byte(s)." && Document->toPlainText() == "Read 32 byte(s).", "editable text is preserved");
    Check(Table->item(0, 0)->text() == "Process name", "table data is preserved");
    Check(Table->horizontalHeaderItem(0)->text() == QString::fromUtf8("进程名称"), "table header translation");
    Label->setText("Read 128 byte(s)."); QTest::qWait(40);
    Check(Label->text() == QString::fromUtf8("已读取 128 字节。"), "automatic refresh uses latest source");
    {
        auto *ManagedPage = new QWidget(&Window);
        auto *ManagedLayout = new QVBoxLayout(ManagedPage);
        auto *ManagedLabel = new QLabel(ManagedPage);
        auto *ManagedButton = new PushButton(ManagedPage);
        ManagedLayout->addWidget(ManagedLabel);
        ManagedLayout->addWidget(ManagedButton);
        Layout->addWidget(ManagedPage);
        SetLocalizedText(ManagedLabel, "Read 32 byte(s).");
        SetLocalizedText(ManagedButton, "Collapse");
        Check(ManagedLabel->text() == QString::fromUtf8("已读取 32 字节。"), "managed labels render Chinese before the event loop");
        Check(ManagedButton->text() == TranslateText("Collapse"), "managed buttons render localized captions immediately");
        Check(ManagedLabel->property("LanguageOriginal_text") == "Read 32 byte(s)." &&
              ManagedLabel->property("LanguageLast_text") == QString::fromUtf8("已读取 32 字节。"), "managed text retains source and last display");
        for (int Index = 0; Index < 200; ++Index) {
            SetLocalizedText(ManagedLabel, QString("Read %1 byte(s).").arg(Index));
            Check(ManagedLabel->text() == QString::fromUtf8("已读取 %1 字节。").arg(Index), "dynamic managed updates never expose English");
        }
        QTest::qWait(40);
        LanguageLayoutCounter LayoutCounter;
        ManagedPage->installEventFilter(&LayoutCounter);
        Window.installEventFilter(&LayoutCounter);
        for (int Index = 0; Index < 200; ++Index) SetLocalizedText(ManagedLabel, "Read 199 byte(s).");
        QTest::qWait(40);
        Check(LayoutCounter.LayoutRequests == 0, "unchanged managed values cause no layout requests");
        // 普通布局处理绝不能再次运行受管标题翻译器。
        // 切换由显式的语言应用调用负责。
        ApplicationContext().ActiveLanguage = "en_US";
        QEvent LocalLayout(QEvent::LayoutRequest);
        QCoreApplication::sendEvent(ManagedPage, &LocalLayout);
        QTest::qWait(40);
        Check(ManagedLabel->text() == QString::fromUtf8("已读取 199 字节。"), "layout refresh leaves finalized managed text alone");
        TranslateObjectTree(ManagedPage);
        Check(ManagedLabel->text() == "Read 199 byte(s)." && ManagedButton->text() == "Collapse", "explicit tree refresh restores managed English sources");
        SetLocalizedText(ManagedLabel, "Read 200 byte(s).");
        Check(ManagedLabel->text() == "Read 200 byte(s).", "managed updates use the current English language");
        ApplyApplicationLanguage("zh_CN");
        Check(ManagedLabel->text() == QString::fromUtf8("已读取 200 字节。") && ManagedButton->text() == TranslateText("Collapse"), "language switch renders managed Chinese synchronously");
        SetLocalizedText(ManagedLabel, "Read 201 byte(s).");
        Check(ManagedLabel->text() == QString::fromUtf8("已读取 201 字节。"), "later managed updates retain Chinese");
        ApplyApplicationLanguage("en_US");
        Check(ManagedLabel->text() == "Read 201 byte(s).", "language roundtrip retains the latest managed source");
        ApplyApplicationLanguage("zh_CN");
        ManagedLabel->setText("Read 202 byte(s)."); QTest::qWait(40);
        Check(ManagedLabel->text() == QString::fromUtf8("已读取 202 字节。"), "legacy setText updates retain fallback localization");
        SetLocalizedText(Input, "Read 99 byte(s).");
        SetLocalizedText(Document, "Read 99 byte(s).");
        Check(Input->text() == "Read 32 byte(s)." && Document->toPlainText() == "Read 32 byte(s).", "localized caption API preserves editable data");
        delete ManagedPage;
    }
    {
        // 当可见标签发生变化，或其布局向主窗口传播请求时，
        // 绝不能重新访问隐藏的、已创建的页面。
        auto *VisiblePage = new QWidget(&Window);
        auto *VisibleLayout = new QVBoxLayout(VisiblePage);
        auto *DynamicLabel = new QLabel("Read 1 byte(s).", VisiblePage);
        VisibleLayout->addWidget(DynamicLabel);
        Layout->addWidget(VisiblePage);
        auto *HiddenPage = new QWidget(&Window);
        auto *HiddenLayout = new QVBoxLayout(HiddenPage);
        QList<QLabel *> HiddenLabels;
        for (int Index = 0; Index < 128; ++Index) {
            auto *HiddenLabel = new QLabel("Read 2 byte(s).", HiddenPage);
            HiddenLayout->addWidget(HiddenLabel);
            HiddenLabels.append(HiddenLabel);
        }
        Layout->addWidget(HiddenPage);
        HiddenPage->hide();
        QTest::qWait(40);
        TranslateObjectTree(&Window);
        for (auto *HiddenLabel : HiddenLabels) HiddenLabel->setText("Read 511 byte(s).");
        LanguageLayoutCounter LayoutCounter;
        Window.installEventFilter(&LayoutCounter);
        VisiblePage->installEventFilter(&LayoutCounter);
        for (int Index = 0; Index < 200; ++Index) {
            DynamicLabel->setText(QString("Read %1 byte(s).").arg(Index));
            QEvent LocalLayout(QEvent::LayoutRequest);
            QCoreApplication::sendEvent(VisiblePage, &LocalLayout);
            QEvent WindowLayout(QEvent::LayoutRequest);
            QCoreApplication::sendEvent(&Window, &WindowLayout);
        }
        QTest::qWait(40);
        Check(DynamicLabel->text() == QString::fromUtf8("已读取 199 字节。"), "layout bursts translate the latest visible label");
        Check(std::all_of(HiddenLabels.cbegin(), HiddenLabels.cend(), [](const auto *HiddenLabel) {
            return HiddenLabel->text() == "Read 511 byte(s).";
        }), "local and propagated layout requests skip hidden page trees");
        DynamicLabel->setToolTip("Select an operation."); QTest::qWait(40);
        Check(DynamicLabel->toolTip() == QString::fromUtf8("请选择操作方式。") && HiddenLabels.first()->text() == "Read 511 byte(s).",
              "property refresh stays local");
        LayoutCounter.LayoutRequests = 0;
        QTest::qWait(40);
        Check(LayoutCounter.LayoutRequests == 0, "language refresh settles without layout event churn");
        HiddenPage->show(); QTest::qWait(40);
        Check(std::all_of(HiddenLabels.cbegin(), HiddenLabels.cend(), [](const auto *HiddenLabel) {
            return HiddenLabel->text() == QString::fromUtf8("已读取 511 字节。");
        }), "showing a deferred page translates its current text");
        HiddenPage->hide();
        HiddenLabels.first()->setText("Read 512 byte(s).");
        ApplyApplicationLanguage("en_US");
        ApplyApplicationLanguage("zh_CN");
        Check(HiddenLabels.first()->text() == QString::fromUtf8("已读取 512 字节。"), "explicit language changes include hidden pages");
        auto *DeletedLabel = new QLabel("Read 3 byte(s).", VisiblePage);
        ScheduleLanguageRefresh(DeletedLabel);
        delete DeletedLabel;
        QTest::qWait(40);
        Check(DynamicLabel->text() == QString::fromUtf8("已读取 199 字节。"), "destroyed pending controls are ignored");
        delete HiddenPage;
        delete VisiblePage;
    }
    Label->setText(""); TranslateObjectTree(&Window);
    Check(Label->text().isEmpty(), "cleared status stays cleared");
    Label->setText("Read 256 byte(s)."); TranslateObjectTree(&Window);
    Combo->clear(); Combo->addItems({"Custom", "Default"}); Combo->setCurrentIndex(0); TranslateObjectTree(&Window);
    Check(CanonicalComboText(Combo) == "Custom" && Combo->currentText() == QString::fromUtf8("自定义"), "same-count combo replacement");
    ApplyApplicationLanguage("en_US");
    Check(Label->text() == "Read 256 byte(s)." && Combo->currentText() == "Custom", "language roundtrip keeps latest source");
    ApplyApplicationLanguage("zh_CN");
    Check(Label->text() == QString::fromUtf8("已读取 256 字节。"), "repeat language switch");
    Table->horizontalHeaderItem(0)->setText("File path"); TranslateObjectTree(&Window);
    Check(Table->horizontalHeaderItem(0)->text() == TranslateText("File path"), "changed header keeps latest source");
    Table->setColumnCount(2); Table->setHorizontalHeaderLabels({"Name", "Status"});
    Table->item(0, 0)->setText("Running"); Table->setItem(0, 1, new QTableWidgetItem("Running"));
    TranslateObjectTree(&Window);
    Check(DisplayTableText(Table->model()->index(0, 0)) == "Running", "display delegate preserves names");
    Check(DisplayTableText(Table->model()->index(0, 1)) == QString::fromUtf8("运行中"), "display delegate localizes states");
    Check(Table->item(0, 1)->text() == "Running", "display delegate preserves state data for dispatch/export");
    Window.grab().save("Bin/OperationTests/language-controls-zh.png");

    Check(QApplication::translate("QFileDialog", "File &name:") != "File &name:", "Qt standard dialog translation loaded");
    {
        FluentFileDialog Files(&Window, "Select output file", "D:/", "All files (*.*)");
        Files.show(); QTest::qWait(80);
        Check(Files.windowTitle() == QString::fromUtf8("选择输出文件"), "file dialog title translated");
        Check(Files.nameFilters().first() == QString::fromUtf8("所有文件 (*.*)"), "file dialog filter caption translated");
        Files.grab().save("Bin/OperationTests/language-file-dialog-zh.png");
        Files.reject();
    }

    OperationSpec Spec{"test", "Delete files", "Execute", {}, {}};
    Spec.Modes.append({"configure", "Kernel standard disposition", "Select an operation.", true, {},
        {{"action", "Action", {}, false, true, "block", {"block", "permit"}}}});
    QString Selected;
    auto *Dialog = new OperationModeDialog(&Window, Spec, [&Selected](const OperationSelection &Selection) { Selected = Selection.Parameters.value("action").toString(); });
    Dialog->open(); QTest::qWait(60);
    auto *Mode = Dialog->findChild<ComboBox *>("OperationMode");
    Check(Mode && Mode->currentIndex() == -1, "translation retains empty initial mode");
    Mode->setCurrentIndex(0); QTest::qWait(30);
    auto *Action = Dialog->findChild<ComboBox *>("action");
    Check(Action && Action->currentText() == QString::fromUtf8("阻止"), "parameter choices translated");
    ApplyApplicationLanguage("en_US");
    Check(Action->currentText() == "block" && Dialog->windowTitle() == "Delete files", "open dialog English switch");
    ApplyApplicationLanguage("zh_CN");
    Check(Dialog->findChild<QLabel *>("OperationDescription")->text() == QString::fromUtf8("请选择操作方式。\n请选择操作方式。"), "open dialog description roundtrip");
    Action->setCurrentIndex(1); QTest::qWait(30);
    Check(Dialog->yesButton()->isEnabled(), "translated parameter passes canonical validation");
    Dialog->grab().save("Bin/OperationTests/language-operation-zh.png");
    Dialog->yesButton()->click(); QTest::qWait(350);
    Check(Selected == "permit", "submitted parameter remains canonical");
    std::cout << "Passed " << Checks << " language assertions\n";
}
