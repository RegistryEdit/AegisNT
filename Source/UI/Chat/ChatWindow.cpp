#include "ChatWindow.h"
#include <QApplication>
#include <QClipboard>
#include <QCloseEvent>
#include <QContextMenuEvent>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QPlainTextEdit>
#include <QScreen>
#include <QScopedValueRollback>
#include <QScrollBar>
#include <QShortcut>
#include <QSignalBlocker>
#include <QTextDocument>
#include <QTextBlock>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>
#include <map>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <d3d11.h>
#include <d2d1_1.h>
#include <dwrite.h>
#include <dxgi1_2.h>
#include <dwmapi.h>
#include <windowsx.h>
#include <wrl/client.h>

namespace AegisNT::Chat {
namespace {
using Microsoft::WRL::ComPtr;
constexpr float TitleHeight = 40;
constexpr float SidebarWidth = 198;
constexpr float HeaderHeight = 70;
constexpr float ContentInset = 24;
constexpr float ComposerInset = 20;
constexpr float ComposerGap = 12;
constexpr float ConversationHeight = 72;

D2D1_RECT_F Rect(const QRectF &Value) {
    return D2D1::RectF(static_cast<float>(Value.left()), static_cast<float>(Value.top()),
                      static_cast<float>(Value.right()), static_cast<float>(Value.bottom()));
}
D2D1_COLOR_F Color(const QColor &Value) {
    return D2D1::ColorF(Value.redF(), Value.greenF(), Value.blueF(), Value.alphaF());
}

// 将 DX11 的 HWND 与 ZZKEEP0001740000ZZ 后备存储分离，使原生编辑器可以绘制文本、
// 选区、光标与 IME，而不会被 Present 覆盖。
class DrawingWidget final : public QWidget {
public:
    explicit DrawingWidget(QWidget *Owner) : QWidget(Owner) {
        setAttribute(Qt::WA_NativeWindow);
        setAttribute(Qt::WA_PaintOnScreen);
        setAttribute(Qt::WA_NoSystemBackground);
        setAttribute(Qt::WA_OpaquePaintEvent);
        setAttribute(Qt::WA_TransparentForMouseEvents);
    }
    std::function<void()> Draw;
    QPaintEngine *paintEngine() const override { return nullptr; }
protected:
    void paintEvent(QPaintEvent *) override { if (Draw) Draw(); }
    bool nativeEvent(const QByteArray &, void *Value, qintptr *Result) override {
        if (static_cast<MSG *>(Value)->message == WM_NCHITTEST) {
            *Result = HTTRANSPARENT;
            return true;
        }
        return false;
    }
};

// 原生 Qt 编辑器负责输入法、选择、剪贴板和多行输入；其余界面由 DX11 绘制。
class InputEdit final : public QPlainTextEdit {
public:
    using QPlainTextEdit::QPlainTextEdit;
    std::function<void()> OnSend;
    qreal ContentHeight(int MaxLines) const {
        const auto *Layout = qobject_cast<QPlainTextDocumentLayout *>(document()->documentLayout());
        const qreal Limit = fontMetrics().lineSpacing() * MaxLines;
        qreal Height = 0;
        for (auto Block = document()->begin(); Block.isValid(); Block = Block.next()) {
            Layout->ensureBlockLayout(Block);
            Height += Layout->blockBoundingRect(Block).height();
            if (Height >= Limit) break;
        }
        return std::min(std::max(Height, qreal(fontMetrics().height())), Limit) + 2;
    }
    void CenterContent(qreal TextHeight) {
        const int Padding = std::max(0, (contentsRect().height() - qCeil(TextHeight)) / 2);
        setViewportMargins(0, Padding, 0, Padding);
    }
protected:
    void keyPressEvent(QKeyEvent *Event) override {
        if ((Event->key() == Qt::Key_Return || Event->key() == Qt::Key_Enter) &&
            !Event->modifiers().testFlag(Qt::ShiftModifier) && !Composing) {
            if (OnSend) OnSend();
            Event->accept();
            return;
        }
        QPlainTextEdit::keyPressEvent(Event);
    }
    void inputMethodEvent(QInputMethodEvent *Event) override {
        Composing = !Event->preeditString().isEmpty();
        QPlainTextEdit::inputMethodEvent(Event);
    }
private:
    bool Composing = false;
};
}

class ChatWindow::Renderer {
public:
    struct Row {
        ComPtr<IDWriteTextLayout> Body;
        QString Meta;
        QString Date;
        QString Content;
        float Top = 0;
        float Height = 0;
        float Width = 0;
        bool Own = false;
        bool Notice = false;
    };

    ComPtr<ID3D11Device> Device;
    ComPtr<ID3D11DeviceContext> DeviceContext;
    ComPtr<IDXGISwapChain1> SwapChain;
    ComPtr<ID2D1Factory1> Factory;
    ComPtr<ID2D1Device> DrawDevice;
    ComPtr<ID2D1DeviceContext> Context;
    ComPtr<ID2D1Bitmap1> Target;
    ComPtr<ID2D1SolidColorBrush> Brush;
    ComPtr<IDWriteFactory> WriteFactory;
    std::map<int, ComPtr<IDWriteTextFormat>> Fonts;
    QVector<Row> Rows;
    QString CachedConversation;
    quint64 CachedRevision = ~quint64(0);
    quint64 CachedHistoryEpoch = ~quint64(0);
    float CachedWidth = 0;
    float CachedFontScale = 0;
    float TotalHeight = 0;
    QString CachedLanguage;
    QSize PixelSize;
    float Ratio = 1;
    bool Software = false;
    bool Ready = false;
    QRectF ScrollThumb;

