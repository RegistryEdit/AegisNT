#pragma once
#include <stdint.h>
// 位顺序遵循清单分派目录。这些位表示采集器的实现情况，
// 并不表示能够成功访问每个目标或已经发现相关偏移。
enum AegisInventoryCapability : uint64_t {
    AegisCapProcess = 1ull << 0, AegisCapEprocess = 1ull << 1,
    AegisCapThreads = 1ull << 2, AegisCapHandles = 1ull << 3,
    AegisCapProcessModules = 1ull << 4, AegisCapKernelModules = 1ull << 5,
    AegisCapBigPool = 1ull << 6, AegisCapObjects = 1ull << 7,
    AegisCapDriver = 1ull << 8, AegisCapSecurity = 1ull << 9,
    AegisCapMemoryRegions = 1ull << 10, AegisCapPhysicalRanges = 1ull << 11,
    AegisCapMinifilters = 1ull << 12,
    AegisCapWfpModuleCandidates = 1ull << 13, AegisCapNdisModuleCandidates = 1ull << 14
};
