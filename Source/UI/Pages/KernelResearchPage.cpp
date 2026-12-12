// ============================================================
// 内核研究页：符号/完整性基线/大页池/对象/地址归属 查询，
// 支持内核地址解析（KernelResearch.h），按当前分组延迟采集和显示结果。
// ============================================================
#include "../../../Platform/AegisCoreCall.h"

QWidget *CreateKernelResearchPage() {
  using namespace AegisNT::KernelResearch;
  class ResearchPage final : public AegisNT::PageBase {
  public:
    ResearchPage() : PageBase(nullptr) {}
    ~ResearchPage() override {
      if (CancelWork)
        CancelWork();
    }
    std::function<void()> Activate;
    std::function<void(int)> Collect;
    std::function<void()> CancelWork;

  protected:
    void showEvent(QShowEvent *Event) override {
      PageBase::showEvent(Event);
      if (Activate)
        Activate();
    }
    void hideEvent(QHideEvent *Event) override {
      if (CancelWork)
        CancelWork();
      PageBase::hideEvent(Event);
    }
  };
  auto *Page = new ResearchPage;
  Page->setProperty("LanguageManagedLayout", true);
  auto *Layout = Page->GetMainLayout();
  ConfigurePageLayout(Layout);

  auto *Toolbar = new QHBoxLayout;
  ConfigureToolbarLayout(Toolbar);
  auto *Search = new SearchLineEdit;
  ConfigureSearchLineEdit(Search, "Filter current research results", 320);
  auto *Refresh = MakeButton("Refresh", true);
  auto *SaveBaseline = MakeButton("Save Baseline");
  auto *LoadBaseline = MakeButton("Load Baseline");
  auto *Status = new BodyLabel("Ready");
  Toolbar->addWidget(Search);
  Toolbar->addWidget(Status, 1);
  Toolbar->addWidget(LoadBaseline);
  Toolbar->addWidget(SaveBaseline);
  Toolbar->addWidget(Refresh);
  Layout->addLayout(Toolbar);

  auto *Tabs = new TabBar;
  Tabs->setAddButtonVisible(false);
  Tabs->setTabsClosable(false);
  Tabs->setMovable(false);
  Layout->addWidget(Tabs);
  auto *Pages = new QStackedWidget;
  Layout->addWidget(Pages, 1);
  const auto MakeResearchTable = [](const QStringList &Headers) {
    auto *Table = MakeTable(Headers);
    Table->setSortingEnabled(true);
    Table->setTextElideMode(Qt::ElideRight);
    Table->verticalHeader()->setDefaultSectionSize(KCompactTableRowHeight);
    // Content sizing asks the translated delegate about every sampled cell on
    // each model change. Start with usable widths and leave resizing to users.
    Table->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    for (int I = 0; I < Headers.size(); ++I) {
      const auto &Header = Headers[I];
      Table->setColumnWidth(
          I, Header == "Address" || Header == "Base" || Header == "Baseline"
                 ? 166
             : Header.contains("Symbol") || Header == "Path" ? 240
                                                             : 130);
    }
    return Table;
  };

  auto *Symbols = MakeResearchTable(
      {"Module", "Base", "Size", "PDB/Symbol", "Path", "Status"});
  auto *Ownership = MakeResearchTable(
      {"Source", "Address", "Module", "RVA", "Symbol", "Status"});
  auto *Integrity = MakeResearchTable(
      {"Kind", "Index", "Address", "Baseline", "Module/Symbol", "State"});
  Integrity->model()->setProperty("LanguageMessageColumns",
                                  QStringList{"Kind"});
  auto *BigPool = MakeResearchTable(
      {"Tag", "Allocations", "Bytes", "Largest", "Paged", "Status"});
  auto *Objects = new FluentTreeWidget;
  Objects->setHeaderLabels({"Object", "Type", "Address", "Detail"});
  Objects->header()->setSectionResizeMode(0, QHeaderView::Stretch);
  Objects->header()->setSectionResizeMode(1, QHeaderView::Interactive);
  Objects->header()->setSectionResizeMode(2, QHeaderView::Interactive);
  Objects->setColumnWidth(1, 140);
  Objects->setColumnWidth(2, 166);
  Objects->header()->setSectionResizeMode(3, QHeaderView::Stretch);
  InstallFluentScrollBar(Objects, Qt::Vertical);
  auto *Rootkit =
      MakeResearchTable({"Kind", "Severity", "Address", "Module", "Detail"});
  Rootkit->model()->setProperty("LanguageMessageColumns", QStringList{"Kind"});
  auto *ScanPanel = new QWidget;
  auto *ScanLayout = new QVBoxLayout(ScanPanel);
  ScanLayout->setContentsMargins(0, 0, 0, 0);
  ScanLayout->setSpacing(8);
  auto *ScanToolbar = new QHBoxLayout;
  auto *ScanModuleEdit = new LineEdit;
  ScanModuleEdit->setPlaceholderText(
      "Target module (empty = all), e.g. ntoskrnl.exe");
  auto *ScanPatternEdit = new LineEdit;
  ScanPatternEdit->setPlaceholderText(
      "Byte pattern with ?? wildcards, e.g. 4D 5A 90 ?? 00");
  auto *ScanButton = MakeButton("Scan", true);
  ScanToolbar->addWidget(ScanModuleEdit, 1);
  ScanToolbar->addWidget(ScanPatternEdit, 2);
  ScanToolbar->addWidget(ScanButton);
  ScanLayout->addLayout(ScanToolbar);
  auto *ScanTable = MakeResearchTable({"Module", "Address", "RVA", "Detail"});
  ScanLayout->addWidget(ScanTable, 1);
  Tabs->addTab("symbols", "Symbols", Fluent::IconType::CODE);
  Tabs->addTab("ownership", "Address Ownership", Fluent::IconType::LINK);
  Tabs->addTab("integrity", "Integrity", Fluent::IconType::CERTIFICATE);
  Tabs->addTab("bigpool", "Big Pool", Fluent::IconType::TILES);
  Tabs->addTab("objects", "Objects", Fluent::IconType::FOLDER);
  Tabs->addTab("rootkit", "Rootkit", Fluent::IconType::SEARCH);
  Tabs->addTab("scan", "Pattern Scan", Fluent::IconType::SEARCH);
  Pages->addWidget(Symbols);
  Pages->addWidget(Ownership);
  Pages->addWidget(Integrity);
  Pages->addWidget(BigPool);
  Pages->addWidget(Objects);
  Pages->addWidget(Rootkit);
  Pages->addWidget(ScanPanel);
  QObject::connect(Tabs, &TabBar::currentChanged, Pages,
                   &QStackedWidget::setCurrentIndex);
  QObject::connect(Pages, &QStackedWidget::currentChanged, Tabs,
                   &TabBar::setCurrentIndex);

  struct SymbolRow {
    QString Module, Base, Size, Symbol, Path, Status;
    bool operator==(const SymbolRow &) const = default;
  };
  struct AddressRow {
    QString Source, Address, Module, Rva, Symbol, Status;
    bool operator==(const AddressRow &) const = default;
  };
  struct IntegrityRow {
    QString Kind, Index, Address, Baseline, Owner, State;
    bool operator==(const IntegrityRow &) const = default;
  };
  struct PoolRow {
    QString Tag, Count, Bytes, Largest, Paged, Status;
    bool operator==(const PoolRow &) const = default;
  };
  struct ObjectRow {
    QString Name, Type, Address, Detail;
    bool operator==(const ObjectRow &) const = default;
  };
  struct RootkitRow {
    QString Kind, Severity, Address, Size, Module, Detail;
    bool operator==(const RootkitRow &) const = default;
  };
  struct RefreshResult {
    std::vector<SymbolRow> Symbols;
    std::vector<AddressRow> Ownership;
    std::vector<IntegrityRow> Integrity;
    std::vector<PoolRow> BigPool;
    std::vector<ObjectRow> Objects;
    std::vector<RootkitRow> Rootkit;
    QJsonObject CurrentBaseline;
    bool SymbolsOk = false;
    bool BigPoolOk = false;
    int BaselineKinds = 0;
    QStringList BaselineErrors;
    QString SymbolError;
  };
  using WorkToken = std::shared_ptr<std::atomic_bool>;
  struct StateData {
    QJsonObject Baseline;
    quint64 BaselineRevision = 0;
    std::array<std::shared_ptr<RefreshResult>, 6> Results;
    std::array<bool, 6> NeedsRefresh{true, true, true, true, true, true};
    std::array<bool, 6> NeedsRender{};
    std::array<bool, 6> StartFailed{};
    int Collecting = -1;
    WorkToken CollectionToken;
    WorkToken ScanToken;
    QString SavePath;
    bool Scanning = false;
    bool ScanCompleted = false;
    bool ScanNeedsRender = false;
    bool ScanOk = false;
    DWORD ScanError = ERROR_SUCCESS;
    KERNEL_PATTERN_SCAN_OUTPUT ScanOutput{};
  };
  auto State = std::make_shared<StateData>();
  const auto Cancel = [](const WorkToken &Token) {
    if (Token)
      Token->store(true, std::memory_order_relaxed);
  };
  Page->CancelWork = [=] {
    Cancel(State->CollectionToken);
    Cancel(State->ScanToken);
  };
  const auto AddCell = [](QTableWidget *Table, int Row, int Column,
                          const QString &Text) {
    if (auto *Item = Table->item(Row, Column)) {
      if (Item->text() != Text)
        Item->setText(Text);
    } else {
      Table->setItem(Row, Column, new QTableWidgetItem(Text));
    }
  };

  const auto ApplyFilter = [=] {
    if (!Page->isVisible())
      return;
    auto *Table = Pages->currentIndex() == 6
                      ? ScanTable
                      : qobject_cast<QTableWidget *>(Pages->currentWidget());
    if (!Table)
      return;
    const QString Text = Search->text();
    const bool Updates = Table->updatesEnabled();
    Table->setUpdatesEnabled(false);
    for (int Row = 0; Row < Table->rowCount(); ++Row) {
      bool Match = Text.isEmpty();
      for (int Col = 0; !Match && Col < Table->columnCount(); ++Col)
        Match = Table->item(Row, Col) && Table->item(Row, Col)->text().contains(
                                             Text, Qt::CaseInsensitive);
      if (Table->isRowHidden(Row) == Match)
        Table->setRowHidden(Row, !Match);
    }
    Table->setUpdatesEnabled(Updates);
  };
  struct TableUpdate {
    QTableWidget *Table;
    bool Sorting, Updates;
    QSignalBlocker Signals;
    explicit TableUpdate(QTableWidget *Value)
        : Table(Value), Sorting(Value->isSortingEnabled()),
          Updates(Value->updatesEnabled()), Signals(Value) {
      Table->setUpdatesEnabled(false);
      Table->setSortingEnabled(false);
    }
    ~TableUpdate() {
      Table->setSortingEnabled(Sorting);
      Table->setUpdatesEnabled(Updates);
    }
  };
  const auto Populate = [](QTableWidget *Table, const auto &Rows,
                           auto WriteRow) {
    TableUpdate Update(Table);
    if (Table->rowCount() != static_cast<int>(Rows.size()))
      Table->setRowCount(static_cast<int>(Rows.size()));
    for (int Row = 0; Row < static_cast<int>(Rows.size()); ++Row)
      WriteRow(Row, Rows[Row]);
  };
  const auto RenderCurrent = [=] {
    if (!Page->isVisible())
      return;
    const int Index = Pages->currentIndex();
    if (Index == 6) {
      if (!State->ScanNeedsRender)
        return;
      State->ScanNeedsRender = false;
      const auto &Output = State->ScanOutput;
      {
        TableUpdate Update(ScanTable);
        const int Count =
            State->ScanOk ? static_cast<int>(std::min<ULONG>(
                                Output.HitCount, KERNEL_PATTERN_SCAN_MAX_HITS))
                          : 0;
        if (ScanTable->rowCount() != Count)
          ScanTable->setRowCount(Count);
        for (int Row = 0; Row < Count; ++Row) {
          AddCell(ScanTable, Row, 0,
                  QString::fromWCharArray(Output.Hits[Row].ModuleName));
          AddCell(ScanTable, Row, 1, Hex(Output.Hits[Row].Address));
          AddCell(ScanTable, Row, 2, Hex(Output.Hits[Row].Rva));
          AddCell(
              ScanTable, Row, 3,
              QString("Module base %1").arg(Hex(Output.Hits[Row].ModuleBase)));
        }
      }
      if (!State->ScanOk)
        ShowErrorNotice(Page, "Kernel Research",
                        "Kernel pattern scan failed.\nWin32 error: " +
                            QString::number(State->ScanError));
      return;
    }
    if (Index < 0 || Index >= 6 || !State->NeedsRender[Index] ||
        !State->Results[Index])
      return;
    State->NeedsRender[Index] = false;
    const auto &Result = *State->Results[Index];
    switch (Index) {
    case 0:
      Populate(Symbols, Result.Symbols, [&](int Row, const SymbolRow &Value) {
        AddCell(Symbols, Row, 0, Value.Module);
        AddCell(Symbols, Row, 1, Value.Base);
        AddCell(Symbols, Row, 2, Value.Size);
        AddCell(Symbols, Row, 3, Value.Symbol);
        AddCell(Symbols, Row, 4, Value.Path);
        AddCell(Symbols, Row, 5, Value.Status);
      });
      break;
    case 1:
      Populate(Ownership, Result.Ownership,
               [&](int Row, const AddressRow &Value) {
                 AddCell(Ownership, Row, 0, Value.Source);
                 AddCell(Ownership, Row, 1, Value.Address);
                 AddCell(Ownership, Row, 2, Value.Module);
                 AddCell(Ownership, Row, 3, Value.Rva);
                 AddCell(Ownership, Row, 4, Value.Symbol);
                 AddCell(Ownership, Row, 5, Value.Status);
               });
      break;
    case 2:
      Populate(Integrity, Result.Integrity,
               [&](int Row, const IntegrityRow &Value) {
                 AddCell(Integrity, Row, 0, Value.Kind);
                 AddCell(Integrity, Row, 1, Value.Index);
                 AddCell(Integrity, Row, 2, Value.Address);
                 AddCell(Integrity, Row, 3, Value.Baseline);
                 AddCell(Integrity, Row, 4, Value.Owner);
                 AddCell(Integrity, Row, 5, Value.State);
               });
      break;
    case 3:
      Populate(BigPool, Result.BigPool, [&](int Row, const PoolRow &Value) {
        AddCell(BigPool, Row, 0, Value.Tag);
        AddCell(BigPool, Row, 1, Value.Count);
        AddCell(BigPool, Row, 2, Value.Bytes);
        AddCell(BigPool, Row, 3, Value.Largest);
        AddCell(BigPool, Row, 4, Value.Paged);
        AddCell(BigPool, Row, 5, Value.Status);
      });
      break;
    case 4: {
      const QSignalBlocker Signals(Objects);
      const bool Updates = Objects->updatesEnabled();
      Objects->setUpdatesEnabled(false);
      auto *Root = Objects->topLevelItem(0);
      if (!Root) {
        Root = new QTreeWidgetItem(Objects,
                                   {"\\", "Directory", "", "Object namespace"});
        Root->setExpanded(true);
      }
      while (Root->childCount() > static_cast<int>(Result.Objects.size()))
        delete Root->takeChild(Root->childCount() - 1);
      for (int Row = 0; Row < static_cast<int>(Result.Objects.size()); ++Row) {
        const auto &Value = Result.Objects[Row];
        auto *Item = Root->child(Row);
        if (!Item)
          Item = new QTreeWidgetItem(Root);
        const QStringList Values{Value.Name, Value.Type, Value.Address,
                                 Value.Detail};
        for (int Column = 0; Column < Values.size(); ++Column)
          if (Item->text(Column) != Values[Column])
            Item->setText(Column, Values[Column]);
      }
      Objects->setUpdatesEnabled(Updates);
      break;
    }
    case 5:
      Populate(Rootkit, Result.Rootkit, [&](int Row, const RootkitRow &Value) {
        AddCell(Rootkit, Row, 0, Value.Kind);
        AddCell(Rootkit, Row, 1, Value.Severity);
        AddCell(Rootkit, Row, 2, Value.Address);
        AddCell(Rootkit, Row, 3, Value.Module);
        AddCell(Rootkit, Row, 4, Value.Detail);
        const QColor Color(Value.Severity == "Critical"  ? "#E81123"
                           : Value.Severity == "Warning" ? "#FF8C00"
                                                         : "#107C10");
        if (Rootkit->item(Row, 1)->foreground().color() != Color)
          Rootkit->item(Row, 1)->setForeground(Color);
      });
      break;
    }
  };
  const auto UpdateStatus = [=] {
    if (!Page->isVisible())
      return;
    const int Index = Pages->currentIndex();
    SaveBaseline->setEnabled(State->SavePath.isEmpty());
    Refresh->setEnabled(Index == 6 ? !State->Scanning
                                   : State->Collecting != Index);
    if (Index == 6) {
      if (State->Scanning)
        AegisNT::SetLocalizedText(Status, "Scanning kernel memory...");
      else if (State->ScanCompleted && !State->ScanOk)
        AegisNT::SetLocalizedText(Status, "Pattern scan failed");
      else if (State->ScanOk)
        AegisNT::SetLocalizedText(Status,
                                  QString("Pattern scan: %1 hit(s) across %2 "
                                          "module(s) (per page, first hit)")
                                      .arg(State->ScanOutput.TotalHits)
                                      .arg(State->ScanOutput.ScannedModules));
      else
        AegisNT::SetLocalizedText(Status, "Ready");
      return;
    }
    if (Index < 0 || Index >= 6)
      return;
    if (State->StartFailed[Index]) {
      AegisNT::SetLocalizedText(Status, "Start failed");
      return;
    }
    if (State->NeedsRefresh[Index] || State->Collecting == Index) {
      AegisNT::SetLocalizedText(Status, "Refreshing kernel research data...");
      return;
    }
    if (!State->Results[Index])
      return;
    const auto &Result = *State->Results[Index];
    if (Index == 2 && Result.BaselineKinds != 3) {
      AegisNT::SetLocalizedText(
          Status, QString("Kernel baseline capture incomplete: %1")
                      .arg(Result.BaselineErrors.join("; ")));
      return;
    }
    const size_t Counts[]{Result.Symbols.size(),   Result.Ownership.size(),
                          Result.Integrity.size(), Result.BigPool.size(),
                          Result.Objects.size(),   Result.Rootkit.size()};
    const char *Pattern = Index == 0   ? "%1 modules"
                          : Index == 4 ? "%1 objects"
                                       : "%1 records";
    AegisNT::SetLocalizedText(Status, QString(Pattern).arg(Counts[Index]));
  };
  const auto WriteBaseline = [=](const QString &Path,
                                 const QJsonObject &Baseline) {
    for (const auto *Kind : {"IDT", "SSDT", "ShadowSSDT"}) {
      if (Baseline.value(Kind).toArray().isEmpty()) {
        ShowErrorNotice(Page, "Kernel Research",
                        "Kernel baseline is incomplete; nothing was saved.");
        return;
      }
    }
    QSaveFile File(Path);
    if (File.open(QIODevice::WriteOnly)) {
      const QByteArray Data =
          QJsonDocument(Baseline).toJson(QJsonDocument::Compact);
      if (File.write(Data) == Data.size() && File.commit()) {
        ShowSuccessNotice(Page, "Kernel Research", "Baseline saved.");
        return;
      }
    }
    ShowErrorNotice(Page, "Kernel Research",
                    "Failed to save baseline: " + File.errorString());
  };

  Page->Collect = [=](int Index) {
    if (Index < 0 || Index >= 6 || State->Collecting >= 0)
      return;
    if (!Page->isVisible())
      return;
    State->Collecting = Index;
    State->StartFailed[Index] = false;
    State->NeedsRefresh[Index] = false;
    const auto Token = std::make_shared<std::atomic_bool>(false);
    State->CollectionToken = Token;
    UpdateStatus();
    const QJsonObject Baseline = State->Baseline;
    const auto BaselineRevision = State->BaselineRevision;
    QPointer<ResearchPage> Guard(Page);
    const bool Started = AegisNT::StartBackgroundWork([=]() mutable {
      RefreshResult Result;
      struct CaptureCancelled {};
      const auto Cancelled = [&] {
        return Token->load(std::memory_order_relaxed);
      };
      const auto CheckActive = [&] {
        if (Cancelled())
          throw CaptureCancelled{};
      };
      bool WasCancelled = false;
      try {
        CheckActive();
        // ZZKEEP0002030000ZZ collects all pages internally. Read page by
        // 页面位于此处，因此离开此视图可以在下一次同步之前停止
        // IOCTL.
        const auto Query = [&](DWORD Ioctl, const QString &Path = QString()) {
          INVENTORY_QUERY_INPUT Request{};
          Request.Size = sizeof(Request);
          Request.Version = INVENTORY_PROTOCOL_VERSION;
          Request.MaxEntries = INVENTORY_MAX_PAGE_RECORDS;
          if (!Path.isEmpty())
            wcsncpy_s(Request.Path, Path.toStdWString().c_str(), _TRUNCATE);
          const size_t Offset = FIELD_OFFSET(INVENTORY_LIST_OUTPUT, Records);
          std::vector<unsigned char> Buffer(
              Offset + static_cast<size_t>(Request.MaxEntries) *
                           sizeof(INVENTORY_RECORD));
          std::vector<INVENTORY_RECORD> Records;
          for (int PageIndex = 0; PageIndex < 4096; ++PageIndex) {
            CheckActive();
            DWORD Returned = 0;
            const bool Ok = SendIoctlWithOutput(
                Ioctl, &Request, sizeof(Request), Buffer.data(),
                static_cast<DWORD>(Buffer.size()), &Returned);
            CheckActive();
            if (!Ok || Returned < Offset)
              return std::vector<INVENTORY_RECORD>{};
            const auto *Output =
                reinterpret_cast<const INVENTORY_LIST_OUTPUT *>(Buffer.data());
            const auto &Header = Output->Header;
            if (Header.Version != INVENTORY_PROTOCOL_VERSION ||
                Header.ReturnedCount > Request.MaxEntries ||
                Offset + static_cast<size_t>(Header.ReturnedCount) *
                             sizeof(INVENTORY_RECORD) >
                    Returned ||
                static_cast<NTSTATUS>(Header.Status) < 0)
              return std::vector<INVENTORY_RECORD>{};
            Records.insert(Records.end(), Output->Records,
                           Output->Records + Header.ReturnedCount);
            if (!Header.NextCursor)
              return Records;
            if (Header.NextCursor == Request.Cursor)
              return std::vector<INVENTORY_RECORD>{};
            Request.Cursor = Header.NextCursor;
          }
          return std::vector<INVENTORY_RECORD>{};
        };
        std::vector<INVENTORY_RECORD> Modules;
        // 每个选项卡都拥有其查询。打开池/对象/rootkit 结果不得
        // 重新加载 PDB 或枚举每个系统表作为副作用。
        if (Index <= 2) {
          Modules = Query(IOCTL_ENUM_KERNEL_MODULES);
          CheckActive();
          auto &SymbolSvc = SymbolService::Instance();
          {
            std::scoped_lock Lock(AegisNT::DbgHelpMutex());
            CheckActive();
            Result.SymbolsOk = SymbolSvc.Initialize(&Result.SymbolError);
          }
          CheckActive();
          if (Result.SymbolsOk) {
            {
              std::scoped_lock Lock(AegisNT::DbgHelpMutex());
              CheckActive();
              SymRefreshModuleList(GetCurrentProcess());
            }
            for (const auto &Record : Modules) {
              CheckActive();
              const QString Path = QString::fromWCharArray(Record.Path);
              const QString Name = QString::fromWCharArray(Record.Name);
              std::scoped_lock Lock(AegisNT::DbgHelpMutex());
              CheckActive();
              SymLoadModuleExW(
                  GetCurrentProcess(), nullptr,
                  Path.isEmpty() ? nullptr
                                 : reinterpret_cast<PCWSTR>(Path.utf16()),
                  Name.isEmpty() ? nullptr
                                 : reinterpret_cast<PCWSTR>(Name.utf16()),
                  Record.Address, static_cast<DWORD>(Record.SizeBytes), nullptr,
                  0);
            }
            CheckActive();
          }
        }
        // IDT/SSDT 条目可以共享处理程序。每个地址解析一次
        // 仅在此捕获范围内；永远不会在刷新时保留符号
        // module lists.
        std::map<quint64, AddressInfo> Addresses;
        const auto Resolve = [&](quint64 Address) -> const AddressInfo & {
          CheckActive();
          const auto [It, Inserted] = Addresses.try_emplace(Address);
          if (Inserted) {
            std::scoped_lock Lock(AegisNT::DbgHelpMutex());
            CheckActive();
            It->second = ResolveAddress(Address, Modules);
          }
          CheckActive();
          return It->second;
        };

        if (Index == 0) {
          for (const auto &Module : Modules) {
            CheckActive();
            const auto &Owner = Resolve(Module.Address);
            Result.Symbols.push_back(
                {QString::fromWCharArray(Module.Name), Hex(Module.Address),
                 QString::number(Module.SizeBytes),
                 Owner.Symbol.isEmpty() ? "-" : Owner.Symbol,
                 QString::fromWCharArray(Module.Path),
                 Result.SymbolsOk ? "Loaded/Deferred" : Result.SymbolError});
          }
        }

        if (Index == 1) {
          CheckActive();
          const auto AddAddress = [&Result](const QString &Source,
                                            quint64 Address,
                                            const AddressInfo &Info) {
            Result.Ownership.push_back(
                {Source, Hex(Address), Info.Module, Hex(Info.Rva),
                 Info.Symbol.isEmpty() ? "-" : Info.Symbol, Info.Status});
          };
          SYSTEM_TABLES_OUTPUT Summary{};
          const bool SummaryOk = QuerySystemTables(&Summary);
          CheckActive();
          if (SummaryOk) {
            AddAddress("SSDT", Summary.SsdtBase, Resolve(Summary.SsdtBase));
            AddAddress("ShadowSSDT", Summary.ShadowSsdtBase,
                       Resolve(Summary.ShadowSsdtBase));
            AddAddress("IDT", Summary.IdtBase, Resolve(Summary.IdtBase));
            AddAddress("GDT", Summary.GdtBase, Resolve(Summary.GdtBase));
          }
          ULONG CallbackCount = 0;
          CheckActive();
          const bool CountOk = SendIoctlWithOutput(
              IOCTL_ENUM_CALLBACKS, nullptr, 0, &CallbackCount,
              sizeof(CallbackCount), nullptr);
          CheckActive();
          if (CountOk && CallbackCount != 0) {
            const size_t Bytes = FIELD_OFFSET(CALLBACK_ENUM_OUTPUT, Entries) +
                                 CallbackCount * sizeof(CALLBACK_ENTRY);
            std::vector<unsigned char> Buffer(Bytes);
            CheckActive();
            const bool CallbacksOk = SendIoctlWithOutput(
                IOCTL_ENUM_CALLBACKS, nullptr, 0, Buffer.data(),
                static_cast<DWORD>(Bytes), nullptr);
            CheckActive();
            if (CallbacksOk) {
              const auto *Output =
                  reinterpret_cast<const CALLBACK_ENUM_OUTPUT *>(Buffer.data());
              for (ULONG I = 0; I < std::min(Output->Count, CallbackCount);
                   ++I) {
                CheckActive();
                AddAddress("Callback", Output->Entries[I].Address,
                           Resolve(Output->Entries[I].Address));
              }
            }
          }
        }

        if (Index == 2) {
          for (ULONG Kind : {SYSTEM_TABLE_KIND_IDT, SYSTEM_TABLE_KIND_SSDT,
                             SYSTEM_TABLE_KIND_SHADOW_SSDT}) {
            CheckActive();
            const QString KindName =
                Kind == SYSTEM_TABLE_KIND_IDT
                    ? "IDT"
                    : (Kind == SYSTEM_TABLE_KIND_SSDT ? "SSDT" : "ShadowSSDT");
            SYSTEM_TABLE_ENTRIES_OUTPUT Entries{};
            const bool Ok = QuerySystemTableEntries(Kind, &Entries);
            const DWORD Error = Ok ? ERROR_SUCCESS : G_LastAegisCoreError;
            CheckActive();
            if (!Ok || Entries.Count == 0 ||
                Entries.Count > SYSTEM_TABLE_MAX_ENTRIES) {
              Result.BaselineErrors.append(
                  KindName + ": " +
                  QString::number(Ok ? ERROR_INVALID_DATA : Error));
              continue;
            }
            ++Result.BaselineKinds;
            QJsonArray Values;
            const QJsonArray BaselineValues =
                Baseline.value(KindName).toArray();
            for (ULONG I = 0; I < Entries.Count; ++I) {
              CheckActive();
              const auto &Entry = Entries.Entries[I];
              const QString Now = Hex(Entry.Address);
              const QString Old =
                  static_cast<int>(I) < BaselineValues.size()
                      ? BaselineValues.at(static_cast<int>(I)).toString()
                      : QString();
              const auto &Owner = Resolve(Entry.Address);
              Result.Integrity.push_back(
                  {KindName, QString::number(Entry.Index), Now,
                   Old.isEmpty() ? "-" : Old,
                   Owner.Module +
                       (Owner.Symbol.isEmpty() ? "" : "!" + Owner.Symbol),
                   Old.isEmpty() ? "Unknown"
                                 : (Old == Now ? "Clean" : "Changed")});
              Values.append(Now);
            }
            Result.CurrentBaseline.insert(KindName, Values);
          }
          Result.CurrentBaseline.insert(
              "capturedAtUtc",
              QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
          Result.CurrentBaseline.insert("schemaVersion", 1);
        }

        if (Index == 3) {
          CheckActive();
          struct PoolAggregate {
            quint64 Count = 0, Bytes = 0, Largest = 0, Paged = 0;
          };
          std::map<QString, PoolAggregate> Pools;
          std::vector<INVENTORY_RECORD> BigPoolRecords =
              Query(IOCTL_ENUM_BIG_POOL);
          Result.BigPoolOk = !BigPoolRecords.empty();

          // 较旧的 Ring0Core 构建可能不会暴露 SystemBigPoolInformation：
          // 回退到用户态的原生查询作为兼容方案，避免页面静默渲染空表。
          if (BigPoolRecords.empty()) {
            using NtQuerySystemInformationFn = NTSTATUS(NTAPI *)(
                SYSTEM_INFORMATION_CLASS, PVOID, ULONG, PULONG);
            struct NativeBigPoolEntry {
              union {
                PVOID VirtualAddress;
                ULONG_PTR NonPaged : 1;
              };
              ULONG_PTR SizeInBytes;
              union {
                UCHAR Tag[4];
                ULONG TagUlong;
              };
            };
            struct NativeBigPoolInformation {
              ULONG Count;
              NativeBigPoolEntry AllocatedInfo[1];
            };
            const auto QueryNative =
                reinterpret_cast<NtQuerySystemInformationFn>(
                    GetProcAddress(GetModuleHandleW(L"ntdll.dll"),
                                   "NtQuerySystemInformation"));
            constexpr SYSTEM_INFORMATION_CLASS BigPoolClass =
                static_cast<SYSTEM_INFORMATION_CLASS>(66);
            constexpr NTSTATUS ResizeStatuses[] = {
                static_cast<NTSTATUS>(0xC0000004L),
                static_cast<NTSTATUS>(0x80000005L),
                static_cast<NTSTATUS>(0xC0000023L)};
            auto IsResizeStatus = [&](NTSTATUS Status) {
              return Status == ResizeStatuses[0] ||
                     Status == ResizeStatuses[1] || Status == ResizeStatuses[2];
            };
            if (QueryNative) {
              CheckActive();
              ULONG Size = 1u << 20;
              std::vector<BYTE> Buffer(Size);
              ULONG ReturnLength = 0;
              NTSTATUS Status =
                  QueryNative(BigPoolClass, Buffer.data(), Size, &ReturnLength);
              CheckActive();
              for (int Attempt = 0; IsResizeStatus(Status) && Attempt < 8;
                   ++Attempt) {
                CheckActive();
                Size = std::max(Size * 2u, ReturnLength + 0x1000u);
                Buffer.resize(Size);
                Status = QueryNative(BigPoolClass, Buffer.data(), Size,
                                     &ReturnLength);
                CheckActive();
              }
              if (Status >= 0 && Buffer.size() >= sizeof(ULONG)) {
                const auto *Native =
                    reinterpret_cast<const NativeBigPoolInformation *>(
                        Buffer.data());
                const size_t Required =
                    FIELD_OFFSET(NativeBigPoolInformation, AllocatedInfo) +
                    static_cast<size_t>(Native->Count) *
                        sizeof(NativeBigPoolEntry);
                if (Required <= Buffer.size()) {
                  BigPoolRecords.reserve(Native->Count);
                  for (ULONG Index = 0; Index < Native->Count; ++Index) {
                    CheckActive();
                    const auto &Pool = Native->AllocatedInfo[Index];
                    INVENTORY_RECORD Record{};
                    Record.Kind = 5;
                    Record.Address =
                        reinterpret_cast<ULONG64>(Pool.VirtualAddress) & ~1ull;
                    Record.SizeBytes = Pool.SizeInBytes;
                    Record.Flags =
                        (reinterpret_cast<ULONG_PTR>(Pool.VirtualAddress) & 1)
                            ? 1u
                            : 0u;
                    for (ULONG Char = 0; Char < 4; ++Char)
                      Record.Name[Char] = static_cast<WCHAR>(Pool.Tag[Char]);
                    Record.Name[4] = L'\0';
                    BigPoolRecords.push_back(Record);
                  }
                  Result.BigPoolOk = true;
                }
              }
            }
          }
          for (const auto &Record : BigPoolRecords) {
            CheckActive();
            QString Tag = QString::fromWCharArray(Record.Name);
            if (Tag.isEmpty())
              Tag = QString::fromWCharArray(Record.TypeName);
            auto &A = Pools[Tag.isEmpty() ? "????" : Tag];
            ++A.Count;
            A.Bytes += Record.SizeBytes;
            A.Largest = std::max(A.Largest, Record.SizeBytes);
            A.Paged += (Record.Flags & 1) ? 1 : 0;
          }
          for (const auto &[Tag, A] : Pools) {
            CheckActive();
            Result.BigPool.push_back(
                {Tag, QString::number(A.Count), QString::number(A.Bytes),
                 QString::number(A.Largest), QString::number(A.Paged),
                 A.Bytes > 64ull * 1024 * 1024 ? "Large" : "Normal"});
          }
          if (Result.BigPool.empty())
            Result.BigPool.push_back(
                {"(none)", "0", "0", "0", "0",
                 Result.BigPoolOk ? "No allocations" : "Unavailable"});
        }
        if (Index == 4) {
          for (const auto &Record : Query(IOCTL_ENUM_OBJECTS, "\\")) {
            CheckActive();
            Result.Objects.push_back({QString::fromWCharArray(Record.Name),
                                      QString::fromWCharArray(Record.TypeName),
                                      Hex(Record.Address),
                                      QString::fromWCharArray(Record.Detail)});
          }
        }

        if (Index == 5) {
          CheckActive();
          ROOTKIT_SCAN_INPUT ScanInput{};
          ScanInput.Size = sizeof(ScanInput);
          ScanInput.Version = 1;
          ScanInput.Kind = ROOTKIT_SCAN_KIND_ALL;
          ScanInput.Flags = ROOTKIT_SCAN_FLAG_REPORT_ONLY;
          std::vector<unsigned char> ScanBuffer(sizeof(ROOTKIT_SCAN_OUTPUT));
          const bool ScanOk = SendIoctlWithOutput(
              IOCTL_ROOTKIT_SCAN, &ScanInput, sizeof(ScanInput),
              ScanBuffer.data(), static_cast<DWORD>(ScanBuffer.size()),
              nullptr);
          CheckActive();
          if (ScanOk) {
            const auto *Scan = reinterpret_cast<const ROOTKIT_SCAN_OUTPUT *>(
                ScanBuffer.data());
            const auto DescribeKind = [](ULONG Kind) {
              switch (Kind) {
              case ROOTKIT_SCAN_KIND_HIDDEN_MODULES:
                return "Hidden Module";
              case ROOTKIT_SCAN_KIND_TEXT_INTEGRITY:
                return "Text Integrity";
              case ROOTKIT_SCAN_KIND_CALLBACKS:
                return "Callback";
              default:
                return "Scan";
              }
            };
            const auto DescribeSeverity = [](ULONG Severity) {
              switch (Severity) {
              case 0:
                return "Info";
              case 1:
                return "Warning";
              case 2:
                return "Critical";
              default:
                return "Info";
              }
            };
            for (ULONG I = 0; I < Scan->Count && I < ROOTKIT_SCAN_MAX_RECORDS;
                 ++I) {
              CheckActive();
              const auto &Record = Scan->Records[I];
              Result.Rootkit.push_back(
                  {DescribeKind(Record.Kind), DescribeSeverity(Record.Severity),
                   Hex(Record.Address), Hex(Record.Size),
                   QString::fromWCharArray(Record.ModuleName),
                   QString::fromWCharArray(Record.Detail)});
            }
          }
          if (Result.Rootkit.empty())
            Result.Rootkit.push_back({"Scan", "Info", "-", "-", "-",
                                      "No findings or scan unavailable"});
        }
        CheckActive();
      } catch (const CaptureCancelled &) {
        WasCancelled = true;
      }

      if (!Guard)
        return;
      QMetaObject::invokeMethod(
          qApp,
          [=, Result = std::move(Result)]() mutable {
            if (!Guard)
              return;
            if (State->CollectionToken != Token)
              return;
            State->CollectionToken.reset();
            State->Collecting = -1;
            const bool Stale =
                WasCancelled || Token->load(std::memory_order_relaxed) ||
                (Index == 2 && BaselineRevision != State->BaselineRevision);
            if (Stale) {
              // 在此请求期间加载的基线取代其
              // comparison.
              State->NeedsRefresh[Index] = true;
            } else {
              const auto &Previous = State->Results[Index];
              const bool Changed =
                  !Previous ||
                  (Index == 0 && Previous->Symbols != Result.Symbols) ||
                  (Index == 1 && Previous->Ownership != Result.Ownership) ||
                  (Index == 2 && Previous->Integrity != Result.Integrity) ||
                  (Index == 3 && Previous->BigPool != Result.BigPool) ||
                  (Index == 4 && Previous->Objects != Result.Objects) ||
                  (Index == 5 && Previous->Rootkit != Result.Rootkit);
              State->NeedsRender[Index] = State->NeedsRender[Index] || Changed;
              State->Results[Index] =
                  std::make_shared<RefreshResult>(std::move(Result));
              if (Index == 2 && State->Results[Index]->BaselineKinds == 3)
                Integrity->setProperty(
                    "currentBaseline",
                    QJsonDocument(State->Results[Index]->CurrentBaseline)
                        .toJson(QJsonDocument::Compact));
            }
            if (!State->SavePath.isEmpty()) {
              if ((State->NeedsRefresh[2] || !State->Results[2]) &&
                  Guard->isVisible()) {
                Guard->Collect(2);
              } else if (!State->NeedsRefresh[2] && State->Results[2]) {
                const QString Path = std::exchange(State->SavePath, {});
                WriteBaseline(Path, State->Results[2]->CurrentBaseline);
                if (!Guard)
                  return;
              }
            }
            if (Guard->Activate)
              Guard->Activate();
          },
          Qt::QueuedConnection);
    });
    if (!Started) {
      State->CollectionToken.reset();
      State->Collecting = -1;
      State->NeedsRefresh[Index] = false;
      State->StartFailed[Index] = true;
      State->SavePath.clear();
      UpdateStatus();
    }
  };

  Page->Activate = [=] {
    if (!Page->isVisible())
      return;
    RenderCurrent();
    ApplyFilter();
    UpdateStatus();
    if (!State->SavePath.isEmpty() &&
        (State->NeedsRefresh[2] || !State->Results[2])) {
      if (State->Collecting >= 0 && State->Collecting != 2)
        Cancel(State->CollectionToken);
      Page->Collect(2);
      return;
    }
    const int Index = Pages->currentIndex();
    if (Index >= 0 && Index < 6 && State->NeedsRefresh[Index])
      Page->Collect(Index);
  };
  QObject::connect(Pages, &QStackedWidget::currentChanged, Page, [=] {
    if (State->Collecting >= 0 && State->Collecting != Pages->currentIndex() &&
        !(State->Collecting == 2 && !State->SavePath.isEmpty()))
      Cancel(State->CollectionToken);
    if (Pages->currentIndex() != 6)
      Cancel(State->ScanToken);
    Page->Activate();
  });
  QObject::connect(Refresh, &QPushButton::clicked, Page, [=] {
    const int Index = Pages->currentIndex();
    if (Index == 6) {
      ScanButton->click();
      return;
    }
    if (Index < 0 || Index >= 6)
      return;
    State->NeedsRefresh[Index] = true;
    State->StartFailed[Index] = false;
    Page->Activate();
  });
  QObject::connect(SaveBaseline, &QPushButton::clicked, Page, [=] {
    const QString Path = FluentFileDialog::getSaveFileName(
        Page, "Save Kernel Baseline",
        "kernel-baseline.aegis-kernel-baseline.json",
        "Aegis Kernel Baseline (*.json)");
    if (Path.isEmpty())
      return;
    if (State->Results[2] && !State->NeedsRefresh[2] &&
        State->Collecting != 2) {
      WriteBaseline(Path, State->Results[2]->CurrentBaseline);
      return;
    }
    State->SavePath = Path;
    Page->Activate();
  });
  QObject::connect(LoadBaseline, &QPushButton::clicked, Page, [=] {
    const QString Path = FluentFileDialog::getOpenFileName(
        Page, "Load Kernel Baseline", {}, "JSON (*.json)");
    if (Path.isEmpty())
      return;
    QFile File(Path);
    if (!File.open(QIODevice::ReadOnly)) {
      ShowErrorNotice(Page, "Kernel Research",
                      "Failed to open baseline: " + File.errorString());
      return;
    }
    const auto Doc = QJsonDocument::fromJson(File.readAll());
    if (!Doc.isObject()) {
      ShowErrorNotice(Page, "Kernel Research", "Invalid baseline JSON.");
      return;
    }
    State->Baseline = Doc.object();
    ++State->BaselineRevision;
    if (State->Collecting == 2)
      Cancel(State->CollectionToken);
    State->NeedsRefresh[2] = true;
    Pages->setCurrentIndex(2);
    Page->Activate();
  });
  auto *FilterTimer = new QTimer(Page);
  FilterTimer->setSingleShot(true);
  FilterTimer->setInterval(120);
  QObject::connect(FilterTimer, &QTimer::timeout, Page, ApplyFilter);
  QObject::connect(Search, &QLineEdit::textChanged, FilterTimer,
                   [FilterTimer] { FilterTimer->start(); });
  QObject::connect(Pages, &QStackedWidget::currentChanged, FilterTimer,
                   [FilterTimer] { FilterTimer->stop(); });
  QObject::connect(ScanButton, &QPushButton::clicked, Page, [=] {
    if (State->Scanning)
      return;
    const QString Pattern = ScanPatternEdit->text().trimmed();
    if (Pattern.isEmpty()) {
      ShowErrorNotice(Page, "Kernel Research", "Enter a byte pattern first.");
      return;
    }
    State->Scanning = true;
    const auto Token = std::make_shared<std::atomic_bool>(false);
    State->ScanToken = Token;
    ScanButton->setEnabled(false);
    UpdateStatus();
    const std::wstring ModuleW =
        ScanModuleEdit->text().trimmed().toStdWString();
    const std::wstring PatternW = Pattern.toStdWString();
    QPointer<ResearchPage> Guard(Page);
    const bool Started = AegisNT::StartBackgroundWork([=]() mutable {
      KERNEL_PATTERN_SCAN_OUTPUT Output{};
      // 正在运行的驱动程序调用是同步的；取消会丢弃其
      // 返回后的结果而不是终止驱动程序线程。
      const bool Ok =
          !Token->load(std::memory_order_relaxed) &&
          KernelPatternScan(ModuleW.empty() ? nullptr : ModuleW.c_str(),
                            PatternW.c_str(), &Output);
      const DWORD Error = Ok ? ERROR_SUCCESS : G_LastAegisCoreError;
      QMetaObject::invokeMethod(qApp, [=]() {
        if (!Guard)
          return;
        if (State->ScanToken != Token)
          return;
        State->ScanToken.reset();
        State->Scanning = false;
        ScanButton->setEnabled(true);
        if (Token->load(std::memory_order_relaxed)) {
          if (Guard->Activate)
            Guard->Activate();
          return;
        }
        State->ScanCompleted = true;
        State->ScanOk = Ok;
        State->ScanError = Error;
        State->ScanOutput = Output;
        State->ScanNeedsRender = true;
        if (Guard->Activate)
          Guard->Activate();
      });
    });
    if (!Started) {
      State->ScanToken.reset();
      State->Scanning = false;
      State->ScanCompleted = true;
      State->ScanOk = false;
      State->ScanError = ERROR_OPERATION_ABORTED;
      ScanButton->setEnabled(true);
      UpdateStatus();
    }
  });
  return Page;
}
