"""Generate a Qt fixture that exercises the production thread-table methods.

The runner compiles this fixture with plain Qt Widgets and fake thread rows.
Rendering/search/sorting code is extracted from the application source, so
this regression test does not maintain a second implementation of it.
"""
from pathlib import Path
import sys

root = Path(__file__).resolve().parent.parent
output = Path(sys.argv[1]) if len(sys.argv) > 1 else root / "out/thread-render-tests"
output.mkdir(parents=True, exist_ok=True)
source = (root / "Source/UI/Pages/TaskManagerPage.cpp").read_text(encoding="utf-8-sig")

def extract(marker):
    start = source.index(marker)
    brace = source.index("{", start)
    depth = 1
    end = brace + 1
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    if source[end:end + 1] == ";":
        end += 1
    return source[start:end]

constants = []
for name in ("KProcessTableRenderBudgetMs", "KProcessTableRenderMaxRowsPerBatch"):
    begin = source.rfind("  static constexpr", 0, source.index(name))
    constants.append(source[begin:source.index(";", begin) + 1])
parts = [extract(marker) for marker in (
    "  struct ThreadRow {", "  struct ThreadTableRenderState {",
    "  static QString FormatPreviousMode", "  static QString FormatApcQueueable",
    "  void PopulateThreadTable()", "  void ContinuePopulateThreadTable(",
    "  void FillThreadTableRow(",
)]

prefix = r'''
#include <QApplication>
#include <QComboBox>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QHeaderView>
#include <QLineEdit>
#include <QSet>
#include <QTableWidget>
#include <QThread>
#include <QTimer>
#include <QVBoxLayout>
#include <atomic>
#include <cassert>
#include <iostream>
#include <map>
#include <vector>
using DWORD = unsigned long;
using UCHAR = unsigned char;
constexpr UCHAR THREAD_FIELD_OK = 0;
constexpr UCHAR THREAD_FIELD_LOOKUP = 1;
constexpr UCHAR THREAD_FIELD_FAULT = 2;
constexpr UCHAR THREAD_FIELD_NOT_APPLIC = 3;
constexpr int KCompactTableRowHeight = 28;
class Harness : public QWidget {
public:
'''

