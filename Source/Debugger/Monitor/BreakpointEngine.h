#pragma once
#include <cstddef>
#include <cstdint>

namespace AegisNT { namespace Monitor {
constexpr unsigned BreakpointCapacity = 64;
constexpr unsigned DebugSlotCount = 4;
constexpr unsigned CodePageBytes = 4096;

enum class BreakpointKind : std::uint32_t { Software, Execute, Write, ReadWrite };
enum class BreakpointResult : std::uint32_t {
    Ok, Invalid, Full, Missing, Conflict, Stale, Busy, NativeInt3
};

struct BreakpointSpec {
    std::uint64_t address = 0;
    std::uint64_t cr3 = 0;
    BreakpointKind kind = BreakpointKind::Software;
    unsigned length = 1;
    bool enabled = true;
};

struct BreakpointRecord {
    std::uint64_t id = 0;
    BreakpointSpec spec{};
    std::uint64_t pagePa = 0;
    std::uint64_t mappingGeneration = 0;
    std::uint8_t originalByte = 0;
    bool bound = false;
};

bool CanonicalAddress(std::uint64_t address, unsigned width = 48) noexcept;
BreakpointResult ValidateBreakpoint(const BreakpointSpec&) noexcept;

class BreakpointTable final {
public:
    BreakpointResult Insert(const BreakpointSpec&, std::uint64_t& id) noexcept;
    BreakpointResult Remove(std::uint64_t id) noexcept;
    BreakpointResult Enable(std::uint64_t id, bool enabled) noexcept;
    BreakpointResult BindSoftware(std::uint64_t id, std::uint64_t pagePa,
        std::uint64_t mappingGeneration, std::uint8_t originalByte) noexcept;
    void InvalidatePage(std::uint64_t pagePa) noexcept;
    void Clear() noexcept;
    const BreakpointRecord* Find(std::uint64_t id) const noexcept;
    const BreakpointRecord& At(unsigned index) const noexcept { return records[index]; }
    unsigned Count() const noexcept;
    BreakpointResult Compose(std::uint64_t pagePa, std::uint64_t mappingGeneration,
        const std::uint8_t* source, std::uint8_t* destination,
        std::uint64_t suppressedId = 0) const noexcept;
    const BreakpointRecord* MatchInt3(std::uint64_t instructionRip,
        std::uint64_t cr3, unsigned vector, unsigned eventType,
        unsigned instructionLength, std::uint64_t mappingGeneration) const noexcept;
private:
    BreakpointRecord records[BreakpointCapacity]{};
    std::uint64_t nextId = 1;
};

struct DebugRegisterImage {
    std::uint64_t address[DebugSlotCount]{};
    std::uint64_t status = 0xffff0ff0ull;
    std::uint64_t control = 0x400;
};

struct DebugRegisterLease {
    std::uint64_t id = 0;
    BreakpointSpec spec{};
};

enum class DebugMoveResult : std::uint32_t { Complete, GeneralProtection, Undefined, DebugException };
struct DebugMove {
    unsigned index = 0;
    unsigned privilege = 0;
    unsigned addressWidth = 48;
    bool write = false;
    bool debugExtensions = false;
    std::uint64_t value = 0;
};
struct DebugHit {
    std::uint32_t ownedSlots = 0;
    std::uint32_t guestSlots = 0;
    std::uint64_t guestStatus = 0;
    bool guestException = false;
};

class DebugRegisterFile final {
public:
    void Initialize(const DebugRegisterImage& original) noexcept;
    DebugMoveResult Move(const DebugMove&, std::uint64_t& value,
        std::uint32_t& revokedSlots) noexcept;
    BreakpointResult Acquire(std::uint64_t id, const BreakpointSpec&, unsigned& slot) noexcept;
    bool Release(std::uint64_t id) noexcept;
    void ReleaseAll() noexcept;
    DebugRegisterImage Effective() const noexcept;
    const DebugRegisterImage& Guest() const noexcept { return guest; }
    const DebugRegisterLease& Lease(unsigned slot) const noexcept { return leases[slot]; }
    DebugHit CaptureHit(std::uint64_t hardwareStatus) noexcept;
private:
    std::uint32_t Reconcile() noexcept;
    DebugRegisterImage guest{};
    DebugRegisterLease leases[DebugSlotCount]{};
};

enum StepReason : std::uint32_t {
    StepNone = 0, StepEptRestore = 1, StepInt3Rearm = 2, StepUser = 4
};
enum class InstructionProgress : std::uint32_t { BeforeExecution, Interrupted, Retired, Faulted };
struct StepCompletion {
    std::uint32_t reasons = 0;
    std::uint64_t breakpointId = 0;
    bool restoreMappings = false;
    bool stopForUser = false;
    bool faulted = false;
};

class InstructionStep final {
public:
    bool Begin(std::uint64_t epoch, std::uint64_t ticket, std::uint64_t rip,
        std::uint32_t reasons, std::uint64_t breakpointId = 0) noexcept;
    StepCompletion Observe(std::uint64_t epoch, std::uint64_t ticket,
        InstructionProgress) noexcept;
    StepCompletion Cancel() noexcept;
    bool Active() const noexcept { return reasons != 0; }
    std::uint64_t Epoch() const noexcept { return epoch; }
    std::uint64_t Ticket() const noexcept { return ticket; }
    std::uint64_t Rip() const noexcept { return rip; }
    std::uint32_t Reasons() const noexcept { return reasons; }
private:
    std::uint64_t epoch = 0, ticket = 0, rip = 0, breakpointId = 0;
    std::uint32_t reasons = 0;
};
}}