    HRESULT Initialize(HWND Window, const QSize &Size, float Scale, bool ForceSoftware) {
        const D3D_FEATURE_LEVEL Levels[] = {D3D_FEATURE_LEVEL_11_0};
        D3D_FEATURE_LEVEL Actual{};
        Software = ForceSoftware;
        HRESULT Hr = D3D11CreateDevice(nullptr, Software ? D3D_DRIVER_TYPE_WARP : D3D_DRIVER_TYPE_HARDWARE,
            nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, Levels, 1, D3D11_SDK_VERSION,
            Device.GetAddressOf(), &Actual, DeviceContext.GetAddressOf());
        if (FAILED(Hr) && !Software) {
            Software = true;
            Hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr,
                D3D11_CREATE_DEVICE_BGRA_SUPPORT, Levels, 1, D3D11_SDK_VERSION,
                Device.ReleaseAndGetAddressOf(), &Actual, DeviceContext.ReleaseAndGetAddressOf());
        }
        if (FAILED(Hr)) return Hr;
        ComPtr<IDXGIDevice> DxgiDevice;
        ComPtr<IDXGIAdapter> Adapter;
        ComPtr<IDXGIFactory2> DxgiFactory;
        if (FAILED(Hr = Device.As(&DxgiDevice))) return Hr;
        if (FAILED(Hr = DxgiDevice->GetAdapter(Adapter.GetAddressOf()))) return Hr;
        if (FAILED(Hr = Adapter->GetParent(IID_PPV_ARGS(DxgiFactory.GetAddressOf())))) return Hr;
        DXGI_SWAP_CHAIN_DESC1 Description{};
        Description.Width = std::max(Size.width(), 1);
        Description.Height = std::max(Size.height(), 1);
        Description.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        Description.SampleDesc.Count = 1;
        Description.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        Description.BufferCount = 2;
        Description.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
        Description.Scaling = DXGI_SCALING_STRETCH;
        Description.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
        if (FAILED(Hr = DxgiFactory->CreateSwapChainForHwnd(Device.Get(), Window,
            &Description, nullptr, nullptr, SwapChain.GetAddressOf()))) return Hr;
        DxgiFactory->MakeWindowAssociation(Window, DXGI_MWA_NO_ALT_ENTER);
        D2D1_FACTORY_OPTIONS FactoryOptions{};
        if (FAILED(Hr = D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED,
            __uuidof(ID2D1Factory1), &FactoryOptions,
            reinterpret_cast<void **>(Factory.GetAddressOf())))) return Hr;
        if (FAILED(Hr = Factory->CreateDevice(DxgiDevice.Get(), DrawDevice.GetAddressOf()))) return Hr;
        if (FAILED(Hr = DrawDevice->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE,
            Context.GetAddressOf()))) return Hr;
        if (FAILED(Hr = Context->CreateSolidColorBrush(D2D1::ColorF(0, 0, 0), Brush.GetAddressOf()))) return Hr;
        if (FAILED(Hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
            reinterpret_cast<IUnknown **>(WriteFactory.GetAddressOf())))) return Hr;
        PixelSize = Size;
        Ratio = Scale;
        Hr = CreateTarget();
        Ready = SUCCEEDED(Hr);
        return Hr;
    }

    HRESULT CreateTarget() {
        ComPtr<IDXGISurface> Surface;
        HRESULT Hr = SwapChain->GetBuffer(0, IID_PPV_ARGS(Surface.GetAddressOf()));
        if (FAILED(Hr)) return Hr;
        const auto Properties = D2D1::BitmapProperties1(
            D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE),
            96.f * Ratio, 96.f * Ratio);
        Hr = Context->CreateBitmapFromDxgiSurface(Surface.Get(), Properties, Target.GetAddressOf());
        if (SUCCEEDED(Hr)) {
            Context->SetTarget(Target.Get());
            Context->SetDpi(96.f * Ratio, 96.f * Ratio);
            Context->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_CLEARTYPE);
        }
        return Hr;
    }

    HRESULT Resize(const QSize &Size, float Scale) {
        if (Size == PixelSize && Scale == Ratio) return S_OK;
        Context->SetTarget(nullptr);
        Target.Reset();
        PixelSize = Size;
        Ratio = Scale;
        HRESULT Hr = SwapChain->ResizeBuffers(0, std::max(Size.width(), 1),
            std::max(Size.height(), 1), DXGI_FORMAT_UNKNOWN, 0);
        if (FAILED(Hr)) return Hr;
        return CreateTarget();
    }

    IDWriteTextFormat *Format(float Size, bool Bold = false) {
        const int Key = qRound(Size * 100) * 2 + static_cast<int>(Bold);
        auto &Value = Fonts[Key];
        if (!Value) {
            WriteFactory->CreateTextFormat(L"Microsoft YaHei UI", nullptr,
                Bold ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_NORMAL,
                DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, Size, L"zh-CN", Value.GetAddressOf());
            if (Value) Value->SetWordWrapping(DWRITE_WORD_WRAPPING_EMERGENCY_BREAK);
        }
        return Value.Get();
    }

    ComPtr<IDWriteTextLayout> Layout(const QString &Text, float Size, float Width,
                                   bool Bold = false, bool SingleLine = false) {
        ComPtr<IDWriteTextLayout> Value;
        auto *TextFormat = Format(Size, Bold);
        if (!TextFormat) return Value;
        const HRESULT Hr = WriteFactory->CreateTextLayout(
            reinterpret_cast<const wchar_t *>(Text.utf16()), static_cast<UINT32>(Text.size()),
            TextFormat, std::max(Width, 1.f), SingleLine ? Size * 1.8f : 100000.f,
            Value.GetAddressOf());
        if (FAILED(Hr)) return {};
        if (SingleLine) {
            Value->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
            ComPtr<IDWriteInlineObject> Ellipsis;
            if (SUCCEEDED(WriteFactory->CreateEllipsisTrimmingSign(TextFormat, Ellipsis.GetAddressOf()))) {
                const DWRITE_TRIMMING Trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
                Value->SetTrimming(&Trim, Ellipsis.Get());
            }
        }
        return Value;
    }

    void Fill(const QRectF &Area, const QColor &Value, float Radius = 0) {
        Brush->SetColor(Color(Value));
        if (Radius > 0) Context->FillRoundedRectangle(D2D1::RoundedRect(Rect(Area), Radius, Radius), Brush.Get());
        else Context->FillRectangle(Rect(Area), Brush.Get());
    }
    void Border(const QRectF &Area, const QColor &Value, float Radius = 0) {
        Brush->SetColor(Color(Value));
        if (Radius > 0) Context->DrawRoundedRectangle(D2D1::RoundedRect(Rect(Area), Radius, Radius), Brush.Get(), 1);
        else Context->DrawRectangle(Rect(Area), Brush.Get(), 1);
    }
    void Line(float X1, float Y1, float X2, float Y2, const QColor &Value, float Width = 1) {
        Brush->SetColor(Color(Value));
        Context->DrawLine(D2D1::Point2F(X1, Y1), D2D1::Point2F(X2, Y2), Brush.Get(), Width);
    }
    void Text(const QString &Value, float X, float Y, float Width,
              const QColor &Ink, float Size, bool Bold = false, bool Right = false) {
        auto Item = Layout(Value, Size, Width, Bold, true);
        if (!Item) return;
        if (Right) Item->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
        Brush->SetColor(Color(Ink));
        Context->DrawTextLayout(D2D1::Point2F(X, Y), Item.Get(), Brush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }

    void CenteredText(const QString &Value, const QRectF &Area, const QColor &Ink, float Size) {
        auto Item = Layout(Value, Size, Area.width(), true, true);
        if (!Item) return;
        Item->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        DWRITE_TEXT_METRICS Metrics{};
        Item->GetMetrics(&Metrics);
        Brush->SetColor(Color(Ink));
        Context->DrawTextLayout(D2D1::Point2F(Area.left(), Area.center().y() - Metrics.height / 2),
                                Item.Get(), Brush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }

    void BuildRows(ChatWindow &Window) {
        const auto &Conversation = Window.Chat.Current();
        const float Width = Window.MessageRect().width();
        if (CachedHistoryEpoch == Window.Chat.HistoryGeneration() &&
            CachedConversation == Conversation.Peer.Name && CachedRevision == Conversation.MessageRevision &&
            CachedWidth == Width && CachedFontScale == Window.Colors.FontScale &&
            CachedLanguage == Window.Colors.Language) return;
        const bool SameLayout = CachedHistoryEpoch == Window.Chat.HistoryGeneration() &&
            CachedConversation == Conversation.Peer.Name && CachedWidth == Width &&
            CachedFontScale == Window.Colors.FontScale && CachedLanguage == Window.Colors.Language;
        const bool Incremental = SameLayout && Rows.size() < Conversation.Messages.size() &&
            Conversation.MessageRevision - CachedRevision ==
                static_cast<quint64>(Conversation.Messages.size() - Rows.size());
        const float OldHeight = TotalHeight;
        if (!Incremental) { Rows.clear(); TotalHeight = 0; }
        QDate PreviousDate;
        if (!Rows.isEmpty() && Rows.size() <= Conversation.Messages.size())
            PreviousDate = Conversation.Messages[Rows.size() - 1].ReceivedAt.date();
        for (qsizetype I = Rows.size(); I < Conversation.Messages.size(); ++I) {
            const Message &Message = Conversation.Messages[I];
            Row Value;
            Value.Own = Message.Own;
            Value.Notice = Message.Notice;
            Value.Content = Message.Content;
            if (Message.ReceivedAt.date() != PreviousDate) {
                PreviousDate = Message.ReceivedAt.date();
                Value.Date = PreviousDate == QDate::currentDate() ? Window.Tr("Today") : PreviousDate.toString("yyyy-MM-dd");
                Value.Date += QStringLiteral("  ") + Message.ReceivedAt.toString("HH:mm");
            }
            Value.Top = TotalHeight;
            const float FontSize = (Message.Notice ? 12.f : 15.f) * Window.Colors.FontScale;
            const float MaxWidth = Message.Notice ? Width - 24 : std::max(80.f, Width * .72f - 30);
            Value.Body = Layout(Message.Notice ? Window.Tr(Message.Content) : Message.Content, FontSize, MaxWidth);
            DWRITE_TEXT_METRICS Metrics{};
            if (Value.Body) Value.Body->GetMetrics(&Metrics);
            Value.Width = std::clamp(Metrics.widthIncludingTrailingWhitespace + 30, 44.f, MaxWidth + 30);
            const float BodyHeight = std::max(Message.Notice ? 20.f : 44.f, Metrics.height + 24);
            Value.Height = BodyHeight + (Message.Notice ? 12.f : 46.f) + (Value.Date.isEmpty() ? 0.f : 34.f);
            if (!Message.Notice)
                Value.Meta = Message.Sender.DisplayName() + QStringLiteral("  ·  ") + Message.ReceivedAt.toString("HH:mm");
            Rows.push_back(std::move(Value));
            TotalHeight += Rows.back().Height;
        }
        if (SameLayout && Window.ScrollFromBottom > 0)
            Window.ScrollFromBottom += TotalHeight - OldHeight;
        CachedConversation = Conversation.Peer.Name;
        CachedRevision = Conversation.MessageRevision;
        CachedHistoryEpoch = Window.Chat.HistoryGeneration();
        CachedWidth = Width;
        CachedFontScale = Window.Colors.FontScale;
        CachedLanguage = Window.Colors.Language;
        Window.ContentHeight = TotalHeight;
    }

    QImage Capture() {
        if (!Ready) return {};
        ComPtr<ID3D11Texture2D> Buffer;
        if (FAILED(SwapChain->GetBuffer(0, IID_PPV_ARGS(Buffer.GetAddressOf())))) return {};
        D3D11_TEXTURE2D_DESC Description{};
        Buffer->GetDesc(&Description);
        Description.Usage = D3D11_USAGE_STAGING;
        Description.BindFlags = 0;
        Description.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        Description.MiscFlags = 0;
        ComPtr<ID3D11Texture2D> Staging;
        if (FAILED(Device->CreateTexture2D(&Description, nullptr, Staging.GetAddressOf()))) return {};
        DeviceContext->CopyResource(Staging.Get(), Buffer.Get());
        D3D11_MAPPED_SUBRESOURCE Mapped{};
        if (FAILED(DeviceContext->Map(Staging.Get(), 0, D3D11_MAP_READ, 0, &Mapped))) return {};
        QImage Image(Description.Width, Description.Height, QImage::Format_ARGB32);
        for (UINT Y = 0; Y < Description.Height; ++Y)
            std::memcpy(Image.scanLine(Y), static_cast<const char *>(Mapped.pData) + Y * Mapped.RowPitch,
                        Description.Width * 4);
        DeviceContext->Unmap(Staging.Get(), 0);
        Image.setDevicePixelRatio(Ratio);
        return Image;
    }
};

ChatWindow::ChatWindow(WindowOptions Value, QWidget *Owner)
    : QWidget(nullptr, Qt::Window | Qt::FramelessWindowHint), LifetimeOwner(Owner),
      Options(std::move(Value)), Chat(this) {
    if (Owner)
        QObject::connect(Owner, &QObject::destroyed, this, [this] { delete this; });
    setObjectName("AegisChatWindow");
    setWindowTitle("AegisNT Chat");
    setMinimumSize(680, 480);
    resize(1030, 662);
    setAttribute(Qt::WA_NativeWindow);
    setAttribute(Qt::WA_QuitOnClose, false);
    setMouseTracking(true);
    auto *Surface = new DrawingWidget(this);
    DrawingSurface = Surface;
    Surface->setObjectName("ChatDX11Surface");
    Surface->Draw = [this] { Render(); };
    auto *Editor = new InputEdit(this);
    Input = Editor;
    Input->setProperty("FluentCompatibilityStyled", true);
    Input->setObjectName("ChatMessageInput");
    Input->setAttribute(Qt::WA_NativeWindow);
    Input->setFrameShape(QFrame::NoFrame);
    Input->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    Input->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    Input->setTabChangesFocus(true);
    Input->document()->setDocumentMargin(0);
    Editor->OnSend = [this] { Send(); };
    QObject::connect(Input, &QPlainTextEdit::textChanged, this, [this] {
        if (!LoadingDraft) Chat.SetDraft(Input->toPlainText());
        UpdateComposerLayout();
        ScheduleRender();
    });
    Chat.OnChanged = [this] { UpdateInput(); ScheduleRender(); };
    Chat.OnError = [this](const QString &Text) { if (Options.Log) Options.Log(Text); };
    Chat.OnLocalTitleChanged = [this](const QString &Title) {
        if (Options.LocalTitleChanged) Options.LocalTitleChanged(Title);
    };
    auto *Next = new QShortcut(QKeySequence("Ctrl+Tab"), this);
    QObject::connect(Next, &QShortcut::activated, this, [this] {
        SelectConversation((Chat.CurrentIndex() + 1) % Chat.Conversations().size());
    });
    auto *Previous = new QShortcut(QKeySequence("Ctrl+Shift+Tab"), this);
    QObject::connect(Previous, &QShortcut::activated, this, [this] {
        SelectConversation((Chat.CurrentIndex() + Chat.Conversations().size() - 1) % Chat.Conversations().size());
    });
    AppearanceTimer.setInterval(500);
    QObject::connect(&AppearanceTimer, &QTimer::timeout, this, [this] { RefreshAppearance(); });
    RefreshAppearance();
    UpdateInput();
}

ChatWindow::~ChatWindow() {
    AppearanceTimer.stop();
    Chat.OnChanged = {};
    Chat.OnError = {};
    Chat.OnLocalTitleChanged = {};
    Chat.Disconnect();
    Graphics.reset();
}

ChatWindow *ChatWindow::FindForOwner(const QWidget *Owner) {
    if (!Owner) return nullptr;
    for (QWidget *Widget : QApplication::topLevelWidgets()) {
        auto *Window = dynamic_cast<ChatWindow *>(Widget);
        if (Window && Window->LifetimeOwner.data() == Owner) return Window;
    }
    return nullptr;
}

QString ChatWindow::Tr(const QString &Text) const { return Options.Translate ? Options.Translate(Text) : Text; }
void ChatWindow::paintEvent(QPaintEvent *) { if (DrawingSurface) DrawingSurface->update(); }
void ChatWindow::ScheduleRender() { if (DrawingSurface) DrawingSurface->update(); }

QRectF ChatWindow::InputRect() const {
    const qreal Left = SidebarWidth + ContentInset;
    return {Left, height() - ComposerInset - ComposerFieldHeight,
            SendButtonRect().left() - ComposerGap - Left, ComposerFieldHeight};
}
QRectF ChatWindow::SendButtonRect() const {
    const float Width = std::max(76.f, 64.f * Colors.FontScale);
    return {width() - ContentInset - Width, height() - ComposerInset - ComposerButtonHeight,
            Width, ComposerButtonHeight};
}
float ChatWindow::ComposerHeight() const { return ComposerFieldHeight + ComposerInset * 2; }
QRectF ChatWindow::MessageRect() const {
    return {SidebarWidth + ContentInset, TitleHeight + HeaderHeight + 14,
            width() - SidebarWidth - ContentInset * 2, height() - TitleHeight - HeaderHeight - ComposerHeight() - 28};
}
QRectF ChatWindow::StatusRect() const { return {width() - 168., TitleHeight + 21, 142, 28}; }

void ChatWindow::Activate() {
    if (isMinimized()) showNormal();
    else show();
    raise();
    activateWindow();
    Input->setFocus();
}

void ChatWindow::RefreshAppearance() {
    const Appearance Next = Options.QueryAppearance ? Options.QueryAppearance() : Appearance{};
    if (Next == Colors && !Input->styleSheet().isEmpty()) return;
    Colors = Next;
    Colors.FontScale = std::clamp(Colors.FontScale, .75f, 1.75f);
    QFont Font("Segoe UI");
    Font.setStyleHint(QFont::SansSerif);
    Font.setPixelSize(qRound(14 * Colors.FontScale));
    Input->setFont(Font);
    Input->viewport()->setFont(Font);
    Input->document()->setDefaultFont(Font);
    Input->setPlaceholderText(Tr("Type a message"));
    Input->setStyleSheet(QStringLiteral(
        "QPlainTextEdit { background: %1; color: %2; border: none; border-radius: 0px; padding: 0px; "
        "font-family: 'Segoe UI'; font-size: %4px; }"
        "QScrollBar:vertical { width: 5px; background: %1; margin: 0; }"
        "QScrollBar::handle:vertical { background: %3; min-height: 18px; border-radius: 0px; }"
        "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }"
        "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: none; }")
        .arg(Colors.Surface.name(), Colors.Text.name(), Colors.Border.name()).arg(Font.pixelSize()));
    auto Palette = Input->palette();
    Palette.setColor(QPalette::PlaceholderText, Colors.Muted);
    Input->setPalette(Palette);
    UpdateComposerLayout();
    if (winId()) {
        const BOOL Dark = Colors.Dark;
        DwmSetWindowAttribute(reinterpret_cast<HWND>(winId()), 20, &Dark, sizeof(Dark));
    }
    ScheduleRender();
}

void ChatWindow::UpdateInput() {
    if (VisibleConversation != Chat.Current().Peer.Name ||
        VisibleAccount != Chat.LocalUser().Name || !Chat.IsLoggedIn()) {
        LoadingDraft = true;
        Input->setPlainText(Chat.Current().Draft);
        LoadingDraft = false;
        VisibleConversation = Chat.Current().Peer.Name;
        VisibleAccount = Chat.LocalUser().Name;
        ScrollFromBottom = 0;
    }
    Input->setEnabled(Chat.IsLoggedIn() && !Chat.LocalUser().Name.isEmpty());
    UpdateComposerLayout();
}

void ChatWindow::UpdateComposerLayout() {
    if (!Input || LayingOutComposer) return;
    const QScopedValueRollback<bool> Guard(LayingOutComposer, true);
    auto *Editor = static_cast<InputEdit *>(Input);
    // 先设置宽度，再测量原生文档的换行行数。
    Editor->setGeometry(InputRect().adjusted(12, 8, -12, -8).toRect());
    const qreal TextHeight = Editor->ContentHeight(3);
    ComposerButtonHeight = std::max(44, Editor->fontMetrics().height() + 18);
    ComposerFieldHeight = std::max(qreal(ComposerButtonHeight), std::ceil(TextHeight) + 16);
    Editor->setGeometry(InputRect().adjusted(12, 8, -12, -8).toRect());
    Editor->CenterContent(TextHeight);
    Editor->raise();
    ScheduleRender();
}

void ChatWindow::Send() {
    if (Chat.SendChatMessage(Input->toPlainText())) {
        Input->clear();
        ScrollFromBottom = 0;
        Input->setFocus();
        ScheduleRender();
    }
}

void ChatWindow::resizeEvent(QResizeEvent *) {
    if (DrawingSurface) DrawingSurface->setGeometry(rect());
    UpdateComposerLayout();
    ScheduleRender();
}

void ChatWindow::showEvent(QShowEvent *) {
    const HWND Handle = reinterpret_cast<HWND>(winId());
    LONG_PTR Style = GetWindowLongPtrW(Handle, GWL_STYLE);
    SetWindowLongPtrW(Handle, GWL_STYLE, Style | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX);
    const DWORD SmallRound = 3; // DWMWCP_ROUNDSMALL：较小的原生圆角半径。
    DwmSetWindowAttribute(Handle, 33, &SmallRound, sizeof(SmallRound));
    SetWindowPos(Handle, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
    RefreshAppearance();
    AppearanceTimer.start();
    Chat.SetViewActive(true);
    UpdateComposerLayout();
    DrawingSurface->setGeometry(rect());
    DrawingSurface->show();
    Input->raise();
    ScheduleRender();
}
void ChatWindow::hideEvent(QHideEvent *) {
    AppearanceTimer.stop();
    Chat.SetViewActive(false);
}
void ChatWindow::closeEvent(QCloseEvent *Event) { Event->ignore(); hide(); }

bool ChatWindow::RendererReady() const { return Graphics && Graphics->Ready; }
QString ChatWindow::RendererName() const {
    if (!RendererReady()) return GraphicsError;
    return Graphics->Software ? QStringLiteral("Direct3D 11 / WARP") : QStringLiteral("Direct3D 11 / Hardware");
}
QImage ChatWindow::CaptureFrame() {
    CapturedFrame = {};
    CaptureRequested = true;
    Render();
    CaptureRequested = false;
    return CapturedFrame;
}

void ChatWindow::Render() {
    if (!isVisible() || isMinimized() || width() < 1 || height() < 1) return;
    const float Scale = static_cast<float>(devicePixelRatioF());
    const QSize Pixels(qRound(width() * Scale), qRound(height() * Scale));
    HRESULT Hr = S_OK;
    if (!Graphics) {
        Graphics = std::make_unique<Renderer>();
        Hr = Graphics->Initialize(reinterpret_cast<HWND>(DrawingSurface->winId()), Pixels, Scale, Options.ForceSoftwareRenderer);
    } else Hr = Graphics->Resize(Pixels, Scale);
    if (FAILED(Hr)) {
        GraphicsError = QStringLiteral("DX11 initialization failed (0x%1)").arg(static_cast<quint32>(Hr), 8, 16, QLatin1Char('0'));
        Graphics.reset();
        if (++GraphicsFailures <= 3) QTimer::singleShot(100, this, [this] { ScheduleRender(); });
        else {
            const HWND Handle = reinterpret_cast<HWND>(DrawingSurface->winId());
            const HDC Dc = GetDC(Handle);
            RECT Area{};
            GetClientRect(Handle, &Area);
            FillRect(Dc, &Area, GetSysColorBrush(COLOR_WINDOW));
            DrawTextW(Dc, reinterpret_cast<const wchar_t *>(GraphicsError.utf16()), -1, &Area, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            ReleaseDC(Handle, Dc);
            if (Options.Log) Options.Log(GraphicsError);
        }
        return;
    }
    auto &G = *Graphics;
    const float W = width(), H = height(), F = Colors.FontScale;
    G.Context->BeginDraw();
    G.Context->SetTransform(D2D1::Matrix3x2F::Identity());
    G.Context->Clear(Color(Colors.Surface));
    G.Fill({0, TitleHeight, SidebarWidth, H - TitleHeight}, Colors.Sidebar);
    G.Fill({SidebarWidth, TitleHeight + HeaderHeight, W - SidebarWidth, H - TitleHeight - HeaderHeight - ComposerHeight()}, Colors.Background);
    G.Line(0, TitleHeight, W, TitleHeight, Colors.Border);
    G.Line(SidebarWidth, TitleHeight, SidebarWidth, H, Colors.Border);
    G.Line(SidebarWidth, TitleHeight + HeaderHeight, W, TitleHeight + HeaderHeight, Colors.Border);
    G.Line(SidebarWidth, H - ComposerHeight(), W, H - ComposerHeight(), Colors.Border);
    G.Text("AegisNT Chat", 20, 11, W - 180, Colors.Text, 14 * F, true);
    for (int I = 0; I < 3; ++I) {
        const QRectF Button(W - (3 - I) * 44, 0, 44, TitleHeight);
        const bool Hot = Button.contains(Hover);
        if (Hot) G.Fill(Button, I == 2 ? Colors.Danger : Colors.Selection);
        const QColor Ink = Hot && I == 2 ? QColor(Qt::white) : Colors.Muted;
        const float Cx = Button.center().x(), Cy = 20;
        if (I == 0) G.Line(Cx - 5, Cy, Cx + 5, Cy, Ink);
        else if (I == 1) {
            G.Border({Cx - 5, Cy - 5, 10, 10}, Ink);
            if (isMaximized()) G.Line(Cx - 2, Cy - 7, Cx + 7, Cy - 7, Ink);
        } else {
            G.Line(Cx - 5, Cy - 5, Cx + 5, Cy + 5, Ink);
            G.Line(Cx + 5, Cy - 5, Cx - 5, Cy + 5, Ink);
        }
    }
    G.Text(Tr("Conversations"), 22, TitleHeight + 23, SidebarWidth - 44, Colors.Muted, 13 * F);
    G.Context->PushAxisAlignedClip(Rect({0, TitleHeight + 64, SidebarWidth, H - TitleHeight - 64}), D2D1_ANTIALIAS_MODE_ALIASED);
    const auto &Chats = Chat.Conversations();
    const float SidebarMax = std::max(0.f, static_cast<float>(Chats.size()) * ConversationHeight - (H - TitleHeight - 77));
    SidebarScroll = std::clamp(SidebarScroll, 0.f, SidebarMax);
    for (int I = 0; I < Chats.size(); ++I) {
        const float Y = TitleHeight + 77 + I * ConversationHeight - SidebarScroll;
        if (Y + ConversationHeight < TitleHeight + 64 || Y > H) continue;
        const auto &Item = Chats[I];
        const QRectF Area(11, Y, SidebarWidth - 22, 64);
        const bool Selected = I == Chat.CurrentIndex();
        if (Selected || Area.contains(Hover)) G.Fill(Area, Colors.Selection, 4);
        const QString Name = I == 0 ? Tr("Public channel") : Item.Peer.DisplayName();
        G.Text(Name, 23, Y + 10, SidebarWidth - 47 - (Item.Unread ? 30 : 0),
            Selected ? Colors.Accent : Colors.Text, 14 * F, Selected);
        if (Item.Unread) G.Text(QString::number(Item.Unread), SidebarWidth - 47, Y + 11, 25,
                               Colors.Accent, 11 * F, false, true);
        const QString Preview = Item.Preview.isEmpty() ? (I == 0 ? Tr("All online users") :
            Item.Online ? Tr("Online") : Tr("Offline")) : Item.Preview;
        G.Text(Preview, 23, Y + 35, SidebarWidth - 47, Colors.Muted, 11 * F);
    }
    G.Context->PopAxisAlignedClip();
    G.Text(Chat.CurrentIndex() == 0 ? Tr("Public channel") : Chat.Current().Peer.DisplayName(),
           SidebarWidth + 27, TitleHeight + 22, W - SidebarWidth - 235, Colors.Text, 17 * F, true);
    const QString Status = Chat.IsConnecting() ? Tr("Connecting") : !Chat.IsConnected() ? Tr("Disconnected") :
        Chat.CurrentIndex() == 0 ? Tr("%1 online").arg(Chat.OnlineCount()) :
        Chat.Current().Online ? Tr("Online") : Tr("Offline");
    G.Text(Status, StatusRect().left(), StatusRect().top(), StatusRect().width(), Colors.Muted, 12 * F, false, true);

    G.BuildRows(*this);
    const QRectF View = MessageRect();
    ScrollFromBottom = std::clamp(ScrollFromBottom, 0.f, std::max(0.f, ContentHeight - static_cast<float>(View.height())));
    const float Offset = std::max(0.f, ContentHeight - static_cast<float>(View.height())) - ScrollFromBottom;
    G.Context->PushAxisAlignedClip(Rect(View), D2D1_ANTIALIAS_MODE_ALIASED);
    if (G.Rows.isEmpty()) G.Text(Tr("No messages yet."), View.left(), View.top() + 36,
                               View.width(), Colors.Muted, 13 * F);
    for (const auto &Row : G.Rows) {
        float Y = static_cast<float>(View.top()) + Row.Top - Offset;
        if (Y + Row.Height < View.top() || Y > View.bottom()) continue;
        if (!Row.Date.isEmpty()) {
            G.Text(Row.Date, View.left(), Y, View.width(), Colors.Muted, 11 * F, false, true);
            Y += 34;
        }
        if (!Row.Notice) {
            G.Text(Row.Meta, View.left(), Y, View.width(), Colors.Muted, 12 * F, false, Row.Own);
            Y += 25;
        }
        const float X = Row.Notice ? View.left() + (View.width() - Row.Width) / 2 :
                        Row.Own ? View.right() - Row.Width : View.left();
        const float BodyHeight = Row.Height - (Row.Date.isEmpty() ? 0 : 34) - (Row.Notice ? 12 : 46);
        if (!Row.Notice) G.Fill({X, Y, Row.Width, BodyHeight}, Row.Own ? Colors.Accent : Colors.Incoming, 5);
        if (Row.Body) {
            G.Brush->SetColor(Color(Row.Notice ? Colors.Muted : Row.Own ? QColor(Qt::white) : Colors.Text));
            G.Context->DrawTextLayout(D2D1::Point2F(X + 15, Y + (Row.Notice ? 0 : 12)),
                Row.Body.Get(), G.Brush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
        }
    }
    G.Context->PopAxisAlignedClip();
    G.ScrollThumb = {};
    if (ContentHeight > View.height()) {
        const float ThumbHeight = std::max(24.f, static_cast<float>(View.height() * View.height()) / ContentHeight);
        const float Fraction = 1.f - ScrollFromBottom / (ContentHeight - static_cast<float>(View.height()));
        G.ScrollThumb = {W - 8, View.top() + Fraction * (View.height() - ThumbHeight), 3, ThumbHeight};
        G.Fill(G.ScrollThumb, Colors.Border);
    }
    G.Border(InputRect(), Colors.Border, 4);
    // 输入文本仅由原生编辑器在其自己的 HWND 上绘制。
    const bool Enabled = Chat.IsConnected() && !Input->toPlainText().trimmed().isEmpty();
    G.Fill(SendButtonRect(), Enabled && SendButtonRect().contains(Hover) ? Colors.AccentHover : Colors.Accent, 4);
    G.CenteredText(Tr("Send"), SendButtonRect(), Qt::white, 14 * F);
    G.Border({.5, .5, W - 1, H - 1}, Colors.Border);
    Hr = G.Context->EndDraw();
    // 翻转模型 Present 会轮换缓冲区；需先读取已完成的当前帧。
    if (SUCCEEDED(Hr) && CaptureRequested) CapturedFrame = G.Capture();
    if (SUCCEEDED(Hr)) Hr = G.SwapChain->Present(1, 0);
    if (FAILED(Hr)) {
        GraphicsError = QStringLiteral("DX11 device lost (0x%1)").arg(static_cast<quint32>(Hr), 8, 16, QLatin1Char('0'));
        Graphics.reset();
        CapturedFrame = {};
        if (++GraphicsFailures <= 3) QTimer::singleShot(100, this, [this] { ScheduleRender(); });
        else if (Options.Log) Options.Log(GraphicsError);
    } else GraphicsFailures = 0;
}

int ChatWindow::ConversationAt(const QPointF &Position) const {
    if (Position.x() >= SidebarWidth || Position.y() < TitleHeight + 77) return -1;
    const int Index = static_cast<int>((Position.y() - TitleHeight - 77 + SidebarScroll) / ConversationHeight);
    return Index >= 0 && Index < Chat.Conversations().size() ? Index : -1;
}
void ChatWindow::SelectConversation(int Index) {
    Chat.SetDraft(Input->toPlainText());
    Chat.Select(Index);
    Input->setFocus();
}
void ChatWindow::mousePressEvent(QMouseEvent *Event) {
    if (Event->button() != Qt::LeftButton) return;
    const QPointF Point = Event->position();
    if (Point.y() < TitleHeight && Point.x() >= width() - 132) {
        const int Button = static_cast<int>((Point.x() - width() + 132) / 44);
        if (Button == 0) showMinimized();
        else if (Button == 1) isMaximized() ? showNormal() : showMaximized();
        else close();
    } else if (SendButtonRect().contains(Point)) Send();
    else if (StatusRect().contains(Point) && !Chat.IsConnected()) Chat.Connect();
    else if (Graphics && Graphics->ScrollThumb.adjusted(-5, 0, 5, 0).contains(Point)) {
        DraggingScroll = true;
        DragOrigin = Point.y();
        DragScroll = ScrollFromBottom;
    } else if (const int Index = ConversationAt(Point); Index >= 0) SelectConversation(Index);
    Event->accept();
}
void ChatWindow::mouseMoveEvent(QMouseEvent *Event) {
    Hover = Event->position();
    if (DraggingScroll && Graphics && !Graphics->ScrollThumb.isEmpty()) {
        const float Track = MessageRect().height() - Graphics->ScrollThumb.height();
        if (Track > 0) ScrollFromBottom = DragScroll - (Hover.y() - DragOrigin) *
            (ContentHeight - MessageRect().height()) / Track;
    }
    const int Index = ConversationAt(Hover);
    if (Index >= 0) setToolTip(Index == 0 ? Tr("Public channel") : Chat.Conversations()[Index].Peer.DisplayName());
    else if (StatusRect().contains(Hover)) setToolTip(Chat.Endpoint());
    else setToolTip({});
    ScheduleRender();
}
void ChatWindow::mouseReleaseEvent(QMouseEvent *) { DraggingScroll = false; }
void ChatWindow::leaveEvent(QEvent *) { Hover = {-1, -1}; setToolTip({}); ScheduleRender(); }
void ChatWindow::wheelEvent(QWheelEvent *Event) {
    const float Delta = Event->pixelDelta().isNull() ? Event->angleDelta().y() / 120.f * 54 : Event->pixelDelta().y();
    if (Event->position().x() < SidebarWidth) SidebarScroll -= Delta;
    else ScrollFromBottom += Delta;
    ScheduleRender();
    Event->accept();
}

void ChatWindow::contextMenuEvent(QContextMenuEvent *Event) {
    QMenu Menu(this);
    Menu.setProperty("FluentCompatibilityStyled", true);
    Menu.setStyleSheet(QStringLiteral("QMenu { background: %1; color: %2; border: 1px solid %3; border-radius: 4px; }"
        "QMenu::item { padding: 7px 20px; } QMenu::item:selected { background: %4; }")
        .arg(Colors.Surface.name(), Colors.Text.name(), Colors.Border.name(), Colors.Selection.name()));
    if (Graphics && MessageRect().contains(Event->pos())) {
        const float Offset = std::max(0.f, ContentHeight - static_cast<float>(MessageRect().height())) - ScrollFromBottom;
        const float Y = Event->pos().y() - MessageRect().top() + Offset;
        for (const auto &Row : Graphics->Rows) {
            if (Y >= Row.Top && Y < Row.Top + Row.Height) {
                auto *Copy = Menu.addAction(Tr("Copy message"));
                const QString Content = Row.Content;
                QObject::connect(Copy, &QAction::triggered, this, [Content] { QApplication::clipboard()->setText(Content); });
                Menu.addSeparator();
                break;
            }
        }
    }
    auto *Connection = Menu.addAction(Chat.IsConnected() || Chat.IsConnecting() ? Tr("Disconnect") : Tr("Connect"));
    QObject::connect(Connection, &QAction::triggered, this, [this] {
        Chat.IsConnected() || Chat.IsConnecting() ? Chat.Disconnect() : Chat.Connect();
    });
    auto *Reconnect = Menu.addAction(Tr("Reconnect on connection loss"));
    Reconnect->setCheckable(true);
    Reconnect->setChecked(Chat.AutoReconnect());
    QObject::connect(Reconnect, &QAction::toggled, this, [this](bool Enabled) {
        Chat.SetAutoReconnect(Enabled);
        if (Options.SaveAutoReconnect) Options.SaveAutoReconnect(Enabled);
    });
    Menu.exec(Event->globalPos());
}

bool ChatWindow::nativeEvent(const QByteArray &, void *NativeMessage, qintptr *Result) {
    const auto *Message = static_cast<MSG *>(NativeMessage);
    if (Message->message == WM_GETMINMAXINFO) {
        MONITORINFO Monitor{sizeof(MONITORINFO)};
        if (GetMonitorInfoW(MonitorFromWindow(Message->hwnd, MONITOR_DEFAULTTONEAREST), &Monitor)) {
            auto *Limits = reinterpret_cast<MINMAXINFO *>(Message->lParam);
            Limits->ptMaxPosition = {Monitor.rcWork.left - Monitor.rcMonitor.left,
                                     Monitor.rcWork.top - Monitor.rcMonitor.top};
            Limits->ptMaxSize = {Monitor.rcWork.right - Monitor.rcWork.left,
                                Monitor.rcWork.bottom - Monitor.rcWork.top};
            Limits->ptMinTrackSize = {qRound(minimumWidth() * devicePixelRatioF()),
                                     qRound(minimumHeight() * devicePixelRatioF())};
            *Result = 0;
            return true;
        }
    }
    if (Message->message == WM_NCCALCSIZE && Message->wParam) {
        *Result = 0;
        return true;
    }
    if (Message->message == WM_NCHITTEST) {
        RECT Bounds{};
        GetWindowRect(Message->hwnd, &Bounds);
        const int X = GET_X_LPARAM(Message->lParam), Y = GET_Y_LPARAM(Message->lParam);
        const int Border = qRound(6 * devicePixelRatioF());
        if (!isMaximized()) {
            const bool Left = X < Bounds.left + Border, Right = X >= Bounds.right - Border;
            const bool Top = Y < Bounds.top + Border, Bottom = Y >= Bounds.bottom - Border;
            if (Top || Bottom || Left || Right) {
                *Result = Top ? Left ? HTTOPLEFT : Right ? HTTOPRIGHT : HTTOP :
                          Bottom ? Left ? HTBOTTOMLEFT : Right ? HTBOTTOMRIGHT : HTBOTTOM :
                          Left ? HTLEFT : HTRIGHT;
                return true;
            }
        }
        const float LogicalX = (X - Bounds.left) / devicePixelRatioF();
        const float LogicalY = (Y - Bounds.top) / devicePixelRatioF();
        if (LogicalY < TitleHeight && LogicalX < width() - 132) {
            *Result = HTCAPTION;
            return true;
        }
    }
    return false;
}

} // 命名空间 AegisNT::Chat
