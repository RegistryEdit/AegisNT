"""Exercise the production monitor-rule refresh methods with a mocked query."""
from pathlib import Path
import subprocess

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "Bin" / "MonitorPerformanceTests"


def block(text, signature):
    start = text.index(signature)
    opening = text.index("{", start)
    depth = 1
    end = opening + 1
    while depth:
        depth += (text[end] == "{") - (text[end] == "}")
        end += 1
    return text[start:end]


def run():
    page = (ROOT / "Source/UI/Pages/MonitorPage.cpp").read_text(encoding="utf-8")
    protocol = (ROOT / "Platform/AegisSentinelCall.h").read_text(encoding="utf-8")
    update = page[page.index("QObject::connect(UpdateTimer"):page.index("Pages, &QStackedWidget::currentChanged")]
    assert "RefreshRules" not in update, "150ms event timer must not query rule inventory"
    methods = "\n".join(block(page, signature) for signature in (
        "void RefreshRules(bool", "static bool SameRuleDefinition(",
        "void ApplyRulesSnapshot(", "static QJsonArray RulesToJson(",
        "void PersistRulesIfDirty()", "void PopulateRules()"))
    types = "\n".join(block(protocol, signature) + ";" for signature in (
        "enum MonitorRuleType : ULONG", "enum MonitorRuleAction : ULONG",
        "struct MonitorRule {", "struct MonitorRuleList {"))
    polling = page[page.index("RulesTimer = new QTimer(this);"):page.index("TelemetryTimer = new QTimer(this);")]
    source = r'''
#define NOMINMAX
#include <windows.h>
#include <QApplication>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QPointer>
#include <QScrollBar>
#include <QStackedWidget>
#include <QTableWidget>
#include <QTimer>
#include <QtTest/QTest>
#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <cwchar>
#include <functional>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>
#include "@@WORKERS@@"
constexpr ULONG MONITOR_MAX_RULES = 64;
constexpr int KCompactTableRowHeight = 30;
@@TYPES@@
static MonitorRuleList Snapshot{};
static std::mutex QueryMutex;
static std::condition_variable QueryGate;
static bool QueryBlocked = false;
static std::atomic_int QueryCount = 0;
static QJsonArray SavedRules;
static int SaveCount = 0;
bool AegisSentinelEnumerateRules(MonitorRuleList *Output) {
    std::unique_lock<std::mutex> Lock(QueryMutex);
    *Output = Snapshot;
    ++QueryCount;
    QueryGate.wait(Lock, [] { return !QueryBlocked; });
    return true;
}
void SetConfigurationValue(const char *, const char *, const QJsonArray &Value) { SavedRules = Value; ++SaveCount; }
void SetTableRefreshEnabled(QTableWidget *Table, bool Enabled) { Table->setUpdatesEnabled(Enabled); }
namespace AegisNT {
void SetLocalizedText(QObject *Object, const QString &Text) {
    if (Object->property("text").toString() != Text) Object->setProperty("text", Text);
}
}
class MonitorManagerPage : public QWidget {
public:
    QTableWidget *RulesTable = new QTableWidget(this);
    QLabel *RulesStatus = new QLabel(this);
    QStackedWidget *Pages = new QStackedWidget(this);
    QTimer *RulesTimer = nullptr;
    std::vector<MonitorRule> Rules;
    std::atomic_bool RulesRefreshing = false;
    bool RulesDirty = false;
    bool RulesRefreshPending = false;
    MonitorManagerPage() {
        resize(650, 450);
        RulesTable->setGeometry(0, 0, 600, 350);
        RulesTable->setColumnCount(8);
        RulesTable->setSelectionMode(QAbstractItemView::SingleSelection);
        for (int Index = 0; Index < 6; ++Index) Pages->addWidget(new QWidget);
    }
    void InitRuleTimer() { @@POLLING@@ }
    @@METHODS@@
};
static int Checks = 0;
void Check(bool Value, const char *Text) {
    ++Checks;
    if (!Value) { std::fprintf(stderr, "FAIL: %s\n", Text); std::exit(1); }
}
void Until(const std::function<bool()> &Ready) {
    QElapsedTimer Deadline; Deadline.start();
    while (!Ready() && Deadline.elapsed() < 2000) QTest::qWait(5);
    Check(Ready(), "asynchronous query completes");
}
int main(int argc, char **argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication App(argc, argv); App.setQuitOnLastWindowClosed(false);
    Snapshot.Count = 40;
    for (ULONG Index = 0; Index < Snapshot.Count; ++Index) {
        auto &Rule = Snapshot.Rules[Index];
        Rule.Id = Index + 1; Rule.Type = MonitorRuleFile; Rule.Action = MonitorRuleBlock;
        swprintf_s(Rule.Target, L"C:/rule-%u", Index);
    }
    MonitorManagerPage Page; Page.show();
    Page.RefreshRules(false);
    Until([&] { return !Page.RulesRefreshing && Page.Rules.size() == 40; });
    QTest::qWait(20);
    Page.RulesTable->setCurrentCell(31, 0);
    Page.RulesTable->selectRow(31);
    QTest::qWait(20);
    Page.RulesTable->verticalScrollBar()->setValue(12);
    QTest::qWait(20);
    const int Scroll = Page.RulesTable->verticalScrollBar()->value();
    auto *IdItem = Page.RulesTable->item(10, 0);
    auto *HitItem = Page.RulesTable->item(10, 7);
    Page.RefreshRules(false);
    Check(Page.RulesStatus->text() == "Rules: 40", "automatic refresh does not flash loading status");
    Until([&] { return !Page.RulesRefreshing; });
    Check(Page.RulesTable->item(10, 0) == IdItem && Page.RulesTable->item(10, 7) == HitItem,
          "unchanged snapshot retains table item identity");
    Check(Page.RulesTable->currentRow() == 31 && Page.RulesTable->verticalScrollBar()->value() == Scroll,
          "unchanged snapshot preserves selection and scroll");
    {
        std::lock_guard<std::mutex> Lock(QueryMutex);
        Snapshot.Rules[10].HitCount = 123;
    }
    Page.RefreshRules(false);
    Until([&] { return !Page.RulesRefreshing && Page.Rules[10].HitCount == 123; });
    Check(Page.RulesTable->item(10, 7) == HitItem && HitItem->text() == "123" && Page.RulesTable->item(10, 0) == IdItem,
          "hit counter update changes only its existing cell");
    Check(Page.RulesTable->currentRow() == 31 && Page.RulesTable->verticalScrollBar()->value() == Scroll,
          "counter update preserves selection and scroll");
    {
        std::lock_guard<std::mutex> Lock(QueryMutex);
        wcscpy_s(Snapshot.Rules[15].Target, L"C:/changed-rule");
    }
    Page.RefreshRules(false);
    Until([&] { return !Page.RulesRefreshing && Page.RulesTable->item(15, 6)->text() == "C:/changed-rule"; });
    Check(Page.RulesTable->currentRow() == 31, "definition rebuild retains selected rule identity");
    // Capture an old result, then edit while it is blocked. Persist the new
    // snapshot once the coalesced follow-up finishes, never the old snapshot.
    const int BeforeEdit = QueryCount.load();
    {
        std::lock_guard<std::mutex> Lock(QueryMutex); QueryBlocked = true;
    }
    Page.RefreshRules(false);
    Until([&] { return QueryCount.load() > BeforeEdit; });
    {
        std::lock_guard<std::mutex> Lock(QueryMutex);
        auto &Rule = Snapshot.Rules[Snapshot.Count++];
        Rule.Id = 99; Rule.Type = MonitorRuleFile; Rule.Action = MonitorRuleBlock;
        wcscpy_s(Rule.Target, L"C:/new-rule");
    }
    Page.RulesDirty = true;
    Page.RefreshRules(); Page.RefreshRules();
    Check(Page.RulesRefreshPending, "manual requests during a query are coalesced");
    {
        std::lock_guard<std::mutex> Lock(QueryMutex); QueryBlocked = false;
    }
    QueryGate.notify_all();
    Until([&] { return !Page.RulesRefreshing && Page.Rules.size() == 41 && SaveCount == 1; });
    Check(QueryCount.load() == BeforeEdit + 2, "busy manual refresh dispatches one follow-up");
    Check(SavedRules.size() == 41 && SavedRules.last().toObject()["target"] == "C:/new-rule",
          "concurrent edit persists the newer snapshot only");
    MonitorManagerPage TimerPage; TimerPage.InitRuleTimer();
    Check(TimerPage.RulesTimer->interval() == 1000 && !TimerPage.RulesTimer->isActive(),
          "rule timer defaults to one second and starts inactive");
    TimerPage.RulesTimer->setInterval(20); TimerPage.RulesTimer->start();
    const int BeforeHidden = QueryCount.load(); QTest::qWait(50);
    Check(QueryCount.load() == BeforeHidden, "hidden rule page does not poll");
    TimerPage.show(); TimerPage.Pages->setCurrentIndex(0); QTest::qWait(50);
    Check(QueryCount.load() == BeforeHidden, "other monitoring tabs do not poll rules");
    TimerPage.Pages->setCurrentIndex(5);
    Until([&] { return QueryCount.load() > BeforeHidden; });
    TimerPage.RulesTimer->stop(); Until([&] { return !TimerPage.RulesRefreshing; });
    Check(!TimerPage.Rules.empty(), "visible rules tab receives automatic inventory");
    AegisNT::ShutdownBackgroundWorkers();
    std::printf("PASS: %d monitor-rule refresh checks\n", Checks);
}
'''
    source = (source.replace("@@TYPES@@", types).replace("@@METHODS@@", methods)
              .replace("@@POLLING@@", polling)
              .replace("@@WORKERS@@", (ROOT / "Source/Services/BackgroundWorkers.h").as_posix()))
    OUT.mkdir(parents=True, exist_ok=True)
    (OUT / "MonitorRuleRefreshTests.cpp").write_text(source, encoding="utf-8")
    qt = Path("D:/Qt/6.7.3/msvc2022_64")
    includes = " ".join(f'/I"{qt / "include" / name}"' for name in ("", "QtCore", "QtGui", "QtWidgets", "QtTest"))
    runner = f'''@echo off
call "D:\\Visual Studio\\VC\\Auxiliary\\Build\\vcvars64.bat" >nul
if errorlevel 1 exit /b 1
set "PATH={qt / 'bin'};%PATH%"
cl /nologo /std:c++20 /Zc:__cplusplus /EHsc /MD /utf-8 {includes} /Fo"{OUT}/" /Fe"{OUT / 'MonitorRuleRefreshTests.exe'}" "{OUT / 'MonitorRuleRefreshTests.cpp'}" /link /LIBPATH:"{qt / 'lib'}" Qt6Core.lib Qt6Gui.lib Qt6Widgets.lib Qt6Test.lib
if errorlevel 1 exit /b 1
"{OUT / 'MonitorRuleRefreshTests.exe'}"
exit /b %errorlevel%
'''
    (OUT / "run.cmd").write_text(runner, encoding="utf-8")
    subprocess.run(["cmd", "/c", str(OUT / "run.cmd")], cwd=ROOT, check=True)


if __name__ == "__main__":
    run()
