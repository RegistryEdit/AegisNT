#pragma once

#include <QHash>
#include <QElapsedTimer>
#include <QPersistentModelIndex>
#include <QPointer>
#include <QSet>
#include <QSize>
#include <QWidget>
#include <functional>
#include <memory>

class QAbstractItemView;
class QDialog;
class QIcon;
class QLayout;
class QMenu;
class QWindow;

namespace AegisNT {
// 生产页面模型的第二个视图。小部件保持在屏幕外；
// ImGui 拥有绘图/输入，而原控制器拥有操作，
// 验证、选择、异步工作和对话框。
class NlQtBridge final : public QObject {
public:
    using Factory = std::function<QWidget *(int)>;
    NlQtBridge(QWindow *Window, Factory Create, std::function<void(const QString &)> Notify);
    ~NlQtBridge() override;
    void Activate(int Index);
    void Resize(QSize Size);
    void Render();
    void RenderOverlays();
    bool HasModal() const;
    // 在 ImGui 帧外部调用。当桥接对话框或
    // 菜单仍然可见，包括其异步关闭动画。
    bool DismissTransientWindows();
    QWidget *PageWidget(int Index) const { return Pages.value(Index); }
    void SetIconResolver(std::function<quint64(const QIcon &, int)> Resolver) { ResolveIcon = std::move(Resolver); }
    static NlQtBridge *Owner(const QObject *Object);
    static bool Notify(QWidget *Parent, const QString &Title, const QString &Text);

protected:
    bool eventFilter(QObject *Object, QEvent *Event) override;

private:
    struct ViewCache;
    std::shared_ptr<ViewCache> CacheForView(QAbstractItemView *View);
    void ForgetView(QAbstractItemView *View);
    void RenderWidget(QWidget *Widget, float Width, float Height = 0);
    void RenderLayout(QLayout *Layout, float Width, float Height = 0);
    void RenderSettings(QLayout *Layout, float Width);
    void RenderDashboard(QWidget *Widget, float Width);
    void RenderView(QAbstractItemView *View, float Width, float Height);
    void RenderMenu(QMenu *Menu);
    quint64 IconTexture(const QIcon &Icon, int Pixels = 32) const;
    bool DrawWidgetIcon(QWidget *Widget, float X, float Y, float Width, float Height) const;
    void RenderMenuOverlay();
    void RenderDialog(int Index);
    void ContextMenu(QAbstractItemView *View, const QModelIndex &Index);
    void Dispatch(QObject *Target, std::function<void()> Action);
    bool Visible(QWidget *Widget) const;
    QString Label(QWidget *Widget, const QString &Fallback = {}) const;
    QPointer<QWindow> Window;
    Factory Create;
    std::function<void(const QString &)> Notice;
    std::function<quint64(const QIcon &, int)> ResolveIcon;
    std::unique_ptr<QWidget> Host;
    QHash<int, QPointer<QWidget>> Pages;
    QList<QPointer<QDialog>> Dialogs;
    QList<QPointer<QDialog>> ClosingDialogs;
    QPointer<QMenu> Menu;
    QList<QPointer<QMenu>> ClosingMenus;
    QHash<QObject *, QByteArray> TextBuffers;
    QSet<QObject *> Observed;
    QHash<QObject *, QPersistentModelIndex> SelectionAnchors;
    QHash<QAbstractItemView *, std::shared_ptr<ViewCache>> ViewCaches;
    QHash<QObject *, QAbstractItemView *> ViewSources;
    quint64 ViewCacheClock = 0;
    int Requested = -1, Current = -1;
    QSize PageSize{900, 640};
    bool MenuRequested = false;
    bool MenuDismissRequested = false;
    QElapsedTimer MenuClock;
};
} // namespace AegisNT
