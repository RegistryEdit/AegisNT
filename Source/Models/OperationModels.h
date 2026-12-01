#pragma once
#include <QJsonObject>
#include <QStringList>
#include <QVariantMap>
#include <QVector>

namespace AegisNT {
struct OperationParameter {
    QString Id, Label, Hint;
    bool IsBoolean = false;
    bool Required = false;
    QVariant DefaultValue;
    QStringList Choices;
};
struct OperationMode {
    QString Id, Name, Description;
    bool Available = true;
    QString UnavailableReason;
    QVector<OperationParameter> Parameters;
};
struct OperationSpec {
    QString Id, Title, Action;
    QStringList Targets;
    QVector<OperationMode> Modes;
};
struct OperationSelection {
    QString ModeId;
    QVariantMap Parameters;
};
struct OperationItemResult {
    QString Target, Method, Stage, State, Detail, FinalPath;
    quint32 Win32Error = 0;
    qint32 NtStatus = 0;
    bool Succeeded = false;
    QJsonObject Data;
    QJsonObject ToJson() const;
};
QString ValidateOperationSelection(const OperationSpec &Spec,
                                   const OperationSelection &Selection);
}
