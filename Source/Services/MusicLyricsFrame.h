#pragma once

#include <QString>
#include <QtGlobal>

namespace AegisNT {

struct MusicLyricsFrame {
  bool Active = false;
  bool Animate = false;
  bool Estimated = false;
  QString TrackId;
  QString Title;
  QString Artist;
  QString Line;
  QString NextLine;
  QString Status;
  // HighlightStart 完全演唱之前的前缀。字素跨度结束于
  // HighlightEnd 根据Progress填写。索引是 UTF-16 偏移量。
  qsizetype HighlightStart = 0;
  qsizetype HighlightEnd = 0;
  double Progress = 0.0;
  qint64 PositionMs = 0;
  qint64 DurationMs = 0;

  bool operator==(const MusicLyricsFrame &) const = default;
};

} // namespace AegisNT
