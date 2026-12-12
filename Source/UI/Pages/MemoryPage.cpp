QWidget *CreateMemoryPage() {
  auto *Page = new AegisNT::PageBase(nullptr);
  auto *Layout = Page->GetMainLayout();
  ConfigurePageLayout(Layout);
  auto *Editor = new AegisNT::MemoryRangeEditor(
      [](quint64 address, char *data, int size, int method, unsigned long &error) {
        ULONG count = 0;
        if (!KernelReadMemory(address, data, size, &count, static_cast<KRNL_MEMRW_METHOD>(method)))
          error = G_LastAegisCoreError;
        return int(count);
      }, Page);
  Layout->addWidget(Editor);
  auto *MemoryTabs = new TabBar;
  MemoryTabs->setAddButtonVisible(false);
  MemoryTabs->setTabsClosable(false);
  MemoryTabs->setMovable(false);
  MemoryTabs->addTab("editor", "Memory Editor", Fluent::IconType::EDIT);
  MemoryTabs->addTab("physical", "Physical Ranges",
                     Fluent::IconType::COMMAND_PROMPT);
  MemoryTabs->addTab("suspect", "Suspicious Memory",
                     Fluent::IconType::SEARCH);
  Layout->addWidget(MemoryTabs);
  auto *MemoryPages = new QStackedWidget;
  MemoryPages->addWidget(Editor->viewer());
  Editor->showViewer = [MemoryTabs] { MemoryTabs->setCurrentIndex(0); };
  auto *PhysicalTable = MakeTable({"Range", "Base", "End", "Bytes", "Size"});
  PhysicalTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
  PhysicalTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
  PhysicalTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
  PhysicalTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
  PhysicalTable->horizontalHeader()->setSectionResizeMode(4, QHeaderView::ResizeToContents);
  MemoryPages->addWidget(PhysicalTable);
  auto *SuspectPage = new AegisNT::PageBase(nullptr);
  auto *SuspectLayout = SuspectPage->GetMainLayout();
  SuspectLayout->setContentsMargins(0, 0, 0, 0);
  SuspectLayout->setSpacing(KCompactPageSpacing);
  auto *SuspectToolbar = new QHBoxLayout;
  ConfigureToolbarLayout(SuspectToolbar);
  auto *ScanButton = MakeButton("Scan Process", true);
  auto *SuspectStatus = new BodyLabel(
      "Scans committed private executable regions (unbacked memory).");
  SuspectToolbar->addWidget(ScanButton);
  SuspectToolbar->addWidget(SuspectStatus, 1);
  SuspectLayout->addLayout(SuspectToolbar);
  auto *SuspectTable = MakeTable({"Base", "Size", "Protect", "Type", "Flags"});
  SuspectTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
  SuspectTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
  SuspectTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
  SuspectTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
  SuspectTable->horizontalHeader()->setSectionResizeMode(4, QHeaderView::Stretch);
  SuspectLayout->addWidget(SuspectTable, 1);
  MemoryPages->addWidget(SuspectPage);

  // ---- 模式扫描 / 转储 / PTE 遍历 / 内存区域操作 ----
  auto ParsePidOnly = [Page, Editor](ULONG &ProcessId, bool Notify = true) {
    quint32 id = 0;
    if (!Editor->processId(id)) {
      if (Notify) ShowWarningNotice(Page, "Memory", "Enter a valid non-zero target process ID.");
      return false;
    }
    ProcessId = id;
    return true;
  };

  MemoryTabs->addTab("scan", "Pattern Scan", Fluent::IconType::SEARCH);
  auto *ScanTab = new AegisNT::PageBase(nullptr);
  auto *ScanLayout = ScanTab->GetMainLayout();
  ScanLayout->setContentsMargins(0, 0, 0, 0);
  ScanLayout->setSpacing(KCompactPageSpacing);
  auto *ScanCtrl = new QHBoxLayout;
  ConfigureToolbarLayout(ScanCtrl);
  auto *PatternEdit = new LineEdit;
  PatternEdit->setPlaceholderText(
      "Pattern with ?? wildcards, e.g. 48 8B ?? 05 ?? ?? ?? ??");
  auto *ScanGo = MakeButton("Scan", true);
  auto *ScanCancel = MakeButton("Cancel");
  ScanCancel->setEnabled(false);
  auto ActiveScan = std::make_shared<std::weak_ptr<AegisNT::OperationTask>>();
  QObject::connect(ScanCancel, &QPushButton::clicked, Page, [ActiveScan, ScanCancel] {
    if (auto Task = ActiveScan->lock()) Task->Cancel();
    ScanCancel->setEnabled(false);
  });
  QObject::connect(Page, &QObject::destroyed, [ActiveScan] {
    if (auto Task = ActiveScan->lock()) Task->Cancel();
  });
  auto *ScanStatus = new BodyLabel(
      "Scans committed readable regions of the target process "
      "(max 1000 hits, 512 MiB).");
  ScanCtrl->addWidget(PatternEdit, 1);
  ScanCtrl->addWidget(ScanGo);
  ScanCtrl->addWidget(ScanCancel);
  ScanLayout->addLayout(ScanCtrl);
  ScanLayout->addWidget(ScanStatus, 1);
  auto *ScanTable = MakeTable({"Address", "Region Base", "Protect", "Type",
                               "Context"});
  ScanTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
  ScanTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
  ScanTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
  ScanTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
  ScanTable->horizontalHeader()->setSectionResizeMode(4, QHeaderView::Stretch);
  ScanLayout->addWidget(ScanTable, 1);
  MemoryPages->addWidget(ScanTab);

  auto ScanState = std::make_shared<AegisNT::MemoryScanSnapshot>();
  ScanGo->setText("Scan / refine...");
  QObject::connect(ScanGo, &QPushButton::clicked, Page,
      [Page, Editor, PatternEdit, ScanGo, ScanCancel, ActiveScan, ScanStatus, ScanTable, ParsePidOnly, ScanState] {
    ULONG ProcessId = 0; if (!ParsePidOnly(ProcessId)) return;
    AegisNT::OperationSpec Spec{"memory.scan", "Memory scan / refinement", "Execute", {QString::number(ProcessId)}, {}};
    const QVector<AegisNT::OperationParameter> PatternField{{"pattern", "Byte pattern", "48 8B ??", false, true, PatternEdit->text()}};
    Spec.Modes.append({"first", "New pattern scan", "Scan readable committed regions, up to 512 MiB / 1000 matches. Replaces the candidate set.", true, {}, PatternField});
    const bool CanRefine = ScanState->Pid == ProcessId && ScanState->Created && !ScanState->Hits.isEmpty();
    const QString Missing = "Run an initial scan for this process first";
    Spec.Modes.append({"match", "Match a new pattern", "Re-read previous candidates. Pattern width must match the initial scan.", CanRefine, Missing, PatternField});
    Spec.Modes.append({"changed", "Keep changed bytes", "Compare each candidate with its preceding sample; keep changed values.", CanRefine, Missing, {}});
    Spec.Modes.append({"unchanged", "Keep unchanged bytes", "Compare each candidate with its preceding sample; keep identical values.", CanRefine, Missing, {}});
    auto *Dialog = new AegisNT::OperationModeDialog(Page, Spec,
        [Guard = QPointer<QWidget>(Page), Editor, revision = Editor->revision(), ProcessId, ScanGo, ScanCancel, ActiveScan, ScanStatus, ScanTable, ScanState, PatternEdit](const AegisNT::OperationSelection &S) {
      if (!Guard || Editor->revision() != revision) return;
      ScanGo->setEnabled(false); ScanCancel->setEnabled(true); ScanStatus->setText("Scanning...");
      if (S.Parameters.contains("pattern")) PatternEdit->setText(S.Parameters.value("pattern").toString());
      const auto Previous = *ScanState;
      *ActiveScan = AegisNT::SubmitOperation("Memory scan / " + S.ModeId,
          [Guard, Editor, revision, ProcessId, ScanGo, ScanCancel, ActiveScan, ScanStatus, ScanTable, ScanState, Previous, S](AegisNT::OperationTask &Task) {
        auto Result = AegisNT::ScanProcessMemory(ProcessId, S.ModeId, S.Parameters.value("pattern").toString(), Previous, Task);
        const bool Cancelled = Task.IsCancelled();
        AegisNT::OperationItemResult Item; Item.Target = QString::number(ProcessId); Item.Method = S.ModeId;
        Item.Succeeded = Result.Error.isEmpty() && !Cancelled;
        Item.State = Cancelled ? "Cancelled" : Item.Succeeded ? "Scanned" : "Failed";
        Item.Detail = Result.Error;
        Item.Data = {{"hits", Result.Snapshot.Hits.size()}, {"bytesRead", QString::number(Result.BytesRead)}, {"unreadable", Result.Unreadable}, {"truncated", Result.Truncated}};
        Task.AddResult(Item);
        QMetaObject::invokeMethod(qApp, [Guard, Editor, revision, ScanGo, ScanCancel, ActiveScan, ScanStatus, ScanTable, ScanState, Result, Cancelled] {
          if (!Guard) return;
          ScanGo->setEnabled(true);
          ScanCancel->setEnabled(false);
          ActiveScan->reset();
          if (Editor->revision() != revision) { ScanStatus->clear(); return; }
          if (Cancelled || !Result.Error.isEmpty()) {
            ScanStatus->setText(Cancelled ? "Cancelled; previous candidate set retained." : Result.Error); return;
          }
          *ScanState = Result.Snapshot;
          const bool Sorting = ScanTable->isSortingEnabled(); ScanTable->setSortingEnabled(false); ScanTable->setRowCount(0);
          for (const auto &Hit : Result.Snapshot.Hits) {
            const int Row = ScanTable->rowCount(); ScanTable->insertRow(Row);
            const QStringList Values{AegisNT::KernelResearch::Hex(Hit.Address), AegisNT::KernelResearch::Hex(Hit.RegionBase),
              QString("0x%1").arg(Hit.Protect, 0, 16), Hit.Type == MEM_PRIVATE ? "Private" : Hit.Type == MEM_IMAGE ? "Image" : "Mapped",
              QString::fromLatin1(Hit.Bytes.toHex(' '))};
            for (int C = 0; C < Values.size(); ++C) ScanTable->setItem(Row, C, new QTableWidgetItem(Values[C]));
          }
          ScanTable->setSortingEnabled(Sorting);
          ScanStatus->setText(QString("%1 candidate(s), %2 bytes read, %3 unreadable. %4")
              .arg(Result.Snapshot.Hits.size()).arg(Result.BytesRead).arg(Result.Unreadable)
              .arg(Result.Truncated ? "Limit reached; results are partial." : "Refinement compares against this sample."));
        });
      });
    }); Dialog->open();
  });
  QObject::connect(
      ScanTable, &QTableWidget::cellDoubleClicked, Page,
      [ScanTable, ScanState, Editor, MemoryTabs, Page](int row, int) {
        auto *item = ScanTable->item(row, 0);
        quint64 address = 0;
        if (!item || !AegisNT::MemoryRange::parseAddress(item->text(), address)) return;
        if (!ScanState->Created || AegisNT::ProcessCreationTime(ScanState->Pid) != ScanState->Created) {
          ShowWarningNotice(Page, "Memory", "Process exited or PID was reused.");
          return;
        }
        if (Editor->openHit(ScanState->Pid, address, ScanState->Width)) MemoryTabs->setCurrentIndex(0);
      });

  MemoryTabs->addTab("dump", "Dump", Fluent::IconType::SAVE);
  auto *DumpTab = new AegisNT::PageBase(nullptr);
  auto *DumpLayout = DumpTab->GetMainLayout();
  DumpLayout->setContentsMargins(0, 0, 0, 0);
  DumpLayout->setSpacing(KCompactPageSpacing);
  auto *ModuleRow = new QHBoxLayout;
  ConfigureToolbarLayout(ModuleRow);
  auto *ModuleBox = new ComboBox;
  auto *RefreshModulesButton = MakeButton("Refresh Modules");
  ModuleRow->addWidget(ModuleBox, 1);
  ModuleRow->addWidget(RefreshModulesButton);
  DumpLayout->addLayout(ModuleRow);
  auto *FileRow = new QHBoxLayout;
  ConfigureToolbarLayout(FileRow);
  auto *DumpFileEdit = new LineEdit;
  DumpFileEdit->setPlaceholderText(
      "Output file, empty = Data/Dumps/<module>_<pid>.bin");
  auto *DumpBrowse = MakeButton("Browse...");
  FileRow->addWidget(DumpFileEdit, 1);
  FileRow->addWidget(DumpBrowse);
  DumpLayout->addLayout(FileRow);
  auto *DumpRow = new QHBoxLayout;
  ConfigureToolbarLayout(DumpRow);
  auto *DumpModuleButton = MakeButton("Dump Module", true);
  auto *DumpBaseEdit = new LineEdit;
  DumpBaseEdit->setPlaceholderText("Base, e.g. 0x7FF612340000");
  auto *DumpSizeEdit = new LineEdit;
  DumpSizeEdit->setPlaceholderText("Size (bytes)");
  auto *DumpRangeButton = MakeButton("Dump Range");
  DumpRow->addWidget(DumpModuleButton);
  DumpRow->addWidget(DumpBaseEdit, 1);
  DumpRow->addWidget(DumpSizeEdit, 1);
  DumpRow->addWidget(DumpRangeButton);
  DumpLayout->addLayout(DumpRow);
  auto *DumpStatus = new BodyLabel(
      "Dumps module memory through the kernel read path "
      "(max 64 MiB per dump).");
  DumpLayout->addWidget(DumpStatus, 1);
  MemoryPages->addWidget(DumpTab);

  const auto ModuleRecords = std::make_shared<std::vector<INVENTORY_RECORD>>();
  const auto RefreshModules = [Page, Editor, ParsePidOnly, ModuleBox,
                               RefreshModulesButton, ModuleRecords] {
    ULONG ProcessId = 0;
    if (!ParsePidOnly(ProcessId))
      return;
    RefreshModulesButton->setEnabled(false);
    QPointer<QWidget> Guard(Page);
    AegisNT::StartBackgroundWork([Guard, Editor, revision = Editor->revision(), ProcessId, ModuleBox, RefreshModulesButton,
                 ModuleRecords] {
      const auto Modules =
          AegisNT::KernelResearch::QueryAll(IOCTL_ENUM_MODULES, {}, ProcessId);
      QMetaObject::invokeMethod(
          qApp, [Guard, Editor, revision, Modules, ModuleBox, RefreshModulesButton,
                 ModuleRecords] {
            if (!Guard)
              return;
            RefreshModulesButton->setEnabled(true);
            if (Editor->revision() != revision) return;
            ModuleBox->clear();
            *ModuleRecords = Modules;
            for (const INVENTORY_RECORD &Record : Modules) {
              ModuleBox->addItem(
                  QString("%1 @ %2 (%3 KB)")
                      .arg(QString::fromWCharArray(Record.Name))
                      .arg(AegisNT::KernelResearch::Hex(Record.Address))
                      .arg(Record.SizeBytes / 1024));
            }
            if (Modules.empty())
              ModuleBox->addItem("(no modules enumerated)");
          });
    });
  };
  QObject::connect(RefreshModulesButton, &QPushButton::clicked, Page,
                   RefreshModules);
  QObject::connect(MemoryTabs, &TabBar::currentChanged, Page,
                   [Editor, RefreshModules](int Index) {
                     if (Index == 4 && !Editor->kernel())
                       RefreshModules();
                   });

  const auto RunDump = [Page, Editor, ParsePidOnly, DumpFileEdit, DumpStatus](
                           ULONG_PTR Base, ULONG64 Size, const QString &Name) {
    ULONG ProcessId = 0;
    if (!ParsePidOnly(ProcessId))
      return;
    if (Base == 0) {
      ShowWarningNotice(Page, "Memory", "Enter a valid dump base address.");
      return;
    }
    QString Path = DumpFileEdit->text().trimmed();
    if (Path.isEmpty()) {
      QDir DumpDir(AegisRuntimeDirPath());
      DumpDir.mkpath("Data/Dumps");
      Path = DumpDir.filePath(QString("Data/Dumps/%1_%2.bin")
                                  .arg(Name.isEmpty() ? "range" : Name)
                                  .arg(ProcessId));
    }
    DumpStatus->setText(QString("Dumping %1 byte(s) from %2 ...")
                            .arg(Size)
                            .arg(AegisNT::KernelResearch::Hex(Base)));
    QPointer<QWidget> Guard(Page);
    AegisNT::StartBackgroundWork([Guard, Editor, revision = Editor->revision(), ProcessId, Base, Size, Path, DumpStatus] {
      QDir().mkpath(QFileInfo(Path).absolutePath());
      QFile Output(Path);
      ULONG64 Written = 0;
      NTSTATUS LastError = 0;
      if (Output.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        unsigned char Buffer[4096];
        while (Written < Size) {
          ULONG Take = static_cast<ULONG>(
              std::min<ULONG64>(sizeof(Buffer), Size - Written));
          ULONG Read = 0;
          if (!ReadMemory(ProcessId, Base + Written, Buffer, Take, &Read) ||
              Read == 0) {
            LastError = G_LastAegisCoreError;
            break;
          }
          if (Output.write(reinterpret_cast<const char *>(Buffer), Read) !=
              Read) {
            LastError = -1;
            break;
          }
          Written += Read;
        }
        Output.close();
      }
      QMetaObject::invokeMethod(
          qApp, [Guard, Editor, revision, Path, Written, Size, LastError, DumpStatus] {
            if (!Guard || Editor->revision() != revision)
              return;
            if (Written == 0) {
              DumpStatus->setText(
                  QString("Dump failed (error %1).").arg(LastError));
              ShowErrorNotice(Guard, "Memory",
                              QString("Dump failed (error %1).")
                                  .arg(LastError));
              return;
            }
            const QString Message =
                Written == Size
                    ? QString("Dumped %1 byte(s) to %2.")
                          .arg(Written)
                          .arg(QDir::toNativeSeparators(Path))
                    : QString("Partial dump: %1 of %2 byte(s) to %3 "
                              "(error %4).")
                          .arg(Written)
                          .arg(Size)
                          .arg(QDir::toNativeSeparators(Path))
                          .arg(LastError);
            DumpStatus->setText(Message);
            if (Written == Size)
              ShowSuccessNotice(Guard, "Memory", Message);
            else
              ShowWarningNotice(Guard, "Memory", Message);
          });
    });
  };
  QObject::connect(DumpBrowse, &QPushButton::clicked, Page,
                   [Page, DumpFileEdit] {
                     const QString Path = FluentFileDialog::getSaveFileName(
                         Page, "Dump output file", QString(),
                         "Binary files (*.bin);;All files (*)");
                     if (!Path.isEmpty())
                       DumpFileEdit->setText(Path);
                   });
  QObject::connect(
      DumpModuleButton, &QPushButton::clicked, Page,
      [Page, ModuleBox, ModuleRecords, DumpStatus, RunDump] {
        const int Index = ModuleBox->currentIndex();
        if (Index < 0 || Index >= static_cast<int>(ModuleRecords->size())) {
          ShowWarningNotice(Page, "Memory",
                            "Refresh and select a module first.");
          return;
        }
        const INVENTORY_RECORD &Record = ModuleRecords->at(Index);
        RunDump(Record.Address, std::min<ULONG64>(Record.SizeBytes,
                                                  64ull << 20),
                QString::fromWCharArray(Record.Name));
      });
  QObject::connect(
      DumpRangeButton, &QPushButton::clicked, Page,
      [DumpBaseEdit, DumpSizeEdit, DumpStatus, RunDump] {
        const ULONG_PTR Base =
            DumpBaseEdit->text().trimmed().toULongLong(nullptr, 0);
        const ULONG64 Size =
            DumpSizeEdit->text().trimmed().toULongLong(nullptr, 0);
        RunDump(Base, Size, QString());
      });

  MemoryTabs->addTab("pte", "PTE Walk", Fluent::IconType::COMMAND_PROMPT);
  auto *PteTab = new AegisNT::PageBase(nullptr);
  auto *PteLayout = PteTab->GetMainLayout();
  PteLayout->setContentsMargins(0, 0, 0, 0);
  PteLayout->setSpacing(KCompactPageSpacing);
  auto *PteRow = new QHBoxLayout;
  ConfigureToolbarLayout(PteRow);
  auto *WalkButton = MakeButton("Walk Page Tables", true);
  auto *WalkStatus = new BodyLabel("Walks the page tables for the selected space and start address.");
  PteRow->addWidget(WalkButton);
  PteRow->addWidget(WalkStatus, 1);
  PteLayout->addLayout(PteRow);
  auto *WalkTable = MakeTable({"Level", "Entry Physical", "Entry Value",
                               "Next Physical", "Flags"});
  WalkTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
  WalkTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
  WalkTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
  WalkTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
  WalkTable->horizontalHeader()->setSectionResizeMode(4, QHeaderView::Stretch);
  PteLayout->addWidget(WalkTable, 1);
  MemoryPages->addWidget(PteTab);

  QObject::connect(
      WalkButton, &QPushButton::clicked, Page,
      [Page, Editor, WalkButton, WalkStatus, WalkTable] {
        quint32 PidValue = 0;
        quint64 AddressValue = 0;
        if ((!Editor->kernel() && !Editor->processId(PidValue)) || !Editor->startAddress(AddressValue)) {
          ShowWarningNotice(Page, "Memory", "Enter a valid target and start address.");
          return;
        }
        WalkButton->setEnabled(false);
        WalkStatus->setText("Walking page tables...");
        QPointer<QWidget> Guard(Page);
        AegisNT::StartBackgroundWork([Guard, Editor, revision = Editor->revision(), Pid = static_cast<ULONG>(PidValue), AddressValue,
                     WalkButton, WalkStatus, WalkTable] {
          std::vector<INVENTORY_RECORD> Records;
          INVENTORY_LIST_HEADER Header{};
          const bool Success =
              QueryPteWalk(Pid, AddressValue, Records, &Header);
          QMetaObject::invokeMethod(
              qApp, [Guard, Editor, revision, Success, Records, WalkButton, WalkStatus,
                     WalkTable] {
                if (!Guard)
                  return;
                WalkButton->setEnabled(true);
                if (Editor->revision() != revision) return;
                WalkTable->setRowCount(0);
                if (!Success || Records.empty()) {
                  const QString Message =
                      QString("Page-table walk failed (error %1).")
                          .arg(G_LastAegisCoreError);
                  WalkStatus->setText(Message);
                  ShowErrorNotice(Guard, "Memory", Message);
                  return;
                }
                for (const INVENTORY_RECORD &Record : Records) {
                  const int Row = WalkTable->rowCount();
                  WalkTable->insertRow(Row);
                  const QStringList Values{
                      QString::fromWCharArray(Record.Name),
                      AegisNT::KernelResearch::Hex(Record.Address),
                      AegisNT::KernelResearch::Hex(Record.Value[0]),
                      Record.Value[1]
                          ? AegisNT::KernelResearch::Hex(Record.Value[1])
                          : "-",
                      QString::fromWCharArray(Record.Detail)};
                  for (int Column = 0; Column < Values.size(); ++Column)
                    WalkTable->setItem(Row, Column,
                                       new QTableWidgetItem(Values[Column]));
                }
                WalkStatus->setText(QString("%1 level(s) walked.").arg(Records.size()));
              });
        });
      });

  MemoryTabs->addTab("region", "Region Ops", Fluent::IconType::EDIT);
  auto *OpsTab = new AegisNT::PageBase(nullptr);
  auto *OpsLayout = OpsTab->GetMainLayout();
  OpsLayout->setContentsMargins(0, 0, 0, 0);
  OpsLayout->setSpacing(KCompactPageSpacing);
  auto *ProtectRow = new QHBoxLayout;
  ConfigureToolbarLayout(ProtectRow);
  auto *OpsAddrEdit = new LineEdit;
  OpsAddrEdit->setPlaceholderText("Address, e.g. 0x7FF612340000");
  auto *OpsSizeEdit = new LineEdit;
  OpsSizeEdit->setPlaceholderText("Size (bytes)");
  auto *OpsProtectBox = new ComboBox;
  OpsProtectBox->addItems({"PAGE_NOACCESS", "PAGE_READONLY",
                           "PAGE_READWRITE", "PAGE_EXECUTE_READ",
                           "PAGE_EXECUTE_READWRITE"});
  OpsProtectBox->setCurrentIndex(2);
  auto *OpsApplyButton = MakeButton("Change Protect");
  ProtectRow->addWidget(OpsAddrEdit, 1);
  ProtectRow->addWidget(OpsSizeEdit, 1);
  ProtectRow->addWidget(OpsProtectBox);
  ProtectRow->addWidget(OpsApplyButton);
  OpsLayout->addLayout(ProtectRow);
  auto *AllocRow = new QHBoxLayout;
  ConfigureToolbarLayout(AllocRow);
  auto *OpsAllocSizeEdit = new LineEdit;
  OpsAllocSizeEdit->setPlaceholderText("Alloc size (bytes)");
  auto *OpsAllocProtectBox = new ComboBox;
  OpsAllocProtectBox->addItems({"PAGE_READWRITE", "PAGE_EXECUTE_READWRITE",
                                "PAGE_EXECUTE_READ"});
  auto *OpsAllocReserveCheck = new CheckBox("Reserve only");
  auto *OpsAllocButton = MakeButton("Allocate");
  auto *OpsFreeEdit = new LineEdit;
  OpsFreeEdit->setPlaceholderText("Free base address");
  auto *OpsFreeButton = MakeButton("Free");
  AllocRow->addWidget(OpsAllocSizeEdit, 1);
  AllocRow->addWidget(OpsAllocProtectBox);
  AllocRow->addWidget(OpsAllocReserveCheck);
  AllocRow->addWidget(OpsAllocButton);
  AllocRow->addWidget(OpsFreeEdit, 1);
  AllocRow->addWidget(OpsFreeButton);
  OpsLayout->addLayout(AllocRow);
  auto *OpsStatus = new BodyLabel(
      "Kernel-mode region control: protection changes, allocation, and "
      "release in the target process (PID above).");
  OpsStatus->setWordWrap(true);
  OpsLayout->addWidget(OpsStatus, 1);
  MemoryPages->addWidget(OpsTab);

  QObject::connect(
      OpsApplyButton, &QPushButton::clicked, Page,
      [Page, ParsePidOnly, OpsAddrEdit, OpsSizeEdit, OpsProtectBox,
       OpsStatus] {
        ULONG ProcessId = 0;
        if (!ParsePidOnly(ProcessId))
          return;
        const ULONG_PTR Target =
            OpsAddrEdit->text().trimmed().toULongLong(nullptr, 0);
        const ULONG64 Size =
            OpsSizeEdit->text().trimmed().toULongLong(nullptr, 0);
        if (Target == 0 || Size == 0) {
          ShowWarningNotice(Page, "Memory",
                            "Enter a valid address and size.");
          return;
        }
        const ULONG ProtectTable[] = {PAGE_NOACCESS, PAGE_READONLY,
                                      PAGE_READWRITE, PAGE_EXECUTE_READ,
                                      PAGE_EXECUTE_READWRITE};
        ULONG OldProtect = 0;
        if (!KernelProtectMemory(ProcessId, Target, Size,
                                 ProtectTable[OpsProtectBox->currentIndex()],
                                 &OldProtect)) {
          const QString Message =
              QString("Change protect failed (error %1).")
                  .arg(G_LastAegisCoreError);
          OpsStatus->setText(Message);
          ShowErrorNotice(Page, "Memory", Message);
          return;
        }
        const QString Message =
            QString("Protection changed; old protect 0x%1.")
                .arg(OldProtect, 8, 16, QLatin1Char('0'))
                .toUpper();
        OpsStatus->setText(Message);
        ShowSuccessNotice(Page, "Memory", Message);
      });
  QObject::connect(
      OpsAllocButton, &QPushButton::clicked, Page,
      [Page, ParsePidOnly, OpsAllocSizeEdit, OpsAllocProtectBox,
       OpsAllocReserveCheck, OpsStatus] {
        ULONG ProcessId = 0;
        if (!ParsePidOnly(ProcessId))
          return;
        const ULONG64 Size =
            OpsAllocSizeEdit->text().trimmed().toULongLong(nullptr, 0);
        if (Size == 0 || Size > (256ull << 20)) {
          ShowWarningNotice(Page, "Memory",
                            "Alloc size must be 1 byte - 256 MiB.");
          return;
        }
        const ULONG ProtectTable[] = {PAGE_READWRITE,
                                      PAGE_EXECUTE_READWRITE,
                                      PAGE_EXECUTE_READ};
        ULONG_PTR Base = 0;
        if (!KernelAllocMemory(ProcessId, Size,
                               ProtectTable[OpsAllocProtectBox->currentIndex()],
                               OpsAllocReserveCheck->isChecked(), &Base)) {
          const QString Message =
              QString("Allocate failed (error %1).")
                  .arg(G_LastAegisCoreError);
          OpsStatus->setText(Message);
          ShowErrorNotice(Page, "Memory", Message);
          return;
        }
        const QString Message =
            QString("Allocated at %1.")
                .arg(AegisNT::KernelResearch::Hex(Base));
        OpsStatus->setText(Message);
        ShowSuccessNotice(Page, "Memory", Message);
      });
  QObject::connect(
      OpsFreeButton, &QPushButton::clicked, Page,
      [Page, ParsePidOnly, OpsFreeEdit, OpsStatus] {
        ULONG ProcessId = 0;
        if (!ParsePidOnly(ProcessId))
          return;
        const ULONG_PTR Base =
            OpsFreeEdit->text().trimmed().toULongLong(nullptr, 0);
        if (Base == 0) {
          ShowWarningNotice(Page, "Memory", "Enter a valid base address.");
          return;
        }
        if (!KernelFreeMemory(ProcessId, Base)) {
          const QString Message =
              QString("Free failed (error %1).").arg(G_LastAegisCoreError);
          OpsStatus->setText(Message);
          ShowErrorNotice(Page, "Memory", Message);
          return;
        }
        const QString Message = QString("Region at %1 released.")
                                    .arg(AegisNT::KernelResearch::Hex(Base));
        OpsStatus->setText(Message);
        ShowSuccessNotice(Page, "Memory", Message);
      });

  Layout->addWidget(MemoryPages, 1);
  QObject::connect(MemoryTabs, &TabBar::currentChanged, MemoryPages,
                   &QStackedWidget::setCurrentIndex);
  QObject::connect(MemoryPages, &QStackedWidget::currentChanged, MemoryTabs,
                   &TabBar::setCurrentIndex);
  QObject::connect(
      ScanButton, &QPushButton::clicked, Page,
      [Page, Editor, ParsePidOnly, ScanButton, SuspectTable, SuspectStatus] {
        ULONG PidValue = 0;
        if (!ParsePidOnly(PidValue)) return;
        ScanButton->setEnabled(false);
        SuspectStatus->setText("Scanning...");
        QPointer<QWidget> Guard(Page);
        AegisNT::StartBackgroundWork([Guard, Editor, revision = Editor->revision(), PidValue, ScanButton, SuspectTable, SuspectStatus] {
          SUSPECT_MEMORY_OUTPUT Output{};
          const bool Success = SuspiciousMemoryScan(
              static_cast<ULONG>(PidValue), &Output);
          QMetaObject::invokeMethod(
              qApp,
              [Guard, Editor, revision, PidValue, ScanButton, SuspectTable, SuspectStatus,
               Success, Output]() {
                if (!Guard)
                  return;
                ScanButton->setEnabled(true);
                if (Editor->revision() != revision) return;
                SuspectTable->setRowCount(0);
                if (!Success) {
                  const QString Message =
                      QString("Scan failed (error %1)")
                          .arg(G_LastAegisCoreError);
                  SuspectStatus->setText(Message);
                  ShowErrorNotice(Guard, "Memory", Message);
                  return;
                }
                for (ULONG Index = 0; Index < Output.Count; ++Index) {
                  const SUSPECT_MEMORY_REGION &Region =
                      Output.Regions[Index];
                  const int Row = SuspectTable->rowCount();
                  SuspectTable->insertRow(Row);
                  SuspectTable->setItem(
                      Row, 0,
                      new QTableWidgetItem(
                          QString("0x%1")
                              .arg(Region.Base, 16, 16, QLatin1Char('0'))
                              .toUpper()));
                  SuspectTable->setItem(
                      Row, 1,
                      new QTableWidgetItem(
                          QString("%1 bytes").arg(Region.Size)));
                  SuspectTable->setItem(
                      Row, 2,
                      new QTableWidgetItem(QString("0x%1")
                                               .arg(Region.Protect, 8, 16,
                                                    QLatin1Char('0'))
                                               .toUpper()));
                  SuspectTable->setItem(
                      Row, 3,
                      new QTableWidgetItem(
                          Region.Type == 0x00020000 /* MEM_PRIVATE */
                              ? "Private"
                              : QString("0x%1")
                                    .arg(Region.Type, 8, 16,
                                         QLatin1Char('0'))));
                  SuspectTable->setItem(
                      Row, 4,
                      new QTableWidgetItem(
                          Region.Flags & SUSPECT_FLAG_UNBACKED_EXEC
                              ? "Unbacked executable"
                              : "-"));
                }
                const QString Message =
                    QString("%1 suspect region(s) in PID %2 "
                            "(%3 total scanned)")
                        .arg(Output.Count)
                        .arg(PidValue)
                        .arg(Output.TotalCount);
                SuspectStatus->setText(Message);
              });
        });
      });
  Editor->onTargetChanged = [=] {
    for (QWidget *tab : {SuspectPage, ScanTab, DumpTab, OpsTab})
      tab->setEnabled(!Editor->kernel());
    ModuleRecords->clear(); ModuleBox->clear();
    WalkTable->setRowCount(0); SuspectTable->setRowCount(0);
    WalkStatus->clear(); SuspectStatus->clear(); DumpStatus->clear();
    quint32 pid = 0;
    if (!Editor->processId(pid) || pid != ScanState->Pid) {
      *ScanState = {}; ScanTable->setRowCount(0); ScanStatus->clear();
    }
  };
  QObject::connect(MemoryTabs, &TabBar::currentChanged, Page,
      [PhysicalTable](int Index) {
        if (Index != 1) return;
        const auto Records = AegisNT::KernelResearch::QueryAll(IOCTL_QUERY_MEMORY);
        PhysicalTable->setSortingEnabled(false); PhysicalTable->setRowCount(0);
        for (const auto &Record : Records) {
          const int Row = PhysicalTable->rowCount(); PhysicalTable->insertRow(Row);
          const quint64 End = Record.Address + Record.SizeBytes;
          const QStringList Values{QString::number(Record.Value[0]),
            AegisNT::KernelResearch::Hex(Record.Address),
            AegisNT::KernelResearch::Hex(End), QString::number(Record.SizeBytes),
            QString::number(Record.SizeBytes / (1024 * 1024)) + " MiB"};
          for (int Column = 0; Column < Values.size(); ++Column)
            PhysicalTable->setItem(Row, Column, new QTableWidgetItem(Values[Column]));
        }
        PhysicalTable->setSortingEnabled(true);
      });
  return Page;
}

#include "Source/UI/Pages/DriverPage.cpp"

QWidget *CreateDriverPage() { return new DriverManagerPage; }

#include "Source/UI/Pages/ServicePage.cpp"

QWidget *CreateServiceManagerPage() { return new ServiceManagerPage; }
