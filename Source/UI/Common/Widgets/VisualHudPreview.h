#pragma once

#include <QImage>
#include <QJsonObject>
#include <QMetaObject>
#include <QPointer>
#include <QRect>
#include <QTimer>
#include <QVector>
#include <QWidget>

#include <functional>

class QCheckBox;
class QComboBox;
class QLabel;
class QScreen;

namespace AegisNT {

class DynamicIsland;
class VisualModuleList;
class VisualModuleRegistry;
class VisualOverlayModule;

// 所有几何图形（包括持久偏移）均位于 Qt 逻辑像素中。的
// 编辑器不拥有渲染器，并且从不更改模块的启用首选项。
class VisualHudPreview final : public QWidget {
public:
  using AppearanceLoader = std::function<QJsonObject(const QString &)>;
  using AppearanceSaver =
      std::function<void(const QString &, const QJsonObject &)>;

  VisualHudPreview(DynamicIsland &Island, VisualModuleList *ModuleList,
                   VisualModuleRegistry *Modules, AppearanceLoader Load,
                   AppearanceSaver Save, QWidget *Owner = nullptr);
  ~VisualHudPreview() override;

  void Present();
  void SaveAndClose();
  void CancelAndClose();
  void ResetLayout();

  // 也在应用程序启动时安装，因此之前保存了放置工作
  // 惰性构建的视觉页面曾经被打开过。这座桥梁
  // 渲染器本身尚未使用共享放置字段。
  static void InstallPlacementSupport(DynamicIsland &Island,
                                      VisualModuleList *ModuleList,
                                      VisualModuleRegistry *Modules,
                                      AppearanceLoader Load);

protected:
  void paintEvent(QPaintEvent *Event) override;
  void mousePressEvent(QMouseEvent *Event) override;
  void mouseMoveEvent(QMouseEvent *Event) override;
  void mouseReleaseEvent(QMouseEvent *Event) override;
  void keyPressEvent(QKeyEvent *Event) override;
  void closeEvent(QCloseEvent *Event) override;

private:
  enum class Kind { Island, List, Module };
  struct Card {
    Kind Type = Kind::Module;
    QString Id;
    QString Title;
    QRect Geometry;
    QImage Frame;
    QJsonObject Original;
    QJsonObject Values;
    QPointer<VisualOverlayModule> Module;
    QPointer<QScreen> OriginalScreen;
    bool Touched = false;
    bool Pending = false;
  };

  QJsonObject Read(const Card &Item) const;
  void Write(Card &Item, const QJsonObject &Values);
  void BuildCards();
  void RefreshFrames();
  void UpdateBounds();
  void ArrangeToolbar();
  void PublishGeometry();
  QSize CardSize(const Card &Item) const;
  QPoint ResolvePosition(const Card &Item) const;
  QRect Clamp(const QRect &Geometry) const;
  QRect Snap(const QRect &Geometry);
  void DragTo(const QPoint &Position);
  void FinishDrag();
  void Commit(Card &Item);
  void KeepListPosition();
  void ReleaseScreens(bool Cancelled);
  void Restore();

  QPointer<DynamicIsland> Island;
  QPointer<VisualModuleList> ModuleList;
  VisualModuleRegistry *Modules = nullptr;
  AppearanceLoader LoadAppearance;
  AppearanceSaver SaveAppearance;
  QPointer<QScreen> Display;
  QVector<Card> Cards;
  QWidget *Toolbar = nullptr;
  QLabel *ScreenLabel = nullptr;
  QCheckBox *SnapEnabled = nullptr;
  QComboBox *ModuleSelector = nullptr;
  QTimer FrameTimer;
  QMetaObject::Connection ScreenConnection;
  QRect Available;
  QPoint GrabOffset;
  QVector<int> VerticalGuides;
  QVector<int> HorizontalGuides;
  int Selected = -1;
  int Dragging = -1;
  bool Initialized = false;
  bool Finished = false;
  bool HasFullscreenLayer = false;
};

} // namespace AegisNT
