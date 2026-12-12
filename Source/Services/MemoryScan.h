#pragma once
#include "OperationTasks.h"
#include <QByteArray>
#include <QVector>

namespace AegisNT {
struct MemoryScanHit {
    quint64 Address = 0, RegionBase = 0;
    quint32 Protect = 0, Type = 0;
    QByteArray Bytes;
};
struct MemoryScanSnapshot {
    quint32 Pid = 0;
    quint64 Created = 0;
    int Width = 0;
    QVector<MemoryScanHit> Hits;
};
struct MemoryScanResult {
    MemoryScanSnapshot Snapshot;
    quint64 BytesRead = 0;
    int Unreadable = 0;
    bool Truncated = false;
    QString Error;
};
bool ParseMemoryPattern(const QString &Text, QVector<int> &Pattern, QString &Error);
bool MemoryPatternMatches(const QByteArray &Bytes, const QVector<int> &Pattern);
MemoryScanResult ScanProcessMemory(quint32 Pid, const QString &Mode, const QString &Pattern,
                                   const MemoryScanSnapshot &Previous, OperationTask &Task);
}
