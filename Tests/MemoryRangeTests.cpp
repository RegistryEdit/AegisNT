#include "../Source/UI/Pages/MemoryRangeEditor.h"
#include "../Source/Services/BackgroundWorkers.h"
#include <QApplication>
#include <QComboBox>
#include <QElapsedTimer>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSemaphore>
#include <QTableWidget>
#include <QThread>
#include <QTimer>
#include <QVBoxLayout>
#include <cstdio>
#include <limits>
#include <windows.h>

using namespace AegisNT;
using namespace AegisNT::MemoryRange;
static int checks = 0;
static void check(bool success, const char *message) {
    ++checks;
    if (!success) { std::fprintf(stderr, "FAIL: %s\n", message); std::exit(1); }
}
static bool until(const std::function<bool()> &ready) {
    QElapsedTimer timer; timer.start();
    while (!ready() && timer.elapsed() < 5000) { QApplication::processEvents(); QThread::msleep(2); }
    return ready();
}
int main(int argc, char **argv) {
    QApplication app(argc, argv);
    quint32 pid; quint64 address;
    check(!parsePid("", pid) && !parsePid("0", pid) && !parsePid("-1", pid) && !parsePid("4294967296", pid), "invalid PIDs");
    check(parsePid("4294967295", pid) && pid == 0xffffffffu, "decimal PID limit");
    check(parseAddress("0x10fF", address) && address == 0x10ff && parseAddress("1000", address) && address == 4096, "hex input");
    check(!parseAddress("10000000000000000", address) && !parseAddress("-1", address) && !parseAddress("0x", address), "invalid addresses and overflow");
    constexpr quint64 max = std::numeric_limits<quint64>::max();
    check(Range{max, max}.lengthAt(max) == 1 && Range{1,0}.lengthAt(1) == 0, "single byte and reversed range");
    check(Range{0,max}.lengthAt(0) == 4096 && Range{0,4096}.lengthAt(4096) == 1, "full domain and final page");
    check(Range{0x1000,0x10ff}.lengthAt(0x1000) == 256, "inclusive end");

    auto *data = static_cast<char *>(VirtualAlloc(nullptr, 8192, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    check(data != nullptr, "test data allocated");
    std::memset(data, 0x90, 8192);
    const quint64 base = reinterpret_cast<quint64>(data);
    Target process{Space::Process, GetCurrentProcessId()};
    auto first = readPage(process, {base,base+4096}, base, {});
    check(first.readable.count(true) == 4096 && first.writable.count(true) == 4096 && first.created, "process data readable and writable");
    DWORD was = 0;
    check(VirtualProtect(data+4096, 4096, PAGE_NOACCESS, &was), "guard fixture");
    auto partial = readPage(process, {base+4094,base+4097}, base+4094, {});
    check(partial.readable.count(true) == 2 && partial.readable[0] && !partial.readable[2], "partial page and explicit holes");
    check(VirtualProtect(data+4096,4096,was,&was), "restore data page");
    auto desired = first.bytes; desired[0] = 'A'; desired[4] = 'B';
    Transaction tx{process,first.created,base,differences(first,desired),"test"};
    check(tx.changes.size() == 2, "disjoint modified bytes");
    data[4] = 'C';
    check(!apply(first,tx,false).isEmpty() && uchar(data[0]) == 0x90 && data[4] == 'C', "conflict preflight preserves other bytes");
    data[4] = char(0x90);
    auto stale = tx; ++stale.created;
    check(!fits(stale,first), "process generation mismatch");
    check(apply(first,tx,false).isEmpty() && data[0]=='A' && data[4]=='B', "verified process write");
    check(apply(first,tx,true).isEmpty() && uchar(data[0])==0x90 && uchar(data[4])==0x90, "verified undo");
    auto fixture = [](QByteArray bytes, quint64 base, quint64 end) {
        Snapshot p; p.range = {0, end}; p.base = base; p.bytes = bytes; p.readable.fill(true, bytes.size()); return p;
    };
    auto op = fixture(QByteArray::fromHex("4889d8"),0x1000,0x1002);
    check(decode(op,Machine::X64,{}).rows.front().text.contains("rax") && decode(op,Machine::X86,{}).rows.front().text.contains("dec"), "x86/x64 decode differs");
    auto tail = decode(fixture(QByteArray::fromHex("4889"),0xffe,0x1002),Machine::X64,{}).tail;
    auto joined = decode(fixture(QByteArray::fromHex("d890"),0x1000,0x1001),Machine::X64,tail);
    check(tail.size()==2 && joined.rows.size()==2 && joined.rows[0].address==0xffe && joined.rows[0].bytes==op.bytes, "cross-page instruction");
    check(decode(fixture(tail,0,1),Machine::X64,{}).rows.first().text=="Incomplete instruction", "truncated range");
    op.readable.clearBit(1);
    check(decode(op,Machine::X64,{}).rows[1].text=="Unreadable", "unreadable gap resets decoder");

    QSemaphore entered, release;
    QWidget host; auto *layout = new QVBoxLayout(&host);
    MemoryRangeEditor editor([&](quint64, char *dest, int size, int, unsigned long &) {
        entered.release(); release.acquire(); std::memset(dest,0xab,size); return size;
    }, &host);
    layout->addWidget(&editor); layout->addWidget(editor.viewer()); host.show();
    auto *grid = host.findChild<QTableWidget *>("MemoryBytes");
    auto *space = host.findChild<QComboBox *>("MemorySpace");
    auto *pidField = host.findChild<QLineEdit *>("MemoryPid");
    auto *start = host.findChild<QLineEdit *>("MemoryStart");
    auto *end = host.findChild<QLineEdit *>("MemoryEnd");
    auto *listing = host.findChild<QPlainTextEdit *>("MemoryInstructions");
    auto button = [&](const char *name) { return host.findChild<QPushButton *>(name); };
    auto *unlock = button("MemoryUnlock");
    check(space->currentIndex()==0 && pidField->isVisible() && !unlock->isEnabled(), "initial process controls locked");
    check(editor.openHit(process.pid,base,4097) && until([&]{return grid->rowCount()==256;}), "scan hit sets target and range");
    check(!(grid->item(0,1)->flags() & Qt::ItemIsEditable), "HEX locked by default");
    button("MemoryDisassembly")->click();
    check(listing->isVisible() && listing->toPlainText().contains("nop"), "independent decoded view");
    unlock->click();
    check((grid->item(0,1)->flags() & Qt::ItemIsEditable) && !(grid->item(0,17)->flags() & Qt::ItemIsEditable)
        && !(grid->item(0,0)->flags() & Qt::ItemIsEditable), "only hex byte cells unlocked");
    grid->item(0,1)->setText("41");
    QTimer::singleShot(0, []{ static_cast<QMessageBox *>(QApplication::activeModalWidget())->reject(); });
    end->setText(hexAddress(base+4));
    check(end->text()==hexAddress(base+4096) && grid->item(0,1)->text()=="41", "keep edits cancels range change");
    button("MemoryWrite")->click();
    check(until([&]{return unlock->isChecked();}) && data[0]=='A'
        && grid->item(0,17)->text().startsWith('A') && listing->toPlainText().contains("41 90"), "write refreshes all views; lock remains open");
    grid->item(0,1)->setText("42"); button("MemoryWrite")->click();
    check(until([&]{return unlock->isChecked();}) && data[0]=='B', "second write on same page");
    QTimer::singleShot(0, []{ static_cast<QInputDialog *>(QApplication::activeModalWidget())->accept(); });
    button("MemoryRollback")->click();
    check(until([&]{return unlock->isChecked();}) && data[0]=='A' && grid->item(0,17)->text().startsWith('A')
            && listing->toPlainText().contains("41 90"), "rollback refreshes all views");
    grid->item(0,2)->setText("66");
    QTimer::singleShot(0, []{
        auto *box = static_cast<QMessageBox *>(QApplication::activeModalWidget());
        for (auto *b : box->buttons()) if (box->buttonRole(b)==QMessageBox::DestructiveRole) b->click();
    });
    button("MemoryNext")->click();
    check(until([&]{return grid->rowCount()==1;}) && !unlock->isChecked() && !button("MemoryNext")->isEnabled()
          && uchar(data[1])==0x90, "discard edits; final page relocks");
    button("MemoryPrevious")->click();
    check(until([&]{return grid->rowCount()==256;}) && !unlock->isChecked(), "backward navigation relocks");
    space->setCurrentIndex(1);
    check(pidField->isHidden() && grid->rowCount()==0 && listing->toPlainText().isEmpty(), "kernel target clears previous result");
    start->setText("1000"); end->setText("1000"); button("MemoryRead")->click();
    check(entered.tryAcquire(1,3000), "kernel reader dispatched without PID");
    check(editor.openHit(process.pid,base,1), "switch while read pending");
    release.release();
    check(until([&]{return grid->rowCount()==1;}) && grid->item(0,1)->text()=="41", "stale kernel result cannot overwrite current page");
    QApplication::processEvents();
    check(grid->item(0,1)->text()=="41" && !unlock->isChecked(), "final result stable");
    space->setCurrentIndex(1); start->setText("1005"); end->setText("1004");
    button("MemoryRead")->click();
    check(!entered.tryAcquire(1,50) && grid->rowCount()==0, "reversed UI range issues no request");
    end->setText("1005"); button("MemoryRead")->click();
    check(entered.tryAcquire(1,3000), "valid single-byte kernel request dispatched");
    release.release();
    check(until([&]{return grid->rowCount()==1;}) && grid->item(0,1)->text()=="AB"
          && !unlock->isEnabled() && !button("MemoryWrite")->isEnabled(), "kernel snapshot is available read-only");
    ShutdownBackgroundWorkers(); QApplication::processEvents();
    VirtualFree(data,0,MEM_RELEASE);
    std::printf("%d memory editor checks passed\n", checks);
}
