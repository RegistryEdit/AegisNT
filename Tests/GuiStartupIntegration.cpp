// 把生产窗口、页面和运行时编译进这个集成测试。
// 其子进程模式还会演练真实的 GUI/TUI 入口。
// 仅在一次性包含其原始头文件时重命名真实驱动后端的入口点。
// 两个生产运行时所有权存储随后链接到下方的内存内驱动后端，
// 绝不链接到 Windows SCM。
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
// 在安装原生测试后端之前，为名为 DELETE/ERROR/TRANSPARENT 的枚举
// 保持生产代码中 Qt 先于 Windows 的包含顺序。
#include <QFluent/FluentGlobal.h>
#include <QFluent/InfoBar.h>
#include <QFluent/Theme.h>
#include <winsock2.h>
#include <windows.h>
#include <map>
#include <mutex>
#include <string>
#include <vector>
#define LoadDriverService IntegrationUnusedRealLoadDriverService
#define UnloadDriverService IntegrationUnusedRealUnloadDriverService
#define IsDriverServiceRunning IntegrationUnusedRealIsDriverServiceRunning
#include "../Platform/DriverControl.h"
#undef LoadDriverService
#undef UnloadDriverService
#undef IsDriverServiceRunning
#define UnprotectProcess IntegrationUnusedRealUnprotectProcess
#define EnumProcessEntries IntegrationRealEnumProcessEntries
#define EnumerateThreadsAll IntegrationRealEnumerateThreadsAll
#include "../Platform/AegisCoreCall.h"
#undef UnprotectProcess
#undef EnumProcessEntries
#undef EnumerateThreadsAll

namespace {
std::mutex IntegrationDriverMutex;
std::map<std::wstring, bool> IntegrationDriverStates;
std::vector<std::wstring> IntegrationDriverUnloads;
int IntegrationDriverLoads = 0;
int IntegrationUnprotectRequests = 0;
bool IntegrationConsoleEnumeration = false;
DWORD IntegrationDriverLoadDelayMs = 0;
int IntegrationProcessQueries = 0;
int IntegrationThreadQueries = 0;
int IntegrationUnavailableQueries = 0;
int (*IntegrationModuleLiveCount)() = nullptr;
int IntegrationModuleInstancesAtFirstQuery = -1;
}

DWORD LoadDriverService(LPCWSTR, LPCWSTR ServiceName) {
    // 保持启动流程不被关闭，以便控制台测试能在加载期间进入 Task。
    if (IntegrationDriverLoadDelayMs) Sleep(IntegrationDriverLoadDelayMs);
    std::lock_guard Lock(IntegrationDriverMutex);
    ++IntegrationDriverLoads;
    IntegrationDriverStates[ServiceName] = true;
    return ERROR_SUCCESS;
}
DWORD UnloadDriverService(LPCWSTR ServiceName) {
    std::lock_guard Lock(IntegrationDriverMutex);
    IntegrationDriverUnloads.emplace_back(ServiceName);
    IntegrationDriverStates[ServiceName] = false;
    return ERROR_SUCCESS;
}
bool IsDriverServiceRunning(LPCWSTR ServiceName) {
    std::lock_guard Lock(IntegrationDriverMutex);
    const auto State = IntegrationDriverStates.find(ServiceName);
    return State != IntegrationDriverStates.end() && State->second;
}
VOID UnprotectProcess(ULONG) { ++IntegrationUnprotectRequests; }

BOOLEAN EnumProcessEntries(std::vector<PROCESS_ENUM_ENTRY> &Entries) {
    if (!IntegrationConsoleEnumeration) return IntegrationRealEnumProcessEntries(Entries);
    std::lock_guard Lock(IntegrationDriverMutex);
    ++IntegrationProcessQueries;
    if (IntegrationProcessQueries == 1 && IntegrationModuleLiveCount)
        IntegrationModuleInstancesAtFirstQuery = IntegrationModuleLiveCount();
    Entries.clear();
    if (!IntegrationDriverStates[L"Ring0Core"]) {
        ++IntegrationUnavailableQueries;
        G_LastAegisCoreError = ERROR_SERVICE_NOT_ACTIVE;
        return FALSE;
    }
    PROCESS_ENUM_ENTRY Entry{};
    Entry.ProcessId = GetCurrentProcessId();
    Entry.ThreadCount = 1;
    Entry.ObjectAddress = 0xFFFF800012345000ull;
    wcscpy_s(Entry.ImageName, L"ConsoleFixture");
    Entries.push_back(Entry);
    G_LastAegisCoreError = ERROR_SUCCESS;
    return TRUE;
}

BOOLEAN EnumerateThreadsAll(PTHREAD_ENUM_OUTPUT Output, ULONG Cursor) {
    if (!IntegrationConsoleEnumeration) return IntegrationRealEnumerateThreadsAll(Output, Cursor);
    std::lock_guard Lock(IntegrationDriverMutex);
    ++IntegrationThreadQueries;
    ZeroMemory(Output, sizeof(*Output));
    if (!IntegrationDriverStates[L"Ring0Core"]) {
        ++IntegrationUnavailableQueries;
        G_LastAegisCoreError = ERROR_SERVICE_NOT_ACTIVE;
        return FALSE;
    }
    Output->Size = sizeof(*Output);
    Output->Version = THREAD_ENUM_VERSION;
    Output->Count = Output->TotalCount = 1;
    auto &Entry = Output->Entries[0];
    Entry.ThreadId = GetCurrentThreadId();
    Entry.ProcessId = GetCurrentProcessId();
    Entry.Ethread = 0xFFFF800067890000ull;
    Entry.StartAddress = 0x00007FF612340000ull;
    Entry.PreviousMode = 1;
    Entry.ApcQueueable = 1;
    Entry.PrevModeStatus = Entry.ApcStatus = THREAD_FIELD_OK;
    Entry.Priority = 8;
    G_LastAegisCoreError = ERROR_SUCCESS;
    return TRUE;
}

#define main AegisNTInteractiveMain
#include "../AegisNT.cpp"
#undef main
#include <QTemporaryDir>
#include <QStandardItemModel>
#include <QThreadPool>
#include <QPlainTextEdit>
#include <QTextBrowser>
#include <QTcpServer>
#include "../Platform/ChatProtocol.h"
#include <cstdlib>
#include <iostream>
#include "imgui_internal.h"

namespace {
int WorkspaceItemFrame = -1;
std::map<ImGuiID, ImRect> WorkspaceBounds;
QHash<QString, QRectF> WorkspaceItems;
}
void ImGuiTestEngineHook_ItemAdd(ImGuiContext *Context, ImGuiID Id, const ImRect &Bounds,
                                const ImGuiLastItemData *) {
    if (WorkspaceItemFrame != Context->FrameCount) {
        WorkspaceItemFrame = Context->FrameCount;
        WorkspaceBounds.clear();
        WorkspaceItems.clear();
    }
    WorkspaceBounds[Id] = Bounds;
}
void ImGuiTestEngineHook_ItemInfo(ImGuiContext *Context, ImGuiID Id, const char *Label, ImGuiItemStatusFlags) {
    const auto It = WorkspaceBounds.find(Id);
    if (!Label || It == WorkspaceBounds.end()) return;
    auto Bounds = It->second;
    Bounds.ClipWith(Context->CurrentWindow->ClipRect);
    if (Bounds.GetWidth() <= 0 || Bounds.GetHeight() <= 0 || WorkspaceItems.contains(QString::fromUtf8(Label))) return;
    WorkspaceItems.insert(QString::fromUtf8(Label), QRectF(Bounds.Min.x, Bounds.Min.y, Bounds.GetWidth(), Bounds.GetHeight()));
}
void ImGuiTestEngineHook_Log(ImGuiContext *, const char *, ...) {}
const char *ImGuiTestEngine_FindItemDebugLabel(ImGuiContext *, ImGuiID) { return nullptr; }

namespace {
int IntegrationChecks = 0;

QWidget *IntegrationCreateModuleRunPage() { return CreateModuleRunPage(); }
bool IntegrationAttemptModuleRun(ModuleEntry &Entry) {
    return StartModuleExecution(&Entry, nullptr);
}

template <typename EntryType>
EntryType IntegrationFixtureEntry(const QString &FixturePath) {
    EntryType Entry;
    Entry.Path = FixturePath.toUtf8().toStdString();
    Entry.Name = "Startup Slow Fixture";
    Entry.Category = "Auxiliary";
    Entry.Handle = LoadLibraryW(FixturePath.toStdWString().c_str());
    if (!Entry.Handle) return Entry;
    const auto Create = reinterpret_cast<ModuleBase *(*)()>(GetProcAddress(Entry.Handle, "CreateModule"));
    if (!Create) { FreeLibrary(Entry.Handle); Entry.Handle = nullptr; return Entry; }
    Entry.ModuleInstance = Create();
    Entry.Loaded = Entry.Valid = Entry.ModuleInstance != nullptr;
    Entry.SupportsCancel = GetProcAddress(Entry.Handle, "StopModule") != nullptr;
    return Entry;
}

template <typename EntryType>
EntryType IntegrationDriverEntry(const char *Name) {
    EntryType Entry;
    Entry.Name = Entry.ServiceName = Name;
    Entry.Path = std::string("synthetic-only/") + Name + ".sys";
    Entry.Category = "System Driver";
    Entry.Loaded = Entry.Valid = true;
    std::lock_guard Lock(IntegrationDriverMutex);
    IntegrationDriverStates[QString::fromUtf8(Name).toStdWString()] = true;
    return Entry;
}

void IntegrationPopulateShutdownAssets(const QString &FixturePath) {
    DllModules.push_back(IntegrationFixtureEntry<::ModuleEntry>(FixturePath));
    auto &Service = AegisNT::GlobalModuleService();
    Service.GetDllModules().push_back(IntegrationFixtureEntry<AegisNT::ModuleEntry>(FixturePath));
    DriverModules.push_back(IntegrationDriverEntry<::ModuleEntry>("IntegrationLegacyFirst"));
    DriverModules.push_back(IntegrationDriverEntry<::ModuleEntry>("IntegrationLegacySecond"));
    Service.GetDriverModules().push_back(IntegrationDriverEntry<AegisNT::ModuleEntry>("IntegrationServiceFirst"));
    Service.GetDriverModules().push_back(IntegrationDriverEntry<AegisNT::ModuleEntry>("IntegrationServiceSecond"));
    // --vmxon 与旧式发现可能记录同一个驱动服务。
    DriverModules.push_back(IntegrationDriverEntry<::ModuleEntry>("IntegrationShared"));
    Service.GetDriverModules().push_back(IntegrationDriverEntry<AegisNT::ModuleEntry>("IntegrationShared"));
    ModulesScanned = true;
}

class LayoutRequestCounter final : public QObject {
public:
    int Requests = 0;
protected:
    bool eventFilter(QObject *Watched, QEvent *Event) override {
        if (Event->type() == QEvent::LayoutRequest) ++Requests;
        return QObject::eventFilter(Watched, Event);
    }
};

bool IntegrationHasLabel(QWidget *Widget, const QString &Text) {
    for (auto *Label : Widget->findChildren<QLabel *>())
        if (Label->text() == Text) return true;
    return false;
}

void IntegrationCheck(bool Value, const char *Description) {
    ++IntegrationChecks;
    if (!Value) {
        std::cerr << "FAIL: " << Description << '\n';
        std::exit(1);
    }
}

bool IntegrationPumpUntil(const std::function<bool()> &Finished, int TimeoutMs = 8000) {
    QElapsedTimer Timer;
    Timer.start();
    while (!Finished() && Timer.elapsed() < TimeoutMs) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
        QThread::msleep(1);
    }
    QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
    return Finished();
}

class IntegrationPremiumSession final {
public:
    IntegrationPremiumSession() : Previous(Account) {
        Account = {.IsLoggedIn = true, .UserName = "premium-fixture",
                   .Premium = true, .Token = "integration-only"};
        AegisNT::NotifyAccountSessionChanged();
    }
    ~IntegrationPremiumSession() {
        Account = Previous;
        AegisNT::NotifyAccountSessionChanged();
    }
    IntegrationPremiumSession(const IntegrationPremiumSession &) = delete;
    IntegrationPremiumSession &operator=(const IntegrationPremiumSession &) = delete;
private:
    AegisNT::AccountSession Previous;
};

