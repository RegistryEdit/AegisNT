// ============================================================
// 鍐呮牳妫€瑙嗛〉锛氫互澶氭爣绛鹃〉鏌ヨ鍐呮牳鍐呭瓨/瀵硅薄/杩囨护鍣?缃戠粶/瀹夊叏
// 鐘舵€侊紙鍚┍鍔ㄨ皟璇曠姸鎬侊級锛屾敮鎸佹ā绯婅繃婊や笌璇︽儏鏌ョ湅銆?
// ============================================================
#include "KernelInspectorRefresh.h"
#include "KernelInspectorData.h"
#include "KernelInspectorPg.h"

// 表格模型里的枚举文案必须与驱动 ABI 逐项一致，漂移在编译期暴露。
static_assert(KernelInspectorPg::HookMax == PG_HOOK_ID_MAX,
              "PG hook ids drifted from Protocol/Protect.h");
static_assert(KernelInspectorPg::LcOff == PG_LC_OFF &&
                  KernelInspectorPg::LcPreparing == PG_LC_PREPARING &&
                  KernelInspectorPg::LcEnabled == PG_LC_ENABLED &&
                  KernelInspectorPg::LcStopping == PG_LC_STOPPING,
              "PG lifecycle values drifted from Protocol/Protect.h");
static_assert(KernelInspectorPg::FailNone == PG_FAIL_NONE &&
                  KernelInspectorPg::FailNoIdentity == PG_FAIL_NO_IDENTITY &&
                  KernelInspectorPg::FailNoExport == PG_FAIL_NO_EXPORT &&
                  KernelInspectorPg::FailNotFound == PG_FAIL_NOT_FOUND &&
                  KernelInspectorPg::FailAmbiguous == PG_FAIL_AMBIGUOUS &&
                  KernelInspectorPg::FailHookLength == PG_FAIL_HOOKLEN &&
                  KernelInspectorPg::FailBehavior == PG_FAIL_BEHAVIOR &&
                  KernelInspectorPg::FailPteBase == PG_FAIL_PTE_BASE &&
                  KernelInspectorPg::FailIdt == PG_FAIL_IDT &&
                  KernelInspectorPg::FailAlloc == PG_FAIL_ALLOC &&
                  KernelInspectorPg::FailPteWrite == PG_FAIL_PTE_WRITE &&
                  KernelInspectorPg::FailNxVerify == PG_FAIL_NX_VERIFY &&
                  KernelInspectorPg::FailBusy == PG_FAIL_BUSY &&
                  KernelInspectorPg::FailAbi == PG_FAIL_ABI,
              "PG failure codes drifted from Protocol/Protect.h");

// Unlike a whole-inventory query, page-at-a-time reads can stop between IOCTLs
// when the inspector is hidden or the user selects another section.
static bool QueryInspectorRecords(
    DWORD Ioctl, INVENTORY_QUERY_INPUT Request,
    std::vector<INVENTORY_RECORD> &Records, INVENTORY_LIST_HEADER &Header,
    const KernelInspectorRefresh::WorkToken &Token) {
  Records.clear();
  Header = {};
  Request.Size = sizeof(Request);
  Request.Version = INVENTORY_PROTOCOL_VERSION;
  Request.MaxEntries = INVENTORY_MAX_PAGE_RECORDS;
  const size_t RecordsOffset = FIELD_OFFSET(INVENTORY_LIST_OUTPUT, Records);
  std::vector<unsigned char> Buffer(
      RecordsOffset + static_cast<size_t>(Request.MaxEntries) *
                          sizeof(INVENTORY_RECORD));
  for (ULONG Page = 0; Page < 4096; ++Page) {
    if (KernelInspectorRefresh::IsCancelled(Token))
      return false;
    DWORD Returned = 0;
    if (!SendIoctlWithOutput(Ioctl, &Request, sizeof(Request), Buffer.data(),
                             static_cast<DWORD>(Buffer.size()), &Returned))
      return false;
    if (KernelInspectorRefresh::IsCancelled(Token))
      return false;
    if (Returned < RecordsOffset) {
      G_LastAegisCoreError = ERROR_INVALID_DATA;
      return false;
    }
    const auto *Output =
        reinterpret_cast<const INVENTORY_LIST_OUTPUT *>(Buffer.data());
    Header = Output->Header;
    if (Header.Version != INVENTORY_PROTOCOL_VERSION ||
        Header.ReturnedCount > Request.MaxEntries ||
        RecordsOffset + static_cast<size_t>(Header.ReturnedCount) *
                            sizeof(INVENTORY_RECORD) > Returned) {
      G_LastAegisCoreError = ERROR_INVALID_DATA;
      return false;
    }
    Records.insert(Records.end(), Output->Records,
                   Output->Records + Header.ReturnedCount);
    if (Header.Status != 0 || Header.NextCursor == 0) {
      G_LastAegisCoreError = AegisCoreNtStatusToWin32(Header.Status);
      return Header.Status == 0;
    }
    if (Header.NextCursor == Request.Cursor) {
      G_LastAegisCoreError = ERROR_INVALID_DATA;
      return false;
    }
    Request.Cursor = Header.NextCursor;
  }
  G_LastAegisCoreError = ERROR_INVALID_DATA;
  return false;
}

