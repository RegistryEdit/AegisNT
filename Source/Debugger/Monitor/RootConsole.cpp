#include "RootConsole.h"

namespace AegisNT::Monitor {
namespace {
bool MaskShift(std::uint32_t mask, unsigned& shift) noexcept {
    for (shift = 0; shift <= 24; ++shift)
        if (mask == (0xffu << shift)) return true;
    return false;
}
// Compact built-in 5x7 Latin glyphs; lowercase folds to uppercase. This avoids
// font services, allocations and dependencies on a stopped ZZKEEP0008060000ZZ desktop.
const std::uint8_t* Glyph(char value) noexcept {
    static constexpr std::uint8_t digits[][5]{
        {0x3e,0x51,0x49,0x45,0x3e},{0,0x42,0x7f,0x40,0},{0x42,0x61,0x51,0x49,0x46},
        {0x21,0x41,0x45,0x4b,0x31},{0x18,0x14,0x12,0x7f,0x10},{0x27,0x45,0x45,0x45,0x39},
        {0x3c,0x4a,0x49,0x49,0x30},{1,0x71,9,5,3},{0x36,0x49,0x49,0x49,0x36},{6,0x49,0x49,0x29,0x1e}
    };
    static constexpr std::uint8_t letters[][5]{
        {0x7e,0x11,0x11,0x11,0x7e},{0x7f,0x49,0x49,0x49,0x36},{0x3e,0x41,0x41,0x41,0x22},
        {0x7f,0x41,0x41,0x22,0x1c},{0x7f,0x49,0x49,0x49,0x41},{0x7f,9,9,9,1},
        {0x3e,0x41,0x49,0x49,0x7a},{0x7f,8,8,8,0x7f},{0,0x41,0x7f,0x41,0},
        {0x20,0x40,0x41,0x3f,1},{0x7f,8,0x14,0x22,0x41},{0x7f,0x40,0x40,0x40,0x40},
        {0x7f,2,0x0c,2,0x7f},{0x7f,4,8,0x10,0x7f},{0x3e,0x41,0x41,0x41,0x3e},
        {0x7f,9,9,9,6},{0x3e,0x41,0x51,0x21,0x5e},{0x7f,9,0x19,0x29,0x46},
        {0x46,0x49,0x49,0x49,0x31},{1,1,0x7f,1,1},{0x3f,0x40,0x40,0x40,0x3f},
        {0x1f,0x20,0x40,0x20,0x1f},{0x3f,0x40,0x38,0x40,0x3f},{0x63,0x14,8,0x14,0x63},
        {7,8,0x70,8,7},{0x61,0x51,0x49,0x45,0x43}
    };
    static constexpr std::uint8_t empty[]{0,0,0,0,0}, unknown[]{2,1,0x51,9,6};
    static constexpr std::uint8_t dash[]{8,8,8,8,8}, colon[]{0,0x36,0x36,0,0}, dot[]{0,0x60,0x60,0,0};
    static constexpr std::uint8_t left[]{0,0x7f,0x41,0x41,0}, right[]{0,0x41,0x41,0x7f,0};
    static constexpr std::uint8_t plus[]{8,8,0x3e,8,8}, star[]{0x14,8,0x3e,8,0x14};
    static constexpr std::uint8_t equal[]{0x14,0x14,0x14,0x14,0x14}, slash[]{0x20,0x10,8,4,2};
    static constexpr std::uint8_t bang[]{0,0,0x5f,0,0}, greater[]{0,0x41,0x22,0x14,8};
    static constexpr std::uint8_t bar[]{0,0,0x7f,0,0}, underscore[]{0x40,0x40,0x40,0x40,0x40};
    if (value >= '0' && value <= '9') return digits[value - '0'];
    if (value >= 'a' && value <= 'z') value = char(value - 'a' + 'A');
    if (value >= 'A' && value <= 'Z') return letters[value - 'A'];
    switch (value) {
    case ' ': return empty; case '-': return dash; case ':': return colon; case '.': return dot;
    case '[': case '(': return left; case ']': case ')': return right; case '+': return plus;
    case '*': return star; case '=': return equal; case '/': return slash; case '!': return bang;
    case '>': return greater; case '|': return bar; case '_': return underscore; default: return unknown;
    }
}
ConsoleCommand UsageCommand(std::uint8_t key, bool ctrl) noexcept {
    switch (key) {
    case 0x3b: return ConsoleCommand::ToggleBreakpoint; // F2
    case 0x40: return ConsoleCommand::StepInto; // F7
    case 0x41: return ConsoleCommand::StepOver; // F8
    case 0x42: return ctrl ? ConsoleCommand::RunUntilReturn : ConsoleCommand::Continue; // F9
    case 0x45: return ConsoleCommand::Pause; // F12
    case 0x3d: return ConsoleCommand::RunToCursor; // F4
    case 0x0a: return ctrl ? ConsoleCommand::Goto : ConsoleCommand::Character; // G
    case 0x52: return ConsoleCommand::Up; case 0x51: return ConsoleCommand::Down;
    case 0x50: return ConsoleCommand::Left; case 0x4f: return ConsoleCommand::Right;
    case 0x2b: return ConsoleCommand::NextPane; case 0x2a: return ConsoleCommand::Backspace;
    case 0x28: return ConsoleCommand::Enter; case 0x29: return ConsoleCommand::Escape;
    default: return ConsoleCommand::Character;
    }
}
char UsageCharacter(std::uint8_t key, bool shift) noexcept {
    if (key >= 4 && key <= 29) return char((shift ? 'A' : 'a') + key - 4);
    if (key >= 0x1e && key <= 0x26) return char('1' + key - 0x1e);
    if (key == 0x27) return '0';
    if (key == 0x2c) return ' ';
    if (key == 0x2d) return shift ? '_' : '-';
    if (key == 0x2e) return shift ? '+' : '=';
    if (key == 0x33) return shift ? ':' : ';';
    if (key == 0x36) return shift ? '<' : ',';
    if (key == 0x37) return shift ? '>' : '.';
    if (key == 0x38) return shift ? '?' : '/';
    return 0;
}
} // namespace

bool Framebuffer::Attach(const FramebufferDescriptor& given, std::uint64_t generation) noexcept {
    valid = false;
    if (!given.pixels || !generation || given.ownershipGeneration != generation ||
        !given.scanoutVerified || !given.restoreVerified || !given.width || !given.height ||
        given.width > 16384 || given.height > 16384 || given.pitchBytes % 4 ||
        given.pitchBytes < given.width * 4 || given.pitchBytes > 1024 * 1024 ||
        static_cast<std::uint64_t>(given.pitchBytes) * given.height > given.mappedBytes ||
        (given.redMask & given.greenMask) || (given.redMask & given.blueMask) ||
        (given.greenMask & given.blueMask) || !MaskShift(given.redMask, redShift) ||
        !MaskShift(given.greenMask, greenShift) || !MaskShift(given.blueMask, blueShift)) return false;
    descriptor = given; valid = true; return true;
}
std::uint32_t Framebuffer::Color(std::uint32_t rgb) const noexcept {
    return (((rgb >> 16) & 0xff) << redShift) | (((rgb >> 8) & 0xff) << greenShift) |
           ((rgb & 0xff) << blueShift);
}
void Framebuffer::Fill(unsigned x, unsigned y, unsigned width, unsigned height, std::uint32_t rgb) noexcept {
    if (!valid || x >= descriptor.width || y >= descriptor.height) return;
    if (width > descriptor.width - x) width = descriptor.width - x;
    if (height > descriptor.height - y) height = descriptor.height - y;
    const auto color = Color(rgb);
    for (unsigned row = 0; row < height; ++row) {
        auto* pixels = descriptor.pixels + std::size_t(y + row) * (descriptor.pitchBytes / 4) + x;
        for (unsigned column = 0; column < width; ++column) pixels[column] = color;
    }
}
void Framebuffer::Text(unsigned x, unsigned y, const char* text, std::size_t maximum,
                       std::uint32_t fg, std::uint32_t bg) noexcept {
    if (!valid || !text || x >= descriptor.width || y >= descriptor.height) return;
    for (std::size_t index = 0; index < maximum && text[index] && x < descriptor.width; ++index, x += 6) {
        Fill(x, y, 6, 9, bg);
        const auto* glyph = Glyph(text[index]);
        for (unsigned column = 0; column < 5; ++column)
            for (unsigned row = 0; row < 7; ++row)
                if (glyph[column] & (1u << row)) Fill(x + column, y + row + 1, 1, 1, fg);
    }
}
bool SharedXhciHandoff::Capture(const UsbHandoffProof& candidate) noexcept {
    if (state != UsbHandoffState::Unprepared || !candidate.generation || !candidate.controllerIdentity ||
        !candidate.savedStateHash || !candidate.registerAndContextSnapshot || !candidate.contextsPinned ||
        !candidate.keyboardBootProtocol || !candidate.transferAndEventRingsPinned) return false;
    proof = candidate; state = UsbHandoffState::Captured; return true;
}
bool SharedXhciHandoff::Quiesced(std::uint64_t generation, bool commandStopped, bool endpointsStopped,
                                 bool dmaFence) noexcept {
    if (generation != proof.generation || state != UsbHandoffState::Captured) return false;
    if (!commandStopped || !endpointsStopped || !dmaFence) { Fail(); return false; }
    state = UsbHandoffState::Quiesced; return true;
}
bool SharedXhciHandoff::RootOwns(std::uint64_t generation, bool exclusive, bool poll) noexcept {
    if (generation != proof.generation || state != UsbHandoffState::Quiesced) return false;
    if (!exclusive || !poll) { Fail(); return false; }
    state = UsbHandoffState::RootOwned; return true;
}
bool SharedXhciHandoff::BeginRestore(std::uint64_t generation) noexcept {
    if (generation != proof.generation || (state != UsbHandoffState::RootOwned &&
        state != UsbHandoffState::Quiesced && state != UsbHandoffState::Captured)) return false;
    state = UsbHandoffState::Restoring; return true;
}
bool SharedXhciHandoff::Restored(std::uint64_t generation, std::uint64_t controller,
                                std::uint64_t hash, bool rings, bool acknowledged) noexcept {
    if (generation != proof.generation || state != UsbHandoffState::Restoring) return false;
    if (controller != proof.controllerIdentity || hash != proof.savedStateHash || !rings || !acknowledged) {
        Fail(); return false;
    }
    state = UsbHandoffState::Restored; return true;
}
std::size_t BootKeyboard::Decode(const std::uint8_t report[8], KeyEvent* output, std::size_t capacity) noexcept {
    if (!report || (!output && capacity) || report[1]) return 0;
    for (unsigned i = 0; i < 6; ++i) if (report[i + 2] && report[i + 2] < 4) return 0;
    const bool ctrl = (report[0] & 0x11) != 0, shift = (report[0] & 0x22) != 0;
    std::size_t count = 0;
    for (unsigned i = 0; i < 6; ++i) {
        const auto key = report[i + 2];
        if (!key) continue;
        bool duplicate = false;
        for (unsigned p = 0; p < 6; ++p) if (previous[p] == key) duplicate = true;
        for (unsigned p = 0; p < i; ++p) if (report[p + 2] == key) duplicate = true;
        if (duplicate) continue;
        const auto command = UsageCommand(key, ctrl);
        const auto character = command == ConsoleCommand::Character ? UsageCharacter(key, shift) : 0;
        if (command == ConsoleCommand::Character && (!character || ctrl)) continue;
        if (count < capacity) output[count++] = {command, static_cast<char>(character)};
    }
    for (unsigned i = 0; i < 6; ++i) previous[i] = report[i + 2];
    return count;
}
void DrawConsole(Framebuffer& surface, const ConsoleView& view) noexcept {
    if (!surface.Valid() || surface.Width() < 120 || surface.Height() < 60) return;
    constexpr std::uint32_t background = 0x101722, foreground = 0xd5dce5, accent = 0x74b9ff, selected = 0x24496a;
    const auto width = surface.Width(), height = surface.Height();
    surface.Fill(0, 0, width, height, background);
    surface.Text(4, 2, "AEGIS DEBUGER | F2 BP F7 INTO F8 OVER F9 RUN F12 BREAK", (width - 8) / 6, accent, background);
    surface.Text(4, 13, view.status ? view.status : "NO COHERENT STOP SNAPSHOT", (width - 8) / 6, foreground, background);
    const unsigned leftWidth = width * 2 / 3, topHeight = (height - 28) / 2;
    const ConsolePane* panes[]{&view.disassembly, &view.registers, &view.memory, &view.stack};
    for (unsigned p = 0; p < 4; ++p) {
        const auto& pane = *panes[p];
        const unsigned x = (p & 1) ? leftWidth : 0;
        const unsigned y = 27 + ((p & 2) ? topHeight : 0);
        const unsigned w = (p & 1) ? width - leftWidth : leftWidth;
        const unsigned h = (p & 2) ? height - y : topHeight;
        if (w < 12 || h < 20) continue;
        surface.Fill(x, y, w, 1, accent);
        surface.Text(x + 4, y + 2, pane.title ? pane.title : "", (w - 8) / 6, accent, background);
        const auto visible = (h - 14) / 10;
        for (std::size_t row = 0; pane.rows && row < pane.rowCount && row < visible; ++row) {
            const auto bg = row == pane.selectedRow ? selected : background;
            surface.Fill(x + 2, y + 13 + static_cast<unsigned>(row) * 10, w - 4, 10, bg);
            surface.Text(x + 4, y + 13 + static_cast<unsigned>(row) * 10, pane.rows[row], (w - 8) / 6, foreground, bg);
        }
    }
}
} // 命名空间 AegisNT::Monitor
