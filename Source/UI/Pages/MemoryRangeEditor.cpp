#include "MemoryRangeEditor.h"
#include "../Common/RuntimeLanguage.h"
#include "../../Core/Runtime/RuntimePaths.h"
#include "../../Services/BackgroundWorkers.h"

#include <QApplication>
#include <QComboBox>
#include <QDateTime>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QFontDatabase>
#include <QHeaderView>
#include <QInputDialog>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpressionValidator>
#include <QSignalBlocker>
#include <QStyledItemDelegate>
#include <QTableWidget>
#include <QUuid>
#include <QVBoxLayout>
#include <algorithm>
#include <limits>

namespace AegisNT {
using namespace MemoryRange;
namespace {
class ByteDelegate final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QWidget *createEditor(QWidget *parent, const QStyleOptionViewItem &, const QModelIndex &) const override {
        auto *edit = new QLineEdit(parent);
        edit->setMaxLength(2);
        edit->setValidator(new QRegularExpressionValidator(QRegularExpression("[0-9A-Fa-f]{2}"), edit));
        return edit;
    }
};
QString byteText(char c) { return QString::number(static_cast<unsigned char>(c), 16).rightJustified(2, '0').toUpper(); }
QString targetText(const Target &target) {
    return target.space == Space::Kernel ? TranslateText("Kernel") : QStringLiteral("PID %1").arg(target.pid);
}
bool record(const Transaction &tx, bool restored) {
    QDir dir(AegisRuntimeDirPath());
    if (!dir.mkpath("Data/Audit")) return false;
    const auto now = QDateTime::currentDateTimeUtc();
    QFile file(dir.filePath("Data/Audit/kernel-write-" + QDate::currentDate().toString("yyyyMMdd") + ".jsonl"));
    if (!file.open(QIODevice::WriteOnly | QIODevice::Append)) return false;
    int count = 0;
    for (const auto &c : tx.changes) count += int(c.after.size());
    const QJsonObject entry{{"id", tx.id}, {"createdUtc", now.toString(Qt::ISODate)}, {"pid", int64_t(tx.target.pid)},
        {"space", "Process"}, {"processCreated", QString::number(tx.created)}, {"address", hexAddress(tx.base + tx.changes.front().offset)},
        {"size", count}, {"verified", true}, {"rollback", restored}};
    const auto line = QJsonDocument(entry).toJson(QJsonDocument::Compact) + '\n';
    return file.write(line) == line.size() && file.flush();
}
}

