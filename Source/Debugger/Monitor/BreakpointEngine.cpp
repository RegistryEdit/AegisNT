#include "BreakpointEngine.h"

namespace AegisNT { namespace Monitor {
namespace {
constexpr std::uint64_t Dr6Fixed = 0xffff0ff0ull;
constexpr std::uint64_t Dr6Writable = 0xe00full;
constexpr std::uint64_t Dr7Gd = 1ull << 13;
bool SlotEnabled(std::uint64_t control, unsigned slot) noexcept {
    return ((control >> (slot * 2)) & 3) != 0;
}
unsigned LengthEncoding(unsigned length) noexcept {
    return length == 2 ? 1 : length == 4 ? 3 : length == 8 ? 2 : 0;
}
}

bool CanonicalAddress(std::uint64_t address, unsigned width) noexcept {
    if (width != 48 && width != 57) return false;
    const auto upper = address >> width;
    const auto sign = (address >> (width - 1)) & 1;
    return upper == (sign ? ((1ull << (64 - width)) - 1) : 0);
}

BreakpointResult ValidateBreakpoint(const BreakpointSpec& spec) noexcept {
    if (!spec.address || !CanonicalAddress(spec.address) ||
        (spec.cr3 & 0xfff) || static_cast<unsigned>(spec.kind) > 3)
        return BreakpointResult::Invalid;
    if (spec.kind == BreakpointKind::Software || spec.kind == BreakpointKind::Execute)
        return spec.length == 1 ? BreakpointResult::Ok : BreakpointResult::Invalid;
    if (spec.length != 1 && spec.length != 2 && spec.length != 4 && spec.length != 8)
        return BreakpointResult::Invalid;
    if (spec.address % spec.length || spec.address + spec.length - 1 < spec.address ||
        !CanonicalAddress(spec.address + spec.length - 1)) return BreakpointResult::Invalid;
    return BreakpointResult::Ok;
}

BreakpointResult BreakpointTable::Insert(const BreakpointSpec& spec, std::uint64_t& id) noexcept {
    id = 0;
    const auto result = ValidateBreakpoint(spec);
    if (result != BreakpointResult::Ok) return result;
    unsigned available = BreakpointCapacity;
    for (unsigned index = 0; index < BreakpointCapacity; ++index) {
        const auto& record = records[index];
        if (!record.id) { if (available == BreakpointCapacity) available = index; continue; }
        if (record.spec.address == spec.address && record.spec.cr3 == spec.cr3 &&
            record.spec.kind == spec.kind) return BreakpointResult::Conflict;
    }
    if (available == BreakpointCapacity || !nextId) return BreakpointResult::Full;
    auto& record = records[available];
    record = {};
    record.id = nextId++;
    record.spec = spec;
    id = record.id;
    return BreakpointResult::Ok;
}

const BreakpointRecord* BreakpointTable::Find(std::uint64_t id) const noexcept {
    if (id) for (const auto& record : records) if (record.id == id) return &record;
    return nullptr;
}

BreakpointResult BreakpointTable::Remove(std::uint64_t id) noexcept {
    if (id) for (auto& record : records) if (record.id == id) {
        record = {};
        return BreakpointResult::Ok;
    }
    return BreakpointResult::Missing;
}

BreakpointResult BreakpointTable::Enable(std::uint64_t id, bool enabled) noexcept {
    if (id) for (auto& record : records) if (record.id == id) {
        record.spec.enabled = enabled;
        return BreakpointResult::Ok;
    }
    return BreakpointResult::Missing;
}

BreakpointResult BreakpointTable::BindSoftware(std::uint64_t id, std::uint64_t pagePa,
    std::uint64_t generation, std::uint8_t originalByte) noexcept {
    if (!generation || (pagePa & 0xfff)) return BreakpointResult::Invalid;
    if (originalByte == 0xcc) return BreakpointResult::NativeInt3;
    if (id) for (auto& record : records) if (record.id == id) {
        if (record.spec.kind != BreakpointKind::Software) return BreakpointResult::Invalid;
        for (const auto& other : records) {
            if (other.id && other.id != id && other.bound && other.pagePa == pagePa &&
                (other.spec.address & 0xfff) == (record.spec.address & 0xfff))
                return BreakpointResult::Conflict;
        }
        record.pagePa = pagePa;
        record.mappingGeneration = generation;
        record.originalByte = originalByte;
        record.bound = true;
        return BreakpointResult::Ok;
    }
    return BreakpointResult::Missing;
}

void BreakpointTable::InvalidatePage(std::uint64_t pagePa) noexcept {
    for (auto& record : records) if (record.id && record.bound && record.pagePa == pagePa)
        record.bound = false;
}

void BreakpointTable::Clear() noexcept {
    for (auto& record : records) record = {};
}

unsigned BreakpointTable::Count() const noexcept {
    unsigned count = 0;
    for (const auto& record : records) if (record.id) ++count;
    return count;
}

BreakpointResult BreakpointTable::Compose(std::uint64_t pagePa, std::uint64_t generation,
    const std::uint8_t* source, std::uint8_t* destination, std::uint64_t suppressedId) const noexcept {
    if (!source || !destination || (pagePa & 0xfff) || !generation)
        return BreakpointResult::Invalid;
    for (const auto& record : records) {
        if (!record.id || !record.bound || !record.spec.enabled || record.pagePa != pagePa) continue;
        if (record.mappingGeneration != generation) return BreakpointResult::Stale;
        if (source[record.spec.address & 0xfff] != record.originalByte)
            return BreakpointResult::Conflict;
    }
    for (unsigned index = 0; index < CodePageBytes; ++index) destination[index] = source[index];
    for (const auto& record : records) {
        if (record.id && record.id != suppressedId && record.bound && record.spec.enabled &&
            record.pagePa == pagePa) destination[record.spec.address & 0xfff] = 0xcc;
    }
    return BreakpointResult::Ok;
}

const BreakpointRecord* BreakpointTable::MatchInt3(std::uint64_t instructionRip,
    std::uint64_t cr3, unsigned vector, unsigned eventType, unsigned instructionLength,
    std::uint64_t generation) const noexcept {
    if (vector != 3 || eventType != 6 || instructionLength != 1 || !generation) return nullptr;
    for (const auto& record : records) {
        if (record.id && record.bound && record.spec.enabled && record.spec.address == instructionRip &&
            record.mappingGeneration == generation && (!record.spec.cr3 || record.spec.cr3 == (cr3 & ~0xfffull)))
            return &record;
    }
    return nullptr;
}

void DebugRegisterFile::Initialize(const DebugRegisterImage& original) noexcept {
    guest = original;
    ReleaseAll();
}

std::uint32_t DebugRegisterFile::Reconcile() noexcept {
    std::uint32_t revoked = 0;
    for (unsigned slot = 0; slot < DebugSlotCount; ++slot) {
        if (leases[slot].id && SlotEnabled(guest.control, slot)) {
            leases[slot] = {};
            revoked |= 1u << slot;
        }
    }
    return revoked;
}

DebugMoveResult DebugRegisterFile::Move(const DebugMove& move, std::uint64_t& value,
    std::uint32_t& revokedSlots) noexcept {
    revokedSlots = 0;
    if (move.index > 7) return DebugMoveResult::Undefined;
    if (move.privilege != 0) return DebugMoveResult::GeneralProtection;
    unsigned index = move.index;
    if (index == 4 || index == 5) {
        if (move.debugExtensions) return DebugMoveResult::Undefined;
        index += 2;
    }
    if (guest.control & Dr7Gd) {
        guest.status = Dr6Fixed | (guest.status & Dr6Writable) | (1ull << 13);
        guest.control &= ~Dr7Gd;
        return DebugMoveResult::DebugException;
    }
    if (!move.write) {
        value = index < 4 ? guest.address[index] : index == 6 ? guest.status : guest.control;
        return DebugMoveResult::Complete;
    }
    if (index < 4) {
        if (!CanonicalAddress(move.value, move.addressWidth)) return DebugMoveResult::GeneralProtection;
        guest.address[index] = move.value;
    } else {
        if (move.value >> 32) return DebugMoveResult::GeneralProtection;
        if (index == 6) guest.status = Dr6Fixed | (move.value & Dr6Writable);
        else guest.control = (move.value & 0xffff2fffull) | 0x400;
    }
    revokedSlots = Reconcile();
    return DebugMoveResult::Complete;
}

BreakpointResult DebugRegisterFile::Acquire(std::uint64_t id, const BreakpointSpec& spec,
    unsigned& slot) noexcept {
    slot = DebugSlotCount;
    if (!id || spec.kind == BreakpointKind::Software || spec.cr3 || !spec.enabled ||
        ValidateBreakpoint(spec) != BreakpointResult::Ok) return BreakpointResult::Invalid;
    for (unsigned index = 0; index < DebugSlotCount; ++index)
        if (leases[index].id == id) return BreakpointResult::Conflict;
    for (unsigned index = 0; index < DebugSlotCount; ++index) {
        if (!leases[index].id && !SlotEnabled(guest.control, index)) {
            leases[index].id = id;
            leases[index].spec = spec;
            slot = index;
            return BreakpointResult::Ok;
        }
    }
    return BreakpointResult::Full;
}

bool DebugRegisterFile::Release(std::uint64_t id) noexcept {
    if (id) for (auto& lease : leases) if (lease.id == id) {
        lease = {};
        return true;
    }
    return false;
}

void DebugRegisterFile::ReleaseAll() noexcept {
    for (auto& lease : leases) lease = {};
}

DebugRegisterImage DebugRegisterFile::Effective() const noexcept {
    auto effective = guest;
    for (unsigned slot = 0; slot < DebugSlotCount; ++slot) {
        const auto& lease = leases[slot];
        if (!lease.id || SlotEnabled(guest.control, slot)) continue;
        effective.address[slot] = lease.spec.address;
        effective.control &= ~(3ull << (2 * slot));
        effective.control |= 2ull << (2 * slot);
        const auto type = lease.spec.kind == BreakpointKind::Execute ? 0u :
            lease.spec.kind == BreakpointKind::Write ? 1u : 3u;
        effective.control &= ~(15ull << (16 + 4 * slot));
        effective.control |= static_cast<std::uint64_t>(type | (LengthEncoding(lease.spec.length) << 2)) << (16 + 4 * slot);
    }
    return effective;
}

DebugHit DebugRegisterFile::CaptureHit(std::uint64_t hardwareStatus) noexcept {
    DebugHit hit{};
    for (unsigned slot = 0; slot < DebugSlotCount; ++slot) {
        if ((hardwareStatus & (1ull << slot)) == 0) continue;
        if (leases[slot].id && !SlotEnabled(guest.control, slot)) hit.ownedSlots |= 1u << slot;
        else if (SlotEnabled(guest.control, slot)) hit.guestSlots |= 1u << slot;
    }
    const auto guestCauses = hardwareStatus & 0xe000ull;
    hit.guestException = hit.guestSlots != 0 || guestCauses != 0;
    if (hit.guestException) guest.status = Dr6Fixed | (guest.status & Dr6Writable) | guestCauses | hit.guestSlots;
    hit.guestStatus = guest.status;
    return hit;
}

bool InstructionStep::Begin(std::uint64_t newEpoch, std::uint64_t newTicket,
    std::uint64_t instructionRip, std::uint32_t requested, std::uint64_t id) noexcept {
    if (!newEpoch || !newTicket || !requested || (requested & ~7u) ||
        ((requested & StepInt3Rearm) && !id)) return false;
    if (Active() && (epoch != newEpoch || ticket != newTicket || rip != instructionRip ||
        (id && breakpointId && id != breakpointId))) return false;
    epoch = newEpoch;
    ticket = newTicket;
    rip = instructionRip;
    reasons |= requested;
    if (id) breakpointId = id;
    return true;
}

StepCompletion InstructionStep::Observe(std::uint64_t observedEpoch, std::uint64_t observedTicket,
    InstructionProgress progress) noexcept {
    if (!Active() || epoch != observedEpoch || ticket != observedTicket ||
        progress == InstructionProgress::BeforeExecution || progress == InstructionProgress::Interrupted)
        return {};
    auto result = Cancel();
    result.faulted = progress == InstructionProgress::Faulted;
    result.stopForUser = (result.reasons & StepUser) != 0;
    return result;
}

StepCompletion InstructionStep::Cancel() noexcept {
    StepCompletion result{};
    result.reasons = reasons;
    result.breakpointId = breakpointId;
    result.restoreMappings = (reasons & (StepInt3Rearm | StepEptRestore)) != 0;
    epoch = ticket = rip = breakpointId = 0;
    reasons = 0;
    return result;
}
}}
