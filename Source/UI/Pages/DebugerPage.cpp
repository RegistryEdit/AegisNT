#include "DebugerPage.h"
#ifndef AEGIS_DEBUGGER_LEGACY_TEST
#include "MemoryWorkbenchPage.h"
#endif
#include "../../Services/KernelDebugService.h"
#include "../../Services/BackgroundWorkers.h"
#include "../../Core/Runtime/RuntimePaths.h"
#include "../Common/Widgets/FluentCompatibility.h"
#include "../Common/Widgets/FluentTabs.h"
#include <QFluent/TableView.h>
#include <QFluent/Splitter.h>
#include <QFluent/CheckBox.h>

#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFrame>
#include <QHeaderView>
#include <QHideEvent>
#include <QInputDialog>
#include <QItemSelectionModel>
#include <QJsonArray>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QSaveFile>
#include <QScrollArea>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStandardItemModel>
#include <QTabWidget>
#include <QTableView>
#include <QTextDocument>
#include <QTimer>
#include <algorithm>
#include <functional>
#include <limits>

namespace AegisNT {
namespace {
constexpr int RowAddressRole = Qt::UserRole + 17;
constexpr int RowRecordRole = Qt::UserRole + 18;
constexpr int NlSemanticRole = Qt::UserRole + 20;
constexpr int NlRowHighlightRole = Qt::UserRole + 21;
constexpr int MaxLogLines = 1200;
constexpr int MemoryPageSize = 256;
constexpr int AnalysisPageSize = 100;

QString DebugerPageStyle(bool Dark) {
    const QString Accent = Theme::themeColor().name();
    const QString Surface = Dark ? "#1c1f26" : "#ffffff";
    const QString SurfaceAlt = Dark ? "#22262f" : "#f7f9fc";
    const QString HeaderBg = Dark ? "#252a34" : "#f1f4f9";
    const QString Border = Dark ? "#323846" : "#dce2ec";
    const QString BorderStrong = Dark ? "#434b5c" : "#c5cfde";
    const QString Text = Dark ? "#e6ebf4" : "#1b2430";
    const QString Muted = Dark ? "#94a0b8" : "#5c687a";
    const QString InputBg = Dark ? "#161920" : "#ffffff";
    const QString BtnBg = Dark ? "#272c36" : "#f4f6fa";
    const QString BtnHover = Dark ? "#313745" : "#e8edf5";
    const QString BtnPress = Dark ? "#20242d" : "#dce4f0";
    const QString BtnDisBg = Dark ? "#1d2129" : "#f6f7f9";
    const QString BtnDisText = Dark ? "#596275" : "#a3aebf";
    const QString SelBg = Dark ? "rgba(76, 124, 255, 0.24)" : "rgba(0, 120, 212, 0.14)";
    const QString HoverBg = Dark ? "rgba(255, 255, 255, 0.04)" : "rgba(15, 23, 42, 0.035)";
    const QString DangerBg = Dark ? "#3a2226" : "#fdecec";
    const QString DangerHover = Dark ? "#4c292f" : "#fbd5d5";
    const QString DangerBorder = Dark ? "#6e343c" : "#f3b3b3";
    const QString DangerText = Dark ? "#ff8b8b" : "#b42318";
    const QString AccentSoftBg = Dark ? "rgba(76, 124, 255, 0.16)" : "rgba(0, 120, 212, 0.10)";
    const QString AccentSoftBorder = Dark ? "rgba(104, 146, 255, 0.45)" : "rgba(0, 120, 212, 0.35)";
    const QString AccentText = Dark ? "#9eb8ff" : Accent;

    return QStringLiteral(
        "QWidget#DebugerPage { background: %2; color: %1; }"
        "QFrame[DbgCard=\"true\"] { background: %2; border: 1px solid %4; border-radius: 8px; }"
        "QFrame[DbgPane=\"true\"] { background: %2; border: 1px solid %4; border-radius: 8px; }"
        "QFrame[DbgPaneHeader=\"true\"] { background: %3; border: none; border-bottom: 1px solid %4;"
        " border-top-left-radius: 7px; border-top-right-radius: 7px; }"
        "QFrame[DbgDivider=\"true\"] { background: %4; max-width: 1px; min-width: 1px; margin: 3px 2px; }"
        "QLabel[DbgPaneTitle=\"true\"] { color: %1; font-weight: 600; font-size: 11px; letter-spacing: 0.3px; }"
        "QLabel[DbgMuted=\"true\"] { color: %5; font-size: 11px; }"
        "QLabel#DebugerStatus { color: %5; font-size: 11px; }"
        "QLabel[DbgBadge=\"disconnected\"] { background: %8; color: %5; border: 1px solid %4; border-radius: 9px; padding: 1px 8px; font-weight: 600; font-size: 10px; }"
        "QLabel[DbgBadge=\"dump\"] { background: %18; color: %20; border: 1px solid %19; border-radius: 9px; padding: 1px 8px; font-weight: 600; font-size: 10px; }"
        "QLabel[DbgBadge=\"stopped\"] { background: rgba(34, 197, 94, 0.14); color: %21; border: 1px solid rgba(34, 197, 94, 0.38); border-radius: 9px; padding: 1px 8px; font-weight: 600; font-size: 10px; }"
        "QLabel[DbgBadge=\"running\"] { background: rgba(245, 158, 11, 0.16); color: %22; border: 1px solid rgba(245, 158, 11, 0.42); border-radius: 9px; padding: 1px 8px; font-weight: 600; font-size: 10px; }"
        "QLabel[DbgBadge=\"error\"] { background: %14; color: %17; border: 1px solid %16; border-radius: 9px; padding: 1px 8px; font-weight: 600; font-size: 10px; }"
        "QLineEdit[DbgInput=\"true\"], QComboBox[DbgInput=\"true\"] {"
        " background: %6; color: %1; border: 1px solid %4; border-radius: 5px; padding: 2px 8px; min-height: 22px; max-height: 26px; font-size: 12px; }"
        "QLineEdit[DbgInput=\"true\"]:focus, QComboBox[DbgInput=\"true\"]:focus { border-color: %7; }"
        "QLineEdit[DbgInput=\"true\"]:disabled, QComboBox[DbgInput=\"true\"]:disabled { background: %10; color: %11; }"
        "QComboBox[DbgInput=\"true\"]::drop-down { border: none; width: 20px; }"
        "QCheckBox[DbgCheck=\"true\"] { color: %5; font-size: 11px; spacing: 5px; }"
        "QWidget#DebugerPage QPushButton[DbgBtn=\"true\"] {"
        " background: %8; color: %1; border: 1px solid %4; border-radius: 5px;"
        " padding: 2px 9px; min-height: 22px; max-height: 26px; font-size: 11px; font-weight: 500; }"
        "QWidget#DebugerPage QPushButton[DbgBtn=\"true\"]:hover { background: %9; border-color: %12; }"
        "QWidget#DebugerPage QPushButton[DbgBtn=\"true\"]:pressed { background: %13; }"
        "QWidget#DebugerPage QPushButton[DbgBtn=\"true\"]:disabled { background: %10; color: %11; border-color: %4; }"
        "QWidget#DebugerPage QPushButton[DbgVariant=\"primary\"] { background: %7; color: #ffffff; border: 1px solid %7; font-weight: 600; }"
        "QWidget#DebugerPage QPushButton[DbgVariant=\"primary\"]:hover { background: %7; }"
        "QWidget#DebugerPage QPushButton[DbgVariant=\"primary\"]:disabled { background: %10; color: %11; border-color: %4; }"
        "QWidget#DebugerPage QPushButton[DbgVariant=\"accent\"] { background: %18; color: %20; border: 1px solid %19; font-weight: 600; }"
        "QWidget#DebugerPage QPushButton[DbgVariant=\"accent\"]:hover { background: %19; }"
        "QWidget#DebugerPage QPushButton[DbgVariant=\"accent\"]:disabled { background: %10; color: %11; border-color: %4; }"
        "QWidget#DebugerPage QPushButton[DbgVariant=\"danger\"] { background: %14; color: %17; border: 1px solid %16; font-weight: 600; }"
        "QWidget#DebugerPage QPushButton[DbgVariant=\"danger\"]:hover { background: %15; }"
        "QWidget#DebugerPage QPushButton[DbgVariant=\"danger\"]:disabled { background: %10; color: %11; border-color: %4; }"
        "QTableView[DbgTable=\"true\"] {"
        " background: %2; alternate-background-color: %23; color: %1;"
        " border: none; gridline-color: %4; outline: 0;"
        " selection-background-color: %24; selection-color: %1; }"
        "QTableView[DbgTable=\"true\"]::item { padding: 1px 6px; border: none; }"
        "QTableView[DbgTable=\"true\"]::item:hover { background: %25; }"
        "QTableView[DbgTable=\"true\"]::item:selected { background: %24; color: %1; }"
        "QTableView[DbgTable=\"true\"] QHeaderView::section {"
        " background: %3; color: %5; border: none; border-bottom: 1px solid %4; border-right: 1px solid %4;"
        " padding: 3px 7px; font-size: 11px; font-weight: 600; }"
        "QTableView[DbgTable=\"true\"] QHeaderView::section:last { border-right: none; }"
        "QPlainTextEdit[DbgText=\"true\"] {"
        " background: %6; color: %1; border: none; padding: 6px; selection-background-color: %24; }"
        "QTabWidget[DbgTabs=\"true\"]::pane { background: %2; border: 1px solid %4; border-top: none; border-bottom-left-radius: 8px; border-bottom-right-radius: 8px; }"
        "QTabWidget[DbgTabs=\"true\"] QTabBar { background: %3; border-top-left-radius: 8px; border-top-right-radius: 8px; }"
        "QTabWidget[DbgTabs=\"true\"] QTabBar::tab {"
        " background: transparent; color: %5; border: none; border-bottom: 2px solid transparent;"
        " padding: 5px 11px; font-size: 11px; font-weight: 500; }"
        "QTabWidget[DbgTabs=\"true\"] QTabBar::tab:hover { color: %1; background: %25; }"
        "QTabWidget[DbgTabs=\"true\"] QTabBar::tab:selected { color: %20; border-bottom: 2px solid %7; font-weight: 600; }"
        "QSplitter::handle { background: transparent; }"
        "QSplitter::handle:horizontal { width: 5px; }"
        "QSplitter::handle:vertical { height: 5px; }"
        "QSplitter::handle:hover { background: %19; border-radius: 2px; }"
    ).arg(Text, Surface, HeaderBg, Border, Muted, InputBg, Accent, BtnBg, BtnHover)
     .arg(BtnDisBg, BtnDisText, BorderStrong, BtnPress, DangerBg, DangerHover, DangerBorder, DangerText)
     .arg(AccentSoftBg, AccentSoftBorder, AccentText, Dark ? "#4ade80" : "#15803d", Dark ? "#fbbf24" : "#b45309")
     .arg(SurfaceAlt, SelBg, HoverBg);
}

QColor SemanticQtColor(const QString &Tag, bool Dark) {
    if (Tag == "ip" || Tag == "ip_bp") return Dark ? QColor("#7aa7ff") : QColor("#005fb8");
    if (Tag == "bp" || Tag == "err") return Dark ? QColor("#ff7b89") : QColor("#c42b1c");
    if (Tag == "addr") return Dark ? QColor("#6bc5ff") : QColor("#0f5ea8");
    if (Tag == "bytes" || Tag == "muted") return Dark ? QColor("#8692a8") : QColor("#64748b");
    if (Tag == "branch") return Dark ? QColor("#f5b971") : QColor("#9a3412");
    if (Tag == "sym" || Tag == "ok") return Dark ? QColor("#5eead4") : QColor("#0f766e");
    if (Tag == "comment") return Dark ? QColor("#a3b18a") : QColor("#576b47");
    if (Tag == "changed") return Dark ? QColor("#fbbf24") : QColor("#b45309");
    if (Tag == "reg") return Dark ? QColor("#a5b4fc") : QColor("#3730a3");
    if (Tag == "ascii") return Dark ? QColor("#7dd3fc") : QColor("#0369a1");
    return {};
}

QColor RowHighlightQtColor(const QString &Tag, bool Dark) {
    if (Tag == "ip") return Dark ? QColor(76, 124, 255, 42) : QColor(0, 120, 212, 26);
    if (Tag == "bp") return Dark ? QColor(235, 77, 75, 34) : QColor(196, 43, 28, 22);
    if (Tag == "changed") return Dark ? QColor(245, 158, 11, 34) : QColor(217, 119, 6, 24);
    if (Tag == "current") return Dark ? QColor(34, 197, 94, 30) : QColor(22, 163, 74, 20);
    return {};
}

bool IsBranchOrCall(const QString &Instruction) {
    const auto Trimmed = Instruction.trimmed().toLower();
    return Trimmed.startsWith("call") || Trimmed.startsWith("jmp") || Trimmed.startsWith("j") ||
           Trimmed.startsWith("ret") || Trimmed.startsWith("int") || Trimmed.startsWith("syscall") ||
           Trimmed.startsWith("sysret");
}

QString Hex(quint64 Value) {
    return "0x" + QString::number(Value, 16).toUpper().rightJustified(16, '0');
}
bool Address(QString Text, quint64 &Value) {
    Text = Text.trimmed(); Text.remove('`');
    if (Text.startsWith("0x", Qt::CaseInsensitive)) Text.remove(0, 2);
    if (Text.isEmpty() || Text.size() > 16) return false;
    bool Ok = false; Value = Text.toULongLong(&Ok, 16); return Ok;
}
quint64 Generation(const QJsonValue &Value) {
    bool Ok = false; const auto Result = Value.toString().toULongLong(&Ok);
    return Ok ? Result : 0;
}
QString JsonText(const QJsonObject &Value, const char *Key) {
    const auto Item = Value[Key];
    return Item.isString() ? Item.toString() : Item.isDouble() ? QString::number(Item.toInteger()) : QString();
}
QString BytesText(const QByteArray &Bytes) {
    return QString::fromLatin1(Bytes.toHex(' ').toUpper());
}
QStandardItem *Cell(const QString &Text, bool Editable = false) {
    auto *Item = new QStandardItem(Text); Item->setEditable(Editable); return Item;
}
struct Grid {
    QTableView *View = nullptr;
    QStandardItemModel *Model = nullptr;
};
struct MemoryUndo {
    QString Session, Address;
    QByteArray Before, After;
    QJsonObject Context;
};
QJsonObject ContextIdentity(const QJsonObject &Value) {
    const auto Context = Value["context"].toObject();
    QJsonObject Result{{"cpu", Context["cpu"]}};
    for (const char *Key : {"process", "thread", "cr3"}) {
        const auto Text = Context[Key].toString(); quint64 Numeric = 0;
        Result[Key] = Address(Text, Numeric) ? Hex(Numeric) : Text;
    }
    return Result;
}
QJsonObject SnapshotTokens(const QJsonObject &Value) {
    return {{"sessionId", Value["sessionId"]}, {"stopGeneration", Value["stopGeneration"]},
            {"contextRevision", Value["contextRevision"]}};
}

QString BreakpointTitle(const QString &Type) {
    if (Type == "hardwareExecute") return "HW execute";
    if (Type == "hardwareWrite") return "HW write";
    if (Type == "hardwareReadWrite") return "HW read/write";
    return "Software INT3";
}

class DebugerFlowGraph final : public QWidget {
public:
    explicit DebugerFlowGraph(QWidget *Parent = nullptr) : QWidget(Parent) {
        setObjectName("DebugerFlowGraph"); setProperty("DebugerGraph", true);
        setProperty("LanguagePreserveData", true);
        setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
        setMinimumSize(880, 180);
    }
    void SetGraph(const QJsonObject &Graph) {
        Nodes = {}; Edges = Graph["edges"].toArray();
        const auto Input = Graph["nodes"].toArray();
        for (int Index = 0; Index < std::min(Input.size(), qsizetype(256)); ++Index) {
            auto Node = Input[Index].toObject();
            if (Node["text"].toString().isEmpty()) {
                QStringList Instructions;
                for (const auto &Entry : Node["instructions"].toArray()) {
                    const auto Instruction = Entry.toObject();
                    Instructions.append(Instruction["address"].toString() + "  " + Instruction["text"].toString());
                }
                Node["text"] = Instructions.join('\n');
            }
            Node["x"] = 16 + (Index % 2) * 436; Node["y"] = 16 + (Index / 2) * 190;
            Node["width"] = 416; Node["height"] = 154;
            Nodes.append(Node);
        }
        setMinimumSize(880, std::max(180, 36 + int((Nodes.size() + 1) / 2) * 190));
        setProperty("DebugerGraphNodes", Nodes); setProperty("DebugerGraphEdges", Edges);
        update();
    }
    std::function<void(const QString &)> Follow;
protected:
    void paintEvent(QPaintEvent *) override {
        QPainter Painter(this); Painter.setRenderHint(QPainter::Antialiasing);
        const bool Dark = Theme::isDark();
        Painter.fillRect(rect(), Dark ? QColor("#161920") : QColor("#f7f9fc"));
        if (Nodes.isEmpty()) {
            Painter.setPen(SemanticQtColor("muted", Dark));
            Painter.drawText(rect().adjusted(16, 16, -16, -16), Qt::AlignTop | Qt::TextWordWrap,
                "Select an instruction and choose Flow graph. Missing or unresolved edges remain explicit.");
            return;
        }
        auto FindNode = [this](const QString &Id) {
            for (const auto &Value : Nodes) {
                const auto Node = Value.toObject();
                if (JsonText(Node, "id") == Id) return Node;
            }
            return QJsonObject{};
        };
        Painter.setPen(QPen(Dark ? QColor("#667da3") : QColor("#5976a3"), 1.5));
        for (int Index = 0; Index < std::min(Edges.size(), qsizetype(1024)); ++Index) {
            const auto Edge = Edges[Index].toObject();
            const auto From = FindNode(JsonText(Edge, "from")); const auto To = FindNode(JsonText(Edge, "to"));
            if (From.isEmpty() || To.isEmpty()) continue;
            const QPointF Start(From["x"].toInt() + 208, From["y"].toInt() + 154);
            const QPointF End(To["x"].toInt() + 208, To["y"].toInt());
            const qreal Lane = std::max(Start.y() + 12, (Start.y() + End.y()) / 2);
            Painter.drawPolyline(QPolygonF{Start, QPointF(Start.x(), Lane), QPointF(End.x(), Lane), End});
            Painter.drawLine(End, End + QPointF(-4, -7)); Painter.drawLine(End, End + QPointF(4, -7));
        }
        for (const auto &Value : Nodes) {
            const auto Node = Value.toObject();
            const QRect Box(Node["x"].toInt(), Node["y"].toInt(), 416, 154);
            Painter.setPen(QPen(SemanticQtColor("addr", Dark), 1));
            Painter.setBrush(Dark ? QColor("#222936") : QColor("#ffffff"));
            Painter.drawRoundedRect(Box, 5, 5);
            Painter.drawText(Box.adjusted(10, 7, -10, -7), Qt::AlignTop,
                Node["address"].toString());
            Painter.setPen(Dark ? QColor("#e6ebf4") : QColor("#1b2430"));
            Painter.drawText(Box.adjusted(10, 28, -10, -7), Qt::AlignTop | Qt::TextWordWrap,
                Node["text"].toString().left(600));
        }
    }
    void mouseDoubleClickEvent(QMouseEvent *Event) override {
        for (const auto &Value : Nodes) {
            const auto Node = Value.toObject();
            if (QRect(Node["x"].toInt(), Node["y"].toInt(), 416, 154).contains(Event->position().toPoint())) {
                if (Follow) Follow(Node["address"].toString());
                Event->accept(); return;
            }
        }
        QWidget::mouseDoubleClickEvent(Event);
    }
private:
    QJsonArray Nodes, Edges;
};

#ifdef AEGIS_DEBUGGER_LEGACY_TEST
using DebugerTabs = QTabWidget;
#else
using DebugerTabs = FluentTabs;
#endif
class DebugerPage final : public QWidget {
public:
    explicit DebugerPage(std::shared_ptr<IKernelDebugService> Given, const QString &WorkspaceFile)
        : Service(Given ? std::move(Given) : CreateKernelDebugService()) {
        setObjectName("DebugerPage"); setFocusPolicy(Qt::StrongFocus);
        setProperty("ThemeBackdropEffectiveMaterial", 0);
        setProperty("DebugerOpaqueWorkspace", true);
        setAttribute(Qt::WA_StyledBackground, true);
        setProperty("DebugerWorkspacePath", WorkspaceFile);
        setProperty("DebugerWorkbench", true);
        auto *Layout = new QVBoxLayout(this);
        Layout->setContentsMargins(8, 6, 8, 6); Layout->setSpacing(6);
        BuildConnection(Layout); BuildExecution(Layout);

        Outer = new Splitter(Qt::Vertical); Outer->setObjectName("DebugerMainSplitter");
        Upper = new Splitter(Qt::Horizontal); Upper->setObjectName("DebugerCpuSplitter");
        Lower = new Splitter(Qt::Horizontal); Lower->setObjectName("DebugerMemorySplitter");
        BuildCode(); BuildRegisters(); BuildMemory(); BuildStack(); BuildAuxiliary();
        Outer->addWidget(Upper); Outer->addWidget(Lower); Outer->addWidget(Auxiliary);
        Outer->setSizes({470, 250, 170}); Upper->setSizes({260, 720, 310}); Lower->setSizes({680, 500});
        for (auto *Split : {Outer, Upper, Lower}) {
            Split->setChildrenCollapsible(false);
            Split->setProperty("NlInteractiveSplitter", true);
            Split->setHandleWidth(6);
            connect(Split, &QSplitter::splitterMoved, this, [this] { ScheduleSave(); });
        }
        Layout->addWidget(Outer, 1);
        ApplyThemeStyle();
        Theme::onThemeColorChanged(this, [this](const QColor &) { ApplyThemeStyle(); });
        Theme::onThemeModeChanged(this, [this](Fluent::ThemeMode) { ApplyThemeStyle(); RenderSnapshot(); });
        SaveTimer = new QTimer(this); SaveTimer->setSingleShot(true); SaveTimer->setInterval(450);
        connect(SaveTimer, &QTimer::timeout, this, [this] { SaveWorkspace(); });
        Poll = new QTimer(this); Poll->setInterval(500);
        connect(Poll, &QTimer::timeout, this, [this] {
            if (!Service) return;
            const auto Current = Service->Status();
            if (!Current.isEmpty()) ApplySnapshot(Current, false);
        });
        LoadWorkspace(); ApplySnapshot(Service->Status(), true); UpdateControls();
        Poll->start();
    }
    ~DebugerPage() override { SaveWorkspace(); }

protected:
    void paintEvent(QPaintEvent *Event) override {
        QPainter Painter(this);
        #ifdef AEGIS_DEBUGGER_LEGACY_TEST
        Painter.fillRect(rect(), Theme::isDark() ? QColor("#1c1f26") : QColor("#ffffff"));
#else
        Painter.fillRect(rect(), Theme::isDark() ? QColor("#202020") : QColor("#f9f9f9"));
#endif
        QWidget::paintEvent(Event);
    }
    void keyPressEvent(QKeyEvent *Event) override {
        const auto Modifiers = Event->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier | Qt::AltModifier);
        QPushButton *Button = nullptr;
        if (Modifiers == Qt::NoModifier) {
            switch (Event->key()) {
            case Qt::Key_F2: Button = ToggleBreakpoint; break;
            case Qt::Key_F4: Button = RunTo; break;
            case Qt::Key_F5: Button = Decompile; break;
            case Qt::Key_F7: Button = StepInto; break;
            case Qt::Key_F8: Button = StepOver; break;
            case Qt::Key_F9: Button = Continue; break;
            case Qt::Key_F12: Button = Pause; break;
            }
        } else if (Modifiers == Qt::ControlModifier) {
            if (Event->key() == Qt::Key_F9) Button = StepOut;
            else if (Event->key() == Qt::Key_G) { GoToDialog(); Event->accept(); return; }
        }
        if (Button) { if (Button->isEnabled()) Button->click(); Event->accept(); return; }
        QWidget::keyPressEvent(Event);
    }
    void showEvent(QShowEvent *Event) override {
        QWidget::showEvent(Event); if (Poll) Poll->start();
        if (Service) ApplySnapshot(Service->Status(), true);
    }
    void hideEvent(QHideEvent *Event) override {
        if (Poll) Poll->stop(); SaveWorkspace(); QWidget::hideEvent(Event);
    }

private:
    void ApplyThemeStyle() {
#ifndef AEGIS_DEBUGGER_LEGACY_TEST
        // The embedded advanced analyzer follows the same ZZKEEP0001780000ZZ theme as the
        // memory workbench; no legacy per-control stylesheet overrides it.
        setProperty("FluentSurface", true);
        RegisterFluentSurface(this);
        for (auto *Widget : findChildren<QWidget *>()) FluentCompatibilityFilter::Apply(Widget);
        update();
        return;
#endif
        ApplyCustomFluentStyle(this, DebugerPageStyle(false), DebugerPageStyle(true));
        const bool Dark = Theme::isDark();
        const QColor Surface = Dark ? QColor("#1c1f26") : QColor("#ffffff");
        const QColor Alternate = Dark ? QColor("#22262f") : QColor("#f7f9fc");
        const QColor Text = Dark ? QColor("#e6ebf4") : QColor("#1b2430");
        for (auto *Area : findChildren<QAbstractScrollArea *>()) {
            auto Palette = Area->palette();
            Palette.setColor(QPalette::Base, Surface); Palette.setColor(QPalette::Window, Surface);
            Palette.setColor(QPalette::AlternateBase, Alternate); Palette.setColor(QPalette::Text, Text);
            Area->setPalette(Palette);
            Area->viewport()->setPalette(Palette); Area->viewport()->setAutoFillBackground(true);
        }
        update();
    }
    QFrame *Divider() {
        auto *Line = new QFrame;
        Line->setFrameShape(QFrame::VLine);
        Line->setProperty("DbgDivider", true);
        return Line;
    }
    Grid MakeGrid(const QString &Name, const QStringList &Headers, QWidget *Parent = nullptr) {
        Grid Result; Result.View = new TableView(Parent); Result.Model = new QStandardItemModel(this);
        Result.View->setObjectName(Name); Result.Model->setObjectName(Name + "Model");
        Result.View->setProperty("LanguagePreserveData", true); Result.Model->setProperty("LanguagePreserveData", true);
        Result.View->setProperty("DbgTable", true);
        Result.View->setProperty("NlCompactTable", true);
        Result.Model->setHorizontalHeaderLabels(Headers); Result.View->setModel(Result.Model);
        Result.View->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
        Result.View->setAlternatingRowColors(true);
        Result.View->setShowGrid(false);
        Result.View->setFrameShape(QFrame::NoFrame);
        Result.View->setSelectionBehavior(QAbstractItemView::SelectRows);
        Result.View->setSelectionMode(QAbstractItemView::SingleSelection);
        Result.View->setEditTriggers(QAbstractItemView::NoEditTriggers);
        Result.View->setWordWrap(false); Result.View->setMinimumSize(120, 90);
        Result.View->verticalHeader()->setVisible(false);
        Result.View->verticalHeader()->setMinimumSectionSize(20);
        Result.View->verticalHeader()->setDefaultSectionSize(23);
        Result.View->horizontalHeader()->setMinimumSectionSize(35);
        Result.View->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        Result.View->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
        Result.View->horizontalHeader()->setStretchLastSection(true);
        InstallCompatibilityScrollBars(Result.View);
        return Result;
    }
    QFrame *PaneCard(const QString &Title, QHBoxLayout *HeaderControls, QWidget *Body, QLayout *Footer = nullptr) {
        auto *Card = new QFrame;
        Card->setProperty("DbgPane", true);
        Card->setProperty("NlCardRole", "pane");
        auto *Layout = new QVBoxLayout(Card);
        Layout->setContentsMargins(0, 0, 0, 0); Layout->setSpacing(0);
        auto *Header = new QFrame;
        Header->setProperty("DbgPaneHeader", true);
        Header->setProperty("NlCardRole", "pane-header");
        auto *HeaderLayout = new QHBoxLayout(Header);
        HeaderLayout->setContentsMargins(10, 4, 8, 4); HeaderLayout->setSpacing(6);
        auto *Caption = new BodyLabel(Title);
        Caption->setProperty("DbgPaneTitle", true);
        Caption->setProperty("TextRole", "Title");
        HeaderLayout->addWidget(Caption);
        if (HeaderControls) {
            HeaderLayout->addSpacing(4);
            HeaderLayout->addLayout(HeaderControls, 1);
        } else {
            HeaderLayout->addStretch();
        }
        Layout->addWidget(Header);
        Layout->addWidget(Body, 1);
        if (Footer) {
            auto *Foot = new QFrame;
            Foot->setProperty("NlCardRole", "pane-footer");
            auto *FootWrap = new QHBoxLayout(Foot);
            FootWrap->setContentsMargins(8, 4, 8, 4); FootWrap->setSpacing(6);
            FootWrap->addLayout(Footer, 1);
            Layout->addWidget(Foot);
        }
        return Card;
    }
    QPushButton *Button(QHBoxLayout *Layout, const char *Name, const QString &Title,
                        const std::function<void()> &Action, const char *Variant = nullptr) {
        auto *Result = new PushButton(Title); Result->setObjectName(Name);
        Result->setProperty("DbgBtn", true);
        Result->setProperty("DbgCompact", true);
        if (Variant) Result->setProperty("DbgVariant", QString::fromLatin1(Variant));
        Layout->addWidget(Result); connect(Result, &QPushButton::clicked, this, Action); return Result;
    }
    QLineEdit *Input(const char *Name, const QString &Placeholder, int MaximumWidth = 0) {
        auto *Result = new LineEdit; Result->setObjectName(Name); Result->setPlaceholderText(Placeholder);
        Result->setProperty("DbgInput", true);
        Result->setProperty("DbgCompact", true);
        Result->setProperty("LanguagePreserveData", true); if (MaximumWidth) Result->setMaximumWidth(MaximumWidth);
        return Result;
    }
    void Shortcut(QPushButton *Target, const QKeySequence &Sequence) {
        Target->setProperty("DebugerShortcut", Sequence.toString());
        auto *Action = new QAction(this); Action->setObjectName(Target->objectName() + "Action");
        Action->setShortcut(Sequence); Action->setShortcutContext(Qt::WidgetWithChildrenShortcut);
        addAction(Action); connect(Action, &QAction::triggered, Target, &QPushButton::click);
        Target->setToolTip(Target->text() + " (" + Sequence.toString() + ")");
    }
    void BuildConnection(QVBoxLayout *Layout) {
        auto *Card = new QFrame;
        Card->setProperty("DbgCard", true);
        Card->setProperty("NlCardRole", "toolbar");
        auto *CardLayout = new QVBoxLayout(Card);
        CardLayout->setContentsMargins(8, 6, 8, 6); CardLayout->setSpacing(5);
        auto *Row = new QHBoxLayout; Row->setSpacing(6);
        Profiles = new QComboBox; Profiles->setObjectName("DebugerProfiles"); Profiles->setMinimumWidth(135);
        Profiles->setProperty("DbgInput", true); Profiles->setProperty("DbgCompact", true);
        Profiles->setProperty("LanguagePreserveData", true); Row->addWidget(Profiles);
        Backend = new QComboBox; Backend->setObjectName("DebugerBackend");
        Backend->setProperty("DbgInput", true); Backend->setProperty("DbgCompact", true);
        Backend->addItem("Local kernel", "local"); Backend->addItem("Kernel Dump", "dump");
        Row->addWidget(Backend);
        Target = Input("DebugerTarget", "Kernel dump path"); Row->addWidget(Target, 1);
        Browse = Button(Row, "DebugerBrowse", "Browse", [this] {
            const auto Path = FluentFileDialog::getOpenFileName(this, "Open kernel dump", Target->text(),
                                                               "Memory dumps (*.dmp *.dump);;All files (*)");
            if (!Path.isEmpty()) { Target->setText(Path); Backend->setCurrentIndex(Backend->findData("dump")); }
        });
        Connect = Button(Row, "DebugerConnect", "Connect", [this] {
            CodeAddress.clear(); MemoryAddress.clear();
            Dispatch("connect", {{"backend", Backend->currentData().toString()},
                                  {"target", Backend->currentData() == "dump" ? Target->text().trimmed() : QString()},
                                  {"symbolPath", SymbolPath->text().trimmed()}}, true);
        }, "primary");
        Disconnect = Button(Row, "DebugerDisconnect", "Disconnect", [this] {
            Dispatch("disconnect", {{"resume", Snapshot["backend"] == "local"}});
        }, "danger");
        CardLayout->addLayout(Row);
        auto *Options = new QHBoxLayout; Options->setSpacing(6);
        SymbolPath = Input("DebugerSymbolPath", "Symbol path (srv*cache*https://msdl.microsoft.com/download/symbols)");
        Options->addWidget(SymbolPath, 1);
        SaveProfile = Button(Options, "DebugerSaveProfile", "Save profile", [this] { StoreProfile(); });
        Button(Options, "DebugerDeleteProfile", "Delete profile", [this] {
            const int Index = Profiles->currentIndex(); if (Index < 0) return;
            Profiles->removeItem(Index); SaveWorkspace();
        });
        CardLayout->addLayout(Options);
        Layout->addWidget(Card);
        connect(Profiles, &QComboBox::currentIndexChanged, this, [this](int Index) { SelectProfile(Index); });
        connect(Backend, &QComboBox::currentIndexChanged, this, [this] {
            const auto Kind = Backend->currentData().toString(); Browse->setEnabled(Kind == "dump" && !Busy);
            Target->setVisible(Kind == "dump"); Browse->setVisible(Kind == "dump");
            Target->setPlaceholderText("Kernel dump path");
            UpdateControls();
        });
        Target->setVisible(false); Browse->setVisible(false);
    }
    void BuildExecution(QVBoxLayout *Layout) {
        auto *Card = new QFrame;
        Card->setProperty("DbgCard", true);
        Card->setProperty("NlCardRole", "toolbar");
        auto *CardLayout = new QVBoxLayout(Card);
        CardLayout->setContentsMargins(8, 5, 8, 5); CardLayout->setSpacing(4);
        auto *Row = new QHBoxLayout; Row->setSpacing(5);
        Continue = Button(Row, "DebugerContinue", "Run", [this] { Dispatch("continue"); }, "primary");
        Pause = Button(Row, "DebugerPause", "Pause", [this] { Interrupt(false); }, "accent");
        CancelWait = Button(Row, "DebugerCancelWait", "Cancel wait", [this] { Interrupt(true); }, "danger");
        Row->addWidget(Divider());
        StepInto = Button(Row, "DebugerStepInto", "Into", [this] { Dispatch("stepInto"); });
        StepOver = Button(Row, "DebugerStepOver", "Over", [this] { Dispatch("stepOver"); });
        StepOut = Button(Row, "DebugerStepOut", "Return", [this] { Dispatch("stepOut"); });
        RunTo = Button(Row, "DebugerRunTo", "Run to cursor", [this] {
            const auto Value = SelectedAddress(Code);
            if (!Value.isEmpty()) Dispatch("runTo", {{"address", Value}});
        });
        Row->addWidget(Divider());
        ToggleBreakpoint = Button(Row, "DebugerToggleBreakpoint", "Breakpoint", [this] { ToggleCodeBreakpoint(); }, "danger");
        Decompile = Button(Row, "DebugerDecompile", "Pseudocode", [this] { RequestAnalysis("decompile"); }, "accent");
        Refresh = Button(Row, "DebugerRefresh", "Refresh", [this] { Capture(); }, "accent");
        Row->addStretch();
        StateBadge = new BodyLabel("DISCONNECTED");
        StateBadge->setObjectName("DebugerStateBadge");
        StateBadge->setProperty("DbgBadge", "disconnected");
        StateBadge->setProperty("NlStatusBadge", "disconnected");
        Row->addWidget(StateBadge);
        CardLayout->addLayout(Row);

        StatusLabel = new BodyLabel("Disconnected. Select a profile and connect.");
        StatusLabel->setObjectName("DebugerStatus"); StatusLabel->setWordWrap(false);
        StatusLabel->setProperty("LanguagePreserveData", true);
        StatusLabel->setProperty("TextRole", "Muted");
        CardLayout->addWidget(StatusLabel);
        Layout->addWidget(Card);
        Shortcut(ToggleBreakpoint, Qt::Key_F2); Shortcut(RunTo, Qt::Key_F4); Shortcut(StepInto, Qt::Key_F7);
        Shortcut(Decompile, Qt::Key_F5);
        Shortcut(StepOver, Qt::Key_F8); Shortcut(Continue, Qt::Key_F9); Shortcut(Pause, Qt::Key_F12);
        Shortcut(StepOut, QKeySequence(Qt::CTRL | Qt::Key_F9));
        auto *GotoAction = new QAction(this); GotoAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_G));
        GotoAction->setShortcutContext(Qt::WidgetWithChildrenShortcut); addAction(GotoAction);
        connect(GotoAction, &QAction::triggered, this, [this] { GoToDialog(); });
    }
    void BuildCode() {
        auto *Navigation = new QHBoxLayout; Navigation->setSpacing(4);
        Back = Button(Navigation, "DebugerBack", "Back", [this] { NavigateHistory(-1); });
        Forward = Button(Navigation, "DebugerForward", "Forward", [this] { NavigateHistory(1); });
        CodeLocation = Input("DebugerCodeLocation", "Address or symbol (Ctrl+G)"); Navigation->addWidget(CodeLocation, 1);
        Button(Navigation, "DebugerGo", "Go", [this] { Navigate(CodeLocation->text()); }, "accent");
        auto *Goto = Button(Navigation, "DebugerGotoDialog", "Address...", [this] { GoToDialog(); });
        Goto->setProperty("DebugerShortcut", "Ctrl+G");
        Goto->setProperty("DebugerCommand", "goTo");
        Button(Navigation, "DebugerFollowBranch", "Follow branch", [this] {
            const auto Value = SelectedRecord(Code)["target"].toString();
            if (Value.isEmpty()) Log("This instruction has no resolved branch target."); else Navigate(Value);
        });
        Code = MakeGrid("DebugerDisassembly", {"State", "Address", "Bytes", "Instruction", "Symbol / Label", "Comment"});
        Code.View->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed);
        const auto CodeFm = Code.View->fontMetrics();
        const int AddrColW = std::max(168, CodeFm.horizontalAdvance("0xFFFFF801765D32BD") + 26);
        Code.View->setColumnWidth(0, std::max(54, CodeFm.horizontalAdvance("> BP") + 24));
        Code.View->setColumnWidth(1, AddrColW);
        Code.View->setColumnWidth(2, 128);
        Code.View->setColumnWidth(3, 210);
        Code.View->setColumnWidth(4, 250);
        CodeTabs = new DebugerTabs; CodeTabs->setObjectName("DebugerCodeTabs");
        CodeTabs->setProperty("DbgTabs", true); CodeTabs->setProperty("NlCompactTabs", true);
        CodeTabs->setDocumentMode(true); CodeTabs->addTab(Code.View, "Disassembly");
        GraphView = new DebugerFlowGraph;
        GraphView->Follow = [this](const QString &Value) { Navigate(Value); };
        auto *GraphScroll = new QScrollArea; GraphScroll->setWidget(GraphView); GraphScroll->setWidgetResizable(false);
        GraphScroll->setObjectName("DebugerGraphScroll"); CodeTabs->addTab(GraphScroll, "Flow graph");
        Pseudocode = new PlainTextEdit; Pseudocode->setObjectName("DebugerPseudocode"); Pseudocode->setReadOnly(true);
        Pseudocode->setProperty("DbgText", true); Pseudocode->setProperty("LanguagePreserveData", true);
        Pseudocode->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
        Pseudocode->setLineWrapMode(QPlainTextEdit::NoWrap); CodeTabs->addTab(Pseudocode, "Pseudocode / F5");
        Upper->addWidget(PaneCard("Code / Analysis", Navigation, CodeTabs));
        connect(CodeLocation, &QLineEdit::returnPressed, this, [this] { Navigate(CodeLocation->text()); });
        connect(Code.View, &QTableView::doubleClicked, this, [this](const QModelIndex &Index) {
            if (Index.column() < 4) {
                const auto Value = SelectedRecord(Code)["target"].toString(); if (!Value.isEmpty()) Navigate(Value);
            }
        });
        Code.View->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(Code.View, &QTableView::clicked, this, [this] { FunctionSelection = false; });
        connect(Code.View->selectionModel(), &QItemSelectionModel::currentChanged, this,
            [this](const QModelIndex &Current) { if (!Rendering && Current.isValid()) FunctionSelection = false; });
        connect(Code.View, &QWidget::customContextMenuRequested, this, [this](const QPoint &Point) {
            const auto Index = Code.View->indexAt(Point);
            if (Index.isValid()) Code.View->setCurrentIndex(Index);
            const auto Value = SelectedAddress(Code); if (Value.isEmpty()) return;
            auto *Menu = new QMenu(Code.View); Menu->setAttribute(Qt::WA_DeleteOnClose);
            auto *Software = Menu->addAction("Toggle software breakpoint (F2)"); Software->setEnabled(CanSetBreakpoint("software"));
            connect(Software, &QAction::triggered, this, [this] { ToggleCodeBreakpoint(); });
            auto *Hardware = Menu->addAction("Hardware execution breakpoint"); Hardware->setEnabled(CanSetBreakpoint("hardwareExecute"));
            connect(Hardware, &QAction::triggered, this, [this, Value] { SetBreakpointAt(Value, "hardwareExecute", 1); });
            Menu->addSeparator();
            auto *PseudocodeAction = Menu->addAction("Decompile function (F5)"); PseudocodeAction->setEnabled(AnalysisAvailable());
            connect(PseudocodeAction, &QAction::triggered, this, [this] { RequestAnalysis("decompile"); });
            auto *GraphAction = Menu->addAction("Flow graph"); GraphAction->setEnabled(AnalysisAvailable());
            connect(GraphAction, &QAction::triggered, this, [this] { RequestAnalysis("graph"); });
            auto *References = Menu->addAction("Find references"); References->setEnabled(AnalysisAvailable());
            connect(References, &QAction::triggered, this, [this] { RequestAnalysis("xrefs"); });
            Menu->popup(Code.View->viewport()->mapToGlobal(Point));
        });
        #ifdef AEGIS_DEBUGGER_LEGACY_TEST
        connect(CodeTabs, &QTabWidget::currentChanged, this,
#else
        connect(CodeTabs->tabBar(), &TabBar::currentChanged, this,
#endif
        [this](int Index) {
            if (Rendering || Busy) return;
            if (Index == 1) RequestAnalysis("graph");
            if (Index == 2) RequestAnalysis("decompile");
        });
        connect(Code.Model, &QStandardItemModel::itemChanged, this, [this](QStandardItem *Item) {
            if (Rendering || Item->column() < 4) return;
            const auto Key = AnnotationKey(Item->index().siblingAtColumn(0).data(RowAddressRole).toString());
            if (Key.isEmpty()) { Log("Annotation needs a module identity and RVA; no annotation was saved."); return; }
            auto Record = Annotations[Key].toObject(); Record[Item->column() == 4 ? "label" : "comment"] = Item->text();
            Annotations[Key] = Record; ScheduleSave();
        });
    }
    void BuildRegisters() {
        Registers = MakeGrid("DebugerRegisters", {"State", "Register", "Value"});
        Registers.View->setColumnWidth(0, 48);
        Registers.View->setColumnWidth(1, 76);
        auto *Actions = new QHBoxLayout; Actions->setSpacing(4);
        Actions->addStretch();
        Button(Actions, "DebugerRegisterCode", "Follow code", [this] {
            const auto Value = SelectedRecord(Registers)["value"].toString(); if (!Value.isEmpty()) Navigate(Value);
        });
        Button(Actions, "DebugerRegisterMemory", "Follow memory", [this] {
            const auto Value = SelectedRecord(Registers)["value"].toString(); if (!Value.isEmpty()) ReadMemory(Value);
        });
        EditRegister = Button(Actions, "DebugerEditRegister", "Edit", [this] {
            const auto Record = SelectedRecord(Registers); if (Record.isEmpty()) return;
            bool Ok = false;
            const auto Value = FluentInputDialog::getText(this, "Register", Record["name"].toString(),
                QLineEdit::Normal, Record["value"].toString(), &Ok);
            if (Ok) Dispatch("writeRegister", {{"name", Record["name"]}, {"value", Value.trimmed()}});
        }, "accent");
        Upper->addWidget(PaneCard("Registers / Flags", Actions, Registers.View));
        connect(Registers.View, &QTableView::doubleClicked, this, [this] {
            const auto Value = SelectedRecord(Registers)["value"].toString(); if (!Value.isEmpty()) Navigate(Value);
        });
    }
    void BuildMemory() {
        auto *Row = new QHBoxLayout; Row->setSpacing(4);
        MemoryLocation = Input("DebugerMemoryLocation", "Memory address"); Row->addWidget(MemoryLocation, 1);
        Read = Button(Row, "DebugerReadMemory", "Read", [this] { ReadMemory(MemoryLocation->text()); }, "accent");
        Button(Row, "DebugerPreviousMemory", "-100", [this] { MoveMemory(false); });
        Button(Row, "DebugerNextMemory", "+100", [this] { MoveMemory(true); });
        Memory = MakeGrid("DebugerMemory", {"Address", "Hex (16 bytes)", "ASCII"});
        Memory.View->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed);
        const auto MemFm = Memory.View->fontMetrics();
        Memory.View->setColumnWidth(0, std::max(168, MemFm.horizontalAdvance("0xFFFFF801778B7EE0") + 26));
        Memory.View->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Fixed);
        Memory.View->horizontalHeader()->resizeSection(1, std::max(365,
            MemFm.horizontalAdvance(QString(47, QChar('F'))) + 32));
        auto *Writes = new QHBoxLayout; Writes->setSpacing(6);
        Write = Button(Writes, "DebugerWriteMemory", "Apply / verify", [this] { ApplyMemory(); }, "primary");
        Undo = Button(Writes, "DebugerUndoMemory", "Undo last write", [this] { UndoMemory(); });
        MemoryState = new BodyLabel("Read-only until a backend permits writes.");
        MemoryState->setProperty("LanguagePreserveData", true);
        MemoryState->setProperty("DbgMuted", true);
        MemoryState->setProperty("TextRole", "Muted");
        Writes->addWidget(MemoryState, 1);
        Lower->addWidget(PaneCard("Memory / Hex + ASCII", Row, Memory.View, Writes));
        connect(MemoryLocation, &QLineEdit::returnPressed, this, [this] { ReadMemory(MemoryLocation->text()); });
    }
    void BuildStack() {
        auto *Tabs = new DebugerTabs; Tabs->setObjectName("DebugerStackTabs");
        Tabs->setProperty("DbgTabs", true);
        Tabs->setProperty("NlCompactTabs", true);
        Tabs->setDocumentMode(true);
        Frames = MakeGrid("DebugerCallStack", {"Frame", "Instruction", "Stack", "Return", "Symbol", "Source"});
        const int StackAddrW = std::max(166, Frames.View->fontMetrics().horizontalAdvance("0xFFFFF801765D32BD") + 22);
        Frames.View->setColumnWidth(0, 52);
        Frames.View->setColumnWidth(1, StackAddrW);
        Frames.View->setColumnWidth(2, StackAddrW);
        Frames.View->setColumnWidth(3, StackAddrW);
        Frames.View->setColumnWidth(4, 240);
        RawStack = MakeGrid("DebugerRawStack", {"Address", "Value", "Symbol"});
        RawStack.View->setColumnWidth(0, StackAddrW);
        RawStack.View->setColumnWidth(1, StackAddrW);
        Tabs->addTab(Frames.View, "Call stack"); Tabs->addTab(RawStack.View, "Raw stack");
        Lower->addWidget(Tabs);
        connect(Frames.View, &QTableView::doubleClicked, this, [this] {
            const auto Record = SelectedRecord(Frames);
            if (!Record.isEmpty()) Dispatch("selectFrame", {{"index", Record["index"]}}, false,
                [this, Record](const KernelDebugResult &Result) { if (Result.Ok) Navigate(Record["instruction"].toString()); });
        });
        connect(RawStack.View, &QTableView::doubleClicked, this, [this] {
            const auto Record = SelectedRecord(RawStack); if (!Record.isEmpty()) Navigate(Record["value"].toString());
        });
    }
    void BuildAuxiliary() {
        Auxiliary = new DebugerTabs; Auxiliary->setObjectName("DebugerAuxiliaryTabs");
        Auxiliary->setProperty("DbgTabs", true);
        Auxiliary->setProperty("NlCompactTabs", true);
        Auxiliary->setDocumentMode(true);
        auto *BreakpointWidget = new QWidget; auto *Layout = new QVBoxLayout(BreakpointWidget);
        Layout->setContentsMargins(6, 6, 6, 6); Layout->setSpacing(5);
        auto *Row = new QHBoxLayout; Row->setSpacing(5);
        BreakpointAddress = Input("DebugerBreakpointAddress", "Breakpoint address"); Row->addWidget(BreakpointAddress, 1);
        BreakpointType = new QComboBox; BreakpointType->setObjectName("DebugerBreakpointType");
        BreakpointType->setProperty("DbgInput", true); BreakpointType->setProperty("DbgCompact", true);
        BreakpointType->addItem("Software INT3", "software");
        BreakpointType->addItem("Hardware execute", "hardwareExecute");
        BreakpointType->addItem("Hardware write", "hardwareWrite");
        BreakpointType->addItem("Hardware read/write", "hardwareReadWrite"); Row->addWidget(BreakpointType);
        BreakpointLength = new QComboBox; BreakpointLength->setObjectName("DebugerBreakpointLength");
        BreakpointLength->setProperty("DbgInput", true); BreakpointLength->setProperty("DbgCompact", true);
        for (const int Length : {1, 2, 4, 8}) BreakpointLength->addItem(QString::number(Length) + " byte(s)", Length);
        Row->addWidget(BreakpointLength);
        BreakpointCondition = Input("DebugerBreakpointCondition", "Condition (optional)"); Row->addWidget(BreakpointCondition, 1);
        OneShot = new CheckBox("One shot"); OneShot->setObjectName("DebugerOneShot"); Row->addWidget(OneShot);
        OneShot->setProperty("DbgCheck", true);
        AddBreakpoint = Button(Row, "DebugerAddBreakpoint", "Add", [this] {
            AddSelectedBreakpoint();
        }, "primary");
        connect(BreakpointType, &QComboBox::currentIndexChanged, this, [this] {
            const auto Type = BreakpointType->currentData().toString();
            if (Type == "software" || Type == "hardwareExecute") BreakpointLength->setCurrentIndex(0);
            UpdateControls();
        });
        EnableBreakpoint = Button(Row, "DebugerEnableBreakpoint", "Enable / disable", [this] {
            const auto Record = SelectedRecord(Breakpoints);
            if (!Record.isEmpty()) Dispatch("enableBreakpoint", {{"id", Record["id"]}, {"enabled", !Record["enabled"].toBool()}});
        });
        DeleteBreakpoint = Button(Row, "DebugerRemoveBreakpoint", "Remove", [this] {
            const auto Record = SelectedRecord(Breakpoints);
            if (!Record.isEmpty()) Dispatch("removeBreakpoint", {{"id", Record["id"]}});
        }, "danger");
        Layout->addLayout(Row);
        HardwareSlots = new BodyLabel("Hardware breakpoints use four physical slots per logical CPU; occupied slots are never stolen.");
        HardwareSlots->setObjectName("DebugerHardwareSlots"); HardwareSlots->setProperty("DbgMuted", true);
        HardwareSlots->setProperty("LanguagePreserveData", true); Layout->addWidget(HardwareSlots);
        Breakpoints = MakeGrid("DebugerBreakpoints", {"ID", "Address", "Type", "Length", "Slot", "State", "Hits", "One shot", "Condition / Error"});
        Breakpoints.View->setColumnWidth(0, 48);
        Breakpoints.View->setColumnWidth(1, 152);
        Breakpoints.View->setColumnWidth(2, 124);
        Breakpoints.View->setColumnWidth(3, 56);
        Breakpoints.View->setColumnWidth(4, 64);
        Breakpoints.View->setColumnWidth(5, 100);
        Breakpoints.View->setColumnWidth(6, 52);
        Breakpoints.View->setColumnWidth(7, 68);
        Layout->addWidget(Breakpoints.View, 1); Auxiliary->addTab(BreakpointWidget, "Breakpoints");
        Modules = MakeGrid("DebugerModules", {"Base", "Size", "Module", "Identity"});
        Modules.View->setColumnWidth(0, 152);
        Modules.View->setColumnWidth(1, 96);
        Modules.View->setColumnWidth(2, 180);
        BuildAnalysis();
        Cpus = MakeGrid("DebugerCpus", {"CPU", "Context", "Process", "Thread"}); Auxiliary->addTab(Cpus.View, "CPU / Context");
        Processes = MakeGrid("DebugerProcesses", {"Context", "PID", "Process", "EPROCESS", "KPROCESS"});
        Threads = MakeGrid("DebugerThreads", {"Context", "TID", "PID", "ETHREAD", "KTHREAD", "EPROCESS"});
        auto *ProcessPanel = new QWidget; auto *ProcessLayout = new QVBoxLayout(ProcessPanel); ProcessLayout->setContentsMargins(6, 4, 6, 6); ProcessLayout->setSpacing(4);
        ProcessState = new BodyLabel; ProcessState->setWordWrap(true); ProcessState->setProperty("LanguagePreserveData", true);
        ProcessState->setProperty("DbgMuted", true); ProcessState->setProperty("TextRole", "Muted");
        ProcessLayout->addWidget(ProcessState); ProcessLayout->addWidget(Processes.View, 1);
        Auxiliary->addTab(ProcessPanel, "Processes / EPROCESS");
        auto *ThreadPanel = new QWidget; auto *ThreadLayout = new QVBoxLayout(ThreadPanel); ThreadLayout->setContentsMargins(6, 4, 6, 6); ThreadLayout->setSpacing(4);
        ThreadState = new BodyLabel; ThreadState->setWordWrap(true); ThreadState->setProperty("LanguagePreserveData", true);
        ThreadState->setProperty("DbgMuted", true); ThreadState->setProperty("TextRole", "Muted");
        ThreadLayout->addWidget(ThreadState); ThreadLayout->addWidget(Threads.View, 1);
        Auxiliary->addTab(ThreadPanel, "Threads / ETHREAD");
        connect(Processes.View, &QTableView::doubleClicked, this, [this] {
            const auto Record = SelectedRecord(Processes);
            if (!Record.isEmpty()) Dispatch("selectProcess", {{"address", Record["address"]}});
        });
        connect(Threads.View, &QTableView::doubleClicked, this, [this] {
            const auto Record = SelectedRecord(Threads);
            if (!Record.isEmpty()) Dispatch("selectThread", {{"address", Record["address"]}, {"process", Record["process"]}});
        });
        connect(Cpus.View, &QTableView::doubleClicked, this, [this] {
            const auto Record = SelectedRecord(Cpus); if (!Record.isEmpty()) Dispatch("selectCpu", {{"id", Record["id"]}});
        });
        connect(Modules.View, &QTableView::doubleClicked, this, [this] {
            const auto Record = SelectedRecord(Modules); if (!Record.isEmpty()) Navigate(Record["base"].toString());
        });
        Source = new PlainTextEdit; Source->setObjectName("DebugerSource"); Source->setReadOnly(true);
        Source->setProperty("LanguagePreserveData", true); Source->setLineWrapMode(QPlainTextEdit::NoWrap);
        Source->setProperty("DbgText", true);
        Source->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont)); Source->document()->setMaximumBlockCount(3000);
        Auxiliary->addTab(Source, "Source");
        auto *ConsoleWidget = new QWidget; auto *ConsoleLayout = new QVBoxLayout(ConsoleWidget);
        ConsoleLayout->setContentsMargins(6, 6, 6, 6); ConsoleLayout->setSpacing(5);
        Output = new PlainTextEdit; Output->setObjectName("DebugerCommandOutput"); Output->setReadOnly(true);
        Output->setProperty("LanguagePreserveData", true); Output->setLineWrapMode(QPlainTextEdit::NoWrap);
        Output->setProperty("DbgText", true);
        Output->setFont(Source->font()); Output->document()->setMaximumBlockCount(MaxLogLines);
        ConsoleLayout->addWidget(Output, 1);
        auto *CommandRow = new QHBoxLayout; CommandRow->setSpacing(5);
        Command = Input("DebugerCommand", "Command: r, u, db, dq, k, lm, x, ln"); CommandRow->addWidget(Command, 1);
        Execute = Button(CommandRow, "DebugerExecute", "Execute", [this] { ExecuteCommand(); }, "primary");
        ConsoleLayout->addLayout(CommandRow); Auxiliary->addTab(ConsoleWidget, "Commands");
        connect(Command, &QLineEdit::returnPressed, this, [this] { ExecuteCommand(); });
        Events = new PlainTextEdit; Events->setObjectName("DebugerEvents"); Events->setReadOnly(true);
        Events->setProperty("DbgText", true);
        Events->setProperty("LanguagePreserveData", true); Events->document()->setMaximumBlockCount(MaxLogLines);
        Auxiliary->addTab(Events, "Events");
        auto *Help = new PlainTextEdit; Help->setReadOnly(true); Help->setObjectName("DebugerSessionInfo");
        Help->setProperty("DbgText", true);
        Help->setPlainText("F2: software INT3   F5: pseudocode   F7: into   F8: over   F9: run   F12: pause\n"
            "F4: run to cursor   Ctrl+F9: return   Ctrl+G: address / symbol\n\n"
            "One active session; saved profiles are selected above. Hiding this page keeps the session attached.\n"
            "Local kernel debugging shares the Ring0Core VT engine. Dump sessions are read-only.\n"
            "Hardware execution breakpoints have length 1; write/read-write lengths are 1, 2, 4 or 8 with natural alignment.\n"
            "Windows and this GUI pause during a kernel stop; the independent stop console handles interaction.\n"
            "F5 uses real Ghidra analysis. At a system stop only prepared pseudocode is available; uncached analysis waits for explicit resume.\n"
            "Analysis results are bound to the captured module and context; missing pages are never fabricated.\n"
            "Annotations are stored by module identity + RVA. Code and memory data stay in their original language.");
        Auxiliary->addTab(Help, "Session / Shortcuts");
    }
    void BuildAnalysis() {
        Explorer = new DebugerTabs; Explorer->setObjectName("DebugerExplorerTabs");
        Explorer->setProperty("DbgTabs", true); Explorer->setProperty("NlCompactTabs", true);
        Explorer->setDocumentMode(true); Explorer->setMinimumWidth(230);
        auto *ModulePanel = new QWidget; auto *ModuleLayout = new QVBoxLayout(ModulePanel);
        ModuleLayout->setContentsMargins(5, 5, 5, 5); ModuleLayout->setSpacing(5);
        auto *ModuleActions = new QHBoxLayout;
        Analyze = Button(ModuleActions, "DebugerAnalyzeModule", "Analyze module", [this] { AnalyzeSelection(); }, "primary");
        CancelAnalysis = Button(ModuleActions, "DebugerCancelAnalysis", "Cancel", [this] { CancelAnalysisRequest(); });
        ModuleLayout->addLayout(ModuleActions);
        AnalysisState = new BodyLabel("Select a module or an instruction to analyze.");
        AnalysisState->setObjectName("DebugerAnalysisState"); AnalysisState->setWordWrap(true);
        AnalysisState->setProperty("LanguagePreserveData", true); AnalysisState->setProperty("DbgMuted", true);
        ModuleLayout->addWidget(AnalysisState); ModuleLayout->addWidget(Modules.View, 1);
        Explorer->addTab(ModulePanel, "Modules");
        auto *FunctionPanel = new QWidget; auto *FunctionLayout = new QVBoxLayout(FunctionPanel);
        FunctionLayout->setContentsMargins(5, 5, 5, 5); FunctionLayout->setSpacing(5);
        auto *FunctionActions = new QHBoxLayout;
        FunctionFilter = Input("DebugerFunctionFilter", "Filter functions"); FunctionActions->addWidget(FunctionFilter, 1);
        FunctionSearch = Button(FunctionActions, "DebugerFindFunctions", "Find", [this] {
            FunctionOffset = 0; RequestAnalysis("listFunctions");
        });
        FunctionLayout->addLayout(FunctionActions);
        Functions = MakeGrid("DebugerFunctions", {"Address", "Function", "Size"});
        Functions.View->setColumnWidth(0, 155); Functions.View->setColumnWidth(1, 200);
        FunctionLayout->addWidget(Functions.View, 1);
        auto *FunctionPages = new QHBoxLayout;
        FunctionPrevious = Button(FunctionPages, "DebugerFunctionsPrevious", "Previous", [this] {
            FunctionOffset = std::max(0, FunctionOffset - AnalysisPageSize); RequestAnalysis("listFunctions");
        });
        FunctionNext = Button(FunctionPages, "DebugerFunctionsNext", "Next", [this] {
            FunctionOffset += AnalysisPageSize; RequestAnalysis("listFunctions");
        });
        FunctionLayout->addLayout(FunctionPages); Explorer->addTab(FunctionPanel, "Functions");
        connect(FunctionFilter, &QLineEdit::returnPressed, FunctionSearch, &QPushButton::click);
        connect(Functions.View, &QTableView::clicked, this, [this] { FunctionSelection = true; });
        connect(Functions.View->selectionModel(), &QItemSelectionModel::currentChanged, this,
            [this](const QModelIndex &Current) { if (Current.isValid()) FunctionSelection = true; });
        connect(Functions.View, &QTableView::doubleClicked, this, [this] {
            const auto Value = SelectedAddress(Functions); if (!Value.isEmpty()) Navigate(Value);
        });
        auto *StringPanel = new QWidget; auto *StringLayout = new QVBoxLayout(StringPanel);
        StringLayout->setContentsMargins(5, 5, 5, 5); StringLayout->setSpacing(5);
        auto *StringActions = new QHBoxLayout;
        StringFilter = Input("DebugerStringFilter", "Filter strings"); StringActions->addWidget(StringFilter, 1);
        StringSearch = Button(StringActions, "DebugerFindStrings", "Find", [this] {
            StringOffset = 0; RequestAnalysis("listStrings");
        });
        StringLayout->addLayout(StringActions);
        Strings = MakeGrid("DebugerStrings", {"Address", "Text"}); Strings.View->setColumnWidth(0, 155);
        StringLayout->addWidget(Strings.View, 1);
        auto *StringPages = new QHBoxLayout;
        StringPrevious = Button(StringPages, "DebugerStringsPrevious", "Previous", [this] {
            StringOffset = std::max(0, StringOffset - AnalysisPageSize); RequestAnalysis("listStrings");
        });
        StringNext = Button(StringPages, "DebugerStringsNext", "Next", [this] {
            StringOffset += AnalysisPageSize; RequestAnalysis("listStrings");
        });
        StringLayout->addLayout(StringPages); Explorer->addTab(StringPanel, "Strings");
        connect(StringFilter, &QLineEdit::returnPressed, StringSearch, &QPushButton::click);
        connect(Strings.View, &QTableView::doubleClicked, this, [this] {
            const auto Value = SelectedAddress(Strings); if (!Value.isEmpty()) ReadMemory(Value);
        });
        auto *XrefPanel = new QWidget; auto *XrefLayout = new QVBoxLayout(XrefPanel);
        XrefLayout->setContentsMargins(5, 5, 5, 5); XrefLayout->setSpacing(5);
        auto *XrefActions = new QHBoxLayout;
        FindXrefs = Button(XrefActions, "DebugerFindXrefs", "References to selection", [this] { RequestAnalysis("xrefs"); });
        XrefLayout->addLayout(XrefActions);
        Xrefs = MakeGrid("DebugerXrefs", {"From", "To", "Kind"});
        Xrefs.View->setColumnWidth(0, 155); Xrefs.View->setColumnWidth(1, 155);
        XrefLayout->addWidget(Xrefs.View, 1); Explorer->addTab(XrefPanel, "References");
        connect(Xrefs.View, &QTableView::doubleClicked, this, [this] {
            const auto Value = SelectedAddress(Xrefs); if (!Value.isEmpty()) Navigate(Value);
        });
        Upper->insertWidget(0, Explorer);
    }
    bool AnalysisAvailable() const {
        const auto State = Snapshot["state"].toString();
        if (State == "disconnected" || State == "error" || Session.isEmpty()) return false;
        const auto Caps = Snapshot["capabilities"].toObject();
        return Caps.contains("analysis") ? Caps["analysis"].toBool() : Capability("readMemory");
    }
    QJsonObject AnalysisModuleAt(const QString &Value) const {
        quint64 At = 0;
        if (!Address(Value, At)) return {};
        for (const auto &Entry : Snapshot["modules"].toArray()) {
            const auto Module = Entry.toObject(); quint64 Base = 0, Size = 0;
            if (Address(Module["base"].toString(), Base) && Address(Module["size"].toString(), Size) &&
                At >= Base && At - Base < Size) return Module;
        }
        return {};
    }
    void AnalyzeSelection() {
        if (Busy || !AnalysisAvailable()) return;
        auto Module = SelectedRecord(Modules);
        if (Module.isEmpty()) Module = AnalysisModuleAt(SelectedAddress(Code));
        if (Module.isEmpty()) { AnalysisState->setText("Select a loaded module before analysis."); return; }
        AnalysisBusy = true; FunctionOffset = StringOffset = 0;
        AnalysisState->setText("Analyzing " + Module["name"].toString() + "...");
        Dispatch("analyzeModule", {{"base", Module["base"]}, {"moduleId", Module["identity"]}}, false,
            [this, Module](const KernelDebugResult &Result) {
                if (!Result.Ok) { AnalysisState->setText(Result.Error); return; }
                AnalysisModuleId = Result.Data["moduleId"].toString(Module["identity"].toString());
                AnalysisState->setText(Result.Data["status"].toString("Module captured for analysis."));
                RenderAnalysis("listFunctions", Result.Data);
            });
    }
    void RequestAnalysis(const QString &Operation) {
        if (Busy || !AnalysisAvailable()) return;
        QJsonObject Arguments;
        if (Operation == "listFunctions" || Operation == "listStrings") {
            if (AnalysisModuleId.isEmpty()) {
                AnalysisState->setText("Analyze a module first, then query its functions or strings."); return;
            }
            Arguments = {{"moduleId", AnalysisModuleId}, {"limit", AnalysisPageSize},
                {"offset", Operation == "listFunctions" ? FunctionOffset : StringOffset},
                {"filter", Operation == "listFunctions" ? FunctionFilter->text() : StringFilter->text()}};
        } else {
            auto Value = FunctionSelection ? SelectedAddress(Functions) : SelectedAddress(Code);
            if (Value.isEmpty()) Value = SelectedAddress(Code);
            if (Value.isEmpty()) Value = CodeAddress;
            if (Value.isEmpty()) { AnalysisState->setText("Select an instruction or function first."); return; }
            Arguments = {{"address", Value}};
            if (!AnalysisModuleId.isEmpty()) Arguments["moduleId"] = AnalysisModuleId;
        }
        if (Operation == "decompile" || Operation == "graph") {
            const QSignalBlocker Blocker(CodeTabs);
            CodeTabs->setCurrentIndex(Operation == "graph" ? 1 : 2);
        }
        if (Operation == "decompile") Pseudocode->setPlainText("Analyzing captured function...");
        AnalysisBusy = true; AnalysisState->setText(Operation + "...");
        Dispatch(Operation, Arguments, false, [this, Operation](const KernelDebugResult &Result) {
            if (!Result.Ok) {
                AnalysisState->setText(Result.Error);
                if (Operation == "decompile") Pseudocode->setPlainText("Analysis unavailable\n\n" + Result.Error);
                if (Operation == "graph") GraphView->SetGraph({});
                return;
            }
            if (Result.Data["moduleId"].isString()) AnalysisModuleId = Result.Data["moduleId"].toString();
            RenderAnalysis(Operation, Result.Data);
        });
    }
    void RenderAnalysis(const QString &Operation, const QJsonObject &Data) {
        if (Operation == "listFunctions") {
            Clear(Functions);
            for (const auto &Entry : Data["functions"].toArray()) {
                const auto Record = Entry.toObject();
                Append(Functions, {Record["address"].toString(), Record["name"].toString(), JsonText(Record, "size")},
                    Record, Record["address"].toString());
            }
            FunctionMore = Data.contains("hasMore") ? Data["hasMore"].toBool() : Functions.Model->rowCount() == AnalysisPageSize;
        } else if (Operation == "listStrings") {
            Clear(Strings);
            for (const auto &Entry : Data["strings"].toArray()) {
                const auto Record = Entry.toObject();
                Append(Strings, {Record["address"].toString(), Record["text"].toString()}, Record, Record["address"].toString());
            }
            StringMore = Data.contains("hasMore") ? Data["hasMore"].toBool() : Strings.Model->rowCount() == AnalysisPageSize;
        } else if (Operation == "xrefs") {
            Clear(Xrefs);
            for (const auto &Entry : Data["xrefs"].toArray()) {
                const auto Record = Entry.toObject();
                Append(Xrefs, {Record["address"].toString(), Record["target"].toString(), Record["kind"].toString()},
                    Record, Record["address"].toString());
            }
            Explorer->setCurrentIndex(3);
        } else if (Operation == "graph") {
            GraphView->SetGraph(Data["graph"].isObject() ? Data["graph"].toObject() : Data);
        } else if (Operation == "decompile") {
            const auto Value = Data["decompile"].isObject() ? Data["decompile"].toObject() : Data;
            QString Text = Value["text"].toString();
            const auto Status = Value["status"].toString();
            if (Text.isEmpty()) Text = "No pseudocode returned.";
            if (!Status.isEmpty() && Status != "completed") Text.prepend(Status + "\n\n");
            QStringList Warnings;
            for (const auto &Warning : Value["warnings"].toArray()) Warnings.append(Warning.toString());
            if (!Warnings.isEmpty()) Text.prepend(Warnings.join('\n') + "\n\n");
            Pseudocode->setPlainText(Text);
        }
        AnalysisState->setText(Data["status"].toString("Analysis results belong to the captured module and debug context."));
    }
    void CancelAnalysisRequest() {
        if (!AnalysisBusy || !Service) return;
        CancelAnalysis->setEnabled(false); AnalysisState->setText("Cancelling analysis...");
        QPointer<DebugerPage> Page(this); auto Client = Service; const auto Tokens = SnapshotTokens(Snapshot);
        if (!StartBackgroundWork([Page, Client, Tokens] {
            KernelDebugResult Result;
            try { Result = Client->Execute("cancelAnalysis", Tokens); }
            catch (...) { Result.Error = "Analysis cancellation failed."; }
            if (!qApp) return;
            QMetaObject::invokeMethod(qApp, [Page, Result] {
                if (!Page) return;
                Page->AnalysisState->setText(Result.Ok ? "Analysis cancellation requested." : Result.Error);
                Page->UpdateControls();
            }, Qt::QueuedConnection);
        })) {
            AnalysisState->setText("Application is shutting down."); UpdateControls();
        }
    }
    void ClearAnalysis() {
        AnalysisModuleId.clear(); FunctionOffset = StringOffset = 0; FunctionMore = StringMore = FunctionSelection = false;
        if (Functions.Model) Clear(Functions);
        if (Strings.Model) Clear(Strings);
        if (Xrefs.Model) Clear(Xrefs);
        if (GraphView) GraphView->SetGraph({});
        if (Pseudocode) Pseudocode->clear();
        if (AnalysisState) AnalysisState->setText("Analysis cleared: the debug context changed.");
    }
    void SetStatus(const QString &Text) { StatusLabel->setText(Text); }
    void Log(const QString &Text) {
        if (!Text.isEmpty()) Events->appendPlainText(QDateTime::currentDateTime().toString("HH:mm:ss ") + Text.left(32768));
    }
    QString SelectedAddress(const Grid &Table) const {
        const auto Index = Table.View->currentIndex();
        return Index.isValid() ? Index.siblingAtColumn(0).data(RowAddressRole).toString() : QString();
    }
    QJsonObject SelectedRecord(const Grid &Table) const {
        const auto Index = Table.View->currentIndex();
        return Index.isValid() ? Index.siblingAtColumn(0).data(RowRecordRole).toJsonObject() : QJsonObject();
    }
    void Append(Grid &Table, const QStringList &Texts, const QJsonObject &Record, const QString &Value = {}) {
        QList<QStandardItem *> Items; for (const auto &Text : Texts) Items.append(Cell(Text));
        if (Items.isEmpty()) return;
        Items[0]->setData(Record, RowRecordRole); Items[0]->setData(Value, RowAddressRole);
        Table.Model->appendRow(Items);
    }
    void StyleCell(Grid &Table, int Row, int Column, const QString &Semantic, bool Bold = false) {
        if (auto *Item = Table.Model->item(Row, Column)) {
            Item->setData(Semantic, NlSemanticRole);
            const auto Color = SemanticQtColor(Semantic, Theme::isDark());
            if (Color.isValid()) Item->setForeground(Color);
            if (Bold) { auto Font = Item->font(); Font.setBold(true); Item->setFont(Font); }
        }
    }
    void StyleRowHighlight(Grid &Table, int Row, const QString &Tag) {
        if (auto *First = Table.Model->item(Row, 0)) First->setData(Tag, NlRowHighlightRole);
        const auto Bg = RowHighlightQtColor(Tag, Theme::isDark());
        if (!Bg.isValid()) return;
        for (int C = 0; C < Table.Model->columnCount(); ++C)
            if (auto *Item = Table.Model->item(Row, C)) Item->setBackground(Bg);
    }
    void Clear(Grid &Table) { Table.Model->removeRows(0, Table.Model->rowCount()); }
    bool Capability(const char *Name) const { return Snapshot["capabilities"].toObject()[Name].toBool(); }
    bool CanSetBreakpoint(const QString &Type) const {
        if (Busy || !Capability("breakpoints")) return false;
        const auto Caps = Snapshot["capabilities"].toObject();
        const auto Key = Type == "software" ? "softwareBreakpoints" : "hardwareBreakpoints";
        return !Caps.contains(Key) || Caps[Key].toBool();
    }
    void UpdateControls() {
        if (!Connect || !StatusLabel) return;
        const auto State = Snapshot["state"].toString("disconnected");
        const bool Attached = State != "disconnected" && State != "error";
        if (StateBadge) {
            const QString Kind = State == "dump" ? "dump" : State == "running" ? "running" :
                State == "error" ? "error" : Attached ? "stopped" : "disconnected";
            StateBadge->setText(State.toUpper());
            if (StateBadge->property("DbgBadge").toString() != Kind) {
                StateBadge->setProperty("DbgBadge", Kind);
                StateBadge->setProperty("NlStatusBadge", Kind);
                StateBadge->style()->unpolish(StateBadge);
                StateBadge->style()->polish(StateBadge);
            }
        }
        Connect->setEnabled(!Busy && !Attached); Disconnect->setEnabled(!Busy && Attached);
        Backend->setEnabled(!Busy && !Attached); Target->setEnabled(!Busy && !Attached && Backend->currentData() == "dump");
        SymbolPath->setEnabled(!Busy && !Attached); Profiles->setEnabled(!Busy && !Attached);
        Browse->setEnabled(!Busy && !Attached && Backend->currentData() == "dump");
        Continue->setEnabled(!Busy && Capability("continue")); StepInto->setEnabled(!Busy && Capability("stepInto"));
        StepOver->setEnabled(!Busy && Capability("stepOver")); StepOut->setEnabled(!Busy && Capability("stepOut"));
        RunTo->setEnabled(!Busy && Capability("runTo"));
        Pause->setEnabled(Capability("pause") && !InterruptBusy && State != "dump" && Snapshot["backend"] != "dump");
        CancelWait->setEnabled(Busy && !InterruptBusy);
        ToggleBreakpoint->setEnabled(CanSetBreakpoint("software"));
        AddBreakpoint->setEnabled(CanSetBreakpoint(BreakpointType->currentData().toString()));
        for (auto *Control : {EnableBreakpoint, DeleteBreakpoint}) Control->setEnabled(!Busy && Capability("breakpoints"));
        BreakpointType->setEnabled(!Busy && Capability("breakpoints"));
        const auto Type = BreakpointType->currentData().toString();
        BreakpointLength->setEnabled(!Busy && Capability("breakpoints") && Type != "software" && Type != "hardwareExecute");
        EditRegister->setEnabled(!Busy && Capability("writeRegisters"));
        Read->setEnabled(!Busy && Capability("readMemory")); Write->setEnabled(!Busy && Capability("writeMemory") && !MemoryBytes.isEmpty());
        Undo->setEnabled(!Busy && Capability("writeMemory") && !UndoWrites.isEmpty() &&
            UndoWrites.back().Session == Session && UndoWrites.back().Context == ContextIdentity(Snapshot));
        Execute->setEnabled(!Busy && Capability("execute")); Command->setEnabled(!Busy && Capability("execute"));
        const bool CanAnalyze = !Busy && AnalysisAvailable();
        const auto Caps = Snapshot["capabilities"].toObject();
        const auto AnalysisReadiness = Snapshot["analysisReadiness"].toObject();
        if (Attached && AnalysisReadiness.contains("ready") && !AnalysisReadiness["ready"].toBool() && !AnalysisBusy &&
            !AnalysisReadiness["reason"].toString().isEmpty()) AnalysisState->setText(AnalysisReadiness["reason"].toString());
        Decompile->setEnabled(CanAnalyze && (!Caps.contains("decompile") || Caps["decompile"].toBool()));
        for (auto *Control : {Analyze, FunctionSearch, StringSearch, FindXrefs}) Control->setEnabled(CanAnalyze);
        CancelAnalysis->setEnabled(AnalysisBusy);
        FunctionPrevious->setEnabled(CanAnalyze && FunctionOffset > 0);
        FunctionNext->setEnabled(CanAnalyze && FunctionMore);
        StringPrevious->setEnabled(CanAnalyze && StringOffset > 0);
        StringNext->setEnabled(CanAnalyze && StringMore);
        Refresh->setEnabled(!Busy && Attached); Back->setEnabled(!Busy && HistoryIndex > 0);
        Forward->setEnabled(!Busy && HistoryIndex + 1 < History.size());
    }
    void Dispatch(const QString &Operation, const QJsonObject &Arguments = {}, bool NewSession = false,
                  std::function<void(const KernelDebugResult &)> Completed = {}) {
        if (Busy || !Service) return;
        auto BoundArguments = Arguments;
        if (Operation != "connect" && Operation != "status") {
            const auto Tokens = SnapshotTokens(Snapshot);
            for (auto It = Tokens.begin(); It != Tokens.end(); ++It)
                if (!BoundArguments.contains(It.key())) BoundArguments[It.key()] = It.value();
        }
        Busy = true; const quint64 Serial = ++RequestSerial; UpdateControls();
        SetStatus(Operation + "...");
        QPointer<DebugerPage> Page(this); auto Client = Service;
        if (!StartBackgroundWork([Page, Client, Serial, Operation, BoundArguments, NewSession, Completed = std::move(Completed)] {
            KernelDebugResult Result;
            try { Result = Client->Execute(Operation, BoundArguments); }
            catch (const std::exception &Error) { Result.Error = QString::fromUtf8(Error.what()); }
            catch (...) { Result.Error = "Debugger operation failed with an unexpected exception."; }
            if (!qApp) return;
            QMetaObject::invokeMethod(qApp, [Page, Serial, Operation, NewSession, Completed, Result = std::move(Result)]() mutable {
                if (!Page || Serial != Page->RequestSerial) return;
                Page->Busy = false;
                if (Operation == "analyzeModule" || Operation == "listFunctions" || Operation == "listStrings" ||
                    Operation == "xrefs" || Operation == "graph" || Operation == "decompile") Page->AnalysisBusy = false;
                const bool Accepted = !Result.Snapshot.isEmpty()
                    ? Page->ApplySnapshot(Result.Snapshot, NewSession)
                    : Page->ApplySnapshot(Page->Service->Status(), false);
                for (const auto &Event : Result.Events) Page->Log(Event);
                if (!Result.Ok) { Page->SetStatus(Result.Error); Page->Log(Operation + ": " + Result.Error); }
                else {
                    Page->SetStatus(Page->StatusText());
                    if (Operation == "execute") {
                        const auto Text = Result.Data["output"].toString();
                        if (!Text.isEmpty()) Page->Output->appendPlainText(Text.left(256 * 1024));
                    }
                }
                if (Completed && Accepted) Completed(Result);
                else if (!Accepted && (Operation == "analyzeModule" || Operation == "listFunctions" ||
                    Operation == "listStrings" || Operation == "xrefs" || Operation == "decompile" || Operation == "graph")) {
                    Page->ClearAnalysis(); Page->AnalysisState->setText("Discarded stale analysis result; select the current target again.");
                }
                Page->UpdateControls();
            }, Qt::QueuedConnection);
        })) { Busy = false; AnalysisBusy = false; SetStatus("Application is shutting down."); UpdateControls(); }
    }
    void Interrupt(bool ExitWait) {
        if (!Service || InterruptBusy) return;
        InterruptBusy = true; UpdateControls(); QPointer<DebugerPage> Page(this); auto Client = Service;
        if (!StartBackgroundWork([Page, Client, ExitWait] {
            KernelDebugResult Result;
            try { Result = Client->Interrupt(ExitWait); }
            catch (...) { Result.Error = "Interrupt failed."; }
            if (!qApp) return;
            QMetaObject::invokeMethod(qApp, [Page, Result = std::move(Result), ExitWait] {
                if (!Page) return; Page->InterruptBusy = false;
                if (!Result.Ok) { Page->Log(Result.Error); Page->SetStatus(Result.Error); }
                else Page->Log(ExitWait ? "Cancel wait requested; target execution state must still be checked." : "Pause requested.");
                Page->UpdateControls();
            }, Qt::QueuedConnection);
        })) { InterruptBusy = false; UpdateControls(); }
    }
    QString StatusText() const {
        if (Snapshot["state"] == "disconnected")
            return Snapshot["reason"].toString().isEmpty()
                ? QString("Disconnected. Select a profile and connect.") : Snapshot["reason"].toString();
        const auto Context = Snapshot["context"].toObject();
        return QString("%1 | %2 | CPU %3 | IP %4 | Stop %5 / Context %6 | %7")
            .arg(Snapshot["backend"].toString(), Snapshot["state"].toString(), JsonText(Context, "cpu"),
                 Context["ip"].toString(), Snapshot["stopGeneration"].toString(), Snapshot["contextRevision"].toString(),
                 Snapshot["reason"].toString());
    }
    void ClearMemorySnapshot() {
        MemoryBytes.clear(); MemoryAddress.clear(); MemorySession.clear(); MemoryGeneration.clear();
        MemoryContextRevision.clear(); MemoryContext = {};
        if (MemoryLocation) MemoryLocation->clear();
        if (Memory.Model) Clear(Memory);
        if (MemoryState) MemoryState->setText("Read memory again for the current debug context.");
    }
    bool ApplySnapshot(const QJsonObject &Value, bool AcceptNewSession) {
        if (Value.isEmpty()) return false;
        const auto IncomingSession = Value["sessionId"].toString();
        if (!Session.isEmpty() && !IncomingSession.isEmpty() && IncomingSession != Session && !AcceptNewSession) return false;
        if (IncomingSession == Session && !Session.isEmpty()) {
            const auto OldGeneration = Generation(Snapshot["stopGeneration"]), NewGeneration = Generation(Value["stopGeneration"]);
            if (NewGeneration < OldGeneration || (NewGeneration == OldGeneration &&
                Generation(Value["contextRevision"]) < Generation(Snapshot["contextRevision"]))) return false;
        }
        if (IncomingSession != Session) {
            Session = IncomingSession; UndoWrites.clear(); ClearMemorySnapshot(); ClearAnalysis();
        } else if (Generation(Value["contextRevision"]) > Generation(Snapshot["contextRevision"]) ||
                   Generation(Value["stopGeneration"]) > Generation(Snapshot["stopGeneration"]) ||
                   ContextIdentity(Value) != ContextIdentity(Snapshot)) {
            const auto FreshMemory = Value["memory"].toObject();
            quint64 FreshAddress = 0;
            if (!Address(FreshMemory["address"].toString(), FreshAddress) || !FreshMemory["bytes"].isString()) ClearMemorySnapshot();
            ClearAnalysis();
        }
        const bool Same = Snapshot == Value; Snapshot = Value;
        if (Value["state"] != "disconnected" && Value["state"] != "error") {
            const int ActiveBackend = Backend->findData(Value["backend"].toString());
            if (ActiveBackend >= 0) {
                const QSignalBlocker Blocker(Backend);
                Backend->setCurrentIndex(ActiveBackend);
                const bool IsDump = Value["backend"] == "dump";
                Target->setVisible(IsDump); Browse->setVisible(IsDump);
                if (IsDump && Value["target"].isString()) Target->setText(Value["target"].toString());
            }
        }
        setProperty("DebugerSessionId", Session); setProperty("DebugerStopGeneration", Value["stopGeneration"].toString());
        setProperty("DebugerContextRevision", Value["contextRevision"].toString());
        if (!Same) {
            RenderSnapshot();
            if (!Busy) SetStatus(StatusText());
        }
        UpdateControls();
        return true;
    }
    void RenderSnapshot() {
        Rendering = true;
        const auto SelectedCode = SelectedAddress(Code);
        for (auto *Table : {&Code, &Registers, &Frames, &RawStack, &Modules, &Cpus, &Breakpoints, &Processes, &Threads}) Clear(*Table);
        int CurrentRow = -1, SelectedRow = -1;
        for (const auto &Entry : Snapshot["instructions"].toArray()) {
            const auto Record = Entry.toObject(); const auto Value = Record["address"].toString();
            const auto Annotation = Annotations[AnnotationKey(Value)].toObject();
            const bool IsCurrent = Record["current"].toBool();
            const bool IsBp = Record["breakpoint"].toBool();
            const auto State = QString(IsCurrent ? "> " : "") + (IsBp ? "BP" : "");
            Append(Code, {State, Value, Record["bytes"].toString(), Record["text"].toString(),
                Annotation["label"].toString(Record["symbol"].toString()), Annotation["comment"].toString()}, Record, Value);
            const int Row = Code.Model->rowCount() - 1;
            if (Value == SelectedCode) SelectedRow = Row;
            Code.Model->item(Row, 4)->setEditable(true); Code.Model->item(Row, 5)->setEditable(true);
            if (IsCurrent && IsBp) StyleCell(Code, Row, 0, "ip_bp", true);
            else if (IsCurrent) StyleCell(Code, Row, 0, "ip", true);
            else if (IsBp) StyleCell(Code, Row, 0, "bp", true);
            StyleCell(Code, Row, 1, "addr", IsCurrent);
            StyleCell(Code, Row, 2, "bytes");
            if (IsBranchOrCall(Record["text"].toString())) StyleCell(Code, Row, 3, "branch", true);
            else if (IsCurrent) StyleCell(Code, Row, 3, "ip", true);
            StyleCell(Code, Row, 4, "sym");
            StyleCell(Code, Row, 5, "comment");
            if (IsCurrent) { StyleRowHighlight(Code, Row, "ip"); CurrentRow = Row; }
            else if (IsBp) StyleRowHighlight(Code, Row, "bp");
        }
        if (SelectedRow >= 0) Code.View->setCurrentIndex(Code.Model->index(SelectedRow, 0));
        else if (CurrentRow >= 0) Code.View->setCurrentIndex(Code.Model->index(CurrentRow, 0));
        else if (Code.Model->rowCount()) Code.View->setCurrentIndex(Code.Model->index(0, 0));
        for (const auto &Entry : Capability("registers") ? Snapshot["registers"].toArray() : QJsonArray{}) {
            const auto Record = Entry.toObject(); const bool Changed = Record["changed"].toBool();
            Append(Registers, {Changed ? "*" : "",
                Record["name"].toString(), Record["value"].toString()}, Record);
            const int Row = Registers.Model->rowCount() - 1;
            StyleCell(Registers, Row, 1, "reg", Changed);
            if (Changed) {
                StyleCell(Registers, Row, 0, "changed", true);
                StyleCell(Registers, Row, 2, "changed", true);
                StyleRowHighlight(Registers, Row, "changed");
            } else {
                StyleCell(Registers, Row, 2, "addr");
            }
        }
        for (const auto &Entry : Capability("stack") ? Snapshot["frames"].toArray() : QJsonArray{}) {
            const auto Record = Entry.toObject(); Append(Frames, {JsonText(Record, "index"), Record["instruction"].toString(),
                Record["stack"].toString(), Record["return"].toString(), Record["symbol"].toString(),
                Record["source"].toString() + (Record["line"].toInt() ? ":" + QString::number(Record["line"].toInt()) : "")}, Record, Record["instruction"].toString());
            const int Row = Frames.Model->rowCount() - 1;
            StyleCell(Frames, Row, 0, "muted");
            StyleCell(Frames, Row, 1, "addr");
            StyleCell(Frames, Row, 2, "muted");
            StyleCell(Frames, Row, 3, "addr");
            StyleCell(Frames, Row, 4, "sym");
            StyleCell(Frames, Row, 5, "comment");
        }
        for (const auto &Entry : Capability("registers") ? Snapshot["stack"].toArray() : QJsonArray{}) {
            const auto Record = Entry.toObject(); Append(RawStack, {Record["address"].toString(), Record["value"].toString(),
                Record["symbol"].toString()}, Record, Record["address"].toString());
            const int Row = RawStack.Model->rowCount() - 1;
            StyleCell(RawStack, Row, 0, "addr");
            StyleCell(RawStack, Row, 2, "sym");
        }
        for (const auto &Entry : Snapshot["modules"].toArray()) {
            const auto Record = Entry.toObject(); Append(Modules, {Record["base"].toString(), Record["size"].toString(),
                Record["name"].toString(), Record["identity"].toString()}, Record, Record["base"].toString());
            const int Row = Modules.Model->rowCount() - 1;
            StyleCell(Modules, Row, 0, "addr");
            StyleCell(Modules, Row, 1, "muted");
            StyleCell(Modules, Row, 2, "sym");
        }
        for (const auto &Entry : Snapshot["cpus"].toArray()) {
            const auto Record = Entry.toObject(); const bool Cur = Record["current"].toBool();
            Append(Cpus, {JsonText(Record, "id"), Cur ? "> current" : "",
                Record["process"].toString(), Record["thread"].toString()}, Record);
            if (Cur) { StyleCell(Cpus, Cpus.Model->rowCount() - 1, 1, "ok", true); StyleRowHighlight(Cpus, Cpus.Model->rowCount() - 1, "current"); }
        }
        for (const auto &Entry : Snapshot["processes"].toArray()) {
            const auto Record = Entry.toObject(); const bool Cur = Record["current"].toBool();
            Append(Processes, {Cur ? "> current" : "", JsonText(Record, "pid"),
                Record["name"].toString(), Record["address"].toString(), Record["kernelAddress"].toString()}, Record, Record["address"].toString());
            const int Row = Processes.Model->rowCount() - 1;
            StyleCell(Processes, Row, 3, "addr"); StyleCell(Processes, Row, 4, "muted");
            if (Cur) { StyleCell(Processes, Row, 0, "ok", true); StyleRowHighlight(Processes, Row, "current"); }
        }
        for (const auto &Entry : Snapshot["threads"].toArray()) {
            const auto Record = Entry.toObject(); const bool Cur = Record["current"].toBool();
            Append(Threads, {Cur ? "> current" : "", JsonText(Record, "tid"),
                JsonText(Record, "pid"), Record["address"].toString(), Record["kernelAddress"].toString(), Record["process"].toString()}, Record, Record["address"].toString());
            const int Row = Threads.Model->rowCount() - 1;
            StyleCell(Threads, Row, 3, "addr"); StyleCell(Threads, Row, 4, "muted"); StyleCell(Threads, Row, 5, "muted");
            if (Cur) { StyleCell(Threads, Row, 0, "ok", true); StyleRowHighlight(Threads, Row, "current"); }
        }
        ProcessState->setText(Snapshot["processesError"].toString().isEmpty() ?
            "Windows process objects; double-click to select a target context." : Snapshot["processesError"].toString());
        ThreadState->setText(Snapshot["threadsError"].toString().isEmpty() ?
            "Windows thread objects; CPU engine IDs are listed separately." : Snapshot["threadsError"].toString());
        for (const auto &Entry : Snapshot["breakpoints"].toArray()) {
            const auto Record = Entry.toObject(); const bool Enabled = Record["enabled"].toBool();
            Append(Breakpoints, {JsonText(Record, "id"), Record["address"].toString(),
                BreakpointTitle(Record["type"].toString("software")),
                Record.contains("length") ? JsonText(Record, "length") : "1", JsonText(Record, "slot"),
                Record["status"].toString(Enabled ? "Enabled" : "Disabled"), JsonText(Record, "hits"),
                Record["oneShot"].toBool() ? "Yes" : "", Record["condition"].toString() + Record["error"].toString()}, Record, Record["address"].toString());
            const int Row = Breakpoints.Model->rowCount() - 1;
            StyleCell(Breakpoints, Row, 1, "addr");
            StyleCell(Breakpoints, Row, 2, Record["type"].toString("software") == "software" ? "bp" : "reg");
            StyleCell(Breakpoints, Row, 5, Enabled ? "ok" : "muted", Enabled);
            if (!Record["error"].toString().isEmpty()) StyleCell(Breakpoints, Row, 8, "err");
        }
        const auto SlotInfo = Snapshot["hardwareSlots"].toObject();
        HardwareSlots->setText(SlotInfo.isEmpty()
            ? "Hardware breakpoints: four physical slots per logical CPU; availability is verified by Ring0Core."
            : QString("Hardware slots: %1 available / %2 total on selected CPU. %3")
                .arg(SlotInfo["available"].toInt()).arg(SlotInfo["total"].toInt(4)).arg(SlotInfo["reason"].toString()));
        const auto MemoryData = Snapshot["memory"].toObject();
        if (!MemoryData.isEmpty()) RenderMemory(MemoryData);
        const auto SourceData = Snapshot["source"].toObject();
        Source->setPlainText(SourceData["path"].toString() + (SourceData.isEmpty() ? "" : ":" + JsonText(SourceData, "line") + "\n") +
                             SourceData["text"].toString());
        RenderedSnapshot = Snapshot; Rendering = false;
    }
    void RenderMemory(const QJsonObject &Data) {
        quint64 Base = 0; const auto Value = Data["address"].toString();
        if (!Address(Value, Base)) return;
        const auto Bytes = QByteArray::fromHex(Data["bytes"].toString().toLatin1());
        MemoryAddress = Value; MemoryLocation->setText(Value); MemoryBytes = Bytes.left(4096);
        MemorySession = Session; MemoryGeneration = Snapshot["stopGeneration"].toString();
        MemoryContextRevision = Snapshot["contextRevision"].toString(); MemoryContext = ContextIdentity(Snapshot); Clear(Memory);
        for (int Offset = 0; Offset < MemoryBytes.size(); Offset += 16) {
            const auto Part = MemoryBytes.mid(Offset, 16); QString Ascii;
            for (const unsigned char Byte : Part) Ascii += Byte >= 32 && Byte <= 126 ? QChar(Byte) : QChar('.');
            const auto At = Hex(Base + Offset);
            Append(Memory, {At, BytesText(Part), Ascii}, {{"offset", Offset}}, At);
            const int Row = Memory.Model->rowCount() - 1;
            Memory.Model->item(Row, 1)->setEditable(Capability("writeMemory"));
            StyleCell(Memory, Row, 0, "addr");
            StyleCell(Memory, Row, 2, "ascii");
        }
        MemoryState->setText(QString("%1 bytes read at %2%3").arg(MemoryBytes.size()).arg(Value,
            Capability("writeMemory") ? " | edits require Apply / verify" : " | read-only"));
    }
    void Capture() {
        QJsonObject Args{{"count", 64}};
        if (!CodeAddress.isEmpty()) Args["address"] = CodeAddress;
        if (!MemoryAddress.isEmpty()) Args["memoryAddress"] = MemoryAddress;
        Dispatch("capture", Args);
    }
    void Navigate(const QString &Value, bool AddHistory = true) {
        if (Busy || Value.trimmed().isEmpty() || !Capability("readMemory")) return;
        CodeAddress = Value.trimmed(); CodeLocation->setText(CodeAddress);
        if (AddHistory && (HistoryIndex < 0 || History.value(HistoryIndex) != CodeAddress)) {
            while (History.size() > HistoryIndex + 1) History.removeLast();
            History.append(CodeAddress); if (History.size() > 100) History.removeFirst(); HistoryIndex = History.size() - 1;
        }
        Capture();
    }
    void NavigateHistory(int Offset) {
        const auto Next = HistoryIndex + Offset;
        if (Next < 0 || Next >= History.size()) return; HistoryIndex = Next; Navigate(History[Next], false);
    }
    void GoToDialog() {
        if (Busy || !Capability("readMemory")) return;
        bool Ok = false; const auto Value = FluentInputDialog::getText(this, "Go to", "Address or symbol",
            QLineEdit::Normal, CodeLocation->text(), &Ok); if (Ok) Navigate(Value);
    }
    void ReadMemory(const QString &Value) {
        if (Value.trimmed().isEmpty()) return;
        const auto Expected = SnapshotTokens(Snapshot);
        Dispatch("readMemory", {{"address", Value.trimmed()}, {"size", MemoryPageSize}}, false,
            [this, Expected](const KernelDebugResult &Result) {
                if (Result.Ok && SnapshotTokens(Snapshot) == Expected) RenderMemory(Result.Data);
            });
    }
    void MoveMemory(bool Next) {
        quint64 Current = 0; if (!Address(MemoryAddress, Current)) return;
        if ((!Next && Current < MemoryPageSize) || (Next && Current > std::numeric_limits<quint64>::max() - MemoryPageSize)) return;
        ReadMemory(Hex(Next ? Current + MemoryPageSize : Current - MemoryPageSize));
    }
    void ApplyMemory() {
        if (MemoryBytes.isEmpty() || !Capability("writeMemory")) return;
        QByteArray Edited;
        const QRegularExpression Valid("^[0-9A-Fa-f ]+$");
        for (int Row = 0; Row < Memory.Model->rowCount(); ++Row) {
            const auto Text = Memory.Model->item(Row, 1)->text().trimmed();
            auto Compact = Text; Compact.remove(' ');
            const auto Count = std::min(16, int(MemoryBytes.size()) - Row * 16);
            if (!Valid.match(Text).hasMatch() || Compact.size() != Count * 2) { Log("Each memory row must contain exactly its original byte count in hexadecimal."); return; }
            Edited += QByteArray::fromHex(Compact.toLatin1());
        }
        if (Edited == MemoryBytes) { Log("Memory is unchanged."); return; }
        const MemoryUndo Transaction{MemorySession, MemoryAddress, MemoryBytes, Edited, MemoryContext};
        Dispatch("writeMemory", {{"address", MemoryAddress}, {"bytes", QString::fromLatin1(Edited.toHex())},
            {"expected", QString::fromLatin1(MemoryBytes.toHex())}, {"sessionId", MemorySession},
            {"stopGeneration", MemoryGeneration}, {"contextRevision", MemoryContextRevision}}, false, [this, Transaction](const KernelDebugResult &Result) {
                if (Session != Transaction.Session) return;
                if (Result.Ok || Result.Data.contains("before")) {
                    auto Saved = Transaction;
                    if (!Result.Data["address"].toString().isEmpty()) Saved.Address = Result.Data["address"].toString();
                    if (Result.Data.contains("before")) Saved.Before = QByteArray::fromHex(Result.Data["before"].toString().toLatin1());
                    if (!Result.Ok) Saved.After.clear(); // No guessed preimage after a partial/uncertain write.
                    UndoWrites.append(Saved); if (UndoWrites.size() > 32) UndoWrites.removeFirst();
                    if (Result.Ok && ContextIdentity(Snapshot) == Transaction.Context) {
                        RenderMemory({{"address", Saved.Address}, {"bytes", QString::fromLatin1(Transaction.After.toHex())}});
                        Log("Memory write verified. Undo is bound to this session and validates the expected bytes.");
                    } else {
                        Log("Write or verification failed. Original bytes retained; Undo re-reads the current bytes before recovery.");
                    }
                }
            });
    }
    void UndoMemory() {
        if (UndoWrites.isEmpty() || UndoWrites.back().Session != Session ||
            UndoWrites.back().Context != ContextIdentity(Snapshot)) return;
        const auto Transaction = UndoWrites.back();
        if (Transaction.After.size() != Transaction.Before.size()) {
            Dispatch("readMemory", {{"address", Transaction.Address}, {"size", Transaction.Before.size()}}, false,
                [this, Transaction](const KernelDebugResult &Result) {
                    if (!Result.Ok || Session != Transaction.Session || UndoWrites.isEmpty() ||
                        ContextIdentity(Snapshot) != Transaction.Context) return;
                    const auto Current = QByteArray::fromHex(Result.Data["bytes"].toString().toLatin1());
                    if (Current.size() != Transaction.Before.size()) { Log("Recovery requires all current bytes to be readable."); return; }
                    UndoWrites.back().After = Current; UndoMemory();
                });
            return;
        }
        Dispatch("writeMemory", {{"address", Transaction.Address}, {"bytes", QString::fromLatin1(Transaction.Before.toHex())},
            {"expected", QString::fromLatin1(Transaction.After.toHex())}, {"sessionId", Session},
            {"stopGeneration", Snapshot["stopGeneration"]}, {"contextRevision", Snapshot["contextRevision"]}}, false,
            [this, Transaction](const KernelDebugResult &Result) {
                if (Result.Ok && Session == Transaction.Session && ContextIdentity(Snapshot) == Transaction.Context) {
                    UndoWrites.removeLast(); RenderMemory({{"address", Transaction.Address}, {"bytes", QString::fromLatin1(Transaction.Before.toHex())}});
                    Log("Previous memory bytes restored and verified.");
                } else if (Result.Data.contains("before") && Session == Transaction.Session && !UndoWrites.isEmpty()) {
                    UndoWrites.back().After.clear();
                }
            });
    }
    void ToggleCodeBreakpoint() {
        const auto Value = SelectedAddress(Code); if (Value.isEmpty()) return;
        for (const auto &Entry : Snapshot["breakpoints"].toArray()) {
            const auto Record = Entry.toObject(); quint64 Left = 0, Right = 0;
            if (Record["type"].toString("software") == "software" &&
                Address(Record["address"].toString(), Left) && Address(Value, Right) && Left == Right) {
                Dispatch("removeBreakpoint", {{"id", Record["id"]}}); return;
            }
        }
        SetBreakpointAt(Value, "software", 1);
    }
    void SetBreakpointAt(const QString &Value, const QString &Type, int Length,
                         const QString &Condition = {}, bool OneShotValue = false) {
        if (!CanSetBreakpoint(Type)) return;
        if (Type == "software" || Type == "hardwareExecute") Length = 1;
        if (Value.trimmed().isEmpty()) { Log("Enter a breakpoint address."); return; }
        if (Length != 1 && Length != 2 && Length != 4 && Length != 8) {
            Log("Hardware breakpoint length must be 1, 2, 4 or 8 bytes."); return;
        }
        quint64 Numeric = 0;
        if (Type != "software" && Address(Value, Numeric) && Numeric % quint64(Length) != 0) {
            Log("Hardware data breakpoint address must be aligned to its length."); return;
        }
        Dispatch("setBreakpoint", {{"address", Value.trimmed()}, {"type", Type}, {"length", Length},
            {"condition", Condition}, {"oneShot", OneShotValue}});
    }
    void AddSelectedBreakpoint() {
        SetBreakpointAt(BreakpointAddress->text(), BreakpointType->currentData().toString(),
            BreakpointLength->currentData().toInt(), BreakpointCondition->text().trimmed(), OneShot->isChecked());
    }
    void ExecuteCommand() {
        if (Command->text().trimmed().isEmpty() || Busy) return;
        const auto Text = Command->text().trimmed(); Output->appendPlainText("> " + Text); Command->clear();
        Dispatch("execute", {{"text", Text}});
    }
    QString AnnotationKey(const QString &Value) const {
        quint64 At = 0; if (!Address(Value, At)) return {};
        for (const auto &Entry : Snapshot["modules"].toArray()) {
            const auto Record = Entry.toObject(); quint64 Base = 0, Size = 0;
            if (Record["identity"].toString().isEmpty() || !Address(Record["base"].toString(), Base) ||
                !Address(Record["size"].toString(), Size) || At < Base || At - Base >= Size) continue;
            return Record["identity"].toString() + ":" + QString::number(At - Base, 16);
        }
        return {};
    }
    QString WorkspacePath() const {
        const auto Override = property("DebugerWorkspacePath").toString();
        return Override.isEmpty() ? QDir(AegisRuntimeDirPath()).filePath("Data/Debuger/workspace.json") : Override;
    }
    void ScheduleSave() { if (SaveTimer) SaveTimer->start(); }
    void StoreProfile() {
        bool Ok = false;
        const auto Name = FluentInputDialog::getText(this, "Save connection profile", "Profile name", QLineEdit::Normal,
            Profiles->currentText(), &Ok).trimmed(); if (!Ok || Name.isEmpty()) return;
        const QJsonObject Record{{"name", Name}, {"backend", Backend->currentData().toString()},
            {"target", Backend->currentData() == "dump" ? Target->text() : QString()}, {"symbolPath", SymbolPath->text()}};
        int Index = Profiles->findText(Name);
        if (Index < 0) { Profiles->addItem(Name, Record); Index = Profiles->count() - 1; }
        else Profiles->setItemData(Index, Record);
        Profiles->setCurrentIndex(Index); SaveWorkspace();
    }
    void SelectProfile(int Index) {
        if (Index < 0 || Busy || Snapshot["state"].toString() == "running") return;
        const auto Record = Profiles->itemData(Index).toJsonObject();
        const auto Kind = Backend->findData(Record["backend"].toString());
        if (Kind < 0) { Target->clear(); Log("Unsupported saved target was not selected."); return; }
        Backend->setCurrentIndex(Kind);
        Target->setText(Record["backend"] == "dump" ? Record["target"].toString() : QString());
        SymbolPath->setText(Record["symbolPath"].toString());
    }
    void LoadWorkspace() {
        QFile File(WorkspacePath()); if (!File.open(QIODevice::ReadOnly) || File.size() > 4 * 1024 * 1024) return;
        const auto Root = QJsonDocument::fromJson(File.readAll()).object();
        Annotations = Root["annotations"].toObject();
        ArchivedProfiles = Root["archivedProfiles"].toArray();
        const QSignalBlocker Blocker(Profiles);
        int SelectedProfile = -1, OldIndex = 0;
        for (const auto &Entry : Root["profiles"].toArray()) {
            auto Record = Entry.toObject();
            const auto Kind = Record["backend"].toString();
            if (Kind != "dump" && Kind != "local" && Kind != "localVmm") {
                Record["archiveReason"] = "Remote and unsupported debugger targets were removed.";
                ArchivedProfiles.append(Record); ++OldIndex; continue;
            }
            if (Kind == "local" || Kind == "localVmm") { Record["backend"] = "local"; Record["target"] = QString(); }
            Record.remove("resumeOnDetach");
            if (!Record["name"].toString().isEmpty()) {
                if (OldIndex == Root["profileIndex"].toInt(-1)) SelectedProfile = Profiles->count();
                Profiles->addItem(Record["name"].toString(), Record);
            }
            ++OldIndex;
        }
        Profiles->setCurrentIndex(SelectedProfile);
        if (SelectedProfile < 0) Target->clear();
        SelectProfile(Profiles->currentIndex());
        const auto Layouts = Root["layouts"].toObject();
        for (auto *Split : {Outer, Upper, Lower})
            Split->restoreState(QByteArray::fromBase64(Layouts[Split->objectName()].toString().toLatin1()));
    }
    void SaveWorkspace() {
        if (!Profiles || !Outer) return;
        QJsonArray SavedProfiles; for (int Index = 0; Index < Profiles->count(); ++Index) SavedProfiles.append(Profiles->itemData(Index).toJsonObject());
        QJsonObject Layouts; for (auto *Split : {Outer, Upper, Lower}) Layouts[Split->objectName()] = QString::fromLatin1(Split->saveState().toBase64());
        const QJsonObject Root{{"version", 2}, {"profiles", SavedProfiles}, {"profileIndex", Profiles->currentIndex()},
                              {"archivedProfiles", ArchivedProfiles}, {"layouts", Layouts}, {"annotations", Annotations}};
        const QFileInfo Path(WorkspacePath());
        if (!QDir().mkpath(Path.absolutePath())) { Log("Cannot create the Debuger workspace directory."); return; }
        QSaveFile File(Path.absoluteFilePath());
        if (!File.open(QIODevice::WriteOnly)) { Log("Cannot save the Debuger workspace: " + File.errorString()); return; }
        const auto Bytes = QJsonDocument(Root).toJson(QJsonDocument::Indented);
        if (File.write(Bytes) != Bytes.size() || !File.commit()) Log("Cannot commit the Debuger workspace: " + File.errorString());
    }

    std::shared_ptr<IKernelDebugService> Service;
    QJsonObject Snapshot, RenderedSnapshot, Annotations;
    QJsonArray ArchivedProfiles;
    QString Session, CodeAddress, MemoryAddress, MemorySession, MemoryGeneration, MemoryContextRevision;
    QJsonObject MemoryContext;
    QStringList History; int HistoryIndex = -1;
    QVector<MemoryUndo> UndoWrites; QByteArray MemoryBytes;
    bool Busy = false, InterruptBusy = false, Rendering = false, AnalysisBusy = false;
    bool FunctionMore = false, StringMore = false, FunctionSelection = false;
    int FunctionOffset = 0, StringOffset = 0;
    QString AnalysisModuleId;
    quint64 RequestSerial = 0;
    Grid Code, Registers, Memory, Frames, RawStack, Breakpoints, Modules, Cpus, Processes, Threads,
         Functions, Strings, Xrefs;
    QSplitter *Outer = nullptr, *Upper = nullptr, *Lower = nullptr;
    DebugerTabs *Auxiliary = nullptr, *CodeTabs = nullptr, *Explorer = nullptr;
    QComboBox *Profiles = nullptr, *Backend = nullptr, *BreakpointType = nullptr, *BreakpointLength = nullptr;
    QLineEdit *Target = nullptr, *SymbolPath = nullptr, *CodeLocation = nullptr, *MemoryLocation = nullptr,
              *BreakpointAddress = nullptr, *BreakpointCondition = nullptr, *Command = nullptr,
              *FunctionFilter = nullptr, *StringFilter = nullptr;
    QCheckBox *OneShot = nullptr;
    QLabel *StatusLabel = nullptr, *StateBadge = nullptr, *MemoryState = nullptr, *ProcessState = nullptr,
           *ThreadState = nullptr, *AnalysisState = nullptr, *HardwareSlots = nullptr;
    QPlainTextEdit *Source = nullptr, *Output = nullptr, *Events = nullptr, *Pseudocode = nullptr;
    DebugerFlowGraph *GraphView = nullptr;
    QTimer *SaveTimer = nullptr, *Poll = nullptr;
    QPushButton *Connect = nullptr, *Disconnect = nullptr, *Browse = nullptr, *SaveProfile = nullptr,
                *Continue = nullptr, *Pause = nullptr, *StepInto = nullptr, *StepOver = nullptr, *StepOut = nullptr,
                *RunTo = nullptr, *ToggleBreakpoint = nullptr, *Refresh = nullptr, *CancelWait = nullptr,
                *Back = nullptr, *Forward = nullptr, *Read = nullptr, *Write = nullptr, *Undo = nullptr,
                *EditRegister = nullptr, *AddBreakpoint = nullptr, *EnableBreakpoint = nullptr,
                *DeleteBreakpoint = nullptr, *Execute = nullptr, *Decompile = nullptr, *Analyze = nullptr,
                *CancelAnalysis = nullptr, *FunctionSearch = nullptr, *StringSearch = nullptr, *FindXrefs = nullptr,
                *FunctionPrevious = nullptr, *FunctionNext = nullptr, *StringPrevious = nullptr, *StringNext = nullptr;
};
}

QWidget *CreateDebugerPage(std::shared_ptr<IKernelDebugService> Service, const QString &WorkspaceFile) {
#ifndef AEGIS_DEBUGGER_LEGACY_TEST
    if (!Service) return CreateMemoryWorkbenchPage({}, WorkspaceFile);
#endif
    return new DebugerPage(std::move(Service), WorkspaceFile);
}
#ifndef AEGIS_DEBUGGER_LEGACY_TEST
QWidget *CreateDebugerAnalysisPage() {
    return new DebugerPage(CreateKernelDebugService(), {});
}
#endif
}
