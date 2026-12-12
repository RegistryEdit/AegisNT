#pragma once

#include "ChatSession.h"
#include <QColor>
#include <QImage>
#include <QPointer>
#include <QRectF>
#include <QWidget>
#include <memory>

class QPlainTextEdit;

namespace AegisNT::Chat {

struct Appearance {
    QColor Surface = QColor("#FFFFFF");
    QColor Sidebar = QColor("#F7F9FC");
    QColor Background = QColor("#FAFBFD");
    QColor Border = QColor("#E4E9F1");
    QColor Text = QColor("#18212F");
    QColor Muted = QColor("#748196");
    QColor Accent = QColor("#2E6CFF");
    QColor AccentHover = QColor("#3E7BFF");
    QColor Selection = QColor("#EAF0FF");
    QColor Incoming = QColor("#F0F3F8");
    QColor Danger = QColor("#C53D32");
    float FontScale = 1.0f;
    QString Language = QStringLiteral("en_US");
    bool Dark = false;
    bool operator==(const Appearance &) const = default;
};

struct WindowOptions {
    std::function<Appearance()> QueryAppearance;
    std::function<QString(const QString &)> Translate;
    std::function<void(bool)> SaveAutoReconnect;
    std::function<void(const QString &)> LocalTitleChanged;
    std::function<void(const QString &)> Log;
    bool ForceSoftwareRenderer = false;
};

class ChatWindow final : public QWidget {
public:
    explicit ChatWindow(WindowOptions Options, QWidget *Owner = nullptr);
    ~ChatWindow() override;
    static ChatWindow *FindForOwner(const QWidget *Owner);
    Session &Model() { return Chat; }
    void Activate();
    void RefreshAppearance();
    bool RendererReady() const;
    QString RendererName() const;
    QImage CaptureFrame();
    QRectF SendButtonRect() const;

protected:
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override;
    void showEvent(QShowEvent *) override;
    void hideEvent(QHideEvent *) override;
    void closeEvent(QCloseEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void leaveEvent(QEvent *) override;
    void wheelEvent(QWheelEvent *) override;
    void contextMenuEvent(QContextMenuEvent *) override;
    bool nativeEvent(const QByteArray &, void *, qintptr *) override;

private:
    class Renderer;
    void Render();
    void ScheduleRender();
    void UpdateInput();
    void UpdateComposerLayout();
    void Send();
    QString Tr(const QString &Text) const;
    QRectF InputRect() const;
    float ComposerHeight() const;
    QRectF MessageRect() const;
    QRectF StatusRect() const;
    int ConversationAt(const QPointF &Position) const;
    void SelectConversation(int Index);

    // 在不建立 Qt/原生窗口属主关系的情况下跟踪生命周期。
    QPointer<QWidget> LifetimeOwner;
    WindowOptions Options;
    Session Chat;
    std::unique_ptr<Renderer> Graphics;
    QWidget *DrawingSurface = nullptr;
    QPlainTextEdit *Input = nullptr;
    QTimer AppearanceTimer;
    Appearance Colors;
    QPointF Hover = {-1, -1};
    QString VisibleConversation;
    QString VisibleAccount;
    QImage CapturedFrame;
    QString GraphicsError;
    float ScrollFromBottom = 0;
    float SidebarScroll = 0;
    float ContentHeight = 0;
    float DragOrigin = 0;
    float DragScroll = 0;
    bool DraggingScroll = false;
    bool LoadingDraft = false;
    bool CaptureRequested = false;
    bool LayingOutComposer = false;
    float ComposerFieldHeight = 44;
    float ComposerButtonHeight = 44;
    int GraphicsFailures = 0;
};

} // 命名空间 AegisNT::Chat
