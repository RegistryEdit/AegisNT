#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <RestartManager.h>
#include <Aclapi.h>
#include <sddl.h>
#include <winternl.h>
#include <WinTrust.h>
#include <Softpub.h>
#include "FileOperationService.h"
#include "SystemOperations.h"
#include "../../Platform/FileOperationProtocol.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QSet>
#include <QUuid>
#include <vector>
#pragma comment(lib, "Rstrtmgr.lib")
#pragma comment(lib, "Advapi32.lib")
#pragma comment(lib, "Wintrust.lib")

namespace AegisNT {
namespace {
struct FileHandle {
    HANDLE Value = INVALID_HANDLE_VALUE;
    explicit FileHandle(HANDLE Handle = INVALID_HANDLE_VALUE) : Value(Handle) {}
    ~FileHandle() { if (Value != INVALID_HANDLE_VALUE && Value) ::CloseHandle(Value); }
    FileHandle(const FileHandle &) = delete;
    explicit operator bool() const { return Value != INVALID_HANDLE_VALUE && Value; }
};
LPCWSTR Wide(const QString &Value) { return reinterpret_cast<LPCWSTR>(Value.utf16()); }
QString ErrorText(DWORD Error) {
    WCHAR Text[1024]{};
    FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, Error, 0, Text, 1024, nullptr);
    return QString::fromWCharArray(Text).trimmed();
}
OperationItemResult Failure(QString Target, QString Method, QString Stage, DWORD Error) {
    OperationItemResult Result;
    Result.Target = Target; Result.FinalPath = Target; Result.Method = Method; Result.Stage = Stage;
    Result.State = "Failed"; Result.Win32Error = Error; Result.Detail = ErrorText(Error);
    return Result;
}
bool WriteJson(const QString &Path, const QJsonObject &Object) {
    QSaveFile File(Path); const QByteArray Bytes = QJsonDocument(Object).toJson();
    return File.open(QIODevice::WriteOnly) && File.write(Bytes) == Bytes.size() && File.commit();
}
FileHandle OpenDriver() {
    return FileHandle(CreateFileW(L"\\\\.\\AegisCore", GENERIC_READ | GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr));
}
bool QueryCaps(AegisFileCapabilities &Caps, DWORD &Error) {
    auto Device = OpenDriver();
    if (!Device) { Error = GetLastError(); return false; }
    DWORD Bytes = 0;
    if (!DeviceIoControl(Device.Value, IoctlFileCapabilities, nullptr, 0, &Caps, sizeof(Caps), &Bytes, nullptr)) {
        Error = GetLastError(); return false;
    }
    if (Bytes != sizeof(Caps) || Caps.Size != sizeof(Caps) || Caps.Version != AegisFileProtocolVersion) {
        Error = ERROR_REVISION_MISMATCH; return false;
    }
    return true;
}
bool Identity(const QString &Path, BY_HANDLE_FILE_INFORMATION &Info, DWORD &Error) {
    const QString Native = FileLongPath(Path);
    FileHandle File(CreateFileW(Wide(Native), FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
        FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, nullptr));
    if (!File || !GetFileInformationByHandle(File.Value, &Info)) { Error = GetLastError(); return false; }
    return true;
}
quint64 FileId(const BY_HANDLE_FILE_INFORMATION &Info) {
    return (static_cast<quint64>(Info.nFileIndexHigh) << 32) | Info.nFileIndexLow;
}
struct FileTarget { QString Path; BY_HANDLE_FILE_INFORMATION Identity{}; DWORD Error = 0; };
QVector<FileTarget> ExpandTargets(const QStringList &Paths, bool Recursive, OperationTask &Task) {
    QVector<FileTarget> Targets;
    QSet<QString> Seen;
    std::function<void(QString, int)> Visit = [&](QString Path, int Depth) {
        if (Task.IsCancelled()) return;
        if (Path.isEmpty() || Path.contains(QChar(0))) {
            FileTarget Invalid; Invalid.Path = Path; Invalid.Error = ERROR_INVALID_NAME;
            Targets.append(Invalid); return;
        }
        Path = QDir::toNativeSeparators(QFileInfo(Path).absoluteFilePath());
        // 区分大小写的键可保留大小写敏感目录中的不同文件。
        if (Seen.contains(Path)) return;
        Seen.insert(Path);
        FileTarget Target; Target.Path = Path;
        if (Depth > 512 || Targets.size() >= 1000000) { Target.Error = ERROR_BUFFER_OVERFLOW; Targets.append(Target); return; }
        if (!Identity(Path, Target.Identity, Target.Error)) { Targets.append(Target); return; }
        if (Recursive && (Target.Identity.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) &&
            !(Target.Identity.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
            const QString Pattern = FileLongPath(Path) + "\\*";
            WIN32_FIND_DATAW Data{};
            HANDLE Find = FindFirstFileW(Wide(Pattern), &Data);
            if (Find != INVALID_HANDLE_VALUE) {
                do {
                    const QString Leaf = QString::fromWCharArray(Data.cFileName);
                    if (Leaf != "." && Leaf != "..") Visit(QDir(Path).filePath(Leaf), Depth + 1);
                } while (!Task.IsCancelled() && FindNextFileW(Find, &Data));
                const DWORD Error = GetLastError();
                FindClose(Find);
                if (!Task.IsCancelled() && Error != ERROR_NO_MORE_FILES) Target.Error = Error;
            } else { const DWORD Error = GetLastError(); if (Error != ERROR_FILE_NOT_FOUND) Target.Error = Error; }
        }
        Targets.append(Target);
    };
    for (const auto &Path : Paths) Visit(Path, 0);
    return Targets;
}
bool SameIdentity(const FileTarget &Target, DWORD &Error) {
    BY_HANDLE_FILE_INFORMATION Current{};
    if (!Identity(Target.Path, Current, Error)) return false;
    if (FileId(Current) != FileId(Target.Identity) || Current.dwVolumeSerialNumber != Target.Identity.dwVolumeSerialNumber) {
        Error = ERROR_FILE_INVALID; return false;
    }
    return true;
}
void VerifyRemoval(OperationItemResult &Result) {
    const QString Path = FileLongPath(Result.FinalPath);
    const DWORD Attributes = GetFileAttributesW(Wide(Path));
    const DWORD Error = Attributes == INVALID_FILE_ATTRIBUTES ? GetLastError() : ERROR_SUCCESS;
    if (Error == ERROR_FILE_NOT_FOUND || Error == ERROR_PATH_NOT_FOUND) Result.State = "Deleted";
    else if (Error == ERROR_DELETE_PENDING || !Error) Result.State = "Pending close";
    else { Result.State = "Verification unavailable"; Result.Data.insert("verificationError", static_cast<qint64>(Error)); }
}
OperationItemResult DeleteKernel(const FileTarget &Target, const OperationSelection &Selection, uint32_t Method) {
    auto Result = Failure(Target.Path, Selection.ModeId, "Open driver", ERROR_SUCCESS);
    auto Device = OpenDriver();
    if (!Device) { Result.Win32Error = GetLastError(); Result.Detail = ErrorText(Result.Win32Error); return Result; }
    const QString Path = FileNtPath(Target.Path);
    if (Path.isEmpty() || Path.size() * 2 > AegisFileMaxPathBytes || Path.contains(QChar(0)))
        return Failure(Target.Path, Selection.ModeId, "Validate path", ERROR_INVALID_NAME);
    QByteArray Input(static_cast<qsizetype>(sizeof(AegisFileRequest)) + Path.size() * 2, 0);
    AegisFileRequest Request{};
    Request.Size = static_cast<uint32_t>(Input.size()); Request.Version = AegisFileProtocolVersion;
    Request.Method = Method; Request.PathBytes = static_cast<uint32_t>(Path.size() * 2);
    Request.Flags = AegisFileCheckIdentity | (Selection.Parameters.value("readonly").toBool() ? AegisFileIgnoreReadonly : 0);
    Request.ExpectedFileId = FileId(Target.Identity); Request.ExpectedVolume = Target.Identity.dwVolumeSerialNumber;
    memcpy(Input.data(), &Request, sizeof(Request)); memcpy(Input.data() + sizeof(Request), Path.utf16(), Request.PathBytes);
    AegisFileResult Reply{}; DWORD Returned = 0;
    if (!DeviceIoControl(Device.Value, IoctlFileRemove, Input.data(), Request.Size, &Reply, sizeof(Reply), &Returned, nullptr))
        return Failure(Target.Path, Selection.ModeId, "Driver transport", GetLastError());
    if (Returned != sizeof(Reply) || Reply.Size != sizeof(Reply) || Reply.Version != AegisFileProtocolVersion)
        return Failure(Target.Path, Selection.ModeId, "Validate reply", ERROR_INVALID_DATA);
    Result.NtStatus = Reply.Status;
    const char *Stages[]{"Validate", "Open", "Identify", "Attributes", "Rename", "Delete", "Restore", "Verify"};
    Result.Stage = Reply.Stage < std::size(Stages) ? Stages[Reply.Stage] : "Unknown";
    if (Reply.RenamedLeaf[0]) Result.FinalPath = QDir(QFileInfo(Target.Path).absolutePath()).filePath(
        QString::fromUtf16(reinterpret_cast<const char16_t *>(Reply.RenamedLeaf), static_cast<qsizetype>(wcsnlen_s(reinterpret_cast<const wchar_t *>(Reply.RenamedLeaf), 64))));
    if (Reply.Status < 0) {
        using Convert = ULONG (WINAPI *)(LONG);
        const auto Function = reinterpret_cast<Convert>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlNtStatusToDosError"));
        Result.Win32Error = Function ? Function(Reply.Status) : ERROR_GEN_FAILURE;
        Result.Detail = ErrorText(Result.Win32Error);
        Result.State = Reply.State == AegisFileRenamed ? "Renamed; delete failed" : "Failed";
    } else { Result.Succeeded = true; Result.Detail.clear(); VerifyRemoval(Result); }
    Result.Data.insert("restoreNtStatus", static_cast<qint64>(Reply.RestoreStatus));
    return Result;
}
QString RecoveryDirectory() { return QDir(OperationLogDirectory()).filePath("Recovery"); }
OperationItemResult Quarantine(const FileTarget &Target) {
    auto Result = Failure(Target.Path, "quarantine", "Prepare", ERROR_SUCCESS);
    const QString Id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const QString Parent = QFileInfo(Target.Path).absolutePath();
    const QString Directory = QDir(Parent).filePath(".aegis-quarantine");
    const QString Destination = QDir(Directory).filePath(Id + "-" + QFileInfo(Target.Path).fileName());
    const QString NativeDirectory = FileLongPath(Directory);
    if (!CreateDirectoryW(Wide(NativeDirectory), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS)
        return Failure(Target.Path, "quarantine", "Create directory", GetLastError());
    const DWORD Attributes = GetFileAttributesW(Wide(NativeDirectory));
    if (Attributes == INVALID_FILE_ATTRIBUTES || (Attributes & FILE_ATTRIBUTE_REPARSE_POINT))
        return Failure(Target.Path, "quarantine", "Validate directory", ERROR_INVALID_REPARSE_DATA);
    QDir().mkpath(RecoveryDirectory());
    const QString Manifest = QDir(RecoveryDirectory()).filePath(Id + ".json");
    QJsonObject Record{{"schemaVersion", 1}, {"kind", "quarantine"}, {"state", "prepared"}, {"original", Target.Path},
        {"stored", Destination}, {"fileId", QString::number(FileId(Target.Identity))},
        {"volume", QString::number(Target.Identity.dwVolumeSerialNumber)},
        {"attributes", static_cast<qint64>(Target.Identity.dwFileAttributes)},
        {"createdUtc", QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)}};
    if (!WriteJson(Manifest, Record)) return Failure(Target.Path, "quarantine", "Save manifest", ERROR_WRITE_FAULT);
    const QString From = FileLongPath(Target.Path), To = FileLongPath(Destination);
    if (!MoveFileExW(Wide(From), Wide(To), MOVEFILE_WRITE_THROUGH)) return Failure(Target.Path, "quarantine", "Rename", GetLastError());
    Record["state"] = "quarantined";
    Result.Succeeded = true; Result.State = "Quarantined"; Result.Stage = "Rename"; Result.FinalPath = Destination;
    Result.Data.insert("manifest", Manifest);
    if (!WriteJson(Manifest, Record)) Result.Detail = "Moved; manifest remains prepared. Restore can validate the stored identity.";
    return Result;
}
class FileOperationService final : public IFileOperationService {
public:
    OperationSpec Describe(const QStringList &Paths, bool Chinese) override {
        const auto Text = [Chinese](const char *En, const char *Zh) { return QString::fromUtf8(Chinese ? Zh : En); };
        OperationSpec Spec{"file.delete", Text("Delete files", "删除文件"), Text("Execute", "执行"), Paths, {}};
        const OperationParameter Readonly{"readonly", Text("Handle read-only attribute", "处理只读属性"), {}, true, false, false};
        const OperationParameter Recursive{"recursive", Text("Include directory contents", "包含目录内容"), {}, true, false, false};
        Spec.Modes.append({"win32", Text("Windows standard deletion", "Windows 标准删除"),
            Text("Delete files or empty directories. Recursion is explicit; directory links are not followed.", "删除文件或空目录；可选递归，目录链接只处理链接本身。"), true, {}, {Readonly, Recursive}});
        AegisFileCapabilities Caps{}; DWORD Error = 0; const bool Available = QueryCaps(Caps, Error);
        const char *Ids[]{"", "kernel.native", "kernel.disposition", "kernel.posix", "kernel.close", "kernel.rename"};
        const char *English[]{"", "Kernel direct delete", "Kernel standard disposition", "Kernel POSIX disposition", "Kernel delete on close", "Kernel rename then delete"};
        const char *ChineseNames[]{"", "内核直接删除", "内核标准删除", "内核 POSIX 删除", "关闭时删除", "改名后删除"};
        for (uint32_t Method = 1; Method <= 5; ++Method) {
            const bool Supported = Available && (Caps.Methods & (1u << Method));
            Spec.Modes.append({Ids[Method], Text(English[Method], ChineseNames[Method]),
                Text("Execute this method only. Filesystem support, sharing and mapping determine the result. No handles are closed implicitly.",
                     "仅执行选定方法；返回文件系统、共享或映射状态。解占用通过独立操作手动选择。"),
                Supported, Supported ? QString() : Text("Matching driver method unavailable: ", "匹配的驱动方法不可用：") + ErrorText(Error ? Error : ERROR_NOT_SUPPORTED), {Readonly, Recursive}});
        }
        Spec.Modes.append({"quarantine", Text("Quarantine on the same volume", "同卷隔离"),
            Text("Move to a unique sibling quarantine directory and retain a restore manifest.", "移入同卷隔离目录，保存原路径和恢复记录。"), true, {}, {}});
        Spec.Modes.append({"reboot", Text("Delete after reboot", "重启后删除"),
            Text("Register a Windows delayed deletion. Directories must be empty at boot. The task is path-based.", "登记 Windows 延迟删除任务；目录在启动删除时须为空，此任务按路径执行。"), true, {}, {}});
        return Spec;
    }
    OperationItemResult Inspect(const QString &Path, bool Hash, OperationTask *Task) override {
        if (Task && Task->IsCancelled()) return Failure(Path, "inspect", "Cancelled", ERROR_CANCELLED);
        BY_HANDLE_FILE_INFORMATION Info{}; DWORD Error = 0;
        if (!Identity(Path, Info, Error)) return Failure(Path, "inspect", "Open", Error);
        OperationItemResult Result;
        Result.Target = Result.FinalPath = Path; Result.Method = "inspect"; Result.State = "Inspected"; Result.Succeeded = true;
        Result.Data = {{"fileId", QString::number(FileId(Info))}, {"volume", QString::number(Info.dwVolumeSerialNumber)},
            {"attributes", static_cast<qint64>(Info.dwFileAttributes)}, {"links", static_cast<qint64>(Info.nNumberOfLinks)},
            {"size", QString::number((static_cast<quint64>(Info.nFileSizeHigh) << 32) | Info.nFileSizeLow)},
            {"reparsePoint", (Info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0}};
        const QString Native = FileLongPath(Path);
        PSECURITY_DESCRIPTOR Descriptor = nullptr;
        const DWORD SecurityError = GetNamedSecurityInfoW(const_cast<LPWSTR>(Wide(Native)), SE_FILE_OBJECT,
            OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION, nullptr, nullptr, nullptr, nullptr, &Descriptor);
        if (!SecurityError) {
            LPWSTR Sddl = nullptr;
            if (ConvertSecurityDescriptorToStringSecurityDescriptorW(Descriptor, SDDL_REVISION_1,
                OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION, &Sddl, nullptr)) {
                Result.Data.insert("securityDescriptor", QString::fromWCharArray(Sddl)); LocalFree(Sddl);
            }
            LocalFree(Descriptor);
        } else Result.Data.insert("securityQueryError", static_cast<qint64>(SecurityError));
        if (!(Info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))) {
            QJsonArray Streams;
            WIN32_FIND_STREAM_DATA Data{};
            HANDLE Stream = FindFirstStreamW(Wide(Native), FindStreamInfoStandard, &Data, 0);
            if (Stream != INVALID_HANDLE_VALUE) {
                do { Streams.append(QJsonObject{{"name", QString::fromWCharArray(Data.cStreamName)}, {"size", QString::number(Data.StreamSize.QuadPart)}}); }
                while (!(Task && Task->IsCancelled()) && FindNextStreamW(Stream, &Data));
                FindClose(Stream);
            }
            Result.Data.insert("streams", Streams);
            DWORD NameChars = 32768; std::vector<WCHAR> Names(NameChars); QJsonArray Links;
            HANDLE Link = FindFirstFileNameW(Wide(Native), 0, &NameChars, Names.data());
            if (Link != INVALID_HANDLE_VALUE) {
                do { Links.append(QString::fromWCharArray(Names.data())); NameChars = static_cast<DWORD>(Names.size()); }
                while (!(Task && Task->IsCancelled()) && FindNextFileNameW(Link, &NameChars, Names.data()));
                const DWORD LinkError = GetLastError(); FindClose(Link);
                if (LinkError != ERROR_HANDLE_EOF && LinkError != ERROR_NO_MORE_FILES) Result.Data["hardlinkQueryError"] = qint64(LinkError);
            } else Result.Data["hardlinkQueryError"] = qint64(GetLastError());
            Result.Data["hardlinkNames"] = Links;
            if (Task && Task->IsCancelled()) return Failure(Path, "inspect", "Cancelled", ERROR_CANCELLED);
            WINTRUST_FILE_INFO TrustFile{}; TrustFile.cbStruct = sizeof(TrustFile); TrustFile.pcwszFilePath = Wide(Native);
            WINTRUST_DATA Trust{}; Trust.cbStruct = sizeof(Trust); Trust.dwUIChoice = WTD_UI_NONE;
            Trust.fdwRevocationChecks = WTD_REVOKE_NONE; Trust.dwUnionChoice = WTD_CHOICE_FILE; Trust.pFile = &TrustFile;
            Trust.dwStateAction = WTD_STATEACTION_VERIFY; Trust.dwProvFlags = WTD_CACHE_ONLY_URL_RETRIEVAL;
            GUID Policy = WINTRUST_ACTION_GENERIC_VERIFY_V2;
            const LONG TrustStatus = WinVerifyTrust(nullptr, &Policy, &Trust);
            Result.Data["embeddedSignatureStatus"] = qint64(TrustStatus);
            Result.Data["signaturePolicy"] = "Authenticode; offline cached trust, no online revocation";
            Trust.dwStateAction = WTD_STATEACTION_CLOSE; WinVerifyTrust(nullptr, &Policy, &Trust);
            if (Hash) {
                QFile File(Native); QCryptographicHash Digest(QCryptographicHash::Sha256);
                if (File.open(QIODevice::ReadOnly)) {
                    while (!File.atEnd() && !(Task && Task->IsCancelled())) {
                        const auto Chunk = File.read(1024 * 1024);
                        if (Chunk.isEmpty() && File.error() != QFileDevice::NoError) break;
                        Digest.addData(Chunk);
                    }
                    if (Task && Task->IsCancelled()) return Failure(Path, "inspect", "Cancelled", ERROR_CANCELLED);
                    if (File.error() == QFileDevice::NoError) Result.Data.insert("sha256", QString::fromLatin1(Digest.result().toHex()));
                    else Result.Data.insert("hashError", File.errorString());
                } else Result.Data.insert("hashError", File.errorString());
            }
        }
        if (Info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) Result.Data.insert("linkTarget", QFileInfo(Path).symLinkTarget());
        return Result;
    }
    OperationItemResult ReleaseHandle(const QString &Path, quint32 Pid, quint64 Created, quint64 HandleValue) override {
        auto R = Failure(Path, "handle.close", "Validate selection", ERROR_INVALID_PARAMETER);
        if (!Pid || !Created || !HandleValue) return R;
        BY_HANDLE_FILE_INFORMATION Expected{}; DWORD Error = 0;
        if (!Identity(Path, Expected, Error)) return Failure(Path, R.Method, "File identity", Error);
        FileHandle Process(OpenProcess(PROCESS_DUP_HANDLE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, Pid));
        if (!Process) return Failure(Path, R.Method, "Open process", GetLastError());
        FILETIME C{}, E{}, K{}, U{};
        if (!GetProcessTimes(Process.Value, &C, &E, &K, &U) || ((quint64(C.dwHighDateTime) << 32) | C.dwLowDateTime) != Created)
            return Failure(Path, R.Method, "Process identity changed", ERROR_FILE_INVALID);
        HANDLE Duplicated = nullptr;
        if (!DuplicateHandle(Process.Value, reinterpret_cast<HANDLE>(HandleValue), GetCurrentProcess(), &Duplicated, 0, FALSE, DUPLICATE_SAME_ACCESS))
            return Failure(Path, R.Method, "Duplicate selected handle", GetLastError());
        FileHandle Copy(Duplicated); BY_HANDLE_FILE_INFORMATION Current{};
        if (GetFileType(Copy.Value) != FILE_TYPE_DISK || !GetFileInformationByHandle(Copy.Value, &Current) ||
            FileId(Current) != FileId(Expected) || Current.dwVolumeSerialNumber != Expected.dwVolumeSerialNumber)
            return Failure(Path, R.Method, "Handle no longer refers to selected file", ERROR_FILE_INVALID);
        HANDLE ClosedCopy = nullptr;
        if (!DuplicateHandle(Process.Value, reinterpret_cast<HANDLE>(HandleValue), GetCurrentProcess(), &ClosedCopy,
            0, FALSE, DUPLICATE_CLOSE_SOURCE | DUPLICATE_SAME_ACCESS))
            return Failure(Path, R.Method, "Close selected handle", GetLastError());
        FileHandle Closed(ClosedCopy);
        R.Succeeded = true; R.Win32Error = 0; R.State = "Close requested"; R.Stage = "Close selected handle";
        R.Detail = "Selected handle closed after process and file identity checks. Concurrent handle reuse cannot be excluded by Win32 APIs.";
        R.Data = {{"pid", qint64(Pid)}, {"creationTime", QString::number(Created)}, {"handle", QString::number(HandleValue)}};
        return R;
    }
    OperationItemResult Occupants(const QString &Path, OperationTask *Task) override {
        if (Task && Task->IsCancelled()) return Failure(Path, "occupants", "Cancelled", ERROR_CANCELLED);
        DWORD Session = 0; WCHAR Key[CCH_RM_SESSION_KEY + 1]{};
        DWORD Error = RmStartSession(&Session, 0, Key);
        if (Error) return Failure(Path, "occupants", "Restart Manager session", Error);
        const std::wstring Native = QDir::toNativeSeparators(QFileInfo(Path).absoluteFilePath()).toStdWString();
        LPCWSTR Resource = Native.c_str();
        Error = RmRegisterResources(Session, 1, &Resource, 0, nullptr, 0, nullptr);
        QJsonArray Entries;
        UINT Needed = 0, Count = 0; DWORD Reasons = 0;
        if (!Error) {
            for (int Attempt = 0; Attempt < 4; ++Attempt) {
                if (Task && Task->IsCancelled()) { Error = ERROR_CANCELLED; break; }
                std::vector<RM_PROCESS_INFO> Processes(Needed);
                Count = static_cast<UINT>(Processes.size());
                Error = RmGetList(Session, &Needed, &Count, Processes.empty() ? nullptr : Processes.data(), &Reasons);
                if (Error == ERROR_MORE_DATA && Needed <= 65536) continue;
                if (!Error) for (UINT Index = 0; Index < Count; ++Index) {
                    const auto &P = Processes[Index];
                    const quint64 Start = (static_cast<quint64>(P.Process.ProcessStartTime.dwHighDateTime) << 32) | P.Process.ProcessStartTime.dwLowDateTime;
                    Entries.append(QJsonObject{{"pid", static_cast<qint64>(P.Process.dwProcessId)}, {"creationTime", QString::number(Start)},
                        {"name", QString::fromWCharArray(P.strAppName)}, {"service", QString::fromWCharArray(P.strServiceShortName)},
                        {"restartable", P.bRestartable != FALSE}});
                }
                break;
            }
        }
        RmEndSession(Session);
        if (Error) return Failure(Path, "occupants", "Restart Manager query", Error);
        OperationItemResult Result; Result.Target = Path; Result.Method = "occupants"; Result.Succeeded = true;
        Result.State = "Queried"; Result.Data = {{"source", "RestartManager"}, {"processes", Entries}, {"rebootReasons", static_cast<qint64>(Reasons)}};
        BY_HANDLE_FILE_INFORMATION FileInfo{}; DWORD IdentityError = 0; QJsonArray Handles;
        if (Identity(Path, FileInfo, IdentityError)) {
            // 仅保留文件标识匹配的句柄，绝不只根据名称推断归属。
            const auto All = SystemDetail::Handles({{"pid", "0"}, {"search", ""}}, Task);
            for (const auto &Item : All) {
                const auto H = Item.toObject();
                if (H.contains("error")) { Result.Data["handleQueryError"] = H; continue; }
                if (H.value("fileId").toString() == QString::number(FileId(FileInfo)) &&
                    H.value("volume").toString() == QString::number(FileInfo.dwVolumeSerialNumber)) Handles.append(H);
            }
        }
        Result.Data["handles"] = Handles;
        Result.Detail = "Processes reported by Restart Manager; an empty list does not prove absence of kernel or mapped-file references.";
        return Result;
    }
    void Execute(const QStringList &Paths, const OperationSelection &Selection, OperationTask &Task) override {
        Task.SetRequest({{"operation", "file.delete"}, {"paths", QJsonArray::fromStringList(Paths)},
            {"mode", Selection.ModeId}, {"parameters", QJsonObject::fromVariantMap(Selection.Parameters)}});
        const QStringList KernelIds{"kernel.native", "kernel.disposition", "kernel.posix", "kernel.close", "kernel.rename"};
        if (!KernelIds.contains(Selection.ModeId) && Selection.ModeId != "win32" && Selection.ModeId != "quarantine" && Selection.ModeId != "reboot") {
            Task.AddResult(Failure({}, Selection.ModeId, "Validate mode", ERROR_INVALID_PARAMETER)); return;
        }
        const bool Recursive = Selection.Parameters.value("recursive").toBool() && Selection.ModeId != "quarantine" && Selection.ModeId != "reboot";
        const auto Targets = ExpandTargets(Paths, Recursive, Task);
        Task.SetTotal(Targets.size());
        for (const auto &Target : Targets) {
            if (Task.IsCancelled()) break;
            Task.SetCurrent(Target.Path);
            DWORD Error = Target.Error;
            if (Error || !SameIdentity(Target, Error)) { Task.AddResult(Failure(Target.Path, Selection.ModeId, "Validate identity", Error)); continue; }
            const int Method = KernelIds.indexOf(Selection.ModeId) + 1;
            if (Method) { Task.AddResult(DeleteKernel(Target, Selection, static_cast<uint32_t>(Method))); continue; }
            if (Selection.ModeId == "quarantine") { Task.AddResult(Quarantine(Target)); continue; }
            OperationItemResult Result; Result.Target = Result.FinalPath = Target.Path; Result.Method = Selection.ModeId;
            const QString Native = FileLongPath(Target.Path);
            if (Selection.ModeId == "reboot") {
                QDir().mkpath(RecoveryDirectory());
                const QString Manifest = QDir(RecoveryDirectory()).filePath(QUuid::createUuid().toString(QUuid::WithoutBraces) + ".json");
                QJsonObject Record{{"schemaVersion", 1}, {"kind", "reboot"}, {"state", "prepared"}, {"original", Target.Path},
                    {"fileId", QString::number(FileId(Target.Identity))}, {"volume", QString::number(Target.Identity.dwVolumeSerialNumber)}};
                if (!WriteJson(Manifest, Record)) { Task.AddResult(Failure(Target.Path, Selection.ModeId, "Save manifest", ERROR_WRITE_FAULT)); continue; }
                Result.Succeeded = MoveFileExW(Wide(Native), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT) != FALSE;
                Error = Result.Succeeded ? 0 : GetLastError(); Result.State = Result.Succeeded ? "Scheduled for reboot" : "Failed";
                Record["state"] = Result.Succeeded ? "scheduled" : "failed";
                if (!WriteJson(Manifest, Record)) Result.Detail = "Scheduling result could not be persisted";
                Result.Data.insert("manifest", Manifest);
            } else {
                const DWORD Original = GetFileAttributesW(Wide(Native));
                bool Changed = false;
                if (Selection.Parameters.value("readonly").toBool() && (Original & FILE_ATTRIBUTE_READONLY) && Original != INVALID_FILE_ATTRIBUTES) {
                    DWORD Attr = Original & ~FILE_ATTRIBUTE_READONLY;
                    Changed = SetFileAttributesW(Wide(Native), Attr ? Attr : FILE_ATTRIBUTE_NORMAL) != FALSE;
                    if (!Changed) { Task.AddResult(Failure(Target.Path, Selection.ModeId, "Attributes", GetLastError())); continue; }
                }
                Result.Succeeded = ((Target.Identity.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ? RemoveDirectoryW(Wide(Native)) : DeleteFileW(Wide(Native))) != FALSE;
                Error = Result.Succeeded ? 0 : GetLastError();
                if (!Result.Succeeded && Changed) {
                    DWORD Attr = GetFileAttributesW(Wide(Native));
                    if (Attr != INVALID_FILE_ATTRIBUTES && !SetFileAttributesW(Wide(Native), Attr | FILE_ATTRIBUTE_READONLY))
                        Result.Data.insert("restoreError", static_cast<qint64>(GetLastError()));
                }
                if (Result.Succeeded) VerifyRemoval(Result); else Result.State = "Failed";
            }
            Result.Stage = "Delete"; Result.Win32Error = Error;
            if (Error) Result.Detail = ErrorText(Error);
            Task.AddResult(std::move(Result));
        }
    }
    void Restore(const QString &Manifest, OperationTask &Task) override {
        if (Task.IsCancelled()) return;
        QFile File(Manifest);
        if (!File.open(QIODevice::ReadOnly) || File.size() > 1024 * 1024) { Task.AddResult(Failure(Manifest, "restore", "Read manifest", ERROR_INVALID_DATA)); return; }
        const auto Record = QJsonDocument::fromJson(File.readAll()).object();
        if (Record.value("schemaVersion").toInt() != 1 || Record.value("kind") != "quarantine") {
            Task.AddResult(Failure(Manifest, "restore", "Validate manifest", ERROR_INVALID_DATA)); return;
        }
        const QString Source = Record.value("stored").toString(), Target = Record.value("original").toString();
        BY_HANDLE_FILE_INFORMATION Info{}; DWORD Error = 0;
        if (!Identity(Source, Info, Error) || QString::number(FileId(Info)) != Record.value("fileId").toString() ||
            QString::number(Info.dwVolumeSerialNumber) != Record.value("volume").toString()) {
            Task.AddResult(Failure(Source, "restore", "Validate identity", Error ? Error : ERROR_FILE_INVALID)); return;
        }
        const QString From = FileLongPath(Source), To = FileLongPath(Target);
        if (Task.IsCancelled()) return;
        if (To.isEmpty() || !MoveFileExW(Wide(From), Wide(To), MOVEFILE_WRITE_THROUGH)) {
            Task.AddResult(Failure(Source, "restore", "Restore name", To.isEmpty() ? ERROR_INVALID_NAME : GetLastError())); return;
        }
        QJsonObject Updated = Record; Updated["state"] = "restored";
        OperationItemResult Result; Result.Target = Source; Result.FinalPath = Target; Result.Method = "restore";
        Result.State = "Restored"; Result.Succeeded = true;
        if (!WriteJson(Manifest, Updated)) Result.Detail = "Restored; could not update manifest";
        Task.AddResult(Result);
    }
};
}
QString FileLongPath(const QString &Path) {
    if (Path.isEmpty() || Path.contains(QChar(0))) return {};
    QString Native = QDir::toNativeSeparators(Path);
    if (Native.startsWith("\\\\?\\")) return Native;
    if (Native.startsWith("\\??\\")) return "\\\\?\\" + Native.mid(4);
    Native = QDir::toNativeSeparators(QFileInfo(Native).absoluteFilePath());
    if (Native.startsWith("\\\\")) return "\\\\?\\UNC\\" + Native.mid(2);
    return "\\\\?\\" + Native;
}
QString FileNtPath(const QString &Path) {
    if (Path.startsWith("\\Device\\") || Path.startsWith("\\??\\")) return Path;
    const QString Long = FileLongPath(Path);
    return Long.startsWith("\\\\?\\") ? "\\??\\" + Long.mid(4) : QString();
}
IFileOperationService &FileOperations() { static FileOperationService Service; return Service; }
QJsonArray FileRecoveryRecords() {
    QJsonArray Records;
    for (const auto &Entry : QDir(RecoveryDirectory()).entryInfoList({"*.json"}, QDir::Files, QDir::Time)) {
        QFile File(Entry.absoluteFilePath());
        if (!File.open(QIODevice::ReadOnly) || File.size() > 1024 * 1024) continue;
        auto Record = QJsonDocument::fromJson(File.readAll()).object();
        Record["manifest"] = Entry.absoluteFilePath();
        if (Record.value("kind") == "reboot" && Record.value("state") == "scheduled") {
            BY_HANDLE_FILE_INFORMATION Info{}; DWORD Error = 0;
            if (!Identity(Record.value("original").toString(), Info, Error))
                Record["observedState"] = (Error == ERROR_FILE_NOT_FOUND || Error == ERROR_PATH_NOT_FOUND) ? "Absent" : "Unavailable";
            else Record["observedState"] = QString::number(FileId(Info)) == Record.value("fileId").toString() &&
                QString::number(Info.dwVolumeSerialNumber) == Record.value("volume").toString() ? "Still present" : "Different object at path";
        }
        Records.append(Record);
    }
    return Records;
}
}