MemoryRangeEditor::MemoryRangeEditor(KernelReader reader, QWidget *parent)
    : QWidget(parent), reader_(std::move(reader)) {
    auto *top = new QHBoxLayout(this);
    top->setContentsMargins(0, 0, 0, 0);
    space_ = new QComboBox; space_->setObjectName("MemorySpace");
    space_->addItems({"Process", "Kernel"});
    pid_ = new QLineEdit; pid_->setObjectName("MemoryPid");
    pid_->setPlaceholderText("Process ID"); pid_->setMaximumWidth(115);
    method_ = new QComboBox; method_->setObjectName("MemoryReadMethod");
    method_->addItem("Auto", 0); method_->addItem("MDL map", 1); method_->addItem("Direct map", 3);
    method_->setToolTip("Kernel read method"); method_->hide();
    first_ = new QLineEdit; first_->setObjectName("MemoryStart"); first_->setPlaceholderText("Start address (hex)");
    last_ = new QLineEdit; last_->setObjectName("MemoryEnd"); last_->setPlaceholderText("End address (hex, inclusive)");
    for (auto *edit : {first_, last_}) edit->setToolTip(edit->placeholderText());
    auto *read = new QPushButton("Read"); read->setObjectName("MemoryRead");
    top->addWidget(space_); top->addWidget(pid_); top->addWidget(method_);
    top->addWidget(first_, 1); top->addWidget(last_, 1); top->addWidget(read);

    viewer_ = new QWidget(parent);
    auto *layout = new QVBoxLayout(viewer_); layout->setContentsMargins(0, 0, 0, 0);
    auto *tools = new QHBoxLayout;
    auto addButton = [tools](const char *name, const char *label) {
        auto *button = new QPushButton(label); button->setObjectName(name); tools->addWidget(button); return button;
    };
    previous_ = addButton("MemoryPrevious", "Previous page"); next_ = addButton("MemoryNext", "Next page");
    tools->addStretch();
    assembly_ = addButton("MemoryDisassembly", "Disassembly");
    unlock_ = addButton("MemoryUnlock", "Unlock writing"); unlock_->setCheckable(true);
    unlock_->setToolTip("Only writable process data can be unlocked.");
    write_ = addButton("MemoryWrite", "Write"); rollback_ = addButton("MemoryRollback", "Rollback transaction...");
    layout->addLayout(tools);
    grid_ = new QTableWidget(0, 18); grid_->setObjectName("MemoryBytes");
    QStringList headers{"Address"};
    for (int i = 0; i < 16; ++i) headers << QString::number(i, 16).toUpper().rightJustified(2, '0');
    headers << "ASCII";
    grid_->setHorizontalHeaderLabels(headers); grid_->verticalHeader()->hide();
    grid_->setItemDelegate(new ByteDelegate(grid_));
    grid_->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    grid_->horizontalHeader()->setMinimumSectionSize(28);
    grid_->horizontalHeader()->setDefaultSectionSize(33);
    grid_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    grid_->horizontalHeader()->setSectionResizeMode(17, QHeaderView::Stretch);
    grid_->setAlternatingRowColors(true);
    layout->addWidget(grid_, 1);
    status_ = new QLabel; status_->setObjectName("MemoryStatus"); status_->setWordWrap(true); layout->addWidget(status_);

    window_ = new QDialog(this, Qt::Window); window_->setWindowTitle("Disassembly"); window_->resize(790, 500);
    auto *disLayout = new QVBoxLayout(window_);
    caption_ = new QLabel; disLayout->addWidget(caption_);
    machine_ = new QComboBox; machine_->addItems({"Select architecture", "x86", "x64"}); disLayout->addWidget(machine_);
    instructions_ = new QPlainTextEdit; instructions_->setObjectName("MemoryInstructions"); instructions_->setReadOnly(true);
    instructions_->setLineWrapMode(QPlainTextEdit::NoWrap); instructions_->setFont(grid_->font()); disLayout->addWidget(instructions_);
    connect(machine_, &QComboBox::currentIndexChanged, this, [this] { listing(); });
    connect(assembly_, &QPushButton::clicked, this, [this] {
        window_->show(); listing(); window_->raise(); window_->activateWindow();
    });
    connect(space_, &QComboBox::currentIndexChanged, this, [this] { inputsChanged(); });
    connect(method_, &QComboBox::currentIndexChanged, this, [this] { inputsChanged(); });
    for (auto *field : {pid_, first_, last_}) {
        connect(field, &QLineEdit::textChanged, this, [this] { inputsChanged(); });
        connect(field, &QLineEdit::returnPressed, this, [this] { readFirst(); });
    }
    connect(read, &QPushButton::clicked, this, [this] { readFirst(); });
    connect(previous_, &QPushButton::clicked, this, [this] { flip(false); });
    connect(next_, &QPushButton::clicked, this, [this] { flip(true); });
    connect(unlock_, &QPushButton::clicked, this, [this](bool checked) {
        if (!checked && !discard()) { unlock_->setChecked(true); return; }
        unlocked_ = checked && page_.writable.count(true);
        render();
    });
    connect(write_, &QPushButton::clicked, this, [this] { commit(false); });
    connect(rollback_, &QPushButton::clicked, this, [this] { commit(true); });
    connect(grid_, &QTableWidget::cellChanged, this, &MemoryRangeEditor::editByte);
    accepted_ = inputs();
    render();
}

