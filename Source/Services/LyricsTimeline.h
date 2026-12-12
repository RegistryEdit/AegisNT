#pragma once

#include "MusicLyricsFrame.h"

#include <QByteArray>
#include <QString>
#include <QVector>

namespace AegisNT::LyricsDetail {

struct Cue {
  qint64 StartMs = 0;
  qint64 EndMs = 0;
  qsizetype Start = 0;
  qsizetype End = 0;
  bool Estimated = false;
};

struct Line {
  qint64 StartMs = 0;
  qint64 EndMs = 0;
  QString Text;
  QVector<Cue> Cues;
};

class LyricsTimeline {
public:
  bool Parse(const QByteArray &Json, QString *Diagnostic = nullptr);
  MusicLyricsFrame FrameAt(qint64 PositionMs, bool Playing,
                           const QString &TrackId, const QString &Title,
                           const QString &Artist, qint64 DurationMs) const;

  bool IsEmpty() const { return Lines_.isEmpty(); }
  bool IsYrc() const { return Yrc_; }
  static QVector<qsizetype> GraphemeStarts(const QString &Text);

private:
  bool ParseYrc(const QString &Lyric, qint64 OffsetMs, QString *Diagnostic);
  bool ParseLrc(const QString &Lyric, qint64 OffsetMs, qint64 DurationMs,
                QString *Diagnostic);
  void Finalize(qint64 DurationMs);
  static QString MetadataText(const QString &Raw);

  QVector<Line> Lines_;
  bool Yrc_ = false;
};

} // 命名空间 AegisNT::LyricsDetail
