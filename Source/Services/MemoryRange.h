#pragma once

#include <QBitArray>
#include <QByteArray>
#include <QString>
#include <QVector>
#include <functional>

namespace AegisNT::MemoryRange {
constexpr int PageSize = 4096;
enum class Space { Process, Kernel };
enum class Machine { Unknown, X86, X64 };

struct Target {
    Space space = Space::Process;
    quint32 pid = 0;
    int method = 0;
    bool operator==(const Target &) const = default;
};
struct Range {
    quint64 first = 0, last = 0;
    int lengthAt(quint64 address) const;
    bool operator==(const Range &) const = default;
};
bool parseAddress(QString text, quint64 &address);
bool parsePid(const QString &text, quint32 &pid);
QString hexAddress(quint64 address);

struct Snapshot {
    Target target;
    Range range;
    quint64 base = 0, created = 0;
    Machine machine = Machine::Unknown;
    QByteArray bytes;
    QBitArray readable, writable;
    unsigned long error = 0;
};
using KernelReader = std::function<int(quint64, char *, int, int, unsigned long &)>;
Snapshot readPage(Target target, Range range, quint64 base, const KernelReader &reader);

struct Change {
    int offset;
    QByteArray before, after;
};
struct Transaction {
    Target target;
    quint64 created, base;
    QVector<Change> changes;
    QString id;
};
QVector<Change> differences(const Snapshot &page, const QByteArray &edited);
bool fits(const Transaction &tx, const Snapshot &page);
// Returns an empty string on success, or a translatable error on failure.
QString apply(const Snapshot &page, const Transaction &tx, bool restore);

struct Instruction {
    quint64 address;
    QByteArray bytes;
    QString text;
};
struct Listing {
    QVector<Instruction> rows;
    QByteArray tail;
};
Listing decode(const Snapshot &page, Machine machine, const QByteArray &prefix);
}
