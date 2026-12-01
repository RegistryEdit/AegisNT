#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include "MemoryScan.h"
#include <QRegularExpression>
#include <algorithm>

namespace AegisNT {
bool ParseMemoryPattern(const QString &Text, QVector<int> &Pattern, QString &Error) {
    Pattern.clear(); Error.clear();
    const auto Tokens = Text.split(QRegularExpression("[\\s,]+"), Qt::SkipEmptyParts);
    if (Tokens.isEmpty() || Tokens.size() > 256) { Error = "Enter 1-256 pattern bytes"; return false; }
    bool Concrete = false;
    for (QString Token : Tokens) {
        if (Token == "??" || Token == "?" || Token == "*") { Pattern.append(-1); continue; }
        if (Token.startsWith("0x", Qt::CaseInsensitive)) Token.remove(0, 2);
        bool Ok = false; const auto V = Token.toUInt(&Ok, 16);
        if (!Ok || Token.size() > 2 || V > 255) { Error = "Invalid pattern byte: " + Token; return false; }
        Pattern.append(int(V)); Concrete = true;
    }
    if (!Concrete) { Error = "At least one concrete byte is required"; return false; }
    return true;
}
bool MemoryPatternMatches(const QByteArray &Bytes, const QVector<int> &Pattern) {
    if (Pattern.isEmpty() || Bytes.size() != Pattern.size()) return false;
    for (qsizetype I = 0; I < Pattern.size(); ++I) if (Pattern[I] >= 0 && static_cast<unsigned char>(Bytes[I]) != Pattern[I]) return false;
    return true;
}
namespace {
bool Readable(DWORD Protect) {
    if (Protect & PAGE_GUARD) return false;
    const auto P = Protect & 0xff;
    return P == PAGE_READONLY || P == PAGE_READWRITE || P == PAGE_WRITECOPY ||
           P == PAGE_EXECUTE_READ || P == PAGE_EXECUTE_READWRITE || P == PAGE_EXECUTE_WRITECOPY;
}
}
MemoryScanResult ScanProcessMemory(quint32 Pid, const QString &Mode, const QString &Text,
                                   const MemoryScanSnapshot &Previous, OperationTask &Task) {
    MemoryScanResult R; R.Snapshot.Pid = Pid;
    const bool First = Mode == "first";
    if (!Pid || (!First && Mode != "match" && Mode != "changed" && Mode != "unchanged")) { R.Error = "Invalid process or scan mode"; return R; }
    QVector<int> Pattern;
    if ((First || Mode == "match") && !ParseMemoryPattern(Text, Pattern, R.Error)) return R;
    R.Snapshot.Width = First ? int(Pattern.size()) : Previous.Width;
    if (!First && (Previous.Pid != Pid || !Previous.Created || Previous.Width < 1 || Previous.Width > 256 ||
                   (Mode == "match" && Pattern.size() != Previous.Width))) {
        R.Error = "Refinement requires the same process and pattern width as the initial scan"; return R;
    }
    struct ProcessHandle { HANDLE H; ~ProcessHandle() { if (H) CloseHandle(H); } } Process{
        OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, Pid)};
    if (!Process.H) { R.Error = QString("OpenProcess failed: %1").arg(GetLastError()); return R; }
    FILETIME Created{}, Exit{}, Kernel{}, User{};
    if (!GetProcessTimes(Process.H, &Created, &Exit, &Kernel, &User)) { R.Error = "Cannot verify process creation time"; return R; }
    R.Snapshot.Created = (quint64(Created.dwHighDateTime) << 32) | Created.dwLowDateTime;
    if (!First && R.Snapshot.Created != Previous.Created) { R.Error = "Process identity changed; start a new scan"; return R; }
    Task.SetRequest({{"operation", "memory.scan"}, {"mode", Mode}, {"pid", qint64(Pid)}, {"created", QString::number(R.Snapshot.Created)}, {"width", R.Snapshot.Width}});
    if (!First) {
        Task.SetTotal(Previous.Hits.size());
        for (const auto &Old : Previous.Hits) {
            if (Task.IsCancelled()) return R;
            MEMORY_BASIC_INFORMATION Mbi{};
            if (Old.Bytes.size() != Previous.Width || !VirtualQueryEx(Process.H, reinterpret_cast<void *>(Old.Address), &Mbi, sizeof(Mbi)) ||
                Mbi.State != MEM_COMMIT || !Readable(Mbi.Protect) || quint64(Mbi.BaseAddress) != Old.RegionBase || Mbi.Type != Old.Type) { ++R.Unreadable; continue; }
            QByteArray Bytes(Previous.Width, Qt::Uninitialized); SIZE_T Read = 0;
            if (!ReadProcessMemory(Process.H, reinterpret_cast<void *>(Old.Address), Bytes.data(), Bytes.size(), &Read) || Read != Bytes.size()) { ++R.Unreadable; continue; }
            R.BytesRead += Read;
            const bool Keep = Mode == "match" ? MemoryPatternMatches(Bytes, Pattern) : Mode == "changed" ? Bytes != Old.Bytes : Bytes == Old.Bytes;
            if (Keep) { auto Hit = Old; Hit.Bytes = Bytes; Hit.Protect = Mbi.Protect; R.Snapshot.Hits.append(Hit); }
        }
        return R;
    }
    constexpr quint64 Limit = 512ull << 20; constexpr int MaxHits = 1000, ChunkSize = 1 << 20;
    quint64 Address = 0; MEMORY_BASIC_INFORMATION Mbi{};
    while (!Task.IsCancelled() && R.BytesRead < Limit && R.Snapshot.Hits.size() < MaxHits &&
           VirtualQueryEx(Process.H, reinterpret_cast<void *>(Address), &Mbi, sizeof(Mbi))) {
        const quint64 Base = quint64(Mbi.BaseAddress), Size = Mbi.RegionSize;
        if (Mbi.State == MEM_COMMIT && Readable(Mbi.Protect)) {
            QByteArray Tail;
            for (quint64 Offset = 0; Offset < Size && R.BytesRead < Limit && R.Snapshot.Hits.size() < MaxHits && !Task.IsCancelled();) {
                Task.SetCurrent(QString("0x%1").arg(Base + Offset, 0, 16));
                const auto Take = static_cast<int>(std::min({quint64(ChunkSize), Size - Offset, Limit - R.BytesRead}));
                QByteArray Bytes(Take, Qt::Uninitialized); SIZE_T Read = 0;
                const bool Ok = ReadProcessMemory(Process.H, reinterpret_cast<void *>(Base + Offset), Bytes.data(), Take, &Read) != FALSE;
                if (!Read) { ++R.Unreadable; Tail.clear(); Offset += Take; continue; }
                Bytes.resize(Read); const auto Joined = Tail + Bytes; const auto Start = Base + Offset - Tail.size();
                R.BytesRead += Read;
                for (qsizetype I = 0; I + Pattern.size() <= Joined.size() && R.Snapshot.Hits.size() < MaxHits; ++I) {
                    if ((I & 4095) == 0 && Task.IsCancelled()) return R;
                    bool Match = true;
                    for (qsizetype J = 0; J < Pattern.size(); ++J) if (Pattern[J] >= 0 && static_cast<unsigned char>(Joined[I + J]) != Pattern[J]) { Match = false; break; }
                    if (Match) R.Snapshot.Hits.append({Start + quint64(I), Base, Mbi.Protect, Mbi.Type, Joined.mid(I, Pattern.size())});
                }
                Tail = Joined.right(std::min<qsizetype>(Joined.size(), Pattern.size() - 1)); Offset += Read;
                if (!Ok) { ++R.Unreadable; Tail.clear(); Offset += Take - Read; }
            }
        }
        if (!Size || Base + Size <= Base) break;
        Address = Base + Size;
    }
    R.Truncated = R.BytesRead >= Limit || R.Snapshot.Hits.size() >= MaxHits;
    return R;
}
}
