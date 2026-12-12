#pragma once
#include <stdint.h>
#include <stddef.h>

// 由 ZZKEEP0002950000ZZ 驱动与 ZZKEEP0002950001ZZ ZZKEEP0002950002ZZ 客户端共用。ZZKEEP0002950003ZZ 之上不传递任何指针。
namespace AegisDiagnostics {
constexpr uint32_t ProtocolVersion = 1;
constexpr uint32_t MaxRecords = 16384;
constexpr uint32_t MaxFrames = 128;
constexpr uint32_t IoCapacity = 8192;
constexpr uint32_t MissingOffset = 0xffffffffu;
constexpr uint32_t IoctlCapabilities = CTL_CODE(0x8000, 0x8C0, METHOD_BUFFERED, FILE_ANY_ACCESS);
constexpr uint32_t IoctlSetLayout = CTL_CODE(0x8000, 0x8C1, METHOD_BUFFERED, FILE_ANY_ACCESS);
constexpr uint32_t IoctlCaptureStack = CTL_CODE(0x8000, 0x8C2, METHOD_OUT_DIRECT, FILE_ANY_ACCESS);
constexpr uint32_t IoctlCaptureVad = CTL_CODE(0x8000, 0x8C3, METHOD_OUT_DIRECT, FILE_ANY_ACCESS);
constexpr uint32_t IoctlCaptureIpc = CTL_CODE(0x8000, 0x8C4, METHOD_OUT_DIRECT, FILE_ANY_ACCESS);
constexpr uint32_t IoctlReadSnapshot = CTL_CODE(0x8000, 0x8C5, METHOD_OUT_DIRECT, FILE_ANY_ACCESS);
constexpr uint32_t IoctlReleaseSnapshot = CTL_CODE(0x8000, 0x8C6, METHOD_BUFFERED, FILE_ANY_ACCESS);
constexpr uint32_t IoctlStartTrace = CTL_CODE(0x8000, 0x8C7, METHOD_BUFFERED, FILE_ANY_ACCESS);
constexpr uint32_t IoctlReadTrace = CTL_CODE(0x8000, 0x8C8, METHOD_OUT_DIRECT, FILE_ANY_ACCESS);
constexpr uint32_t IoctlStopTrace = CTL_CODE(0x8000, 0x8C9, METHOD_BUFFERED, FILE_ANY_ACCESS);

enum Feature : uint32_t { StackFeature = 1, VadFeature = 2, AlpcFeature = 4, SectionFeature = 8, FileIoFeature = 16, DiskIoFeature = 32 };
enum RecordKind : uint32_t { KernelFrame = 1, VadNode, AlpcPort, SectionHandle, SectionMapping, DiagnosticError };
enum ResultFlag : uint32_t { Truncated = 1, Partial = 2, MissingSymbols = 4, TimedOut = 8, Cancelled = 16 };
enum IoLayer : uint32_t { FileLayer = 1, DiskLayer = 2 };
enum IoFlag : uint32_t { Blocked = 1, Paging = 2, FastIo = 4, PathTruncated = 8 };
enum FieldId : uint32_t {
    ProcessVadRoot, ProcessAddressLock, TreeRoot, VadTreeNode, NodeLeft, NodeRight,
    VadStart, VadEnd, VadStartHigh, VadEndHigh, VadProtection, VadPrivate,
    VadType, VadCommit, VadCommitHigh, VadSubsection, SubsectionControlArea,
    ControlAreaFile, SectionControlArea, AlpcOwner, AlpcLock, AlpcCommunication,
    CommunicationTable, CommunicationTableLock, ConnectionPort, ServerPort, ClientPort,
    FieldCount
};
struct LayoutField { uint32_t Offset, Size, BitPosition, BitLength; };
struct KernelIdentity {
    uint64_t Base;
    uint32_t ImageSize, TimeDateStamp;
    uint8_t PdbGuid[16];
    uint32_t PdbAge, OsBuild;
};
struct LayoutProfile {
    uint32_t Size, Version;
    KernelIdentity Identity;
    LayoutField Fields[FieldCount];
};
struct Capabilities {
    uint32_t Size, Version, Features, RecordLimit;
    KernelIdentity Identity;
};
struct Request {
    uint32_t Size, Version, ProcessId, ThreadId;
    uint64_t SnapshotId;
    uint32_t Cursor, MaxEntries, TimeoutMs, Flags;
};
struct Record {
    uint32_t Kind, Flags;
    int32_t Status;
    uint32_t ProcessId, ThreadId, Reserved;
    uint64_t Id, ParentId, RelatedId, Address, EndAddress;
    uint64_t Values[6];
    uint16_t Name[128], Path[260];
};
struct SnapshotHeader {
    uint32_t Size, Version;
    int32_t Status;
    uint32_t Flags;
    uint64_t SnapshotId, StartedTime, FinishedTime;
    uint32_t TotalCount, ReturnedCount, NextCursor, RecordSize;
};
struct TraceRequest {
    uint32_t Size, Version, Layers, ProcessId;
    uint32_t DiskNumber, Reserved;
    uint16_t PathPrefix[260];
};
struct IoRecord {
    uint64_t Sequence, SessionId, StartedCounter, DurationTicks, Offset;
    uint64_t RequestedBytes, CompletedBytes;
    uint32_t ProcessId, ThreadId, Layer, Operation, DiskNumber, Flags;
    int32_t Status;
    uint32_t ControlCode;
    uint16_t Path[260];
};
struct TraceHeader {
    uint32_t Size, Version;
    uint64_t SessionId, CounterFrequency, Dropped, Completed;
    uint32_t ReturnedCount, RecordSize;
    uint32_t InFlight, Active;
};
inline bool ValidateRequest(const Request& Input, uint32_t Bytes) {
    return Bytes == sizeof(Request) && Input.Size == Bytes && Input.Version == ProtocolVersion &&
        Input.MaxEntries <= MaxRecords && Input.TimeoutMs <= 5000 && Input.Flags == 0;
}
inline bool ValidateField(const LayoutField& Field) {
    if (Field.Offset == MissingOffset) return Field.Size == 0 && Field.BitPosition == 0 && Field.BitLength == 0;
    return Field.Offset <= 0x4000 && Field.Size > 0 && Field.Size <= 0x4000 &&
        Field.Offset + Field.Size <= 0x8000 && Field.BitPosition < 64 && Field.BitLength <= 64 &&
        Field.BitPosition + Field.BitLength <= 64 &&
        (!Field.BitLength || (Field.Size <= 8 && Field.BitPosition + Field.BitLength <= Field.Size * 8));
}
inline bool ValidatePage(const SnapshotHeader& Header, uint32_t Bytes) {
    return Bytes >= sizeof(Header) && Header.Size == sizeof(Header) && Header.Version == ProtocolVersion &&
        Header.RecordSize == sizeof(Record) && Header.TotalCount <= MaxRecords &&
        Header.ReturnedCount <= Header.TotalCount && Header.ReturnedCount <= (Bytes - sizeof(Header)) / sizeof(Record) &&
        (Header.NextCursor == 0 || Header.NextCursor < Header.TotalCount);
}
static_assert(sizeof(Request) == 40, "Diagnostics request ABI");
static_assert(sizeof(KernelIdentity) == 40, "Diagnostics kernel identity ABI");
static_assert(sizeof(SnapshotHeader) == 56, "Diagnostics snapshot ABI");
static_assert(sizeof(Record) == 888, "Diagnostics record ABI");
static_assert(sizeof(IoRecord) == 608, "Diagnostics IO record ABI");
static_assert(sizeof(TraceHeader) == 56, "Diagnostics trace ABI");
static_assert(offsetof(Record, Id) == 24, "Diagnostics aligned record");
}
