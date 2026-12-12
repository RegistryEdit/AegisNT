#pragma once
#include <cstddef>
#include <cstdint>

namespace AegisNT::Monitor {
struct RamRange { std::uint64_t first = 0, length = 0; };
using ReadPhysical = bool (*)(void* opaque, std::uint64_t physical,
                             void* destination, std::size_t bytes) noexcept;
enum class MemoryStatus : std::uint32_t {
    Ok, InvalidArgument, LimitExceeded, Overflow, NonCanonical,
    UnsupportedPaging, InvalidPhysicalBits, PhysicalNotRam,
    ReadFault, NotPresent, InvalidPageTableEntry
};
struct MemoryResult {
    MemoryStatus status = MemoryStatus::InvalidArgument;
    std::size_t transferred = 0;
    std::uint64_t faultAddress = 0;
};
struct Translation {
    MemoryStatus status = MemoryStatus::InvalidArgument;
    std::uint64_t physical = 0, contiguous = 0;
};

// RAM范围来自预先捕获的平台资源映射，而不是猜测
// 总线地址是否可读。 MMIO 和固件范围仍被排除在外。
class GuestMemory final {
public:
    static constexpr std::size_t MaxRead = 64 * 1024;
    GuestMemory(ReadPhysical, void* opaque, const RamRange*, std::size_t count,
                unsigned physicalAddressBits = 48, bool la57 = false) noexcept;
    bool ConfigurationValid() const noexcept { return valid; }
    Translation Translate(std::uint64_t cr3, std::uint64_t virtualAddress) const noexcept;
    MemoryResult Read(std::uint64_t cr3, std::uint64_t virtualAddress,
                      void* destination, std::size_t bytes) const noexcept;
    MemoryResult ReadRam(std::uint64_t physical, void*, std::size_t bytes) const noexcept;
    static bool IsCanonical(std::uint64_t) noexcept;
private:
    bool IsRam(std::uint64_t, std::size_t bytes) const noexcept;
    ReadPhysical reader;
    void* opaque;
    const RamRange* ranges;
    std::size_t rangeCount;
    std::uint64_t physicalMask = 0;
    bool valid = false, fiveLevels = false;
};
const char* MemoryStatusText(MemoryStatus) noexcept;
} // 命名空间 AegisNT::Monitor
