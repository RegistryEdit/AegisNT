#pragma once
#include "SystemOperations.h"
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QSaveFile>
#include <QThread>
#include <QUuid>
#include <QSysInfo>
#include <deque>

namespace AegisNT {
class EventTimeline {
public:
    explicit EventTimeline(size_t Limit = 8192) : Capacity(qMax<size_t>(1, Limit)) {}
    void Push(QJsonObject Record) {
        std::lock_guard Lock(Mutex);
        Record["key"] = Session + ":" + QString::number(++Sequence);
        Record["sequence"] = QString::number(Sequence);
        Record["receivedUtc"] = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
        Bytes += QJsonDocument(Record).toJson(QJsonDocument::Compact).size();
        Records.push_back(std::move(Record));
        while (Records.size() > Capacity || (Bytes > (32 << 20) && Records.size() > 1)) {
            Bytes -= QJsonDocument(Records.front()).toJson(QJsonDocument::Compact).size(); Records.pop_front();
        }
    }
    QJsonArray ReadAfter(quint64 &Cursor) const {
        std::lock_guard Lock(Mutex); QJsonArray Out;
        if (!Records.empty()) {
            const auto First = Records.front().value("sequence").toString().toULongLong();
            if (Cursor + 1 < First) Out.append(QJsonObject{{"key", Session + ":gap:" + QString::number(Cursor + 1)},
                {"kind", "gap"}, {"from", QString::number(Cursor + 1)}, {"through", QString::number(First - 1)}, {"reason", "Local event retention exceeded"}});
        }
        for (const auto &R : Records) if (R.value("sequence").toString().toULongLong() > Cursor) Out.append(R);
        Cursor = Sequence; return Out;
    }
private:
    mutable std::mutex Mutex;
    std::deque<QJsonObject> Records;
    const size_t Capacity;
    const QString Session = QUuid::createUuid().toString(QUuid::WithoutBraces);
    quint64 Sequence = 0;
    qint64 Bytes = 0;
};
inline void RecordEventTimeline(std::weak_ptr<EventTimeline> Source, int Seconds, OperationTask &Task) {
    OperationItemResult R; R.Method = "monitor.record"; R.Stage = "Archive";
    if (Seconds < 1 || Seconds > 3600) { R.Detail = "Duration must be 1-3600 seconds"; Task.AddResult(R); return; }
    const QDir Directory(QDir(OperationLogDirectory()).filePath("Monitor"));
    if (!Directory.mkpath(".")) { R.Detail = "Cannot create monitor archive directory"; Task.AddResult(R); return; }
    R.FinalPath = Directory.filePath(QUuid::createUuid().toString(QUuid::WithoutBraces) + ".jsonl");
    QSaveFile File(R.FinalPath); if (!File.open(QIODevice::WriteOnly)) { R.Detail = File.errorString(); Task.AddResult(R); return; }
    auto Write = [&](const QJsonObject &O) { const auto B = QJsonDocument(O).toJson(QJsonDocument::Compact) + '\n'; return File.write(B) == B.size(); };
    bool Ok = Write({{"schemaVersion", 1}, {"kind", "start"}, {"domain", "monitor"},
        {"machine", QSysInfo::machineHostName()},
        {"startedUtc", QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)},
        {"coverage", "Events delivered to the monitor after source filters; receive sequence is local, source loss is recorded separately"}});
    quint64 Cursor = 0, Count = 0;
    for (int Tick = 0; Ok && Tick < Seconds * 4 && !Task.IsCancelled(); ++Tick) {
        const auto Timeline = Source.lock(); if (!Timeline) break;
        for (const auto &V : Timeline->ReadAfter(Cursor)) { Ok = Write(V.toObject()); if (!Ok) break; ++Count; }
        Task.SetCurrent(QString("%1 events archived, %2 / %3 seconds").arg(Count).arg(Tick / 4).arg(Seconds));
        QThread::msleep(250);
    }
    Ok = Ok && Write({{"kind", "end"}, {"cancelled", Task.IsCancelled()}, {"events", QString::number(Count)},
        {"lastSequence", QString::number(Cursor)}, {"finishedUtc", QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)}});
    R.Succeeded = Ok && File.commit(); R.State = R.Succeeded ? "Archived" : "Failed";
    R.Detail = R.Succeeded ? "Delivered events retained, including local retention gaps and reported source loss" : File.errorString();
    R.Data["events"] = QString::number(Count); Task.AddResult(R);
}
}
