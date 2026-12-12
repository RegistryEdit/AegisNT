#pragma once
#include <stdint.h>

// 用户态/内核态共享 ABI。所有文本均为 UTF-16；字节数不包含终止符。
#define AegisFileProtocolVersion 1u
#define AegisFileMaxPathBytes 65532u
#define IoctlFileCapabilities CTL_CODE(0x8000, 0x8A0, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IoctlFileInspect     CTL_CODE(0x8000, 0x8A1, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IoctlFileRemove    CTL_CODE(0x8000, 0x8A2, METHOD_BUFFERED, FILE_ANY_ACCESS)

enum AegisFileMethod : uint32_t {
    AegisFileQuery = 0, AegisFileNative = 1, AegisFileDisposition = 2,
    AegisFilePosix = 3, AegisFileOnClose = 4, AegisFileRenameDelete = 5
};
enum AegisFileStage : uint32_t {
    AegisFileValidate = 0, AegisFileOpen = 1, AegisFileIdentify = 2,
    AegisFileAttributes = 3, AegisFileRename = 4, AegisFileDelete = 5,
    AegisFileRestore = 6, AegisFileVerify = 7
};
enum AegisFileState : uint32_t {
    AegisFileUnchanged = 0, AegisFileMarked = 1, AegisFileRenamed = 2,
    AegisFileGone = 3, AegisFileUnknown = 4
};
#define AegisFileIgnoreReadonly 1u
#define AegisFileCheckIdentity  2u
#define AegisFileKnownFlags (AegisFileIgnoreReadonly | AegisFileCheckIdentity)

struct AegisFileRequest {
    uint32_t Size, Version, Method, Flags;
    uint32_t PathBytes, Reserved;
    uint64_t ExpectedVolume, ExpectedFileId;
    // 此头部后紧跟 PathBytes 字节的 UTF-16 文本。
};
struct AegisFileResult {
    uint32_t Size, Version;
    int32_t Status, RestoreStatus;
    uint32_t Stage, State, Attributes, IsDirectory;
    uint64_t Volume, FileId, FileSize;
    uint16_t RenamedLeaf[64];
};
struct AegisFileCapabilities {
    uint32_t Size, Version, Methods, MaxPathBytes;
    uint32_t OsBuild, Reserved;
};
static_assert(sizeof(AegisFileRequest) == 40, "file request ABI");
static_assert(sizeof(AegisFileResult) == 184, "file result ABI");
static_assert(sizeof(AegisFileCapabilities) == 24, "file capabilities ABI");

inline bool AegisValidateFileRequest(const AegisFileRequest &Request, uint32_t InputBytes) {
    return Request.Version == AegisFileProtocolVersion && Request.Size == InputBytes &&
        Request.Reserved == 0 && !(Request.Flags & ~AegisFileKnownFlags) &&
        Request.PathBytes > 0 && Request.PathBytes <= AegisFileMaxPathBytes &&
        (Request.PathBytes & 1) == 0 && InputBytes >= sizeof(Request) &&
        Request.PathBytes == InputBytes - sizeof(Request) && Request.Method <= AegisFileRenameDelete;
}
