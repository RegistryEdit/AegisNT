#include "GuestMemory.h"

namespace AegisNT::Monitor {
GuestMemory::GuestMemory(ReadPhysical read, void* context, const RamRange* ram,
                         std::size_t count, unsigned bits, bool la57) noexcept
    : reader(read), opaque(context), ranges(ram), rangeCount(count), fiveLevels(la57) {
    if (!reader || !ranges || !count || count > 1024 || bits < 32 || bits > 52) return;
    physicalMask = ((std::uint64_t{1} << bits) - 1) & ~std::uint64_t{0xfff};
    std::uint64_t end = 0;
    for (std::size_t i = 0; i < count; ++i) {
        if (!ranges[i].length || ranges[i].first > UINT64_MAX - ranges[i].length ||
            (i && ranges[i].first < end) ||
            ranges[i].first + ranges[i].length - 1 > (physicalMask | 0xfff)) return;
        end = ranges[i].first + ranges[i].length;
    }
    valid = true;
}
bool GuestMemory::IsCanonical(std::uint64_t address) noexcept {
    const auto high = address >> 48;
    return (address & (std::uint64_t{1} << 47)) ? high == 0xffff : high == 0;
}
bool GuestMemory::IsRam(std::uint64_t physical, std::size_t bytes) const noexcept {
    if (!bytes || physical > UINT64_MAX - bytes) return false;
    const auto end = physical + bytes;
    auto cursor = physical;
    // 允许连续的 RAM 描述符；跨越差距则不然。
    for (std::size_t i = 0; i < rangeCount; ++i) {
        const auto rangeEnd = ranges[i].first + ranges[i].length;
        if (rangeEnd <= cursor) continue;
        if (ranges[i].first > cursor) return false;
        if (rangeEnd >= end) return true;
        cursor = rangeEnd;
    }
    return false;
}
MemoryResult GuestMemory::ReadRam(std::uint64_t physical, void* destination, std::size_t bytes) const noexcept {
    if (!valid || (!destination && bytes)) return {MemoryStatus::InvalidArgument, 0, physical};
    if (!bytes) return {MemoryStatus::Ok, 0, 0};
    if (bytes > MaxRead) return {MemoryStatus::LimitExceeded, 0, physical};
    if (physical > UINT64_MAX - bytes) return {MemoryStatus::Overflow, 0, physical};
    if (!IsRam(physical, bytes)) return {MemoryStatus::PhysicalNotRam, 0, physical};
    if (!reader(opaque, physical, destination, bytes)) return {MemoryStatus::ReadFault, 0, physical};
    return {MemoryStatus::Ok, bytes, 0};
}
Translation GuestMemory::Translate(std::uint64_t cr3, std::uint64_t address) const noexcept {
    if (!valid) return {MemoryStatus::InvalidArgument};
    if (fiveLevels) return {MemoryStatus::UnsupportedPaging};
    if (!IsCanonical(address)) return {MemoryStatus::NonCanonical};
    // PCID 允许在低 12 位中。位 63 是 MOV CR3 无刷新提示；
    // 在这里被忽略，永远不会被视为物理地址位。
    if (cr3 & ~(physicalMask | std::uint64_t{0xfff} | (std::uint64_t{1} << 63)))
        return {MemoryStatus::InvalidPhysicalBits};
    std::uint64_t table = cr3 & physicalMask;
    const unsigned shifts[]{39, 30, 21, 12};
    for (unsigned level = 0; level < 4; ++level) {
        const auto index = (address >> shifts[level]) & 0x1ff;
        std::uint64_t entry = 0;
        const auto result = ReadRam(table + index * 8, &entry, sizeof(entry));
        if (result.status != MemoryStatus::Ok) return {result.status};
        if (!(entry & 1)) return {MemoryStatus::NotPresent};
        // MAXPHYADDR 以上的地址位被保留；软件高位和
        // NX 仍然允许。故意不支持加密 C 位/LA57。
        if (entry & (0x000ffffffffff000ull & ~physicalMask))
            return {MemoryStatus::InvalidPageTableEntry};
        const bool large = (entry & (1ull << 7)) != 0;
        if (level == 0 && large) return {MemoryStatus::InvalidPageTableEntry};
        if (large && (level == 1 || level == 2)) {
            const auto pageSize = std::uint64_t{1} << shifts[level];
            // PAT 是大页的第 12 位。其他低地址位必须为 0。
            if (entry & (physicalMask & (pageSize - 1) & ~(1ull << 12)))
                return {MemoryStatus::InvalidPageTableEntry};
            const auto offset = address & (pageSize - 1);
            const auto physical = (entry & physicalMask & ~(pageSize - 1)) + offset;
            if (!IsRam(physical, 1)) return {MemoryStatus::PhysicalNotRam};
            return {MemoryStatus::Ok, physical, pageSize - offset};
        }
        table = entry & physicalMask;
        if (level == 3) {
            const auto offset = address & 0xfff;
            if (!IsRam(table + offset, 1)) return {MemoryStatus::PhysicalNotRam};
            return {MemoryStatus::Ok, table + offset, 0x1000 - offset};
        }
    }
    return {MemoryStatus::InvalidPageTableEntry};
}
MemoryResult GuestMemory::Read(std::uint64_t cr3, std::uint64_t address, void* destination,
                               std::size_t bytes) const noexcept {
    if (!valid || (!destination && bytes)) return {MemoryStatus::InvalidArgument, 0, address};
    if (bytes > MaxRead) return {MemoryStatus::LimitExceeded, 0, address};
    if (bytes && address > UINT64_MAX - (bytes - 1)) return {MemoryStatus::Overflow, 0, address};
    if (!IsCanonical(address) || (bytes && !IsCanonical(address + bytes - 1)))
        return {MemoryStatus::NonCanonical, 0, address};
    auto* output = static_cast<std::uint8_t*>(destination);
    std::size_t done = 0;
    while (done < bytes) {
        const auto translated = Translate(cr3, address + done);
        if (translated.status != MemoryStatus::Ok) return {translated.status, done, address + done};
        const auto remain = bytes - done;
        const auto chunk = translated.contiguous < remain ? static_cast<std::size_t>(translated.contiguous) : remain;
        const auto read = ReadRam(translated.physical, output + done, chunk);
        if (read.status != MemoryStatus::Ok) return {read.status, done, address + done};
        done += chunk;
    }
    return {MemoryStatus::Ok, done, 0};
}
const char* MemoryStatusText(MemoryStatus status) noexcept {
    switch (status) {
    case MemoryStatus::Ok: return "Read completed";
    case MemoryStatus::InvalidArgument: return "Invalid guest-memory configuration or argument";
    case MemoryStatus::LimitExceeded: return "Guest read exceeds 64 KiB budget";
    case MemoryStatus::Overflow: return "Guest range overflows address space";
    case MemoryStatus::NonCanonical: return "Non-canonical x64 virtual address";
    case MemoryStatus::UnsupportedPaging: return "Five-level paging is not supported";
    case MemoryStatus::InvalidPhysicalBits: return "CR3 contains unsupported physical address bits";
    case MemoryStatus::PhysicalNotRam: return "Physical range is outside captured resident RAM";
    case MemoryStatus::ReadFault: return "Physical reader failed; no missing bytes were synthesized";
    case MemoryStatus::NotPresent: return "Guest page is not resident/present";
    case MemoryStatus::InvalidPageTableEntry: return "Malformed or unsupported page-table entry";
    }
    return "Unknown guest-memory failure";
}
} // 命名空间 AegisNT::Monitor
