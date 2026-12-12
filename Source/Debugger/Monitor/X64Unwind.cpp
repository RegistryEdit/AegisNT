#include "X64Unwind.h"
#include "GuestMemory.h"

namespace AegisNT::Monitor::Unwind {
namespace {
constexpr std::size_t MaximumFrames = 128;
std::uint16_t U16(const std::uint8_t* data) noexcept {
    return std::uint16_t(data[0]) | (std::uint16_t(data[1]) << 8);
}
std::uint32_t U32(const std::uint8_t* data) noexcept {
    return std::uint32_t(data[0]) | (std::uint32_t(data[1]) << 8) |
           (std::uint32_t(data[2]) << 16) | (std::uint32_t(data[3]) << 24);
}
std::uint64_t U64(const std::uint8_t* data) noexcept {
    return U32(data) | (std::uint64_t(U32(data + 4)) << 32);
}
bool Fits(std::uint32_t size, std::uint32_t offset, std::uint32_t bytes) noexcept {
    return offset <= size && bytes <= size - offset;
}
struct Function { std::uint32_t begin = 0, end = 0, unwind = 0; };
struct Reader {
    ReadMemory read;
    void* opaque;
    StackBounds bounds;
    std::uint64_t fault = 0;
    Status error = Status::MemoryUnavailable;
    bool Bytes(std::uint64_t address, void* out, std::size_t bytes, bool stack = false) noexcept {
        if (!GuestMemory::IsCanonical(address) || (bytes && address > UINT64_MAX - (bytes - 1))) {
            fault = address; error = Status::MemoryUnavailable; return false;
        }
        if (stack && bounds.end && (address < bounds.first || address >= bounds.end || bytes > bounds.end - address)) {
            fault = address; error = Status::OutsideStack; return false;
        }
        if (!read(opaque, address, out, bytes)) { fault = address; error = Status::MemoryUnavailable; return false; }
        return true;
    }
    bool Qword(std::uint64_t address, std::uint64_t& value) noexcept {
        std::uint8_t bytes[8];
        if (!Bytes(address, bytes, 8, true)) return false;
        value = U64(bytes); return true;
    }
    bool Image(const Module& module, std::uint32_t rva, void* out, std::uint32_t bytes) noexcept {
        if (!Fits(module.imageSize, rva, bytes) || module.base > UINT64_MAX - rva) {
            error = Status::InvalidUnwindInfo; fault = module.base + rva; return false;
        }
        return Bytes(module.base + rva, out, bytes);
    }
    bool RuntimeFunction(const Module& module, std::uint32_t rva, Function& function) noexcept {
        std::uint8_t bytes[12];
        if (!Image(module, rva, bytes, 12)) return false;
        function = {U32(bytes), U32(bytes + 4), U32(bytes + 8)};
        if (function.begin >= function.end || function.end > module.imageSize ||
            function.unwind >= module.imageSize || (function.unwind & 3)) {
            error = Status::InvalidUnwindInfo; fault = module.base + rva; return false;
        }
        return true;
    }
    bool FindFunction(const Module& module, std::uint32_t rva, Function& found, bool& exists) noexcept {
        exists = false;
        std::uint32_t first = 0, end = module.functionCount;
        while (first < end) {
            const auto middle = first + (end - first) / 2;
            Function entry;
            if (!RuntimeFunction(module, module.exceptionRva + middle * 12, entry)) return false;
            if (rva < entry.begin) end = middle;
            else if (rva >= entry.end) first = middle + 1;
            else { found = entry; exists = true; return true; }
        }
        return true;
    }
    bool AddStack(IntegerContext& context, std::uint64_t delta) noexcept {
        if (context.gpr[4] > UINT64_MAX - delta || !GuestMemory::IsCanonical(context.gpr[4] + delta)) {
            error = Status::OutsideStack; fault = context.gpr[4]; return false;
        }
        context.gpr[4] += delta; return true;
    }
    bool Pop(IntegerContext& context, unsigned reg) noexcept {
        if (reg == 4 || reg >= 16) { error = Status::InvalidUnwindInfo; return false; }
        std::uint64_t value;
        if (!Qword(context.gpr[4], value) || !AddStack(context, 8)) return false;
        context.gpr[reg] = value; return true;
    }
    bool Return(IntegerContext& context, unsigned extra = 0) noexcept {
        std::uint64_t address;
        if (!Qword(context.gpr[4], address) || !AddStack(context, 8 + extra)) return false;
        if (address && !GuestMemory::IsCanonical(address)) {
            error = Status::InvalidUnwindInfo; fault = address; return false;
        }
        context.rip = address; return true;
    }
};

// Windows x64 v1 Epilog 形式：ADD/LEA RSP、POP 非易失性*、RET 或合法
//尾部JMP。在应用 pdata 之前进行解析，因为 RSP 可能已被恢复。
// 不支持的候选表单截断；他们永远不会退回到堆栈扫描。
Status Epilogue(Reader& reader, const Module& module, const Function& function,
                IntegerContext& context, bool& matched) noexcept {
    matched = false;
    const auto start = context.rip;
    if (start < module.base + function.begin || start >= module.base + function.end) return Status::Ok;
    std::uint8_t code[64];
    auto available = static_cast<std::size_t>(module.base + function.end - start);
    if (available > sizeof(code)) available = sizeof(code);
    if (!reader.Bytes(start, code, available)) return reader.error;
    std::size_t p = 0;
    auto candidate = context;
    bool started = false;
    const auto has = [&](std::size_t bytes) { return bytes <= available - p; };
    if (has(4) && code[p] == 0x48 && code[p + 1] == 0x83 && code[p + 2] == 0xc4) {
        const auto delta = static_cast<std::int8_t>(code[p + 3]);
        if (delta < 0) return Status::UnsupportedEpilogue;
        if (!reader.AddStack(candidate, static_cast<unsigned>(delta))) return reader.error;
        p += 4; started = true;
    } else if (has(7) && code[p] == 0x48 && code[p + 1] == 0x81 && code[p + 2] == 0xc4) {
        const auto delta = static_cast<std::int32_t>(U32(code + p + 3));
        if (delta < 0) return Status::UnsupportedEpilogue;
        if (!reader.AddStack(candidate, static_cast<unsigned>(delta))) return reader.error;
        p += 7; started = true;
    } else if (has(4) && (code[p] == 0x48 || code[p] == 0x49) && code[p + 1] == 0x8d &&
               ((code[p + 2] >> 3) & 7) == 4) {
        const unsigned mod = code[p + 2] >> 6;
        const unsigned baseLow = code[p + 2] & 7;
        // LEA RSP,[帧寄存器+位移]。 SIB 表格是故意的
        // 不受支持，而不是猜测（R12 可能是 ABI 帧寄存器）。
        if ((mod != 1 && mod != 2) || baseLow == 4 || !has(mod == 1 ? 4 : 7))
            return Status::UnsupportedEpilogue;
        const unsigned base = baseLow + ((code[p] & 1) ? 8 : 0);
        const auto delta = mod == 1 ? static_cast<std::int64_t>(static_cast<std::int8_t>(code[p + 3])) :
            static_cast<std::int64_t>(static_cast<std::int32_t>(U32(code + p + 3)));
        const auto original = candidate.gpr[base];
        if ((delta < 0 && original < static_cast<std::uint64_t>(-delta)) ||
            (delta >= 0 && original > UINT64_MAX - static_cast<std::uint64_t>(delta))) return Status::InvalidUnwindInfo;
        candidate.gpr[4] = delta < 0 ? original - static_cast<std::uint64_t>(-delta) : original + static_cast<std::uint64_t>(delta);
        p += mod == 1 ? 4 : 7; started = true;
    }
    for (unsigned pops = 0; pops < 16 && p < available; ++pops) {
        unsigned high = 0;
        if (code[p] == 0x41 && has(2)) { high = 8; ++p; }
        if (code[p] < 0x58 || code[p] > 0x5f) {
            if (high) --p;
            break;
        }
        const unsigned reg = code[p] - 0x58 + high;
        // 易失性寄存器 POP 不是有效的 Windows x64 Epilog 展开表单。
        if (reg != 3 && reg != 5 && reg != 6 && reg != 7 && reg < 12)
            return Status::UnsupportedEpilogue;
        if (!reader.Pop(candidate, reg)) return reader.error;
        ++p; started = true;
    }
    if (p < available && code[p] == 0xf3 && has(2) && code[p + 1] == 0xc3) ++p;
    bool terminal = p < available && code[p] == 0xc3;
    if (!terminal && has(2) && code[p] == 0xeb) {
        const auto target = start + p + 2 + static_cast<std::int8_t>(code[p + 1]);
        terminal = target < module.base + function.begin || target >= module.base + function.end;
    }
    if (!terminal && has(5) && code[p] == 0xe9) {
        const auto target = start + p + 5 + static_cast<std::int32_t>(U32(code + p + 1));
        terminal = target < module.base + function.begin || target >= module.base + function.end;
    }
    if (!terminal && has(2) && code[p] == 0xff && (code[p + 1] & 0xf8) == 0x20) {
        const auto rm = code[p + 1] & 7;
        const auto length = rm == 5 ? 6u : rm == 4 ? 0u : 2u;
        terminal = length && has(length); // legal mod=00 tail ZZKEEP0008280000ZZ subset
    }
    if (!terminal) return started ? Status::UnsupportedEpilogue : Status::Ok;
    if (!reader.Return(candidate)) return reader.error;
    context = candidate; matched = true; return Status::Ok;
}

Status ApplyUnwind(Reader& reader, const Module& module, Function function,
                   IntegerContext& context, bool& machine) noexcept {
    std::uint32_t seen[8];
    bool chained = false;
    for (unsigned chain = 0; chain < 8; ++chain) {
        for (unsigned old = 0; old < chain; ++old)
            if (seen[old] == function.unwind) return Status::Cycle;
        seen[chain] = function.unwind;
        std::uint8_t header[4];
        if (!reader.Image(module, function.unwind, header, 4)) return reader.error;
        const unsigned version = header[0] & 7, flags = header[0] >> 3;
        const unsigned count = header[2], frameReg = header[3] & 15, frameOffset = header[3] >> 4;
        if (version != 1) return Status::UnsupportedVersion;
        if ((flags & ~7u) || ((flags & 4) && (flags & 3)) ||
            (frameReg == 0 && frameOffset != 0) ||
            (frameReg && frameReg != 3 && frameReg != 5 && frameReg != 6 && frameReg != 7 && frameReg < 12))
            return Status::InvalidUnwindInfo;
        std::uint8_t codes[510];
        if (count && !reader.Image(module, function.unwind + 4, codes, count * 2)) return reader.error;
        const auto relative = context.rip >= module.base + function.begin ?
            context.rip - module.base - function.begin : UINT64_MAX;
        const bool inProlog = !chained && relative < header[1];
        unsigned previousOffset = 256;
        for (unsigned i = 0; i < count;) {
            const unsigned offset = codes[i * 2];
            const unsigned operation = codes[i * 2 + 1] & 15;
            const unsigned info = codes[i * 2 + 1] >> 4;
            if (offset > previousOffset || offset > header[1]) return Status::InvalidUnwindInfo;
            previousOffset = offset;
            unsigned slots = 1;
            switch (operation) {
            case 0: case 2: case 3: case 10: slots = 1; break;
            case 1: if (info > 1) return Status::InvalidUnwindInfo; slots = info ? 3 : 2; break;
            case 4: case 8: slots = 2; break;
            case 5: case 9: slots = 3; break;
            default: return Status::UnsupportedOperation;
            }
            if (slots > count - i) return Status::InvalidUnwindInfo;
            const auto operand = slots == 2 ? std::uint32_t(U16(codes + (i + 1) * 2)) :
                slots == 3 ? U32(codes + (i + 1) * 2) : 0;
            if (!inProlog || offset <= relative) {
                switch (operation) {
                case 0: // ZZKEEP0008290000ZZ
                    if (info != 3 && info != 5 && info != 6 && info != 7 && info < 12)
                        return Status::InvalidUnwindInfo;
                    if (!reader.Pop(context, info)) return reader.error;
                    break;
                case 1: if (!reader.AddStack(context, info ? operand : std::uint64_t(operand) * 8)) return reader.error; break;
                case 2: if (!reader.AddStack(context, info * 8 + 8)) return reader.error; break;
                case 3:
                    if (info || !frameReg || context.gpr[frameReg] < frameOffset * 16) return Status::InvalidUnwindInfo;
                    context.gpr[4] = context.gpr[frameReg] - frameOffset * 16;
                    break;
                case 4: case 5: {
                    if (info != 3 && info != 5 && info != 6 && info != 7 && info < 12)
                        return Status::InvalidUnwindInfo;
                    const auto delta = operation == 4 ? std::uint64_t(operand) * 8 : operand;
                    if (context.gpr[4] > UINT64_MAX - delta) return Status::InvalidUnwindInfo;
                    if (!reader.Qword(context.gpr[4] + delta, context.gpr[info])) return reader.error;
                    break;
                }
                case 8: case 9: // ZZKEEP0008300000ZZ restore cannot change integer unwind state
                    if (info < 6) return Status::InvalidUnwindInfo;
                    break;
                case 10: {
                    if (info > 1 || machine) return Status::InvalidUnwindInfo;
                    const auto delta = info ? 8ull : 0ull;
                    if (context.gpr[4] > UINT64_MAX - (delta + 32)) return Status::InvalidUnwindInfo;
                    std::uint64_t rip, rsp, savedFlags;
                    if (!reader.Qword(context.gpr[4] + delta, rip) ||
                        !reader.Qword(context.gpr[4] + delta + 16, savedFlags) ||
                        !reader.Qword(context.gpr[4] + delta + 24, rsp)) return reader.error;
                    if (!GuestMemory::IsCanonical(rip) || !GuestMemory::IsCanonical(rsp)) return Status::InvalidUnwindInfo;
                    context.rip = rip; context.gpr[4] = rsp; context.rflags = savedFlags; machine = true;
                    break;
                }
                }
            }
            i += slots;
        }
        if (!(flags & 4)) return machine || reader.Return(context) ? Status::Ok : reader.error;
        if (machine) return Status::InvalidUnwindInfo;
        const unsigned chainRva = function.unwind + 4 + ((count + 1) & ~1u) * 2;
        if (!reader.RuntimeFunction(module, chainRva, function)) return reader.error;
        chained = true;
    }
    return Status::Cycle;
}
} // namespace

Status DescribePeModule(ReadMemory read, void* opaque, std::uint64_t base,
                        std::uint32_t maximum, Module& module) noexcept {
    module = {};
    if (!read || maximum < 256 || !GuestMemory::IsCanonical(base) || base > UINT64_MAX - maximum)
        return Status::InvalidImage;
    std::uint8_t dos[64];
    if (!read(opaque, base, dos, sizeof(dos))) return Status::MemoryUnavailable;
    const auto nt = U32(dos + 0x3c);
    if (U16(dos) != 0x5a4d || !Fits(maximum, nt, 24)) return Status::InvalidImage;
    std::uint8_t coff[24];
    if (!read(opaque, base + nt, coff, sizeof(coff))) return Status::MemoryUnavailable;
    if (U32(coff) != 0x4550 || U16(coff + 4) != 0x8664 || U16(coff + 20) < 144 ||
        !Fits(maximum, nt + 24, U16(coff + 20))) return Status::InvalidImage;
    std::uint8_t optional[144];
    if (!read(opaque, base + nt + 24, optional, sizeof(optional))) return Status::MemoryUnavailable;
    if (U16(optional) != 0x20b || U32(optional + 108) < 4) return Status::InvalidImage;
    const auto size = U32(optional + 56), rva = U32(optional + 136), bytes = U32(optional + 140);
    if (!size || size > maximum || !Fits(size, nt + 24, U16(coff + 20)) ||
        bytes % 12 || bytes / 12 > 1'000'000 || !Fits(size, rva, bytes))
        return Status::InvalidImage;
    module = {base, size, rva, bytes / 12, U32(coff + 8), U32(optional + 64), false};
    // Do this while ZZKEEP0008310000ZZ runs, against immutable cached metadata. Without
    // checking order a malformed table could incorrectly classify a non-leaf
    // function as a leaf, producing invented return-address frames.
    Reader reader{read, opaque, {}};
    std::uint32_t previousEnd = 0;
    for (std::uint32_t i = 0; i < module.functionCount; ++i) {
        Function function;
        if (!reader.RuntimeFunction(module, rva + i * 12, function)) return reader.error;
        if (i && function.begin < previousEnd) return Status::InvalidUnwindInfo;
        previousEnd = function.end;
    }
    module.tableValidated = true;
    return Status::Ok;
}
WalkResult Walk(const IntegerContext& initial, ReadMemory read, void* opaque,
                const Module* modules, std::size_t moduleCount, Frame* frames,
                std::size_t capacity, StackBounds bounds) noexcept {
    if (!read || !modules || !moduleCount || moduleCount > 4096 || !frames || !capacity ||
        capacity > MaximumFrames || (bounds.end && bounds.first >= bounds.end))
        return {Status::InvalidImage, 0, 0};
    for (std::size_t m = 0; m < moduleCount; ++m) {
        const auto& module = modules[m];
        if (!module.tableValidated || !module.imageSize || module.base > UINT64_MAX - module.imageSize ||
            module.functionCount > 1'000'000 ||
            !Fits(module.imageSize, module.exceptionRva, module.functionCount * 12))
            return {Status::InvalidImage, 0, module.base};
    }
    Reader reader{read, opaque, bounds};
    auto context = initial;
    std::size_t count = 0;
    while (count < capacity) {
        if (!context.rip) return {Status::EndOfStack, count, 0};
        if (!GuestMemory::IsCanonical(context.rip) || !GuestMemory::IsCanonical(context.gpr[4]))
            return {Status::InvalidUnwindInfo, count, context.rip};
        for (std::size_t previous = 0; previous < count; ++previous)
            if (frames[previous].instruction == context.rip && frames[previous].stack == context.gpr[4])
                return {Status::Cycle, count, context.rip};
        auto& frame = frames[count++]; frame = {};
        frame.instruction = context.rip; frame.stack = context.gpr[4];
        const Module* module = nullptr;
        for (std::size_t m = 0; m < moduleCount; ++m) {
            if (context.rip >= modules[m].base && context.rip - modules[m].base < modules[m].imageSize) {
                module = &modules[m]; break;
            }
        }
        if (!module) return {Status::UnknownModule, count, context.rip};
        frame.moduleBase = module->base; frame.rva = static_cast<std::uint32_t>(context.rip - module->base);
        Function function; bool exists;
        if (!reader.FindFunction(*module, frame.rva, function, exists)) return {reader.error, count, reader.fault};
        if (!exists) {
            frame.leaf = true;
            if (!reader.Return(context)) return {reader.error, count, reader.fault};
        } else {
            auto result = Epilogue(reader, *module, function, context, frame.epilogue);
            if (result != Status::Ok) return {result, count, reader.fault};
            if (!frame.epilogue) result = ApplyUnwind(reader, *module, function, context, frame.machineFrame);
            if (result != Status::Ok) return {result, count, reader.fault};
        }
    }
    return {context.rip ? Status::FrameLimit : Status::EndOfStack, count, 0};
}
const char* StatusText(Status status) noexcept {
    switch (status) {
    case Status::Ok: return "Unwind completed";
    case Status::EndOfStack: return "End of stack";
    case Status::FrameLimit: return "Frame budget reached";
    case Status::MemoryUnavailable: return "Required stack/image bytes unavailable";
    case Status::UnknownModule: return "No captured module identity for this instruction";
    case Status::InvalidImage: return "Invalid PE image or exception-directory bounds";
    case Status::InvalidUnwindInfo: return "Malformed x64 unwind metadata or context";
    case Status::UnsupportedVersion: return "Unsupported x64 unwind version";
    case Status::UnsupportedOperation: return "Unsupported x64 unwind operation";
    case Status::UnsupportedEpilogue: return "Unsupported x64 epilogue form";
    case Status::OutsideStack: return "Stack read leaves captured stack bounds";
    case Status::Cycle: return "Unwind chain or stack frame cycle detected";
    }
    return "Unknown x64 unwind failure";
}
} // 命名空间 AegisNT::Monitor::Unwind
