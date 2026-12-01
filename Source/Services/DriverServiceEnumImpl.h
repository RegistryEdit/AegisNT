#pragma once

#include "../Models/CoreModels.h"
#include <cstddef>

namespace AegisNT::DriverServiceEnum {

// 这些解析器使用 AegisCoreClient 返回的字节数，
// 不依赖调用者缓冲区的对齐方式或零终止符。
Result<QVector<ProcessInfo>> ParseProcesses(const void *Buffer, size_t Bytes);
Result<QVector<ThreadInfo>> ParseThreadInventoryPage(
    const void *Buffer, size_t Bytes, DWORD ExpectedProcessId,
    ULONG64 RequestedCursor, ULONG64 *NextCursor);
Result<QVector<DriverInfo>> ParseDrivers(const void *Buffer, size_t Bytes);
Result<QVector<WindowInfo>> ParseKernelWindows(const void *Buffer, size_t Bytes);
Result<QVector<CallbackInfo>> ParseCallbacks(const void *Buffer, size_t Bytes);

} // 命名空间 AegisNT::DriverServiceEnum
