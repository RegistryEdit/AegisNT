// 主程序的配置/账号适配层；DX11 窗口和协议状态可以独立构建与测试。
#include "ChatWindow.h"

QWidget *OpenChatWindow(QWidget *Owner) {
    using AegisNT::Chat::ChatWindow;
    using AegisNT::Chat::WindowOptions;
    if (!Owner || !Account.IsLoggedIn || Account.UserName.isEmpty()) return nullptr;
    auto *Window = ChatWindow::FindForOwner(Owner);
    if (!Window) {
        WindowOptions Options;
        Options.QueryAppearance = [] {
            using AegisNT::Chat::Appearance;
            Appearance Result;
            Result.Dark = ConfigurationValue("Theme", "DarkMode", false).toBool();
            const auto &Palette = DefaultThemePalette(Result.Dark);
            Result.Surface = ConfiguredColor("CardSurfaceColor", Palette.CardSurface);
            Result.Sidebar = ConfiguredColor("SurfaceElevatedColor", Palette.ElevatedSurface);
            Result.Background = ConfiguredColor("PageBackgroundColor", Palette.PageBackground);
            Result.Border = ConfiguredColor("DividerColor", Palette.Divider);
            Result.Text = ConfiguredColor("TextColor", Palette.Text);
            Result.Muted = ConfiguredColor("MutedTextColor", Palette.MutedText);
            Result.Accent = ConfiguredColor("AccentColor", Palette.Accent);
            Result.AccentHover = ConfiguredColor("AccentHoverColor", Palette.AccentHover);
            Result.Incoming = ConfiguredColor("SurfaceSunkenColor", Palette.SunkenSurface);
            const auto Mix = [](qreal Accent, qreal Background) { return Accent * .12 + Background * .88; };
            Result.Selection = QColor::fromRgbF(Mix(Result.Accent.redF(), Result.Surface.redF()),
                Mix(Result.Accent.greenF(), Result.Surface.greenF()), Mix(Result.Accent.blueF(), Result.Surface.blueF()));
            Result.Danger = ConfiguredColor("DangerColor", Palette.Danger);
            Result.FontScale = ConfigurationValue("Theme", "FontScale", 100).toInt() / 100.f;
            Result.Language = AegisNT::ApplicationContext().ActiveLanguage;
            return Result;
        };
        Options.Translate = [](const QString &Text) { return AegisNT::TranslateText(Text); };
        Options.SaveAutoReconnect = [](bool Enabled) { SetConfigurationValue("Chat", "AutoReconnect", Enabled); };
        Options.Log = [](const QString &Text) { AppendConsoleOutput("[!] Chat: " + Text + "\n"); };
        Options.LocalTitleChanged = [](const QString &Title) {
            if (Account.Title == Title) return;
            Account.Title = Title;
            SetConfigurationValue("Account", "Title", Title);
            AegisNT::NotifyAccountSessionChanged();
        };
        Window = new ChatWindow(std::move(Options), Owner);
        const QPointer<ChatWindow> Guard(Window);
        AegisNT::ApplicationContext().AccountSessionListeners.push_back([Guard] {
            if (!Guard) return false;
            Guard->Model().SetLocalUser({Account.UserName.trimmed(), Account.Title.trimmed()},
                                       Account.UserType, Account.IsLoggedIn);
            if (!Account.IsLoggedIn) Guard->hide();
            return true;
        });
        AegisNT::ApplicationContext().UserTitleChangedListeners.push_back(
            [Guard](const QString &Name, const QString &Title) {
                if (!Guard) return false;
                Guard->Model().UpdateUserTitle(Name, Title);
                return true;
            });
        const QRect Available = Owner->screen()->availableGeometry();
        const QPoint Center = Owner->frameGeometry().center();
        Window->move(std::clamp(Center.x() - Window->width() / 2, Available.left(),
                               std::max(Available.left(), Available.right() - Window->width())),
                     std::clamp(Center.y() - Window->height() / 2, Available.top(),
                               std::max(Available.top(), Available.bottom() - Window->height())));
    }
    Window->Model().SetEndpoint(AegisNT::ServerEndpoints::ChatHost(),
                                AegisNT::ServerEndpoints::ChatPort());
    Window->Model().SetAutoReconnect(ConfigurationValue("Chat", "AutoReconnect", false).toBool());
    Window->Model().SetLocalUser({Account.UserName.trimmed(), Account.Title.trimmed()}, Account.UserType, Account.IsLoggedIn);
    Window->Activate();
    if (!Window->Model().IsConnected() && !Window->Model().IsConnecting()) Window->Model().Connect();
    return Window;
}
