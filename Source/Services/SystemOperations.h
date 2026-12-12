#pragma once
#include "OperationTasks.h"
#include <QJsonArray>

namespace AegisNT {
// 捕获数据具有稳定的记录键、明确的各来源错误以及带版本的封装。
QJsonObject CollectSystemSnapshot(const QString &Domain, const QVariantMap &Parameters = {}, OperationTask *Task = nullptr);
QJsonObject CompareSystemSnapshots(const QJsonObject &Before, const QJsonObject &After);
QString WriteSystemArtifact(const QString &Domain, const QJsonObject &Document, QString *Error = nullptr);
QJsonObject ReadSystemArtifact(const QString &Path, QString *Error = nullptr);
OperationSpec DescribeSystemOperation(const QString &Domain, bool Chinese);
void ExecuteSystemOperation(const QString &Domain, const OperationSelection &Selection,
                            OperationTask &Task, const QJsonObject &PageEvidence = {});
quint64 ProcessCreationTime(quint32 Pid);
void EnrichPageEvidence(QJsonObject &Evidence, OperationTask *Task = nullptr);

namespace SystemDetail {
QString ValidateServiceRestore(const QJsonObject &Record);
QJsonArray Diagnostics();
QJsonArray KernelImages(OperationTask *Task);
QJsonArray Processes(OperationTask *Task);
QJsonArray Threads(const QVariantMap &Parameters, OperationTask *Task);
QJsonArray Windows(OperationTask *Task);
QJsonArray Services(OperationTask *Task, const QString &Name = {});
QJsonArray Registry(const QVariantMap &Parameters, OperationTask *Task);
QJsonArray Handles(const QVariantMap &Parameters, OperationTask *Task);
QJsonArray MemoryRegions(const QVariantMap &Parameters, OperationTask *Task);
QJsonArray FirewallRules();
OperationItemResult ManageFirewall(const OperationSelection &Selection, OperationTask &Task);
OperationItemResult ConfigureService(const OperationSelection &Selection, OperationTask &Task);
OperationItemResult RestoreRegistry(const OperationSelection &Selection, OperationTask &Task);
OperationItemResult ExportDiskRange(const OperationSelection &Selection, OperationTask &Task);
}
}