void IntegrationCheckDynamicIsland(const QString &OutputDirectory, bool TestHover) {
    Configuration = QJsonObject{
        {"Application", QJsonObject{{"InterfaceRenderer", "Qt"}, {"ConsoleVisible", false}, {"HotkeyToggleEnabled", false},
                                    {"HotkeyChatEnabled", false}}},
        {"Drivers", QJsonObject{{"AutoLoad", false}}},
        {"Modules", QJsonObject{{"AutoLoad", false}}}
    };
    const IntegrationPremiumSession Premium;
    LoadLanguageResources();
    ApplyApplicationLanguage("zh_CN");
    const QString Route = QString::number(AegisNT::KVisualPageIndex);
    const auto Overlay = []() -> AegisNT::DynamicIsland * {
        for (QWindow *Window : QGuiApplication::allWindows())
            if (auto *Island = qobject_cast<AegisNT::DynamicIsland *>(Window))
                return Island;
        return nullptr;
    };
    const QPoint OldCursor = QCursor::pos();
    const QRect Desktop = QGuiApplication::primaryScreen()->availableGeometry();
    {
        AegisNTWindow Window;
        Window.show();
        QCoreApplication::processEvents();
        auto *Nav = Window.findChild<NavigationPanel *>();
        auto *Visual = Nav->widget(Route);
        auto *Settings = Nav->widget("15");
        IntegrationCheck(Visual && Settings && Visual->mapToGlobal(QPoint()).y() < Settings->mapToGlobal(QPoint()).y(),
                         "Visual appears before Settings in the sidebar");
        Visual->click();
        auto *Toggle = Window.findChild<SwitchButton *>("DynamicIslandSwitch");
        auto *Island = Overlay();
        IntegrationCheck(Toggle && Island && !Toggle->isChecked() && !Island->isVisible(),
                         "old configuration defaults to a disabled island");
        IntegrationCheck(IntegrationPumpUntil([&] {
            return IntegrationHasLabel(&Window, QStringLiteral("灵动岛"));
        }), "Visual uses the Chinese language pack");
        auto *Scale = Window.findChild<QSlider *>("IslandScale");
        auto *Mode = Window.findChild<ComboBox *>("IslandCompactContent");
        auto *Custom = Window.findChild<QLineEdit *>("IslandCustomText");
        auto *Seconds = Window.findChild<SwitchButton *>("IslandShowSeconds");
        auto *Date = Window.findChild<QCheckBox *>("IslandShowDate");
        auto *Cpu = Window.findChild<QCheckBox *>("IslandShowCpu");
        auto *Memory = Window.findChild<QCheckBox *>("IslandShowMemory");
        auto *Preview = Window.findChild<QPushButton *>("IslandPreview");
        IntegrationCheck(Scale && Mode && Custom && Seconds && Date && Cpu && Memory && Preview,
                         "Visual exposes size, content and preview controls");
        Preview->click();
        IntegrationCheck(Island->isVisible() && !Island->IsEnabled() && !Toggle->isChecked(),
                         "preview works with the persistent switch off");
        IntegrationCheck(IntegrationPumpUntil([&] { return !Island->isVisible(); }, 7000) &&
                         !ConfigurationValue("Visual", "DynamicIsland", false).toBool(),
                         "preview expires without enabling the island");
        const HWND Foreground = GetForegroundWindow();
        Toggle->setChecked(true);
        IntegrationCheck(Island->isVisible() && GetForegroundWindow() == Foreground,
                         "enabling the island shows it without taking focus");
        const auto Styles = GetWindowLongPtrW(reinterpret_cast<HWND>(Island->winId()), GWL_EXSTYLE);
        IntegrationCheck((Styles & WS_EX_TRANSPARENT) && (Styles & WS_EX_TOPMOST),
                         "native overlay is topmost and click-through");
        IntegrationCheck(std::abs(Island->geometry().center().x() - Desktop.center().x()) <= 1 &&
                         Island->y() == Desktop.y() + 8, "island is centered at the top of the work area");
        const auto Capture = [Island] {
            return Island->CurrentFrame().scaled(Island->size(), Qt::IgnoreAspectRatio,
                                                  Qt::SmoothTransformation);
        };
        const QImage Frame = Capture();
        IntegrationCheck(Frame.pixelColor(0, 0).alpha() == 0 && Frame.pixelColor(106, 18).alpha() > 200,
                         "DX11 capsule has a transparent surround");
        // 只有显式请求桌面交互测试时才移动真实鼠标。
        if (TestHover) {
            QCursor::setPos(Desktop.center());
            const auto Collapsed = [&] { return Capture().pixelColor(55, 18).alpha() == 0; };
            IntegrationPumpUntil(Collapsed);
            Capture().save(OutputDirectory + "/island-compact.png");
            QCursor::setPos(Island->mapToGlobal(QPoint(106, 18)));
            const bool Expanded = IntegrationPumpUntil([&] {
                return Capture().pixelColor(6, 30).alpha() > 200;
            });
            Capture().save(OutputDirectory + "/island-expanded.png");
            QCursor::setPos(Desktop.center());
            const bool Retracted = IntegrationPumpUntil(Collapsed);
            QCursor::setPos(OldCursor);
            IntegrationCheck(Expanded, "hover expands the capsule");
            IntegrationCheck(Retracted, "leaving the island collapses it");
        }
        const QSize BaseSize = Island->size();
        for (int Percent : {75, 175, 125}) {
            Scale->setValue(Percent);
            IntegrationCheck(IntegrationPumpUntil([&] {
                return Island->size() == BaseSize * (Percent / 100.0);
            }), "moving the size slider resizes the live overlay");
            IntegrationCheck(std::abs(Island->geometry().center().x() - Desktop.center().x()) <= 1,
                             "resizing keeps the capsule centered");
        }
        Seconds->setChecked(true);
        IntegrationCheck(Island->Options().Seconds, "seconds are configurable for the clock");
        for (const QString &Key : {QStringLiteral("cpu"), QStringLiteral("memory")}) {
            Mode->setCurrentIndex(Mode->findData(Key));
            IntegrationCheck((Key == "cpu" && Island->Options().Compact == AegisNT::IslandOptions::Face::Cpu) ||
                             (Key == "memory" && Island->Options().Compact == AegisNT::IslandOptions::Face::Memory),
                             "localized selection updates the stable compact mode");
        }
        Mode->setCurrentIndex(Mode->findData("text"));
        Custom->insert(QStringLiteral("专注中"));
        IntegrationCheck(!Custom->isHidden() && !Seconds->isVisible() &&
                         Island->Options().Text == QStringLiteral("专注中"), "custom Unicode text is applied live");
        Preview->click();
        QElapsedTimer Sampling;
        Sampling.start();
        IntegrationPumpUntil([&] { return Sampling.elapsed() >= 1500; });
        const QImage Expanded = Capture();
        bool CpuInk = false, MemoryInk = false;
        for (int Y = Expanded.height() / 2; Y < Expanded.height(); ++Y) {
            for (int X = 0; X < Expanded.width(); ++X) {
                const QColor Ink = Expanded.pixelColor(X, Y);
                if (Ink.alpha() < 180) continue;
                if (X < Expanded.width() / 2 && Ink.red() - Ink.blue() > 80) CpuInk = true;
                if (X > Expanded.width() / 2 && Ink.green() - Ink.red() > 65) MemoryInk = true;
            }
        }
        IntegrationCheck(CpuInk && MemoryInk, "the rendered preview contains both colored usage meters");
        IntegrationCheck(Expanded.save(OutputDirectory + "/island-custom.png"), "custom preview captured");
        Date->setChecked(false);
        Cpu->setChecked(false);
        Memory->setChecked(false);
        IntegrationCheck(IntegrationPumpUntil([&] { return Island->height() == 50; }),
                         "disabling all details leaves only the scaled compact row");
        Memory->setChecked(true);
        IntegrationCheck(IntegrationPumpUntil([&] { return Island->height() > 50; }),
                         "single memory meter restores the expanded area");
        auto *Alignment = Window.findChild<ComboBox *>("IslandAlignment");
        auto *Margin = Window.findChild<QSlider *>("IslandMargin");
        auto *Opacity = Window.findChild<QSlider *>("IslandOpacity");
        auto *Hover = Window.findChild<SwitchButton *>("IslandHoverExpand");
        auto *Pinned = Window.findChild<SwitchButton *>("IslandAlwaysExpanded");
        auto *History = Window.findChild<SwitchButton *>("IslandHistory");
        auto *Motion = Window.findChild<SwitchButton *>("IslandMotion");
        IntegrationCheck(Alignment && Margin && Opacity && Hover && Pinned && History && Motion,
                         "Qt Visual exposes the extended island settings");
        Alignment->setCurrentIndex(2); Margin->setValue(44);
        Opacity->setValue(70); Hover->setChecked(false); Pinned->setChecked(true);
        History->setChecked(true); Motion->setChecked(false);
        IntegrationCheck(IntegrationPumpUntil([&] {
            return Island->x() + Island->width() == Desktop.x() + Desktop.width() - 16 && Island->y() == Desktop.y() + 44;
        }), "live island placement respects the work-area edge and top margin");
        IntegrationCheck(Island->Options().Opacity == 70 && Island->Options().AlwaysExpanded &&
                         Island->Options().History && !Island->Options().Motion && !Island->Options().HoverExpand,
                         "appearance and interaction controls update the live renderer");
        QElapsedTimer HistoryWait; HistoryWait.start();
        IntegrationPumpUntil([&] { return HistoryWait.elapsed() > 3500; });
        const auto HistoryFrame = Capture();
        IntegrationCheck(HistoryFrame.save(OutputDirectory + "/polish-island-history.png"), "history graph overlay captured");
        IntegrationCheck(HistoryFrame.pixelColor(HistoryFrame.width()/2, HistoryFrame.height()-16).alpha() > 100,
                         "keep-expanded renders the lower capsule without pointer hover");
        const auto Invalid = AegisNT::IslandOptions::FromJson({{"Opacity", 0}, {"Margin", 9999}, {"Alignment", -9}});
        IntegrationCheck(Invalid.Opacity == 40 && Invalid.Margin == 160 && Invalid.Alignment == 0,
                         "invalid persisted placement and opacity values are clamped");
        const auto PreservedVisual = ConfigurationSection("Visual");
        const auto PreservedOptions = Island->Options();
        Account.Premium = false;
        AegisNT::NotifyAccountSessionChanged();
        IntegrationCheck(!Island->isVisible() && !Island->IsEnabled(),
                         "losing Premium immediately hides and disables the island");
        IntegrationCheck(ConfigurationSection("Visual") == PreservedVisual,
                         "losing Premium retains all saved Visual preferences");
        Account.Premium = true;
        AegisNT::NotifyAccountSessionChanged();
        IntegrationCheck(IntegrationPumpUntil([&] {
            return Island->isVisible() && Island->IsEnabled() && Island->Options() == PreservedOptions;
        }), "restoring Premium resumes the island with its saved appearance");
        Settings->click();
        IntegrationCheck(Island->isVisible() && Window.findChild<QWidget *>("SettingsContent"),
                         "overlay remains active while navigating to Settings");
    }
    LoadConfiguration();
    {
        AegisNTWindow Window;
        auto *Island = Overlay();
        IntegrationCheck(Island && Island->isVisible(), "saved island starts before visiting Visual");
        Window.findChild<NavigationPanel *>()->widget(Route)->click();
        auto *Toggle = Window.findChild<SwitchButton *>("DynamicIslandSwitch");
        IntegrationCheck(Toggle && Toggle->isChecked(), "restored switch reflects the live overlay");
        const auto &Saved = Island->Options();
        IntegrationCheck(Saved.Scale == 125 && Saved.Compact == AegisNT::IslandOptions::Face::Text &&
                         Saved.Text == QStringLiteral("专注中") && Saved.Seconds && !Saved.Date &&
                         !Saved.Cpu && Saved.Memory, "size, text and individual detail choices survive restart");
        IntegrationCheck(Saved.Alignment == 2 && Saved.Margin == 44 && Saved.Opacity == 70 &&
                         Saved.AlwaysExpanded && Saved.History && !Saved.Motion && !Saved.HoverExpand,
                         "extended island appearance and behavior survive restart");
        Toggle->setChecked(false);
        LoadConfiguration();
        IntegrationCheck(!Island->isVisible() && !ConfigurationValue("Visual", "DynamicIsland", true).toBool(),
                         "disabling removes the overlay and persists the preference");
    }
    std::cout << "PASS: " << IntegrationChecks << " Dynamic Island checks\n";
}

