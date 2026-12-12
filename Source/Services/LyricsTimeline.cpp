#include "LyricsTimeline.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QTextBoundaryFinder>

#include <algorithm>
#include <limits>
#include <optional>

namespace AegisNT::LyricsDetail {
namespace {

constexpr qint64 KDefaultLastLineMs = 5000;
constexpr qint64 KMinLineGapMs = 120;
constexpr qint64 KMaximumLyricOffsetMs = 3000;

qint64 SaturatingAdd(qint64 Value, qint64 Offset) {
  if (Offset > 0 && Value > std::numeric_limits<qint64>::max() - Offset)
    return std::numeric_limits<qint64>::max();
  if (Offset < 0 && Value < std::numeric_limits<qint64>::min() - Offset)
    return std::numeric_limits<qint64>::min();
  return Value + Offset;
}

void AddCue(Line &Target, QString Text, qint64 Start, qint64 End,
            bool Estimated, std::optional<qsizetype> Base = std::nullopt) {
  if (Text.isEmpty())
    return;
  Start = std::max<qint64>(0, Start);
  End = std::max(Start + 1, End);
  const qsizetype UnitBase = Base.value_or(Target.Text.size());
  const QVector<qsizetype> Starts = LyricsTimeline::GraphemeStarts(Text);
  if (Starts.isEmpty())
    return;
  const qsizetype Graphemes = Starts.size();
  const qint64 Total = End - Start;
  for (qsizetype Index = 0; Index < Graphemes; ++Index) {
    const qsizetype UnitStart = UnitBase + Starts[Index];
    const qsizetype UnitEnd =
        Index + 1 < Graphemes ? UnitBase + Starts[Index + 1]
                              : UnitBase + Text.size();
    const qint64 Begin = Start + Total * Index / Graphemes;
    const qint64 Finish = Start + Total * (Index + 1) / Graphemes;
    Target.Cues.push_back({Begin, Finish, UnitStart, UnitEnd,
                           Estimated || Graphemes > 1});
  }
  if (!Base)
    Target.Text += Text;
}

} // namespace

QVector<qsizetype> LyricsTimeline::GraphemeStarts(const QString &Text) {
  QVector<qsizetype> Result;
  if (Text.isEmpty())
    return Result;

  QTextBoundaryFinder Boundaries(QTextBoundaryFinder::Grapheme, Text);
  Result.push_back(0);
  for (qsizetype Boundary = Boundaries.toNextBoundary();
       Boundary > 0 && Boundary < Text.size();
       Boundary = Boundaries.toNextBoundary())
    Result.push_back(Boundary);
  return Result;
}

QString LyricsTimeline::MetadataText(const QString &Raw) {
  const QString Value = Raw.trimmed();
  if (!Value.startsWith('{') || !Value.endsWith('}'))
    return {};
  QJsonParseError Error;
  const QJsonDocument Document =
      QJsonDocument::fromJson(Value.toUtf8(), &Error);
  if (Error.error != QJsonParseError::NoError || !Document.isObject())
    return {};
  QString Text;
  const QJsonArray Content =
      Document.object().value(QStringLiteral("c")).toArray();
  for (const QJsonValue &Part : Content)
    Text += Part.toObject().value(QStringLiteral("tx")).toString();
  return Text.trimmed();
}

bool LyricsTimeline::ParseYrc(const QString &Lyric, qint64 OffsetMs,
                              QString *Diagnostic) {
  static const QRegularExpression Header(
      QStringLiteral(R"(^\s*\[(\d+)\s*,\s*(\d+)\](.*)$)"));
  static const QRegularExpression Marker(
      QStringLiteral(R"(\((\d+)\s*,\s*(\d+)(?:\s*,\s*-?\d+)?\))"));
  for (const QString &Raw : Lyric.split('\n')) {
    const QString Trimmed = Raw.trimmed();
    if (Trimmed.isEmpty())
      continue;
    if (Trimmed.startsWith('{')) {
      const QString Metadata = MetadataText(Trimmed);
      if (Metadata.isEmpty())
        continue;
      Line Item;
      Item.StartMs = std::max<qint64>(0, OffsetMs);
      Item.EndMs = Item.StartMs + 1;
      AddCue(Item, Metadata, Item.StartMs, Item.StartMs + 1, true);
      Lines_.push_back(std::move(Item));
      continue;
    }
    const auto Outer = Header.match(Raw);
    if (!Outer.hasMatch())
      continue;
    const qint64 Start = std::max<qint64>(
        0, SaturatingAdd(Outer.captured(1).toLongLong(), OffsetMs));
    const qint64 Declared = std::max<qint64>(0, Outer.captured(2).toLongLong());
    Line Item;
    Item.StartMs = Start;
    Item.EndMs = SaturatingAdd(Start, Declared);
    const QString Body = Outer.captured(3);
    struct CueMarker {
      qsizetype Begin;
      qsizetype End;
      qint64 StartMs;
      qint64 DurationMs;
    };
    QVector<CueMarker> Markers;
    for (auto Match = Marker.match(Body); Match.hasMatch();
         Match = Marker.match(Body, Match.capturedEnd())) {
      Markers.push_back({Match.capturedStart(), Match.capturedEnd(),
                         Match.captured(1).toLongLong(),
                         std::max<qint64>(1, Match.captured(2).toLongLong())});
    }
    if (Markers.isEmpty())
      continue;

    // 从源段重建可见线。单个分隔符
    // 空间属于线路而不是任一定时提示。这保持
    // 字符索引有效，同时确保空格不会推进进度。
    QString Rebuilt;
    Rebuilt += Body.left(Markers.front().Begin);
    for (qsizetype MarkerIndex = 0; MarkerIndex < Markers.size();
         ++MarkerIndex) {
      const CueMarker &Current = Markers[MarkerIndex];
      const qsizetype SegmentEnd =
          MarkerIndex + 1 < Markers.size() ? Markers[MarkerIndex + 1].Begin
                                          : Body.size();
      const QString Segment =
          Body.mid(Current.End, SegmentEnd - Current.End);
      qsizetype TokenSize = Segment.size();
      while (TokenSize > 0 &&
             (Segment.at(TokenSize - 1) == ' ' ||
              Segment.at(TokenSize - 1) == '\t' ||
              Segment.at(TokenSize - 1) == '\r'))
        --TokenSize;
      const QString Token = Segment.left(TokenSize);
      const qint64 CueStart = std::max<qint64>(
          0, SaturatingAdd(Current.StartMs, OffsetMs));
      AddCue(Item, Token, CueStart, CueStart + Current.DurationMs,
             MarkerIndex + 1 == Markers.size(), Rebuilt.size());
      Rebuilt += Segment;
    }
    Item.Text = Rebuilt;
    if (Item.Cues.isEmpty())
      continue;
    if (Item.EndMs <= Item.StartMs)
      Item.EndMs = Item.StartMs + KMinLineGapMs;
    Lines_.push_back(std::move(Item));
  }
  if (Lines_.isEmpty()) {
    if (Diagnostic)
      *Diagnostic = QStringLiteral("YRC contains no timed lines");
    return false;
  }
  return true;
}

bool LyricsTimeline::ParseLrc(const QString &Lyric, qint64 OffsetMs,
                              qint64 DurationMs, QString *Diagnostic) {
  static const QRegularExpression Timestamp(
      QStringLiteral(R"(^\s*\[(\d{1,3}):(\d{1,2})(?:[.:](\d{1,3}))?\](.*)$)"));
  struct Pending {
    qint64 Start = 0;
    QString Text;
  };
  QVector<Pending> PendingLines;
  for (const QString &Raw : Lyric.split('\n')) {
    const QString Trimmed = Raw.trimmed();
    if (Trimmed.isEmpty())
      continue;
    const auto Match = Timestamp.match(Raw);
    if (Match.hasMatch()) {
      QString Fraction = Match.captured(3);
      while (Fraction.size() < 3)
        Fraction.append('0');
      const qint64 Start = std::max<qint64>(
          0, SaturatingAdd(Match.captured(1).toLongLong() * 60000 +
                               Match.captured(2).toLongLong() * 1000 +
                               Fraction.left(3).toLongLong(),
                           OffsetMs));
      QString Text = Match.captured(4).trimmed();
      if (Text.startsWith('{'))
        Text = MetadataText(Text);
      if (!Text.isEmpty())
        PendingLines.push_back({Start, Text});
    } else if (Trimmed.startsWith('{')) {
      const QString Text = MetadataText(Trimmed);
      if (!Text.isEmpty())
        PendingLines.push_back({std::max<qint64>(0, OffsetMs), Text});
    }
  }
  std::stable_sort(PendingLines.begin(), PendingLines.end(),
                   [](const Pending &A, const Pending &B) {
                     return A.Start < B.Start;
                   });
  for (qsizetype Index = 0; Index < PendingLines.size(); ++Index) {
    const Pending &Source = PendingLines[Index];
    qint64 End = 0;
    for (qsizetype Following = Index + 1; Following < PendingLines.size();
         ++Following) {
      if (PendingLines[Following].Start > Source.Start) {
        End = PendingLines[Following].Start;
        break;
      }
    }
    if (End <= Source.Start)
      End = DurationMs > Source.Start
                ? DurationMs
                : Source.Start +
                      std::clamp<qint64>(GraphemeStarts(Source.Text).size() * 230,
                                         1000, KDefaultLastLineMs);
    Line Item;
    Item.StartMs = Source.Start;
    Item.EndMs = std::max(Source.Start + KMinLineGapMs, End);
    AddCue(Item, Source.Text, Source.Start, Item.EndMs, true);
    if (!Item.Cues.isEmpty())
      Lines_.push_back(std::move(Item));
  }
  if (Lines_.isEmpty()) {
    if (Diagnostic)
      *Diagnostic = QStringLiteral("LRC contains no timed lines");
    return false;
  }
  return true;
}

void LyricsTimeline::Finalize(qint64 DurationMs) {
  std::stable_sort(Lines_.begin(), Lines_.end(),
                   [](const Line &A, const Line &B) {
                     return A.StartMs < B.StartMs;
                   });
  for (qsizetype Index = 0; Index < Lines_.size(); ++Index) {
    Line &Item = Lines_[Index];
    qint64 NextStart = 0;
    for (qsizetype Following = Index + 1; Following < Lines_.size();
         ++Following) {
      if (Lines_[Following].StartMs > Item.StartMs) {
        NextStart = Lines_[Following].StartMs;
        break;
      }
    }
    if (NextStart > Item.StartMs && Item.EndMs > NextStart)
      Item.EndMs = NextStart;
    if (Item.EndMs <= Item.StartMs)
      Item.EndMs = Item.StartMs + KMinLineGapMs;
    if (DurationMs > Item.StartMs)
      Item.EndMs = std::min(Item.EndMs, DurationMs);
    for (qsizetype CueIndex = 0; CueIndex < Item.Cues.size(); ++CueIndex) {
      Cue &Value = Item.Cues[CueIndex];
      const qint64 Next = CueIndex + 1 < Item.Cues.size()
                              ? Item.Cues[CueIndex + 1].StartMs
                              : Item.EndMs;
      Value.StartMs = std::clamp(Value.StartMs, Item.StartMs,
                                 std::max(Item.StartMs, Item.EndMs - 1));
      Value.EndMs = std::clamp(Value.EndMs, Value.StartMs + 1,
                               std::max(Value.StartMs + 1, Next));
    }
  }
}

bool LyricsTimeline::Parse(const QByteArray &Json, QString *Diagnostic) {
  Lines_.clear();
  Yrc_ = false;
  if (Diagnostic)
    Diagnostic->clear();
  QJsonParseError Error;
  const QJsonDocument Document = QJsonDocument::fromJson(Json, &Error);
  if (Error.error != QJsonParseError::NoError || !Document.isObject()) {
    if (Diagnostic)
      *Diagnostic = Error.errorString();
    return false;
  }
  const QJsonObject Root = Document.object();
  const auto Try = [&](const QString &Key, bool Yrc) {
    const QJsonObject Object = Root.value(Key).toObject();
    const QString Text = Object.value(QStringLiteral("lyric")).toString();
    if (Text.isEmpty())
      return false;
    Lines_.clear();
    const qint64 Offset = std::clamp<qint64>(
        Object.value(QStringLiteral("offset")).toInteger(0),
        -KMaximumLyricOffsetMs, KMaximumLyricOffsetMs);
    const bool Parsed = Yrc ? ParseYrc(Text, Offset, Diagnostic)
                            : ParseLrc(Text, Offset, 0, Diagnostic);
    if (Parsed) {
      Yrc_ = Yrc;
      Finalize(0);
    }
    return Parsed;
  };
  if (Try(QStringLiteral("yrc"), true))
    return true;
  if (Try(QStringLiteral("lrc"), false))
    return true;
  if (Diagnostic && Diagnostic->isEmpty())
    *Diagnostic = QStringLiteral("No usable YRC or LRC");
  return false;
}

MusicLyricsFrame LyricsTimeline::FrameAt(
    qint64 PositionMs, bool Playing, const QString &TrackId,
    const QString &Title, const QString &Artist, qint64 DurationMs) const {
  MusicLyricsFrame Result;
  Result.TrackId = TrackId;
  Result.Title = Title;
  Result.Artist = Artist;
  Result.PositionMs = std::max<qint64>(0, PositionMs);
  Result.DurationMs = std::max<qint64>(0, DurationMs);
  const qint64 Position = Result.PositionMs;
  if (Lines_.isEmpty()) {
    Result.Status = QStringLiteral("No lyrics");
    return Result;
  }
  qsizetype Low = 0, High = Lines_.size();
  while (Low < High) {
    const qsizetype Mid = Low + (High - Low) / 2;
    if (Lines_[Mid].StartMs <= Position)
      Low = Mid + 1;
    else
      High = Mid;
  }
  const qsizetype Current = Low ? Low - 1 : -1;
  if (Current < 0) {
    // 预览第一行，在介绍过程中不突出显示。
    Result.Line = Lines_.front().Text;
    if (Lines_.size() > 1)
      Result.NextLine = Lines_[1].Text;
    return Result;
  }
  // 保持已完成的线穿过 YRC 间隙。切换到插曲
  // 占位符使普通的短间隙看起来像歌词闪烁。
  const Line &Item = Lines_[Current];
  Result.Line = Item.Text;
  if (Current + 1 < Lines_.size())
    Result.NextLine = Lines_[Current + 1].Text;
  qsizetype CueLow = 0, CueHigh = Item.Cues.size();
  while (CueLow < CueHigh) {
    const qsizetype Mid = CueLow + (CueHigh - CueLow) / 2;
    if (Item.Cues[Mid].StartMs <= Position)
      CueLow = Mid + 1;
    else
      CueHigh = Mid;
  }
  const qsizetype CueIndex = CueLow ? CueLow - 1 : -1;
  if (CueIndex < 0) {
    Result.Status = QStringLiteral("Lead-in");
    return Result;
  }
  const Cue &Cue = Item.Cues[CueIndex];
  Result.HighlightStart = Cue.Start;
  Result.HighlightEnd = Cue.End;
  Result.Estimated = Cue.Estimated || !Yrc_;
  if (Position < Cue.EndMs) {
    Result.Progress =
        std::clamp(double(Position - Cue.StartMs) /
                       std::max<qint64>(1, Cue.EndMs - Cue.StartMs),
                   0.0, 1.0);
    Result.Animate = Playing;
  } else {
    Result.Progress = 1.0;
  }
  return Result;
}

} // 命名空间 AegisNT::LyricsDetail
