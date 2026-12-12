#pragma once
#include <cstddef>
#include <cstdint>

namespace AegisNT::Monitor {
struct FramebufferDescriptor {
    volatile std::uint32_t* pixels = nullptr;
    std::size_t mappedBytes = 0;
    unsigned width = 0, height = 0, pitchBytes = 0;
    std::uint32_t redMask = 0, greenMask = 0, blueMask = 0;
    std::uint64_t ownershipGeneration = 0;
    // Set by a platform adapter after verifying *current* linear scanout and
    // restoration. An old UEFI GOP address is insufficient evidence.
    bool scanoutVerified = false, restoreVerified = false;
};
class Framebuffer final {
public:
    bool Attach(const FramebufferDescriptor&, std::uint64_t generation) noexcept;
    void Detach() noexcept { valid = false; }
    bool Valid() const noexcept { return valid; }
    void Fill(unsigned x, unsigned y, unsigned width, unsigned height,
              std::uint32_t rgb) noexcept;
    void Text(unsigned x, unsigned y, const char*, std::size_t maximum,
              std::uint32_t foreground, std::uint32_t background) noexcept;
    unsigned Width() const noexcept { return descriptor.width; }
    unsigned Height() const noexcept { return descriptor.height; }
private:
    std::uint32_t Color(std::uint32_t rgb) const noexcept;
    FramebufferDescriptor descriptor{};
    unsigned redShift = 0, greenShift = 0, blueShift = 0;
    bool valid = false;
};

enum class UsbHandoffState : std::uint32_t {
    Unprepared, Captured, Quiesced, RootOwned, Restoring, Restored, Failed
};
struct UsbHandoffProof {
    std::uint64_t generation = 0, controllerIdentity = 0, savedStateHash = 0;
    bool registerAndContextSnapshot = false, contextsPinned = false;
    bool keyboardBootProtocol = false, transferAndEventRingsPinned = false;
};
// Protocol guard for a future shared-xHCI driver. It DOES NOT take ownership or
// issue MMIO. Every transition requires an explicit measured adapter result.
class SharedXhciHandoff final {
public:
    bool Capture(const UsbHandoffProof&) noexcept;
    bool Quiesced(std::uint64_t generation, bool commandRingStopped,
                   bool allEndpointsQuiesced, bool dmaFenceObserved) noexcept;
    bool RootOwns(std::uint64_t generation, bool exclusiveDoorbells,
                  bool keyboardPollCompleted) noexcept;
    bool BeginRestore(std::uint64_t generation) noexcept;
    bool Restored(std::uint64_t generation, std::uint64_t controllerIdentity,
                  std::uint64_t stateHash, bool originalRingsRestored,
                  bool osHandoffAcknowledged) noexcept;
    void Fail() noexcept { state = UsbHandoffState::Failed; }
    UsbHandoffState State() const noexcept { return state; }
private:
    UsbHandoffProof proof{};
    UsbHandoffState state = UsbHandoffState::Unprepared;
};

enum class ConsoleCommand : std::uint32_t {
    None, ToggleBreakpoint, StepInto, StepOver, Continue, Pause,
    RunToCursor, RunUntilReturn, Goto, Up, Down, Left, Right, NextPane,
    Backspace, Enter, Escape, Character
};
struct KeyEvent { ConsoleCommand command = ConsoleCommand::None; char character = 0; };
class BootKeyboard final {
public:
    // USB HID boot keyboard report: modifiers,reserved,up to six key usages.
    // 仅返回新的按键，完全忽略翻转/错误数据包。
    std::size_t Decode(const std::uint8_t report[8], KeyEvent* output,
                       std::size_t capacity) noexcept;
private:
    std::uint8_t previous[6]{};
};

struct ConsolePane {
    const char* title = nullptr;
    const char* const* rows = nullptr;
    std::size_t rowCount = 0, selectedRow = 0;
};
struct ConsoleView {
    const char* status = nullptr;
    ConsolePane disassembly{}, registers{}, memory{}, stack{};
};
void DrawConsole(Framebuffer&, const ConsoleView&) noexcept;
} // 命名空间 AegisNT::Monitor
