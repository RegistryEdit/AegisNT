#pragma once
#include "OperationTasks.h"

namespace AegisNT {
enum class FileDeleteMethod { Native = 1, Disposition, Posix, OnClose, RenameDelete };
class IFileOperationService {
public:
    virtual ~IFileOperationService() = default;
    virtual OperationSpec Describe(const QStringList &Paths, bool Chinese) = 0;
    virtual OperationItemResult Inspect(const QString &Path, bool Hash, OperationTask *Task = nullptr) = 0;
    virtual OperationItemResult Occupants(const QString &Path, OperationTask *Task = nullptr) = 0;
    virtual OperationItemResult ReleaseHandle(const QString &Path, quint32 Pid, quint64 Created, quint64 HandleValue) = 0;
    virtual void Execute(const QStringList &Paths, const OperationSelection &Selection, OperationTask &Task) = 0;
    virtual void Restore(const QString &Manifest, OperationTask &Task) = 0;
};
IFileOperationService &FileOperations();
QString FileLongPath(const QString &Path);
QString FileNtPath(const QString &Path);
QJsonArray FileRecoveryRecords();
}
