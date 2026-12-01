#include "../../../../Platform/FileOperationProtocol.h"

namespace AegisFileOperations {
static NTSTATUS Identify(HANDLE File, AegisFileResult &Result) {
    IO_STATUS_BLOCK Io{};
    FILE_BASIC_INFORMATION Basic{};
    FILE_STANDARD_INFORMATION Standard{};
    FILE_INTERNAL_INFORMATION Internal{};
    UCHAR VolumeBuffer[512]{};
    NTSTATUS Status = ZwQueryInformationFile(File, &Io, &Basic, sizeof(Basic), FileBasicInformation);
    if (!NT_SUCCESS(Status)) return Status;
    Result.Attributes = Basic.FileAttributes;
    Status = ZwQueryInformationFile(File, &Io, &Standard, sizeof(Standard), FileStandardInformation);
    if (!NT_SUCCESS(Status)) return Status;
    Result.IsDirectory = Standard.Directory;
    Result.FileSize = Standard.EndOfFile.QuadPart;
    Status = ZwQueryInformationFile(File, &Io, &Internal, sizeof(Internal), FileInternalInformation);
    if (!NT_SUCCESS(Status)) return Status;
    Result.FileId = Internal.IndexNumber.QuadPart;
    Status = ZwQueryVolumeInformationFile(File, &Io, VolumeBuffer, sizeof(VolumeBuffer), FileFsVolumeInformation);
    if (!NT_SUCCESS(Status) && Status != STATUS_BUFFER_OVERFLOW) return Status;
    Result.Volume = reinterpret_cast<FILE_FS_VOLUME_INFORMATION *>(VolumeBuffer)->VolumeSerialNumber;
    return STATUS_SUCCESS;
}
static NTSTATUS Open(UNICODE_STRING &Path, ACCESS_MASK Access, PHANDLE File) {
    OBJECT_ATTRIBUTES Attributes;
    InitializeObjectAttributes(&Attributes, &Path, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, nullptr, nullptr);
    IO_STATUS_BLOCK Io{};
    return ZwCreateFile(File, Access | SYNCHRONIZE, &Attributes, &Io, nullptr, 0,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, FILE_OPEN,
        FILE_OPEN_REPARSE_POINT | FILE_SYNCHRONOUS_IO_NONALERT, nullptr, 0);
}
static NTSTATUS Rename(HANDLE File, PCWSTR Name, USHORT Bytes) {
    const ULONG Size = FIELD_OFFSET(FILE_RENAME_INFORMATION, FileName) + Bytes;
    auto *Info = static_cast<FILE_RENAME_INFORMATION *>(ExAllocatePool2(POOL_FLAG_PAGED, Size, 'oFgA'));
    if (!Info) return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(Info, Size);
    Info->ReplaceIfExists = FALSE;
    Info->FileNameLength = Bytes;
    RtlCopyMemory(Info->FileName, Name, Bytes);
    IO_STATUS_BLOCK Io{};
    NTSTATUS Status = ZwSetInformationFile(File, &Io, Info, Size, FileRenameInformation);
    ExFreePoolWithTag(Info, 'oFgA');
    return Status;
}
static NTSTATUS Execute(const AegisFileRequest &Request, UNICODE_STRING &Path, AegisFileResult &Result) {
    HANDLE File = nullptr;
    IO_STATUS_BLOCK Io{};
    Result.Stage = AegisFileOpen;
    ACCESS_MASK Access = FILE_READ_ATTRIBUTES;
    if (Request.Method) Access |= DELETE;
    if ((Request.Flags & AegisFileIgnoreReadonly) && Request.Method <= AegisFileDisposition)
        Access |= FILE_WRITE_ATTRIBUTES;
    NTSTATUS Status = Open(Path, Access, &File);
    if (!NT_SUCCESS(Status)) return Status;
    Result.Stage = AegisFileIdentify;
    Status = Identify(File, Result);
    if (NT_SUCCESS(Status) && (Request.Flags & AegisFileCheckIdentity) &&
        (Result.Volume != Request.ExpectedVolume || Result.FileId != Request.ExpectedFileId))
        Status = STATUS_FILE_INVALID;
    if (!NT_SUCCESS(Status) || Request.Method == AegisFileQuery) { ZwClose(File); return Status; }

    bool ChangedAttributes = false;
    if ((Request.Flags & AegisFileIgnoreReadonly) && (Result.Attributes & FILE_ATTRIBUTE_READONLY) &&
        Request.Method <= AegisFileDisposition) {
        Result.Stage = AegisFileAttributes;
        FILE_BASIC_INFORMATION Basic{};
        Basic.FileAttributes = Result.Attributes & ~FILE_ATTRIBUTE_READONLY;
        if (!Basic.FileAttributes) Basic.FileAttributes = FILE_ATTRIBUTE_NORMAL;
        Status = ZwSetInformationFile(File, &Io, &Basic, sizeof(Basic), FileBasicInformation);
        if (!NT_SUCCESS(Status)) { ZwClose(File); return Status; }
        ChangedAttributes = true;
    }
    USHORT OriginalLeafOffset = 0;
    for (USHORT Index = 0; Index < Path.Length / sizeof(WCHAR); ++Index)
        if (Path.Buffer[Index] == L'\\') OriginalLeafOffset = Index + 1;
    if (Request.Method == AegisFileRenameDelete) {
        Result.Stage = AegisFileRename;
        LARGE_INTEGER Time;
        KeQuerySystemTimePrecise(&Time);
        WCHAR Leaf[64]{};
        RtlStringCchPrintfW(Leaf, RTL_NUMBER_OF(Leaf), L".aegis-delete-%016llx-%016llx", Time.QuadPart, Result.FileId);
        UNICODE_STRING LeafString;
        RtlInitUnicodeString(&LeafString, Leaf);
        Status = Rename(File, Leaf, LeafString.Length);
        if (NT_SUCCESS(Status)) {
            RtlCopyMemory(Result.RenamedLeaf, Leaf, LeafString.Length);
            Result.State = AegisFileRenamed;
        }
    }
    if (NT_SUCCESS(Status)) {
        Result.Stage = AegisFileDelete;
        if (Request.Method == AegisFileNative) {
            OBJECT_ATTRIBUTES Attributes;
            InitializeObjectAttributes(&Attributes, &Path, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, nullptr, nullptr);
            Status = ZwDeleteFile(&Attributes);
        } else if (Request.Method == AegisFileDisposition) {
            FILE_DISPOSITION_INFORMATION Info{}; Info.DeleteFile = TRUE;
            Status = ZwSetInformationFile(File, &Io, &Info, sizeof(Info), FileDispositionInformation);
        } else {
            FILE_DISPOSITION_INFORMATION_EX Info{};
            Info.Flags = FILE_DISPOSITION_DELETE;
            if (Request.Method == AegisFileOnClose) Info.Flags |= FILE_DISPOSITION_ON_CLOSE;
            else Info.Flags |= FILE_DISPOSITION_POSIX_SEMANTICS;
            if (Request.Flags & AegisFileIgnoreReadonly) Info.Flags |= FILE_DISPOSITION_IGNORE_READONLY_ATTRIBUTE;
            Status = ZwSetInformationFile(File, &Io, &Info, sizeof(Info), FileDispositionInformationEx);
        }
        if (NT_SUCCESS(Status)) Result.State = AegisFileMarked;
    }
    if (!NT_SUCCESS(Status) && Result.State == AegisFileRenamed) {
        Result.RestoreStatus = Rename(File, Path.Buffer + OriginalLeafOffset,
            static_cast<USHORT>(Path.Length - OriginalLeafOffset * sizeof(WCHAR)));
        if (NT_SUCCESS(Result.RestoreStatus)) { Result.State = AegisFileUnchanged; Result.RenamedLeaf[0] = 0; }
    }
    if (!NT_SUCCESS(Status) && ChangedAttributes) {
        FILE_BASIC_INFORMATION Basic{};
        NTSTATUS Restore = ZwQueryInformationFile(File, &Io, &Basic, sizeof(Basic), FileBasicInformation);
        if (NT_SUCCESS(Restore)) {
            Basic.CreationTime.QuadPart = Basic.LastAccessTime.QuadPart = Basic.LastWriteTime.QuadPart = Basic.ChangeTime.QuadPart = 0;
            Basic.FileAttributes |= FILE_ATTRIBUTE_READONLY;
            Restore = ZwSetInformationFile(File, &Io, &Basic, sizeof(Basic), FileBasicInformation);
        }
        if (!NT_SUCCESS(Restore)) Result.RestoreStatus = Restore;
    }
    ZwClose(File);
    // 此句柄关闭后，由调用方验证最终的目录项。
    return Status;
}
}
static NTSTATUS HandleFileCapabilities(PMDV_IOCTL_CONTEXT Ctx) {
    if (Ctx->OutputLength < sizeof(AegisFileCapabilities)) return STATUS_BUFFER_TOO_SMALL;
    AegisFileCapabilities Result{};
    Result.Size = sizeof(Result); Result.Version = AegisFileProtocolVersion;
    Result.MaxPathBytes = AegisFileMaxPathBytes;
    RTL_OSVERSIONINFOW Os{}; Os.dwOSVersionInfoSize = sizeof(Os);
    if (!NT_SUCCESS(RtlGetVersion(&Os))) return STATUS_NOT_SUPPORTED;
    Result.OsBuild = Os.dwBuildNumber;
    Result.Methods = (1u << AegisFileNative) | (1u << AegisFileDisposition);
    if (Os.dwBuildNumber >= 16299) Result.Methods |= (1u << AegisFilePosix) | (1u << AegisFileOnClose) | (1u << AegisFileRenameDelete);
    RtlCopyMemory(Ctx->OutputBuffer, &Result, sizeof(Result));
    Ctx->BytesReturned = sizeof(Result); return STATUS_SUCCESS;
}
static NTSTATUS HandleFileOperation(PMDV_IOCTL_CONTEXT Ctx) {
    if (KeGetCurrentIrql() != PASSIVE_LEVEL) return STATUS_INVALID_DEVICE_STATE;
    if (Ctx->InputLength < sizeof(AegisFileRequest) || !Ctx->InputBuffer) return STATUS_INVALID_PARAMETER;
    if (Ctx->OutputLength < sizeof(AegisFileResult) || !Ctx->OutputBuffer) return STATUS_BUFFER_TOO_SMALL;
    AegisFileRequest Request;
    RtlCopyMemory(&Request, Ctx->InputBuffer, sizeof(Request));
    if (!AegisValidateFileRequest(Request, Ctx->InputLength) ||
        ((Ctx->IoControlCode == IoctlFileInspect) != (Request.Method == AegisFileQuery))) return STATUS_INVALID_PARAMETER;
    // METHOD_BUFFERED 的输入与输出共用缓冲区：写入任何结果前，先复制完整路径。
    auto *Buffer = static_cast<PWCHAR>(ExAllocatePool2(POOL_FLAG_PAGED, Request.PathBytes + sizeof(WCHAR), 'oFgA'));
    if (!Buffer) return STATUS_INSUFFICIENT_RESOURCES;
    RtlCopyMemory(Buffer, static_cast<PUCHAR>(Ctx->InputBuffer) + sizeof(Request), Request.PathBytes);
    Buffer[Request.PathBytes / sizeof(WCHAR)] = 0;
    bool Valid = Request.PathBytes >= 8 && Buffer[0] == L'\\';
    for (ULONG Index = 0; Index < Request.PathBytes / sizeof(WCHAR); ++Index) if (!Buffer[Index]) Valid = false;
    UNICODE_STRING Path{static_cast<USHORT>(Request.PathBytes), static_cast<USHORT>(Request.PathBytes + 2), Buffer};
    UNICODE_STRING DosPrefix = RTL_CONSTANT_STRING(L"\\??\\");
    UNICODE_STRING DevicePrefix = RTL_CONSTANT_STRING(L"\\Device\\");
    Valid = Valid && (RtlPrefixUnicodeString(&DosPrefix, &Path, TRUE) || RtlPrefixUnicodeString(&DevicePrefix, &Path, TRUE));
    AegisFileResult Result{}; Result.Size = sizeof(Result); Result.Version = AegisFileProtocolVersion;
    Result.Status = Valid ? AegisFileOperations::Execute(Request, Path, Result) : STATUS_OBJECT_PATH_SYNTAX_BAD;
    ExFreePoolWithTag(Buffer, 'oFgA');
    RtlCopyMemory(Ctx->OutputBuffer, &Result, sizeof(Result));
    Ctx->BytesReturned = sizeof(Result);
    // 回复有效时传输即视为成功；操作本身的 NTSTATUS 保留在 Result 中。
    return STATUS_SUCCESS;
}
