#pragma once

#include <QColor>
#include <QHash>
#include <QImage>
#include <QJsonObject>
#include <QList>
#include <QMetaObject>
#include <QPoint>
#include <QRasterWindow>
#include <QRect>
#include <QSize>
#include <QString>
#include <QTimer>

#include <functional>
#include <memory>

struct ImDrawList;

namespace AegisNT {

class ImGuiFrameRenderer;
struct VisualModuleListEntry;

enum class VisualNotificationKind { Info, Success, Warning, Error };

void PushVisualNotification(VisualNotificationKind Kind, const QString &Title,
                            const QString &Detail = QString());

// 桌面覆盖层的锚定位置。锚点是 3x3 的网格
// 主屏幕工作区；偏移量是该锚点的逻辑像素。
struct VisualModulePlacement {
  int Anchor = 4;
  int OffsetX = 0;
  int OffsetY = 0;

  QRect Resolve(const QRect &Available, const QSize &Size) const;
};

// 可视页面上显示的每个桌面覆盖模块的基类。
// 一个模块拥有一个点击光栅窗口。渲染器已创建
// 仅在模块可见时有效，因此禁用的模块不会产生任何费用。
class VisualOverlayModule : public QRasterWindow {
public:
  VisualOverlayModule(QString Id, QString Title, QString Description);
  ~VisualOverlayModule() override;

  const QString &Id() const { return ModuleId; }
  const QString &Title() const { return ModuleTitle; }
  const QString &Description() const { return ModuleDescription; }

  // RequestedEnabled 是保存的首选项； IsEnabled 还需要
  // Premium 权利和正在运行的应用程序。
  bool IsRequestedEnabled() const { return RequestedEnabled; }
  bool IsEnabled() const;
  void SetEnabled(bool Value);
  void Preview();
  // 当模块显示其限时预览时为真：模块没有
  // 真实目标使用它来替换可读样本而不是空白。
  bool IsPreviewing() const { return PreviewTimer.isActive(); }
  void RefreshRenderer();
  void ReapplyAccess();
  void SetAppearance(const QJsonObject &Values);
  const QJsonObject &Appearance() const { return RequestedAppearance; }
  const QImage &CurrentFrame() const { return Frame; }

  // 为模块列表覆盖汇总的模块特定状态。
  virtual QString StatusTag() const { return QString(); }

  // Subclass contract.
  virtual QJsonObject DefaultAppearance() const = 0;
  // 自动放置模块的画布大小（以逻辑像素为单位）。
  virtual QSize DesignSize(const QJsonObject &Values) const = 0;
  virtual void DrawContent(ImDrawList *Draw, float Alpha,
                           const QJsonObject &Values) = 0;
  // 在覆盖定时器上运行。当必须渲染新帧时返回 true。
  // 子类将其运行时状态保存在成员中；值仅携带配置。
  virtual bool Tick(qint64 NowNs, const QJsonObject &Values) {
    Q_UNUSED(NowNs);
    Q_UNUSED(Values);
    return false;
  }
  virtual int TickIntervalMs(const QJsonObject &Values) const {
    Q_UNUSED(Values);
    return 250;
  }
  // 自动放置的模块从 Anchor/OffsetX/OffsetY 定位。模块
  // 跟踪其他窗口或覆盖整个桌面返回 false 和
  // 将自己定位在 Tick() 内。
  virtual bool AutoPlace() const { return true; }
  // 当 AutoPlace() 为 false 时在绘制之前调用。
  virtual void PositionSelf(const QRect &Available, const QJsonObject &Values) {
    Q_UNUSED(Available);
    Q_UNUSED(Values);
  }
  // 当为 true 时，子类直接绘制到 QRasterWindow 上
  // PaintEvent() 并绕过 UpdateFrame() 中的全表面 DX11->CPU 读回。
  virtual bool DirectRasterPaint() const { return false; }

protected:
  bool event(QEvent *Event) override;
  void paintEvent(QPaintEvent *Event) override;

  // 有效的屏幕 DPI 比率和平滑的视口比例因子（1.0 at 1080p@100%）。
  qreal EffectiveDpr() const;
  float ViewportScale() const;

  float MeasureText(float Size, const QString &Text);
  // 命名为 DrawLabel：windows.h 将 DrawText 映射到 UNICODE 下的 DrawTextW。
  void DrawLabel(ImDrawList *Draw, float X, float Y, float Size, unsigned Color,
                 const QString &Text, unsigned OutlineColor = 0,
                 float OutlineRadius = 0.0f, float OutlineSoftness = 1.0f);

  static QColor ReadColor(const QJsonObject &Values, const char *Key,
                          const QColor &Fallback);
  static int ReadInt(const QJsonObject &Values, const char *Key, int Fallback,
                     int Minimum, int Maximum);
  static bool ReadBool(const QJsonObject &Values, const char *Key, bool Fallback);
  static VisualModulePlacement ReadPlacement(const QJsonObject &Values);

private:
  void ApplyPremiumAccess();
  bool StartOverlay();
  void StopOverlay(bool CancelPreview = true);
  bool UpdateFrame();
  void QueueRefresh();
  void ScheduleRetry();
  void ConnectScreenSignals();
  void RunTick();
  int CurrentTickIntervalMs() const;

  QString ModuleId;
  QString ModuleTitle;
  QString ModuleDescription;
  QJsonObject RequestedAppearance;
  std::unique_ptr<ImGuiFrameRenderer> Graphics;
  QHash<QString, bool> MsdfTextRoutes;
  QImage Frame;
  QTimer PreviewTimer;
  QTimer RetryTimer;
  QTimer TickTimer;
  QList<QMetaObject::Connection> ScreenConnections;
  qint64 LastRenderNs = -1;
  bool RequestedEnabled = false;
  bool Enabled = false;
  bool ShuttingDown = false;
  bool Dirty = true;
  bool RefreshQueued = false;
};

// 拥有每个视觉模块，通过注入保持其状态
// 回调并报告模块列表覆盖的条目。
class VisualModuleRegistry {
public:
  using Loader = std::function<QJsonObject(const QString &Id)>;
  using Saver = std::function<void(const QString &Id, const QJsonObject &State)>;

  VisualModuleRegistry(Loader Load, Saver Save);
  ~VisualModuleRegistry();

  const QList<VisualOverlayModule *> &Modules() const { return Instances; }
  VisualOverlayModule *Find(const QString &Id) const;

  void Load();
  void SetEnabled(const QString &Id, bool Value, bool Persist = true);
  void SaveAppearance(const QString &Id, const QJsonObject &Values);
  void ReapplyAccess();
  QList<VisualModuleListEntry> Entries() const;
  int EnabledCount() const;

  void SetChangedCallback(std::function<void()> Callback) {
    Changed = std::move(Callback);
  }

private:
  void Add(VisualOverlayModule *Module);

  QList<VisualOverlayModule *> Instances;
  Loader LoaderFn;
  Saver SaverFn;
  std::function<void()> Changed;
};

} // namespace AegisNT
