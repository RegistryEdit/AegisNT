#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include "MusicPlayback.h"

#include <algorithm>
#include <cmath>

namespace AegisNT::Music {

qint64 PerformanceCounter() {
  LARGE_INTEGER Counter{};
  return QueryPerformanceCounter(&Counter) ? Counter.QuadPart : 0;
}

qint64 PerformanceFrequency() {
  static const qint64 Frequency = [] {
    LARGE_INTEGER Value{};
    return QueryPerformanceFrequency(&Value) ? Value.QuadPart : qint64(0);
  }();
  return Frequency;
}

bool PlaybackSnapshot::HasTrack() const {
  return !TrackId.isEmpty() && (State == PlaybackState::Playing ||
      State == PlaybackState::Paused || State == PlaybackState::Buffering ||
      State == PlaybackState::Seeking);
}

qint64 PlaybackSnapshot::PositionAt(qint64 NowQpc) const {
  if (!PositionValid) return 0;
  double Position = double(PositionMs);
  if (State == PlaybackState::Playing && Frequency > 0 && AnchorQpc > 0 &&
      NowQpc >= AnchorQpc && std::isfinite(Rate) && Rate > 0.0 && Rate <= 8.0) {
    const double Advance =
        double(NowQpc - AnchorQpc) * 1000.0 / double(Frequency) * Rate;
    Position += Advance;
    if (std::isfinite(PhaseCorrectionMs) && PhaseCorrectionMs > 0.0)
      Position += std::max(0.0, PhaseCorrectionMs - Advance * 0.25);
  }
  if (!std::isfinite(Position)) return std::max<qint64>(0, PositionMs);
  const double Upper = DurationMs > 0 ? double(DurationMs) : 86'400'000.0;
  return qRound64(std::clamp(Position, 0.0, Upper));
}

void PlaybackClock::Reset() {
  *this = PlaybackClock();
}

PlaybackSnapshot PlaybackClock::Observe(const PlaybackSnapshot &Sample) {
  PlaybackSnapshot Result = Sample;
  if (!Sample.PositionValid || !Sample.HasTrack() || Sample.SampleQpc <= 0 ||
      Sample.Frequency <= 0 || !std::isfinite(Sample.Rate)) {
    Reset();
    return Result;
  }
  const bool SameSource = Initialized &&
      Previous.ProcessId == Sample.ProcessId &&
      Previous.ProcessCreated == Sample.ProcessCreated &&
      Previous.Generation == Sample.Generation &&
      Previous.TrackId == Sample.TrackId && Previous.PlayId == Sample.PlayId &&
      Previous.Frequency == Sample.Frequency;
  if (!SameSource || Sample.SampleQpc <= Previous.SampleQpc) {
    State = Sample.Rate > 0.0 ? PlaybackState::Buffering
                              : PlaybackState::Paused;
    PositionMs = Sample.PositionMs;
    AnchorQpc = LastAdvanceQpc = Sample.SampleQpc;
    PhaseCorrectionMs = 0.0;
    Initialized = true;
  } else {
    const double ElapsedMs = double(Sample.SampleQpc - Previous.SampleQpc) *
        1000.0 / double(Sample.Frequency);
    const double DeltaMs = double(Sample.PositionMs - Previous.PositionMs);
    const bool Seeking = DeltaMs < -25.0 ||
        DeltaMs > ElapsedMs * std::max(0.0, Sample.Rate) + 750.0;
    const bool RateChanged = std::abs(Sample.Rate - Previous.Rate) > 1e-6;
    const double StationaryMs = double(Sample.SampleQpc - LastAdvanceQpc) *
        1000.0 / double(Sample.Frequency);
    if (Seeking) {
      ++Result.Generation;
      State = PlaybackState::Seeking;
      PositionMs = Sample.PositionMs;
      AnchorQpc = LastAdvanceQpc = Sample.SampleQpc;
      PhaseCorrectionMs = 0.0;
    } else if (Sample.Rate <= 0.0 ||
               (StationaryMs >= 120.0 && DeltaMs <= 0.0)) {
      State = PlaybackState::Paused;
      PositionMs = Sample.PositionMs;
      AnchorQpc = Sample.SampleQpc;
      PhaseCorrectionMs = 0.0;
    } else if (DeltaMs > 0.0 || RateChanged) {
      PlaybackSnapshot Projected = Previous;
      Projected.State = State;
      Projected.PositionMs = PositionMs;
      Projected.AnchorQpc = AnchorQpc;
      Projected.PhaseCorrectionMs = PhaseCorrectionMs;
      const qint64 Expected = Projected.PositionAt(Sample.SampleQpc);
      PhaseCorrectionMs = State == PlaybackState::Playing && !RateChanged
          ? std::max(0.0, double(Expected) - double(Sample.PositionMs))
          : 0.0;
      State = DeltaMs > 0.0 ? PlaybackState::Playing
                            : PlaybackState::Buffering;
      PositionMs = Sample.PositionMs;
      AnchorQpc = LastAdvanceQpc = Sample.SampleQpc;
    }
  }
  Previous = Sample;
  Previous.Generation = Result.Generation;
  Result.State = State;
  Result.PositionMs = PositionMs;
  Result.AnchorQpc = AnchorQpc;
  Result.PhaseCorrectionMs = PhaseCorrectionMs;
  return Result;
}

} // namespace ZZKEEP0002860000ZZ::Music
