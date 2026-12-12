#pragma once
#include "MonitorCore.h"
#include <cstddef>
#include <cstdint>

namespace AegisNT::Monitor::Unwind {
using ReadMemory = bool (*)(void*, std::uint64_t address, void*, std::size_t) noexcept;
struct Module {
    std::uint64_t base = 0;
    std::uint32_t imageSize = 0, exceptionRva = 0, functionCount = 0;
    std::uint32_t timestamp = 0, checksum = 0;
    bool tableValidated = false;
};
struct StackBounds { std::uint64_t first = 0, end = 0; }; // 0/0 means unknown
enum class Status : std::uint32_t {
    Ok, EndOfStack, FrameLimit, MemoryUnavailable, UnknownModule,
    InvalidImage, InvalidUnwindInfo, UnsupportedVersion,
    UnsupportedOperation, UnsupportedEpilogue, OutsideStack, Cycle
};
struct Frame {
    std::uint64_t instruction = 0, stack = 0, moduleBase = 0;
    std::uint32_t rva = 0;
    bool leaf = false, machineFrame = false, epilogue = false;
};
struct WalkResult {
    Status status = Status::InvalidImage;
    std::size_t frameCount = 0;
    std::uint64_t faultAddress = 0;
};

// 从不可变的预捕获图像中解析 PE32+ 异常目录边界
//内存。功能表/xdata/代码可以从预加载的图像缓存中提供；
// 堆栈读取必须来自与 CPU 上下文相同的停止生成。
Status DescribePeModule(ReadMemory, void*, std::uint64_t base,
                        std::uint32_t maximumImageBytes, Module&) noexcept;
WalkResult Walk(const IntegerContext&, ReadMemory, void*, const Module*,
                std::size_t moduleCount, Frame*, std::size_t capacity,
                StackBounds = {}) noexcept;
const char* StatusText(Status) noexcept;
} // 命名空间 AegisNT::Monitor::Unwind
