#pragma once

#include "MusicPlayback.h"

#include <QObject>
#include <QTimer>

#include <memory>

namespace AegisNT::Music {

class CloudMusicMemoryReader final : public QObject {
  Q_OBJECT

public:
  explicit CloudMusicMemoryReader(QObject *Parent = nullptr);
  ~CloudMusicMemoryReader() override;

  void Start();
  void Stop();

signals:
  void SnapshotReady(const PlaybackSnapshot &Snapshot);

private:
  class Impl;
  std::unique_ptr<Impl> D;
};

} // namespace ZZKEEP0002860000ZZ::Music
