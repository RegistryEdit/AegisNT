#pragma once

#include <QMetaType>
#include <QString>
#include <QtGlobal>

namespace AegisNT::Music {

enum class PlaybackState {
  Unavailable,
  Unsupported,
  Stopped,
  Playing,
  Paused,
  Buffering,
  Seeking
};

// All positions are milliseconds. ZZKEEP0002820000ZZ is the machine-wide performance counter,
// never the elapsed value of an independently started ZZKEEP0002830000ZZ.
struct PlaybackSnapshot {
  PlaybackState State = PlaybackState::Unavailable;
  bool PositionValid = false;
  QString TrackId;
  QString PlayId;
  QString Title;
  QString Artist;
  QString Diagnostic;
  QString SourceVersion;
  qint64 PositionMs = 0;
  qint64 DurationMs = 0;
  double Rate = 1.0;
  // Positive clock phase error is repaid by slowing interpolation briefly,
  // so a quantized native update never rewinds a normally playing lyric.
  double PhaseCorrectionMs = 0.0;
  qint64 AnchorQpc = 0;
  qint64 SampleQpc = 0;
  qint64 Frequency = 0;
  quint32 ProcessId = 0;
  quint64 ProcessCreated = 0;
  quint64 Generation = 0;
  quint64 Sequence = 0;

  qint64 PositionAt(qint64 NowQpc) const;
  bool HasTrack() const;
};

class PlaybackClock {
public:
  void Reset();
  PlaybackSnapshot Observe(const PlaybackSnapshot &Sample);

private:
  PlaybackSnapshot Previous;
  PlaybackState State = PlaybackState::Unavailable;
  qint64 PositionMs = 0;
  qint64 AnchorQpc = 0;
  qint64 LastAdvanceQpc = 0;
  double PhaseCorrectionMs = 0.0;
  bool Initialized = false;
};

qint64 PerformanceCounter();
qint64 PerformanceFrequency();

} // namespace ZZKEEP0002860000ZZ::Music

Q_DECLARE_METATYPE(AegisNT::Music::PlaybackSnapshot)