suffix = r'''
  struct ProcessRow { DWORD Pid; QString Name; };
  std::vector<ProcessRow> Rows;
  std::vector<ThreadRow> ThreadRows;
  QLineEdit *SearchEdit = nullptr;
  QTableWidget *ThreadTable = nullptr;
  QComboBox *ViewCombo = nullptr;
  QVector<DWORD> RowTids;
  std::atomic_bool ThreadsRefreshing{false};
  bool ThreadRendering = false;
  bool ThreadsRefreshPending = false;
  quint64 ThreadTableRenderGeneration = 0;
  ThreadTableRenderState ThreadRenderState;
  int RefreshRequests = 0;
  void RefreshThreads() { ++RefreshRequests; }
  void UpdateTaskRefreshUi() {}
  Harness() {
    auto *layout = new QVBoxLayout(this);
    SearchEdit = new QLineEdit(this);
    ThreadTable = new QTableWidget(this);
    ThreadTable->setColumnCount(9);
    ThreadTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    ThreadTable->setSelectionMode(QAbstractItemView::ExtendedSelection);
    layout->addWidget(SearchEdit);
    layout->addWidget(ThreadTable);
    ViewCombo = new QComboBox(this);
    ViewCombo->addItems({"Process", "Thread"});
    ViewCombo->setCurrentIndex(1);
    Rows.push_back({2, "worker"});
    resize(900, 500);
  }
  void Fill(int count) {
    ThreadRows.clear();
    for (int i = 1; i <= count; ++i) {
      ThreadRow row;
      row.Tid = i;
      row.ProcessId = 2;
      row.Priority = 8;
      row.PreviousMode = 1;
      row.Ethread = 0xffff0000 + i;
      ThreadRows.push_back(row);
    }
  }
};
static void Pump(int ms) {
  QElapsedTimer timer;
  timer.start();
  while (timer.elapsed() < ms) {
    QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
    QThread::msleep(1);
  }
}
static void Finish(Harness &page) {
  QElapsedTimer timer;
  timer.start();
  while (page.ThreadRendering && timer.elapsed() < 10000)
    Pump(3);
  assert(!page.ThreadRendering);
  assert(page.ThreadTable->isEnabled());
  assert(page.ThreadTable->updatesEnabled());
  assert(page.RowTids.size() == page.ThreadTable->rowCount());
  for (int row = 0; row < page.RowTids.size(); ++row)
    assert(page.RowTids[row] == page.ThreadTable->item(row, 0)->data(Qt::UserRole).toUInt());
}
int main(int argc, char **argv) {
  QApplication app(argc, argv);
  app.setQuitOnLastWindowClosed(false);
  Harness page;
  page.show();
  Pump(15);
  int heartbeat = 0;
  QTimer ticker;
  QObject::connect(&ticker, &QTimer::timeout, [&] { ++heartbeat; });
  ticker.start(1);
  page.Fill(3000);
  page.PopulateThreadTable();
  assert(page.ThreadRendering);
  assert(page.ThreadTable->rowCount() <= Harness::KProcessTableRenderMaxRowsPerBatch);
  assert(!page.ThreadTable->isEnabled());
  Finish(page);
  assert(page.ThreadTable->rowCount() == 3000);
  assert(heartbeat > 10);
  std::cout << "3000 rows rendered with " << heartbeat << " heartbeat ticks\n";
  auto *first = page.ThreadTable->item(0, 0);
  page.PopulateThreadTable();
  Finish(page);
  assert(page.ThreadTable->item(0, 0) == first);
  page.ThreadTable->setSortingEnabled(true);
  page.ThreadTable->sortItems(0, Qt::AscendingOrder);
  for (int row = 0; row < page.ThreadTable->rowCount(); ++row)
    if (page.ThreadTable->item(row, 0)->data(Qt::UserRole).toUInt() == 321)
      page.ThreadTable->selectRow(row);
  page.ThreadRows[320].Priority = 12;
  page.PopulateThreadTable();
  Finish(page);
  assert(page.ThreadTable->isSortingEnabled());
  auto selection = page.ThreadTable->selectionModel()->selectedRows(0);
  assert(selection.size() == 1);
  assert(page.ThreadTable->item(selection[0].row(), 0)->data(Qt::UserRole).toUInt() == 321);
  page.SearchEdit->setText("3000");
  page.PopulateThreadTable();
  assert(page.ThreadRendering);
  auto oldGeneration = page.ThreadTableRenderGeneration;
  page.SearchEdit->setText("no-match");
  page.PopulateThreadTable();
  assert(page.ThreadTableRenderGeneration != oldGeneration);
  Finish(page);
  Pump(10);
  assert(page.ThreadTable->rowCount() == 0);
  page.hide();
  page.SearchEdit->clear();
  page.Fill(500);
  page.PopulateThreadTable();
  Pump(25);
  assert(page.ThreadRendering && page.ThreadTable->rowCount() == 0);
  page.show();
  page.ContinuePopulateThreadTable(page.ThreadRenderState.Generation);
  Finish(page);
  assert(page.ThreadTable->rowCount() == 500);
  page.ThreadsRefreshPending = true;
  page.PopulateThreadTable();
  Finish(page);
  Pump(5);
  assert(page.RefreshRequests == 1);
  auto *destroyed = new Harness;
  destroyed->Fill(5000);
  destroyed->show();
  Pump(5);
  destroyed->PopulateThreadTable();
  assert(destroyed->ThreadRendering);
  delete destroyed;
  Pump(25);
  std::cout << "PASS: reuse, sorting/selection, search generations, hidden resume, pending refresh, destruction\n";
}
'''

(output / "fixture.cpp").write_text(
    prefix + "\n".join(constants + parts) + suffix, encoding="utf-8")
