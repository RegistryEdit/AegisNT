#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <cstdint>

namespace AegisNT {

// 每个显示面保留自己的采样基线。首个样本以及计数器失效时返回 -1。
class CpuUsageSampler {
public:
  int Sample() {
    FILETIME Idle{}, Kernel{}, User{};
    if (!GetSystemTimes(&Idle, &Kernel, &User)) {
      PreviousTotal = 0;
      return -1;
    }
    const auto Ticks = [](FILETIME Time) {
      return (std::uint64_t(Time.dwHighDateTime) << 32) | Time.dwLowDateTime;
    };
    const auto Total = Ticks(Kernel) + Ticks(User);
    const auto IdleTime = Ticks(Idle);
    const auto Elapsed = Total - PreviousTotal;
    const auto IdleElapsed = IdleTime - PreviousIdle;
    const bool Valid = PreviousTotal && Total > PreviousTotal &&
                       IdleTime >= PreviousIdle && IdleElapsed <= Elapsed;
    PreviousTotal = Total;
    PreviousIdle = IdleTime;
    return Valid ? int(100.0 * (Elapsed - IdleElapsed) / Elapsed + 0.5) : -1;
  }

private:
  std::uint64_t PreviousTotal = 0;
  std::uint64_t PreviousIdle = 0;
};

} // 命名空间 AegisNT