QWidget *CreateKernelInspectorPage() {
  struct InspectorTab {
    DWORD Ioctl;
    QString Path;
    QTableWidget *Table = nullptr;
    BodyLabel *Count = nullptr;
  };
  struct KernelControlWidgets {
    BodyLabel *Summary = nullptr;
    BodyLabel *Detail = nullptr;
    QTableWidget *Table = nullptr;
    PushButton *EnableDebug = nullptr;
    PushButton *DisableDebug = nullptr;
    PushButton *DisableDse = nullptr;
    PushButton *RestoreDse = nullptr;
    PushButton *EnablePgChain = nullptr;
    PushButton *PgChainStatus = nullptr;
    PushButton *TriggerPatchGuard = nullptr;
  };
  struct KernelControlState {
    bool Queried = false;
    bool DebugOk = false;
    DWORD DebugError = ERROR_SUCCESS;
    DEBUG_STATE_OUTPUT Debug{};
    bool DseOk = false;
    DWORD DseError = ERROR_SUCCESS;
    DSE_CONTROL_OUTPUT Dse{};
    // PgChainStatus 的结果保留在这里，表格行随语言切换重新渲染。
    bool PgQueried = false;
    bool PgOk = false;
    DWORD PgError = ERROR_SUCCESS;
    PG_STATE_OUTPUT PgState{};
    PG_HOOK_STATE_OUTPUT PgHooks{};
  };
  auto *Page = new AegisNT::PageBase(nullptr);
  Page->setProperty("LanguageManagedLayout", true);
  auto *Layout = Page->GetMainLayout();
  ConfigurePageLayout(Layout);
  const QColor Accent = ConfiguredColor("AccentColor", KAccent);
  const auto ConfigureInspectorMeta = [](QHBoxLayout *MetaLayout) {
    MetaLayout->setContentsMargins(0, 0, 0, 0);
    MetaLayout->setSpacing(KCompactToolbarSpacing);
  };
  const auto ConfigureInspectorTabLayout = [](QVBoxLayout *TabLayout) {
    TabLayout->setContentsMargins(0, 0, 0, 0);
    TabLayout->setSpacing(10);
  };
  const auto CreateSectionHeader = [ConfigureInspectorMeta](
                                       const QString &Title,
                                       const QString &Subtitle,
                                       BodyLabel **CountLabel = nullptr,
                                       QWidget *RightWidget = nullptr) {
    auto *Header = new QWidget;
    auto *HeaderLayout = new QHBoxLayout(Header);
    ConfigureInspectorMeta(HeaderLayout);
    auto *TitleLayout = new QVBoxLayout;
    TitleLayout->setContentsMargins(0, 0, 0, 0);
    TitleLayout->setSpacing(2);
    TitleLayout->addWidget(MakeLabel(Title, 13, KTextPrimary, QFont::DemiBold));
    TitleLayout->addWidget(MakeLabel(Subtitle, 11, KTextMuted));
    HeaderLayout->addLayout(TitleLayout, 1);
    if (CountLabel != nullptr) {
      *CountLabel = new BodyLabel("0 items");
      (*CountLabel)->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
      (*CountLabel)->setMinimumWidth(110);
      HeaderLayout->addWidget(*CountLabel);
    }
    if (RightWidget != nullptr)
      HeaderLayout->addWidget(RightWidget);
    return Header;
  };
  const auto CreateActionGroup =
      [Accent](const QString &Title, const QString &Subtitle,
               std::initializer_list<PushButton *> Buttons) {
        auto *Card = new LiquidGlassCard;
        Card->setBorderRadius(5);
        auto *CardLayout = new QVBoxLayout(Card);
        CardLayout->setContentsMargins(12, 12, 12, 12);
        CardLayout->setSpacing(8);

        auto *Header = new QWidget;
        Header->setStyleSheet(
            QString("background: rgba(%1,%2,%3,18); border-radius: 6px;")
                .arg(Accent.red())
                .arg(Accent.green())
                .arg(Accent.blue()));
        auto *HeaderLayout = new QVBoxLayout(Header);
        HeaderLayout->setContentsMargins(10, 8, 10, 8);
        HeaderLayout->setSpacing(2);
        HeaderLayout->addWidget(
            MakeLabel(Title, 11, KTextPrimary, QFont::DemiBold));
        HeaderLayout->addWidget(MakeLabel(Subtitle, 10, KTextMuted));
        CardLayout->addWidget(Header);

        auto *ButtonsLayout = new QVBoxLayout;
        ButtonsLayout->setContentsMargins(0, 0, 0, 0);
        ButtonsLayout->setSpacing(6);
        for (PushButton *Button : Buttons) {
          ConfigureActionButton(Button, 170, KStandardButtonHeight);
          ButtonsLayout->addWidget(Button);
        }
        ButtonsLayout->addStretch();
        CardLayout->addLayout(ButtonsLayout, 1);
        return Card;
      };

  auto *HeaderCard = new LiquidGlassCard;
  HeaderCard->setBorderRadius(5);
  auto *HeaderCardLayout = new QVBoxLayout(HeaderCard);
  HeaderCardLayout->setContentsMargins(14, 12, 14, 12);
  HeaderCardLayout->setSpacing(8);

  auto *Search = new SearchLineEdit;
  ConfigureSearchLineEdit(Search, "Filter current results", 280);
  Search->setMinimumWidth(260);
  auto *Status = new BodyLabel("Ready");
  Status->setMinimumWidth(180);

  auto *Toolbar = new QWidget;
  auto *ToolbarLayout = new QHBoxLayout(Toolbar);
  ConfigureToolbarLayout(ToolbarLayout);
  ToolbarLayout->addWidget(Search, 0, Qt::AlignLeft | Qt::AlignVCenter);
  ToolbarLayout->addStretch(1);
  auto *Loading = new IndeterminateProgressRing(Page, false);
  Loading->setFixedSize(22, 22);
  Loading->hide();
  auto *LoadStatus =
      new BodyLabel("Filter current results or refresh kernel state.");
  LoadStatus->setMinimumWidth(240);
  LoadStatus->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
  auto *Refresh = new PushButton("Refresh", Fluent::IconType::SYNC);
  ConfigureActionButton(Refresh, 110, KStandardButtonHeight);
  auto *RefreshController = new KernelInspectorRefresh(Page, Refresh);
  const auto ConfigureHeader = [](QTableWidget *Table) {
    Table->horizontalHeader()->setResizeContentsPrecision(64);
  };
  ToolbarLayout->addWidget(Status, 0, Qt::AlignVCenter);
  ToolbarLayout->addWidget(Loading, 0, Qt::AlignVCenter);
  ToolbarLayout->addWidget(LoadStatus, 0, Qt::AlignVCenter);
  ToolbarLayout->addWidget(Refresh, 0, Qt::AlignRight | Qt::AlignVCenter);
  HeaderCardLayout->addWidget(Toolbar);
  Layout->addWidget(HeaderCard);

  auto *TabSelector = new ComboBox;
  TabSelector->setMinimumWidth(220);
  auto *Pages = new QStackedWidget;
  auto *Surface = new LiquidGlassCard;
  Surface->setBorderRadius(5);
  auto *SurfaceLayout = new QVBoxLayout(Surface);
  SurfaceLayout->setContentsMargins(14, 12, 14, 14);
  SurfaceLayout->setSpacing(10);
  auto *SelectorLayout = new QHBoxLayout;
  ConfigureToolbarLayout(SelectorLayout);
  SelectorLayout->addWidget(
      MakeLabel("Section", 11, KTextPrimary, QFont::DemiBold));
  SelectorLayout->addWidget(TabSelector);
  SelectorLayout->addStretch();
  SurfaceLayout->addLayout(SelectorLayout);
  SurfaceLayout->addWidget(Pages, 1);
  Layout->addWidget(Surface, 1);
  auto State = std::make_shared<std::vector<InspectorTab>>();
  auto KernelControlsUi = std::make_shared<KernelControlWidgets>();
  auto KernelControlCache = std::make_shared<KernelControlState>();
  {
    auto *TabPage = new AegisNT::PageBase(nullptr);
    auto *TabLayout = TabPage->GetMainLayout();
    ConfigureInspectorTabLayout(TabLayout);

    auto *ControlCard = new LiquidGlassCard;
    ControlCard->setBorderRadius(5);
    auto *ControlLayout = new QVBoxLayout(ControlCard);
    ControlLayout->setContentsMargins(14, 14, 14, 14);
    ControlLayout->setSpacing(12);

    auto *ControlHeader = CreateSectionHeader(
        "Kernel Controls",
        "Review kernel debug and DSE status.");
    KernelControlsUi->Summary = new BodyLabel("Kernel control overview");
    KernelControlsUi->Summary->setMinimumWidth(180);
    KernelControlsUi->Detail = new BodyLabel("Debug / DSE");
    auto *ControlHeaderLayout =
        static_cast<QHBoxLayout *>(ControlHeader->layout());
    ControlHeaderLayout->addWidget(KernelControlsUi->Summary);
    KernelControlsUi->Detail->setWordWrap(true);
    KernelControlsUi->Detail->setMinimumWidth(260);
    ControlHeaderLayout->addWidget(KernelControlsUi->Detail);
    ControlLayout->addWidget(ControlHeader);

    KernelControlsUi->Table = MakeTable({"Field", "Value", "Detail"});
    KernelControlsUi->Table->model()->setProperty("LanguageMessageColumns", QStringList{"Value"});
    KernelControlsUi->Table->setSortingEnabled(false);
    KernelControlsUi->Table->setWordWrap(true);
    KernelControlsUi->Table->setTextElideMode(Qt::ElideRight);
    KernelControlsUi->Table->verticalHeader()->setDefaultSectionSize(
        KCompactTableRowHeight);
    KernelControlsUi->Table->horizontalHeader()->setSectionResizeMode(
        0, QHeaderView::ResizeToContents);
    KernelControlsUi->Table->horizontalHeader()->setSectionResizeMode(
        1, QHeaderView::ResizeToContents);
    KernelControlsUi->Table->horizontalHeader()->setSectionResizeMode(
        2, QHeaderView::Stretch);
    ControlLayout->addWidget(KernelControlsUi->Table, 1);

    KernelControlsUi->EnableDebug = new PushButton("Enable Local Debug");
    KernelControlsUi->DisableDebug = new PushButton("Disable Local Debug");
    KernelControlsUi->DisableDse = new PushButton("DisableDse");
    KernelControlsUi->RestoreDse = new PushButton("RestoreDse");
    KernelControlsUi->EnablePgChain = new PushButton("EnablePgChain");
    KernelControlsUi->PgChainStatus = new PushButton("PgChainStatus");
    KernelControlsUi->TriggerPatchGuard = new PushButton("TriggerPatchGuard");

    auto *ActionRow = new QHBoxLayout;
    ActionRow->setContentsMargins(0, 0, 0, 0);
    ActionRow->setSpacing(10);
    ActionRow->addWidget(
        CreateActionGroup(
            "Debug", "Safe toggle for local kernel debug interception.",
            {KernelControlsUi->EnableDebug, KernelControlsUi->DisableDebug}),
        1);
    ActionRow->addWidget(
        CreateActionGroup(
            "DSE", "Modify or restore code integrity policy values.",
            {KernelControlsUi->DisableDse, KernelControlsUi->RestoreDse}),
        1);
    /* ZZKEEP0001910000ZZ Chain：一次武装，没有关闭按钮，解除只能重启。
       ZZKEEP0001910001ZZ 原先在 ZZKEEP0001910002ZZ 组，该组已删除并并入本组。 */
    ActionRow->addWidget(
        CreateActionGroup("PG Chain",
                          "Big pool / independent page / NX-#PF monitoring. "
                          "Once enabled there is no software disable path.",
                          {KernelControlsUi->EnablePgChain,
                           KernelControlsUi->PgChainStatus,
                           KernelControlsUi->TriggerPatchGuard}),
        1);

    ControlLayout->addLayout(ActionRow);
    TabLayout->addWidget(ControlCard, 1);

    TabSelector->addItem("Kernel Controls");
    Pages->addWidget(TabPage);
  }
  const std::array<
      std::tuple<DWORD, const char *, const wchar_t *, Fluent::IconType>, 4>
      Definitions{{{IOCTL_ENUM_MINIFILTERS, "MiniFilters", L"",
                    Fluent::IconType::DOCUMENT},
                   {IOCTL_ENUM_WFP, "WFP", L"", Fluent::IconType::GLOBE},
                   {IOCTL_ENUM_NDIS, "NDIS", L"", Fluent::IconType::CONNECT},
                   {IOCTL_QUERY_SECURITY, "Security", L"",
                    Fluent::IconType::CERTIFICATE}}};
  for (const auto &[Ioctl, Name, Path, Icon] : Definitions) {
    auto *TabPage = new AegisNT::PageBase(nullptr);
    auto *TabLayout = TabPage->GetMainLayout();
    ConfigureInspectorTabLayout(TabLayout);
    BodyLabel *Count = nullptr;
    TabLayout->addWidget(CreateSectionHeader(
        QString::fromLatin1(Name),
        "Enumerated kernel records for the current category.", &Count));
    auto *Table = MakeTable({"Name", "Type", "Address", "Size/Value",
                             "Path/Detail", "Source", "Confidence", "Status"});
    Table->setSortingEnabled(true);
    Table->setTextElideMode(Qt::ElideRight);
    ConfigureHeader(Table);
    Table->verticalHeader()->setDefaultSectionSize(KCompactTableRowHeight);
    Table->horizontalHeader()->setSectionResizeMode(
        0, QHeaderView::ResizeToContents);
    Table->horizontalHeader()->setSectionResizeMode(
        1, QHeaderView::ResizeToContents);
    Table->horizontalHeader()->setSectionResizeMode(
        2, QHeaderView::ResizeToContents);
    Table->horizontalHeader()->setSectionResizeMode(
        3, QHeaderView::ResizeToContents);
    Table->horizontalHeader()->setSectionResizeMode(4, QHeaderView::Stretch);
    Table->horizontalHeader()->setSectionResizeMode(
        5, QHeaderView::ResizeToContents);
    Table->horizontalHeader()->setSectionResizeMode(
        6, QHeaderView::ResizeToContents);
    Table->horizontalHeader()->setSectionResizeMode(
        7, QHeaderView::ResizeToContents);
    TabLayout->addWidget(Table, 1);
    (void)Icon;
    TabSelector->addItem(QString::fromLatin1(Name));
    Pages->addWidget(TabPage);
    State->push_back({Ioctl, QString::fromWCharArray(Path), Table, Count});
  }

  auto *SyncTab = new AegisNT::PageBase(nullptr);
  auto *SyncLayout = SyncTab->GetMainLayout();
  ConfigureInspectorTabLayout(SyncLayout);
  BodyLabel *SyncCount = nullptr;
  SyncLayout->addWidget(CreateSectionHeader(
      "Synchronization Objects",
      "Cross-session and global synchronization objects.", &SyncCount));
  auto *SyncTable = MakeTable({"Name", "Type", "Dir", "Extra"});
  SyncTable->setSortingEnabled(true);
  SyncTable->setTextElideMode(Qt::ElideRight);
  ConfigureHeader(SyncTable);
  SyncTable->verticalHeader()->setDefaultSectionSize(KCompactTableRowHeight);
  SyncTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
  SyncTable->horizontalHeader()->setSectionResizeMode(
      1, QHeaderView::ResizeToContents);
  SyncTable->horizontalHeader()->setSectionResizeMode(
      2, QHeaderView::ResizeToContents);
  SyncTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
  SyncLayout->addWidget(SyncTable, 1);
  TabSelector->addItem("Sync Objects");
  Pages->addWidget(SyncTab);

  auto *SessTab = new AegisNT::PageBase(nullptr);
  auto *SessLayout = SessTab->GetMainLayout();
  ConfigureInspectorTabLayout(SessLayout);
  auto *SessLogoffBtn = new PushButton("Logoff");
  auto *SessDisconnectBtn = new PushButton("Disconnect");
  auto *SessMessageBtn = new PushButton("Send Message");
  auto *SessRunBtn = new PushButton("Run In Session");
  auto *SessRefreshBtn = new PushButton("Refresh");
  ConfigureActionButton(SessLogoffBtn, 96, KStandardButtonHeight);
  ConfigureActionButton(SessDisconnectBtn, 108, KStandardButtonHeight);
  ConfigureActionButton(SessMessageBtn, 126, KStandardButtonHeight);
  ConfigureActionButton(SessRunBtn, 126, KStandardButtonHeight);
  ConfigureActionButton(SessRefreshBtn, 96, KStandardButtonHeight);
  SessLogoffBtn->setEnabled(false);
  SessDisconnectBtn->setEnabled(false);
  SessMessageBtn->setEnabled(false);
  SessRunBtn->setEnabled(false);
  auto *SessActions = new QWidget;
  auto *SessActionsLayout = new QHBoxLayout(SessActions);
  ConfigureToolbarLayout(SessActionsLayout);
  SessActionsLayout->addWidget(SessLogoffBtn);
  SessActionsLayout->addWidget(SessDisconnectBtn);
  SessActionsLayout->addWidget(SessMessageBtn);
  SessActionsLayout->addWidget(SessRunBtn);
  SessActionsLayout->addWidget(SessRefreshBtn);
  SessActionsLayout->addStretch(1);
  BodyLabel *SessCount = nullptr;
  SessLayout->addWidget(CreateSectionHeader(
      "Session Inventory",
      "Interactive and service session visibility for the local system.",
      &SessCount));
  SessLayout->addWidget(SessActions);
  auto *SessTable =
      MakeTable({"Session", "State", "ProcessCount", "WinStation"});
  SessTable->setSelectionMode(QAbstractItemView::SingleSelection);
  SessTable->setSortingEnabled(true);
  SessTable->setTextElideMode(Qt::ElideRight);
  ConfigureHeader(SessTable);
  SessTable->verticalHeader()->setDefaultSectionSize(KCompactTableRowHeight);
  SessTable->horizontalHeader()->setSectionResizeMode(
      0, QHeaderView::ResizeToContents);
  SessTable->horizontalHeader()->setSectionResizeMode(
      1, QHeaderView::ResizeToContents);
  SessTable->horizontalHeader()->setSectionResizeMode(
      2, QHeaderView::ResizeToContents);
  SessTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
  SessTable->setContextMenuPolicy(Qt::CustomContextMenu);
  SessLayout->addWidget(SessTable, 1);
  TabSelector->addItem("Sessions");
  Pages->addWidget(SessTab);

  // Firewall 镙囩宸茬Щ闄わ细瑙勫垯鏋氢妇涓庣鐞嗙粺涓€鐢?Network 椤垫彁渚莅€?

  QObject::connect(TabSelector, &ComboBox::currentIndexChanged, Pages,
                   &QStackedWidget::setCurrentIndex);
  QObject::connect(Pages, &QStackedWidget::currentChanged, TabSelector,
                   &ComboBox::setCurrentIndex);
  TabSelector->setCurrentIndex(0);
  Pages->setCurrentIndex(0);
  QObject::connect(Pages, &QStackedWidget::currentChanged, RefreshController,
                   [RefreshController] { RefreshController->RequestRefresh(); });
  using TableRows = std::vector<QStringList>;
  auto TableSnapshots = std::make_shared<QHash<QTableWidget *, TableRows>>();
  const auto ApplyTableRows = [TableSnapshots](QTableWidget *Table,
                                              TableRows Rows,
                                              bool SessionIds = false) {
    const auto Previous = TableSnapshots->constFind(Table);
    if (Previous != TableSnapshots->cend() && Previous.value() == Rows)
      return;

    constexpr int RowIdentityRole = Qt::UserRole + 1;
    const auto *Current = Table->item(Table->currentRow(), 0);
    const QVariant SelectedKey =
        Current ? Current->data(RowIdentityRole) : QVariant();
    const bool Sorting = Table->isSortingEnabled();
    const bool Updates = Table->updatesEnabled();
    const QSignalBlocker Signals(Table);
    Table->setUpdatesEnabled(false);
    Table->setSortingEnabled(false);
    Table->setRowCount(static_cast<int>(Rows.size()));
    for (int Row = 0; Row < static_cast<int>(Rows.size()); ++Row) {
      const QStringList &Values = Rows[Row];
      for (int Column = 0; Column < Table->columnCount(); ++Column) {
        auto *Item = Table->item(Row, Column);
        const QString Text = Values.value(Column);
        if (!Item) {
          Item = new QTableWidgetItem(Text);
          Table->setItem(Row, Column, Item);
        } else if (Item->text() != Text) {
          Item->setText(Text);
        }
      }
      auto *First = Table->item(Row, 0);
      const QStringList Key = Values.mid(0, SessionIds ? 1 : 3);
      if (First->data(RowIdentityRole).toStringList() != Key)
        First->setData(RowIdentityRole, Key);
      if (SessionIds) {
        const qulonglong Id = Values.value(0).toULongLong();
        if (First->data(Qt::UserRole) != QVariant::fromValue(Id))
          First->setData(Qt::UserRole, Id);
      }
    }
    Table->setSortingEnabled(Sorting);
    if (SelectedKey.isValid()) {
      bool SelectionRestored = false;
      for (int Row = 0; Row < Table->rowCount(); ++Row) {
        if (Table->item(Row, 0)->data(RowIdentityRole) == SelectedKey) {
          Table->setCurrentCell(Row, 0);
          Table->selectRow(Row);
          SelectionRestored = true;
          break;
        }
      }
      if (!SelectionRestored) {
        Table->clearSelection();
        Table->setCurrentItem(nullptr);
      }
    }
    Table->setUpdatesEnabled(Updates);
    TableSnapshots->insert(Table, std::move(Rows));
  };
  const auto ApplyKernelControlView = [Page, KernelControlsUi, KernelControlCache]() {
    if (!KernelControlsUi->Table ||
        (KernelControlCache->Queried && !Page->isVisible()))
      return;
    const auto Hex = [](qulonglong Value) {
      return QString("0x%1").arg(Value, 0, 16).toUpper();
    };
    const auto DisplayControlField = [](const QString &Field) {
      static const QHash<QString, QString> Labels{
          {"Debug Hook", "Debug hook"},
          {"IsDebuggerEnabled", "Debugger presence"},
          {"DSE.CiOptionsAddress", "CI options address"},
          {"DSE.OriginalValue", "Original CI options"},
          {"DSE.CurrentValue", "Current CI options"},
          {"DSE.Status", "DSE state"},
      };
      return Labels.contains(Field) ? Labels.value(Field) : Field;
    };
    const auto StatusBrush = [](const QString &Value) {
      const QString V = Value.toLower();
      if (V.contains("unavailable") || V.contains("incomplete") ||
          V.contains("unresolved") || V.contains("failed") ||
          V.contains(" (!)"))
        return QBrush(QColor(190, 65, 65));
      if (V == "ok" || V == "restored" || V == "enabled" ||
          V == "installed (blocking)" || V == "true" || V == "active" ||
          V == "disabled" || V.startsWith("on "))
        return QBrush(QColor(38, 145, 92));
      return QBrush();
    };
    const auto SetRow = [KernelControlsUi, DisplayControlField, StatusBrush](
                            int Row, const QString &Field, const QString &Value,
                            const QString &Detail = QString()) {
      const bool IsControlField =
          Field.startsWith("DSE.") ||
          Field == "Debug Hook" || Field == "IsDebuggerEnabled";
      const QString DisplayField =
          IsControlField
              ? DisplayControlField(Field)
              : Field;
      auto *Table = KernelControlsUi->Table;
      if (Table->rowCount() <= Row)
        Table->setRowCount(Row + 1);
      const auto UpdateItem = [Table, Row](int Column, const QString &Text) {
        auto *Item = Table->item(Row, Column);
        if (!Item) {
          Item = new QTableWidgetItem(Text);
          Table->setItem(Row, Column, Item);
        } else if (Item->text() != Text) {
          Item->setText(Text);
        }
        return Item;
      };
      auto *FieldItem = UpdateItem(0, DisplayField);
      auto *ValueItem = UpdateItem(1, Value);
      auto *DetailItem = UpdateItem(2, Detail);
      const QVariant RawField = IsControlField ? QVariant(Field) : QVariant();
      if (FieldItem->data(Qt::UserRole) != RawField)
        FieldItem->setData(Qt::UserRole, RawField);
      const auto UpdateTooltip = [](QTableWidgetItem *Item,
                                    const QString &Text) {
        if (Item->toolTip() != Text)
          Item->setToolTip(Text);
      };
      UpdateTooltip(FieldItem, IsControlField
                                   ? QString("Raw field: %1").arg(Field)
                                   : QString());
      UpdateTooltip(ValueItem,
                    IsControlField
                        ? QString("Raw field: %1\nValue: %2\n%3")
                              .arg(Field, Value, Detail)
                        : QString());
      UpdateTooltip(DetailItem, Detail);
      QFont FieldFont = FieldItem->font();
      if (FieldFont.bold() != IsControlField) {
        FieldFont.setBold(IsControlField);
        FieldItem->setFont(FieldFont);
      }
      const QBrush Brush = IsControlField ? StatusBrush(Value) : QBrush();
      if (ValueItem->foreground() != Brush)
        ValueItem->setForeground(Brush);
      const int Height = Detail.contains('\n') ? KCompactTableRowHeight * 2
                                               : KCompactTableRowHeight;
      if (Table->rowHeight(Row) != Height)
        Table->setRowHeight(Row, Height);
    };
    KernelControlsUi->Table->setUpdatesEnabled(false);
    int NextRow = 0;
    AegisNT::SetLocalizedText(KernelControlsUi->Summary,
                             "Kernel control overview");

    if (!KernelControlCache->Queried) {
      KernelControlsUi->Table->setRowCount(1);
      SetRow(0, "Kernel state", "Loading...", "Reading kernel control state.");
      AegisNT::SetLocalizedText(KernelControlsUi->Detail,
                               "Loading kernel state...");
      KernelControlsUi->Table->setUpdatesEnabled(true);
      return;
    }

    if (KernelControlCache->DebugOk) {
      {
        // Debug 钟舵€佹寜鏂?ABI锛圚ookInstalled / IsDebuggerEnabled锛夋覆镆?
        const int Row = NextRow++;
        SetRow(Row, "Debug Hook",
               KernelControlCache->Debug.HookInstalled
                   ? "Installed (blocking)"
                   : "Not installed",
               QString("query status %1\ndebugger flag %2")
                   .arg(Hex(KernelControlCache->Debug.Status))
                   .arg(KernelControlCache->Debug.IsDebuggerEnabled ? "on"
                                                                      : "off"));
      }
      {
        const int Row = NextRow++;
        const QString DebuggerValueText =
            KernelControlCache->Debug.Status == 0
                ? (KernelControlCache->Debug.IsDebuggerEnabled
                       ? "1 (debugger present)"
                       : "0 (no debugger)")
                : QString("Query error %1")
                      .arg(KernelControlCache->Debug.Status);
        SetRow(Row, "IsDebuggerEnabled", DebuggerValueText,
               "Runtime debugger presence reported by the kernel query.");
      }
    } else {
      const int Row = NextRow++;
      SetRow(Row, "Debug Hook", "Unavailable",
             QString("Win32 error %1").arg(KernelControlCache->DebugError));
    }

    {
      const QString DseStateText =
          KernelControlCache->DseOk
              ? (KernelControlCache->Dse.CurrentValue ==
                         KernelControlCache->Dse.OriginalValue
                     ? "Restored"
                     : "Modified")
              : "Unavailable";
      const int Row0 = NextRow++;
      SetRow(Row0, "DSE.CiOptionsAddress",
             KernelControlCache->DseOk
                 ? Hex(KernelControlCache->Dse.CiOptionsAddress)
                 : "-");
      const int Row1 = NextRow++;
      SetRow(Row1, "DSE.OriginalValue",
             KernelControlCache->DseOk
                 ? Hex(KernelControlCache->Dse.OriginalValue)
                 : "-");
      const int Row2 = NextRow++;
      SetRow(Row2, "DSE.CurrentValue",
             KernelControlCache->DseOk
                 ? Hex(KernelControlCache->Dse.CurrentValue)
                 : "-");
      const int Row3 = NextRow++;
       SetRow(Row3, "DSE.Status", DseStateText,
             KernelControlCache->DseOk
                  ? QString("address %1\noriginal %2\ncurrent %3")
                        .arg(Hex(KernelControlCache->Dse.CiOptionsAddress))
                        .arg(Hex(KernelControlCache->Dse.OriginalValue))
                        .arg(Hex(KernelControlCache->Dse.CurrentValue))
                 : QString("Win32 error %1").arg(KernelControlCache->DseError));
    }

    const QString DebugStateText =
        !KernelControlCache->DebugOk
            ? "Unavailable"
            : (KernelControlCache->Debug.HookInstalled ? "Blocked"
                                                       : "Pass-through");
    // 鏌ヨ鎴愬姛鏄剧ず 0/1锛涘け璐ュ師鍥犱繚鐣欏湪鏄庣粏涓紝涓嶇敤闂彿鎺╃洊閿欒銆?
    const QString DbgEnabledText =
        !KernelControlCache->DebugOk || KernelControlCache->Debug.Status != 0
            ? "Unavailable"
            : (KernelControlCache->Debug.IsDebuggerEnabled ? "1" : "0");
    const QString DseStateText =
        !KernelControlCache->DseOk
            ? "Unavailable"
            : (KernelControlCache->Dse.CurrentValue ==
                       KernelControlCache->Dse.OriginalValue
                   ? "Restored"
                   : "Modified");
    // ZZKEEP0001930000ZZ 链条状态逐项成行，与 Debug / DSE 共用同一张表；
    // 没有快照时只留一行提示，避免整段文字撑高界面。
    if (!KernelControlCache->PgQueried) {
      const int Row = NextRow++;
      SetRow(Row, "PG chain", "Not queried",
             "Run PgChainStatus to read the PG chain counters.");
    } else if (!KernelControlCache->PgOk) {
      const int Row = NextRow++;
      SetRow(Row, "PG chain", "Unavailable",
             QString("Win32 error %1").arg(KernelControlCache->PgError));
    } else {
      for (const auto &PgRow : KernelInspectorPg::BuildRows(
               KernelControlCache->PgState, KernelControlCache->PgHooks)) {
        const int Row = NextRow++;
        SetRow(Row, PgRow.Field, PgRow.Value, PgRow.Detail);
      }
    }

    AegisNT::SetLocalizedText(KernelControlsUi->Detail,
        QString("Debug %1 | IsDebuggerEnabled %2 | DSE %3")
            .arg(DebugStateText, DbgEnabledText, DseStateText));
    if (KernelControlsUi->Table->rowCount() != NextRow)
      KernelControlsUi->Table->setRowCount(NextRow);
    KernelControlsUi->Table->setUpdatesEnabled(true);
  };
  const auto ApplyFilter = [Page, Pages, Search, State, KernelControlsUi,
                            SyncTable, SessTable] {
    if (!Page->isVisible())
      return;
    const QString Query = Search->text().trimmed();
    const int Section = Pages->currentIndex();
    QTableWidget *Table = Section == 0 ? KernelControlsUi->Table
                         : Section == 5 ? SyncTable
                         : Section == 6 ? SessTable
                         : Section > 0 && Section <= static_cast<int>(State->size())
                             ? (*State)[Section - 1].Table
                             : nullptr;
    if (!Table)
      return;
    Table->setUpdatesEnabled(false);
    for (int Row = 0; Row < Table->rowCount(); ++Row) {
      bool Matches = Query.isEmpty();
      if (!Matches) {
        QString RowText;
        for (int Column = 0; Column < Table->columnCount(); ++Column) {
          if (const auto *Item = Table->item(Row, Column))
            RowText += Item->text() + QLatin1Char(' ');
        }
        Matches = RowText.contains(Query, Qt::CaseInsensitive);
      }
      if (Table->isRowHidden(Row) == Matches)
        Table->setRowHidden(Row, !Matches);
    }
    Table->setUpdatesEnabled(true);
  };
  auto *FilterTimer = new QTimer(Page);
  FilterTimer->setSingleShot(true);
  FilterTimer->setInterval(120);
  QObject::connect(FilterTimer, &QTimer::timeout, Page, ApplyFilter);
  QObject::connect(Search, &QLineEdit::textChanged, FilterTimer,
                   [FilterTimer] { FilterTimer->start(); });
  QObject::connect(Pages, &QStackedWidget::currentChanged, Page,
                   [FilterTimer, ApplyFilter] {
                     FilterTimer->stop();
                     ApplyFilter();
                   });
  ApplyKernelControlView();
  ApplyFilter();
  const auto CurrentSessionId = [SessTable]() -> std::optional<ULONG> {
    const int Row = SessTable->currentRow();
    if (Row < 0)
      return std::nullopt;
    QTableWidgetItem *Item = SessTable->item(Row, 0);
    if (!Item)
      return std::nullopt;
    bool Ok = false;
    const qulonglong Value = Item->data(Qt::UserRole).toULongLong(&Ok);
    if (Ok && Value <= std::numeric_limits<ULONG>::max())
      return static_cast<ULONG>(Value);
    const qulonglong Parsed = Item->text().trimmed().toULongLong(&Ok, 10);
    if (!Ok || Parsed > std::numeric_limits<ULONG>::max())
      return std::nullopt;
    return static_cast<ULONG>(Parsed);
  };
  const auto CurrentSessionState = [SessTable]() -> QString {
    const int Row = SessTable->currentRow();
    if (Row < 0)
      return QString();
    QTableWidgetItem *Item = SessTable->item(Row, 1);
    return Item ? Item->text().trimmed() : QString();
  };
  const auto RefreshSessionActionState = [Refresh, CurrentSessionId, CurrentSessionState,
                                          SessLogoffBtn, SessDisconnectBtn,
                                          SessMessageBtn, SessRunBtn]() {
    const std::optional<ULONG> SessionId = CurrentSessionId();
    const bool HasSession = Refresh->isEnabled() && SessionId.has_value();
    const bool IsInteractiveSession = HasSession && SessionId.value() != 0;
    const QString StateText = CurrentSessionState();
    const bool CanDisconnect =
        IsInteractiveSession &&
        !StateText.contains("Disconnected", Qt::CaseInsensitive) &&
        !StateText.contains("Down", Qt::CaseInsensitive) &&
        !StateText.contains("Reset", Qt::CaseInsensitive);
    SessLogoffBtn->setEnabled(IsInteractiveSession);
    SessDisconnectBtn->setEnabled(CanDisconnect);
    SessMessageBtn->setEnabled(IsInteractiveSession);
    SessRunBtn->setEnabled(IsInteractiveSession);
  };
  const auto SetKernelControlButtonsEnabled = [KernelControlsUi](bool Enabled) {
    KernelControlsUi->EnableDebug->setEnabled(Enabled);
    KernelControlsUi->DisableDebug->setEnabled(Enabled);
    KernelControlsUi->DisableDse->setEnabled(Enabled);
    KernelControlsUi->RestoreDse->setEnabled(Enabled);
    KernelControlsUi->EnablePgChain->setEnabled(Enabled);
    KernelControlsUi->PgChainStatus->setEnabled(Enabled);
    KernelControlsUi->TriggerPatchGuard->setEnabled(Enabled);
  };
  QObject::connect(
      Refresh, &QPushButton::clicked, Page,
      [Page, Pages, Refresh, Status, LoadStatus, Loading, State,
       KernelControlCache, ApplyKernelControlView, ApplyTableRows, ApplyFilter,
       SyncTable, SyncCount, SessTable, SessCount, SessLogoffBtn,
       SessDisconnectBtn, SessMessageBtn, SessRunBtn, SessRefreshBtn,
       RefreshSessionActionState, SetKernelControlButtonsEnabled,
       RefreshController] {
        if (!Refresh->isEnabled() || !Page->isVisible())
          return;
        const int Section = Pages->currentIndex();
        static const QStringList SectionNames{
            "Kernel Controls", "MiniFilters", "WFP", "NDIS", "Security",
            "Sync Objects", "Sessions"};
        const QString SectionTitle = SectionNames.value(Section);
        DWORD Ioctl = 0;
        QString Path;
        if (Section > 0 && Section <= static_cast<int>(State->size())) {
          Ioctl = (*State)[Section - 1].Ioctl;
          Path = (*State)[Section - 1].Path;
        }
        const auto Token = RefreshController->BeginRefresh();
        Refresh->setEnabled(false);
        SetKernelControlButtonsEnabled(false);
        SessLogoffBtn->setEnabled(false);
        SessDisconnectBtn->setEnabled(false);
        SessMessageBtn->setEnabled(false);
        SessRunBtn->setEnabled(false);
        SessRefreshBtn->setEnabled(false);
        AegisNT::SetLocalizedText(Refresh, "Refreshing...");
        AegisNT::SetLocalizedText(Status, "Reading kernel inventory...");
        AegisNT::SetLocalizedText(
            LoadStatus, QString("Refreshing %1...").arg(SectionTitle));
        Loading->show();
        Loading->start();
        QPointer<QWidget> SafePage(Page);
        const bool Started = AegisNT::StartBackgroundWork(
            [SafePage, Refresh, Status, LoadStatus, Loading, State,
             KernelControlCache, ApplyKernelControlView, ApplyTableRows,
             ApplyFilter, SyncTable, SyncCount, SessTable, SessCount,
             SessRefreshBtn, RefreshSessionActionState,
             SetKernelControlButtonsEnabled, RefreshController, Section,
             SectionTitle, Ioctl, Path, Token] {
          struct Snapshot {
            KernelControlState Kernel;
            INVENTORY_LIST_HEADER Header{};
            std::vector<INVENTORY_RECORD> Records;
            KernelInspectorData::SyncEntries Sync;
            KernelInspectorData::SessionEntries Sessions;
            bool QueryOk = false;
            DWORD Error = ERROR_SUCCESS;
          };
          Snapshot Result;
          const auto Cancelled = [&Token] {
            return KernelInspectorRefresh::IsCancelled(Token);
          };
          if (!Cancelled() && Section == 0) {
            Result.Kernel.DebugOk = QueryDebugState(&Result.Kernel.Debug);
            Result.Kernel.DebugError = G_LastAegisCoreError;
            if (!Cancelled()) {
              Result.Kernel.DseOk = QueryDse(&Result.Kernel.Dse);
              Result.Kernel.DseError = G_LastAegisCoreError;
            }
            Result.Kernel.Queried = true;
            Result.QueryOk = Result.Kernel.DebugOk && Result.Kernel.DseOk;
          } else if (!Cancelled() && Ioctl != 0) {
            INVENTORY_QUERY_INPUT Request{};
            if (!Path.isEmpty())
              wcsncpy_s(Request.Path, Path.toStdWString().c_str(), _TRUNCATE);
            Result.QueryOk = QueryInspectorRecords(
                Ioctl, Request, Result.Records, Result.Header, Token);
            Result.Error = G_LastAegisCoreError;
          } else if (!Cancelled() && Section == 5) {
            BYTE Buffer[65536] = {};
            ULONG Returned = 0;
            if (EnumSyncObjectsKernel(Buffer, sizeof(Buffer), &Returned) &&
                Returned <= sizeof(Buffer)) {
              Result.QueryOk = KernelInspectorData::ParseSyncObjects(
                  Buffer, Returned, Result.Sync);
            }
            if (!Cancelled()) {
              // Keep the current session's namespace as well as global data.
              Result.QueryOk = EnumerateSyncObjectsFallback(Result.Sync) ||
                               Result.QueryOk;
              KernelInspectorData::DeduplicateSyncObjects(Result.Sync);
            }
          } else if (!Cancelled() && Section == 6) {
            Result.QueryOk = EnumerateSessionsFallback(Result.Sessions);
            if (!Result.QueryOk && !Cancelled()) {
              BYTE Buffer[KernelInspectorData::SessionBufferBytes] = {};
              ULONG Returned = 0;
              if (EnumSessions(Buffer, sizeof(Buffer), &Returned) &&
                  Returned <= sizeof(Buffer)) {
                Result.QueryOk = KernelInspectorData::ParseProcessSessions(
                    Buffer, Returned, Result.Sessions);
              }
            }
          }

          QMetaObject::invokeMethod(
              qApp,
              [SafePage, Refresh, Status, LoadStatus, Loading, State,
               KernelControlCache, ApplyKernelControlView, ApplyTableRows,
               ApplyFilter, SyncTable, SyncCount, SessTable, SessCount,
               SessRefreshBtn, RefreshSessionActionState,
               SetKernelControlButtonsEnabled, RefreshController, Section,
               SectionTitle, Token, Result = std::move(Result)]() mutable {
                if (!SafePage)
                  return;
                Loading->stop();
                Loading->hide();
                Refresh->setEnabled(true);
                SessRefreshBtn->setEnabled(true);
                SetKernelControlButtonsEnabled(true);
                AegisNT::SetLocalizedText(Refresh, "Refresh");
                if (KernelInspectorRefresh::IsCancelled(Token) ||
                    !SafePage->isVisible()) {
                  RefreshSessionActionState();
                  // Show/currentChanged requests remain coalesced. Do not
                  // publish stale rows or translated labels for hidden pages.
                  if (SafePage->isVisible())
                    RefreshController->RequestRefresh();
                  return;
                }

                const auto Hex = [](qulonglong Value) {
                  return QString("0x%1").arg(Value, 0, 16).toUpper();
                };
                const auto SourceName = [](ULONG Source) {
                  static const std::array<const char *, 10> Names{
                      "Unknown", "Public API", "System Info", "Object Manager",
                      "Registry", "Process Environment", "Memory Map",
                      "Version Profile", "Signature Scan", "Cross-view"};
                  return Source < Names.size()
                             ? QString::fromLatin1(Names[Source])
                             : QString("Source %1").arg(Source);
                };
                const auto ConfidenceName = [](ULONG Confidence) {
                  static const std::array<const char *, 4> Names{
                      "Unavailable", "Low", "Medium", "High"};
                  return Confidence < Names.size()
                             ? QString::fromLatin1(Names[Confidence])
                             : QString("Level %1").arg(Confidence);
                };
                QString ResultCount;
                if (Section == 0) {
                  // 刷新只更新 Debug/DSE；ZZKEEP0001970000ZZ 快照由 ZZKEEP0001970001ZZ 独立写入，
                  // 不能被普通刷新清掉。
                  const KernelControlState Previous = *KernelControlCache;
                  *KernelControlCache = Result.Kernel;
                  KernelControlCache->PgQueried = Previous.PgQueried;
                  KernelControlCache->PgOk = Previous.PgOk;
                  KernelControlCache->PgError = Previous.PgError;
                  KernelControlCache->PgState = Previous.PgState;
                  KernelControlCache->PgHooks = Previous.PgHooks;
                  ApplyKernelControlView();
                  ResultCount = "Kernel control overview";
                } else if (Section > 0 &&
                           Section <= static_cast<int>(State->size())) {
                  TableRows Rows;
                  Rows.reserve(Result.Records.size());
                  for (const auto &Record : Result.Records) {
                    const QString PathText = QString::fromWCharArray(Record.Path);
                    const QString DetailText =
                        QString::fromWCharArray(Record.Detail);
                    const QString Detail = PathText.isEmpty()
                        ? DetailText
                        : DetailText.isEmpty() ? PathText
                                               : PathText + " | " + DetailText;
                    ULONG64 Address = Record.Address;
                    if (Address == 0) {
                      for (const ULONG64 Value : Record.Value) {
                        if (Value != 0) {
                          Address = Value;
                          break;
                        }
                      }
                    }
                    QString SizeOrValue = "-";
                    if (Record.SizeBytes != 0)
                      SizeOrValue = QLocale().toString(
                                        static_cast<qulonglong>(Record.SizeBytes)) +
                                    " B";
                    else if (Record.Value[0] != 0)
                      SizeOrValue = Hex(Record.Value[0]);
                    else if (Record.Value[1] != 0)
                      SizeOrValue = Hex(Record.Value[1]);
                    Rows.push_back({QString::fromWCharArray(Record.Name),
                                    QString::fromWCharArray(Record.TypeName),
                                    Address != 0 ? Hex(Address) : QString("-"),
                                    SizeOrValue, Detail,
                                    SourceName(Record.Source),
                                    ConfidenceName(Record.Confidence),
                                    Record.Status == 0
                                        ? QString("Success")
                                        : Hex(static_cast<quint32>(Record.Status))});
                  }
                  if (Rows.empty()) {
                    Rows.push_back({Result.QueryOk ? "No records" : "Unavailable",
                                    "", "", "", "", "", "",
                                    Result.QueryOk
                                        ? QString("Success")
                                        : QString("Win32 error %1").arg(Result.Error)});
                  }
                  ApplyTableRows((*State)[Section - 1].Table, std::move(Rows));
                  ResultCount = QString("%1 record%2")
                                    .arg(Result.Records.size())
                                    .arg(Result.Records.size() == 1 ? "" : "s");
                  AegisNT::SetLocalizedText((*State)[Section - 1].Count,
                                           ResultCount);
                } else if (Section == 5) {
                  TableRows Rows;
                  Rows.reserve(Result.Sync.size());
                  for (const auto &[Name, Type, Dir] : Result.Sync)
                    Rows.push_back({Name, Type, Dir == 0 ? "Global" : "Session", ""});
                  ApplyTableRows(SyncTable, std::move(Rows));
                  ResultCount = QString("%1 objects").arg(Result.Sync.size());
                  AegisNT::SetLocalizedText(SyncCount, ResultCount);
                } else if (Section == 6) {
                  TableRows Rows;
                  Rows.reserve(Result.Sessions.size());
                  for (const auto &[Id, State, Processes, Station] : Result.Sessions)
                    Rows.push_back({QString::number(Id),
                                    State == (std::numeric_limits<ULONG>::max)()
                                        ? QString("Unavailable")
                                        : SessionStateText(State),
                                    QString::number(Processes), Station});
                  ApplyTableRows(SessTable, std::move(Rows), true);
                  ResultCount = QString("%1 sessions").arg(Result.Sessions.size());
                  AegisNT::SetLocalizedText(SessCount, ResultCount);
                  if (SessTable->rowCount() > 0 && SessTable->currentRow() < 0)
                    SessTable->selectRow(0);
                }
                ApplyFilter();
                RefreshSessionActionState();
                AegisNT::SetLocalizedText(Status, ResultCount);
                const bool Retrying =
                    RefreshController->RefreshCompleted(!Result.QueryOk);
                AegisNT::SetLocalizedText(
                    LoadStatus,
                    Retrying
                        ? QString("Some records are unavailable; retrying automatically...")
                        : !Result.QueryOk
                              ? QString("Some records are unavailable. See the reported errors.")
                              : QString("%1 is up to date.").arg(SectionTitle));
              },
              Qt::QueuedConnection);
        });
        if (!Started) {
          Loading->stop();
          Loading->hide();
          Refresh->setEnabled(true);
          SessRefreshBtn->setEnabled(true);
          SetKernelControlButtonsEnabled(true);
          RefreshSessionActionState();
          AegisNT::SetLocalizedText(Refresh, "Refresh");
          AegisNT::SetLocalizedText(Status, "Refresh failed");
          AegisNT::SetLocalizedText(LoadStatus, "Start failed");
        }
      });
  QObject::connect(
      SessTable, &QTableWidget::itemSelectionChanged, Page,
      [RefreshSessionActionState] { RefreshSessionActionState(); });
  QObject::connect(SessRefreshBtn, &QPushButton::clicked, Page, [Refresh] {
    QTimer::singleShot(0, Refresh, &QPushButton::click);
  });
  QObject::connect(
      SessLogoffBtn, &QPushButton::clicked, Page,
      [Page, Refresh, CurrentSessionId] {
        const std::optional<ULONG> SessionId = CurrentSessionId();
        if (!SessionId.has_value() || SessionId.value() == 0) {
          ShowWarningNotice(Page, "Kernel Inspector",
                            "Select an interactive session first.");
          return;
        }

        auto *Dialog = new MessageBoxBase(Page->window());
        Dialog->viewLayout()->setContentsMargins(28, 26, 28, 32);
        Dialog->setAttribute(Qt::WA_DeleteOnClose);
        Dialog->viewLayout()->addWidget(
            MakeLabel("Log off session", 18, KTextPrimary, QFont::DemiBold));
        Dialog->viewLayout()->addWidget(
            MakeLabel(QString("Log off session %1? This will terminate that "
                              "user's session processes.")
                          .arg(SessionId.value()),
                      11, KTextMuted));
        AegisNT::SetLocalizedText(Dialog->yesButton(), "Logoff");
        AegisNT::SetLocalizedText(Dialog->cancelButton(), "Cancel");
        QObject::connect(
            Dialog->yesButton(), &QPushButton::clicked, Dialog,
            [Page, Dialog, Refresh, SessionId] {
              if (!LogoffSession(SessionId.value())) {
                ShowErrorNotice(
                    Page, "Kernel Inspector",
                    QString("Unable to log off session %1 (error %2).")
                        .arg(SessionId.value())
                        .arg(G_LastAegisCoreError));
                return;
              }
              Dialog->accept();
              ShowSuccessNotice(Page, "Kernel Inspector",
                                QString("Session %1 logoff requested.")
                                    .arg(SessionId.value()));
              QTimer::singleShot(0, Refresh, &QPushButton::click);
            });
        QObject::connect(Dialog->cancelButton(), &QPushButton::clicked, Dialog,
                         &QDialog::reject);
        Dialog->show();
      });
  QObject::connect(
      SessDisconnectBtn, &QPushButton::clicked, Page,
      [Page, Refresh, CurrentSessionId] {
        const std::optional<ULONG> SessionId = CurrentSessionId();
        if (!SessionId.has_value() || SessionId.value() == 0) {
          ShowWarningNotice(Page, "Kernel Inspector",
                            "Select an interactive session first.");
          return;
        }

        auto *Dialog = new MessageBoxBase(Page->window());
        Dialog->viewLayout()->setContentsMargins(28, 26, 28, 32);
        Dialog->setAttribute(Qt::WA_DeleteOnClose);
        Dialog->viewLayout()->addWidget(
            MakeLabel("Disconnect session", 18, KTextPrimary, QFont::DemiBold));
        Dialog->viewLayout()->addWidget(
            MakeLabel(QString("Disconnect session %1 and keep its apps running "
                              "in the background.")
                          .arg(SessionId.value()),
                      11, KTextMuted));
        AegisNT::SetLocalizedText(Dialog->yesButton(), "Disconnect");
        AegisNT::SetLocalizedText(Dialog->cancelButton(), "Cancel");
        QObject::connect(
            Dialog->yesButton(), &QPushButton::clicked, Dialog,
            [Page, Dialog, Refresh, SessionId] {
              if (!DisconnectSessionFallback(SessionId.value())) {
                ShowErrorNotice(
                    Page, "Kernel Inspector",
                    QString("Unable to disconnect session %1.\n%2")
                        .arg(SessionId.value())
                        .arg(DescribeWin32ErrorMessage(GetLastError())));
                return;
              }
              Dialog->accept();
              ShowSuccessNotice(
                  Page, "Kernel Inspector",
                  QString("Session %1 disconnected.").arg(SessionId.value()));
              QTimer::singleShot(0, Refresh, &QPushButton::click);
            });
        QObject::connect(Dialog->cancelButton(), &QPushButton::clicked, Dialog,
                         &QDialog::reject);
        Dialog->show();
      });
  QObject::connect(
      SessMessageBtn, &QPushButton::clicked, Page, [Page, CurrentSessionId] {
        const std::optional<ULONG> SessionId = CurrentSessionId();
        if (!SessionId.has_value() || SessionId.value() == 0) {
          ShowWarningNotice(Page, "Kernel Inspector",
                            "Select an interactive session first.");
          return;
        }

        auto *Dialog = new MessageBoxBase(Page->window());
        Dialog->viewLayout()->setContentsMargins(28, 26, 28, 32);
        Dialog->setAttribute(Qt::WA_DeleteOnClose);
        auto *TitleEdit = new LineEdit;
        TitleEdit->setPlaceholderText("Message title");
        TitleEdit->setText("Kernel Inspector");
        auto *BodyEdit = new PlainTextEdit;
        BodyEdit->setPlaceholderText("Message text");
        BodyEdit->setMinimumHeight(120);
        auto *StyleCombo = new ComboBox;
        StyleCombo->addItems({"Information", "Warning", "Error", "Question"});
        auto *TimeoutEdit = new LineEdit;
        TimeoutEdit->setPlaceholderText("Timeout seconds");
        TimeoutEdit->setText("30");
        auto *WaitCheck = new CheckBox("Wait for user response");
        Dialog->viewLayout()->addWidget(MakeLabel(
            "Send session message", 18, KTextPrimary, QFont::DemiBold));
        Dialog->viewLayout()->addWidget(
            MakeLabel(QString("Deliver a popup message to session %1.")
                          .arg(SessionId.value()),
                      11, KTextMuted));
        Dialog->viewLayout()->addWidget(TitleEdit);
        Dialog->viewLayout()->addWidget(BodyEdit);
        Dialog->viewLayout()->addWidget(StyleCombo);
        Dialog->viewLayout()->addWidget(TimeoutEdit);
        Dialog->viewLayout()->addWidget(WaitCheck);
        AegisNT::SetLocalizedText(Dialog->yesButton(), "Send");
        AegisNT::SetLocalizedText(Dialog->cancelButton(), "Cancel");
        QObject::connect(
            Dialog->yesButton(), &QPushButton::clicked, Dialog,
            [Page, Dialog, SessionId, TitleEdit, BodyEdit, StyleCombo,
             TimeoutEdit, WaitCheck] {
              const QString Title = TitleEdit->text().trimmed();
              const QString Body = BodyEdit->toPlainText().trimmed();
              bool TimeoutOk = false;
              const ULONG TimeoutSeconds =
                  TimeoutEdit->text().trimmed().toULong(&TimeoutOk, 10);
              if (Title.isEmpty() || Body.isEmpty()) {
                ShowWarningNotice(Page, "Kernel Inspector",
                                  "Enter both a title and message text.");
                return;
              }
              if (!TimeoutOk || TimeoutSeconds == 0) {
                ShowWarningNotice(Page, "Kernel Inspector",
                                  "Enter a valid timeout in seconds.");
                return;
              }

              UINT Style = MB_OK | MB_TOPMOST;
              switch (StyleCombo->currentIndex()) {
              case 1:
                Style |= MB_ICONWARNING;
                break;
              case 2:
                Style |= MB_ICONERROR;
                break;
              case 3:
                Style |= MB_ICONQUESTION;
                break;
              default:
                Style |= MB_ICONINFORMATION;
                break;
              }

              DWORD Response = 0;
              if (!SendSessionMessageFallback(
                      SessionId.value(), Title, Body, Style, TimeoutSeconds,
                      WaitCheck->isChecked(), &Response)) {
                ShowErrorNotice(
                    Page, "Kernel Inspector",
                    QString("Unable to send a message to session %1.\n%2")
                        .arg(SessionId.value())
                        .arg(DescribeWin32ErrorMessage(GetLastError())));
                return;
              }

              Dialog->accept();
              const QString ResponseText =
                  WaitCheck->isChecked()
                      ? QString(" Response=%1.").arg(Response)
                      : QString();
              ShowSuccessNotice(Page, "Kernel Inspector",
                                QString("Message sent to session %1.%2")
                                    .arg(SessionId.value())
                                    .arg(ResponseText));
            });
        QObject::connect(Dialog->cancelButton(), &QPushButton::clicked, Dialog,
                         &QDialog::reject);
        Dialog->show();
      });
  QObject::connect(
      SessRunBtn, &QPushButton::clicked, Page,
      [Page, Refresh, CurrentSessionId] {
        const std::optional<ULONG> SessionId = CurrentSessionId();
        if (!SessionId.has_value() || SessionId.value() == 0) {
          ShowWarningNotice(Page, "Kernel Inspector",
                            "Select an interactive session first.");
          return;
        }

        auto *Dialog = new MessageBoxBase(Page->window());
        Dialog->viewLayout()->setContentsMargins(28, 26, 28, 32);
        Dialog->setAttribute(Qt::WA_DeleteOnClose);
        auto *ExecutableEdit = new LineEdit;
        ExecutableEdit->setPlaceholderText("Select an executable");
        auto *ArgumentsEdit = new LineEdit;
        ArgumentsEdit->setPlaceholderText("Optional arguments");
        auto *ShowWindowCheck = new CheckBox("Show window");
        ShowWindowCheck->setChecked(true);
        auto *BrowseButton = MakeButton("Browse");
        auto *Row = new QWidget;
        auto *RowLayout = new QHBoxLayout(Row);
        ConfigureToolbarLayout(RowLayout);
        RowLayout->addWidget(ExecutableEdit, 1);
        RowLayout->addWidget(BrowseButton);
        Dialog->viewLayout()->addWidget(
            MakeLabel("Run in session", 18, KTextPrimary, QFont::DemiBold));
        Dialog->viewLayout()->addWidget(MakeLabel(
            QString("Launch a process with the user token from session %1.")
                .arg(SessionId.value()),
            11, KTextMuted));
        Dialog->viewLayout()->addWidget(Row);
        Dialog->viewLayout()->addWidget(ArgumentsEdit);
        Dialog->viewLayout()->addWidget(ShowWindowCheck);
        AegisNT::SetLocalizedText(Dialog->yesButton(), "Run");
        AegisNT::SetLocalizedText(Dialog->cancelButton(), "Cancel");
        QObject::connect(BrowseButton, &QPushButton::clicked, Dialog,
                         [Dialog, ExecutableEdit] {
                           const QString Path = FluentFileDialog::getOpenFileName(
                               Dialog, "Select executable", QString(),
                               "Executable files (*.exe);;All files (*.*)");
                           if (!Path.isEmpty())
                             ExecutableEdit->setText(
                                 QDir::toNativeSeparators(Path));
                         });
        QObject::connect(
            Dialog->yesButton(), &QPushButton::clicked, Dialog,
            [Page, Dialog, Refresh, SessionId, ExecutableEdit, ArgumentsEdit,
             ShowWindowCheck] {
              const QString Path = ExecutableEdit->text().trimmed();
              if (Path.isEmpty() || !QFileInfo::exists(Path)) {
                ShowWarningNotice(Page, "Kernel Inspector",
                                  "Select an existing executable file.");
                return;
              }

              DWORD ProcessId = 0;
              if (!LaunchProcessInSession(
                      SessionId.value(), Path, ArgumentsEdit->text(),
                      ShowWindowCheck->isChecked(), &ProcessId)) {
                ShowErrorNotice(
                    Page, "Kernel Inspector",
                    QString("Unable to launch the process in session %1.\n%2")
                        .arg(SessionId.value())
                        .arg(DescribeWin32ErrorMessage(GetLastError())));
                return;
              }

              Dialog->accept();
              ShowSuccessNotice(
                  Page, "Kernel Inspector",
                  QString("Process launched in session %1 with PID %2.")
                      .arg(SessionId.value())
                      .arg(ProcessId));
              QTimer::singleShot(0, Refresh, &QPushButton::click);
            });
        QObject::connect(Dialog->cancelButton(), &QPushButton::clicked, Dialog,
                         &QDialog::reject);
        Dialog->show();
      });
  const auto RunKernelControlAction = [Page, Refresh, Status, LoadStatus,
                                       Loading, SetKernelControlButtonsEnabled](
                                          const QString &BusyText,
                                          const QString &ActionName,
                                          std::function<bool()> Action) {
    SetKernelControlButtonsEnabled(false);
    Refresh->setEnabled(false);
    AegisNT::SetLocalizedText(Status, BusyText);
    AegisNT::SetLocalizedText(LoadStatus,
        "Applying kernel control change and waiting for refresh...");
    Loading->show();
    Loading->start();
    QPointer<QWidget> SafePage(Page);
    AegisNT::StartBackgroundWork([SafePage, Refresh, Status, LoadStatus, Loading,
                 SetKernelControlButtonsEnabled, ActionName,
                 Action = std::move(Action)]() mutable {
      const bool Success = Action();
      const DWORD ErrorCode = G_LastAegisCoreError;
      QMetaObject::invokeMethod(
          qApp,
          [SafePage, Refresh, Status, LoadStatus, Loading,
           SetKernelControlButtonsEnabled, Success, ErrorCode, ActionName] {
            if (!SafePage)
              return;
            Loading->stop();
            Loading->hide();
            Refresh->setEnabled(true);
            SetKernelControlButtonsEnabled(true);
            if (!Success) {
              AegisNT::SetLocalizedText(
                  Status, QString("%1 failed").arg(ActionName));
              AegisNT::SetLocalizedText(LoadStatus,
                  "Kernel control action failed. Review the driver error and retry if appropriate.");
              ShowErrorNotice(SafePage, "Kernel Inspector",
                              QString("%1 failed (error %2).").arg(ActionName).arg(ErrorCode));
            } else {
              AegisNT::SetLocalizedText(LoadStatus,
                  "Kernel control action completed. Refreshing inventory...");
              ShowSuccessNotice(SafePage, "Kernel Inspector",
                                QString("%1 completed.").arg(ActionName));
              QTimer::singleShot(0, Refresh, &QPushButton::click);
            }
          },
          Qt::QueuedConnection);
    });
  };
  /* ZZKEEP0001980000ZZ chain status: one state snapshot plus each hook's resolve/validate result.
     Every counter becomes its own table row and is never folded into one
     "disabled" bit. The status bar keeps a one-line summary instead of the
     former multi-line dump. */
  const auto RunPgChainStatus = [Page, Status, Loading, Pages, ApplyFilter,
                                 KernelControlCache, ApplyKernelControlView,
                                 SetKernelControlButtonsEnabled]() {
    SetKernelControlButtonsEnabled(false);
    AegisNT::SetLocalizedText(Status, "Querying PG chain...");
    Loading->show();
    Loading->start();
    QPointer<QWidget> SafePage(Page);
    AegisNT::StartBackgroundWork([SafePage, Status, Loading, Pages, ApplyFilter,
                                  KernelControlCache, ApplyKernelControlView,
                                  SetKernelControlButtonsEnabled] {
      PG_STATE_OUTPUT State{};
      PG_HOOK_STATE_OUTPUT Hooks{};
      const bool StateOk = QueryPatchGuardState(&State);
      const bool HooksOk = QueryPatchGuardHooks(&Hooks);
      const DWORD ErrorCode = G_LastAegisCoreError;
      QMetaObject::invokeMethod(
          qApp,
          [SafePage, Status, Loading, Pages, ApplyFilter, KernelControlCache,
           ApplyKernelControlView, SetKernelControlButtonsEnabled, StateOk,
           HooksOk, ErrorCode, State, Hooks] {
            if (!SafePage)
              return;
            Loading->stop();
            Loading->hide();
            SetKernelControlButtonsEnabled(true);
            if (!StateOk || !HooksOk) {
              AegisNT::SetLocalizedText(Status, "PgChainStatus failed");
              ShowErrorNotice(SafePage, "Kernel Inspector",
                              QString("PgChainStatus failed (error %1).")
                                  .arg(ErrorCode));
              return;
            }
            KernelControlCache->PgQueried = true;
            KernelControlCache->PgOk = true;
            KernelControlCache->PgError = ERROR_SUCCESS;
            KernelControlCache->PgState = State;
            KernelControlCache->PgHooks = Hooks;
            // Rows live in the Kernel Controls table; switch to that section
            // so the counters are visible without another click.
            if (Pages->currentIndex() != 0)
              Pages->setCurrentIndex(0);
            ApplyKernelControlView();
            ApplyFilter();
            AegisNT::SetLocalizedText(
                Status,
                QString("PG chain state | hooks %1 | pages %2 | NX %3")
                    .arg(State.HooksInstalled ? "Installed" : "Not installed",
                         State.PagesTracked ? "Tracked" : "Not tracked",
                         State.PagesMarkedNx ? "Applied" : "Off"));
            ShowSuccessNotice(SafePage, "Kernel Inspector",
                              "PgChainStatus completed.");
          },
          Qt::QueuedConnection);
    });
  };
  const auto RunPatchGuardTrigger = [Page, Refresh, Status, LoadStatus, Loading,
                                     SetKernelControlButtonsEnabled]() {
    SetKernelControlButtonsEnabled(false);
    Refresh->setEnabled(false);
    AegisNT::SetLocalizedText(Status, "Triggering PatchGuard...");
    AegisNT::SetLocalizedText(LoadStatus,
        "Sending PatchGuard trigger request and waiting for completion...");
    Loading->show();
    Loading->start();
    QPointer<QWidget> SafePage(Page);
    AegisNT::StartBackgroundWork([SafePage, Refresh, Status, LoadStatus, Loading,
                 SetKernelControlButtonsEnabled] {
      IDT_LIMIT_OUTPUT IdtOut{};
      const bool Success = SetIdtLimit();
      const DWORD ErrorCode = G_LastAegisCoreError;
      QMetaObject::invokeMethod(
          qApp,
          [SafePage, Refresh, Status, LoadStatus, Loading,
           SetKernelControlButtonsEnabled, Success, ErrorCode] {
            if (!SafePage)
              return;
            Loading->stop();
            Loading->hide();
            Refresh->setEnabled(true);
            SetKernelControlButtonsEnabled(true);
            if (!Success) {
              AegisNT::SetLocalizedText(Status, "TriggerPatchGuard failed");
              AegisNT::SetLocalizedText(
                  LoadStatus, "PatchGuard trigger failed. Inspect the "
                              "reported driver error.");
              ShowErrorNotice(SafePage, "Kernel Inspector",
                              QString("TriggerPatchGuard failed (error %1).")
                                  .arg(ErrorCode));
              return;
            }
            AegisNT::SetLocalizedText(LoadStatus,
                "PatchGuard trigger completed. Refreshing kernel state...");
            ShowSuccessNotice(SafePage, "Kernel Inspector",
                              "TriggerPatchGuard completed.");
            QTimer::singleShot(0, Refresh, &QPushButton::click);
          },
          Qt::QueuedConnection);
    });
  };
  QObject::connect(KernelControlsUi->EnableDebug, &QPushButton::clicked, Page,
                   [RunKernelControlAction] {
                     RunKernelControlAction("Enabling kernel debug...",
                                            "EnableDebug",
                                            [] { return EnableDebug(); });
                   });
  QObject::connect(KernelControlsUi->DisableDebug, &QPushButton::clicked, Page,
                   [RunKernelControlAction] {
                     RunKernelControlAction("Disabling kernel debug...",
                                            "DisableDebug",
                                            [] { return DisableDebug(); });
                   });
  QObject::connect(KernelControlsUi->DisableDse, &QPushButton::clicked, Page,
                   [RunKernelControlAction] {
                     RunKernelControlAction("Disabling DSE...", "DisableDse",
                                            [] { return DisableDse(); });
                   });
  QObject::connect(KernelControlsUi->RestoreDse, &QPushButton::clicked, Page,
                   [RunKernelControlAction] {
                     RunKernelControlAction("Restoring DSE...", "RestoreDse",
                                            [] { return RestoreDse(); });
                   });
  QObject::connect(KernelControlsUi->EnablePgChain, &QPushButton::clicked, Page,
                   [RunKernelControlAction] {
                     RunKernelControlAction(
                         "Enabling PG chain...", "EnablePgChain",
                         [] { return EnablePatchGuardChain(PG_PROT_MODE_CANDIDATE); });
                   });
  QObject::connect(KernelControlsUi->PgChainStatus, &QPushButton::clicked, Page,
                   [RunPgChainStatus] { RunPgChainStatus(); });
  QObject::connect(KernelControlsUi->TriggerPatchGuard, &QPushButton::clicked,
                   Page, [RunPatchGuardTrigger] { RunPatchGuardTrigger(); });
  QObject::connect(
      SessTable, &QWidget::customContextMenuRequested, Page,
      [Page, SessTable, SessLogoffBtn, SessDisconnectBtn, SessMessageBtn,
       SessRunBtn, SessRefreshBtn](const QPoint &Position) {
        const QModelIndex Index = SessTable->indexAt(Position);
        if (!Index.isValid())
          return;
        auto *Menu = new RoundMenu(QString(), Page);
        auto *LogoffAction = new QAction("Logoff session", Menu);
        auto *DisconnectAction = new QAction("Disconnect session", Menu);
        auto *MessageAction = new QAction("Send message", Menu);
        auto *RunAction = new QAction("Run in session", Menu);
        auto *RefreshAction = new QAction("Refresh", Menu);
        LogoffAction->setEnabled(SessLogoffBtn->isEnabled());
        DisconnectAction->setEnabled(SessDisconnectBtn->isEnabled());
        MessageAction->setEnabled(SessMessageBtn->isEnabled());
        RunAction->setEnabled(SessRunBtn->isEnabled());
        Menu->addAction(LogoffAction);
        Menu->addAction(DisconnectAction);
        Menu->addAction(MessageAction);
        Menu->addAction(RunAction);
        Menu->addSeparator();
        Menu->addAction(RefreshAction);
        ConnectMenuAction(LogoffAction, Page,
                          [SessLogoffBtn] { SessLogoffBtn->click(); });
        ConnectMenuAction(DisconnectAction, Page,
                          [SessDisconnectBtn] { SessDisconnectBtn->click(); });
        ConnectMenuAction(MessageAction, Page,
                          [SessMessageBtn] { SessMessageBtn->click(); });
        ConnectMenuAction(RunAction, Page,
                          [SessRunBtn] { SessRunBtn->click(); });
        ConnectMenuAction(RefreshAction, Page,
                          [SessRefreshBtn] { SessRefreshBtn->click(); });
        ReleaseMenuAfterClose(Menu);
        Menu->exec(SessTable->viewport()->mapToGlobal(Position));
      });
  // 棣栨杩涘叆鍙婅繑锲为〉闱㈢敱 RefreshController 镄?Show 浜嬩欢缁熶竴璋冨害銆?

  return Page;
}
