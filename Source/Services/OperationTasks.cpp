#include "OperationTasks.h"
#include "../Core/Runtime/RuntimePaths.h"
#include "../Core/Runtime/PerformancePolicy.h"
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QSet>
#include <QUuid>
#include <exception>

namespace AegisNT {
QString ValidateOperationSelection(const OperationSpec &Spec, const OperationSelection &Selection) {
    for (const auto &Mode : Spec.Modes) {
        if (Mode.Id != Selection.ModeId) continue;
        if (!Mode.Available) return Mode.UnavailableReason.isEmpty() ? "Mode unavailable" : Mode.UnavailableReason;
        for (const auto &Field : Mode.Parameters) {
            if (Field.Required && Selection.Parameters.value(Field.Id).toString().trimmed().isEmpty())
                return Field.Label + ": required";
            if (!Field.Choices.isEmpty() && !Field.Choices.contains(Selection.Parameters.value(Field.Id).toString()))
                return Field.Label + ": select an available value";
        }
        return {};
    }
    return "Select an operation mode";
}
QJsonObject OperationItemResult::ToJson() const {
    return {{"target", Target}, {"method", Method}, {"stage", Stage}, {"state", State},
            {"detail", Detail}, {"finalPath", FinalPath}, {"win32Error", static_cast<qint64>(Win32Error)},
            {"ntStatus", static_cast<qint64>(NtStatus)}, {"succeeded", Succeeded}, {"data", Data}};
}
QJsonObject OperationTaskSnapshot::ToJson() const {
    QJsonArray Items;
    for (const auto &Item : Results) Items.append(Item.ToJson());
    return {{"schemaVersion", 1}, {"id", Id}, {"title", Title}, {"createdUtc", CreatedUtc},
            {"state", State}, {"current", Current}, {"total", Total}, {"completed", Completed}, {"failed", Failed},
            {"request", Request}, {"canCancel", CanCancel}, {"retainedResults", Items.size()}, {"logError", LogError}, {"results", Items}};
}
QString OperationLogDirectory() {
    return QDir(AegisRuntimeDirPath()).filePath("Data/Operations");
}
OperationTask::OperationTask(const QString &Title) {
    Value.Id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    Value.Title = Title;
    Value.State = "Running";
    Value.CreatedUtc = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    AppendLog({{"event", "started"}, {"task", Value.ToJson()}});
}
OperationTask::OperationTask(OperationTaskSnapshot Archived) : Value(std::move(Archived)) {}
void OperationTask::SetCancelHandler(std::function<void()> Handler, bool Available) {
    std::lock_guard Lock(Mutex); CancelHandler = std::move(Handler); Value.CanCancel = Available;
    // 关闭请求可能在本任务仍排队于线程池中时到达。
    if (Cancelled.load() && CancelHandler) CancelHandler();
}
void OperationTask::Cancel() {
    std::lock_guard Lock(Mutex);
    if (Value.State != "Running" || !Value.CanCancel || Cancelled.exchange(true)) return;
    // 回调仅发出协作停止信号。信号执行期间，任务完成/处理器移除
    // 不得与模块卸载发生竞态。
    if (CancelHandler) CancelHandler();
}
void OperationTask::SetRequest(const QJsonObject &Request) {
    std::lock_guard Lock(Mutex); Value.Request = Request;
    AppendLog({{"event", "request"}, {"request", Request}});
}
void OperationTask::AppendLog(const QJsonObject &Record) {
    QDir Directory(OperationLogDirectory());
    if (!Directory.mkpath(".")) { Value.LogError = "Cannot create operation log directory"; return; }
    QFile File(Directory.filePath(Value.Id + ".jsonl"));
    const QByteArray Line = QJsonDocument(Record).toJson(QJsonDocument::Compact) + '\n';
    if (!File.open(QIODevice::WriteOnly | QIODevice::Append) || File.write(Line) != Line.size())
        Value.LogError = File.errorString();
}
void OperationTask::SetTotal(int Count) { std::lock_guard Lock(Mutex); Value.Total = Count; }
void OperationTask::SetCurrent(const QString &Target) { std::lock_guard Lock(Mutex); Value.Current = Target; }
void OperationTask::AddResult(OperationItemResult Result) {
    std::lock_guard Lock(Mutex);
    AppendLog({{"event", "item"}, {"result", Result.ToJson()}});
    ++Value.Completed;
    if (!Result.Succeeded) ++Value.Failed;
    if (Value.Results.size() >= 10000) Value.Results.removeFirst();
    Value.Results.append(std::move(Result));
}
void OperationTask::Finish() {
    std::lock_guard Lock(Mutex);
    Value.State = IsCancelled() ? "Cancelled" : Value.Failed ? "Completed with errors" : "Completed";
    Value.Current.clear();
    CancelHandler = {};
    AppendLog({{"event", "finished"}, {"state", Value.State}, {"total", Value.Total}, {"completed", Value.Completed}, {"failed", Value.Failed}});
}
OperationTaskSnapshot OperationTask::Snapshot() const { std::lock_guard Lock(Mutex); return Value; }
namespace {
std::mutex TasksMutex;
QVector<std::shared_ptr<OperationTask>> Tasks;
bool TasksShuttingDown = false;
void LoadHistory() {
    if (TasksShuttingDown) return;
    static bool Loaded = false;
    if (Loaded) return;
    Loaded = true;
    OperationWorkerPool()->start([] {
    QVector<std::shared_ptr<OperationTask>> Archived;
    const auto Files = QDir(OperationLogDirectory()).entryInfoList({"*.jsonl"}, QDir::Files, QDir::Time);
    // 限制内存归档的大小。所有较早日志仍保存在磁盘上。
    for (int I = qMin(100, static_cast<int>(Files.size())) - 1; I >= 0; --I) {
        QFile File(Files[I].absoluteFilePath());
        if (!File.open(QIODevice::ReadOnly)) continue;
        OperationTaskSnapshot S;
        bool Invalid = false;
        while (!File.atEnd()) {
            const QByteArray Line = File.readLine(16 * 1024 * 1024);
            QJsonParseError Error{};
            const auto Record = QJsonDocument::fromJson(Line, &Error).object();
            if (Error.error != QJsonParseError::NoError) { Invalid = true; break; }
            const auto Event = Record.value("event").toString();
            if (Event == "started") {
                const auto Meta = Record.value("task").toObject();
                S.Id = Meta.value("id").toString(); S.Title = Meta.value("title").toString();
                S.CreatedUtc = Meta.value("createdUtc").toString(); S.State = "Interrupted";
            } else if (Event == "request") S.Request = Record.value("request").toObject();
            else if (Event == "item") {
                const auto R = Record.value("result").toObject(); OperationItemResult Item;
                Item.Target = R.value("target").toString(); Item.Method = R.value("method").toString();
                Item.Stage = R.value("stage").toString(); Item.State = R.value("state").toString();
                Item.Detail = R.value("detail").toString(); Item.FinalPath = R.value("finalPath").toString();
                Item.Win32Error = static_cast<quint32>(R.value("win32Error").toInteger());
                Item.NtStatus = static_cast<qint32>(R.value("ntStatus").toInteger());
                Item.Succeeded = R.value("succeeded").toBool(); Item.Data = R.value("data").toObject();
                ++S.Completed; if (!Item.Succeeded) ++S.Failed;
                if (S.Results.size() >= 1000) S.Results.removeFirst();
                S.Results.append(std::move(Item));
            } else if (Event == "finished") {
                S.State = Record.value("state").toString(); S.Total = Record.value("total").toInt();
            }
        }
        if (Invalid) { S.State = "Interrupted"; S.LogError = "Incomplete or invalid log tail; preceding results recovered"; }
        S.CanCancel = false;
        if (!S.Id.isEmpty() && S.Id == Files[I].baseName()) Archived.append(std::make_shared<OperationTask>(std::move(S)));
    }
    std::lock_guard Lock(TasksMutex);
    QSet<QString> Live;
    for (const auto &Task : Tasks) Live.insert(Task->Snapshot().Id);
    QVector<std::shared_ptr<OperationTask>> Merged;
    for (const auto &Task : Archived) if (!Live.contains(Task->Snapshot().Id)) Merged.append(Task);
    Merged.append(Tasks); Tasks = std::move(Merged);
    });
}
}
std::shared_ptr<OperationTask> SubmitOperation(const QString &Title, OperationWork Work) {
    auto Task = std::make_shared<OperationTask>(Title);
    { std::lock_guard Lock(TasksMutex);
      if (TasksShuttingDown) { Task->Cancel(); Task->Finish(); return Task; }
      LoadHistory();
      // 新建日志可能已在首次加载时被发现。
      for (int I = Tasks.size() - 1; I >= 0; --I) if (Tasks[I]->Snapshot().Id == Task->Snapshot().Id) Tasks.removeAt(I);
      Tasks.append(Task);
    OperationWorkerPool()->start([Task, Work = std::move(Work)] {
        if (Task->IsCancelled()) {
            Task->Finish();
            return;
        }
        try { Work(*Task); }
        catch (const std::exception &Error) {
            OperationItemResult Result; Result.Stage = "Task"; Result.State = "Failed";
            Result.Detail = QString::fromUtf8(Error.what()); Task->AddResult(std::move(Result));
        }
        catch (...) { OperationItemResult Result; Result.Stage = "Task"; Result.State = "Failed";
            Result.Detail = "Unexpected task exception"; Task->AddResult(std::move(Result)); }
        Task->Finish();
    }); }
    return Task;
}
void ShutdownOperationTasks() {
    QVector<std::shared_ptr<OperationTask>> Active;
    { std::lock_guard Lock(TasksMutex); TasksShuttingDown = true; Active = Tasks; }
    for (const auto &Task : Active) Task->Cancel();
    OperationWorkerPool()->waitForDone();
}
QVector<std::shared_ptr<OperationTask>> OperationTasks() { std::lock_guard Lock(TasksMutex); LoadHistory(); return Tasks; }
QString ExportOperationLog(const QString &Id, const QString &Destination) {
    if (QUuid(Id).isNull()) return "Invalid task ID";
    QFile Source(QDir(OperationLogDirectory()).filePath(Id + ".jsonl")); QSaveFile Output(Destination);
    if (!Source.open(QIODevice::ReadOnly)) return Source.errorString();
    if (!Output.open(QIODevice::WriteOnly)) return Output.errorString();
    while (!Source.atEnd()) {
        const auto Chunk = Source.read(1024 * 1024);
        if (Chunk.isEmpty() && Source.error() != QFileDevice::NoError) return Source.errorString();
        if (Output.write(Chunk) != Chunk.size()) return Output.errorString();
    }
    return Output.commit() ? QString() : Output.errorString();
}
}
