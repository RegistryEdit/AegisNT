#include "MusicLyricsService.h"

#include "LyricsTimeline.h"

#ifndef AEGIS_MUSIC_LYRICS_STUB_READER
#include "Platform/NetEaseMusicBridge/CloudMusicMemoryReader.h"
#endif

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMutex>
#include <QMutexLocker>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QSemaphore>
#include <QThread>
#include <QTimer>
#include <QUrlQuery>

#include <algorithm>
#include <atomic>
#include <limits>

namespace AegisNT {
namespace {

constexpr qint64 KMaximumPayload = 2 * 1024 * 1024;
constexpr int KNetworkTimeoutMs = 8000;
constexpr qint64 KMaximumLyricOffsetMs = 3000;
constexpr qint64 KMaximumInterpolationMs = 500;

QString CachePath(const QString &TrackId) {
  const QByteArray Digest =
      QCryptographicHash::hash(TrackId.toUtf8(), QCryptographicHash::Md5)
          .toHex();
  return QDir(QDir::fromNativeSeparators(
                  qEnvironmentVariable("LOCALAPPDATA")))
      .filePath(QStringLiteral("NetEase/CloudMusic/Temp/") +
                QString::fromLatin1(Digest));
}

QByteArray Limited(QNetworkReply *Reply, bool *TooLarge) {
  *TooLarge = false;
  const QByteArray Data = Reply->readAll();
  if (Data.size() <= KMaximumPayload)
    return Data;
  *TooLarge = true;
  return Data.left(KMaximumPayload);
}

qint64 ClampPosition(const Music::PlaybackSnapshot &Snapshot,
                     qint64 Position) {
  const qint64 Upper =
      Snapshot.DurationMs > 0 ? Snapshot.DurationMs : 86'400'000;
  return std::clamp<qint64>(Position, 0, Upper);
}

void AbortTransfer(QPointer<QNetworkReply> &Pending) {
  QNetworkReply *Reply = Pending.data();
  Pending = nullptr;
  if (!Reply)
    return;
  Reply->abort();
  Reply->deleteLater();
}

} // namespace

struct MusicLyricsService::State {
  mutable QMutex Mutex;
  QNetworkAccessManager Network;
  QTimer FreshnessTimer;
  QPointer<QNetworkReply> ActiveLyricReply;
  QPointer<QNetworkReply> ActiveDetailReply;
  QThread *ReaderThread = nullptr;
  Music::CloudMusicMemoryReader *Reader = nullptr;
  Music::PlaybackSnapshot Snapshot;
  LyricsDetail::LyricsTimeline Timeline;
  QString Diagnostic = QStringLiteral("Disabled");
  quint64 SnapshotGeneration = 0;
  quint64 LyricsGeneration = 0;
  bool Enabled = false;
  bool Testing = false;
  bool Expired = false;
};

MusicLyricsService::MusicLyricsService(QObject *Parent)
    : QObject(Parent), S(std::make_unique<State>()) {
  S->FreshnessTimer.setInterval(100);
  connect(&S->FreshnessTimer, &QTimer::timeout, this, [this] {
    bool ChangedState = false;
    {
      QMutexLocker Lock(&S->Mutex);
      const auto &Snapshot = S->Snapshot;
      if (S->Enabled && !S->Testing && !S->Expired && Snapshot.HasTrack() &&
          Snapshot.Frequency > 0 && Snapshot.SampleQpc > 0 &&
          double(Music::PerformanceCounter() - Snapshot.SampleQpc) * 1000.0 /
              double(Snapshot.Frequency) > KMaximumInterpolationMs) {
        S->Expired = true;
        ChangedState = true;
      }
    }
    if (ChangedState)
      emit Changed();
  });
}

MusicLyricsService::~MusicLyricsService() {
  S->FreshnessTimer.stop();
  CancelTransfer();
  StopReader();
}

void MusicLyricsService::CancelTransfer() {
  AbortTransfer(S->ActiveLyricReply);
  AbortTransfer(S->ActiveDetailReply);
}

void MusicLyricsService::SetEnabled(bool Enabled) {
  bool Start = false;
  {
    QMutexLocker Lock(&S->Mutex);
    if (S->Enabled == Enabled)
      return;
    S->Enabled = Enabled;
    ++S->SnapshotGeneration;
    ++S->LyricsGeneration;
    S->Snapshot = {};
    S->Timeline = {};
    S->Diagnostic =
        Enabled ? QStringLiteral("Waiting for NetEase Cloud Music")
                : QStringLiteral("Disabled");
    Start = Enabled && !S->Testing;
  }
  CancelTransfer();
  if (Enabled)
    S->FreshnessTimer.start();
  else
    S->FreshnessTimer.stop();
  if (Start)
    StartReader();
  else
    StopReader();
  emit Changed();
}

MusicLyricsFrame MusicLyricsService::Frame(int OffsetMs) const {
  Music::PlaybackSnapshot Snapshot;
  LyricsDetail::LyricsTimeline Timeline;
  QString Diagnostic;
  bool Enabled = false;
  {
    QMutexLocker Lock(&S->Mutex);
    Snapshot = S->Snapshot;
    Timeline = S->Timeline;
    Diagnostic = S->Diagnostic;
    Enabled = S->Enabled;
  }
  MusicLyricsFrame Result;
  Result.TrackId = Snapshot.TrackId;
  Result.Title = Snapshot.Title;
  Result.Artist = Snapshot.Artist;
  Result.DurationMs = Snapshot.DurationMs;
  const qint64 EffectiveOffset =
      std::clamp<qint64>(OffsetMs, -KMaximumLyricOffsetMs,
                         KMaximumLyricOffsetMs);
  qint64 PositionQpc = Music::PerformanceCounter();
  const bool Fresh = Snapshot.Frequency > 0 && Snapshot.SampleQpc > 0 &&
      double(PositionQpc - Snapshot.SampleQpc) * 1000.0 /
          double(Snapshot.Frequency) <= KMaximumInterpolationMs;
  if (Snapshot.State == Music::PlaybackState::Playing &&
      Snapshot.SampleQpc > 0 && Snapshot.Frequency > 0 &&
      PositionQpc > Snapshot.SampleQpc) {
    const qint64 MaximumQpc =
        Snapshot.Frequency >
                std::numeric_limits<qint64>::max() / KMaximumInterpolationMs
            ? std::numeric_limits<qint64>::max()
            : Snapshot.Frequency * KMaximumInterpolationMs / 1000;
    if (PositionQpc - Snapshot.SampleQpc > MaximumQpc)
      PositionQpc = Snapshot.SampleQpc + MaximumQpc;
  }
  const qint64 NativePosition =
      Snapshot.PositionAt(PositionQpc);
  const qint64 AdjustedPosition =
      EffectiveOffset > 0 &&
              NativePosition > std::numeric_limits<qint64>::max() -
                                   EffectiveOffset
          ? std::numeric_limits<qint64>::max()
      : EffectiveOffset < 0 &&
                NativePosition < std::numeric_limits<qint64>::min() -
                                     EffectiveOffset
          ? std::numeric_limits<qint64>::min()
          : NativePosition + EffectiveOffset;
  Result.PositionMs = ClampPosition(Snapshot, AdjustedPosition);
  Result.Active = Enabled && Fresh && Snapshot.HasTrack() && Snapshot.PositionValid;
  if (!Result.Active) {
    Result.Status = Diagnostic;
    return Result;
  }
  if (Timeline.IsEmpty()) {
    Result.Status = Diagnostic;
    return Result;
  }
  MusicLyricsFrame Timed =
      Timeline.FrameAt(Result.PositionMs,
                       Snapshot.State == Music::PlaybackState::Playing,
                       Snapshot.TrackId, Snapshot.Title, Snapshot.Artist,
                       Snapshot.DurationMs);
  Timed.Active = true;
  Timed.Animate = Snapshot.State == Music::PlaybackState::Playing;
  if (Timed.Status.isEmpty())
    Timed.Status = Snapshot.State == Music::PlaybackState::Paused
                       ? QStringLiteral("Paused")
                       : QString();
  return Timed;
}

QString MusicLyricsService::Diagnostic() const {
  QMutexLocker Lock(&S->Mutex);
  return S->Diagnostic;
}

void MusicLyricsService::SetSnapshotForTesting(
    const Music::PlaybackSnapshot &Source) {
  ApplySnapshot(Source, true);
}

void MusicLyricsService::ApplySnapshot(
    const Music::PlaybackSnapshot &Source, bool Testing) {
  Music::PlaybackSnapshot Incoming = Source;
  bool TrackChanged = false;
  bool Notify = false;
  {
    QMutexLocker Lock(&S->Mutex);
    if (Testing)
      S->Testing = true;
    if (!S->Enabled) {
      S->Enabled = true;
      ++S->SnapshotGeneration;
    }
    if (Incoming.Frequency <= 0)
      Incoming.Frequency = Music::PerformanceFrequency();
    if (Incoming.SampleQpc <= 0)
      Incoming.SampleQpc = Music::PerformanceCounter();

    const auto &Old = S->Snapshot;
    if (Old.ProcessId == Incoming.ProcessId &&
        Old.ProcessCreated == Incoming.ProcessCreated &&
        Old.Sequence != 0 && Incoming.Sequence != 0 &&
        Incoming.Sequence <= Old.Sequence)
      return;
    Notify = S->Expired || Old.TrackId != Incoming.TrackId ||
        Old.PlayId != Incoming.PlayId || Old.State != Incoming.State ||
        Old.PositionValid != Incoming.PositionValid ||
        Old.Generation != Incoming.Generation || Old.Rate != Incoming.Rate ||
        (Incoming.State != Music::PlaybackState::Playing &&
         Old.PositionMs != Incoming.PositionMs);
    if (Old.TrackId != Incoming.TrackId) {
      TrackChanged = true;
      ++S->SnapshotGeneration;
      S->Snapshot = Incoming;
      S->Timeline = {};
      S->Diagnostic = QStringLiteral("Loading cached lyrics");
    } else {
      if (Incoming.Title.isEmpty())
        Incoming.Title = Old.Title;
      if (Incoming.Artist.isEmpty())
        Incoming.Artist = Old.Artist;
      if (Incoming.DurationMs <= 0)
        Incoming.DurationMs = Old.DurationMs;
      S->Snapshot = Incoming;
    }
    S->Expired = false;
    if (!Incoming.HasTrack()) {
      ++S->LyricsGeneration;
      S->Timeline = {};
      S->Diagnostic = Incoming.Diagnostic;
    }
  }
  if (Testing)
    StopReader();
  if (!Incoming.HasTrack())
    CancelTransfer();
  if (TrackChanged)
    PrepareTrack(S->Snapshot);
  if (Notify)
    emit Changed();
}

void MusicLyricsService::SetLyricsForTesting(const QByteArray &Json) {
  quint64 Generation = 0;
  {
    QMutexLocker Lock(&S->Mutex);
    Generation = ++S->LyricsGeneration;
  }
  CancelTransfer();
  AcceptPayload(Json, Generation, false, QStringLiteral("fixture"));
}

void MusicLyricsService::PrepareTrack(
    const Music::PlaybackSnapshot &Snapshot) {
  if (!Snapshot.HasTrack() || Snapshot.TrackId.isEmpty())
    return;
  quint64 Generation = 0;
  {
    QMutexLocker Lock(&S->Mutex);
    Generation = ++S->LyricsGeneration;
  }
  ReadCache(Snapshot.TrackId, Generation);
  RequestLyrics(Snapshot.TrackId, Generation);
  if (Snapshot.Title.isEmpty() || Snapshot.Artist.isEmpty())
    RequestTrackDetail(Snapshot.TrackId, Generation);
}

void MusicLyricsService::ReadCache(const QString &TrackId,
                                   quint64 Generation) {
  QFile File(CachePath(TrackId));
  if (!File.open(QIODevice::ReadOnly))
    return;
  const QByteArray Data = File.read(KMaximumPayload + 1);
  if (Data.size() > KMaximumPayload) {
    {
      QMutexLocker Lock(&S->Mutex);
      if (Generation == S->LyricsGeneration)
        S->Diagnostic = QStringLiteral("Cached lyric is larger than 2 MiB");
    }
    emit Changed();
    return;
  }
  AcceptPayload(Data, Generation, true, QStringLiteral("cache"));
}

void MusicLyricsService::AcceptPayload(const QByteArray &Json,
                                       quint64 Generation, bool Cache,
                                       const QString &Origin) {
  Q_UNUSED(Cache);
  LyricsDetail::LyricsTimeline Parsed;
  QString Error;
  if (!Parsed.Parse(Json, &Error)) {
    bool DiagnosticChanged = false;
    {
      QMutexLocker Lock(&S->Mutex);
      if (Generation == S->LyricsGeneration && S->Enabled &&
          S->Timeline.IsEmpty()) {
        const QString Detail = Error.isEmpty()
                                   ? QStringLiteral("unknown parser error")
                                   : Error;
        S->Diagnostic = QStringLiteral("%1 lyrics parse failed: %2")
                            .arg(Origin, Detail);
        DiagnosticChanged = true;
      }
    }
    if (DiagnosticChanged)
      emit Changed();
    return;
  }
  bool Replace = false;
  {
    QMutexLocker Lock(&S->Mutex);
    if (Generation != S->LyricsGeneration || !S->Enabled)
      return;
    if (!Parsed.IsYrc() && S->Timeline.IsYrc())
      return;
    S->Timeline = std::move(Parsed);
    S->Diagnostic = QStringLiteral("%1 lyrics loaded").arg(Origin);
    Replace = true;
  }
  if (Replace)
    emit Changed();
}

void MusicLyricsService::RequestLyrics(const QString &TrackId,
                                       quint64 Generation) {
  QUrl Url(QStringLiteral("https://music.163.com/api/song/lyric/v1"));
  QUrlQuery Query;
  Query.addQueryItem(QStringLiteral("id"), TrackId);
  Query.addQueryItem(QStringLiteral("cp"), QStringLiteral("false"));
  Query.addQueryItem(QStringLiteral("tv"), QStringLiteral("-1"));
  Query.addQueryItem(QStringLiteral("lv"), QStringLiteral("-1"));
  Query.addQueryItem(QStringLiteral("rv"), QStringLiteral("0"));
  Query.addQueryItem(QStringLiteral("kv"), QStringLiteral("0"));
  Query.addQueryItem(QStringLiteral("yv"), QStringLiteral("-1"));
  Query.addQueryItem(QStringLiteral("ytv"), QStringLiteral("-1"));
  Query.addQueryItem(QStringLiteral("yrv"), QStringLiteral("-1"));
  Url.setQuery(Query);
  QNetworkRequest Request(Url);
  Request.setTransferTimeout(KNetworkTimeoutMs);
  Request.setRawHeader("Referer", "https://music.163.com/");
  Request.setRawHeader("User-Agent", "Mozilla/5.0 AegisNT");
  AbortTransfer(S->ActiveLyricReply);
  QNetworkReply *Reply = S->Network.get(Request);
  S->ActiveLyricReply = Reply;
  connect(Reply, &QNetworkReply::downloadProgress, this,
          [Reply](qint64 Received, qint64) {
            if (Received > KMaximumPayload)
              Reply->abort();
          });
  connect(Reply, &QNetworkReply::finished, this, [this, Reply, Generation] {
    const bool Owned = S->ActiveLyricReply == Reply;
    if (!Owned)
      return;
    S->ActiveLyricReply = nullptr;
    const bool Ok = Reply->error() == QNetworkReply::NoError;
    const int Status =
        Reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    bool TooLarge = false;
    const QByteArray Data = Limited(Reply, &TooLarge);
    if (Ok && Status >= 200 && Status < 300 && !TooLarge)
      AcceptPayload(Data, Generation, false, QStringLiteral("online"));
    else {
      {
        QMutexLocker Lock(&S->Mutex);
        if (Generation == S->LyricsGeneration && S->Timeline.IsEmpty()) {
          S->Diagnostic =
              TooLarge ? QStringLiteral("Lyric response is larger than 2 MiB")
                       : QStringLiteral("Lyric request failed: %1")
                             .arg(Reply->errorString());
        }
      }
      emit Changed();
    }
    Reply->deleteLater();
  });
}

void MusicLyricsService::RequestTrackDetail(const QString &TrackId,
                                            quint64 Generation) {
  QUrl Url(QStringLiteral("https://music.163.com/api/song/detail/"));
  QUrlQuery Query;
  Query.addQueryItem(QStringLiteral("id"), TrackId);
  Query.addQueryItem(QStringLiteral("ids"),
                     QStringLiteral("[%1]").arg(TrackId));
  Url.setQuery(Query);
  QNetworkRequest Request(Url);
  Request.setTransferTimeout(KNetworkTimeoutMs);
  AbortTransfer(S->ActiveDetailReply);
  QNetworkReply *Reply = S->Network.get(Request);
  S->ActiveDetailReply = Reply;
  connect(Reply, &QNetworkReply::finished, this, [this, Reply, Generation] {
    const bool Owned = S->ActiveDetailReply == Reply;
    if (!Owned)
      return;
    S->ActiveDetailReply = nullptr;
    if (Reply->error() == QNetworkReply::NoError) {
      const QJsonObject Root =
          QJsonDocument::fromJson(Reply->readAll()).object();
      const QJsonObject Song =
          Root.value(QStringLiteral("songs")).toArray().first().toObject();
      QStringList Artists;
      for (const QJsonValue &Value :
           Song.value(QStringLiteral("artists")).toArray())
        Artists.push_back(
            Value.toObject().value(QStringLiteral("name")).toString());
      {
        QMutexLocker Lock(&S->Mutex);
        if (Generation == S->LyricsGeneration) {
          if (!Song.value(QStringLiteral("name")).toString().isEmpty())
            S->Snapshot.Title =
                Song.value(QStringLiteral("name")).toString();
          if (!Artists.isEmpty())
            S->Snapshot.Artist = Artists.join(QStringLiteral(", "));
        }
      }
      emit Changed();
    }
    Reply->deleteLater();
  });
}

void MusicLyricsService::OnSnapshot(
    const Music::PlaybackSnapshot &Snapshot) {
  {
    QMutexLocker Lock(&S->Mutex);
    if (!S->Enabled || S->Testing)
      return;
  }
  ApplySnapshot(Snapshot, false);
}

void MusicLyricsService::StartReader() {
#ifdef AEGIS_MUSIC_LYRICS_STUB_READER
  return;
#else
  if (S->ReaderThread)
    return;
  S->ReaderThread = new QThread(this);
  auto *Bootstrap = new QObject();
  Bootstrap->moveToThread(S->ReaderThread);
  auto Ready = std::make_shared<QSemaphore>();
  connect(S->ReaderThread, &QThread::started, Bootstrap,
          [this, Bootstrap, Ready] {
            auto *Reader = new Music::CloudMusicMemoryReader();
            Bootstrap->setParent(Reader);
            S->Reader = Reader;
            connect(Reader, &Music::CloudMusicMemoryReader::SnapshotReady,
                    this, &MusicLyricsService::OnSnapshot);
            Ready->release();
            // Timers are created by the Reader in this worker thread. Start
            // after the QThread::started callback returns so its first probe
            // scan cannot block waitForStarted().
            QMetaObject::invokeMethod(
                Reader, &Music::CloudMusicMemoryReader::Start,
                Qt::QueuedConnection);
          });
  S->ReaderThread->start();
  if (!Ready->tryAcquire(1, 5000)) {
    S->ReaderThread->quit();
    if (!S->ReaderThread->wait(5000)) {
      // The thread may start after this timeout. Keep its object alive so the
      // 引导程序无法通过悬空服务指针进行写入。
      return;
    }
    delete S->ReaderThread;
    S->ReaderThread = nullptr;
    {
      QMutexLocker Lock(&S->Mutex);
      S->Diagnostic = QStringLiteral("lyrics reader thread failed to start");
    }
    emit Changed();
  }
#endif
}

void MusicLyricsService::StopReader() {
#ifndef AEGIS_MUSIC_LYRICS_STUB_READER
  if (!S->ReaderThread)
    return;
  if (S->Reader) {
    QMetaObject::invokeMethod(S->Reader,
                              &Music::CloudMusicMemoryReader::Stop,
                              Qt::BlockingQueuedConnection);
    QMetaObject::invokeMethod(
        S->Reader, [Reader = S->Reader] { delete Reader; },
        Qt::BlockingQueuedConnection);
    S->Reader = nullptr;
  }
  S->ReaderThread->quit();
  S->ReaderThread->wait();
  delete S->ReaderThread;
  S->ReaderThread = nullptr;
#endif
}

} // namespace AegisNT
