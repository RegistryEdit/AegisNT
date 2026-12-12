#pragma once

#include "MusicLyricsFrame.h"
#include "Platform/NetEaseMusicBridge/MusicPlayback.h"

#include <QObject>

#include <memory>

namespace AegisNT::Music {
class CloudMusicMemoryReader;
}

namespace AegisNT {

class MusicLyricsService final : public QObject {
  Q_OBJECT

public:
  explicit MusicLyricsService(QObject *Parent = nullptr);
  ~MusicLyricsService() override;

  void SetEnabled(bool Enabled);
  MusicLyricsFrame Frame(int OffsetMs = 0) const;
  QString Diagnostic() const;
  void SetSnapshotForTesting(const Music::PlaybackSnapshot &Snapshot);
  void SetLyricsForTesting(const QByteArray &Json);

signals:
  void Changed();

private:
  struct State;
  void StartReader();
  void StopReader();
  void OnSnapshot(const Music::PlaybackSnapshot &Snapshot);
  void ApplySnapshot(const Music::PlaybackSnapshot &Snapshot, bool Testing);
  void PrepareTrack(const Music::PlaybackSnapshot &Snapshot);
  void ReadCache(const QString &TrackId, quint64 Generation);
  void RequestLyrics(const QString &TrackId, quint64 Generation);
  void RequestTrackDetail(const QString &TrackId, quint64 Generation);
  void AcceptPayload(const QByteArray &Json, quint64 Generation,
                     bool Cache, const QString &Origin);
  void CancelTransfer();

  std::unique_ptr<State> S;
};

} // namespace AegisNT
