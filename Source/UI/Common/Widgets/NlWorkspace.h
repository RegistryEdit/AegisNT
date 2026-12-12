#pragma once
#include "../../Chat/ChatSession.h"
#include "DynamicIsland.h"
#include "../FontSettings.h"
#include <QFutureWatcher>
#include <QJsonArray>
#include <QNetworkAccessManager>
#include <QPointer>
#include <QRasterWindow>
#include <QThreadPool>
#include <array>
#include <functional>
#include <memory>

struct ImFont;
class QWidget;
namespace AegisNT {
class ImGuiFrameRenderer;
class NlQtBridge;
class VisualModuleList;

struct WorkspaceActions {
  std::function<QWidget *(int, DynamicIsland &)> CreatePage;
  QString Version;
  std::function<bool(QSize)> Save;
  std::function<QString()> ConsoleSnapshot;
  std::function<void()> ClearConsole;
  std::function<bool(const QString &, const QString &, const QJsonValue &)>
      Configure;
  std::function<QString(const QString &)> SetPerformancePolicy;
  std::function<bool(int, QString &)> SetPerformanceCpuCapacity;
  std::function<void()> LanguageChanged;
  std::function<void()> ApplyConfiguredApplicationFont;
  QPointer<VisualModuleList> ModuleListOverlay;
  std::function<QString(bool)> ApplyHotkey;
  std::function<void()> Started;
  std::function<void()> UseQt, Logout;
  std::function<QString()> ServerAddress, SavedPassword;
  std::function<void(const QJsonObject &, const QString &, const QString &,
                     bool, bool)>
      Login;
  std::function<void(const QString &)> PasswordChanged;
  QList<QPair<QString, QString>> ThemePresets;
  std::function<QJsonArray()> Connections, Hotkeys, DiskProtection;
  std::function<QJsonObject(QString &)> CaptureSnapshot;
  std::function<QJsonObject(const QByteArray &, QString &)> ParseSnapshot;
  std::function<QJsonArray(const QJsonObject &, const QJsonObject &, QString &)> CompareSnapshots;
};

class NlWorkspace final : public QRasterWindow {
public:
  explicit NlWorkspace(WorkspaceActions Actions);
  ~NlWorkspace() override;
  bool Initialize(bool RequireLogin = false);
  void RequestPage(int Index, bool Details = false);
  int Page() const { return CurrentPage; }
  bool IsLoginRequired() const { return StartupLogin; }
  const QImage &CurrentFrame() const { return Frame; }
  NlQtBridge *PageBridge() const { return Bridge.get(); }
  DynamicIsland &DesktopIsland() { return Island; }
  void Notice(const QString &Text);
  void ApplyFontOptions(const RenderFonts::Options &Options);
  void SetModuleListRenderer(VisualModuleList *Renderer);

protected:
  void paintEvent(QPaintEvent *) override;
  bool event(QEvent *) override;

private:
  qreal WindowCornerRadius() const;
  void UpdateWindowShape();
  void FinishWindowFrame();
  void FinishStartup();
  void RefreshPremiumAccess();
  void UpdateRepaintSchedule();
  void Draw();
  void DrawSidebar();
  void DrawToolbar();
  void DrawCards();
  void DrawHotkeyCard(float Left, float Top, float Width, int Index);
  void ApplyShortcut(int Index);
  void EnableShortcut(int Index, bool Enabled);
  void ReportShortcut(int Index, const QString &Message, bool Error);
  void DrawVisualCards(float Left, float Right, float Top, float Width, bool Stacked);
  void DrawInspector();
  void DrawRecordDetails();
  void DrawFileToolbar();
  void DrawFileDialog();
  void DrawSnapshotToolbar();
  void ShowSnapshotRecords();
  void CaptureSnapshotInto(int Slot, bool Compare);
  void NavigateDirectory(const QString &Path, int HistoryPosition = -1);
  void ReplaceRecords(QJsonArray Rows);
  void DrawSearch();
  void DrawAccount();
  void DrawChat();
  void SubmitAccount(const QString &Path);
  void SyncChat();
  void RefreshRecords();
  void SaveSettings();
  bool Set(const QString &Section, const QString &Key, const QJsonValue &Value);
  void SetVisual(const QString &Key, const QJsonValue &Value);
  QByteArray T(const char *Key) const;
  bool CanOpen(int Index) const;
  QString AccountName() const;
  QString EditionName() const;
  WorkspaceActions Actions;
  std::unique_ptr<NlQtBridge> Bridge;
  std::unique_ptr<ImGuiFrameRenderer> Graphics;
  QPointer<VisualModuleList> ModuleListRenderer;
  DynamicIsland Island;
  Chat::Session ChatModel;
  QNetworkAccessManager Network;
  QThreadPool Workers;
  QFutureWatcher<QJsonArray> Query;
  QFutureWatcher<QJsonObject> SnapshotQuery;
  QTimer SnapshotWatch;
  int CaptureSlot = 0;
  bool CompareAfterCapture = false;
  QJsonArray Records;
  QStringList Columns;
  QString RecordRoute, NoticeText, Preedit;
  QVector<int> MatchingRows;
  QByteArray LastFilter;
  bool FilterDirty = true, TextActive = false;
  bool QueryPending = false, RefreshQueued = false, SecretActive = false;
  quint64 PageGeneration = 0, QueryGeneration = 0;
  std::array<char, 1024> WallpaperPath{};
  QElapsedTimer MonitorClock;
  std::array<std::array<char, 128>, 2> Shortcuts{};
  std::array<QString, 2> ShortcutMessages;
  std::array<bool, 2> ShortcutErrors{};
  std::array<QJsonObject, 2> Snapshots;
  QJsonArray Differences;
  int SnapshotSlot = 0, SnapshotCategory = 0;
  bool ShowDiff = false, HasComparison = false, NetworkAuto = false, FirewallView = false;
  bool ShowDiskProtection = true, OpenRecordDetails = false;
  quint32 ThreadProcess = 0;
  quint64 ThreadProcessCreated = 0;
  QJsonObject DetailRecord;
  QString DetailTitle;
  QFutureWatcher<QJsonObject> FileInspection;
  int ProtocolFilter = 0;
  QString SnapshotMessage;
  std::array<char, 1024> SnapshotPath{};
  QStringList FileHistory;
  int HistoryPosition = -1;
  QString FileSelection, FileTarget, FileDialogError;
  enum class FileAction { None, CreateFolder, Rename, Trash };
  FileAction PendingFileAction = FileAction::None;
  std::array<char, 512> FileName{};
  QRectF ToolbarDragArea;
  QSize WindowShapeSize;
  qreal WindowShapeScale = 0, WindowShapeRadius = -1;
  float Sidebar = 196.f;
  Qt::Edges ResizeEdges;
  QElapsedTimer Clock, NoticeClock, InteractionClock;
  QTimer RepaintTimer;
  bool ActiveRedraw = false;
  QImage Frame;
  ImFont *Logo = nullptr;
  ImFont *DefaultLogo = nullptr;
  int CurrentPage = 0;
  bool Ready = false, DetailsOpen = false, SearchRequested = false;
  bool StartupLogin = false, Registering = false, AuthBusy = false;
  bool StartupFinished = false;
  bool Remember = false, AutoLogin = false;
  QString AuthMessage, AuthOperation;
  bool AuthMessageError = false;
  QString ConsoleText;
  QByteArray ConsoleBytes;
  bool SelectConsoleText = false;
  int SelectionStart = 0, SelectionEnd = 0;
  QRectF InputRect;
  std::array<char, 256> SearchText{}, Filter{}, User{}, CardKey{}, IslandText{};
  std::array<char, 1024> Password{}, NewPassword{}, Confirm{}, QueryPath{};
  std::array<char, 4096> Draft{};
};
} // namespace AegisNT
