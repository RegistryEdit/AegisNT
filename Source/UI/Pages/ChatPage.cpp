// Chat 的导航入口；聊天状态与 DX11 绘制位于独立窗口。
#include "../Chat/ChatLauncher.inc"

QWidget *CreateChatPage() {
    auto *Page = new AegisNT::PageBase(nullptr);
    auto *Layout = Page->GetMainLayout();
    ConfigurePageLayout(Layout, 8);
    auto *Description = MakeLabel("Chat opens in a separate window.", 13, KTextMuted);
    auto *OpenButton = MakeButton("Open chat", true);
    Layout->addWidget(Description);
    Layout->addWidget(OpenButton, 0, Qt::AlignLeft);
    Layout->addStretch();
    QObject::connect(OpenButton, &QPushButton::clicked, Page, [Page] { OpenChatWindow(Page->window()); });
    return Page;
}