// Input goes through the top-level window, including committed IME text.
void WorkspaceFrame() {
    QElapsedTimer Elapsed;
    Elapsed.start();
    IntegrationPumpUntil([&] { return Elapsed.elapsed() >= 85; });
}
void WorkspaceClick(QWindow *Window, QPoint Point, Qt::MouseButton Button = Qt::LeftButton) {
    for (auto Type : {QEvent::MouseMove, QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
        QMouseEvent Event(Type, QPointF(Point), QPointF(Window->mapToGlobal(Point)),
                          Type == QEvent::MouseMove ? Qt::NoButton : Button,
                          Type == QEvent::MouseButtonPress ? Button : Qt::NoButton, Qt::NoModifier);
        QCoreApplication::sendEvent(Window, &Event);
        WorkspaceFrame();
    }
}
void WorkspaceKey(QWindow *Window, int Key, Qt::KeyboardModifiers Modifiers = {}) {
    for (auto Type : {QEvent::KeyPress, QEvent::KeyRelease}) {
        QKeyEvent Event(Type, Key, Modifiers);
        QCoreApplication::sendEvent(Window, &Event);
        WorkspaceFrame();
    }
}
void WorkspaceText(QWindow *Window, const QString &Text) {
    QInputMethodEvent Event;
    Event.setCommitString(Text);
    QCoreApplication::sendEvent(Window, &Event);
    WorkspaceFrame();
}
QPoint WorkspaceControl(const QString &Label, float Fraction = .5f) {
    if (!IntegrationPumpUntil([&] { return WorkspaceItems.contains(Label); })) {
        std::cerr << "Missing ImGui control: " << Label.toStdString() << '\n';
        throw std::runtime_error("ImGui control was missing");
    }
    const QRectF R = WorkspaceItems.value(Label);
    return QPointF(R.left() + Fraction * R.width(), R.center().y()).toPoint();
}
void WorkspaceFixture() {
    Configuration = {{"Application", QJsonObject{{"InterfaceRenderer","ImGui"},{"ConsoleVisible",false},
                       {"HotkeyToggleEnabled",false},{"HotkeyChatEnabled",false}}},
                     {"Visual",QJsonObject{{"DynamicIsland",false},
                                           {"WorkspaceAppearance",QJsonObject{{"Stripes",false}}}}},
                     {"Drivers",QJsonObject{{"AutoLoad",false}}},{"Modules",QJsonObject{{"AutoLoad",false}}},
                     {"LicenseServer",QJsonObject{{"Address","http://127.0.0.1:1"}}}};
    Account = {};
    EnsureThemeConfiguration();
    LoadLanguageResources();
}

#include "WindowShapeRegression.inc"
#include "OverviewTelemetryRegression.inc"
#include "OverviewVisualRegression.inc"
#include "NeverloseIntegration.inc"

void IntegrationCheckImGuiWorkspace(const QString &OutputDirectory) {
    IntegrationCheckNeverlose(OutputDirectory);
}

void IntegrationCheckWorkspaceAccount() {
    const auto PreviousClipboard = QGuiApplication::clipboard()->text();
    std::string Input;
    std::getline(std::cin, Input);
    const auto Fixture = QJsonDocument::fromJson(QByteArray::fromStdString(Input)).object();
    WorkspaceFixture();
    ApplyApplicationLanguage("en_US");
    QTcpServer ChatFixture;
    IntegrationCheck(ChatFixture.listen(QHostAddress::LocalHost, AegisNT::ServerEndpoints::ChatPort()),
                     "local chat peer is listening on the compiled test port");
    WorkspaceWindows Windows(false);
    IntegrationCheck(Windows.ShowImGui(), "workspace starts with guest session");
    auto *View = Windows.ImGuiWindow();
    WorkspaceFrame();
    WorkspaceClick(View,WorkspaceControl("Account"));
    IntegrationCheck(View->Page()==23, "guest opens ImGui sign-in form");
    IntegrationCheck(WorkspaceItems.contains("##Username") && WorkspaceItems.contains("##Password") &&
                     !WorkspaceItems.contains("##License key (optional)") &&
                     !WorkspaceItems.contains("##License key"),
                     "guest Account asks only for sign-in credentials, not a license key");
    WorkspaceClick(View,WorkspaceControl("##Username"));
    WorkspaceText(View,Fixture["user"].toString());
    WorkspaceClick(View,WorkspaceControl("##Password"));
    WorkspaceText(View,Fixture["password"].toString());
    WorkspaceKey(View,Qt::Key_Return);
    IntegrationCheck(IntegrationPumpUntil([&]{ return Account.IsLoggedIn && !Account.Token.isEmpty(); }), "real server accepted ImGui login");
    WorkspaceFrame();
    IntegrationCheck(WorkspaceItems.contains("##License key") &&
                     WorkspaceItems.contains("Redeem license"),
                     "authenticated Account exposes membership redemption");
    if (Fixture.contains("key")) {
        const auto SignedInToken = Account.Token;
        WorkspaceClick(View,WorkspaceControl("##License key"));
        WorkspaceText(View,Fixture["key"].toString());
        WorkspaceKey(View,Qt::Key_Return);
        IntegrationCheck(IntegrationPumpUntil([&]{return Account.Premium;}), "real redemption upgraded membership");
        IntegrationCheck(Account.IsLoggedIn && Account.Token == SignedInToken && View->Page() == 23,
                         "redemption upgrades the current Account session without another sign-in");
    }
    IntegrationCheck(Account.UserName == Fixture["user"].toString() && Account.Premium==Fixture["premium"].toBool() &&
                     (Account.UserType==1)==Fixture["admin"].toBool(), "account role and edition match server");
    WorkspaceFrame();
    IntegrationCheck(View->CurrentFrame().save(QCoreApplication::applicationDirPath() + "/../neverlose-account-session.png"), "account session screenshot saved");
    WorkspaceClick(View,WorkspaceControl("Chat"));
    IntegrationCheck(View->Page()==14,"ImGui account toolbar opens Chat");
    WorkspaceClick(View,WorkspaceControl(TranslateText("Connect")));
    IntegrationCheck(IntegrationPumpUntil([&]{return ChatFixture.hasPendingConnections();}), "Connect opens the configured chat socket");
    auto *Peer = ChatFixture.nextPendingConnection();
    WorkspaceClick(View,WorkspaceControl("##message"));
    const auto Message = QStringLiteral("ImGui 消息确认");
    WorkspaceText(View,Message);
    WorkspaceKey(View,Qt::Key_Return);
    QByteArray Wire;
    IntegrationCheck(IntegrationPumpUntil([&]{
        Wire += Peer->readAll();
        return Wire.contains(Message.toUtf8());
    }), "ImGui composer sends Unicode through the chat service");
    WorkspaceClick(View, WorkspaceControl("##message"));
    WorkspaceText(View, "first line");
    WorkspaceKey(View, Qt::Key_Return, Qt::ShiftModifier);
    QKeyEvent ShiftRelease(QEvent::KeyRelease, Qt::Key_Shift, Qt::NoModifier);
    QCoreApplication::sendEvent(View, &ShiftRelease);
    WorkspaceText(View, "second line");
    WorkspaceKey(View, Qt::Key_Return);
    IntegrationCheck(IntegrationPumpUntil([&] {
        Wire += Peer->readAll(); return Wire.contains("first line\nsecond line");
    }), "Shift+Enter preserves multiline chat while Enter sends");
    Msg Echo{};
    strcpy_s(Echo.From, "fixture"); strcpy_s(Echo.To, "0");
    strcpy_s(Echo.Content, "copy message fixture");
    const ChatPacketHeader Header{static_cast<quint32>(ChatPacketType::Message), sizeof(Echo)};
    QByteArray Frame(reinterpret_cast<const char *>(&Header), sizeof(Header));
    Frame.append(reinterpret_cast<const char *>(&Echo), sizeof(Echo));
    Peer->write(Frame); Peer->flush(); WorkspaceFrame();
    WorkspaceClick(View, WorkspaceControl("##chat-message"), Qt::RightButton);
    if (!WorkspaceItems.contains("Copy message"))
        View->CurrentFrame().save(QCoreApplication::applicationDirPath() + "/../chat-missing-menu.png");
    WorkspaceClick(View, WorkspaceControl("Copy message"));
    IntegrationCheck(QGuiApplication::clipboard()->text() == "copy message fixture", "message context menu copies received content");
    WorkspaceClick(View, WorkspaceControl("Disconnect"));
    IntegrationCheck(IntegrationPumpUntil([&] { return Peer->state() == QAbstractSocket::UnconnectedState; }), "chat disconnect closes the real peer socket");
    QGuiApplication::clipboard()->setText(PreviousClipboard);
    std::cout << "PASS: " << IntegrationChecks << " ImGui account checks\n";
}

void IntegrationCheckModalSurfaces(const QString &OutputDirectory) {
    QWidget Host;
    Host.resize(900, 640);
    Host.setWindowTitle("Dialog surface verification");
    auto *Grid = new QWidget(&Host);
    Grid->setGeometry(Host.rect());
    Grid->setAttribute(Qt::WA_StyledBackground);
    auto PaintGrid = [&](bool Reverse) {
        Grid->setStyleSheet(Reverse ? "background: white; color: black;" : "background: black; color: white;");
        Grid->repaint();
    };
    auto *Rows = new QVBoxLayout(Grid);
    for (int I = 0; I < 16; ++I)
        Rows->addWidget(new BodyLabel(QString("Process %1              Account              Status").arg(I), Grid));
    Host.show();
    ShowLaunchAsDialog(&Host);
    auto *Prompt = Host.findChild<MessageBoxBase *>();
    IntegrationCheck(Prompt && IntegrationHasLabel(Prompt, "Run Process"), "real Run Process form opened");
    IntegrationCheck(IntegrationPumpUntil([&] { return Prompt->isVisible() && !Prompt->graphicsEffect(); }),
                     "modal entrance animation finished");
    auto *Panel = Prompt->centerWidget();
    auto *Footer = Panel->findChild<QWidget *>("buttonGroup");
    IntegrationCheck(Footer && !Prompt->isWindow(), "modal panel composites into owner");
    auto Sample = [&](QWidget *Part, const QPoint &Offset) {
        const QPoint Point = Part->mapTo(&Host, Offset);
        return Host.grab(QRect(Point, QSize(4, 4))).toImage().pixelColor(2, 2);
    };
    for (const auto &Preset : BuiltInThemePresets()) {
        for (bool Dark : {false, true}) {
            for (int Material = 0; Material <= 3; ++Material) {
                QJsonObject Values = ConfigurationSection("Theme");
                ApplyThemePreset(Values, Preset.Id, Dark);
                Values["DarkMode"] = Dark;
                Values["BackgroundMaterial"] = Material;
                Configuration["Theme"] = Values;
                BumpConfigurationGeneration();
                ApplyConfiguredAppearance(&Host);
                IntegrationCheck(IntegrationPumpUntil([&] { return !Host.property("ThemeAppearanceFinalizePending").toBool(); }),
                                 "theme changes reached open modal");
                const QPoint BodyPoint(12, Panel->height() / 3);
                const QPoint FooterPoint(10, Footer->height() / 2);
                PaintGrid(false);
                const QColor Body = Sample(Panel, BodyPoint);
                const QColor Buttons = Sample(Footer, FooterPoint);
                const QColor Outside = Sample(&Host, {4, 4});
                PaintGrid(true);
                IntegrationCheck(Outside != Sample(&Host, {4, 4}), "underlying contrast reached modal scrim");
                IntegrationCheck(Body == Sample(Panel, BodyPoint) && Buttons == Sample(Footer, FooterPoint),
                                 "changing underlying rows does not change form or footer pixels");
                const ThemePalette Palette = CurrentThemePalette();
                IntegrationCheck(Body.rgb() == Palette.CardSurface.rgb() && Buttons.rgb() == Palette.SunkenSurface.rgb(),
                                 "body and footer match selected opaque palette");
                if (Material == 3 && QString::fromLatin1(Preset.Id) == KDefaultThemePreset)
                    IntegrationCheck(Host.grab().save(OutputDirectory + (Dark ? "/modal-dark.png" : "/modal-light.png")),
                                     "composited modal captured");
            }
        }
    }
    std::cout << "PASS: " << IntegrationChecks << " modal checks, " << BuiltInThemePresets().size() * 8
              << " preset/mode/material combinations\n";
}

void IntegrationCheckShaderPresets(const QString &OutputDirectory) {
    Configuration = QJsonObject{
        {"Theme", QJsonObject{{"BackgroundMaterial", 3}, {"EnablePageTransition", false}}},
        {"Application", QJsonObject{{"InterfaceRenderer", "Qt"}, {"ConsoleVisible", false}, {"HotkeyChatEnabled", false},
                                    {"HotkeyToggleEnabled", false}}},
        {"Drivers", QJsonObject{{"AutoLoad", false}, {"Paths", QJsonArray{}}}},
        {"Modules", QJsonObject{{"AutoLoad", false}, {"Paths", QJsonArray{}}}},
        {"LicenseServer", QJsonObject{{"Address", "http://127.0.0.1:1"}}}
    };
    const IntegrationPremiumSession Premium;
    EnsureThemeConfiguration();
    LoadLanguageResources();
    ApplyApplicationLanguage("en_US");
    ApplyConfiguredAppearance(nullptr);
    AegisNTWindow Window;
    Window.resize(1240, 830);
    Window.show();
    Window.findChild<NavigationPanel *>()->widget("15")->click();
    ComboBox *Presets = nullptr;
    IntegrationCheck(IntegrationPumpUntil([&] {
        for (auto *Combo : Window.findChildren<ComboBox *>())
            if (Combo->findData("aurora") >= 0) Presets = Combo;
        return Presets != nullptr;
    }), "production settings expose the shader presets");
    auto Settled = [&] {
        return !Window.property("ThemeApplyQueued").toBool() &&
               !Window.property("ThemeAppearanceFinalizePending").toBool();
    };
    QDialog Child(&Window);
    Child.show();
    AegisNT::FluentFileDialog Files(&Child, "Select wallpaper", OutputDirectory);
    Files.show();
    for (const QString Id : {"aurora", "silk", "contour"}) {
        Presets->setCurrentIndex(Presets->findData(Id));
        IntegrationCheck(IntegrationPumpUntil([&] {
            return Settled() && ThemeBackdrop::For(&Window) && ThemeBackdrop::For(&Files);
        }), "theme reached owner and open file selector");
        IntegrationCheck(ConfigurationValue("Theme", "ShaderPreset", "").toString() == Id &&
                         ConfigurationValue("Theme", "BackgroundMaterial", 0).toInt() == 3 &&
                         Window.property("ThemeBackdropEffectiveMaterial").toInt() == 0,
                         "shader temporarily supersedes the saved native material");
    }
    IntegrationCheck(Files.grab().save(OutputDirectory + "/file-dialog.png"), "file selector captured");
    Files.hide();
    Child.hide();
    ApplyApplicationLanguage("zh_CN");
    IntegrationCheck(Presets->currentData().toString() == "contour" &&
                     Presets->currentText() == QStringLiteral("等高线"), "Chinese label retains preset ID");
    Presets->setCurrentIndex(Presets->findData("aurora"));
    IntegrationCheck(IntegrationPumpUntil(Settled) &&
                     ConfiguredShaderStyle() == ThemeShaders::Style::Aurora, "select preset from translated list");
    const QString Accent = CurrentThemePalette().Accent.name().toUpper();
    PushButton *ColorButton = nullptr;
    for (auto *Button : Window.findChildren<PushButton *>())
        if (Button->text() == Accent) { ColorButton = Button; break; }
    IntegrationCheck(ColorButton != nullptr, "custom color control available");
    QTimer::singleShot(80, &Window, [&] {
        auto *Dialog = Window.findChild<ColorDialog *>();
        IntegrationCheck(Dialog != nullptr, "color dialog opened");
        Dialog->setColor(QColor("#395e64"));
        Dialog->accept();
    });
    ColorButton->click();
    IntegrationCheck(IntegrationPumpUntil(Settled) && Presets->currentData().toString() == "custom" &&
                     ConfiguredShaderStyle() == ThemeShaders::Style::Aurora, "custom color preserves shader");
    LoadConfiguration();
    IntegrationCheck(ConfiguredShaderStyle() == ThemeShaders::Style::Aurora &&
                     CurrentThemePalette().Accent == QColor("#395e64"), "custom shader persisted on disk");
    QImage Patch(100, 100, QImage::Format_RGB32);
    Patch.fill(QColor("#623073"));
    const QString Path = OutputDirectory + "/wallpaper.png";
    IntegrationCheck(Patch.save(Path), "wallpaper fixture created");
    SetConfigurationValueTransient("Theme", "WallpaperPath", Path);
    SetConfigurationValueTransient("Theme", "WallpaperOpacity", 100);
    ApplyConfiguredAppearance(&Window);
    IntegrationCheck(IntegrationPumpUntil(Settled), "wallpaper settings applied");
    const auto Image = Window.grab().toImage();
    const int X = Image.width() / 2;
    IntegrationCheck(Image.pixelColor(X, 3) == QColor("#623073"), "wallpaper composited over shader");
    SetConfigurationValueTransient("Theme", "WallpaperPath", "");
    Presets->setCurrentIndex(Presets->findData("graphite"));
    IntegrationCheck(IntegrationPumpUntil([&] { return Settled() &&
                     Window.property("ThemeBackdropEffectiveMaterial").toInt() == 3; }) &&
                     !ThemeBackdrop::For(&Window), "leaving shader restores saved glass material");
    Window.PrepareForRuntimeShutdown();
    CleanupRuntimeOnExit();
    std::cout << "PASS: " << IntegrationChecks << " shader settings and persistence checks" << std::endl;
}

bool IntegrationHotkeyIsFree(UINT VirtualKey) {
    bool Free = false;
    std::thread Probe([&] {
        Free = RegisterHotKey(nullptr, 0xA180, MOD_CONTROL | MOD_ALT | MOD_SHIFT | MOD_NOREPEAT, VirtualKey);
        if (Free) UnregisterHotKey(nullptr, 0xA180);
    });
    Probe.join();
    return Free;
}

void IntegrationPressWindowHotkey(UINT VirtualKey) {
    const WORD Keys[] = {VK_CONTROL, VK_MENU, VK_SHIFT, static_cast<WORD>(VirtualKey)};
    INPUT Events[8]{};
    for (int Index = 0; Index < 4; ++Index) {
        Events[Index].type = Events[7 - Index].type = INPUT_KEYBOARD;
        Events[Index].ki.wVk = Events[7 - Index].ki.wVk = Keys[Index];
        Events[7 - Index].ki.dwFlags = KEYEVENTF_KEYUP;
    }
    IntegrationCheck(SendInput(8, Events, sizeof(INPUT)) == 8, "native shortcut key press reaches Windows input");
}

void IntegrationCheckShutdownAssets(int (*Creates)(), int (*Destroys)(), int (*Live)()) {
    auto &Service = AegisNT::GlobalModuleService();
    const auto Released = [](const auto &Entries) {
        return std::all_of(Entries.begin(), Entries.end(), [](const auto &Entry) {
            return !Entry.Loaded && !Entry.Handle && !Entry.ModuleInstance;
        });
    };
    const auto DriversStopped = [](const auto &Entries) {
        return std::all_of(Entries.begin(), Entries.end(), [](const auto &Entry) { return !Entry.Loaded; });
    };
    IntegrationCheck(Released(DllModules) && Released(Service.GetDllModules()),
        "shutdown destroys DLLs in both production ownership stores");
    IntegrationCheck(DriversStopped(DriverModules) && DriversStopped(Service.GetDriverModules()),
        "shutdown stops drivers in both production ownership stores");
    IntegrationCheck(Live() == 0 && Creates() == Destroys(), "shutdown destroys all synthetic DLL instances");
    std::lock_guard Lock(IntegrationDriverMutex);
    IntegrationCheck(IntegrationDriverLoads == 0, "shutdown tests never call a driver load backend");
    IntegrationCheck(IntegrationDriverUnloads.size() == 5, "five unique managed driver stubs are unloaded exactly once");
    IntegrationCheck(std::count(IntegrationDriverUnloads.begin(), IntegrationDriverUnloads.end(), L"IntegrationShared") == 1,
        "a driver recorded in both stores is unloaded only once");
    for (const auto &[Name, Loaded] : IntegrationDriverStates)
        IntegrationCheck(!Loaded, "shutdown leaves no running driver stub");
    const auto First = std::find(IntegrationDriverUnloads.begin(), IntegrationDriverUnloads.end(), L"IntegrationLegacyFirst");
    const auto Second = std::find(IntegrationDriverUnloads.begin(), IntegrationDriverUnloads.end(), L"IntegrationLegacySecond");
    const auto ServiceFirst = std::find(IntegrationDriverUnloads.begin(), IntegrationDriverUnloads.end(), L"IntegrationServiceFirst");
    const auto ServiceSecond = std::find(IntegrationDriverUnloads.begin(), IntegrationDriverUnloads.end(), L"IntegrationServiceSecond");
    IntegrationCheck(Second < First && ServiceSecond < ServiceFirst, "each driver store unloads in reverse ownership order");
}

// 该入口点持有 QApplication/QCoreApplication。预加载的合成资产
// 用于模拟在登录之前或父进程 IPC 就绪之前就已存在的模块。
int IntegrationCleanupProcess(int Argc, char **Argv) {
    IntegrationCheck(Argc >= 4, "cleanup process fixture and output paths supplied");
    const QString Mode = QString::fromLocal8Bit(Argv[1]);
    const QString FixturePath = QFileInfo(QString::fromLocal8Bit(Argv[2])).absoluteFilePath();
    const QString OutputPath = QFileInfo(QString::fromLocal8Bit(Argv[3])).absoluteFilePath();
    const HMODULE FixtureLibrary = LoadLibraryW(FixturePath.toStdWString().c_str());
    IntegrationCheck(FixtureLibrary != nullptr, "cleanup process loads only the synthetic DLL");
    using CountFunction = int (*)();
    const auto Creates = reinterpret_cast<CountFunction>(GetProcAddress(FixtureLibrary, "StartupFixtureCreateCount"));
    const auto Destroys = reinterpret_cast<CountFunction>(GetProcAddress(FixtureLibrary, "StartupFixtureDestroyCount"));
    const auto Live = reinterpret_cast<CountFunction>(GetProcAddress(FixtureLibrary, "StartupFixtureLiveCount"));
    IntegrationCheck(Creates && Destroys && Live, "cleanup process exports are readable");
    IntegrationPopulateShutdownAssets(FixturePath);
    IntegrationCheck(Live() == 2, "two independent production stores own the synthetic DLL");

    int Result = 0;
    std::atomic_bool DialogClosed{false};
    std::atomic_bool MainWindowSeen{false};
    std::atomic_bool GuestSessionVerified{false};
    if (Mode == "--cleanup-active-run" || Mode == "--cleanup-queued-run") {
        const auto BlockRuns = reinterpret_cast<void (*)(int)>(GetProcAddress(FixtureLibrary, "StartupFixtureBlockRuns"));
        const auto RunStarts = reinterpret_cast<CountFunction>(GetProcAddress(FixtureLibrary, "StartupFixtureRunStartCount"));
        const auto RunFinishes = reinterpret_cast<CountFunction>(GetProcAddress(FixtureLibrary, "StartupFixtureRunFinishCount"));
        const auto Stops = reinterpret_cast<CountFunction>(GetProcAddress(FixtureLibrary, "StartupFixtureStopCount"));
        const auto DestroyedWhileRunning = reinterpret_cast<CountFunction>(GetProcAddress(FixtureLibrary, "StartupFixtureDestroyedWhileRunning"));
        IntegrationCheck(BlockRuns && RunStarts && RunFinishes && Stops && DestroyedWhileRunning,
                         "cooperative lifetime fixture exports are readable");
        QGuiApplication::setAttribute(Qt::AA_DontCreateNativeWidgetSiblings);
        QApplication Application(Argc, Argv);
        Application.setQuitOnLastWindowClosed(false);
        Configuration = QJsonObject{
            {"Drivers", QJsonObject{{"AutoLoad", false}, {"Paths", QJsonArray{}}}},
            {"Modules", QJsonObject{{"AutoLoad", false}, {"Paths", QJsonArray{}}}}
        };
        bool FinalizedAfterCleanup = false;
        const bool Queued = Mode == "--cleanup-queued-run";
        std::atomic_bool BlockerStarted{false};
        std::atomic_bool ReleaseBlocker{false};
        std::thread Unblock;
        if (Queued) {
            QThreadPool::globalInstance()->setMaxThreadCount(1);
            QThreadPool::globalInstance()->start([&] {
                BlockerStarted = true;
                while (!ReleaseBlocker.load()) Sleep(1);
            });
            IntegrationCheck(IntegrationPumpUntil([&] { return BlockerStarted.load(); }), "operation pool is held before module submission");
        }
        {
            RuntimeShutdownGuard Cleanup([&] { FinalizedAfterCleanup = Live() == 0; });
            BlockRuns(Queued ? 0 : 1);
            IntegrationCheck(IntegrationAttemptModuleRun(DllModules.front()), "actual production module work starts");
            if (Queued) {
                IntegrationCheck(RunStarts() == 0, "module remains queued while pool is held");
                Unblock = std::thread([&] { Sleep(80); ReleaseBlocker = true; });
            } else {
                IntegrationCheck(IntegrationPumpUntil([&] { return RunStarts() == 1; }), "cooperative module reaches its blocking Run");
            }
        }
        if (Unblock.joinable()) Unblock.join();
        if (Queued) {
            IntegrationCheck(RunStarts() == 0 && RunFinishes() == 0 && !ModuleRunning.load(),
                             "shutdown cancels a queued module before Run can start");
        } else {
            IntegrationCheck(RunFinishes() == 1 && Stops() >= 1 && !ModuleRunning.load(),
                             "shutdown signals cancellation and joins the actual operation worker");
        }
        IntegrationCheck(DestroyedWhileRunning() == 0 && Live() == 0,
                         "module object and library are released only after Run returns");
        IntegrationCheck(FinalizedAfterCleanup, "runtime guard finalizes output after module cleanup");
    } else if (Mode == "--cleanup-login" || Mode == "--cleanup-main-window") {
        const bool MainWindowExit = Mode == "--cleanup-main-window";
        std::atomic_bool Finished{false};
        std::atomic_bool QuitScheduled{false};
        std::thread CloseLogin([&] {
            for (int Attempt = 0; Attempt < 200 && !Finished.load() &&
                 !(MainWindowExit ? QuitScheduled.load() : DialogClosed.load()); ++Attempt) {
                if (QCoreApplication *Application = QCoreApplication::instance()) {
                    QMetaObject::invokeMethod(Application, [&] {
                        if (QuitScheduled.load()) return;
                        if (MainWindowExit && DialogClosed.load()) {
                            for (QWindow *Window : QGuiApplication::allWindows()) {
                                auto *Workspace = dynamic_cast<AegisNT::NlWorkspace *>(Window);
                                if (!Workspace || !Workspace->isVisible() || Workspace->IsLoginRequired()) continue;
                                MainWindowSeen = true;
                                GuestSessionVerified = !Account.IsLoggedIn && Account.Token.isEmpty();
                                QuitScheduled = true;
                                QTimer::singleShot(120, Workspace, [] { QApplication::quit(); });
                                break;
                            }
                            if (QuitScheduled.load()) return;
                            for (QWidget *Widget : QApplication::topLevelWidgets()) {
                                auto *Window = dynamic_cast<AegisNTWindow *>(Widget);
                                if (!Window || !Window->isVisible() || !Window->winId()) continue;
                                MainWindowSeen = true;
                                GuestSessionVerified = !Account.IsLoggedIn && Account.Token.isEmpty();
                                QuitScheduled = true;
                                // 让真实窗口的初始页面/定时器工作
                                // 在其 aboutToQuit 清理之前先行进入。
                                QTimer::singleShot(120, Window, [] { QApplication::quit(); });
                                break;
                            }
                            return;
                        }
                        if (DialogClosed.load()) return;
                        for (QWindow *Window : QGuiApplication::allWindows()) {
                            auto *Workspace = dynamic_cast<AegisNT::NlWorkspace *>(Window);
                            if (!Workspace || !Workspace->isVisible() || !Workspace->IsLoginRequired()) continue;
                            const QString Action = MainWindowExit ? QStringLiteral("Skip")
                                                                  : QStringLiteral("##close-login");
                            if (!WorkspaceItems.contains(Action)) continue;
                            const QPoint Point = WorkspaceItems.value(Action).center().toPoint();
                            DialogClosed = true;
                            // Keep production shutdown in the outer event
                            // loop; pumping events here could destroy the
                            // workspace while a scripted click is still active.
                            int Delay = 0;
                            for (auto Type : {QEvent::MouseMove, QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
                                QTimer::singleShot(Delay, Workspace, [Workspace, Point, Type] {
                                    QMouseEvent Event(Type, QPointF(Point), QPointF(Workspace->mapToGlobal(Point)),
                                        Type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                                        Type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton,
                                        Qt::NoModifier);
                                    QCoreApplication::sendEvent(Workspace, &Event);
                                });
                                Delay += 80;
                            }
                            return;
                        }
                        for (QWidget *Widget : QApplication::topLevelWidgets()) {
                            auto *Dialog = qobject_cast<QDialog *>(Widget);
                            if (!Dialog || !Dialog->isVisible() || Dialog->windowTitle() != "AegisNT Login") continue;
                            QAbstractButton *Action = Dialog->findChild<QAbstractButton *>("TitleBarClose");
                            if (MainWindowExit) {
                                Action = nullptr;
                                for (auto *Button : Dialog->findChildren<QAbstractButton *>())
                                    if (Button->text() == "Skip") { Action = Button; break; }
                            }
                            if (!Action) continue;
                            DialogClosed = true;
                            Action->click();
                            break;
                        }
                    }, Qt::QueuedConnection);
                }
                Sleep(50);
            }
        });
        // --console-child 绕过真实的单实例探测，而缺少 --console
        // 则让本进程保持在生产 GUI 登录路径上。
        char Child[] = "--console-child";
        char *EntryArguments[] = {Argv[0], Child, nullptr};
        Result = AegisNTInteractiveMain(2, EntryArguments);
        Finished = true;
        CloseLogin.join();
        if (MainWindowExit) {
            IntegrationCheck(DialogClosed.load(), "actual production login Skip button enters guest mode");
            IntegrationCheck(MainWindowSeen.load() && GuestSessionVerified.load(), "actual production main window appears as an unauthenticated guest");
            IntegrationCheck(QuitScheduled.load() && Result == 0, "actual main-window event loop exits normally through aboutToQuit");
        } else {
            IntegrationCheck(DialogClosed.load(), "real production GUI login was closed");
            IntegrationCheck(Result == 0 && !Account.IsLoggedIn, "login cancellation exits before the main window");
        }
    } else {
        std::vector<char *> EntryArguments{Argv[0]};
        for (int Index = 4; Index < Argc; ++Index) EntryArguments.push_back(Argv[Index]);
        Result = AegisNT::Tui::RunConsoleMode(static_cast<int>(EntryArguments.size()), EntryArguments.data());
        IntegrationCheck(Result == (Mode == "--cleanup-console-early" ? 4 : 0), "real console entry returns the expected exit code");
    }
    IntegrationCheckShutdownAssets(Creates, Destroys, Live);
    CleanupRuntimeOnExit();
    IntegrationCheck(IntegrationDriverUnloads.size() == 5 && Creates() == Destroys(),
        "repeated global cleanup does not unload or destroy twice");
    QJsonObject Report{{"mode", Mode}, {"entry_exit_code", Result}, {"fixture_creations", Creates()},
        {"fixture_destructions", Destroys()}, {"driver_unloads", static_cast<int>(IntegrationDriverUnloads.size())},
        {"real_driver_loads", IntegrationDriverLoads}, {"checks", IntegrationChecks}, {"passed", true}};
    if (Mode == "--cleanup-main-window") {
        Report["main_window_shown"] = MainWindowSeen.load();
        Report["guest_session"] = GuestSessionVerified.load();
    }
    QFile Output(OutputPath);
    IntegrationCheck(Output.open(QIODevice::WriteOnly | QIODevice::Truncate), "cleanup report can be written");
    Output.write(QJsonDocument(Report).toJson(QJsonDocument::Indented));
    FreeLibrary(FixtureLibrary);
    std::cout << "PASS: " << IntegrationChecks << " production shutdown checks\n";
    return 0;
}
}

int IntegrationConsoleDriverStartup(int Argc, char **Argv) {
    IntegrationCheck(Argc >= 3, "console driver report path supplied");
    const QString OutputPath = QFileInfo(QString::fromLocal8Bit(Argv[2])).absoluteFilePath();
    IntegrationConsoleEnumeration = true;
    IntegrationDriverLoadDelayMs = 1500;
    std::vector<char *> EntryArguments{Argv[0]};
    for (int Index = 3; Index < Argc; ++Index) EntryArguments.push_back(Argv[Index]);
    const bool Integrated = HasCommandLineSwitch(static_cast<int>(EntryArguments.size()),
                                                 EntryArguments.data(), "--console-child");
    if (Integrated) IntegrationDriverStates[L"Ring0Core"] = true;
    const int Result = AegisNT::Tui::RunConsoleMode(static_cast<int>(EntryArguments.size()), EntryArguments.data());
    IntegrationCheck(Result == 0, "production console exits normally");
    QJsonObject Report{{"entry_exit_code", Result}, {"integrated", Integrated},
        {"driver_loads", IntegrationDriverLoads},
        {"driver_unloads", static_cast<int>(IntegrationDriverUnloads.size())},
        {"driver_running", IntegrationDriverStates[L"Ring0Core"]},
        {"process_queries", IntegrationProcessQueries}, {"thread_queries", IntegrationThreadQueries},
        {"unavailable_queries", IntegrationUnavailableQueries}, {"passed", true}};
    QFile Output(OutputPath);
    IntegrationCheck(Output.open(QIODevice::WriteOnly | QIODevice::Truncate), "console driver report can be written");
    Output.write(QJsonDocument(Report).toJson(QJsonDocument::Indented));
    return 0;
}

int IntegrationConsoleModuleStartup(int Argc, char **Argv) {
    IntegrationCheck(Argc >= 4, "console module fixture and report paths supplied");
    const QString FixturePath = QFileInfo(QString::fromLocal8Bit(Argv[2])).absoluteFilePath();
    const QString OutputPath = QFileInfo(QString::fromLocal8Bit(Argv[3])).absoluteFilePath();
    const HMODULE FixtureLibrary = LoadLibraryW(FixturePath.toStdWString().c_str());
    IntegrationCheck(FixtureLibrary != nullptr, "console fixture DLL reference is held for counters");
    using CountFunction = int (*)();
    const auto Creates = reinterpret_cast<CountFunction>(GetProcAddress(FixtureLibrary, "StartupFixtureCreateCount"));
    const auto Destroys = reinterpret_cast<CountFunction>(GetProcAddress(FixtureLibrary, "StartupFixtureDestroyCount"));
    const auto Live = reinterpret_cast<CountFunction>(GetProcAddress(FixtureLibrary, "StartupFixtureLiveCount"));
    const auto Starts = reinterpret_cast<CountFunction>(GetProcAddress(FixtureLibrary, "StartupFixtureRunStartCount"));
    const auto Finishes = reinterpret_cast<CountFunction>(GetProcAddress(FixtureLibrary, "StartupFixtureRunFinishCount"));
    const auto Stops = reinterpret_cast<CountFunction>(GetProcAddress(FixtureLibrary, "StartupFixtureStopCount"));
    const auto UnsafeDestructions = reinterpret_cast<CountFunction>(GetProcAddress(FixtureLibrary, "StartupFixtureDestroyedWhileRunning"));
    const auto BlockRuns = reinterpret_cast<void (*)(int)>(GetProcAddress(FixtureLibrary, "StartupFixtureBlockRuns"));
    IntegrationCheck(Creates && Destroys && Live && Starts && Finishes && Stops && UnsafeDestructions && BlockRuns,
                     "console fixture counter exports are readable");
    IntegrationConsoleEnumeration = true;
    IntegrationModuleLiveCount = Live;
    std::vector<char *> EntryArguments{Argv[0]};
    for (int Index = 4; Index < Argc; ++Index) EntryArguments.push_back(Argv[Index]);
    BlockRuns(HasCommandLineSwitch(Argc, Argv, "--block-module-runs") ? 1 : 0);
    const int Result = AegisNT::Tui::RunConsoleMode(static_cast<int>(EntryArguments.size()), EntryArguments.data());
    IntegrationCheck(Result == 0 && Live() == 0 && Creates() == Destroys(),
                     "console exit destroys every autoloaded DLL instance");
    IntegrationCheck(Starts() == Finishes() && UnsafeDestructions() == 0,
                     "console exit joins module execution before destruction");
    QJsonObject Report{{"entry_exit_code", Result}, {"fixture_creations", Creates()},
        {"fixture_destructions", Destroys()}, {"run_starts", Starts()}, {"run_finishes", Finishes()},
        {"stop_calls", Stops()}, {"destroyed_while_running", UnsafeDestructions()},
        {"instances_at_first_task_query", IntegrationModuleInstancesAtFirstQuery},
        {"driver_loads", IntegrationDriverLoads},
        {"driver_unloads", static_cast<int>(IntegrationDriverUnloads.size())}, {"passed", true}};
    IntegrationModuleLiveCount = nullptr;
    FreeLibrary(FixtureLibrary);
    Report["dll_unloaded"] = GetModuleHandleW(FixturePath.toStdWString().c_str()) == nullptr;
    IntegrationCheck(Report["dll_unloaded"].toBool(), "console releases the fixture DLL image");
    QFile Output(OutputPath);
    IntegrationCheck(Output.open(QIODevice::WriteOnly | QIODevice::Truncate), "console module report can be written");
    Output.write(QJsonDocument(Report).toJson(QJsonDocument::Indented));
    return 0;
}

int main(int Argc, char **Argv) {
    if (Argc >= 2 && std::string(Argv[1]) == "--console-module-startup")
        return IntegrationConsoleModuleStartup(Argc, Argv);
    if (Argc >= 2 && std::string(Argv[1]) == "--console-driver-startup")
        return IntegrationConsoleDriverStartup(Argc, Argv);
    if (Argc >= 2 && QString::fromLocal8Bit(Argv[1]).startsWith("--cleanup-"))
        return IntegrationCleanupProcess(Argc, Argv);
    QGuiApplication::setAttribute(Qt::AA_DontCreateNativeWidgetSiblings);
    QApplication Application(Argc, Argv);
    Application.setApplicationName("AegisNT startup integration");
    Application.setOrganizationName("AegisNT tests");
    Application.setQuitOnLastWindowClosed(false);
    AegisNT::InstallFluentCompatibility(Application);

    const auto Arguments = Application.arguments();
    if (Arguments.value(1) == "--workspace-account") {
        IntegrationCheckWorkspaceAccount();
        AegisNT::ShutdownBackgroundWorkers();
        return 0;
    }
    if (Arguments.value(1) == "--neverlose-workspace") {
        const QString OutputDirectory = QFileInfo(Arguments.value(2, ".")).absoluteFilePath();
        QDir().mkpath(OutputDirectory);
        IntegrationCheckNeverlose(OutputDirectory);
        AegisNT::ShutdownBackgroundWorkers();
        return 0;
    }
    if (Arguments.value(1) == "--imgui-workspace") {
        const QString OutputDirectory = QFileInfo(Arguments.value(2, ".")).absoluteFilePath();
        QDir().mkpath(OutputDirectory);
        IntegrationCheckImGuiWorkspace(OutputDirectory);
        AegisNT::ShutdownBackgroundWorkers();
        return 0;
    }
    if (Arguments.value(1) == "--dynamic-island") {
        const QString OutputDirectory = QFileInfo(Arguments.value(2, ".")).absoluteFilePath();
        QDir().mkpath(OutputDirectory);
        IntegrationCheckDynamicIsland(OutputDirectory, Arguments.contains("--hover"));
        return 0;
    }
    if (Arguments.value(1) == "--shader-presets") {
        const QString OutputDirectory = QFileInfo(Arguments.value(2, ".")).absoluteFilePath();
        QDir().mkpath(OutputDirectory);
        IntegrationCheckShaderPresets(OutputDirectory);
        return 0;
    }
    if (Arguments.value(1) == "--modal-surfaces") {
        const QString OutputDirectory = QFileInfo(Arguments.value(2, ".")).absoluteFilePath();
        QDir().mkpath(OutputDirectory);
        EnsureThemeConfiguration();
        ApplyConfiguredAppearance(nullptr);
        IntegrationCheckModalSurfaces(OutputDirectory);
        return 0;
    }
    if (Arguments.value(1) == "--glass-preview") {
        const QString PreviewLanguage = Arguments.contains("--english") ? "en_US" : "zh_CN";
        const QString OutputDirectory = QFileInfo(Arguments.value(2, ".")).absoluteFilePath();
        QDir().mkpath(OutputDirectory);
        Configuration = QJsonObject{
            {"Application", QJsonObject{{"InterfaceRenderer", "Qt"}, {"Language", PreviewLanguage}, {"ConsoleVisible", false},
                {"HotkeyToggleEnabled", false}, {"HotkeyChatEnabled", false}}},
            {"Drivers", QJsonObject{{"AutoLoad", false}, {"Paths", QJsonArray{}}}},
            {"Modules", QJsonObject{{"AutoLoad", false}, {"Paths", QJsonArray{}}}},
            {"Theme", QJsonObject{{"BackgroundMaterial", 3}, {"EnablePageTransition", false}}},
            {"LicenseServer", QJsonObject{{"Address", "http://127.0.0.1:1"}}}
        };
        Account = {};
        const IntegrationPremiumSession Premium;
        LoadLanguageResources();
        ActiveLanguage = PreviewLanguage;
        ApplyApplicationLanguage(ActiveLanguage);
        RuntimeLanguageFilter Filter;
        Application.installEventFilter(&Filter);
        EnsureThemeConfiguration();
        ApplyConfiguredAppearance(nullptr);
        AegisNTWindow Window;
        Window.resize(Arguments.contains("--wide") ? QSize(1600, 1000) : QSize(1320, 880));
        Window.show();
        auto *Navigation = Window.findChild<NavigationPanel *>();
        IntegrationCheck(Navigation != nullptr, "glass preview navigation exists");
        QTimer::singleShot(100, &Window, [&] {
            Window.hide();
            Window.showNormal();
        });
        int Step = 0;
        QTimer Capture;
        Capture.setInterval(900);
        QObject::connect(&Capture, &QTimer::timeout, &Window, [&] {
            if (Window.property("ThemeAppearanceFinalizePending").toBool())
                return;
            if (Step == 0) {
                auto *Stack = Window.findChild<StackedWidget *>();
                if (!Stack || Stack->widget(0)->layout()->count() == 0)
                    return;
                IntegrationCheck(LiquidGlass::RenderCount() > 0,
                                 "production window rendered liquid glass through OpenGL");
                IntegrationCheck(Window.grab().save(OutputDirectory + "/production-overview-light.png"),
                                 "glass overview preview saved");
                Navigation->widget("15")->click();
            } else if (Step == 1) {
                IntegrationCheck(Window.grab().save(OutputDirectory + "/production-settings-light.png"),
                                 "glass light settings preview saved");
                auto *DarkMode = Window.findChild<SwitchButton *>();
                IntegrationCheck(DarkMode != nullptr, "glass preview dark-mode control exists");
                DarkMode->setChecked(true);
            } else if (Step == 2) {
                IntegrationCheck(Window.grab().save(OutputDirectory + "/production-settings-dark.png"),
                                 "glass dark settings preview saved");
                if (Arguments.contains("--acceptance")) {
                    Capture.stop();
                    if (auto *Tray = Window.findChild<QSystemTrayIcon *>()) {
                        Tray->activated(QSystemTrayIcon::Context);
                        auto *Menu = qobject_cast<RoundMenu *>(QApplication::activePopupWidget());
                        IntegrationCheck(Menu && Menu->height() >= 3 * 26,
                                         "tray context activation shows full Fluent popup");
                        IntegrationCheck(Menu->grab().save(OutputDirectory + "/tray-menu.png"),
                                         "tray menu captured");
                        Menu->close();
                    }
                    QDialog Details(&Window);
                    Details.setWindowTitle("Details");
                    Details.show();
                    AegisNT::FluentFileDialog Files(&Details);
                    Files.show();
                    MessageBoxBase Prompt(&Window);
                    Prompt.show();
                    AegisNT::Chat::ChatWindow Chat({}, &Window);
                    Chat.show();
                    ComboBox *Materials = nullptr;
                    for (auto *Box : Window.findChildren<ComboBox *>())
                        if (Box->findText("Mica") >= 0)
                            Materials = Box;
                    IntegrationCheck(Materials != nullptr, "production material selector exists");
                    for (int Material : {0, 1, 2, 3}) {
                        Materials->setCurrentIndex(Material);
                        IntegrationCheck(IntegrationPumpUntil([&] {
                            for (QWidget *Top : QList<QWidget *>{&Window, &Details, &Files})
                                if (!Top->property("ThemeBackdropRequest").isValid() ||
                                    Top->property("ThemeBackdropRequest").toInt() != Material)
                                    return false;
                            return !Window.property("ThemeAppearanceFinalizePending").toBool() &&
                                   Prompt.property("ThemeBackdropEffectiveMaterial").isValid() &&
                                   Prompt.property("ThemeBackdropEffectiveMaterial").toInt() ==
                                       Window.property("ThemeBackdropEffectiveMaterial").toInt();
                        }), "settings propagate to open and nested dialogs");
                        for (QWidget *Top : QList<QWidget *>{&Window, &Details, &Files}) {
                            const bool Supported = Top->property("ThemeBackdropSupported").toBool();
                            IntegrationCheck(Top->property("ThemeBackdropEffectiveMaterial").toInt() ==
                                             (Supported || Material == 3 ? Material : 0),
                                             "effective material follows native support");
                            if (Material == 1 || Material == 2) {
                                DWM_SYSTEMBACKDROP_TYPE Type{};
                                if (SUCCEEDED(DwmGetWindowAttribute(reinterpret_cast<HWND>(Top->winId()),
                                              DWMWA_SYSTEMBACKDROP_TYPE, &Type, sizeof(Type))))
                                    IntegrationCheck(Type == (Material == 1 ? DWMSBT_TABBEDWINDOW : DWMSBT_TRANSIENTWINDOW),
                                                     "native HWND has selected system backdrop");
                            }
                        }
                        IntegrationCheck(!Chat.property("ThemeBackdropRequest").isValid() &&
                                         !Chat.property("ThemeBackdropEffectiveMaterial").isValid(),
                                         "standalone chat keeps its renderer");
                        if (Material == 0)
                            IntegrationCheck(Window.grab().save(OutputDirectory + "/production-settings-flat.png"),
                                             "flat material transition saved");
                    }
                    QDialog Late(&Window);
                    Late.show();
                    IntegrationCheck(Late.property("ThemeBackdropEffectiveMaterial").toInt() == 3,
                                     "new dialog inherits current material on first show");
                    Chat.hide();
                    Late.hide();
                    Prompt.hide();
                    Files.hide();
                    Details.hide();
                    IntegrationCheck(Window.grab().save(OutputDirectory + "/production-settings-restored.png"),
                                     "glass material transition saved");
                    IntegrationCheck(Window.property("ThemeBackdropEffectiveMaterial").toInt() == 3,
                                     "glass material restored after flat transition");
                    const QPixmap Ambient = Window.property("LiquidGlassWallpaper").value<QPixmap>();
                    IntegrationCheck(!Ambient.isNull() && !Window.property("LiquidGlassHasWallpaper").toBool(),
                                     "generated backdrop remains available without image wallpaper");
                    const auto Surfaces = Window.findChildren<QWidget *>();
                    int Painted = 0;
                    for (QWidget *Surface : Surfaces) {
                        if (!Surface->property("LiquidGlassSurface").toBool() ||
                            Surface->window() != &Window || !Surface->isVisible() ||
                            Surface->visibleRegion().isEmpty() ||
                            Surface->width() <= 2 || Surface->height() <= 2)
                            continue;
                        const QString Renderer = Surface->property("LiquidGlassRenderer").toString();
                        IntegrationCheck(!Renderer.isEmpty() && !Renderer.startsWith("QWidget fallback"),
                                         "visible production surfaces use OpenGL");
                        ++Painted;
                    }
                    IntegrationCheck(Painted > 0, "settings viewport contains painted glass surfaces");
                }
                if (Arguments.contains("--benchmark")) {
                    auto *Scroll = Window.findChild<QScrollArea *>("SettingsScroll");
                    IntegrationCheck(Scroll != nullptr, "glass benchmark scroll area exists");
                    const qint64 BackgroundKey = Window.property("LiquidGlassWallpaper").value<QPixmap>().cacheKey();
                    BumpConfigurationGeneration();
                    Window.grab();
                    IntegrationCheck(Window.property("LiquidGlassWallpaper").value<QPixmap>().cacheKey() == BackgroundKey,
                                     "unrelated configuration changes retain the glass backdrop");
                    QJsonObject Report;
                    const auto Measure = [&](const auto &Change) {
                        std::vector<double> Frames;
                        for (int Frame = 0; Frame < 40; ++Frame) {
                            QElapsedTimer Time;
                            Time.start();
                            Change(Frame);
                            Window.grab();
                            Frames.push_back(Time.nsecsElapsed() / 1000000.0);
                        }
                        std::sort(Frames.begin(), Frames.end());
                        return QJsonObject{{"median_ms", Frames[20]}, {"p95_ms", Frames[38]},
                                            {"worst_ms", Frames.back()}};
                    };
                    Report["scroll"] = Measure([&](int Frame) {
                        Scroll->verticalScrollBar()->setValue(Frame * 12);
                    });
                    Report["resize"] = Measure([&](int Frame) {
                        Window.resize(1280 + Frame * 2, 880);
                    });
                    SetConfigurationValueTransient("Theme", "BackgroundMaterial", 0);
                    ApplyConfiguredAppearance(&Window);
                    ApplyWindowBackdrop(&Window, 0);
                    Window.setStyleSheet(ApplicationStyleSheet(0));
                    Window.grab();
                    Report["flat_scroll"] = Measure([&](int Frame) {
                        Scroll->verticalScrollBar()->setValue(Frame * 12);
                    });
                    Report["dpr"] = Window.devicePixelRatioF();
                    Report["backdrop_cache_reused"] = true;
                    Report["gl_renderer"] = LiquidGlass::RendererDescription();
                    Report["gpu_frames"] = qint64(LiquidGlass::RenderCount());
                    QFile Output(OutputDirectory + "/production-performance.json");
                    IntegrationCheck(Output.open(QIODevice::WriteOnly), "glass performance report opened");
                    Output.write(QJsonDocument(Report).toJson(QJsonDocument::Indented));
                    std::cout << QJsonDocument(Report).toJson(QJsonDocument::Compact).constData() << '\n';
                }
                Capture.stop();
                if (!Arguments.contains("--interactive"))
                    Application.quit();
            }
            ++Step;
        });
        Capture.start();
        if (Arguments.contains("--interactive"))
            QTimer::singleShot(180000, &Application, &QCoreApplication::quit);
        const int Result = Application.exec();
        Window.PrepareForRuntimeShutdown();
        CleanupRuntimeOnExit();
        return Result;
    }
    IntegrationCheck(Arguments.size() >= 3, "fixture and output paths supplied");
    const QString Language = Arguments.value(3, "en_US");
    const QString OutputPath = QFileInfo(Arguments[2]).absoluteFilePath();
    QTemporaryDir FixtureDirectory;
    IntegrationCheck(FixtureDirectory.isValid(), "isolated module directory created");
    const QString FixturePath = FixtureDirectory.filePath("StartupSlowModule.dll");
    IntegrationCheck(QFile::copy(Arguments[1], FixturePath), "synthetic slow module copied");

    // 保留一份独立的 DLL 引用，使导出的计数器在生产运行时
    // 销毁其全部实例之后仍然可读。
    const HMODULE FixtureLibrary = LoadLibraryW(WidePath(FixturePath).c_str());
    IntegrationCheck(FixtureLibrary != nullptr, "fixture counter library loaded");
    using CountFunction = int (*)();
    using ThreadFunction = DWORD (*)();
    const auto Creates = reinterpret_cast<CountFunction>(GetProcAddress(FixtureLibrary, "StartupFixtureCreateCount"));
    const auto Destroys = reinterpret_cast<CountFunction>(GetProcAddress(FixtureLibrary, "StartupFixtureDestroyCount"));
    const auto Live = reinterpret_cast<CountFunction>(GetProcAddress(FixtureLibrary, "StartupFixtureLiveCount"));
    const auto CreatorThread = reinterpret_cast<ThreadFunction>(GetProcAddress(FixtureLibrary, "StartupFixtureCreatorThread"));
    IntegrationCheck(Creates && Destroys && Live && CreatorThread, "fixture counters exported");

    Configuration = QJsonObject{
        {"Application", QJsonObject{{"InterfaceRenderer", "Qt"}, {"Language", Language}, {"ConsoleVisible", false},
            {"Width", 1200}, {"Height", 800}, {"HotkeyToggleEnabled", false}}},
        {"Account", QJsonObject{{"AutoLogin", false}, {"SaveCredentials", false}}},
        {"Drivers", QJsonObject{{"AutoLoad", false}, {"Paths", QJsonArray{}}}},
        {"Modules", QJsonObject{{"AutoLoad", true}, {"Paths", QJsonArray{FixtureDirectory.path()}}}},
        {"Theme", QJsonObject{{"BackgroundMaterial", 0}, {"EnablePageTransition", false}}},
        {"LicenseServer", QJsonObject{{"Address", "http://127.0.0.1:1"}}}
    };
    Account = {};
    ModulesScanned = false;
    ModuleRunning = false;
    ApplicationState.DriverShutdownPerformed = false;
    LoadLanguageResources();
    ActiveLanguage = Language;
    ApplyApplicationLanguage(Language);
    RuntimeLanguageFilter Filter;
    Application.installEventFilter(&Filter);
    EnsureThemeConfiguration();
    ApplyConfiguredAppearance(nullptr);

    QElapsedTimer TotalTime;
    TotalTime.start();
    QJsonObject Result{{"language", Language}, {"fixture_constructor_ms", 500}};
    {
        const IntegrationPremiumSession Premium;
        AegisNTWindow Window;
        Window.resize(1200, 800);
        Window.show();
        IntegrationCheck(Window.winId() != 0, "production main window has a native handle");
        Result["window_creation_ms"] = static_cast<qint64>(TotalTime.elapsed());

        IntegrationCheck(IntegrationPumpUntil([&] { return RuntimeModulesScanning() && Creates() == 1; }),
                         "production startup begins slow module work asynchronously");
        IntegrationCheck(DllModules.empty(), "incomplete scan is not published to pages");
        ModuleEntry Placeholder;
        IntegrationCheck(!IntegrationAttemptModuleRun(Placeholder) && !ModuleRunning.load(),
                         "execution during startup scan is rejected without setting the running state");
        int Heartbeats = 0;
        qint64 MaximumHeartbeatGap = 0;
        QElapsedTimer ScanTime;
        ScanTime.start();
        qint64 LastHeartbeat = ScanTime.elapsed();
        QTimer Heartbeat;
        Heartbeat.setInterval(10);
        QObject::connect(&Heartbeat, &QTimer::timeout, &Window, [&] {
            const qint64 Now = ScanTime.elapsed();
            if (RuntimeModulesScanning()) {
                ++Heartbeats;
                MaximumHeartbeatGap = std::max(MaximumHeartbeatGap, Now - LastHeartbeat);
            }
            LastHeartbeat = Now;
        });
        Heartbeat.start();

        auto *Navigation = Window.findChild<NavigationPanel *>();
        IntegrationCheck(Navigation && Navigation->widget("12"), "module manager navigation is present");
        Navigation->widget("12")->click();
        auto *Manager = Window.findChild<AegisNT::PageBase *>();
        IntegrationCheck(Manager != nullptr, "navigation created the actual module manager page");
        IntegrationCheck(!Manager->isEnabled(), "module manager waits for startup scan");
        auto *ManagerTable = Manager->findChild<QTableWidget *>();
        IntegrationCheck(ManagerTable && ManagerTable->rowCount() == 0, "loading module table has no partial rows");
        auto *ModuleRun = IntegrationCreateModuleRunPage();
        IntegrationCheck(!ModuleRun->isEnabled(), "module run page joins ongoing scan");

        int ReadyNotifications = 0;
        RequestRuntimeModuleScan(&Window, [&] { ++ReadyNotifications; });
        IntegrationCheck(IntegrationPumpUntil([&] { return ModulesScanned && !RuntimeModulesScanning(); }),
                         "startup scan completes and publishes its result");
        Heartbeat.stop();
        std::cerr << "startup responsiveness: " << Heartbeats << " heartbeats, max gap " << MaximumHeartbeatGap << " ms\n";
        IntegrationCheck(Heartbeats >= 5 && MaximumHeartbeatGap < 400,
                         "main GUI remains responsive during the 500 ms module constructor");
        IntegrationCheck(Creates() == 1 && Destroys() == 0 && Live() == 1,
                         "autoload keeps the single probed module instance");
        IntegrationCheck(CreatorThread() != GetCurrentThreadId(), "plugin constructor runs outside GUI thread");
        IntegrationCheck(ReadyNotifications == 1, "overlapping requests share one scan completion");
        IntegrationCheck(DllModules.size() == 1 && DriverModules.empty(), "only the synthetic fixture is published");
        IntegrationCheck(Manager->isEnabled() && ManagerTable->rowCount() == 1,
                         "module manager receives and renders startup result");
        IntegrationCheck(ManagerTable->item(0, 0)->text() == "Startup Slow Fixture",
                         "module manager row retains module identity");
        IntegrationCheck(ModuleRun->isEnabled(), "module run page becomes ready after publication");
        bool FixtureListed = false;
        for (auto *Combo : ModuleRun->findChildren<ComboBox *>()) {
            for (int Index = 0; Index < Combo->count(); ++Index)
                FixtureListed |= Combo->itemData(Index).toString() == FixturePath;
        }
        IntegrationCheck(FixtureListed, "module run selector is populated by async completion");
        delete ModuleRun;
        Result["scan_completion_ms"] = static_cast<qint64>(ScanTime.elapsed());
        Result["startup_completion_ms"] = static_cast<qint64>(TotalTime.elapsed());
        Result["heartbeats_during_scan"] = Heartbeats;
        Result["maximum_heartbeat_gap_ms"] = MaximumHeartbeatGap;

        // 中文源文本与渲染不一致的问题曾在每个样例上可见一个事件轮次。
        // 在处理哪怕一个排队中的语言刷新之前，
        // 先断言真实生产卡片的文本。
        ApplyApplicationLanguage("zh_CN");
        auto *Dashboard = new PerformanceDashboardCard(Fluent::IconType::INFO,
            "CPU", "Real-time processor utilization.", &Window);
        Dashboard->UpdateDashboard(23, "23%", "4 logical processor(s)",
            "Architecture: x86_64", "CPU name unavailable");
        IntegrationCheck(IntegrationHasLabel(Dashboard, QString::fromUtf8("4 个逻辑处理器")) &&
            IntegrationHasLabel(Dashboard, QString::fromUtf8("架构：x86_64")) &&
            IntegrationHasLabel(Dashboard, QString::fromUtf8("CPU 名称不可用")),
            "performance details are Chinese immediately before event processing");
        IntegrationCheck(!IntegrationHasLabel(Dashboard, "4 logical processor(s)"),
            "Chinese performance sample never exposes an English intermediate label");
        Dashboard->UpdateDashboard(23, "23%", "5 logical processor(s)",
            "Architecture: x86_64", "CPU name unavailable");
        IntegrationCheck(IntegrationHasLabel(Dashboard, QString::fromUtf8("5 个逻辑处理器")),
            "changed performance sample is translated before it is assigned");
        Dashboard->show();
        QElapsedTimer SettleLayout;
        SettleLayout.start();
        IntegrationPumpUntil([&] { return SettleLayout.elapsed() >= 60; });
        LayoutRequestCounter DashboardLayouts;
        Dashboard->installEventFilter(&DashboardLayouts);
        Dashboard->UpdateDashboard(23, "23%", "5 logical processor(s)",
            "Architecture: x86_64", "CPU name unavailable");
        QCoreApplication::processEvents();
        IntegrationCheck(DashboardLayouts.Requests == 0,
            "unchanged localized performance values do not request another layout");
        ApplyApplicationLanguage("en_US");
        IntegrationCheck(IntegrationHasLabel(Dashboard, "5 logical processor(s)"),
            "performance language switch restores the latest English source");
        ApplyApplicationLanguage("zh_CN");
        IntegrationCheck(IntegrationHasLabel(Dashboard, QString::fromUtf8("5 个逻辑处理器")),
            "performance language roundtrip restores latest Chinese text immediately");
        delete Dashboard;
        ApplyApplicationLanguage(Language);
        Result["performance_text_localized_before_assignment"] = true;

        int RescanNotifications = 0;
        RequestRuntimeModuleScan(&Window, [&] { ++RescanNotifications; }, true);
        auto *TransientPage = IntegrationCreateModuleRunPage();
        IntegrationCheck(RuntimeModulesScanning() && !TransientPage->isEnabled(),
                         "rescan gates pages while old instances are replaced");
        delete TransientPage;
        IntegrationCheck(IntegrationPumpUntil([&] { return !RuntimeModulesScanning(); }),
                         "rescan safely completes after a subscribed page is deleted");
        IntegrationCheck(RescanNotifications == 1 && Creates() == 2 && Destroys() == 1 && Live() == 1,
                         "rescan replaces one instance without leaking or duplicate probing");

        QTcpServer ChatServer;
        IntegrationCheck(ChatServer.listen(QHostAddress::LocalHost, AegisNT::ServerEndpoints::ChatPort()),
                         "chat integration listens on the compiled test port");
        const QJsonObject PreviousConfiguration = Configuration;
        Configuration["Chat"] = QJsonObject{{"ServerIP", "127.0.0.2"},
            {"ServerPort", "1"}, {"AutoReconnect", false}};
        Account = {.IsLoggedIn = true, .UserName = "chat-admin", .Title = QStringLiteral("管理员"),
                   .UserType = 1, .Premium = true, .Token = "integration-only"};
        AegisNT::NotifyAccountSessionChanged();
        auto *MainStack = Window.findChild<StackedWidget *>();
        IntegrationCheck(MainStack && Navigation->widget("14"), "main Chat navigation and page stack are available");
        Navigation->widget("15")->click();
        auto *Settings = Window.findChild<QWidget *>("SettingsContent");
        auto *ChatKeyEdit = Settings->findChild<QKeySequenceEdit *>("ChatWindowHotkeyEdit");
        auto *ChatKeyApply = Settings->findChild<QPushButton *>("ChatWindowHotkeyApply");
        auto *ChatKeyEnabled = Settings->findChild<SwitchButton *>("ChatWindowHotkeyEnabled");
        auto *MainKeyEdit = Settings->findChild<QKeySequenceEdit *>("MainWindowHotkeyEdit");
        auto *MainKeyApply = Settings->findChild<QPushButton *>("MainWindowHotkeyApply");
        auto *MainKeyEnabled = Settings->findChild<SwitchButton *>("MainWindowHotkeyEnabled");
        IntegrationCheck(ChatKeyEdit && ChatKeyApply && ChatKeyEnabled && MainKeyEdit && MainKeyApply && MainKeyEnabled,
                         "settings exposes independent Chat and main window hotkey controls");
        IntegrationCheck(IntegrationHasLabel(Settings, TranslateText("Chat window hotkey")) &&
                         IntegrationHasLabel(Settings, TranslateText("Enable Chat hotkey")),
                         "Chat hotkey settings use the active interface language");
        IntegrationCheck(ChatKeyEdit->maximumSequenceLength() == 1 && !ChatKeyEnabled->isChecked(),
                         "Chat shortcut starts unbound and accepts one combination");
        MainKeyEdit->setKeySequence(QKeySequence("Ctrl+Alt+Shift+F22"));
        MainKeyApply->click();
        MainKeyEnabled->setChecked(true);
        ChatKeyEdit->setKeySequence(QKeySequence("Ctrl+Alt+Shift+F23"));
        ChatKeyApply->click();
        IntegrationCheck(ChatKeyEnabled->isChecked() && !IntegrationHotkeyIsFree(VK_F23) && !IntegrationHotkeyIsFree(VK_F22),
                         "applying settings registers both distinct native global hotkeys immediately");
        QFile HotkeyConfig(ConfigurationPath());
        IntegrationCheck(HotkeyConfig.open(QIODevice::ReadOnly), "saved hotkey configuration is readable");
        const auto SavedApplication = QJsonDocument::fromJson(HotkeyConfig.readAll()).object().value("Application").toObject();
        HotkeyConfig.close();
        IntegrationCheck(SavedApplication.value("HotkeyChat").toString() == "Ctrl+Alt+Shift+F23",
                         "Chat binding is persisted in the application configuration");
        Window.showMinimized();
        IntegrationPressWindowHotkey(VK_F23);
        IntegrationCheck(IntegrationPumpUntil([&] {
            const auto *Opened = AegisNT::Chat::ChatWindow::FindForOwner(&Window);
            return Opened && Opened->isVisible() && !Opened->isMinimized();
        }) && Window.isMinimized(), "global shortcut creates Chat while leaving the main window minimized");
        Window.showNormal();
        const int PreviousPage = MainStack->currentIndex();
        Navigation->widget("14")->click();
        auto *Chat = AegisNT::Chat::ChatWindow::FindForOwner(&Window);
        IntegrationCheck(Chat && Chat->isWindow() && Chat->isVisible(), "sidebar Chat opens the production independent window");
        IntegrationCheck(MainStack->currentIndex() == PreviousPage, "opening Chat preserves the current main page");
        IntegrationCheck(IntegrationPumpUntil([&] { return ChatServer.hasPendingConnections() && Chat->Model().IsConnected() && Chat->RendererReady(); }),
                         "production launcher ignores legacy JSON endpoints, connects and initializes DX11");
        auto *ChatPeer = ChatServer.nextPendingConnection();
        IntegrationCheck(Chat->Model().LocalUser().DisplayName() == QStringLiteral("[管理员]chat-admin"),
                         "production launcher retains the account title");
        Navigation->widget("14")->click();
        const auto ChatWindows = QApplication::topLevelWidgets();
        IntegrationCheck(std::count_if(ChatWindows.begin(), ChatWindows.end(), [](QWidget *Widget) {
                             return Widget->objectName() == "AegisChatWindow";
                         }) == 1 && AegisNT::Chat::ChatWindow::FindForOwner(&Window) == Chat && !ChatServer.hasPendingConnections(),
                         "repeated sidebar clicks reuse one window and socket");
        IntegrationPressWindowHotkey(VK_F23);
        IntegrationCheck(IntegrationPumpUntil([&] { return Chat->isVisible() && !Chat->isMinimized(); }) &&
                         AegisNT::Chat::ChatWindow::FindForOwner(&Window) == Chat && !ChatServer.hasPendingConnections(),
                         "repeated global Chat shortcut activates the same window and socket");
        IntegrationPressWindowHotkey(VK_F22);
        IntegrationCheck(IntegrationPumpUntil([&] { return !Window.isVisible(); }) && Chat->isVisible(),
                         "main global shortcut hides only the main window with Chat shortcut enabled");
        IntegrationPressWindowHotkey(VK_F22);
        IntegrationCheck(IntegrationPumpUntil([&] { return Window.isVisible() && !Window.isMinimized(); }),
                         "main global shortcut restores its window independently");
        const HWND MainHandle = reinterpret_cast<HWND>(Window.winId());
        const HWND ChatHandle = reinterpret_cast<HWND>(Chat->winId());
        IntegrationCheck(!Chat->parentWidget() && !Chat->windowHandle()->transientParent() && !GetWindow(ChatHandle, GW_OWNER),
                         "production Chat is detached from Qt and native main window ownership");
        auto *MainMinimize = Window.findChild<QAbstractButton *>("TitleBarMinimize");
        IntegrationCheck(MainMinimize != nullptr, "production main minimize button is available");
        MainMinimize->click();
        IntegrationCheck(IntegrationPumpUntil([&] { return IsIconic(MainHandle); }) &&
                         !IsIconic(ChatHandle) && IsWindowVisible(ChatHandle),
                         "main title-bar minimize keeps production Chat visible and restored");
        Window.showNormal();
        IntegrationCheck(IntegrationPumpUntil([&] { return !IsIconic(MainHandle); }), "production main restores independently");
        Chat->showMinimized();
        IntegrationCheck(IntegrationPumpUntil([&] { return IsIconic(ChatHandle); }) &&
                         !IsIconic(MainHandle) && IsWindowVisible(MainHandle),
                         "minimizing production Chat leaves the main window restored");
        Window.showMinimized();
        IntegrationCheck(IntegrationPumpUntil([&] { return IsIconic(MainHandle); }), "production main minimizes while Chat is minimized");
        IntegrationPressWindowHotkey(VK_F23);
        IntegrationCheck(IntegrationPumpUntil([&] { return !IsIconic(ChatHandle) && IsWindowVisible(ChatHandle); }) && IsIconic(MainHandle),
                         "restoring production Chat leaves the main window minimized");
        Window.showNormal();
        Window.hide();
        IntegrationCheck(!IsIconic(ChatHandle) && IsWindowVisible(ChatHandle), "hiding production main leaves Chat visible");
        Window.show();
        Result["chat_independent_minimize_restore"] = true;
        const auto SendChatFixture = [ChatPeer](ChatPacketType Type, const auto &Payload) {
            const ChatPacketHeader Header{static_cast<quint32>(Type), sizeof(Payload)};
            QByteArray Frame(reinterpret_cast<const char *>(&Header), sizeof(Header));
            Frame.append(reinterpret_cast<const char *>(&Payload), sizeof(Payload));
            ChatPeer->write(Frame);
            ChatPeer->flush();
        };
        Msg ChatMessage{};
        ChatMessage.FromType = 1;
        strcpy_s(ChatMessage.From, "[Developer]Lin");
        strcpy_s(ChatMessage.To, "0");
        strcpy_s(ChatMessage.Content, "Square chat window integration message.");
        SendChatFixture(ChatPacketType::Message, ChatMessage);
        IntegrationCheck(IntegrationPumpUntil([&] { return Chat->Model().Current().Messages.size() == 1; }) &&
                         Chat->Model().Current().Messages.front().Sender.Title == "Developer",
                         "production window receives messages with sender titles");
        const QString ChatRenderPath = QFileInfo(OutputPath).absolutePath() + "/chat-production-" + Language + ".png";
        IntegrationCheck(Chat->CaptureFrame().save(ChatRenderPath), "production theme and translations render to a current-frame image");
        Account.Title = QStringLiteral("维护者");
        AegisNT::NotifyAccountSessionChanged();
        IntegrationCheck(Chat->Model().LocalUser().Title == QStringLiteral("维护者") && Chat->Model().IsConnected(),
                         "account title changes update the open Chat session");
        ClientInfo ChatTitleUpdate{};
        strcpy_s(ChatTitleUpdate.ClientName, "chat-admin");
        strcpy_s(ChatTitleUpdate.Title, "Owner");
        SendChatFixture(ChatPacketType::ClientInfo, ChatTitleUpdate);
        IntegrationCheck(IntegrationPumpUntil([&] { return Account.Title == "Owner"; }),
                         "server title updates propagate back to the production account");
        Chat->close();
        IntegrationCheck(!Chat->isVisible() && Chat->Model().IsConnected(), "closing production Chat preserves its connection");
        Navigation->widget("14")->click();
        IntegrationCheck(Chat->isVisible() && Chat->Model().Current().Messages.size() == 1,
                         "production Chat reopens with its messages");
        auto *ChatEditor = Chat->findChild<QPlainTextEdit *>("ChatMessageInput");
        IntegrationCheck(ChatEditor != nullptr, "production input editor is present");
        IntegrationCheck(ChatEditor->styleSheet().contains("border-radius: 0px") &&
                         !ChatEditor->property("FluentScrollBarVertical").toBool(),
                         "global Fluent styling preserves the native composer style");
        SetWindowPos(reinterpret_cast<HWND>(Chat->winId()), HWND_TOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        const QPoint ChatOrigin = Chat->mapToGlobal(QPoint(0, 0));
        const auto GrabChat = [&] {
            WorkspaceFrame();
            return Chat->screen()->grabWindow(0, ChatOrigin.x(), ChatOrigin.y(), Chat->width(), Chat->height()).toImage();
        };
        ChatEditor->setPlainText(" ");
        const auto BlankChat = GrabChat();
        ChatEditor->setPlainText("old account draft");
        const auto ChatScreen = GrabChat();
        const qreal ChatRatio = qreal(ChatScreen.width()) / Chat->width();
        const QRect EditorArea(ChatEditor->viewport()->mapTo(Chat, QPoint()), ChatEditor->viewport()->size());
        int ChatTextPixels = 0;
        if (BlankChat.size() == ChatScreen.size())
            for (int Y = qRound(EditorArea.top() * ChatRatio); Y < qRound(EditorArea.bottom() * ChatRatio); ++Y)
                for (int X = qRound(EditorArea.left() * ChatRatio); X < qRound(EditorArea.right() * ChatRatio); ++X)
                    if (std::abs(qGray(BlankChat.pixel(X,Y)) - qGray(ChatScreen.pixel(X,Y))) > 48) ++ChatTextPixels;
        ChatScreen.save(QFileInfo(OutputPath).absolutePath() + "/chat-native-production-" + Language + ".png");
        SetWindowPos(reinterpret_cast<HWND>(Chat->winId()), HWND_NOTOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        IntegrationCheck(!ChatScreen.isNull() && ChatTextPixels > 100,
                         "typed text is visible in the production hardware DX11 window");
        const auto PreviousChatShortcut = ConfigurationValue("Application", "HotkeyChat", "");
        ChatKeyEdit->setKeySequence(MainKeyEdit->keySequence());
        ChatKeyApply->click();
        IntegrationCheck(ConfigurationValue("Application", "HotkeyChat", "") == PreviousChatShortcut &&
                         !IntegrationHotkeyIsFree(VK_F22) && !IntegrationHotkeyIsFree(VK_F23),
                         "duplicate Chat binding preserves the saved shortcut and both working hotkeys");
        ChatKeyEdit->setKeySequence(QKeySequence("F23"));
        ChatKeyApply->click();
        IntegrationCheck(ConfigurationValue("Application", "HotkeyChat", "") == PreviousChatShortcut &&
                         !IntegrationHotkeyIsFree(VK_F23),
                         "Chat rejects an unmodified key without losing its saved working shortcut");
        std::atomic_bool HotkeyReserved{false}, HotkeyReady{false}, ReleaseHotkey{false};
        std::thread HotkeyBlocker([&] {
            HotkeyReserved = RegisterHotKey(nullptr, 0xA181, MOD_CONTROL | MOD_ALT | MOD_SHIFT | MOD_NOREPEAT, VK_F24);
            HotkeyReady = true;
            while (!ReleaseHotkey.load()) Sleep(1);
            if (HotkeyReserved.load()) UnregisterHotKey(nullptr, 0xA181);
        });
        IntegrationPumpUntil([&] { return HotkeyReady.load(); });
        ChatKeyEdit->setKeySequence(QKeySequence("Ctrl+Alt+Shift+F24"));
        ChatKeyApply->click();
        const bool PreviousShortcutPreserved =
            ConfigurationValue("Application", "HotkeyChat", "") == PreviousChatShortcut &&
            !IntegrationHotkeyIsFree(VK_F23);
        ReleaseHotkey = true;
        HotkeyBlocker.join();
        IntegrationCheck(HotkeyReserved.load() && PreviousShortcutPreserved,
                         "native registration conflict restores the previous Chat binding and configuration");
        ChatKeyApply->click();
        IntegrationCheck(IntegrationHotkeyIsFree(VK_F23) && !IntegrationHotkeyIsFree(VK_F24),
                         "rebinding Chat releases the old combination and registers the new one");
        Chat->close();
        Window.hide();
        IntegrationPressWindowHotkey(VK_F24);
        IntegrationCheck(IntegrationPumpUntil([&] { return Chat->isVisible(); }) && !Window.isVisible() &&
                         AegisNT::Chat::ChatWindow::FindForOwner(&Window) == Chat,
                         "new Chat shortcut reopens hidden Chat while the main window stays hidden");
        ChatKeyEnabled->setChecked(false);
        IntegrationCheck(IntegrationHotkeyIsFree(VK_F24) && !ConfigurationValue("Application", "HotkeyChatEnabled", true).toBool(),
                         "disabling Chat hotkey releases its native binding and saves the switch");
        Chat->close();
        IntegrationPressWindowHotkey(VK_F24);
        QElapsedTimer DisabledKeyWait;
        DisabledKeyWait.start();
        IntegrationPumpUntil([&] { return DisabledKeyWait.elapsed() >= 100; });
        IntegrationCheck(!Chat->isVisible(), "disabled Chat shortcut does not reopen the window");
        ChatKeyEnabled->setChecked(true);
        IntegrationPressWindowHotkey(VK_F24);
        IntegrationCheck(IntegrationPumpUntil([&] { return Chat->isVisible(); }) && !Window.isVisible(),
                         "enabling Chat shortcut immediately restores its independent action");
        Account = {};
        AegisNT::NotifyAccountSessionChanged();
        IntegrationCheck(!Chat->isVisible() && !Chat->Model().IsConnected() &&
                         Chat->Model().Current().Messages.isEmpty() && ChatEditor->toPlainText().isEmpty() && !ChatEditor->isEnabled(),
                         "account logout hides Chat and clears messages, draft and socket");
        IntegrationPressWindowHotkey(VK_F24);
        DisabledKeyWait.restart();
        IntegrationPumpUntil([&] { return DisabledKeyWait.elapsed() >= 100; });
        IntegrationCheck(!Chat->isVisible() && !Chat->Model().IsConnected(), "global Chat shortcut cannot bypass sign-in after logout");
        ChatKeyEdit->clear();
        ChatKeyApply->click();
        IntegrationCheck(IntegrationHotkeyIsFree(VK_F24) && ConfigurationValue("Application", "HotkeyChat", "missing").toString().isEmpty(),
                         "clearing the Chat shortcut releases its binding and saves an empty sequence");
        Configuration = PreviousConfiguration;
        Result["chat_dx11_navigation_titles_logout"] = true;
        Result["chat_hotkey_settings_global_dispatch"] = true;
        Result["chat_hotkey_conflict_rebind_disable"] = true;
        Result["chat_frame"] = ChatRenderPath;
        Result["chat_renderer"] = Chat->RendererName();

        RequestRuntimeModuleScan(&Window, {}, true);
        IntegrationCheck(IntegrationPumpUntil([&] { return Creates() == 3; }), "shutdown begins during an active constructor");
        Window.hide();
        CleanupRuntimeOnExit();
        IntegrationCheck(!RuntimeModulesScanning() && Live() == 0,
                         "unified shutdown joins active scan and destroys its published results");
        IntegrationCheck(Live() == 0 && Creates() == Destroys(), "shutdown destroys every fixture instance");
        Result["fixture_creations"] = Creates();
        Result["fixture_destructions"] = Destroys();
    }
    IntegrationCheck(IntegrationHotkeyIsFree(VK_F22) && IntegrationHotkeyIsFree(VK_F24),
                     "destroying the main window releases both global shortcuts");
    // 关闭在每次应用生命周期内被刻意设计为单向操作。
    // 协作式执行/守护场景在下方单独的子进程中运行。
    const int DestroyedAtCleanup = Destroys();
    CleanupRuntimeOnExit();
    IntegrationCheck(Destroys() == DestroyedAtCleanup, "repeated shutdown remains idempotent");
    Result["fixture_creations"] = Creates();
    Result["fixture_destructions"] = Destroys();
    QCoreApplication::processEvents();
    IntegrationCheck(DriverModules.empty() && !Account.IsLoggedIn, "test leaves no drivers or authenticated session");
    FreeLibrary(FixtureLibrary);
    Result["passed"] = true;
    Result["total_ms"] = static_cast<qint64>(TotalTime.elapsed());
    QFile Output(OutputPath);
    IntegrationCheck(Output.open(QIODevice::WriteOnly | QIODevice::Truncate), "result report can be written");
    Result["checks"] = IntegrationChecks;
    Output.write(QJsonDocument(Result).toJson(QJsonDocument::Indented));
    std::cout << "PASS: " << IntegrationChecks << " production GUI startup checks\n";
    return 0;
}
