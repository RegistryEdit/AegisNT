#include "KernelDiagnosticsPage.h"
#include "../Common/Widgets/FluentCompatibility.h"
#include "../../Services/BackgroundWorkers.h"
#include "../../Services/IoTraceStatistics.h"
#include <QFluent/TableView.h>
#include <QFluent/TabBar.h>
#include <QStackedLayout>
#include <QFluent/Splitter.h>
#include <QFluent/ComboBox.h>
#include <QFluent/CheckBox.h>
#include <QStandardItemModel>
#include <QSortFilterProxyModel>
#include <QJsonDocument>
#include <QJsonArray>
#include <QSaveFile>
#include <QTimer>
#include <QHeaderView>
#include <QIntValidator>
#include <QDoubleValidator>
#include <QShowEvent>
#include <deque>
#include <map>

namespace AegisNT {
namespace {
using namespace AegisDiagnostics;
QString Wide(const uint16_t* Value, int Limit) {
    int Length = 0; while (Length < Limit && Value[Length]) ++Length;
    return QString::fromUtf16(reinterpret_cast<const char16_t*>(Value), Length);
}
QString OperationName(unsigned Operation) {
    switch (Operation) { case 0: return "Create"; case 3: return "Read"; case 4: return "Write";
    case 6: return "Set information"; case 9: return "Flush"; case 14: return "Device control"; default: return QString::number(Operation); }
}
QString NtStatus(int32_t Status) { return Status == 0 ? "Success" : DiagnosticsHex(uint32_t(Status)); }
class KernelDiagnosticsPage final : public QWidget {
public:
    explicit KernelDiagnosticsPage(std::shared_ptr<IKernelDiagnosticsService> Given, QWidget* Parent = nullptr)
        : QWidget(Parent), Service(Given ? std::move(Given) : CreateKernelDiagnosticsService()) {
        setObjectName("KernelDiagnosticsPage");
        auto Layout = new QVBoxLayout(this); Layout->setContentsMargins(12, 12, 12, 12);
        auto Toolbar = new QHBoxLayout;
        Pid = new LineEdit; Pid->setPlaceholderText("PID (0 = all)"); Pid->setText("0"); Pid->setMaximumWidth(155);
        Tid = new LineEdit; Tid->setPlaceholderText("Thread ID"); Tid->setMaximumWidth(155);
        Pid->setObjectName("DiagnosticsPid"); Tid->setObjectName("DiagnosticsTid");
        Pid->setValidator(new QIntValidator(0, INT_MAX, Pid)); Tid->setValidator(new QIntValidator(1, INT_MAX, Tid));
        CaptureButton = new PrimaryPushButton("Capture"); CaptureButton->setObjectName("DiagnosticsCapture");
        CancelButton = new PushButton("Cancel"); CancelButton->setEnabled(false);
        auto ExportJson = new PushButton("Export JSON"); auto ExportCsv = new PushButton("Export CSV");
        Search = new SearchLineEdit; Search->setPlaceholderText("Search results");
        for (QWidget* Control : std::initializer_list<QWidget*>{Pid, Tid, CaptureButton, CancelButton, ExportJson, ExportCsv}) Toolbar->addWidget(Control);
        Toolbar->addWidget(Search, 1); Layout->addLayout(Toolbar);
        Status = new BodyLabel("Select a diagnostic and capture."); Status->setWordWrap(true); Status->setObjectName("DiagnosticsStatus");
        Layout->addWidget(Status);
        Tabs = new TabBar; Tabs->setAddButtonVisible(false); Tabs->setTabsClosable(false); Tabs->setMovable(false);
        Tabs->setObjectName("DiagnosticsTabs"); Layout->addWidget(Tabs);
        auto Container = new QWidget; Pages = new QStackedLayout(Container); Layout->addWidget(Container, 1);
        const QStringList Titles{"Thread stacks / waits", "VAD tree", "I/O latency", "ALPC / shared Sections"};
        for (int Index = 0; Index < 4; ++Index) {
            Tabs->addTab(QString::number(Index), Titles[Index]);
            auto Panel = new QWidget; auto PanelLayout = new QVBoxLayout(Panel); PanelLayout->setContentsMargins(0, 0, 0, 0);
            if (Index == 2) BuildIoControls(PanelLayout);
            Models[Index] = new QStandardItemModel(this);
            Proxies[Index] = new QSortFilterProxyModel(this); Proxies[Index]->setSourceModel(Models[Index]);
            Proxies[Index]->setFilterCaseSensitivity(Qt::CaseInsensitive); Proxies[Index]->setFilterKeyColumn(-1);
            Proxies[Index]->setRecursiveFilteringEnabled(true);
            QAbstractItemView* View;
            if (Index == 1 || Index == 3) {
                auto Tree = new FluentTreeView; Tree->setUniformRowHeights(true); Tree->setSortingEnabled(true); View = Tree;
            } else { auto Table = new TableView; Table->setSortingEnabled(true); Table->setWordWrap(false); View = Table; }
            View->setObjectName("DiagnosticsView" + QString::number(Index));
            View->setModel(Proxies[Index]); View->setEditTriggers(QAbstractItemView::NoEditTriggers);
            View->setSelectionBehavior(QAbstractItemView::SelectRows); View->setAlternatingRowColors(false);
            Views[Index] = View;
            if (Index == 2) {
                auto Split = new Splitter(Qt::Vertical); Split->addWidget(StatisticsView); Split->addWidget(View);
                Split->setStretchFactor(0, 1); Split->setStretchFactor(1, 2); PanelLayout->addWidget(Split, 1);
            } else PanelLayout->addWidget(View, 1);
            Pages->addWidget(Panel);
            connect(View->selectionModel(), &QItemSelectionModel::currentRowChanged, this, [this, Index](const QModelIndex& Current) {
                auto Item = Models[Index]->itemFromIndex(Proxies[Index]->mapToSource(Current.siblingAtColumn(0)));
                if (Item) Details->setPlainText(Item->data(Qt::UserRole).toString());
            });
        }
        Details = new PlainTextEdit; Details->setReadOnly(true); Details->setMaximumHeight(135); Details->setPlaceholderText("Select a row for details"); Layout->addWidget(Details);
        connect(Tabs, &TabBar::currentChanged, this, [this](int Index) {
            Pages->setCurrentIndex(Index); Tid->setVisible(Index == 0); CaptureButton->setVisible(Index != 2);
            CancelButton->setVisible(Index != 2); Details->clear(); Search->clear();
        });
        connect(Search, &SearchLineEdit::textChanged, this, [this](const QString& Text) {
            Proxies[Tabs->currentIndex()]->setFilterFixedString(Text);
        });
        connect(CaptureButton, &PushButton::clicked, this, [this] { Capture(); });
        connect(CancelButton, &PushButton::clicked, this, [this] { Cancel->store(true); SetStatus("Cancelling..."); });
        connect(ExportJson, &PushButton::clicked, this, [this] { Export(false); });
        connect(ExportCsv, &PushButton::clicked, this, [this] { Export(true); });
        PollTimer = new QTimer(this); PollTimer->setInterval(500);
        connect(PollTimer, &QTimer::timeout, this, [this] { PollTrace(false); });
        Tabs->setCurrentIndex(0);
    }
    ~KernelDiagnosticsPage() override { Cancel->store(true); }
    void Preset(quint32 ProcessId, quint32 ThreadId, int Tab) {
        Pid->setText(QString::number(ProcessId)); Tid->setText(ThreadId ? QString::number(ThreadId) : QString()); Tabs->setCurrentIndex(Tab);
    }
private:
    void SetStatus(const QString& Text) { SetLocalizedText(Status, Text); }
    void BuildIoControls(QVBoxLayout* Layout) {
        auto Row = new QHBoxLayout;
        FileLayerBox = new CheckBox("Files"); FileLayerBox->setChecked(true);
        DiskLayerBox = new CheckBox("Selected disk"); Disk = new LineEdit; Disk->setText("0"); Disk->setMaximumWidth(65);
        Disk->setValidator(new QIntValidator(0, 4095, Disk));
        Prefix = new LineEdit; Prefix->setPlaceholderText("File path prefix (NT path, optional)");
        Slow = new LineEdit; Slow->setText("10"); Slow->setMaximumWidth(75); Slow->setValidator(new QDoubleValidator(0, 1e9, 3, Slow));
        StartButton = new PrimaryPushButton("Start trace"); StopButton = new PushButton("Stop trace"); StopButton->setEnabled(false);
        StartButton->setObjectName("DiagnosticsStartTrace"); StopButton->setObjectName("DiagnosticsStopTrace");
        Row->addWidget(FileLayerBox); Row->addWidget(DiskLayerBox); Row->addWidget(Disk); Row->addWidget(Prefix, 1);
        Row->addWidget(new BodyLabel("Slow (ms)")); Row->addWidget(Slow); Row->addWidget(StartButton); Row->addWidget(StopButton);
        Layout->addLayout(Row);
        auto GroupRow = new QHBoxLayout; GroupRow->addWidget(new BodyLabel("Aggregate by"));
        Group = new ComboBox; Group->addItems({"Process", "File", "Disk", "Operation"});
        Group->setCurrentIndex(0); GroupRow->addWidget(Group); GroupRow->addStretch();
        Layout->addLayout(GroupRow);
        StatisticsModel = new QStandardItemModel(this); StatisticsView = new TableView; StatisticsView->setModel(StatisticsModel);
        StatisticsView->setEditTriggers(QAbstractItemView::NoEditTriggers); StatisticsView->setSortingEnabled(true);
        connect(Group, &ComboBox::currentIndexChanged, this, [this] { RenderStatistics(); });
        connect(StartButton, &PushButton::clicked, this, [this] { StartTrace(); });
        connect(StopButton, &PushButton::clicked, this, [this] { StopRequested = true; StopButton->setEnabled(false); PollTrace(true); });
    }
    void Capture() {
        if (Busy) return;
        const int Tab = Tabs->currentIndex(); if (Tab == 2) return;
        bool PidOk = false, TidOk = false; DWORD ProcessId = Pid->text().toUInt(&PidOk); DWORD ThreadId = Tid->text().toUInt(&TidOk);
        if (!PidOk || (Tab == 1 && !ProcessId) || (Tab == 0 && (!TidOk || !ThreadId))) { SetStatus("Enter a valid PID / thread ID."); return; }
        Busy = true; Cancel->store(false); CaptureButton->setEnabled(false); CancelButton->setEnabled(true); SetStatus("Capturing; symbols may take time on first use...");
        QPointer<KernelDiagnosticsPage> Page(this); auto Client = Service; auto Token = Cancel;
        if (!StartBackgroundWork([Page, Client, Token, Tab, ProcessId, ThreadId] {
            auto Result = Client->Capture(Tab, ProcessId, ThreadId, *Token);
            QMetaObject::invokeMethod(QCoreApplication::instance(), [Page, Result = std::move(Result), Tab]() mutable {
                if (!Page) return;
                Page->Busy = false; Page->CaptureButton->setEnabled(true); Page->CancelButton->setEnabled(false);
                Page->Results[Tab] = DiagnosticsJson(Result); Page->RenderCapture(Tab, Result);
                Page->SetStatus(Result.Error.isEmpty() ? QString("Records: %1 | NTSTATUS: %2 | Flags: %3 | %4")
                    .arg(Result.Records.size()).arg(NtStatus(Result.Header.Status)).arg(Result.Header.Flags).arg(Result.Extra["SymbolStatus"].toString()) : Result.Error);
            }, Qt::QueuedConnection);
        })) { Busy = false; CaptureButton->setEnabled(true); CancelButton->setEnabled(false); SetStatus("Application is shutting down."); }
    }
    QStandardItem* AddRow(QStandardItem* Parent, const QStringList& Cells, const QJsonObject& Data = {}) {
        QList<QStandardItem*> Items;
        for (const auto& Cell : Cells) { auto Item = new QStandardItem(Cell); Item->setEditable(false); Items.append(Item); }
        Items[0]->setData(QString::fromUtf8(QJsonDocument(Data).toJson(QJsonDocument::Indented)), Qt::UserRole);
        Parent->appendRow(Items); return Items[0];
    }
    void RenderCapture(int Tab, const DiagnosticsResult& Result) {
        auto Model = Models[Tab]; Model->clear(); Views[Tab]->setUpdatesEnabled(false);
        auto Root = Model->invisibleRootItem();
        const auto JsonRecords = Results[Tab]["Records"].toArray();
        if (Tab == 0) {
            Model->setHorizontalHeaderLabels({"Source", "PID", "TID", "Address", "Symbol / Object", "State / Detail"});
            auto Symbols = Result.Extra["KernelSymbols"].toArray(); int Index = 0;
            for (const auto& Item : Result.Records) {
                QString Symbol = Index < Symbols.size() ? Symbols[Index].toObject()["Symbol"].toString() : QString();
                AddRow(Root, {"Kernel", QString::number(Item.ProcessId), QString::number(Item.ThreadId), DiagnosticsHex(Item.Address), Symbol, NtStatus(Item.Status)}, JsonRecords[Index++].toObject());
            }
            for (const auto& Frame : Result.Extra["Frames"].toArray()) {
                auto Item = Frame.toObject(); AddRow(Root, {"User (PSS)", Pid->text(), Tid->text(), Item["Address"].toString(),
                    Item["Module"].toString() + "!" + Item["Symbol"].toString(), Result.Extra["Architecture"].toString()}, Item);
            }
            const auto Wait = Result.Extra["WaitChain"].toObject();
            for (const auto& Node : Wait["Nodes"].toArray()) {
                const auto Item = Node.toObject(); AddRow(Root, {Wait["Cycle"].toBool() ? "Wait cycle" : "Wait chain",
                    QString::number(Item["ProcessId"].toInt()), QString::number(Item["ThreadId"].toInt()), QString(), Item["Name"].toString(),
                    QString("Type %1 / Status %2").arg(Item["Type"].toInt()).arg(Item["Status"].toInt())}, Item);
            }
            if (Result.Extra.contains("Error") || Wait["Status"].toInt() != 0)
                AddRow(Root, {"Diagnostic", "", "", "", Result.Extra["Error"].toString(), "WCT: " + QString::number(Wait["Status"].toInt())}, Result.Extra);
        } else if (Tab == 1) {
            Model->setHorizontalHeaderLabels({"VAD node", "Start", "End (exclusive)", "Protection index", "Commit pages", "Private", "VAD type", "File", "Status"});
            std::map<quint64, QStandardItem*> Nodes;
            // 驱动先枚举父节点再枚举子节点；此处保持真实的树形层级。
            int Index = 0;
            for (const auto& Item : Result.Records) {
                auto Found = Nodes.find(Item.ParentId); auto Parent = Found == Nodes.end() ? Root : Found->second;
                Nodes[Item.Id] = AddRow(Parent, {DiagnosticsHex(Item.Id), DiagnosticsHex(Item.Address), DiagnosticsHex(Item.EndAddress),
                    QString::number(Item.Values[0]), QString::number(Item.Values[1]), Item.Values[2] ? "Yes" : "No", QString::number(Item.Values[3]),
                    Wide(Item.Path, 260), NtStatus(Item.Status)}, JsonRecords[Index++].toObject());
            }
            static_cast<FluentTreeView*>(Views[Tab])->expandToDepth(1);
        } else {
            Model->setHorizontalHeaderLabels({"Process / Object", "Kind / Relation", "Identity", "Peer / ControlArea", "Address / Handle", "Name / Path", "Status"});
            std::map<DWORD, QStandardItem*> Processes; std::map<quint64, QStandardItem*> Ports;
            std::map<quint64, DWORD> Owners;
            for (const auto& Item : Result.Records) if (Item.Kind == AlpcPort) Owners[Item.Id] = static_cast<DWORD>(Item.Values[1]);
            int Index = 0;
            for (const auto& Item : Result.Records) {
                auto& Parent = Processes[Item.ProcessId];
                if (!Parent) Parent = AddRow(Root, {QString::number(Item.ProcessId), "Process", "", "", "", "", ""});
                const QString Kind = Item.Kind == AlpcPort ? "ALPC Port" : Item.Kind == SectionHandle ? "Section handle" : Item.Kind == SectionMapping ? "Mapped view" : "Diagnostic";
                auto Node = AddRow(Parent, {QString::number(Item.ProcessId), Kind, DiagnosticsHex(Item.Id), DiagnosticsHex(Item.RelatedId),
                    DiagnosticsHex(Item.Kind == SectionMapping ? Item.Address : Item.Values[0]), Wide(Item.Name, 128) + " " + Wide(Item.Path, 260), NtStatus(Item.Status)}, JsonRecords[Index++].toObject());
                if (Item.Kind == AlpcPort) {
                    const QStringList Relations{"Connection port", "Server port", "Client port"};
                    for (int Peer = 0; Peer < 3; ++Peer) if (Item.Values[Peer + 2]) {
                        const quint64 PeerId = Item.Values[Peer + 2]; auto Owner = Owners.find(PeerId);
                        AddRow(Node, {Owner == Owners.end() ? "Unknown PID" : QString::number(Owner->second), Relations[Peer], DiagnosticsHex(PeerId), "", "", "", "Observed"});
                    }
                }
            }
            static_cast<FluentTreeView*>(Views[Tab])->expandToDepth(0);
        }
        ResizeColumns(Tab); Views[Tab]->setUpdatesEnabled(true);
    }
    void ResizeColumns(int Tab) {
        auto Header = qobject_cast<QTableView*>(Views[Tab]) ? static_cast<QTableView*>(Views[Tab])->horizontalHeader() : static_cast<QTreeView*>(Views[Tab])->header();
        Header->setDefaultSectionSize(155); Header->setSectionResizeMode(QHeaderView::Interactive); Header->setStretchLastSection(true);
    }
    void StartTrace() {
        if (TraceBusy || TraceRunning) return;
        bool Ok = false; DWORD ProcessId = Pid->text().toUInt(&Ok);
        if (!Ok || (!FileLayerBox->isChecked() && !DiskLayerBox->isChecked()) || Prefix->text().size() >= 260) { SetStatus("Enter a valid trace filter."); return; }
        TraceRequest Input{}; Input.Size = sizeof(Input); Input.Version = ProtocolVersion;
        Input.ProcessId = ProcessId; Input.DiskNumber = Disk->text().toUInt();
        Input.Layers = (FileLayerBox->isChecked() ? FileLayer : 0) | (DiskLayerBox->isChecked() ? DiskLayer : 0);
        auto Path = Prefix->text().toStdU16String(); std::copy(Path.begin(), Path.end(), Input.PathPrefix);
        TraceBusy = true; StartButton->setEnabled(false); StopRequested = false;
        QPointer<KernelDiagnosticsPage> Page(this); auto Client = Service;
        StartBackgroundWork([Page, Client, Input] {
            auto Error = Client->StartTrace(Input);
            QMetaObject::invokeMethod(QCoreApplication::instance(), [Page, Error] {
                if (!Page) return;
                Page->TraceBusy = false; Page->TraceRunning = Error.isEmpty(); Page->StartButton->setEnabled(!Error.isEmpty());
                Page->StopButton->setEnabled(Error.isEmpty());
                if (Error.isEmpty()) {
                    Page->IoHistory.clear(); for (auto& Map : Page->Aggregates) Map.clear(); Page->Evicted = 0;
                    Page->PollTimer->start(); Page->SetStatus("Tracing completion latency...");
                } else Page->SetStatus(Error);
            }, Qt::QueuedConnection);
        });
    }
    void PollTrace(bool Stop) {
        StopRequested |= Stop;
        if (TraceBusy || !TraceRunning) return;
        TraceBusy = true; const bool StopNow = StopRequested; StopRequested = false;
        QPointer<KernelDiagnosticsPage> Page(this); auto Client = Service;
        StartBackgroundWork([Page, Client, StopNow] {
            auto Result = Client->ReadTrace(StopNow);
            QMetaObject::invokeMethod(QCoreApplication::instance(), [Page, Result = std::move(Result)]() mutable {
                if (!Page) return; Page->TraceBusy = false;
                if (!Result.Error.isEmpty()) { Page->SetStatus(Result.Error); Page->PollTimer->stop(); Page->TraceRunning = false; Page->StartButton->setEnabled(true); Page->StopButton->setEnabled(false); return; }
                Page->LastTrace = Result.Header;
                for (const auto& Item : Result.Records) {
                    const double Ms = double(Item.DurationTicks) * 1000 / Result.Header.CounterFrequency;
                    const QString Layer = Item.Layer == FileLayer ? "File" : "Disk";
                    const QStringList Keys{Layer + ":" + QString::number(Item.ProcessId), Layer + ":" + Wide(Item.Path, 260),
                        Item.Layer == DiskLayer ? QString("Disk %1").arg(Item.DiskNumber) : "Filesystem", Layer + ":" + OperationName(Item.Operation)};
                    for (int GroupIndex = 0; GroupIndex < 4; ++GroupIndex) {
                        auto& Map = Page->Aggregates[GroupIndex]; const QString Key = Map.size() < 4096 || Map.count(Keys[GroupIndex]) ? Keys[GroupIndex] : "Other (group limit)";
                        Map[Key].Add(Ms, Item.CompletedBytes, Item.Status < 0);
                    }
                    if (Page->IoHistory.size() == 4096) { Page->IoHistory.pop_front(); ++Page->Evicted; }
                    Page->IoHistory.push_back(Item);
                }
                Page->RenderIo();
                Page->SetStatus(QString("Completed: %1 | Dropped: %2 | In flight: %3 | History evicted: %4 | %5")
                    .arg(Result.Header.Completed).arg(Result.Header.Dropped).arg(Result.Header.InFlight).arg(Page->Evicted)
                    .arg(Result.Header.Active ? "Tracing" : "Stopping / draining"));
                if (!Result.Header.Active && !Result.Header.InFlight && Result.Records.empty()) {
                    Page->TraceRunning = false; Page->PollTimer->stop(); Page->StartButton->setEnabled(true); Page->StopButton->setEnabled(false); Page->SetStatus("Trace stopped; completed requests drained.");
                }
            }, Qt::QueuedConnection);
        });
    }
    void RenderIo() {
        auto Model = Models[2]; Model->clear();
        Model->setHorizontalHeaderLabels({"Sequence", "PID / TID", "Layer", "Operation", "Disk", "Duration (ms)", "Requested / Completed", "Status", "Path"});
        double Threshold = Slow->text().toDouble();
        for (auto It = IoHistory.rbegin(); It != IoHistory.rend(); ++It) {
            const auto& Item = *It; const double Ms = double(Item.DurationTicks) * 1000 / LastTrace.CounterFrequency;
            if (Ms < Threshold && Item.Status >= 0) continue;
            IoTraceResult One; One.Header = LastTrace; One.Records.push_back(Item);
            AddRow(Model->invisibleRootItem(), {QString::number(Item.Sequence), QString("%1 / %2").arg(Item.ProcessId).arg(Item.ThreadId),
                Item.Layer == FileLayer ? "File" : "Disk", OperationName(Item.Operation), Item.Layer == DiskLayer ? QString::number(Item.DiskNumber) : "-",
                QString::number(Ms, 'f', 3), QString("%1 / %2").arg(Item.RequestedBytes).arg(Item.CompletedBytes), NtStatus(Item.Status), Wide(Item.Path, 260)},
                IoTraceJson(One)["Records"].toArray().first().toObject());
        }
        ResizeColumns(2); RenderStatistics();
    }
    void RenderStatistics() {
        StatisticsModel->clear(); StatisticsModel->setHorizontalHeaderLabels({"Group", "Count", "Failed", "Bytes", "Average (ms)", "Maximum (ms)", "P95 estimate (ms)"});
        const int Index = Group->currentIndex();
        if (Index < 0 || Index >= static_cast<int>(std::size(Aggregates))) return;
        for (const auto& [Key, Stats] : Aggregates[Index]) AddRow(StatisticsModel->invisibleRootItem(),
            {Key, QString::number(Stats.Count), QString::number(Stats.Failed), QString::number(Stats.Bytes),
                QString::number(Stats.AverageMs(), 'f', 3), QString::number(Stats.MaximumMs, 'f', 3), QString::number(Stats.EstimatedP95Ms(), 'f', 3)});
    }
    void Export(bool Csv) {
        const int Tab = Tabs->currentIndex();
        const QString Path = FluentFileDialog::getSaveFileName(this, TranslateText("Export diagnostics"),
            Csv ? "Diagnostics.csv" : "Diagnostics.json", Csv ? "CSV (*.csv)" : "JSON (*.json)");
        if (Path.isEmpty()) return;
        QByteArray Output;
        if (!Csv) {
            auto Result = Results[Tab];
            if (Tab == 2) {
                IoTraceResult Trace; Trace.Header = LastTrace; Trace.Records.assign(IoHistory.begin(), IoHistory.end()); Result = IoTraceJson(Trace);
                Result["HistoryEvicted"] = QString::number(Evicted);
                QJsonArray Groups;
                for (int Index = 0; Index < 4; ++Index) for (const auto& [Key, Stats] : Aggregates[Index]) Groups.append(QJsonObject{
                    {"GroupKind", Index}, {"Key", Key}, {"Count", QString::number(Stats.Count)}, {"Bytes", QString::number(Stats.Bytes)},
                    {"Failed", QString::number(Stats.Failed)}, {"AverageMs", Stats.AverageMs()}, {"MaximumMs", Stats.MaximumMs}, {"EstimatedP95Ms", Stats.EstimatedP95Ms()}});
                Result["Statistics"] = Groups;
            }
            Output = QJsonDocument(Result).toJson(QJsonDocument::Indented);
        } else {
            const auto Quote = [](QString Text) { Text.replace('"', "\"\""); return '"' + Text + '"'; };
            auto Model = Proxies[Tab]; QStringList Headers{"TreeDepth"};
            for (int Column = 0; Column < Model->columnCount(); ++Column) Headers.append(Quote(Model->headerData(Column, Qt::Horizontal).toString()));
            Output = "\xEF\xBB\xBF" + Headers.join(',').toUtf8() + "\r\n";
            std::function<void(QModelIndex, int)> Walk = [&](QModelIndex Parent, int Depth) {
                for (int Row = 0; Row < Model->rowCount(Parent); ++Row) {
                    QStringList Cells{QString::number(Depth)};
                    for (int Column = 0; Column < Model->columnCount(); ++Column) Cells.append(Quote(Model->index(Row, Column, Parent).data().toString()));
                    Output += Cells.join(',').toUtf8() + "\r\n"; Walk(Model->index(Row, 0, Parent), Depth + 1);
                }
            }; Walk({}, 0);
        }
        QSaveFile File(Path);
        if (!File.open(QIODevice::WriteOnly) || File.write(Output) != Output.size() || !File.commit()) SetStatus(File.errorString());
        else SetStatus("Diagnostics exported.");
    }
    std::shared_ptr<IKernelDiagnosticsService> Service;
    std::shared_ptr<std::atomic_bool> Cancel = std::make_shared<std::atomic_bool>(false);
    LineEdit *Pid, *Tid, *Disk = nullptr, *Prefix = nullptr, *Slow = nullptr;
    SearchLineEdit* Search;
    PushButton *CaptureButton, *CancelButton, *StartButton = nullptr, *StopButton = nullptr;
    CheckBox *FileLayerBox = nullptr, *DiskLayerBox = nullptr;
    ComboBox* Group = nullptr;
    BodyLabel* Status; PlainTextEdit* Details;
    TabBar* Tabs; QStackedLayout* Pages; QTimer* PollTimer;
    QStandardItemModel* Models[4]{}; QSortFilterProxyModel* Proxies[4]{}; QAbstractItemView* Views[4]{};
    TableView* StatisticsView = nullptr; QStandardItemModel* StatisticsModel = nullptr;
    QJsonObject Results[4]; std::deque<IoRecord> IoHistory; TraceHeader LastTrace{};
    std::map<QString, IoTraceStatistics> Aggregates[4]; quint64 Evicted = 0;
    bool Busy = false, TraceBusy = false, TraceRunning = false, StopRequested = false;
};
}
QWidget* CreateKernelDiagnosticsPage(std::shared_ptr<IKernelDiagnosticsService> Service) { return new KernelDiagnosticsPage(std::move(Service)); }
void ShowKernelDiagnostics(quint32 Pid, quint32 Tid, int Tab, QWidget* Parent) {
    auto Window = new QDialog(Parent); Window->setProperty("FluentSurface", true); RegisterFluentSurface(Window); Window->setAttribute(Qt::WA_DeleteOnClose); Window->setWindowTitle(TranslateText("Kernel diagnostics")); Window->resize(1200, 760);
    auto Layout = new QVBoxLayout(Window); auto Page = new KernelDiagnosticsPage({}, Window); Page->Preset(Pid, Tid, Tab);
    Layout->addWidget(Page); TranslateObjectTree(Window); Window->show();
}
}
