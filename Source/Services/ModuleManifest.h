#pragma once
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QJsonDocument>
#include <QJsonArray>
#include <QCryptographicHash>
#include <QSet>

namespace AegisNT {
inline bool ValidateModuleManifest(const QString &ModulePath, QJsonObject &Manifest, QString &Error) {
    Error.clear();
    QFile File(ModulePath + ".manifest.json");
    Manifest = {{"legacy", true}, {"path", ModulePath}};
    if (!File.exists()) return true;
    if (!File.open(QIODevice::ReadOnly) || File.size() > 1024 * 1024) { Error = "Cannot read module manifest"; return false; }
    QJsonParseError Parse{}; const auto Doc = QJsonDocument::fromJson(File.readAll(), &Parse);
    if (Parse.error != QJsonParseError::NoError || !Doc.isObject() || Doc.object().value("schemaVersion").toInt() != 1) { Error = "Invalid module manifest schema"; return false; }
    Manifest = Doc.object();
    if (Manifest.value("architecture").toString() != "x64") { Error = "Module manifest architecture must be x64"; return false; }
    const QDir Root(QFileInfo(ModulePath).absolutePath()); const QString CanonicalRoot = QFileInfo(Root.absolutePath()).canonicalFilePath();
    if (Manifest.contains("dependencies") && !Manifest.value("dependencies").isArray()) { Error = "dependencies must be an array"; return false; }
    if (Manifest.value("dependencies").toArray().size() > 1024) { Error = "Too many module dependencies"; return false; }
    QSet<QString> Seen;
    for (const auto &Item : Manifest.value("dependencies").toArray()) {
        if (!Item.isObject()) { Error = "Invalid dependency record"; return false; }
        const auto Dep = Item.toObject(); const QString Relative = Dep.value("path").toString();
        const QString Resolved = QFileInfo(Root.filePath(Relative)).canonicalFilePath();
        if (Relative.isEmpty() || Relative.contains(QChar(0)) || !QDir::isRelativePath(Relative) || Resolved.isEmpty() ||
            !Resolved.startsWith(CanonicalRoot + '/', Qt::CaseInsensitive) || !QFileInfo(Resolved).isFile()) { Error = "Missing or out-of-package dependency: " + Relative; return false; }
        if (Seen.contains(Resolved.toCaseFolded())) { Error = "Duplicate dependency: " + Relative; return false; }
        Seen.insert(Resolved.toCaseFolded());
        if (Dep.contains("sha256") && !Dep.value("sha256").isString()) { Error = "sha256 must be a hex string"; return false; }
        const QString Expected = Dep.value("sha256").toString();
        if (!Expected.isEmpty()) {
            QFile Dependency(Resolved); QCryptographicHash Hash(QCryptographicHash::Sha256);
            if (!Dependency.open(QIODevice::ReadOnly) || !Hash.addData(&Dependency) || QString::fromLatin1(Hash.result().toHex()).compare(Expected, Qt::CaseInsensitive)) { Error = "Dependency hash mismatch: " + Relative; return false; }
        }
    }
    return true;
}
}
