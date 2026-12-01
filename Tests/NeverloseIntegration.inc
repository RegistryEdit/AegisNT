// Compiled into the production-window integration harness.
void IntegrationCheckNeverlose(const QString &OutputDirectory) {
    const auto PreviousClipboard = QGuiApplication::clipboard()->text();
    WorkspaceFixture();
    ApplyApplicationLanguage("en_US");
    WorkspaceWindows Windows(false);
    IntegrationCheck(Windows.ShowImGui(true), "NEVERLOSE workspace initialized");
    auto *View = Windows.ImGuiWindow();
    IntegrationCheck(IntegrationPumpUntil([&] { return !View->CurrentFrame().isNull(); }), "first DirectX frame rendered");
    const auto Save = [&](const QString &Name) {
        std::cerr << "checkpoint: " << Name.toStdString() << std::endl;
        WorkspaceFrame();
        IntegrationCheck(View->CurrentFrame().save(OutputDirectory + "/" + Name + ".png"), "screenshot saved");
    };
    const auto Input = [&](const QString &Label, const QString &Text) {
        WorkspaceClick(View, WorkspaceControl(Label));
        WorkspaceKey(View, Qt::Key_A, Qt::ControlModifier);
        QKeyEvent Release(QEvent::KeyRelease, Qt::Key_Control, Qt::NoModifier);
        QCoreApplication::sendEvent(View, &Release);
        WorkspaceText(View, Text);
    };
    const auto Dialog = [&]() -> QDialog * {
        for (auto *Widget : QApplication::topLevelWidgets())
            if (auto *D = qobject_cast<QDialog *>(Widget); D && D->isVisible() && AegisNT::NlQtBridge::Owner(D) == View->PageBridge()) return D;
        return nullptr;
    };
    // Script the nested event loop used by the same production input/file dialogs.
    const auto RunModal = [&](std::function<void()> Trigger, std::function<void()> Script) {
        bool Done = false; QString Failure;
        QTimer Timer; Timer.setSingleShot(true);
        QObject::connect(&Timer, &QTimer::timeout, &Timer, [&] {
            try { Script(); } catch (const std::exception &E) {
                Failure = E.what();
                if (auto *D = Dialog()) D->reject();
            }
            Done = true;
        });
        Timer.start(700);
        Trigger();
        IntegrationCheck(IntegrationPumpUntil([&] { return Done; }) && Failure.isEmpty(), "modal script completed");
    };
    Save("neverlose-startup-login");
    IntegrationCheck(View->IsLoginRequired(), "startup uses the ImGui login card");
    IntegrationCheck(!WorkspaceItems.contains("##License key (optional)") &&
                     !WorkspaceItems.contains("##License key"),
                     "startup sign-in contains no membership redemption field");
    WorkspaceClick(View, WorkspaceControl("Skip"));
    IntegrationCheck(!View->IsLoginRequired(), "skip leaves the startup card for the workspace");
    Save("neverlose-overview");
    IntegrationCheckWindowShape(View, OutputDirectory);
    IntegrationCheckOverviewTelemetry();
    IntegrationCheckOverviewRendering(View, OutputDirectory);
    const auto SaveButtonRect = WorkspaceItems.value("##save");
    const auto GeneralTabRect = WorkspaceItems.value("General");
    IntegrationCheck(!SaveButtonRect.isEmpty() && !GeneralTabRect.isEmpty() &&
                     std::abs(SaveButtonRect.center().y() - GeneralTabRect.center().y()) < 1 &&
                     SaveButtonRect.right() < GeneralTabRect.left(),
                     "Save and General use the same toolbar baseline without overlap");
    View->RequestPage(23); WorkspaceFrame();
    IntegrationCheck(WorkspaceItems.contains("##Username") && WorkspaceItems.contains("##Password"), "account card exposes login fields");
    IntegrationCheck(!WorkspaceItems.contains("##License key (optional)") &&
                     !WorkspaceItems.contains("##License key"),
                     "guest Account requests credentials before offering license redemption");
    Save("neverlose-login");
    WorkspaceClick(View, WorkspaceControl("##register-tab"));
    IntegrationCheck(WorkspaceItems.contains("##Confirm Password"), "registration segment exposes confirmation field");
    Save("neverlose-register");
    WorkspaceClick(View, WorkspaceControl("##login-tab"));
    const auto CheckRestrictedWorkspace = [&](bool SignedIn) {
        Account = {};
        if (SignedIn)
            Account = {.IsLoggedIn = true, .UserName = "basic-fixture",
                       .Premium = false, .Token = "integration-only"};
        AegisNT::NotifyAccountSessionChanged();
        const int PreviousPage = View->Page();
        const auto PreviousRenderer = ConfigurationValue("Application", "InterfaceRenderer", "ImGui");
        const auto PreviousVisual = ConfigurationSection("Visual");
        View->RequestPage(AegisNT::KVisualPageIndex); WorkspaceFrame();
        IntegrationCheck(!AegisNT::HasPremiumAccess() && View->Page() == PreviousPage &&
                         !WorkspaceItems.contains("workspace-accent"),
                         SignedIn ? "ordinary accounts cannot enter Visual" : "guests cannot enter Visual");
        IntegrationCheck(!Windows.ShowQt() && Windows.ImGuiWindow() == View &&
                         ConfigurationValue("Application", "InterfaceRenderer", "ImGui") == PreviousRenderer &&
                         ConfigurationSection("Visual") == PreviousVisual,
                         SignedIn ? "ordinary Qt requests preserve ImGui and saved preferences" :
                                    "guest Qt requests preserve ImGui and saved preferences");
    };
    CheckRestrictedWorkspace(false);
    CheckRestrictedWorkspace(true);
    Account = {};
    AegisNT::NotifyAccountSessionChanged();
    // The remaining layout interactions require an authenticated Premium
    // fixture. Account/Chat network flows are exercised by their own harness.
    const IntegrationPremiumSession Premium;
    IntegrationCheck(AegisNT::HasPremiumAccess(), "valid Premium fixture enables Visual and Qt interactions");
    SetConfigurationValueTransient("Visual", "WorkspaceAppearance", QJsonObject{{"Motion", true}, {"Duration", 400}});
    View->RequestPage(15); WorkspaceFrame();
    const auto RendererRect = WorkspaceItems.value("renderer");
    const qreal PageScale = View->CurrentFrame().width() / qreal(View->width());
    const QRect RendererCrop(qRound(RendererRect.x() * PageScale), qRound(RendererRect.y() * PageScale),
                             qRound(RendererRect.width() * PageScale), qRound(RendererRect.height() * PageScale));
    const auto DuringPage = View->CurrentFrame().copy(RendererCrop);
    QElapsedTimer PageTimer; PageTimer.start();
    IntegrationPumpUntil([&] { return PageTimer.elapsed() >= 650; });
    IntegrationCheck(DuringPage != View->CurrentFrame().copy(RendererCrop), "page content fades through an intermediate rendered state");
    IntegrationCheck(WorkspaceItems.contains("renderer"), "native interface selector exists");
    SetConfigurationValueTransient("Visual", "WorkspaceAppearance", QJsonObject{{"Motion", true}, {"Duration", 400}}); WorkspaceFrame();
    const float ExpandedY = WorkspaceItems.value("##hotkey").top();
    WorkspaceClick(View, WorkspaceControl("##card-Interface"));
    const float FoldingY = WorkspaceItems.value("##hotkey").top();
    IntegrationCheck(!WorkspaceItems.contains("renderer"), "folded card removes hidden controls from hit testing");
    Save("neverlose-fold-transition");
    QElapsedTimer FoldTimer; FoldTimer.start();
    IntegrationPumpUntil([&] { return FoldTimer.elapsed() >= 650; });
    WorkspaceFrame();
    const float FoldedY = WorkspaceItems.value("##hotkey").top();
    IntegrationCheck(ExpandedY > FoldingY && FoldingY > FoldedY,
                     "card folding moves the next card through an intermediate height before settling");
    Save("neverlose-folded");
    WorkspaceClick(View, WorkspaceControl("##card-Interface"));
    IntegrationCheck(WorkspaceItems.contains("renderer"), "unfolded card restores controls");
    IntegrationCheck(WorkspaceItems.contains("##MainWindowHotkeyEdit") &&
                     WorkspaceItems.contains("##ChatWindowHotkeyEdit") &&
                     WorkspaceItems.contains("##MainWindowHotkeyEnabled") &&
                     WorkspaceItems.contains("##ChatWindowHotkeyEnabled"),
                     "ImGui general settings expose both wake shortcuts independently of theme controls");
    Save("neverlose-settings");
    View->RequestPage(AegisNT::KVisualPageIndex); WorkspaceFrame();
    const bool Date = ConfigurationValue("Visual", "IslandAppearance", {}).toObject().value("ShowDate").toBool(true);
    WorkspaceClick(View, WorkspaceControl("ShowDate"));
    IntegrationCheck(ConfigurationValue("Visual", "IslandAppearance", {}).toObject().value("ShowDate").toBool() != Date,
                     "native switch updates the production configuration");
    Save("neverlose-visual");
    View->resize(QSize(1600, 1000)); WorkspaceFrame();
    WorkspaceClick(View, WorkspaceControl("workspace-accent"));
    WorkspaceClick(View, WorkspaceControl("Violet"));
    IntegrationCheck(ConfigurationValue("Visual", "WorkspaceAppearance", {}).toObject().value("Accent").toInt() == 1,
                     "Visual accent palette is persisted immediately");
    Save("redesign-visual-violet");
    WorkspaceClick(View, WorkspaceControl("workspace-accent"));
    WorkspaceClick(View, WorkspaceControl("Azure"));
    const auto OriginalSavePosition = WorkspaceItems.value("##save").left();
    WorkspaceClick(View, WorkspaceControl("##sidebar-width", .85f));
    WorkspaceFrame();
    IntegrationCheck(ConfigurationValue("Visual", "WorkspaceAppearance", {}).toObject().value("SidebarWidth").toInt(220) > 220 &&
                     WorkspaceItems.value("##save").left() > OriginalSavePosition,
                     "sidebar width moves the actual workspace boundary and toolbar");
    WorkspaceClick(View, WorkspaceControl("##table-headers"));
    WorkspaceClick(View, WorkspaceControl("##cell-tooltips"));
    WorkspaceClick(View, WorkspaceControl("##row-hover"));
    const auto ChangedAppearance = ConfigurationValue("Visual", "WorkspaceAppearance", {}).toObject();
    IntegrationCheck(!ChangedAppearance.value("TableHeaders").toBool(true) &&
                     !ChangedAppearance.value("CellTooltips").toBool(true) &&
                     !ChangedAppearance.value("RowHover").toBool(true),
                     "table headers, text tooltips and row hover can be configured independently");
    WorkspaceClick(View, WorkspaceControl("##table-headers"));
    WorkspaceClick(View, WorkspaceControl("##cell-tooltips"));
    WorkspaceClick(View, WorkspaceControl("##row-hover"));
    auto RestoredAppearance = ConfigurationValue("Visual", "WorkspaceAppearance", {}).toObject();
    RestoredAppearance.insert("SidebarWidth", 220);
    SetConfigurationValueTransient("Visual", "WorkspaceAppearance", RestoredAppearance);
    WorkspaceFrame();
    WorkspaceClick(View, WorkspaceControl("table-density"));
    WorkspaceClick(View, WorkspaceControl("Spacious"));
    IntegrationCheck(ConfigurationValue("Visual", "WorkspaceAppearance", {}).toObject().value("Density").toInt() == 2,
                     "Visual row-density choice persists to the shared configuration");
    const bool StripesBefore = ConfigurationValue("Visual", "WorkspaceAppearance", {}).toObject().value("Stripes").toBool(true);
    WorkspaceClick(View, WorkspaceControl("##table-stripes"));
    WorkspaceClick(View, WorkspaceControl("##ui-motion"));
    IntegrationCheck(ConfigurationValue("Visual", "WorkspaceAppearance", {}).toObject().value("Stripes").toBool() != StripesBefore &&
                     !ConfigurationValue("Visual", "WorkspaceAppearance", {}).toObject().value("Motion").toBool(true),
                     "Visual stripe and reduced-motion controls are connected");
    WorkspaceClick(View, WorkspaceControl("##ui-motion"));
    WorkspaceClick(View, WorkspaceControl("island-alignment")); WorkspaceClick(View, WorkspaceControl("Right"));
    WorkspaceClick(View, WorkspaceControl("History"));
    WorkspaceClick(View, WorkspaceControl("AlwaysExpanded"));
    IntegrationCheck(ConfigurationValue("Visual", "IslandAppearance", {}).toObject().value("Alignment").toInt() == 2 &&
                     ConfigurationValue("Visual", "IslandAppearance", {}).toObject().value("History").toBool() &&
                     ConfigurationValue("Visual", "IslandAppearance", {}).toObject().value("AlwaysExpanded").toBool(),
                     "Visual placement, history and keep-expanded choices reach the island options");
    Save("polish-visual-expanded");
    WorkspaceClick(View, WorkspaceControl("table-density")); WorkspaceClick(View, WorkspaceControl("Comfortable"));
    WorkspaceClick(View, WorkspaceControl("##table-stripes"));
    SetConfigurationValueTransient("Visual", "WorkspaceAppearance", QJsonObject{{"Motion", true}, {"Duration", 400}}); WorkspaceFrame();
    const auto ToggleRect = WorkspaceItems.value("##table-stripes");
    const qreal FrameScale = View->CurrentFrame().width() / qreal(View->width());
    const QRect Crop(qRound(ToggleRect.x()*FrameScale), qRound(ToggleRect.y()*FrameScale),
                     qRound(ToggleRect.width()*FrameScale), qRound(ToggleRect.height()*FrameScale));
    const auto BeforeToggle = View->CurrentFrame().copy(Crop);
    const auto TogglePoint = ToggleRect.center();
    const auto SendMouse = [&](QEvent::Type Type, Qt::MouseButton Button, Qt::MouseButtons Buttons) {
        QMouseEvent Event(Type, TogglePoint, QPointF(View->mapToGlobal(TogglePoint.toPoint())), Button, Buttons, Qt::NoModifier);
        QCoreApplication::sendEvent(View, &Event);
    };
    SendMouse(QEvent::MouseMove, Qt::NoButton, Qt::NoButton);
    SendMouse(QEvent::MouseButtonPress, Qt::LeftButton, Qt::LeftButton); WorkspaceFrame();
    SendMouse(QEvent::MouseButtonRelease, Qt::LeftButton, Qt::NoButton);
    QElapsedTimer Tween; Tween.start(); IntegrationPumpUntil([&] { return Tween.elapsed() >= 35; });
    const auto DuringToggle = View->CurrentFrame().copy(Crop);
    Save("polish-transition");
    IntegrationPumpUntil([&] { return Tween.elapsed() >= 650; });
    const auto AfterToggle = View->CurrentFrame().copy(Crop);
    IntegrationCheck(BeforeToggle != DuringToggle && DuringToggle != AfterToggle,
                     "switch transition produces distinct start, intermediate and settled frames");
    SetConfigurationValueTransient("Visual", "WorkspaceAppearance", QJsonObject{{"Density", 1}}); WorkspaceFrame();
    QJsonArray Routes;
    for (int Index = 0; Index < int(AegisNT::PageDefinitions().size()); ++Index) {
        // Keep authenticated Account/Chat requests out of this local layout
        // traversal; native Visual controls were exercised above.
        if (Index == 14 || Index == 23 || Index == AegisNT::KVisualPageIndex) continue;
        View->RequestPage(Index, Index == 0 || Index == 15);
        IntegrationCheck(IntegrationPumpUntil([&] { return View->Page() == Index && View->PageBridge()->PageWidget(Index); }),
                         "registered route creates its original controller");
        WorkspaceFrame();
        auto *Page = View->PageBridge()->PageWidget(Index);
        IntegrationCheck(Page->window()->testAttribute(Qt::WA_DontShowOnScreen), "controller does not create a visible native window");
        IntegrationCheck(!View->CurrentFrame().isNull(), "route renders through ImGui");
        Routes.append(QJsonObject{{"page", AegisNT::PageDefinitions()[Index].Title},
                                  {"controls", Page->findChildren<QWidget *>().size()},
                                  {"frameItems", WorkspaceItems.size()}});
        Save(QString("neverlose-page-%1").arg(Index, 2, 10, QChar('0')));
        if (Index == 15) {
            IntegrationCheck(WorkspaceItems.contains("##InterfaceRenderer") && WorkspaceItems.contains("##SettingsLanguage"), "both settings-column controls are visible");
            const auto Renderer = WorkspaceItems.value("##InterfaceRenderer");
            const auto Language = WorkspaceItems.value("##SettingsLanguage");
            IntegrationCheck(Renderer.right() < Language.left() && Language.right() < View->width() - 20,
                             "settings controls remain inside their cards and viewport");
            int HiddenThemeRows = 0;
            for (auto *Widget : Page->findChildren<QWidget *>()) {
                if (!Widget->property("QtThemeOnly").toBool()) continue;
                ++HiddenThemeRows;
                IntegrationCheck(Widget->isHidden(), "Qt-only theme rows are hidden by the ImGui settings controller");
            }
            IntegrationCheck(HiddenThemeRows > 10 && !WorkspaceItems.contains("##SettingsDarkMode"),
                             "the entire Qt theme section is excluded from ImGui, including preview and colors");
        }
        for (auto *TabBar : Page->findChildren<::TabBar *>()) {
            if (!TabBar->isVisibleTo(Page)) continue;
            const int Previous = TabBar->currentIndex();
            for (int T = 0; T < TabBar->count(); ++T) {
                auto *Tab = TabBar->tabItem(T);
                if (!Tab || Tab->isHidden() || !Tab->isEnabled()) continue;
                const auto Label = TabBar->tabText(T) + "###" + QString::number(T);
                WorkspaceClick(View, WorkspaceControl(Label));
                // The bridge dispatches Qt callbacks after the ImGui frame.
                // A fixed frame delay is not a completion barrier when a
                // controller is busy enumerating its initial data.
                const bool Selected = IntegrationPumpUntil([&] { return TabBar->currentIndex() == T; });
                if (!Selected) {
                    const auto Bounds = WorkspaceItems.value(Label);
                    std::cerr << "subtab failure: page=" << Index << " label=" << Label.toStdString()
                              << " expected=" << T << " actual=" << TabBar->currentIndex()
                              << " bounds=" << Bounds.x() << ',' << Bounds.y() << ','
                              << Bounds.width() << ',' << Bounds.height() << std::endl;
                    Save(QString("failed-subtab-%1-%2").arg(Index).arg(T));
                }
                IntegrationCheck(Selected, "page subtab is connected to its original controller");
            }
            if (Previous >= 0 && TabBar->tabItem(Previous)) {
                WorkspaceClick(View, WorkspaceControl(TabBar->tabText(Previous) + "###" + QString::number(Previous)));
                IntegrationCheck(IntegrationPumpUntil([&] { return TabBar->currentIndex() == Previous; }),
                                 "page subtab restoration completes before changing routes");
            }
        }
    }
    View->RequestPage(1); WorkspaceFrame();
    auto *Processes = View->PageBridge()->PageWidget(1)->findChild<QTableWidget *>("TaskProcesses");
    IntegrationCheck(Processes && IntegrationPumpUntil([&] {
        return Processes->rowCount() > 0 && Processes->item(0, 1) &&
               WorkspaceItems.contains("##TaskProcesses-cell-0-1");
    }), "process table populates the original model and renders its Name column");
    IntegrationCheck(Processes->horizontalHeader()->visualIndex(1) == 0 &&
                     !Processes->item(0, 1)->icon().isNull(),
                     "process names lead the table with application icons");
    WorkspaceClick(View, WorkspaceControl("##TaskProcesses-cell-0-1"));
    Save("redesign-process-table");
    WorkspaceClick(View, WorkspaceControl("##TaskProcesses-cell-0-1"), Qt::RightButton);
    Save("redesign-process-menu");
    WorkspaceClick(View, WorkspaceControl("Protect"));
    Save("redesign-process-submenu");
    WorkspaceKey(View, Qt::Key_Escape);
    WorkspaceKey(View, Qt::Key_Escape);
    IntegrationCheck(IntegrationPumpUntil([&] { return !WorkspaceItems.contains("Protect"); }),
                     "Escape dismisses the context menu and its hovered submenu");
    View->RequestPage(17); WorkspaceFrame();
    auto *Services = View->PageBridge()->PageWidget(17);
    for (auto *Edit : Services->findChildren<QLineEdit *>()) Edit->setObjectName("PolishServiceSearch");
    for (auto Size : {QSize(760, 520), QSize(1024, 768), QSize(1600, 1000)}) {
        View->resize(Size); WorkspaceFrame();
        const auto Search = WorkspaceItems.value("##PolishServiceSearch");
        const auto Refresh = WorkspaceItems.value("Refresh###action");
        IntegrationCheck(!Search.isEmpty() && !Refresh.isEmpty() &&
                         std::abs(Search.center().y() - Refresh.center().y()) <= 1 && Search.right() < Refresh.left(),
                         "service search and refresh remain aligned without overlap at each viewport size");
        Save(QString("polish-services-%1").arg(Size.width()));
    }
    View->RequestPage(19); WorkspaceFrame();
    auto *Snapshots = View->PageBridge()->PageWidget(19);
    auto *Slots = Snapshots->findChild<TabBar *>("SnapshotSlots");
    auto *Categories = Snapshots->findChild<TabBar *>("SnapshotCategories");
    auto *SnapshotPages = Snapshots->findChild<QStackedWidget *>("SnapshotResults");
    IntegrationCheck(Slots && Categories && SnapshotPages && Slots->count() == 2 && Categories->count() == 4,
                     "snapshot selection and categories are compact tabs above one result area");
    WorkspaceClick(View, WorkspaceControl("Snapshot B###1"));
    const bool SnapshotBSelected = IntegrationPumpUntil([&] { return Slots->currentIndex() == 1; });
    if (!SnapshotBSelected) {
        const auto Bounds = WorkspaceItems.value("Snapshot B###1");
        std::cerr << "snapshot B click failure: selected=" << Slots->currentIndex()
                  << " enabled=" << Slots->tabItem(1)->isEnabled()
                  << " bounds=" << Bounds.x() << ',' << Bounds.y() << ',' << Bounds.width() << ',' << Bounds.height()
                  << " window=" << View->width() << ',' << View->height() << std::endl;
        Save("failed-snapshot-selection");
    }
    IntegrationCheck(SnapshotBSelected, "snapshot B tab controls the selected export slot");
    WorkspaceClick(View, WorkspaceControl("Snapshot A###0"));
    IntegrationCheck(IntegrationPumpUntil([&] { return Slots->currentIndex() == 0; }), "snapshot A tab restores the selected slot");
    for (int I = 0; I < Categories->count(); ++I) {
        WorkspaceClick(View, WorkspaceControl(Categories->tabText(I) + "###" + QString::number(I)));
        IntegrationCheck(IntegrationPumpUntil([&] { return SnapshotPages->currentIndex() == I; }), "snapshot category tabs select the original result model");
    }
    WorkspaceClick(View, WorkspaceControl("Processes###0"));
    for (auto Size : {QSize(760, 520), QSize(1024, 768), QSize(1600, 1000)}) {
        View->resize(Size); WorkspaceFrame();
        const auto Slot = WorkspaceItems.value("Snapshot A###0");
        const auto Category = WorkspaceItems.value("Processes###0");
        const auto Results = WorkspaceItems.value("##SnapshotProcessDiff-table");
        IntegrationCheck(!Results.isEmpty() && Results.width() > Size.width() - 330 && Results.height() >= 80 &&
                         Results.top() > Category.bottom() && Category.top() > Slot.bottom() &&
                         Results.right() <= View->width(),
                         "snapshot results use the full content column below both selectors at every viewport width");
        Save(QString("redesign-snapshot-%1").arg(Size.width()));
    }
    View->RequestPage(25); WorkspaceFrame();
    auto *Diagnostics = View->PageBridge()->PageWidget(25);
    auto *Pid = Diagnostics->findChild<QLineEdit *>("DiagnosticsPid");
    IntegrationCheck(Pid != nullptr, "production diagnostics PID control found");
    WorkspaceClick(View, WorkspaceControl("##DiagnosticsPid"));
    WorkspaceKey(View, Qt::Key_A, Qt::ControlModifier);
    QKeyEvent Release(QEvent::KeyRelease, Qt::Key_Control, Qt::NoModifier); QCoreApplication::sendEvent(View, &Release);
    WorkspaceText(View, "1234");
    IntegrationCheck(Pid->text() == "1234", "ImGui text reaches original QLineEdit and validators");
    auto *Tabs = Diagnostics->findChild<TabBar *>("DiagnosticsTabs");
    IntegrationCheck(Tabs != nullptr, "production diagnostics tabs found");
    WorkspaceClick(View, WorkspaceControl("VAD tree###1"));
    IntegrationCheck(IntegrationPumpUntil([&] { return Tabs->currentIndex() == 1; }), "ImGui tab changes original stacked page");
    Save("neverlose-diagnostics-tree");
    for (int I = 0; I < Tabs->count(); ++I) {
        std::cerr << "select diagnostics tab " << I << std::endl;
        WorkspaceClick(View, WorkspaceControl(Tabs->tabText(I) + "###" + QString::number(I)));
        IntegrationCheck(IntegrationPumpUntil([&] { return Tabs->currentIndex() == I; }), "all diagnostics tabs invoke the original controller");
    }

    // Open an existing production dialog without executing its privileged action.
    View->RequestPage(6); WorkspaceFrame();
    WorkspaceClick(View, WorkspaceControl("Load###action"));
    IntegrationCheck(IntegrationPumpUntil([&] { return View->PageBridge()->HasModal(); }), "original driver form opens inside ImGui");
    Save("neverlose-driver-dialog");
    RunModal([&] { WorkspaceClick(View, WorkspaceControl("Browse###action")); }, [&] {
        IntegrationCheck(Dialog() != nullptr, "nested original file picker is visible to the adapter");
        Save("neverlose-file-picker");
        WorkspaceKey(View, Qt::Key_Escape);
    });
    WorkspaceClick(View, WorkspaceControl("Cancel###action"));
    IntegrationCheck(IntegrationPumpUntil([&] { return !View->PageBridge()->HasModal(); }), "ImGui cancel closes original dialog");

    QTemporaryDir Files;
    IntegrationCheck(Files.isValid(), "isolated file-operation directory exists");
    View->RequestPage(4); WorkspaceFrame();
    auto *FilePage = View->PageBridge()->PageWidget(4);
    QLineEdit *Address = nullptr;
    for (auto *Edit : FilePage->findChildren<QLineEdit *>())
        if (Edit->placeholderText() == "Path") Address = Edit;
    IntegrationCheck(Address != nullptr, "original file address field found");
    Address->setObjectName("FixtureAddress"); WorkspaceFrame();
    Input("##FixtureAddress", Files.path()); WorkspaceKey(View, Qt::Key_Return);
    RunModal([&] { WorkspaceClick(View, WorkspaceControl("New folder###action")); }, [&] {
        auto *D = Dialog(); IntegrationCheck(D != nullptr, "original folder dialog opened");
        auto *Edit = D->findChild<QLineEdit *>();
        IntegrationCheck(Edit != nullptr, "folder name input exists");
        Edit->setObjectName("FixtureFolderName"); WorkspaceFrame();
        Input("##FixtureFolderName", QStringLiteral("测试目录"));
        WorkspaceClick(View, WorkspaceControl("OK###action"));
    });
    IntegrationCheck(QFileInfo(Files.filePath(QStringLiteral("测试目录"))).isDir(), "ImGui original file action creates Unicode folder on disk");
    QTreeView *FileRows = nullptr;
    for (auto *Tree : FilePage->findChildren<QTreeView *>())
        if (auto *Model = qobject_cast<QFileSystemModel *>(Tree->model()); Model && Model->filePath(Tree->rootIndex()) == Files.path()) FileRows = Tree;
    IntegrationCheck(FileRows != nullptr, "file model uses requested directory");
    FileRows->setObjectName("FixtureFileRows"); WorkspaceFrame();
    WorkspaceClick(View, WorkspaceControl("##FixtureFileRows-cell-0-0"), Qt::RightButton);
    Save("neverlose-file-context");
    WorkspaceClick(View, WorkspaceControl("Copy path"));
    IntegrationCheck(QGuiApplication::clipboard()->text().contains(QStringLiteral("测试目录")), "context action receives real selected file path");
    WorkspaceClick(View, WorkspaceControl("##FixtureFileRows-cell-0-0"), Qt::RightButton);
    RunModal([&] { WorkspaceClick(View, WorkspaceControl("Rename")); }, [&] {
        auto *D = Dialog(); IntegrationCheck(D != nullptr, "original rename dialog opened");
        D->findChild<QLineEdit *>()->setObjectName("FixtureRename"); WorkspaceFrame();
        Input("##FixtureRename", "renamed"); WorkspaceClick(View, WorkspaceControl("OK###action"));
    });
    IntegrationCheck(QFileInfo(Files.filePath("renamed")).isDir() && !QFileInfo::exists(Files.filePath(QStringLiteral("测试目录"))), "original rename changes filesystem and model");
    QDir().mkpath(Files.filePath("renamed/child"));
    QTreeView *Directories = nullptr;
    for (auto *Tree : FilePage->findChildren<QTreeView *>())
        if (qobject_cast<QFileSystemModel *>(Tree->model()) && Tree->isHeaderHidden()) Directories = Tree;
    IntegrationCheck(Directories != nullptr, "file explorer has a dedicated directory navigation tree");
    auto *DirectoryModel = qobject_cast<QFileSystemModel *>(Directories->model());
    Directories->setObjectName("FixtureDirectories");
    Directories->setRootIndex(DirectoryModel->setRootPath(Files.path())); WorkspaceFrame();
    const auto ParentDirectory = DirectoryModel->index(Files.filePath("renamed"));
    WorkspaceClick(View, WorkspaceControl("##FixtureDirectories-expand-0"));
    IntegrationCheck(IntegrationPumpUntil([&] { return Directories->isExpanded(ParentDirectory) && WorkspaceItems.contains("##FixtureDirectories-cell-1-0"); }),
                     "inline chevron expands the actual filesystem tree without selecting a different row");
    Save("polish-file-tree");
    WorkspaceClick(View, WorkspaceControl("##FixtureDirectories-expand-0"));
    IntegrationCheck(!Directories->isExpanded(ParentDirectory), "inline chevron collapses the filesystem tree");

    // Validate the shared operation dialog with a harmless submission recorder.
    AegisNT::OperationSpec Spec; Spec.Id = "fixture"; Spec.Title = "Operation fixture"; Spec.Action = "Apply fixture";
    AegisNT::OperationMode Mode; Mode.Id = "record"; Mode.Name = "Record selection";
    AegisNT::OperationParameter Parameter; Parameter.Id = "FixtureRequired"; Parameter.Label = "Required value"; Parameter.Required = true;
    Mode.Parameters.append(Parameter); Spec.Modes.append(Mode);
    AegisNT::OperationMode Unavailable; Unavailable.Id = "unavailable"; Unavailable.Name = "Unavailable fixture"; Unavailable.Available = false;
    Spec.Modes.append(Unavailable);
    bool Submitted = false; AegisNT::OperationSelection Received;
    auto *Operation = new AegisNT::OperationModeDialog(FilePage, Spec, [&](const auto &Selection) { Submitted = true; Received = Selection; });
    Operation->open(); WorkspaceFrame();
    Save("neverlose-operation-open");
    WorkspaceClick(View, WorkspaceControl("##OperationMode"));
    WorkspaceClick(View, WorkspaceControl("Record selection"));
    IntegrationCheck(!Operation->yesButton()->isEnabled(), "required parameter keeps submit disabled");
    Input("##FixtureRequired", "roundtrip");
    IntegrationCheck(Operation->yesButton()->isEnabled(), "editing through ImGui runs original validator");
    Save("neverlose-operation-validation");
    WorkspaceClick(View, WorkspaceControl("Apply fixture###action"));
    IntegrationCheck(IntegrationPumpUntil([&] { return Submitted; }) && Received.ModeId == "record" && Received.Parameters["FixtureRequired"] == "roundtrip", "validated request reaches original submit callback");

    View->RequestPage(13); WorkspaceFrame();
    auto *Console = View->PageBridge()->PageWidget(13);
    ShowWarningNotice(Console, "Fixture notice", "NEVERLOSE_WARNING_ROUNDTRIP");
    IntegrationCheck(ConsoleOutputSnapshot().contains("NEVERLOSE_WARNING_ROUNDTRIP"), "ImGui warnings preserve the production console log");
    auto *Command = Console->findChild<QLineEdit *>();
    IntegrationCheck(Command != nullptr, "console command field available in ImGui");
    Command->setObjectName("FixtureCommand"); WorkspaceFrame();
    Input("##FixtureCommand", "echo NEVERLOSE_CONSOLE_ROUNDTRIP");
    WorkspaceClick(View, WorkspaceControl("Run###action"));
    IntegrationCheck(IntegrationPumpUntil([&] { return !ActiveConsoleProcess && ConsoleOutputSnapshot().contains("NEVERLOSE_CONSOLE_ROUNDTRIP"); }), "console executes and captures an actual harmless process");
    Save("neverlose-console");

    {
        QDialog Fixture(FilePage); Fixture.setWindowTitle("Model interaction fixture");
        auto *Layout = new QVBoxLayout(&Fixture);
        auto *Table = new QTableView(&Fixture); Table->setObjectName("FixtureTable");
        auto *Model = new QStandardItemModel(3, 3, Table);
        Model->setHorizontalHeaderLabels({"Name", "Value", "Enabled"});
        for (int R = 0; R < 3; ++R) {
            Model->setData(Model->index(R, 0), QString("row-%1").arg(R));
            Model->setData(Model->index(R, 1), R + 10);
            auto *Check = new QStandardItem; Check->setCheckable(true); Check->setCheckState(Qt::Unchecked); Model->setItem(R, 2, Check);
        }
        Table->setModel(Model); Table->setSelectionMode(QAbstractItemView::ExtendedSelection); Table->setSelectionBehavior(QAbstractItemView::SelectRows);
        Table->setSortingEnabled(true); Table->sortByColumn(0, Qt::AscendingOrder);
        Layout->addWidget(Table); Fixture.open(); WorkspaceFrame();
        for (int Density = 0; Density < 3; ++Density) {
            SetConfigurationValueTransient("Visual", "WorkspaceAppearance", QJsonObject{{"Density", Density}}); WorkspaceFrame();
            const auto First = WorkspaceItems.value("##FixtureTable-cell-0-0");
            const auto Second = WorkspaceItems.value("##FixtureTable-cell-1-0");
            const auto OtherColumn = WorkspaceItems.value("##FixtureTable-cell-0-1");
            const double Expected = Density == 0 ? 28 : Density == 1 ? 34 : 42;
            std::cerr << "density=" << Density << " expected=" << Expected << " actual=" << Second.top()-First.top()
                      << " first=" << First.top() << "," << First.height() << " second=" << Second.top() << "," << Second.height() << std::endl;
            IntegrationCheck(!First.isEmpty() && std::abs(Second.top() - First.top() - Expected) < 1.1,
                             "rendered table rows honor the selected density without doubled padding");
            IntegrationCheck(std::abs(First.center().y() - OtherColumn.center().y()) < 1.1,
                             "table cell baselines align across columns");
            Save(QString("polish-table-density-%1").arg(Density));
        }
        SetConfigurationValueTransient("Visual", "WorkspaceAppearance", QJsonObject{{"Density", 1}}); WorkspaceFrame();
        WorkspaceClick(View, WorkspaceControl("##FixtureTable-cell-0-0"));
        auto Modifier = [&](int Key, bool Down) { QKeyEvent E(Down ? QEvent::KeyPress : QEvent::KeyRelease, Key, Qt::NoModifier); QCoreApplication::sendEvent(View, &E); WorkspaceFrame(); };
        Modifier(Qt::Key_Control, true);
        WorkspaceClick(View, WorkspaceControl("##FixtureTable-cell-2-0"));
        Modifier(Qt::Key_Control, false);
        IntegrationCheck(Table->selectionModel()->selectedRows().size() == 2, "Ctrl-click retains multiple original rows");
        Modifier(Qt::Key_Shift, true);
        WorkspaceClick(View, WorkspaceControl("##FixtureTable-cell-1-0"));
        Modifier(Qt::Key_Shift, false);
        IntegrationCheck(Table->selectionModel()->selectedRows().size() == 2 && Table->selectionModel()->isRowSelected(1, {}), "Shift-click selects an original model range");
        WorkspaceKey(View, Qt::Key_A, Qt::ControlModifier);
        WorkspaceKey(View, Qt::Key_C, Qt::ControlModifier);
        Modifier(Qt::Key_Control, false);
        IntegrationCheck(Table->selectionModel()->selectedRows().size() == 3 && QGuiApplication::clipboard()->text().contains("row-2"), "model select-all and copy shortcuts work");
        WorkspaceClick(View, WorkspaceControl("##FixtureTable-check-0-2"));
        IntegrationCheck(Model->item(0, 2)->checkState() == Qt::Checked, "checkbox writes the model check-state role");
        bool MenuTriggered = false;
        Table->setContextMenuPolicy(Qt::CustomContextMenu);
        QObject::connect(Table, &QWidget::customContextMenuRequested, &Fixture, [&] {
            auto *Menu = new RoundMenu({}, Table);
            auto *Sub = new RoundMenu("Fixture submenu", Menu);
            auto *Action = new QAction("Record callback", Sub);
            QObject::connect(Action, &QAction::triggered, &Fixture, [&] { MenuTriggered = true; });
            Sub->addAction(Action); Menu->addMenu(Sub); ReleaseMenuAfterClose(Menu); Menu->exec(Table->mapToGlobal(QPoint(20, 20)));
        });
        WorkspaceClick(View, WorkspaceControl("##FixtureTable-cell-0-0"), Qt::RightButton);
        WorkspaceClick(View, WorkspaceControl("Fixture submenu"));
        Save("polish-nested-context-menu");
        WorkspaceClick(View, WorkspaceControl("Record callback"));
        IntegrationCheck(MenuTriggered, "QFluent submenu invokes its actual action");
        const auto Cell = WorkspaceControl("##FixtureTable-cell-0-1");
        WorkspaceClick(View, Cell);
        for (auto Type : {QEvent::MouseButtonDblClick, QEvent::MouseButtonRelease}) {
            QMouseEvent Event(Type, QPointF(Cell), QPointF(View->mapToGlobal(Cell)), Qt::LeftButton,
                              Type == QEvent::MouseButtonDblClick ? Qt::LeftButton : Qt::NoButton, Qt::NoModifier);
            QCoreApplication::sendEvent(View, &Event); WorkspaceFrame();
        }
        IntegrationCheck(IntegrationPumpUntil([&] { return WorkspaceItems.contains("##NlCellEditor"); }), "double-click opens the original model delegate");
        Input("##NlCellEditor", "73");
        WorkspaceClick(View, WorkspaceControl("OK###action"));
        IntegrationCheck(Model->index(0, 1).data().toInt() == 73, "delegate editor commits the typed value to the original model");
        Save("neverlose-model-interactions");
        Fixture.reject(); WorkspaceFrame();
    }

    {
        QDialog Fixture(FilePage);
        Fixture.setWindowTitle("Date and time controls");
        auto *Layout = new QVBoxLayout(&Fixture);
        auto *Date = new ZhDatePicker(&Fixture); Date->setObjectName("FixtureDate"); Date->setDate(QDate(2026, 11, 30));
        auto *Time = new TimePicker(&Fixture, true); Time->setObjectName("FixtureTime"); Time->setTime(QTime(12, 30));
        Layout->addWidget(Date); Layout->addWidget(Time); Fixture.open(); WorkspaceFrame();
        Input("##FixtureDate", "2028-02-29"); WorkspaceKey(View, Qt::Key_Return);
        IntegrationCheck(IntegrationPumpUntil([&] { return Date->date() == QDate(2028, 2, 29); }),
                         "date input reaches the original date picker");
        Input("##FixtureDate", "2028-02-30"); WorkspaceKey(View, Qt::Key_Return);
        IntegrationCheck(Date->date() == QDate(2028, 2, 29), "invalid calendar dates are rejected");
        Input("##FixtureTime", "23:59:58"); WorkspaceKey(View, Qt::Key_Return);
        IntegrationCheck(IntegrationPumpUntil([&] { return Time->time() == QTime(23, 59, 58); }),
                         "time input reaches the original time picker");
        Fixture.reject(); WorkspaceFrame();
    }

    const auto Original = View->size();
    for (auto Size : {QSize(760, 520), QSize(1024, 768), QSize(1600, 1000)}) {
        View->resize(Size); View->RequestPage(15); WorkspaceFrame();
        Save(QString("neverlose-%1x%2").arg(Size.width()).arg(Size.height()));
        IntegrationCheck(WorkspaceItems.contains("renderer"), "settings remain usable at responsive sizes");
    }
    View->resize(Original);
    ApplyApplicationLanguage("zh_CN"); View->RequestPage(15); WorkspaceFrame();
    Save("neverlose-settings-chinese");
    View->RequestPage(AegisNT::KVisualPageIndex); WorkspaceFrame();
    Save("polish-visual-chinese");
    ApplyApplicationLanguage("en_US");
    View->RequestPage(15); WorkspaceFrame();
    WorkspaceClick(View, WorkspaceControl("renderer"));
    WorkspaceClick(View, WorkspaceControl("Qt"));
    IntegrationCheck(IntegrationPumpUntil([&] { return Windows.ImGuiWindow() == nullptr; }), "ImGui renderer selection switches to Qt");
    ComboBox *Selector = nullptr;
    IntegrationCheck(IntegrationPumpUntil([&] {
        for (auto *W : QApplication::topLevelWidgets()) if (W->isVisible() && !W->testAttribute(Qt::WA_DontShowOnScreen))
            if ((Selector = W->findChild<ComboBox *>("InterfaceRenderer"))) return true;
        return false;
    }), "Qt settings remain available after switch");
    auto *MaterialControl = Selector->window()->findChild<QWidget *>("SettingsBackgroundMaterial");
    auto *AnimationControl = Selector->window()->findChild<QWidget *>("SettingsBackgroundAnimation");
    IntegrationCheck(MaterialControl && AnimationControl, "Qt theme editor retains material and animation controls");
    auto *MaterialRow = MaterialControl->parentWidget();
    auto *AnimationRow = AnimationControl->parentWidget();
    const bool ShaderTheme = ConfiguredShaderStyle() != ThemeShaders::Style::Plain;
    QList<QWidget *> QtThemeRows;
    for (auto *Widget : Selector->window()->findChildren<QWidget *>()) {
        if (!Widget->property("QtThemeOnly").toBool()) continue;
        QtThemeRows.append(Widget);
        if (Widget != MaterialRow && Widget != AnimationRow)
            IntegrationCheck(!Widget->isHidden(), "Qt theme section returns after switching renderer to Qt");
    }
    const auto QtThemeRestored = [&] {
        for (auto *Widget : QtThemeRows) {
            const bool ExpectedHidden = Widget == MaterialRow ? ShaderTheme :
                                        Widget == AnimationRow ? !ShaderTheme : false;
            if (Widget->isHidden() != ExpectedHidden) return false;
        }
        return true;
    };
    IntegrationCheck(QtThemeRows.size() > 10 && QtThemeRows.contains(MaterialRow) && QtThemeRows.contains(AnimationRow),
                     "Qt renderer retains the complete native theme editor");
    IntegrationCheck(QtThemeRestored() && MaterialRow->isHidden() != AnimationRow->isHidden(),
                     "Qt material and animation rows remain mutually exclusive for the selected theme");
    {
        // Failed renderer initialization restores this selector with signals
        // blocked. Exercise the actual paint synchronization without switching.
        const QSignalBlocker Block(Selector);
        Selector->setCurrentIndex(1);
    }
    Selector->update();
    IntegrationCheck(IntegrationPumpUntil([&] {
        return std::all_of(QtThemeRows.cbegin(), QtThemeRows.cend(), [](QWidget *Row) { return Row->isHidden(); });
    }), "signal-blocked ImGui selection hides every Qt theme row on paint");
    IntegrationCheck(Windows.ImGuiWindow() == nullptr &&
                     ConfigurationValue("Application", "InterfaceRenderer", "") == "Qt",
                     "signal-blocked visibility check leaves the active renderer and configuration unchanged");
    {
        const QSignalBlocker Block(Selector);
        Selector->setCurrentIndex(0);
    }
    Selector->update();
    IntegrationCheck(IntegrationPumpUntil(QtThemeRestored),
                     "signal-blocked Qt fallback restores the theme editor and conditional rows");

    const auto VisualBeforeRendererSwitch = ConfigurationSection("Visual");
    {
        AegisNT::DynamicIsland FixtureIsland;
        QWidget Host;
        Host.setAttribute(Qt::WA_DontShowOnScreen);
        Host.setAttribute(Qt::WA_ShowWithoutActivating);
        Host.resize(900, 640);
        auto *Layout = new QVBoxLayout(&Host);
        auto *Visual = CreateVisualPage(FixtureIsland);
        Layout->addWidget(Visual);
        Host.show();
        const auto CheckVisualVisibility = [&](bool ImGui) {
            int WorkspaceRows = 0;
            for (auto *Widget : Visual->findChildren<QWidget *>()) {
                if (!Widget->property("ImGuiThemeOnly").toBool()) continue;
                ++WorkspaceRows;
                IntegrationCheck(Widget->isHidden() != ImGui,
                                 "Visual workspace appearance rows follow their renderer");
            }
            IntegrationCheck(WorkspaceRows == 12, "Visual marks all twelve ImGui-only appearance rows");
            auto *Motion = Visual->findChild<QWidget *>("IslandMotion");
            IntegrationCheck(Motion && Motion->isVisibleTo(Visual),
                             "shared Island animation remains visible in both renderers");
        };
        IntegrationCheck(IntegrationPumpUntil([&] { return Visual->isVisible(); }),
                         "Qt Visual fixture is shown only in an offscreen host");
        CheckVisualVisibility(false);
        IntegrationCheck(Host.grab().save(OutputDirectory + "/qt-visual.png"),
                         "Qt Visual shared controls captured with ImGui appearance hidden");
        // Reuse the same page through the production bridge. Parenting occurs
        // after factory return and must override the still-Qt saved setting.
        AegisNT::NlQtBridge Bridge(Selector->window()->windowHandle(), [&](int) {
            Layout->removeWidget(Visual);
            return Visual;
        }, [](const QString &) {});
        Bridge.Activate(AegisNT::KVisualPageIndex);
        IntegrationCheck(IntegrationPumpUntil([&] {
            return Bridge.PageWidget(AegisNT::KVisualPageIndex) == Visual && Visual->isVisible();
        }), "Visual is reparented into the production ImGui controller host");
        CheckVisualVisibility(true);
        IntegrationCheck(ConfigurationValue("Application", "InterfaceRenderer", "") == "Qt" &&
                         ConfigurationSection("Visual") == VisualBeforeRendererSwitch,
                         "Visual renderer visibility does not rewrite renderer or appearance settings");
    }
    Selector->setCurrentIndex(1);
    IntegrationCheck(IntegrationPumpUntil([&] { return Windows.ImGuiWindow() != nullptr; }), "Qt selection returns to ImGui");
    View = Windows.ImGuiWindow(); WorkspaceFrame();
    View->RequestPage(AegisNT::KVisualPageIndex); WorkspaceFrame();
    IntegrationCheck(WorkspaceItems.contains("workspace-accent") && WorkspaceItems.contains("##sidebar-width") &&
                     WorkspaceItems.contains("table-density"),
                     "returning to ImGui restores the native Visual appearance controls");
    IntegrationCheck(ConfigurationSection("Visual") == VisualBeforeRendererSwitch,
                     "switching renderers preserves all Visual appearance settings");
    IntegrationCheck(bool(G_HotkeyReapplier) && bool(G_ChatHotkeyReapplier), "both hotkey callbacks bind to the active window");
    if (QSystemTrayIcon::isSystemTrayAvailable()) {
        View->close(); WorkspaceFrame();
        IntegrationCheck(!View->isVisible() && Windows.ImGuiWindow() == View, "close hides the active workspace in the system tray");
        Windows.Restore(); WorkspaceFrame();
        IntegrationCheck(View->isVisible(), "tray restore keeps the active workspace available");
    }
    const auto VisualBeforeRevocation = ConfigurationSection("Visual");
    Account.Premium = false;
    AegisNT::NotifyAccountSessionChanged();
    IntegrationCheck(IntegrationPumpUntil([&] { return View->Page() == 15; }),
                     "revoking Premium leaves the active Visual page for Settings");
    WorkspaceFrame();
    IntegrationCheck(Account.IsLoggedIn && !AegisNT::HasPremiumAccess() &&
                     Windows.ImGuiWindow() == View && !WorkspaceItems.contains("workspace-accent") &&
                     ConfigurationSection("Visual") == VisualBeforeRevocation,
                     "revocation removes Visual controls while preserving the session and saved appearance");
    QFile Report(OutputDirectory + "/neverlose-verification.json");
    IntegrationCheck(Report.open(QIODevice::WriteOnly), "verification report opened");
    Report.write(QJsonDocument(QJsonObject{{"routes", Routes}, {"checks", IntegrationChecks},
                    {"privilegedOperationsExecuted", false}}).toJson());
    Windows.PrepareForRuntimeShutdown();
    QGuiApplication::clipboard()->setText(PreviousClipboard);
    std::cout << "PASS: " << IntegrationChecks << " NEVERLOSE workspace checks\n";
}
