#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <sddl.h>
#include "SystemOperations.h"
#include <QSet>
#include <algorithm>
#include <vector>
#pragma comment(lib, "Advapi32.lib")

namespace AegisNT::SystemDetail {
namespace {
LPCWSTR W(const QString &S) { return reinterpret_cast<LPCWSTR>(S.utf16()); }
struct Key {
    HKEY Value = nullptr;
    ~Key() { if (Value) RegCloseKey(Value); }
};
struct Location { HKEY Root = nullptr; QString Sub, RootName; REGSAM View = 0; };
bool Parse(const QVariantMap &P, Location &L) {
    const QString Path = P.value("path").toString();
    if (Path.isEmpty() || Path.contains(QChar(0))) return false;
    L.RootName = Path.section('\\', 0, 0).toUpper(); L.Sub = Path.section('\\', 1);
    if (L.RootName == "HKCU") L.Root = HKEY_CURRENT_USER;
    else if (L.RootName == "HKLM") L.Root = HKEY_LOCAL_MACHINE;
    else if (L.RootName == "HKU") L.Root = HKEY_USERS;
    else if (L.RootName == "HKCR") L.Root = HKEY_CLASSES_ROOT;
    else if (L.RootName == "HKCC") L.Root = HKEY_CURRENT_CONFIG;
    else return false;
    const auto View = P.value("view", "64").toString();
    if (View != "32" && View != "64") return false;
    L.View = View == "32" ? KEY_WOW64_32KEY : KEY_WOW64_64KEY;
    return true;
}
QJsonObject Error(const QString &Path, DWORD Code) { return {{"key", Path.toCaseFolded()}, {"path", Path}, {"error", qint64(Code)}, {"source", "Win32 Registry"}}; }
bool IsLink(HKEY H) {
    DWORD Type = 0;
    return RegQueryValueExW(H, L"SymbolicLinkValue", nullptr, &Type, nullptr, nullptr) == ERROR_SUCCESS && Type == REG_LINK;
}
bool Inside(const QString &Child, const QString &Parent) {
    return Child.compare(Parent, Qt::CaseInsensitive) == 0 || Child.startsWith(Parent + '\\', Qt::CaseInsensitive);
}
}
QJsonArray Registry(const QVariantMap &Parameters, OperationTask *Task) {
    Location L; if (!Parse(Parameters, L)) return {Error("registry", ERROR_INVALID_PARAMETER)};
    const QString Search = Parameters.value("search").toString();
    QJsonArray Rows; quint64 TotalBytes = 0; size_t KeysVisited = 0;
    std::function<void(const QString &, int)> Visit = [&](const QString &Sub, int Depth) {
        if (Task && Task->IsCancelled()) return;
        const QString Path = L.RootName + (Sub.isEmpty() ? QString() : "\\" + Sub);
        if (++KeysVisited > 25000 || Depth > 128 || TotalBytes > (48u << 20)) { if (Rows.size() < 25001) Rows.append(Error(Path, ERROR_MORE_DATA)); return; }
        if (Task) Task->SetCurrent(Path);
        Key H; LSTATUS Status = RegOpenKeyExW(L.Root, W(Sub), REG_OPTION_OPEN_LINK, KEY_READ | L.View, &H.Value);
        if (Status != ERROR_SUCCESS) { Rows.append(Error(Path, Status)); return; }
        if (IsLink(H.Value)) { Rows.append(QJsonObject{{"key", Path.toCaseFolded()}, {"path", Path}, {"link", true}, {"source", "Win32 Registry"}}); return; }
        DWORD SubCount = 0, MaxSub = 0, ValueCount = 0, MaxName = 0, MaxData = 0; FILETIME Changed{};
        Status = RegQueryInfoKeyW(H.Value, nullptr, nullptr, nullptr, &SubCount, &MaxSub, nullptr, &ValueCount, &MaxName, &MaxData, nullptr, &Changed);
        if (Status != ERROR_SUCCESS || MaxData > (16u << 20)) { Rows.append(Error(Path, Status ? Status : ERROR_MORE_DATA)); return; }
        QJsonObject Row{{"key", Path.toCaseFolded()}, {"path", Path}, {"source", "Win32 Registry"},
            {"view", Parameters.value("view", "64").toString()}, {"modifiedTime", QString::number((quint64(Changed.dwHighDateTime) << 32) | Changed.dwLowDateTime)}};
        DWORD SecurityBytes = 0;
        const SECURITY_INFORMATION Security = OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION;
        RegGetKeySecurity(H.Value, Security, nullptr, &SecurityBytes);
        if (SecurityBytes && SecurityBytes <= (1u << 20)) {
            std::vector<BYTE> Descriptor(SecurityBytes);
            if (RegGetKeySecurity(H.Value, Security, reinterpret_cast<PSECURITY_DESCRIPTOR>(Descriptor.data()), &SecurityBytes) == ERROR_SUCCESS) {
                LPWSTR Sddl = nullptr;
                if (ConvertSecurityDescriptorToStringSecurityDescriptorW(reinterpret_cast<PSECURITY_DESCRIPTOR>(Descriptor.data()), SDDL_REVISION_1, Security, &Sddl, nullptr)) {
                    Row["security"] = QString::fromWCharArray(Sddl); LocalFree(Sddl);
                }
            }
        }
        QJsonArray Values; bool Match = Search.isEmpty() || Path.contains(Search, Qt::CaseInsensitive);
        std::vector<WCHAR> Name(qMax<DWORD>(MaxName + 2, 256)); std::vector<BYTE> Data(qMax<DWORD>(MaxData + 2, 2));
        for (DWORD Index = 0; Index < ValueCount; ++Index) {
            if (Task && Task->IsCancelled()) return;
            DWORD NameChars = static_cast<DWORD>(Name.size()), DataBytes = static_cast<DWORD>(Data.size()), Type = 0;
            Status = RegEnumValueW(H.Value, Index, Name.data(), &NameChars, nullptr, &Type, Data.data(), &DataBytes);
            if (Status != ERROR_SUCCESS) { Row["error"] = qint64(Status); break; }
            const QString ValueName = QString::fromWCharArray(Name.data(), NameChars);
            const QByteArray Raw(reinterpret_cast<const char *>(Data.data()), DataBytes);
            QString Display = (Type == REG_SZ || Type == REG_EXPAND_SZ || Type == REG_MULTI_SZ) && !(DataBytes & 1)
                ? QString::fromUtf16(reinterpret_cast<const char16_t *>(Data.data()), DataBytes / 2) : QString::fromLatin1(Raw.toHex(' '));
            Match |= ValueName.contains(Search, Qt::CaseInsensitive) || Display.contains(Search, Qt::CaseInsensitive);
            Values.append(QJsonObject{{"name", ValueName}, {"type", qint64(Type)}, {"data", QString::fromLatin1(Raw.toBase64())}, {"display", Display}});
            TotalBytes += DataBytes;
            if (TotalBytes > (48u << 20)) { Row["error"] = qint64(ERROR_MORE_DATA); break; }
        }
        Row["values"] = Values;
        if (Match || Row.contains("error")) Rows.append(Row);
        std::vector<WCHAR> Child(MaxSub + 2);
        for (DWORD Index = 0; Index < SubCount && KeysVisited <= 25000 && TotalBytes <= (48u << 20); ++Index) {
            DWORD Chars = static_cast<DWORD>(Child.size());
            Status = RegEnumKeyExW(H.Value, Index, Child.data(), &Chars, nullptr, nullptr, nullptr, nullptr);
            if (Status != ERROR_SUCCESS) { Rows.append(Error(Path + "\\enumeration", Status)); break; }
            const QString Leaf = QString::fromWCharArray(Child.data(), Chars);
            Visit(Sub.isEmpty() ? Leaf : Sub + "\\" + Leaf, Depth + 1);
            if (Task && Task->IsCancelled()) return;
        }
    };
    Visit(L.Sub, 0); return Rows;
}
OperationItemResult RestoreRegistry(const OperationSelection &S, OperationTask &Task) {
    OperationItemResult R; R.Method = "registry.restore"; R.State = "Failed"; R.Stage = "Validate";
    QString ErrorText; const auto Document = ReadSystemArtifact(S.Parameters.value("input").toString(), &ErrorText);
    auto Query = Document.value("parameters").toObject().toVariantMap(); Query.remove("search");
    Location L;
    if (Document.value("domain") != "registry" || !Parse(Query, L) || Document.value("cancelled").toBool() || L.Sub.isEmpty()) {
        R.Detail = "Select a registry subtree snapshot; root-hive restoration is not supported"; return R;
    }
    R.Target = Query.value("path").toString();
    const auto Rows = Document.value("records").toArray();
    if (Rows.isEmpty()) { R.Detail = "Snapshot has no keys"; return R; }
    const bool RestoreSecurity = S.Parameters.value("security").toBool();
    QSet<QString> SeenKeys;
    // 首次修改前验证每条记录，包括安全信息。
    for (const auto &Value : Rows) {
        const auto Row = Value.toObject();
        const QString RowPath = Row.value("path").toString();
        if (Row.contains("error") || Row.value("link").toBool() || !Inside(RowPath, R.Target) || RowPath.contains(QChar(0)) ||
            RowPath.split('\\').contains(QString()) || SeenKeys.contains(RowPath.toCaseFolded()) || !Row.value("values").isArray() ||
            Row.value("view").toString() != Query.value("view", "64").toString()) {
            R.Detail = "Snapshot is incomplete, contains a link, or crosses the selected subtree"; return R;
        }
        SeenKeys.insert(RowPath.toCaseFolded());
        if (RestoreSecurity) {
            PSECURITY_DESCRIPTOR Descriptor = nullptr;
            const QString Sddl = Row.value("security").toString();
            if (Sddl.isEmpty() || Sddl.contains(QChar(0)) || !ConvertStringSecurityDescriptorToSecurityDescriptorW(W(Sddl), SDDL_REVISION_1, &Descriptor, nullptr)) {
                R.Detail = "Missing or invalid security descriptor; no changes applied"; return R;
            }
            const bool Valid = IsValidSecurityDescriptor(Descriptor) != FALSE;
            PSID Owner = nullptr, Group = nullptr; BOOL Defaulted = FALSE, Present = FALSE; PACL Acl = nullptr;
            const bool Complete = GetSecurityDescriptorOwner(Descriptor, &Owner, &Defaulted) && Owner &&
                GetSecurityDescriptorGroup(Descriptor, &Group, &Defaulted) && Group &&
                GetSecurityDescriptorDacl(Descriptor, &Present, &Acl, &Defaulted) && Present;
            LocalFree(Descriptor);
            if (!Valid || !Complete) { R.Detail = "Incomplete owner/group/DACL descriptor; no changes applied"; return R; }
        }
        QSet<QString> SeenValues;
        for (const auto &V : Row.value("values").toArray()) {
            const auto Data = V.toObject();
            const auto Decoded = QByteArray::fromBase64Encoding(Data.value("data").toString().toLatin1(), QByteArray::AbortOnBase64DecodingErrors);
            const auto Type = Data.value("type").toInteger(-1); const auto Name = Data.value("name").toString();
            if (!Decoded || !Data.value("data").isString() || !Data.value("name").isString() || Name.contains(QChar(0)) ||
                SeenValues.contains(Name.toCaseFolded()) || !Data.value("type").isDouble() || Type < 0 || Type > MAXDWORD ||
                Data.value("type").toDouble() != double(Type) || Type == REG_LINK) { R.Detail = "Invalid registry value encoding or link type"; return R; }
            SeenValues.insert(Name.toCaseFolded());
        }
    }
    const auto Before = CollectSystemSnapshot("registry", Query, &Task);
    for (const auto &Value : Before.value("records").toArray()) {
        const auto Row = Value.toObject();
        // 缺失的子树可以重新创建；无法访问的子树则无法备份。
        if (Row.contains("error") && Row.value("error").toInt() != ERROR_FILE_NOT_FOUND) { R.Detail = "Cannot create complete pre-restore backup"; return R; }
    }
    R.Data["backup"] = WriteSystemArtifact("registry", Before, &ErrorText);
    if (R.Data.value("backup").toString().isEmpty()) { R.Detail = ErrorText; return R; }
    Task.SetTotal(Rows.size()); int Restored = 0;
    for (const auto &Value : Rows) {
        if (Task.IsCancelled()) { R.State = "Cancelled"; R.Detail = "Partial merge; pre-restore snapshot retained"; break; }
        const auto Row = Value.toObject(); const QString Path = Row.value("path").toString(), Sub = Path.section('\\', 1);
        Task.SetCurrent(Path); Key H;
        // 创建目标键前，检查每个已存在的路径组件并拒绝链接。
        const auto Parts = Sub.split('\\', Qt::SkipEmptyParts); QString Prefix;
        for (const auto &Part : Parts) {
            if (!Prefix.isEmpty()) Prefix += '\\'; Prefix += Part;
            Key Parent; const auto Status = RegOpenKeyExW(L.Root, W(Prefix), REG_OPTION_OPEN_LINK, KEY_QUERY_VALUE | L.View, &Parent.Value);
            if (Status == ERROR_SUCCESS && IsLink(Parent.Value)) { R.Detail = "Destination contains a registry link"; return R; }
            if (Status != ERROR_SUCCESS && Status != ERROR_FILE_NOT_FOUND) { R.Win32Error = Status; return R; }
        }
        REGSAM Access = KEY_SET_VALUE | KEY_QUERY_VALUE | L.View;
        if (RestoreSecurity) Access |= WRITE_DAC | WRITE_OWNER;
        auto Status = RegCreateKeyExW(L.Root, W(Sub), 0, nullptr, 0, Access, nullptr, &H.Value, nullptr);
        if (Status != ERROR_SUCCESS) { R.Win32Error = Status; R.Detail = "Key creation failed; earlier keys may have been restored"; return R; }
        for (const auto &V : Row.value("values").toArray()) {
            const auto Item = V.toObject(); const QByteArray Data = QByteArray::fromBase64(Item.value("data").toString().toLatin1());
            Status = RegSetValueExW(H.Value, W(Item.value("name").toString()), 0, static_cast<DWORD>(Item.value("type").toInteger()),
                reinterpret_cast<const BYTE *>(Data.constData()), static_cast<DWORD>(Data.size()));
            if (Status != ERROR_SUCCESS) { R.Win32Error = Status; R.Detail = "Value restore failed; backup retained"; return R; }
            DWORD ActualType = 0, Size = static_cast<DWORD>(Data.size()); QByteArray Actual(Size, Qt::Uninitialized);
            Status = RegQueryValueExW(H.Value, W(Item.value("name").toString()), nullptr, &ActualType,
                reinterpret_cast<BYTE *>(Actual.data()), &Size);
            if (Status != ERROR_SUCCESS || ActualType != static_cast<DWORD>(Item.value("type").toInteger()) || Size != Data.size() || Actual != Data) {
                R.Win32Error = Status; R.Detail = "Value read-back verification failed; backup retained"; return R;
            }
        }
        ++Restored;
    }
    if (RestoreSecurity && Restored == Rows.size()) {
        // 先应用子项，再应用父项，避免父项的限制性 ACL 阻碍
        // 其余值或子项 ACL 的恢复。
        QVector<QJsonObject> Ordered;
        for (const auto &V : Rows) Ordered.append(V.toObject());
        std::sort(Ordered.begin(), Ordered.end(), [](const auto &A, const auto &B) { return A.value("path").toString().count('\\') > B.value("path").toString().count('\\'); });
        for (const auto &Row : Ordered) {
            if (Task.IsCancelled()) { R.State = "Cancelled"; R.Detail = "Values restored; security partially applied. Backup retained"; return R; }
            Key H; auto Status = RegOpenKeyExW(L.Root, W(Row.value("path").toString().section('\\', 1)), REG_OPTION_OPEN_LINK,
                WRITE_DAC | WRITE_OWNER | READ_CONTROL | KEY_QUERY_VALUE | L.View, &H.Value);
            if (Status != ERROR_SUCCESS || IsLink(H.Value)) { R.Win32Error = Status; R.Detail = "Cannot reopen destination for security restore"; return R; }
            PSECURITY_DESCRIPTOR Security = nullptr;
            if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(W(Row.value("security").toString()), SDDL_REVISION_1, &Security, nullptr)) { R.Win32Error = GetLastError(); R.Detail = "Invalid security descriptor"; return R; }
            SECURITY_DESCRIPTOR_CONTROL Control{}; DWORD Revision = 0; GetSecurityDescriptorControl(Security, &Control, &Revision);
            Status = RegSetKeySecurity(H.Value, OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION |
                ((Control & SE_DACL_PROTECTED) ? PROTECTED_DACL_SECURITY_INFORMATION : UNPROTECTED_DACL_SECURITY_INFORMATION), Security);
            LocalFree(Security);
            if (Status != ERROR_SUCCESS) { R.Win32Error = Status; R.Detail = "Values restored; security restore failed"; return R; }
            DWORD Bytes = 0;
            const auto Mask = OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION;
            RegGetKeySecurity(H.Value, Mask, nullptr, &Bytes);
            std::vector<BYTE> Actual(Bytes);
            Status = Bytes ? RegGetKeySecurity(H.Value, Mask, reinterpret_cast<PSECURITY_DESCRIPTOR>(Actual.data()), &Bytes) : ERROR_INVALID_SECURITY_DESCR;
            LPWSTR ActualSddl = nullptr;
            if (Status != ERROR_SUCCESS || !ConvertSecurityDescriptorToStringSecurityDescriptorW(reinterpret_cast<PSECURITY_DESCRIPTOR>(Actual.data()), SDDL_REVISION_1, Mask, &ActualSddl, nullptr)) {
                R.Win32Error = Status; R.Detail = "Security read-back failed; backup retained"; return R;
            }
            const QString ActualText = QString::fromWCharArray(ActualSddl); LocalFree(ActualSddl);
            PSECURITY_DESCRIPTOR Expected = nullptr; LPWSTR ExpectedSddl = nullptr;
            ConvertStringSecurityDescriptorToSecurityDescriptorW(W(Row.value("security").toString()), SDDL_REVISION_1, &Expected, nullptr);
            const bool Converted = Expected && ConvertSecurityDescriptorToStringSecurityDescriptorW(Expected, SDDL_REVISION_1, Mask, &ExpectedSddl, nullptr);
            const QString ExpectedText = Converted ? QString::fromWCharArray(ExpectedSddl) : QString();
            if (ExpectedSddl) LocalFree(ExpectedSddl); if (Expected) LocalFree(Expected);
            if (!Converted || ActualText != ExpectedText) { R.Detail = "Security read-back differs (including inheritance); backup retained"; return R; }
        }
    }
    R.Data["restoredKeys"] = Restored; R.Succeeded = Restored == Rows.size();
    if (R.Succeeded) R.State = "Merged and verified";
    return R;
}
}
