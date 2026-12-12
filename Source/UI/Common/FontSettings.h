#pragma once

#include "../../AppContext.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QFontDatabase>
#include <QMetaObject>
#include <QObject>
#include <QPointer>
#include <QRawFont>
#include <QThread>
#include <QThreadPool>
#include <QWidget>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <functional>

namespace AegisNT::RenderFonts {

struct Options {
  // Enables lower render-cache load factors and asynchronous ZZKEEP0003930000ZZ glyphs.
  // It has no connection to any window or animation frame scheduler.
  bool AggressiveOptimization = false;
  int MsdfThreads = 0; // zero means auto (up to eight workers)
  QString ImGuiFontFile;
  QString ImGuiLogoFontFile;
};

inline int MaxMsdfThreads() {
  return std::clamp(QThread::idealThreadCount(), 1, 8);
}

inline bool ValidateFontFile(const QString &Path) {
  const QFileInfo Info(Path);
  if (!Info.exists() || !Info.isFile() || !Info.isReadable())
    return false;
  const QString Suffix = Info.suffix().toLower();
  if (Suffix != QLatin1String("ttf") && Suffix != QLatin1String("otf") &&
      Suffix != QLatin1String("ttc"))
    return false;
  const QRawFont Font(Info.absoluteFilePath(), 16.0,
                      QFont::PreferDefaultHinting);
  if (!Font.isValid() || Font.unitsPerEm() <= 0.0)
    return false;

  // ZZKEEP0003960000ZZ ZZKEEP0003960001ZZ 1.92.5 loads selected fonts through stb_truetype. ZZKEEP0003960002ZZ accepts
  // CFF-flavoured OTF files that stb_truetype cannot parse (and reports through
  // an assertion), so validate outline tables before handing the file to it.
  // This also keeps ZZKEEP0003990000ZZ-outline OTF files available.
  const QByteArray Glyf = Font.fontTable("glyf");
  const QByteArray Cff = Font.fontTable("CFF ");
  const QByteArray Cff2 = Font.fontTable("CFF2");
  return !Glyf.isEmpty() && Cff.isEmpty() && Cff2.isEmpty();
}

inline Options ConfiguredOptions() {
  const auto Configuration = ApplicationContext().Configuration;
  const auto Performance = Configuration.value(QStringLiteral("Performance")).toObject();
  const auto Theme = Configuration.value(QStringLiteral("Theme")).toObject();
  Options Result;
  Result.AggressiveOptimization = Performance.value(
      QStringLiteral("AggressiveOptimization")).toBool(false);
  Result.MsdfThreads = std::clamp(Performance.value(
      QStringLiteral("MsdfThreads")).toInt(0), 0, MaxMsdfThreads());
  Result.ImGuiFontFile = Theme.value(QStringLiteral("ImGuiFontFile")).toString();
  Result.ImGuiLogoFontFile = Theme.value(QStringLiteral("ImGuiLogoFontFile")).toString();
  return Result;
}

inline QThreadPool *MsdfWorkerPool() {
  static QThreadPool Pool;
  return &Pool;
}

inline std::atomic<quint64> &WorkerGeneration() {
  static std::atomic<quint64> Generation{0};
  return Generation;
}

inline quint64 CurrentWorkerGeneration() {
  return WorkerGeneration().load(std::memory_order_acquire);
}

inline void EnsureWorkerShutdownHook() {
  static QPointer<QCoreApplication> ConnectedApplication;
  QCoreApplication *Application = QCoreApplication::instance();
  if (!Application || ConnectedApplication == Application)
    return;

  ConnectedApplication = Application;
  QObject::connect(Application, &QCoreApplication::aboutToQuit, Application,
                   [] {
                     WorkerGeneration().fetch_add(1, std::memory_order_acq_rel);
                     // Cancelled tasks exit before opening the font and
                     // release their reservation in the renderer's queue.
                     MsdfWorkerPool()->waitForDone();
                   });
}

inline void ConfigureSharedWorkers(const Options &Configuration) {
  const int Threads = Configuration.MsdfThreads > 0
      ? std::clamp(Configuration.MsdfThreads, 1, MaxMsdfThreads())
      : MaxMsdfThreads();
  MsdfWorkerPool()->setExpiryTimeout(30000);
  MsdfWorkerPool()->setMaxThreadCount(Threads);
  EnsureWorkerShutdownHook();
}

inline std::function<void(const Options &)> &RendererSettingsCallback() {
  static std::function<void(const Options &)> Callback;
  return Callback;
}

inline void SetRendererSettingsCallback(
    std::function<void(const Options &)> Callback) {
  RendererSettingsCallback() = std::move(Callback);
}

inline void NotifyRendererSettingsChanged() {
  const Options Current = ConfiguredOptions();
  ConfigureSharedWorkers(Current);
  if (RendererSettingsCallback())
    RendererSettingsCallback()(Current);
}

} // namespace ZZKEEP0004020000ZZ::ZZKEEP0004020001ZZ
