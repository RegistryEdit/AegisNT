#pragma once
#include <array>
#include <cstdint>
#include <algorithm>
namespace AegisNT {
struct IoTraceStatistics {
    uint64_t Count = 0, Failed = 0, Bytes = 0;
    double TotalMs = 0, MaximumMs = 0;
    std::array<uint64_t, 48> Histogram{};
    void Add(double DurationMs, uint64_t CompletedBytes, bool Error) {
        ++Count; Failed += Error; Bytes += CompletedBytes;
        TotalMs += DurationMs; MaximumMs = (std::max)(MaximumMs, DurationMs);
        size_t Bucket = 0; double Limit = 0.001;
        while (Bucket + 1 < Histogram.size() && DurationMs > Limit) { ++Bucket; Limit *= 2; }
        ++Histogram[Bucket];
    }
    double AverageMs() const { return Count ? TotalMs / Count : 0; }
    double EstimatedP95Ms() const {
        if (!Count) return 0;
        const uint64_t Target = Count - Count / 20;
        uint64_t Sum = 0; double Limit = 0.001;
        for (auto Bucket : Histogram) { Sum += Bucket; if (Sum >= Target) return (std::min)(Limit, MaximumMs); Limit *= 2; }
        return MaximumMs;
    }
};
}
