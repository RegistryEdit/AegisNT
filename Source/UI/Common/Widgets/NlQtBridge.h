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
// A second view of the production page models. Widgets remain off screen;
// ImGui owns drawing/input, while the original controllers own operations,
// validation, selection, asynchronous work and dialogs.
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
    QWidget *PageWidget(int Index) const { return Pages.value(Index); }
    void SetIconResolver(std::function<quint64(const QIcon &, int)> Resolver) { ResolveIcon = std::move(Resolver); }
    static NlQtBridge *Owner(const QObject *Object);
    static bool Notify(QWidget *Parent, const QString &Title, const QString &Text);

protected:
    bool eventFilter(QObject *Object, QEvent *Event) override;

private:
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
    QPointer<QMenu> Menu;
    QHash<QObject *, QByteArray> TextBuffers;
    QSet<QObject *> Observed;
    QHash<QObject *, QPersistentModelIndex> SelectionAnchors;
    int Requested = -1, Current = -1;
    QSize PageSize{900, 640};
    bool MenuRequested = false;
    bool MenuDismissRequested = false;
    QElapsedTimer MenuClock;
};
} // namespace AegisNT