bool MemoryRangeEditor::kernel() const { return space_->currentIndex() == 1; }
bool MemoryRangeEditor::processId(quint32 &pid) const { return !kernel() && parsePid(pid_->text(), pid); }
bool MemoryRangeEditor::startAddress(quint64 &address) const { return parseAddress(first_->text(), address); }
MemoryRangeEditor::Inputs MemoryRangeEditor::inputs() const {
    return {space_->currentIndex(), method_->currentIndex(), pid_->text(), first_->text(), last_->text()};
}
void MemoryRangeEditor::setInputs(const Inputs &v) {
    const QSignalBlocker b1(space_), b2(method_), b3(pid_), b4(first_), b5(last_);
    space_->setCurrentIndex(v.space); method_->setCurrentIndex(v.method); pid_->setText(v.pid);
    first_->setText(v.first); last_->setText(v.last);
}
bool MemoryRangeEditor::discard() {
    if (staged_ == page_.bytes) return true;
    QMessageBox box(QMessageBox::Question, TranslateText("Unsaved byte edits"),
                    TranslateText("Discard the edited bytes on this page?"), QMessageBox::NoButton, this);
    auto *keep = box.addButton(TranslateText("Keep editing"), QMessageBox::RejectRole);
    auto *drop = box.addButton(TranslateText("Discard edits"), QMessageBox::DestructiveRole);
    box.setDefaultButton(keep); box.exec();
    if (box.clickedButton() != drop) return false;
    staged_ = page_.bytes;
    return true;
}
void MemoryRangeEditor::inputsChanged() {
    if (inputs() == accepted_) return;
    if (!discard()) { setInputs(accepted_); return; }
    accepted_ = inputs(); ++revision_; ++request_;
    pid_->setVisible(!kernel()); method_->setVisible(kernel());
    { const QSignalBlocker block(machine_); machine_->setCurrentIndex(0); }
    page_ = {}; staged_.clear(); unlocked_ = false; prefixes_.clear();
    status_->clear(); render();
    if (onTargetChanged) onTargetChanged();
}
bool MemoryRangeEditor::openHit(quint32 pid, quint64 address, int width) {
    if (!pid || width < 1 || quint64(width - 1) > std::numeric_limits<quint64>::max() - address || !discard()) return false;
    setInputs({0, method_->currentIndex(), QString::number(pid), hexAddress(address), hexAddress(address + width - 1)});
    inputsChanged(); readFirst(); return true;
}
void MemoryRangeEditor::readFirst() {
    if (showViewer) showViewer();
    Target target; Range range;
    target.space = kernel() ? Space::Kernel : Space::Process;
    if (!kernel() && !processId(target.pid)) { status_->setText(TranslateText("Enter a valid non-zero target process ID.")); pid_->setFocus(); return; }
    if (!startAddress(range.first) || !parseAddress(last_->text(), range.last) || range.last < range.first) {
        status_->setText(TranslateText("Enter a valid inclusive hexadecimal address range.")); return;
    }
    if (!discard()) return;
    target.method = kernel() ? method_->currentData().toInt() : 0;
    prefixes_.clear();
    loadPage(target, range, range.first);
}
void MemoryRangeEditor::flip(bool forward) {
    if (page_.bytes.isEmpty() || !discard()) return;
    const auto base = page_.base;
    if (forward) {
        if (page_.range.last - base < PageSize) return;
        const auto prefix = prefixes_.value(base);
        const std::array<QByteArray, 2> tails{decode(page_, Machine::X86, prefix[0]).tail,
                                              decode(page_, Machine::X64, prefix[1]).tail};
        prefixes_.insert(base + PageSize, tails);
    } else if (base - page_.range.first < PageSize) return;
    loadPage(page_.target, page_.range, forward ? base + PageSize : base - PageSize);
}
void MemoryRangeEditor::loadPage(Target target, Range range, quint64 base, bool keepLock, QString notice) {
    const auto priorCreated = page_.created;
    const auto sequence = ++request_;
    unlocked_ = false; page_ = {}; staged_.clear(); render();
    status_->setText(TranslateText("Reading memory page..."));
    QPointer<MemoryRangeEditor> guard(this);
    bool started = StartBackgroundWork([guard, reader = reader_, target, range, base, priorCreated, sequence, keepLock, notice] {
        auto data = readPage(target, range, base, reader);
        QMetaObject::invokeMethod(qApp, [guard, sequence, priorCreated, keepLock, notice, data = std::move(data)]() mutable {
            if (!guard || guard->request_ != sequence) return;
            auto &self = *guard;
            if (priorCreated && priorCreated != data.created) self.prefixes_.clear();
            self.page_ = std::move(data); self.staged_ = self.page_.bytes;
            self.unlocked_ = keepLock && priorCreated == self.page_.created && self.page_.writable.count(true);
            const auto &p = self.page_;
            QString summary = TranslateText("%1 | %2 to %3 | %4 of %5 bytes read")
                .arg(targetText(p.target), hexAddress(p.base), hexAddress(p.base + (p.bytes.size() - 1)))
                .arg(p.readable.count(true)).arg(p.bytes.size());
            for (int i = 0; i < p.bytes.size();) {
                if (p.readable.testBit(i)) { ++i; continue; }
                const int first = i++;
                while (i < p.bytes.size() && !p.readable.testBit(i)) ++i;
                summary += "   " + TranslateText("Unreadable") + " " + hexAddress(p.base + first) + "–" + hexAddress(p.base + (i - 1));
            }
            if (p.error) summary += "   " + TranslateText("Error %1").arg(p.error);
            self.status_->setText(notice.isEmpty() ? summary : notice + "   " + summary);
            self.render();
        }, Qt::QueuedConnection);
    });
    if (!started) status_->setText(TranslateText("Memory reader is shutting down."));
}
void MemoryRangeEditor::buttons() {
    const bool loaded = !page_.bytes.isEmpty();
    previous_->setEnabled(loaded && page_.base != page_.range.first);
    next_->setEnabled(loaded && page_.range.last - page_.base >= PageSize);
    assembly_->setEnabled(page_.readable.count(true) > 0);
    unlock_->setEnabled(page_.writable.count(true) > 0); unlock_->setChecked(unlocked_);
    SetLocalizedText(unlock_, unlocked_ ? "Lock writing" : "Unlock writing");
    write_->setEnabled(unlocked_ && staged_ != page_.bytes);
    rollback_->setEnabled(unlocked_ && std::any_of(history_.cbegin(), history_.cend(), [this](const auto &tx) { return fits(tx, page_); }));
}
void MemoryRangeEditor::render() {
    const QSignalBlocker blocker(grid_);
    grid_->setRowCount(0);
    const int size = int(page_.bytes.size());
    grid_->setRowCount((size + 15) / 16);
    const auto add = [this](int row, int column, QString value, bool editable = false) {
        auto *cell = new QTableWidgetItem(value);
        cell->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | (editable ? Qt::ItemIsEditable : Qt::NoItemFlags));
        grid_->setItem(row, column, cell);
    };
    for (int start = 0; start < size; start += 16) {
        const int row = start / 16; add(row, 0, hexAddress(page_.base + start));
        QString ascii;
        for (int j = 0; j < 16; ++j) {
            const int pos = start + j;
            if (pos >= size) { add(row, j + 1, {}); continue; }
            const bool valid = page_.readable.testBit(pos);
            add(row, j + 1, valid ? byteText(staged_[pos]) : QStringLiteral("??"), unlocked_ && page_.writable.testBit(pos));
            const uchar c = uchar(page_.bytes[pos]);
            ascii += !valid ? QChar('?') : c >= 32 && c < 127 ? QChar(c) : QChar('.');
        }
        add(row, 17, ascii);
    }
    buttons(); listing();
}
void MemoryRangeEditor::editByte(int row, int column) {
    const int i = row * 16 + column - 1;
    if (!unlocked_ || column < 1 || column > 16 || i < 0 || i >= staged_.size() || !page_.writable.testBit(i)) return;
    auto *item = grid_->item(row, column);
    const auto text = item->text();
    quint64 n = 0;
    if (text.size() == 2 && parseAddress(text, n) && n <= 255) staged_[i] = char(n);
    const QSignalBlocker blocker(grid_);
    item->setText(byteText(staged_[i]));
    item->setForeground(staged_[i] == page_.bytes[i] ? QBrush() : palette().brush(QPalette::Link));
    buttons();
}
void MemoryRangeEditor::listing() {
    if (!window_->isVisible()) return;
    if (page_.bytes.isEmpty()) { caption_->clear(); instructions_->clear(); return; }
    caption_->setText(targetText(page_.target) + "   " + hexAddress(page_.base));
    Machine arch = page_.machine;
    machine_->setEnabled(arch == Machine::Unknown);
    const QSignalBlocker blocker(machine_);
    if (arch != Machine::Unknown) machine_->setCurrentIndex(arch == Machine::X64 ? 2 : 1);
    else arch = static_cast<Machine>(machine_->currentIndex());
    if (arch == Machine::Unknown) { instructions_->setPlainText(TranslateText("Select architecture")); return; }
    const auto prefix = prefixes_.value(page_.base);
    const auto lines = decode(page_, arch, prefix[arch == Machine::X64 ? 1 : 0]);
    QStringList text;
    for (const auto &line : lines.rows)
        text << hexAddress(line.address).leftJustified(20) + QString::fromLatin1(line.bytes.toHex(' ').toUpper()).leftJustified(47)
                    + (line.text == "Unreadable" || line.text == "Incomplete instruction" || line.text == "Invalid instruction"
                        ? TranslateText(line.text) : line.text);
    instructions_->setPlainText(text.join('\n'));
}
void MemoryRangeEditor::commit(bool rollback) {
    if (!unlocked_) return;
    Transaction tx{page_.target, page_.created, page_.base, {}, {}};
    int index = -1;
    if (rollback) {
        if (!discard()) return;
        render();
        QStringList choices; QVector<int> indices;
        for (int i = int(history_.size()) - 1; i >= 0; --i) {
            if (!fits(history_[i], page_)) continue;
            indices << i; choices << hexAddress(page_.base + history_[i].changes.first().offset) + "   " + history_[i].id;
        }
        if (choices.isEmpty()) return;
        bool ok = false;
        const auto choice = QInputDialog::getItem(this, TranslateText("Rollback transaction..."), TranslateText("Transaction"),
                                                   choices, 0, false, &ok);
        if (!ok || !unlocked_) return;
        index = indices[choices.indexOf(choice)]; tx = history_[index];
    } else {
        tx.changes = differences(page_, staged_);
        if (tx.changes.isEmpty()) return;
        tx.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    }
    const auto error = apply(page_, tx, rollback);
    QString notice = TranslateText(error);
    if (error.isEmpty()) {
        if (rollback) history_.removeAt(index);
        else {
            if (history_.size() == 128) history_.removeFirst();
            history_.append(tx);
        }
        notice = TranslateText(rollback ? "Rollback verified." : "Write verified.");
        if (!record(tx, rollback)) notice += " " + TranslateText("Could not append the memory audit record.");
    }
    prefixes_.erase(prefixes_.upperBound(page_.base), prefixes_.end());
    loadPage(page_.target, page_.range, page_.base, error.isEmpty(), notice);
}
} // namespace AegisNT
