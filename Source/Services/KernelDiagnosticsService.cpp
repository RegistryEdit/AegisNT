#include "KernelDiagnosticsService.h"
#include "DiagnosticsSymbols.h"
#include <QJsonArray>
#include <QDateTime>
#include <cstring>

namespace AegisNT {
using namespace AegisDiagnostics;
QString DiagnosticsHex(quint64 Value) { return "0x" + QString::number(Value, 16).toUpper(); }
namespace {
QString Text(const uint16_t* Value, size_t Limit) {
    size_t Length = 0; while (Length < Limit && Value[Length]) ++Length;
    return QString::fromUtf16(reinterpret_cast<const char16_t*>(Value), Length);
}
class KernelDiagnosticsService final : public IKernelDiagnosticsService {
public:
    ~KernelDiagnosticsService() override { if (Device != INVALID_HANDLE_VALUE) CloseHandle(Device); }
    DiagnosticsResult Capture(unsigned Tab, DWORD Pid, DWORD Tid, std::atomic_bool& Cancel) override {
        std::lock_guard Lock(Mutex);
        DiagnosticsResult Result;
        if (Tab == 0) Result.Extra = CaptureUserThread(Pid, Tid, Cancel);
        if (Cancel) { Result.Error = "Cancelled"; return Result; }
        Capabilities Caps{}; DWORD Returned = 0;
        Result.Error = Call(IoctlCapabilities, nullptr, 0, &Caps, sizeof(Caps), Returned);
        if (!Result.Error.isEmpty()) return Result;
        if (Returned != sizeof(Caps) || Caps.Size != sizeof(Caps) || Caps.Version != ProtocolVersion) {
            Result.Error = "Driver diagnostics protocol mismatch"; return Result;
        }
        const QString SymbolError = Symbols.LoadKernel(Caps.Identity);
        Result.Extra["SymbolStatus"] = SymbolError.isEmpty() ? "Matched kernel PDB" : SymbolError;
        Result.Extra["OsBuild"] = qint64(Caps.Identity.OsBuild);
        Result.Extra["KernelBase"] = DiagnosticsHex(Caps.Identity.Base);
        if (SymbolError.isEmpty() && Tab != 0) {
            auto Profile = Symbols.Layout(Caps.Identity);
            QString Error = Call(IoctlSetLayout, &Profile, sizeof(Profile), nullptr, 0, Returned);
            if (!Error.isEmpty()) Result.Extra["LayoutError"] = Error;
        }
        if (Cancel) { Result.Error = "Cancelled"; return Result; }
        Request Input{}; Input.Size = sizeof(Input); Input.Version = ProtocolVersion;
        Input.ProcessId = Pid; Input.ThreadId = Tid; Input.MaxEntries = 256; Input.TimeoutMs = Tab == 0 ? 1000 : 5000;
        DWORD Code = Tab == 0 ? IoctlCaptureStack : Tab == 1 ? IoctlCaptureVad : IoctlCaptureIpc;
        std::vector<unsigned char> Buffer(sizeof(SnapshotHeader) + 256 * sizeof(Record));
        uint64_t SnapshotId = 0; uint32_t ExpectedTotal = 0;
        for (unsigned Page = 0; Page <= MaxRecords / 256 && !Cancel; ++Page) {
            Result.Error = Call(Code, &Input, sizeof(Input), Buffer.data(), static_cast<DWORD>(Buffer.size()), Returned);
            if (!Result.Error.isEmpty()) break;
            SnapshotHeader Header{}; if (Returned >= sizeof(Header)) std::memcpy(&Header, Buffer.data(), sizeof(Header));
            if (!ValidatePage(Header, Returned) || (!Header.SnapshotId) ||
                (Page && (Header.SnapshotId != SnapshotId || Header.TotalCount != ExpectedTotal)) ||
                Header.ReturnedCount > Header.TotalCount - static_cast<uint32_t>(Result.Records.size()) ||
                (Header.NextCursor && Header.NextCursor != Result.Records.size() + Header.ReturnedCount) ||
                (Header.NextCursor && Header.NextCursor <= Input.Cursor)) {
                Result.Error = "Invalid or stale snapshot page"; break;
            }
            SnapshotId = Header.SnapshotId; ExpectedTotal = Header.TotalCount; Result.Header = Header;
            const auto Begin = Result.Records.size(); Result.Records.resize(Begin + Header.ReturnedCount);
            if (Header.ReturnedCount) std::memcpy(Result.Records.data() + Begin, Buffer.data() + sizeof(Header), Header.ReturnedCount * sizeof(Record));
            if (!Header.NextCursor) {
                if (Result.Records.size() != Header.TotalCount) Result.Error = "Incomplete snapshot page sequence";
                break;
            }
            Code = IoctlReadSnapshot; Input.SnapshotId = SnapshotId; Input.Cursor = Header.NextCursor;
        }
        Input.SnapshotId = SnapshotId;
        if (SnapshotId) { DWORD Ignored = 0; Call(IoctlReleaseSnapshot, &Input, sizeof(Input), nullptr, 0, Ignored); }
        if (Cancel) Result.Error = "Cancelled";
        QJsonArray KernelSymbols;
        if (Tab == 0) for (const auto& Item : Result.Records) {
            if (Cancel) break;
            KernelSymbols.append(QJsonObject{{"Address", DiagnosticsHex(Item.Address)}, {"Symbol", Symbols.Resolve(Item.Address)}});
        }
        Result.Extra["KernelSymbols"] = KernelSymbols;
        return Result;
    }
    QString StartTrace(const TraceRequest& Input) override {
        std::lock_guard Lock(Mutex); DWORD Returned = 0;
        return Call(IoctlStartTrace, &Input, sizeof(Input), nullptr, 0, Returned);
    }
    IoTraceResult ReadTrace(bool Stop) override {
        std::lock_guard Lock(Mutex);
        IoTraceResult Result; DWORD Returned = 0;
        if (Stop) {
            Result.Error = Call(IoctlStopTrace, nullptr, 0, nullptr, 0, Returned);
            if (!Result.Error.isEmpty()) return Result;
        }
        std::vector<unsigned char> Buffer(sizeof(TraceHeader) + 256 * sizeof(IoRecord));
        Result.Error = Call(IoctlReadTrace, nullptr, 0, Buffer.data(), static_cast<DWORD>(Buffer.size()), Returned);
        if (!Result.Error.isEmpty()) return Result;
        if (Returned >= sizeof(TraceHeader)) std::memcpy(&Result.Header, Buffer.data(), sizeof(TraceHeader));
        const auto& Header = Result.Header;
        if (Header.Size != sizeof(TraceHeader) || Header.Version != ProtocolVersion || Header.RecordSize != sizeof(IoRecord) ||
            !Header.CounterFrequency || Header.ReturnedCount > 256 || Returned != sizeof(Header) + Header.ReturnedCount * sizeof(IoRecord)) {
            Result.Error = "Malformed trace page"; return Result;
        }
        Result.Records.resize(Header.ReturnedCount);
        if (Header.ReturnedCount) std::memcpy(Result.Records.data(), Buffer.data() + sizeof(Header), Header.ReturnedCount * sizeof(IoRecord));
        for (const auto& Item : Result.Records) if (Item.SessionId != Header.SessionId) { Result.Error = "Stale trace generation"; Result.Records.clear(); break; }
        return Result;
    }
private:
    QString Call(DWORD Code, const void* Input, DWORD InputSize, void* Output, DWORD OutputSize, DWORD& Returned) {
        if (Device == INVALID_HANDLE_VALUE) Device = CreateFileW(L"\\\\.\\AegisCore", GENERIC_READ | GENERIC_WRITE,
            FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (Device == INVALID_HANDLE_VALUE) return QString("Driver open failed (%1)").arg(GetLastError());
        Returned = 0;
        if (!DeviceIoControl(Device, Code, const_cast<void*>(Input), InputSize, Output, OutputSize, &Returned, nullptr)) {
            const DWORD Error = GetLastError();
            return QString("Diagnostics IOCTL %1 failed (%2)").arg(DiagnosticsHex(Code)).arg(Error);
        }
        return {};
    }
    HANDLE Device = INVALID_HANDLE_VALUE;
    std::mutex Mutex;
    DiagnosticsSymbols Symbols;
};
}
std::shared_ptr<IKernelDiagnosticsService> CreateKernelDiagnosticsService() { return std::make_shared<KernelDiagnosticsService>(); }
QJsonObject DiagnosticsJson(const DiagnosticsResult& Result) {
    QJsonArray Records;
    for (const auto& Item : Result.Records) {
        QJsonArray Values; for (auto Value : Item.Values) Values.append(DiagnosticsHex(Value));
        Records.append(QJsonObject{{"Kind", int(Item.Kind)}, {"Flags", int(Item.Flags)}, {"Status", DiagnosticsHex(uint32_t(Item.Status))},
            {"ProcessId", qint64(Item.ProcessId)}, {"ThreadId", qint64(Item.ThreadId)}, {"Id", DiagnosticsHex(Item.Id)},
            {"ParentId", DiagnosticsHex(Item.ParentId)}, {"RelatedId", DiagnosticsHex(Item.RelatedId)},
            {"Address", DiagnosticsHex(Item.Address)}, {"EndAddress", DiagnosticsHex(Item.EndAddress)},
            {"Values", Values}, {"Name", Text(Item.Name, 128)}, {"Path", Text(Item.Path, 260)}});
    }
    return {{"SchemaVersion", 1}, {"CapturedUtc", QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)},
        {"SnapshotId", DiagnosticsHex(Result.Header.SnapshotId)}, {"Status", DiagnosticsHex(uint32_t(Result.Header.Status))},
        {"Flags", int(Result.Header.Flags)}, {"Error", Result.Error}, {"Extra", Result.Extra}, {"Records", Records}};
}
QJsonObject IoTraceJson(const IoTraceResult& Result) {
    QJsonArray Records;
    for (const auto& Item : Result.Records) Records.append(QJsonObject{
        {"Sequence", QString::number(Item.Sequence)}, {"SessionId", QString::number(Item.SessionId)},
        {"ProcessId", qint64(Item.ProcessId)}, {"ThreadId", qint64(Item.ThreadId)}, {"Layer", int(Item.Layer)},
        {"Operation", int(Item.Operation)}, {"DiskNumber", qint64(Item.DiskNumber)}, {"Offset", QString::number(Item.Offset)},
        {"RequestedBytes", QString::number(Item.RequestedBytes)}, {"CompletedBytes", QString::number(Item.CompletedBytes)},
        {"DurationMs", Result.Header.CounterFrequency ? double(Item.DurationTicks) * 1000 / Result.Header.CounterFrequency : 0},
        {"Status", DiagnosticsHex(uint32_t(Item.Status))}, {"Flags", int(Item.Flags)}, {"Path", Text(Item.Path, 260)}});
    return {{"SchemaVersion", 1}, {"SessionId", QString::number(Result.Header.SessionId)}, {"Dropped", QString::number(Result.Header.Dropped)},
        {"Completed", QString::number(Result.Header.Completed)}, {"InFlight", qint64(Result.Header.InFlight)},
        {"Active", bool(Result.Header.Active)}, {"Error", Result.Error}, {"Records", Records}};
}
}
