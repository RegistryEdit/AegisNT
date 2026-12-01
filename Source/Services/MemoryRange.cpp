#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "MemoryRange.h"
#include "../../External/Zydis/Zydis.h"
#include <algorithm>
#include <limits>
#include <memory>
#include <windows.h>

namespace AegisNT::MemoryRange {
namespace {
struct CloseProcess {
    void operator()(void *handle) const { CloseHandle(handle); }
};
using Process = std::unique_ptr<void, CloseProcess>;
quint64 creationTime(HANDLE handle) {
    FILETIME created{}, exit{}, kernel{}, user{};
    if (!GetProcessTimes(handle, &created, &exit, &kernel, &user)) return 0;
    return (quint64(created.dwHighDateTime) << 32) | created.dwLowDateTime;
}
Machine architecture(HANDLE process) {
    USHORT guest = 0, native = 0;
    if (!IsWow64Process2(process, &guest, &native)) return Machine::Unknown;
    switch (guest == IMAGE_FILE_MACHINE_UNKNOWN ? native : guest) {
        case IMAGE_FILE_MACHINE_I386: return Machine::X86;
        case IMAGE_FILE_MACHINE_AMD64: return Machine::X64;
        default: return Machine::Unknown;
    }
}
bool writableData(HANDLE process, quint64 address, size_t count) {
    MEMORY_BASIC_INFORMATION info{};
    if (!VirtualQueryEx(process, reinterpret_cast<void *>(address), &info, sizeof(info)))
        return false;
    const auto offset = address - reinterpret_cast<quint64>(info.BaseAddress);
    return info.State == MEM_COMMIT && (info.Protect == PAGE_READWRITE || info.Protect == PAGE_WRITECOPY)
        && offset <= info.RegionSize && count <= info.RegionSize - offset;
}
bool matches(HANDLE process, quint64 address, const QByteArray &expected) {
    QByteArray current(expected.size(), 0);
    SIZE_T read = 0;
    return ReadProcessMemory(process, reinterpret_cast<void *>(address), current.data(),
                             current.size(), &read) && read == SIZE_T(current.size()) && current == expected;
}
}

bool parseAddress(QString text, quint64 &address) {
    text = text.trimmed();
    if (text.startsWith("0x", Qt::CaseInsensitive)) text.remove(0, 2);
    if (text.isEmpty()) return false;
    for (const QChar c : text) {
        const auto n = c.toLower().unicode();
        if (!(n >= '0' && n <= '9') && !(n >= 'a' && n <= 'f')) return false;
    }
    bool ok = false;
    address = text.toULongLong(&ok, 16);
    return ok;
}
bool parsePid(const QString &text, quint32 &pid) {
    const auto value = text.trimmed();
    if (value.isEmpty()) return false;
    for (const QChar c : value) if (c < '0' || c > '9') return false;
    bool ok = false;
    pid = value.toUInt(&ok, 10);
    return ok && pid != 0;
}
int Range::lengthAt(quint64 address) const {
    if (address < first || address > last) return 0;
    return 1 + int(std::min<quint64>(PageSize - 1, last - address));
}
QString hexAddress(quint64 address) { return "0x" + QString::number(address, 16).toUpper(); }

Snapshot readPage(Target target, Range range, quint64 base, const KernelReader &reader) {
    Snapshot page{target, range, base};
    const int size = range.lengthAt(base);
    page.bytes.resize(size);
    page.bytes.fill(0);
    page.readable.resize(size);
    page.writable.resize(size);
    Process process;
    if (target.space == Space::Process) {
        if (!target.pid) { page.error = ERROR_INVALID_PARAMETER; return page; }
        process.reset(OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, target.pid));
        if (!process) { page.error = GetLastError(); return page; }
        page.created = creationTime(process.get());
        page.machine = architecture(process.get());
    } else {
        page.machine = Machine::X64;
    }
    for (int i = 0; i < size;) {
        const quint64 address = base + i;
        const int count = std::min(size - i, PageSize - int(address % PageSize));
        int actual = 0;
        bool editable = false;
        if (target.space == Space::Kernel) {
            if (reader) actual = reader(address, page.bytes.data() + i, count, target.method, page.error);
        } else {
            SIZE_T got = 0;
            if (!ReadProcessMemory(process.get(), reinterpret_cast<void *>(address),
                                   page.bytes.data() + i, count, &got)) page.error = GetLastError();
            actual = int(std::min<SIZE_T>(got, count));
            editable = page.created && writableData(process.get(), address, actual);
        }
        actual = std::clamp(actual, 0, count);
        page.readable.fill(true, i, i + actual);
        if (editable) page.writable.fill(true, i, i + actual);
        i += count;
    }
    return page;
}

