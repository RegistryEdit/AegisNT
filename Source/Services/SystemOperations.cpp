#include "SystemOperations.h"
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QSaveFile>
#include <QJsonDocument>
#include <QSysInfo>
#include <QUuid>
#include <QMap>
#include <QRegularExpression>
#include <QFileInfo>
#include <QThread>

namespace AegisNT {
void EnrichPageEvidence(QJsonObject &E, OperationTask *Task) {
    const auto Domain = E.value("domain").toString();
    auto Records = E.value("records").toArray();
    if (Domain == "hotkeys") {
        const auto Windows = SystemDetail::Windows(Task);
        for (int I = 0; I < Records.size(); ++I) {
            auto Row = Records[I].toObject(); const auto Pid = Row.value("fields").toObject().value("PID").toString().toUInt();
            QJsonArray Related;
            if (Pid) for (const auto &V : Windows) if (V.toObject().value("pid").toInteger() == Pid) Related.append(V);
            Row["processWindows"] = Related;
            Row["correlation"] = "Same PID observed at correlation time; registration-to-window ownership is not established";
            Records[I] = Row;
        }
    } else if (QStringList{"driver", "table", "callback", "hook", "kernelinspector", "kernelresearch"}.contains(Domain)) {
        const auto Modules = SystemDetail::KernelImages(Task); E["kernelImages"] = Modules;
        for (int I = 0; I < Records.size(); ++I) {
            if (Task && Task->IsCancelled()) break;
            auto Row = Records[I].toObject(); QJsonObject Owners; const auto Fields = Row.value("fields").toObject();
            for (auto F = Fields.begin(); F != Fields.end(); ++F) {
                const auto Text = F.value().toString().trimmed();
                if (!Text.startsWith("0x", Qt::CaseInsensitive) || !F.key().contains(QRegularExpression("address|base|routine|handler|callback|target", QRegularExpression::CaseInsensitiveOption))) continue;
                bool Ok = false; const auto Address = Text.toULongLong(&Ok, 16); if (!Ok || !Address) continue;
                QJsonObject Owner{{"address", Text}, {"state", "Unresolved"}};
                for (const auto &V : Modules) {
                    const auto M = V.toObject(); const auto Base = M.value("base").toString().toULongLong(), Size = quint64(M.value("size").toInteger());
                    if (Base && Address >= Base && Address - Base < Size) { Owner["state"] = "Within loaded image"; Owner["path"] = M.value("path"); Owner["rva"] = QString::number(Address - Base); break; }
                }
                Owners[F.key()] = Owner;
            }
            Row["addressProvenance"] = Owners; Records[I] = Row;
        }
        E["provenancePolicy"] = "Address range ownership at capture time; not signature or integrity attestation";
    }
    E["records"] = Records;
}
QJsonObject CollectSystemSnapshot(const QString &Domain, const QVariantMap &Parameters, OperationTask *Task) {
    QJsonArray Records;
    if (Domain == "process") Records = SystemDetail::Processes(Task);
    else if (Domain == "thread") Records = SystemDetail::Threads(Parameters, Task);
    else if (Domain == "window") Records = SystemDetail::Windows(Task);
    else if (Domain == "service") Records = SystemDetail::Services(Task, Parameters.value("service").toString());
    else if (Domain == "registry") Records = SystemDetail::Registry(Parameters, Task);
    else if (Domain == "handle") Records = SystemDetail::Handles(Parameters, Task);
    else if (Domain == "network") Records = SystemDetail::FirewallRules();
    else if (Domain == "memory") Records = SystemDetail::MemoryRegions(Parameters, Task);
    else if (Domain == "diagnostics") Records = SystemDetail::Diagnostics();
    else Records.append(QJsonObject{{"key", "source"}, {"error", "Unsupported native collector"}});
    return {{"schemaVersion", 2}, {"domain", Domain}, {"machine", QSysInfo::machineHostName()},
        {"capturedUtc", QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)},
        {"parameters", QJsonObject::fromVariantMap(Parameters)}, {"cancelled", Task && Task->IsCancelled()},
        {"records", Records}};
}
QJsonObject CompareSystemSnapshots(const QJsonObject &Before, const QJsonObject &After) {
    if (!Before.value("records").isArray() || !After.value("records").isArray())
        return {{"error", "Select snapshots containing records, not a diff report"}};
    if (Before.value("domain") != After.value("domain") || Before.value("machine") != After.value("machine"))
        return {{"error", "Snapshot domain or machine mismatch"}};
    if (Before.value("parameters") != After.value("parameters"))
        return {{"error", "Snapshot query/view parameters differ"}};
    if (Before.contains("replayPattern") || After.contains("replayPattern"))
        return {{"error", "A replay result is a filtered report; select original snapshots as comparison baselines"}};
    QMap<QString, QJsonObject> Old, New;
    QStringList Warnings;
    auto Index = [&Warnings](const QJsonArray &Rows, QMap<QString, QJsonObject> &Map) {
        for (const auto &Item : Rows) {
            const auto Record = Item.toObject(); const QString Key = Record.value("key").toString();
            if (Key.isEmpty() || Map.contains(Key)) { Warnings.append("Missing or duplicate identity: " + Key); continue; }
            Map.insert(Key, Record);
        }
    };
    Index(Before.value("records").toArray(), Old); Index(After.value("records").toArray(), New);
    QJsonArray Added, Removed, Modified;
    for (auto I = Old.cbegin(); I != Old.cend(); ++I) {
        if (!New.contains(I.key())) Removed.append(I.value());
        else if (New[I.key()] != I.value()) Modified.append(QJsonObject{{"key", I.key()}, {"before", I.value()}, {"after", New[I.key()]}});
    }
    for (auto I = New.cbegin(); I != New.cend(); ++I) if (!Old.contains(I.key())) Added.append(I.value());
    return {{"schemaVersion", 2}, {"domain", Before.value("domain")}, {"machine", Before.value("machine")},
        {"beforeUtc", Before.value("capturedUtc")}, {"afterUtc", After.value("capturedUtc")},
        {"added", Added}, {"removed", Removed}, {"modified", Modified}, {"warnings", QJsonArray::fromStringList(Warnings)}};
}
QString WriteSystemArtifact(const QString &Domain, const QJsonObject &Document, QString *Error) {
    QString Safe = Domain; Safe.remove(QRegularExpression("[^A-Za-z0-9_-]"));
    QDir Dir(QDir(OperationLogDirectory()).filePath("Snapshots/" + Safe));
    if (Safe.isEmpty() || !Dir.mkpath(".")) { if (Error) *Error = "Cannot create snapshot directory"; return {}; }
    const QString Path = Dir.filePath(QDateTime::currentDateTimeUtc().toString("yyyyMMdd-HHmmss-zzz") + "-" + QUuid::createUuid().toString(QUuid::WithoutBraces) + ".json");
    QSaveFile File(Path); const auto Bytes = QJsonDocument(Document).toJson();
    if (!File.open(QIODevice::WriteOnly) || File.write(Bytes) != Bytes.size() || !File.commit()) {
        if (Error) *Error = File.errorString(); return {};
    }
    return Path;
}
QJsonObject ReadSystemArtifact(const QString &Path, QString *Error) {
    QFile File(Path);
    if (!File.open(QIODevice::ReadOnly) || File.size() > 128 * 1024 * 1024) { if (Error) *Error = "Cannot read snapshot (128 MiB limit): " + File.errorString(); return {}; }
    const QByteArray Bytes = File.readAll();
    if (Path.endsWith(".jsonl", Qt::CaseInsensitive)) {
        QJsonArray Records; QJsonObject Header; bool Finished = false;
        for (const auto &Line : Bytes.split('\n')) {
            if (Line.trimmed().isEmpty()) continue;
            QJsonParseError Parse{}; const auto V = QJsonDocument::fromJson(Line, &Parse);
            if (Parse.error != QJsonParseError::NoError || !V.isObject()) { if (Error) *Error = "Invalid event archive line"; return {}; }
            const auto R = V.object();
            if (Header.isEmpty()) {
                if (R.value("kind") != "start" || R.value("domain") != "monitor" || R.value("schemaVersion").toInt() != 1) { if (Error) *Error = "Not a monitor event archive"; return {}; }
                Header = R; continue;
            }
            if (Finished) { if (Error) *Error = "Unexpected data after event archive footer"; return {}; }
            if (R.value("kind") == "end") { Finished = true; continue; }
            Records.append(R);
        }
        if (Header.isEmpty() || !Finished) { if (Error) *Error = "Incomplete event archive"; return {}; }
        return {{"schemaVersion", 2}, {"domain", "monitor"}, {"machine", Header.value("machine")},
            {"capturedUtc", Header.value("startedUtc")}, {"parameters", QJsonObject{{"source", "deliveredEvents"}}}, {"records", Records}, {"archiveSource", Path}};
    }
    QJsonParseError Parse{}; const auto Document = QJsonDocument::fromJson(Bytes, &Parse);
    if (Parse.error != QJsonParseError::NoError || !Document.isObject() || Document.object().value("schemaVersion").toInt() != 2) {
        if (Error) *Error = "Invalid snapshot schema"; return {};
    }
    return Document.object();
}
OperationSpec DescribeSystemOperation(const QString &Domain, bool Chinese) {
    auto Text = [Chinese](const char *En, const char *Zh) { return QString::fromUtf8(Chinese ? Zh : En); };
    OperationSpec Spec{"system." + Domain, Domain + Text(" tools", "扩展工具"), Text("Execute", "执行"), {}, {}};
    if (Chinese) {
        const QMap<QString, QString> Names{{"process", "进程"}, {"thread", "线程"}, {"handle", "句柄"}, {"memory", "内存"}, {"registry", "注册表"},
            {"service", "服务"}, {"network", "网络"}, {"window", "窗口"}, {"disk", "磁盘"}, {"diagnostics", "诊断"}, {"monitor", "监控"}};
        Spec.Title = Names.value(Domain, Domain) + "扩展工具";
    }
    QVector<OperationParameter> Query;
    if (Domain == "registry") {
        Query = {{"path", Text("Registry path", "注册表路径"), "HKCU\\Software", false, true, "HKCU\\Software"},
                 {"view", Text("Registry view", "注册表视图"), {}, false, true, "64", {"32", "64"}},
                 {"search", Text("Search keys, value names and data", "搜索键名、值名和数据"), {}, false, false, {}}};
    } else if (Domain == "service") Query = {{"service", Text("Service name (empty = all)", "服务名称（留空为全部）"), {}, false, false, {}}};
    else if (Domain == "handle") Query = {{"pid", "PID (0 = all)", "0", false, true, "0"}, {"search", Text("Name filter", "名称筛选"), {}, false, false, {}}};
    else if (Domain == "memory") Query = {{"pid", "Process ID", {}, false, true, {}}};
    else if (Domain == "thread") Query = {{"pid", "PID (0 = all)", "0", false, true, "0"}};
    Spec.Modes.append({"capture", Text("Capture / inspect", "采集与检查"), Text("Persist a timestamped snapshot including source errors.", "保存带时间与来源错误的快照。"), true, {}, Query});
    auto CompareFields = Query;
    CompareFields.append({"baseline", Text("Baseline JSON path", "基线 JSON 路径"), {}, false, true, {}});
    Spec.Modes.append({"compare", Text("Compare with baseline", "与基线比较"), Text("Capture current state; report added, removed and modified identities.", "采集当前状态，按对象身份报告新增、消失和变化。"), true, {}, CompareFields});
    Spec.Modes.append({"history", Text("Snapshot history", "快照历史"), Text("List saved snapshots and paths.", "列出已保存快照及其路径。"), true, {}, {}});
    if (Domain == "process" || Domain == "thread" || Domain == "handle" || Domain == "memory") {
        auto Fields = Query;
        Fields.append({"interval", Text("Sample interval ms (500-60000)", "采样间隔毫秒（500-60000）"), {}, false, true, "2000"});
        Fields.append({"samples", Text("Samples (1-3600)", "采样次数（1-3600）"), {}, false, true, "30"});
        Spec.Modes.append({"watch", Text("Resource / lifetime history", "资源与生命周期连续记录"), Text("Capture timestamped samples and differences; cancel from the progress notice.", "记录连续快照及差异，可在任务中心取消。"), true, {}, Fields});
    }
    if (Domain == "registry") {
        Spec.Modes.append({"restore", Text("Import / restore registry snapshot", "导入与恢复注册表快照"), Text("Back up current state; merge values and restore security. Existing unrelated values are retained.", "先备份当前状态，再恢复值与安全描述符，保留无关值。"), true, {},
            {{"input", Text("Snapshot JSON path", "快照 JSON 路径"), {}, false, true, {}}, {"security", Text("Restore DACL and owner", "恢复 DACL 和所有者"), {}, true, false, false}}});
    } else if (Domain == "service") {
        Spec.Modes.append({"configure", Text("Configure startup / recovery", "配置启动与故障恢复"), Text("Save a backup before applying configuration.", "变更前保存原配置备份。"), true, {},
            {{"service", "Service", {}, false, true, {}}, {"start", "Start type (2 auto / 3 demand / 4 disabled)", {}, false, true, "3"},
             {"delayed", Text("Delayed automatic start", "延迟自动启动"), {}, true, false, false},
             {"restartDelay", Text("Restart on failure: delay ms (-1 = unchanged)", "失败后重启延迟毫秒（-1 为不修改）"), {}, false, true, "-1"}}});
        Spec.Modes.append({"restore", Text("Restore startup / recovery", "恢复启动与故障恢复配置"), Text("Back up current settings, then restore startup type, delay and failure actions from a single-service snapshot.", "备份当前配置，再恢复单服务快照中的启动类型、延迟启动和故障恢复动作。"), true, {}, {{"input", "Snapshot JSON path", {}, false, true, {}}}});
    } else if (Domain == "network") {
        Spec.Modes.append({"configure", Text("Add / edit / enable rule", "新增、编辑或启停规则"), Text("AegisNT application, port and CIDR rules. Enter an existing ID to replace it; clear Enabled to disable.", "支持应用程序、本地端口、远程端口和 CIDR；填写已有 ID 编辑，取消启用复选框可停用。"), true, {},
            {{"id", "Rule ID (empty = new)", {}, false, false, {}}, {"name", "Name", {}, false, true, {}},
             {"enabled", "Enabled", {}, true, false, true}, {"action", "Action", {}, false, true, "block", {"block", "permit"}},
             {"protocol", "Protocol", {}, false, true, "tcp", {"any", "tcp", "udp"}},
             {"direction", "Direction", {}, false, true, "both", {"both", "out", "in"}},
             {"application", "Application path (empty = all)", {}, false, false, {}},
             {"localPort", "Local port (0 = any)", {}, false, true, "0"}, {"remotePort", "Remote port (0 = any)", {}, false, true, "0"},
             {"cidr", "Remote CIDR (empty = any)", "192.0.2.0/24 or 2001:db8::/32", false, false, {}}}});
        Spec.Modes.append({"remove", Text("Remove rule", "删除规则"), Text("Remove the selected AegisNT managed rule ID.", "删除指定 ID 的 AegisNT 托管规则。"), true, {}, {{"id", "Rule ID", {}, false, true, {}}}});
        Spec.Modes.append({"import", Text("Import rule snapshot", "导入规则快照"), Text("Back up current managed rules and replace them atomically from the selected snapshot.", "备份当前托管规则后，从所选快照事务性替换。"), true, {}, {{"input", "Snapshot JSON path", {}, false, true, {}}}});
    } else if (Domain == "disk") {
        Spec.Modes[0].Available = Spec.Modes[1].Available = false;
        Spec.Modes[0].UnavailableReason = Spec.Modes[1].UnavailableReason = Text("Use a range export below", "请选择下面的范围导出");
        Spec.Modes.append({"range", Text("Export range / SHA-256", "导出范围与 SHA-256"), Text("Read an aligned disk or file range. Cancellation leaves no partial output.", "读取对齐的磁盘或文件范围；取消时撤销未完成的输出。"), true, {},
            {{"path", Text("Source (physical disk or file)", "源（物理磁盘或文件）"), "\\\\.\\PhysicalDrive0", false, true, {}},
             {"offset", "Offset bytes", "0", false, true, "0"}, {"length", "Length bytes (max 1 GiB)", "4096", false, true, "4096"},
             {"output", "Output file", {}, false, true, {}}, {"baseline", Text("Optional baseline file to compare", "可选的基线文件"), {}, false, false, {}}}});
    }
    return Spec;
}
void ExecuteSystemOperation(const QString &Domain, const OperationSelection &S, OperationTask &Task, const QJsonObject &PageEvidence) {
    Task.SetRequest({{"operation", "system." + Domain}, {"mode", S.ModeId}, {"parameters", QJsonObject::fromVariantMap(S.Parameters)}});
    if (Domain == "network" && (S.ModeId == "configure" || S.ModeId == "remove" || S.ModeId == "import")) { Task.AddResult(SystemDetail::ManageFirewall(S, Task)); return; }
    if (Domain == "service" && (S.ModeId == "configure" || S.ModeId == "restore")) { Task.AddResult(SystemDetail::ConfigureService(S, Task)); return; }
    if (Domain == "registry" && S.ModeId == "restore") { Task.AddResult(SystemDetail::RestoreRegistry(S, Task)); return; }
    if (Domain == "disk" && S.ModeId == "range") { Task.AddResult(SystemDetail::ExportDiskRange(S, Task)); return; }
    OperationItemResult R; R.Target = Domain; R.Method = S.ModeId; R.Stage = "Snapshot";
    if (S.ModeId == "watch") {
        bool A = false, B = false;
        const int Interval = S.Parameters.value("interval").toString().toInt(&A), Samples = S.Parameters.value("samples").toString().toInt(&B);
        if (!A || !B || Interval < 500 || Interval > 60000 || Samples < 1 || Samples > 3600) { R.Detail = "Invalid sampling interval/count"; Task.AddResult(R); return; }
        QVariantMap Query = S.Parameters; Query.remove("interval"); Query.remove("samples"); Task.SetTotal(Samples);
        QJsonObject Previous;
        for (int I = 0; I < Samples && !Task.IsCancelled(); ++I) {
            Task.SetCurrent(QString("Sample %1 / %2").arg(I + 1).arg(Samples));
            const auto Current = CollectSystemSnapshot(Domain, Query, &Task); if (Task.IsCancelled()) break;
            QString Error; R = {}; R.Target = Domain; R.Method = "watch"; R.Stage = "Sample";
            R.FinalPath = WriteSystemArtifact(Domain, Current, &Error); R.Succeeded = !R.FinalPath.isEmpty(); R.Detail = Error;
            int SourceErrors = 0;
            for (const auto &Record : Current.value("records").toArray()) if (Record.toObject().contains("error")) ++SourceErrors;
            R.Data["sourceErrors"] = SourceErrors;
            if (SourceErrors) { R.Succeeded = false; R.Detail = "Snapshot contains source errors; consult saved records"; }
            R.Data["sample"] = I + 1; R.Data["capturedUtc"] = Current.value("capturedUtc");
            if (!Previous.isEmpty()) {
                const auto Diff = CompareSystemSnapshots(Previous, Current);
                R.Data["diff"] = WriteSystemArtifact(Domain, Diff, &Error);
                R.Data["added"] = Diff.value("added").toArray().size(); R.Data["removed"] = Diff.value("removed").toArray().size();
                R.Data["modified"] = Diff.value("modified").toArray().size();
                if (Diff.contains("error") || R.Data.value("diff").toString().isEmpty()) { R.Succeeded = false; R.Detail = Error.isEmpty() ? Diff.value("error").toString() : Error; }
            }
            R.State = R.Succeeded ? "Saved" : "Failed"; Task.AddResult(R); Previous = Current;
            if (I + 1 < Samples) for (int Wait = 0; Wait < Interval && !Task.IsCancelled(); Wait += 50) QThread::msleep(qMin(50, Interval - Wait));
        }
        return;
    }
    if (S.ModeId == "history") {
        QJsonArray Entries;
        const QDir Dir(QDir(OperationLogDirectory()).filePath("Snapshots/" + Domain));
        for (const auto &F : Dir.entryInfoList({"*.json"}, QDir::Files, QDir::Time)) {
            if (Task.IsCancelled()) break;
            Entries.append(QJsonObject{{"path", F.absoluteFilePath()}, {"bytes", F.size()}, {"modifiedUtc", F.lastModified().toUTC().toString(Qt::ISODate)}});
        }
        R.Data["snapshots"] = Entries; R.Succeeded = true; R.State = "Listed"; Task.AddResult(R); return;
    }
    if (S.ModeId != "capture" && S.ModeId != "compare") { R.Detail = "Unknown operation mode"; Task.AddResult(R); return; }
    QVariantMap Query = S.Parameters; Query.remove("baseline");
    QJsonObject Current = PageEvidence.isEmpty() ? CollectSystemSnapshot(Domain, Query, &Task) : PageEvidence;
    if (!PageEvidence.isEmpty()) EnrichPageEvidence(Current, &Task);
    if (Task.IsCancelled()) return;
    QString Error; const QString SnapshotPath = WriteSystemArtifact(Domain, Current, &Error);
    R.FinalPath = SnapshotPath;
    if (SnapshotPath.isEmpty()) { R.Detail = Error; R.State = "Failed"; Task.AddResult(R); return; }
    R.Data["snapshot"] = SnapshotPath; R.Data["records"] = Current.value("records").toArray().size();
    int SourceErrors = 0;
    for (const auto &Record : Current.value("records").toArray()) if (Record.toObject().contains("error")) ++SourceErrors;
    R.Data["sourceErrors"] = SourceErrors;
    if (S.ModeId == "compare") {
        const auto Before = ReadSystemArtifact(S.Parameters.value("baseline").toString(), &Error);
        const auto Diff = CompareSystemSnapshots(Before, Current);
        if (Before.isEmpty() || Diff.contains("error")) { R.Detail = Error.isEmpty() ? Diff.value("error").toString() : Error; R.State = "Failed"; Task.AddResult(R); return; }
        const QString DiffPath = WriteSystemArtifact(Domain, Diff, &Error);
        if (DiffPath.isEmpty()) { R.Detail = Error; Task.AddResult(R); return; }
        R.FinalPath = DiffPath;
        R.Data["diff"] = DiffPath; R.Data["added"] = Diff.value("added").toArray().size();
        R.Data["removed"] = Diff.value("removed").toArray().size(); R.Data["modified"] = Diff.value("modified").toArray().size();
    }
    R.Succeeded = SourceErrors == 0; R.State = SourceErrors ? "Captured with source errors" : "Saved";
    Task.AddResult(R);
}
}