QVector<Change> differences(const Snapshot &page, const QByteArray &edited) {
    QVector<Change> result;
    if (edited.size() != page.bytes.size()) return result;
    for (int i = 0; i < edited.size();) {
        if (!page.writable.testBit(i) || page.bytes[i] == edited[i]) { ++i; continue; }
        const int start = i++;
        while (i < edited.size() && page.writable.testBit(i) && page.bytes[i] != edited[i]
               && (page.base + i) % PageSize != 0) ++i;
        result.push_back({start, page.bytes.mid(start, i - start), edited.mid(start, i - start)});
    }
    return result;
}
bool fits(const Transaction &tx, const Snapshot &page) {
    if (page.target.space != Space::Process || tx.target != page.target || tx.base != page.base
        || !page.created || tx.created != page.created || tx.changes.isEmpty()) return false;
    for (const auto &change : tx.changes) {
        if (change.offset < 0 || change.before.isEmpty() || change.before.size() != change.after.size()
            || change.offset > page.bytes.size() - change.before.size()) return false;
        for (int j = 0; j < change.before.size(); ++j)
            if (!page.writable.testBit(change.offset + j)) return false;
    }
    return true;
}
QString apply(const Snapshot &page, const Transaction &tx, bool restore) {
    if (!fits(tx, page)) return "The transaction is outside this writable page.";
    Process process(OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ | PROCESS_VM_WRITE
                                | PROCESS_VM_OPERATION, FALSE, tx.target.pid));
    if (!process || creationTime(process.get()) != tx.created)
        return "Process identity or write access could not be verified.";
    auto original = [restore](const Change &c) -> const QByteArray & { return restore ? c.after : c.before; };
    auto desired = [restore](const Change &c) -> const QByteArray & { return restore ? c.before : c.after; };
    auto ready = [&](const Change &c) {
        return writableData(process.get(), page.base + c.offset, c.before.size())
            && matches(process.get(), page.base + c.offset, original(c));
    };
    for (const auto &change : tx.changes)
        if (!ready(change)) return "Memory contents or access permissions changed. Read the page again.";
    QVector<QPair<int, int>> written;
    for (int i = 0; i < tx.changes.size(); ++i) {
        const auto &c = tx.changes[i];
        const quint64 address = page.base + c.offset;
        SIZE_T n = 0;
        const auto &data = desired(c);
        const bool success = ready(c) && WriteProcessMemory(process.get(), reinterpret_cast<void *>(address),
                                                            data.constData(), data.size(), &n);
        if (n) written.append({i, int(n)});
        if (success && n == SIZE_T(data.size()) && matches(process.get(), address, data)) continue;
        bool restored = true;
        for (auto it = written.crbegin(); it != written.crend(); ++it) {
            const auto &entry = tx.changes[it->first];
            const quint64 start = page.base + entry.offset;
            const auto before = original(entry).left(it->second);
            SIZE_T reset = 0;
            if (!writableData(process.get(), start, before.size())
                || !matches(process.get(), start, desired(entry).left(it->second))
                || !WriteProcessMemory(process.get(), reinterpret_cast<void *>(start), before.constData(),
                                       before.size(), &reset) || reset != SIZE_T(before.size())
                || !matches(process.get(), start, before)) restored = false;
        }
        return restored ? "Write verification failed. Original bytes retained or restored."
                        : "Write verification failed. Some bytes could not be restored.";
    }
    return {};
}

Listing decode(const Snapshot &page, Machine machine, const QByteArray &prefix) {
    Listing result;
    if (machine == Machine::Unknown) return result;
    const bool wide = machine == Machine::X64;
    ZydisDecoder decoder;
    ZydisFormatter formatter;
    ZydisDecoderInit(&decoder, wide ? ZYDIS_MACHINE_MODE_LONG_64 : ZYDIS_MACHINE_MODE_LEGACY_32,
                     wide ? ZYDIS_STACK_WIDTH_64 : ZYDIS_STACK_WIDTH_32);
    ZydisFormatterInit(&formatter, ZYDIS_FORMATTER_STYLE_INTEL);
    for (int i = 0; i < page.bytes.size();) {
        const int first = i;
        const bool readable = page.readable.testBit(i++);
        while (i < page.bytes.size() && page.readable.testBit(i) == readable) ++i;
        quint64 base = page.base + first;
        if (!readable) {
            result.rows.append({base, {}, QStringLiteral("Unreadable")});
            continue;
        }
        QByteArray data = page.bytes.mid(first, i - first);
        if (first == 0 && prefix.size() < ZYDIS_MAX_INSTRUCTION_LENGTH && quint64(prefix.size()) <= base) {
            data.prepend(prefix);
            base -= prefix.size();
        }
        for (int offset = 0; offset < data.size();) {
            ZydisDecodedInstruction instruction{};
            ZydisDecodedOperand operands[ZYDIS_MAX_OPERAND_COUNT]{};
            auto status = ZydisDecoderDecodeFull(&decoder, data.constData() + offset,
                                                 data.size() - offset, &instruction, operands);
            if (status == ZYDIS_STATUS_NO_MORE_DATA) {
                auto bytes = data.mid(offset);
                result.rows.append({base + offset, bytes, QStringLiteral("Incomplete instruction")});
                if (i == page.bytes.size() && quint64(i - 1) < page.range.last - page.base)
                    result.tail = bytes;
                break;
            }
            char text[256]{};
            if (ZYAN_SUCCESS(status) && ZYAN_SUCCESS(ZydisFormatterFormatInstruction(&formatter, &instruction,
                    operands, instruction.operand_count_visible, text, sizeof(text), base + offset, nullptr))) {
                result.rows.append({base + offset, data.mid(offset, instruction.length), QString::fromLatin1(text)});
                offset += instruction.length;
            } else {
                result.rows.append({base + offset, data.mid(offset, 1), QStringLiteral("Invalid instruction")});
                ++offset;
            }
        }
    }
    return result;
}
} // namespace AegisNT::MemoryRange
