#include "NlQtBridge.h"
#include "NlDrawing.h"
#include "../RuntimeLanguage.h"
#include "../../../AppContext.h"
#include <QAbstractButton>
#include <QAbstractItemView>
#include <QAbstractItemDelegate>
#include <QApplication>
#include <QBoxLayout>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDynamicPropertyChangeEvent>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QFileSystemModel>
#include <QGridLayout>
#include <QGroupBox>
#include <QHeaderView>
#include <QIcon>
#include <QJsonArray>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QListWidget>
#include <QMenu>
#include <QMouseEvent>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QRadioButton>
#include <QStyleOptionViewItem>
#include <QScrollArea>
#include <QSlider>
#include <QSpinBox>
#include <QSplitter>
#include <QStackedLayout>
#include <QStackedWidget>
#include <QTabWidget>
#include <QTableView>
#include <QTextBrowser>
#include <QTextDocument>
#include <QTextEdit>
#include <QTimer>
#include <QTreeView>
#include <QWindow>
#include <QFluent/ComboBox.h>
#include <QFluent/IconWidget.h>
#include <QFluent/DateTime/DatePicker.h>
#include <QFluent/DateTime/TimePicker.h>
#include <QFluent/MultiViewComboBox.h>
#include <QFluent/SwitchButton.h>
#include <QFluent/TabBar.h>
#include <QFluent/Menu/RoundMenu.h>
#include <QFluent/Menu/MenuActionListWidget.h>
#include <QFluent/Dialog/MessageBoxBase.h>
#include "imgui.h"
#ifdef IMGUI_ENABLE_TEST_ENGINE
#include "imgui_internal.h"
#endif
#include <algorithm>
#include <cfloat>
#include <limits>

namespace AegisNT {
namespace {
namespace P = NlDrawing::Palette;
constexpr auto OwnerProperty = "NlPageControllerOwner";
constexpr auto KeySequenceDraftProperty = "NlKeySequenceDraft";

bool CommitKeySequenceDraft(const QPointer<QKeySequenceEdit> &Editor) {
    if (!Editor) return true;
    const auto Draft = Editor->property(KeySequenceDraftProperty);
    if (!Draft.isValid()) return true;
    const auto Input = Draft.toString().trimmed();
    const auto Sequence = QKeySequence::fromString(Input, QKeySequence::PortableText);
    bool Valid = Input.isEmpty() || (!Sequence.isEmpty() &&
                                   Sequence.count() <= Editor->maximumSequenceLength());
    for (int Index = 0; Index < Sequence.count(); ++Index)
        Valid = Valid && Sequence[Index].key() != Qt::Key_unknown && int(Sequence[Index].key()) != 0;
    if (!Valid) {
        NlQtBridge::Notify(Editor, TranslateText("HotKeys"),
                          TranslateText("Global hotkey must contain exactly one key combination."));
        return false;
    }
    // 在发出信号之前清除，以便另一个排队提交不能应用两次。
    Editor->setProperty(KeySequenceDraftProperty, QVariant());
    if (!Editor) return true;
    Editor->setKeySequence(Sequence);
    if (Editor) Editor->editingFinished();
    return true;
}

bool BeginCombo(const char *Id, const char *Preview) {
    return NlDrawing::BeginCombo(Id, Preview);
}
QString Plain(QString Text) {
    if (Qt::mightBeRichText(Text)) {
        QTextDocument Document;
        Document.setHtml(Text);
        return Document.toPlainText();
    }
    Text.replace("&&", "\x01"); Text.remove('&'); Text.replace('\x01', '&');
    return Text;
}
bool Toggle(const char *Id, const QString &Text, bool &Value, float Width) {
    return NlDrawing::ToggleSwitch(Id, Text.toUtf8(), Value, Width);
}

NlDrawing::Icon MenuGlyph(const QObject *Object, const QString &Label, bool Submenu = false) {
    using Icon = NlDrawing::Icon;
    QString Source = Object ? Object->property(Submenu ? "LanguageOriginal_title" : "LanguageOriginal_text").toString() : QString();
    if (Source.isEmpty()) Source = Label;
    Source = Source.toLower();
    const auto Has = [&](std::initializer_list<const char *> Tokens) {
        for (const char *Token : Tokens) if (Source.contains(QString::fromUtf8(Token))) return true;
        return false;
    };
    if (Has({"copy", "复制"})) return Icon::Copy;
    if (Has({"terminate", "end process", "stop", "终止", "结束", "停止"})) return Icon::Close;
    if (Has({"suspend", "pause", "挂起", "暂停"})) return Icon::Pause;
    if (Has({"resume", "run", "start", "恢复", "运行", "启动"})) return Icon::Play;
    if (Has({"protect", "ppl", "保护"})) return Icon::Shield;
    if (Has({"critical", "关键"})) return Icon::Warning;
    if (Has({"unhide", "show", "显示"})) return Icon::Eye;
    if (Has({"hide", "隐藏"})) return Icon::EyeOff;
    if (Has({"refresh", "reload", "刷新", "重新加载"})) return Icon::Refresh;
    if (Has({"delete", "remove", "recycle", "删除", "回收"})) return Icon::Trash;
    if (Has({"export", "dump", "导出", "转储"})) return Icon::Export;
    if (Has({"save", "保存"})) return Icon::Save;
    if (Has({"folder", "location", "browse", "路径", "位置", "浏览"})) return Icon::Folder;
    if (Has({"search", "find", "搜索", "查找"})) return Icon::Search;
    if (Has({"properties", "details", "inspect", "属性", "详情", "详细"})) return Icon::Info;
    if (Has({"efficiency", "priority", "效率", "优先级"})) return Icon::Sliders;
    if (Has({"state", "status", "状态"})) return Icon::Swap;
    return Icon::None;
}

bool IsDataArea(QWidget *W) {
    if (!W) return false;
    if (W->property("DebugerGraph").toBool()) return true;
    if (qobject_cast<QAbstractItemView *>(W) || qobject_cast<QTextEdit *>(W) ||
           qobject_cast<QPlainTextEdit *>(W) || qobject_cast<QStackedWidget *>(W) ||
           qobject_cast<QSplitter *>(W) || qobject_cast<QStackedLayout *>(W->layout())) return true;
    if (auto *Scroll = qobject_cast<QScrollArea *>(W)) return IsDataArea(Scroll->widget());
    const auto HasData = [&](auto &&Self, QLayout *Layout) -> bool {
        if (!Layout) return false;
        for (int I = 0; I < Layout->count(); ++I) {
            auto *Item = Layout->itemAt(I);
            if (auto *Child = Item->widget(); Child && !Child->isHidden() && IsDataArea(Child)) return true;
            if (Item->layout() && Self(Self, Item->layout())) return true;
        }
        return false;
    };
    return HasData(HasData, W->layout());
}
bool SectionHeader(const QString &Text, const char *Id, float Width,
                   bool Surface = true, int Count = -1) {
    const auto Key = ImGui::GetID(Id);
    auto *State = ImGui::GetStateStorage();
    bool Open = NlDrawing::SectionIsOpen(Key);
    const auto Start = ImGui::GetCursorScreenPos();
    if (ImGui::InvisibleButton(Id, {Width, NlDrawing::SectionHeaderHeight()}, ImGuiButtonFlags_EnableNav)) {
        Open = !Open; State->SetBool(Key, Open);
    }
    const bool Hovered = ImGui::IsItemHovered();
    if (Hovered) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    if (Surface)
        NlDrawing::SectionSurface(Start, Width, NlDrawing::SectionHeaderHeight(), 0.f, Hovered);
    NlDrawing::SectionCaption(Start, Width, NlDrawing::Icon::Layers,
                              Text.toUtf8(), Open, Hovered, Key, Count);
    return Open;
}

QByteArray DashboardText(QWidget *Widget, const char *Name) {
    const auto *Text = Widget->findChild<QLabel *>(QString::fromLatin1(Name));
    return Text ? Plain(Text->text()).toUtf8() : QByteArray();
}

void DrawPercentGauge(QWidget *Gauge, ImVec2 Start, float Size) {
    auto *Draw = ImGui::GetWindowDrawList();
    const bool Available = Gauge->property("NlGaugeAvailable").toBool();
    const int Percent = std::clamp(Gauge->property("NlGaugePercent").toInt(), 0, 100);
    const float Fraction = NlDrawing::Animate(ImGui::GetID(Gauge), Available ? Percent / 100.f : 0.f);
    const ImVec2 Center{Start.x + Size * .5f, Start.y + Size * .47f};
    const float Radius = Size * .41f;
    constexpr float Pi = 3.14159265f;
    Draw->PathArcTo(Center, Radius, .75f * Pi, 2.25f * Pi, 64);
    Draw->PathStroke(NlDrawing::Modulate(P::Line), 0, 4.f);
    if (Available && Fraction > .001f) {
        const ImU32 Color = Percent >= 85 ? P::Danger : P::Blue;
        Draw->PathArcTo(Center, Radius, .75f * Pi, (.75f + 1.5f * Fraction) * Pi, 64);
        Draw->PathStroke(NlDrawing::Modulate(Color), 0, 4.f);
    }
    const auto Value = Gauge->property("NlGaugeValue").toString().toUtf8();
    const float FontSize = std::clamp(Size * .23f, 18.f, 26.f);
    const auto Extent = ImGui::GetFont()->CalcTextSizeA(FontSize, FLT_MAX, 0.f, Value);
    Draw->AddText(ImGui::GetFont(), FontSize,
                  {Center.x - Extent.x * .5f, Center.y - Extent.y * .5f},
                  NlDrawing::Modulate(Available ? P::Text : P::Muted), Value);
    const auto Caption = Gauge->property("NlGaugeText").toString().toUtf8();
    const auto CaptionExtent = ImGui::GetFont()->CalcTextSizeA(12, FLT_MAX, Size, Caption);
    Draw->AddText(ImGui::GetFont(), 12,
                  {Start.x + std::max(0.f, (Size - CaptionExtent.x) * .5f), Start.y + Size - 17},
                  NlDrawing::Modulate(P::Muted), Caption, nullptr, Size);
}

QString FormatHistoryRate(double Rate) {
    if (Rate >= 1024 * 1024 * 1024.0) return QString::number(Rate / (1024 * 1024 * 1024.0), 'f', 1) + " GiB/s";
    if (Rate >= 1024 * 1024.0) return QString::number(Rate / (1024 * 1024.0), 'f', 1) + " MiB/s";
    if (Rate >= 1024) return QString::number(Rate / 1024, 'f', 1) + " KiB/s";
    return QString::number(Rate, 'f', 0) + " B/s";
}

void DrawGaugeHistory(QWidget *Gauge, ImVec2 Start, float Width, float Height) {
    const auto Values = Gauge->property("NlGaugeHistory").toList();
    const auto Secondary = Gauge->property("NlGaugeSecondaryHistory").toList();
    const auto Times = Gauge->property("NlGaugeHistoryTimes").toList();
    const bool Rate = Gauge->property("NlGaugeMode").toString() == "rate";
    const qint64 Now = Times.isEmpty() ? 0 : Times.last().toLongLong();
    const auto SampleAge = [&](const QVariantList &Series, int Index) {
        return Times.size() == Series.size() ? (Now - Times[Index].toLongLong()) / 60000.0
                                            : (Series.size() - 1 - Index) / 60.0;
    };
    double Ceiling = Rate ? 1.0 : 100.0;
    if (Rate) {
        const auto IncludeSeries = [&](const QVariantList &Series) {
            for (int I = 0; I < Series.size(); ++I) {
                const double Age = SampleAge(Series, I), Value = Series[I].toDouble();
                if (Age >= 0 && Age <= 1 && std::isfinite(Value) && Value >= 0)
                    Ceiling = std::max(Ceiling, Value);
            }
        };
        IncludeSeries(Values);
        IncludeSeries(Secondary);
    }
    auto *Draw = ImGui::GetWindowDrawList();
    const float Bottom = Start.y + Height;
    Draw->AddLine({Start.x, Start.y}, {Start.x + Width, Start.y}, NlDrawing::Modulate(P::Line, .45f));
    Draw->AddLine({Start.x, Bottom}, {Start.x + Width, Bottom}, NlDrawing::Modulate(P::Line));
    const auto DrawSeries = [&](const QVariantList &Series, ImU32 Color, bool Fill) {
        bool Connected = false;
        ImVec2 Previous{};
        for (int I = 0; I < Series.size(); ++I) {
            const double Value = Series[I].toDouble();
            if (!std::isfinite(Value) || Value < 0) { Connected = false; continue; }
            const double Age = SampleAge(Series, I);
            if (Age < 0 || Age > 1) { Connected = false; continue; }
            const ImVec2 Point{Start.x + float(1 - Age) * Width,
                               Bottom - float(std::clamp(Value / Ceiling, 0.0, 1.0)) * Height};
            if (Connected) {
                if (Fill) Draw->AddQuadFilled({Previous.x, Bottom}, Previous, Point, {Point.x, Bottom},
                                              NlDrawing::Modulate(Color, .11f));
                Draw->AddLine(Previous, Point, NlDrawing::Modulate(Color), 1.5f);
            } else Draw->AddCircleFilled(Point, 1.8f, NlDrawing::Modulate(Color), 8);
            Previous = Point;
            Connected = true;
        }
    };
    DrawSeries(Values, P::Blue, true);
    if (Rate) DrawSeries(Secondary, P::Muted, false);
    const QByteArray Scale = Rate ? ("0 – " + FormatHistoryRate(Ceiling)).toUtf8() : QByteArray("0 – 100%");
    NlDrawing::FittedText(Draw, {Start.x, Bottom + 6}, Width * .45f, P::Dim, "60 s");
    const float ScaleWidth = ImGui::CalcTextSize(Scale).x;
    NlDrawing::FittedText(Draw, {Start.x + std::max(Width * .46f, Width - ScaleWidth), Bottom + 6},
                         Width * .54f, P::Dim, Scale);
}
}

struct NlQtBridge::ViewCache {
    struct RowSpan {
        QPersistentModelIndex Parent;
        int First = 0, Count = 0, Depth = 0, End = 0;
    };
    struct RowPosition { QModelIndex Index; int Depth = 0; };
    struct Checkpoint { QPersistentModelIndex Index; int Position = 0, Depth = 0; };
    QPointer<QAbstractItemView> View;
    QPointer<QWidget> Viewport;
    QPointer<QAbstractItemModel> Model;
    QPointer<QHeaderView> Header;
    QPersistentModelIndex Root;
    QList<QMetaObject::Connection> Connections;
    QList<RowSpan> Rows;
    QList<Checkpoint> Checkpoints;
    bool Sparse = false;
    int CheckpointStep = 64, CursorPosition = -1, CursorDepth = 0;
    QPersistentModelIndex Cursor;
    QList<int> Columns, Alignments;
    QList<bool> Icons;
    QList<float> Widths;
    QList<QByteArray> Headers;
    int RowCount = 0;
    float TotalWidth = 0, FontSize = 0;
    const void *Font = nullptr;
    QString Language;
    bool RowsDirty = true, ColumnsDirty = true, WidthsDirty = true;
    quint64 Used = 0;
    QElapsedTimer Measured;

    void InvalidateRows() { RowsDirty = WidthsDirty = true; CursorPosition = -1; Measured.invalidate(); }
    void InvalidateColumns() { ColumnsDirty = WidthsDirty = true; Measured.invalidate(); }
    void Disconnect() {
        for (const auto &Connection : Connections) QObject::disconnect(Connection);
        Connections.clear();
    }
    ~ViewCache() { Disconnect(); }
    RowPosition NextRow(RowPosition From) const {
        const auto *Tree = qobject_cast<QTreeView *>(View.data());
        const auto *Table = qobject_cast<QTableView *>(View.data());
        const auto NextChild = [&](const QModelIndex &Parent, int First, int Depth) -> RowPosition {
            for (int R = First; R < Model->rowCount(Parent); ++R) {
                if ((Table && Table->isRowHidden(R)) || (Tree && Tree->isRowHidden(R, Parent))) continue;
                return {Model->index(R, 0, Parent), Depth};
            }
            return {};
        };
        if (Tree && From.Depth < 32 && Tree->isExpanded(From.Index)) {
            const auto Child = NextChild(From.Index, 0, From.Depth + 1);
            if (Child.Index.isValid()) return Child;
        }
        while (From.Index.isValid()) {
            const auto Parent = From.Index.parent();
            const auto Sibling = NextChild(Parent, From.Index.row() + 1, From.Depth);
            if (Sibling.Index.isValid()) return Sibling;
            if (Parent == Root) return {};
            From = {Parent, From.Depth - 1};
        }
        return {};
    }
    RowPosition RowAt(int Position) {
        if (!Model || Position < 0 || Position >= RowCount) return {};
        if (Sparse) {
            if (CursorPosition < 0 || CursorPosition > Position || Position - CursorPosition > CheckpointStep) {
                auto It = std::upper_bound(Checkpoints.cbegin(), Checkpoints.cend(), Position,
                    [](int Value, const Checkpoint &Point) { return Value < Point.Position; });
                if (It == Checkpoints.cbegin()) return {};
                --It;
                Cursor = It->Index; CursorDepth = It->Depth; CursorPosition = It->Position;
            }
            while (CursorPosition < Position && Cursor.isValid()) {
                const auto Next = NextRow({Cursor, CursorDepth});
                Cursor = Next.Index; CursorDepth = Next.Depth; ++CursorPosition;
            }
            return {Cursor, CursorDepth};
        }
        const auto It = std::upper_bound(Rows.cbegin(), Rows.cend(), Position,
            [](int Value, const RowSpan &Span) { return Value < Span.End; });
        if (It == Rows.cend()) return {};
        const int Offset = Position - (It->End - It->Count);
        return {Model->index(It->First + Offset, 0, It->Parent), It->Depth};
    }
};

void NlQtBridge::ForgetView(QAbstractItemView *View) {
    const auto Cache = ViewCaches.take(View);
    if (Cache) Cache->Disconnect();
    for (auto It = ViewSources.begin(); It != ViewSources.end();)
        if (It.value() == View) It = ViewSources.erase(It); else ++It;
}

std::shared_ptr<NlQtBridge::ViewCache> NlQtBridge::CacheForView(QAbstractItemView *View) {
    constexpr int MaxViews = 16;
    auto Cache = ViewCaches.value(View);
    if (!Cache) {
        if (ViewCaches.size() >= MaxViews) {
            auto Oldest = ViewCaches.begin();
            for (auto It = ViewCaches.begin(); It != ViewCaches.end(); ++It)
                if (It.value()->Used < Oldest.value()->Used) Oldest = It;
            ForgetView(Oldest.key());
        }
        Cache = std::make_shared<ViewCache>();
        Cache->View = View;
        ViewCaches.insert(View, Cache);
    }
    Cache->Used = ++ViewCacheClock;
    auto *Table = qobject_cast<QTableView *>(View);
    auto *Tree = qobject_cast<QTreeView *>(View);
    auto *Header = Table ? Table->horizontalHeader() : Tree ? Tree->header() : nullptr;
    if (Cache->Model != View->model() || Cache->Header != Header || Cache->Viewport != View->viewport()) {
        Cache->Disconnect();
        for (auto It = ViewSources.begin(); It != ViewSources.end();)
            if (It.value() == View) It = ViewSources.erase(It); else ++It;
        Cache->Model = View->model();
        Cache->Header = Header;
        Cache->Viewport = View->viewport();
        Cache->Rows.clear(); Cache->Columns.clear();
        Cache->RowsDirty = Cache->ColumnsDirty = Cache->WidthsDirty = true;
        Cache->Measured.invalidate();
        const std::weak_ptr<ViewCache> Weak = Cache;
        const auto RowsChanged = [Weak] {
            if (const auto State = Weak.lock()) State->InvalidateRows();
        };
        const auto ColumnsChanged = [Weak] {
            if (const auto State = Weak.lock()) { State->InvalidateColumns(); State->InvalidateRows(); }
        };
        const auto HeaderChanged = [Weak] {
            if (const auto State = Weak.lock()) State->InvalidateColumns();
        };
        auto &Connections = Cache->Connections;
        auto *Model = View->model();
        Connections.append(connect(Model, &QAbstractItemModel::modelReset, this, ColumnsChanged));
        Connections.append(connect(Model, &QAbstractItemModel::layoutChanged, this, RowsChanged));
        Connections.append(connect(Model, &QAbstractItemModel::rowsInserted, this, RowsChanged));
        Connections.append(connect(Model, &QAbstractItemModel::rowsRemoved, this, RowsChanged));
        Connections.append(connect(Model, &QAbstractItemModel::rowsMoved, this, RowsChanged));
        Connections.append(connect(Model, &QAbstractItemModel::columnsInserted, this, ColumnsChanged));
        Connections.append(connect(Model, &QAbstractItemModel::columnsRemoved, this, ColumnsChanged));
        Connections.append(connect(Model, &QAbstractItemModel::columnsMoved, this, ColumnsChanged));
        Connections.append(connect(Model, &QAbstractItemModel::dataChanged, this, [Weak] {
            if (const auto State = Weak.lock()) State->WidthsDirty = true;
        }));
        Connections.append(connect(Model, &QAbstractItemModel::headerDataChanged, this, HeaderChanged));
        Connections.append(connect(Model, &QObject::destroyed, this, [this, View] { ForgetView(View); }));
        Connections.append(connect(View, &QObject::destroyed, this, [this, View] {
            ForgetView(View); SelectionAnchors.remove(View);
        }));
        if (Tree) {
            Connections.append(connect(Tree, &QTreeView::expanded, this, RowsChanged));
            Connections.append(connect(Tree, &QTreeView::collapsed, this, RowsChanged));
        }
        if (Header) {
            Connections.append(connect(Header, &QHeaderView::sectionCountChanged, this, HeaderChanged));
            Connections.append(connect(Header, &QHeaderView::sectionMoved, this, HeaderChanged));
            Connections.append(connect(Header, &QHeaderView::sectionResized, this, HeaderChanged));
            Connections.append(connect(Header, &QHeaderView::geometriesChanged, this, HeaderChanged));
            Connections.append(connect(Header, &QObject::destroyed, this, [this, Header, HeaderChanged] {
                ViewSources.remove(Header); HeaderChanged();
            }));
            ViewSources.insert(Header, View);
        }
        ViewSources.insert(View, View);
        ViewSources.insert(View->viewport(), View);
        Connections.append(connect(View->viewport(), &QObject::destroyed, this,
            [this, Viewport = View->viewport()] { ViewSources.remove(Viewport); }));
        if (Table) {
            const auto Vertical = Table->verticalHeader();
            Connections.append(connect(Vertical, &QHeaderView::sectionResized, this, RowsChanged));
            Connections.append(connect(Vertical, &QHeaderView::geometriesChanged, this, RowsChanged));
        }
    }
    if (Cache->Root != View->rootIndex()) {
        Cache->Root = View->rootIndex();
        Cache->InvalidateRows(); Cache->InvalidateColumns();
    }
    return Cache;
}

NlQtBridge::NlQtBridge(QWindow *OwnerWindow, Factory FactoryFn,
                     std::function<void(const QString &)> NotifyFn)
    : QObject(OwnerWindow), Window(OwnerWindow), Create(std::move(FactoryFn)),
      Notice(std::move(NotifyFn)) {
    qApp->installEventFilter(this);
}
NlQtBridge::~NlQtBridge() {
    qApp->removeEventFilter(this);
    if (Host) Host->hide();
    Host.reset();
}
quint64 NlQtBridge::IconTexture(const QIcon &Icon, int Pixels) const {
    return ResolveIcon && !Icon.isNull() ? ResolveIcon(Icon, Pixels) : 0;
}
bool NlQtBridge::DrawWidgetIcon(QWidget *Widget, float X, float Y, float Width, float Height) const {
    if (!Widget) return false;
    auto Icon = Widget->property("NlIcon").value<QIcon>();
    if (Icon.isNull())
        if (auto *Glyph = qobject_cast<IconWidget *>(Widget)) Icon = Glyph->icon();
    if (Icon.isNull()) {
        if (auto *Label = qobject_cast<QLabel *>(Widget)) {
            const auto Pixmap = Label->pixmap();
            if (!Pixmap.isNull()) {
                // 每帧构造一个新的 QIcon 会破坏 GPU 缓存。
                if (Widget->property("NlPixmapKey").toLongLong() != Pixmap.cacheKey()) {
                    Widget->setProperty("NlPixmapIcon", QIcon(Pixmap));
                    Widget->setProperty("NlPixmapKey", Pixmap.cacheKey());
                }
                Icon = Widget->property("NlPixmapIcon").value<QIcon>();
            }
        }
    }
    const auto Texture = IconTexture(Icon, static_cast<int>(std::ceil(std::max(Width, Height) * (Window ? Window->devicePixelRatio() : 1.0))));
    if (!Texture) return false;
    ImGui::GetWindowDrawList()->AddImage(ImTextureID(Texture), {X, Y}, {X + Width, Y + Height},
                                       {0, 0}, {1, 1}, NlDrawing::Modulate(IM_COL32_WHITE));
    return true;
}
NlQtBridge *NlQtBridge::Owner(const QObject *Object) {
    for (; Object; Object = Object->parent())
        if (auto *Value = Object->property(OwnerProperty).value<QObject *>())
            return dynamic_cast<NlQtBridge *>(Value);
    return nullptr;
}
bool NlQtBridge::Notify(QWidget *Parent, const QString &Title, const QString &Text) {
    if (auto *Bridge = Owner(Parent)) {
        Bridge->Notice(TranslateText(Title) + ": " + TranslateText(Text));
        return true;
    }
    return false;
}
void NlQtBridge::Dispatch(QObject *Target, std::function<void()> Action) {
    const QPointer<QObject> Guard(Target);
    QTimer::singleShot(0, this, [Guard, Action = std::move(Action)] {
        if (Guard) Action();
    });
}
void NlQtBridge::Resize(QSize Size) {
    const auto Next = Size.expandedTo(QSize(360, 280));
    if (Next == PageSize) return;
    PageSize = Next;
    if (Host) Host->resize(PageSize);
    if (auto *Page = Pages.value(Current).data()) Page->setGeometry(QRect(QPoint(), PageSize));
}
void NlQtBridge::Activate(int Index) {
    if (Requested != Index) {
        MenuDismissRequested = true;
        MenuRequested = false;
    }
    Requested = Index;
    // 工厂调用可能会显示模式错误或启动异步工作。从不创造
    // ImGui 帧内的控制器（嵌套事件循环渲染帧）。
    QTimer::singleShot(0, this, [this, Index] {
        if (Requested != Index || Current == Index) return;
        if (auto *Old = Pages.value(Current).data()) Old->hide();
        Current = Index;
        if (Index < 0) return;
        if (!Host) {
            Host = std::make_unique<QWidget>();
            Host->setProperty(OwnerProperty, QVariant::fromValue<QObject *>(this));
            Host->setAttribute(Qt::WA_DontShowOnScreen);
            Host->setAttribute(Qt::WA_ShowWithoutActivating);
            Host->setWindowTitle("NEVERLOSE controllers");
            Host->resize(PageSize);
            Host->show();
        }
        auto *Page = Pages.value(Index).data();
        // 紧凑的设置视图可以更改配置，而这完整的
        // 控制器未激活。重新输入时重新创建它以避免过时的输入。
        if (Index == 15 && Page) {
            Pages.remove(Index);
            Page->deleteLater();
            Page = nullptr;
        }
        if (!Page && Create) {
            Page = Create(Index);
            if (Page) {
                Page->setParent(Host.get());
                Page->setProperty(OwnerProperty, QVariant::fromValue<QObject *>(this));
                Pages.insert(Index, Page);
                TranslateObjectTree(Page);
            }
        }
        if (Page) {
            Page->setGeometry(Host->rect());
            Page->ensurePolished();
            Page->show();
            if (Page->layout()) Page->layout()->activate();
        } else Notice(TranslateText("Could not open this page."));
    });
}
bool NlQtBridge::eventFilter(QObject *Object, QEvent *Event) {
    if (auto *View = ViewSources.value(Object)) {
        if (const auto Cache = ViewCaches.value(View)) {
            switch (Event->type()) {
            case QEvent::LayoutRequest:
            case QEvent::UpdateLater:
            case QEvent::Timer:
                if (qobject_cast<QTreeView *>(View)) Cache->InvalidateRows();
                if (Object == Cache->Header) Cache->InvalidateColumns();
                break;
            case QEvent::DynamicPropertyChange:
                if (static_cast<QDynamicPropertyChangeEvent *>(Event)->propertyName() == "LanguageMessageColumns")
                    Cache->InvalidateColumns();
                break;
            case QEvent::Show:
                Cache->InvalidateRows(); Cache->InvalidateColumns();
                break;
            case QEvent::StyleChange:
            case QEvent::FontChange:
            case QEvent::LanguageChange:
                Cache->InvalidateColumns();
                break;
            default: break;
            }
        }
    }
    if (Event->type() == QEvent::DynamicPropertyChange &&
        static_cast<QDynamicPropertyChangeEvent *>(Event)->propertyName() == "LanguageMessageColumns") {
        for (const auto &Cache : ViewCaches)
            if (Cache->Model == Object) Cache->InvalidateColumns();
    }
    auto *Widget = qobject_cast<QWidget *>(Object);
    if (!Widget || Owner(Widget) != this) return false;
    if (Event->type() == QEvent::Hide || Event->type() == QEvent::Show) {
        if (auto *Dialog = qobject_cast<QDialog *>(Widget))
            ClosingDialogs.removeAll(Dialog);
        if (auto *Popup = qobject_cast<QMenu *>(Widget))
            ClosingMenus.removeAll(Popup);
    }
    if (Event->type() == QEvent::Show || Event->type() == QEvent::Polish) {
        if (auto *Dialog = qobject_cast<QDialog *>(Widget)) {
            Dialog->setAttribute(Qt::WA_DontShowOnScreen);
            Dialog->setWindowModality(Qt::NonModal);
            Dialog->setModal(false);
            if (Event->type() == QEvent::Show && !Dialogs.contains(Dialog))
                Dialogs.append(Dialog);
        } else if (auto *Popup = qobject_cast<QMenu *>(Widget)) {
            Popup->setAttribute(Qt::WA_DontShowOnScreen);
            if (Event->type() == QEvent::Show && !qobject_cast<QMenu *>(Popup->parentWidget())) {
                Menu = Popup;
                MenuRequested = true;
            }
        }
    }
    return false;
}
bool NlQtBridge::Visible(QWidget *Widget) const {
    return Widget && !Widget->isHidden();
}
QString NlQtBridge::Label(QWidget *Widget, const QString &Fallback) const {
    if (!Widget->accessibleName().isEmpty()) return Plain(Widget->accessibleName());
    return Plain(Fallback);
}
bool NlQtBridge::HasModal() const {
    for (const auto &Dialog : Dialogs) if (Dialog && Dialog->isVisible()) return true;
    return false;
}
bool NlQtBridge::DismissTransientWindows() {
    // Dialog::reject() 和 Menu::close() 发出应用程序回调，这可以
    // 删除对话框或桥本身。迭代快照并重新检查
    // 所有者在回调后触及任何桥状态之前。
    const QPointer<NlQtBridge> Guard(this);
    ClosingDialogs.removeIf([](const QPointer<QDialog> &Dialog) {
        return !Dialog || !Dialog->isVisible();
    });
    ClosingMenus.removeIf([](const QPointer<QMenu> &Popup) {
        return !Popup || !Popup->isVisible();
    });
    MenuRequested = false;
    MenuDismissRequested = true;
    const auto Snapshot = Dialogs;
    for (auto It = Snapshot.crbegin(); It != Snapshot.crend(); ++It) {
        const QPointer<QDialog> Dialog = *It;
        if (!Dialog || !Dialog->isVisible() || ClosingDialogs.contains(Dialog))
            continue;
        // 拒绝前记录：动画对话框可能在以下时间仍然可见
        // 许多事件循环轮流，并且不得重新启动其淡出。
        ClosingDialogs.append(Dialog);
        Dialog->reject();
        if (!Guard) return false;
    }
    const QPointer<QMenu> Popup = Menu;
    if (Popup) {
        Menu.clear();
        if (Popup->isVisible() && !ClosingMenus.contains(Popup)) {
            ClosingMenus.append(Popup);
            Popup->close();
            if (!Guard) return false;
        }
    }
    // 检查当前列表而不是快照。拒绝回调可以
    // 显示第二个确认对话框，需要自己的后续通道。
    for (const auto &Dialog : Dialogs)
        if (Dialog && Dialog->isVisible()) return true;
    if (Menu && Menu->isVisible()) return true;
    for (const auto &Closing : ClosingMenus)
        if (Closing && Closing->isVisible()) return true;
    return false;
}
void NlQtBridge::Render() {
    auto *Page = Pages.value(Current).data();
    if (!Page || Requested != Current) { ImGui::TextDisabled("%s", TranslateText("Loading...").toUtf8().constData()); return; }
    const QRect Geometry(QPoint(), PageSize);
    if (Page->geometry() != Geometry) Page->setGeometry(Geometry);
    // 桥接的 QWidget 不在屏幕上，因此本机 QShortcut 调度不会
    // 接收工作区输入。触发相同的功能检查按钮。
    if (Page->property("DebugerWorkbench").toBool() && !Menu) {
        QWidget *ShortcutRoot=Page;
        for(auto it=Dialogs.crbegin();it!=Dialogs.crend();++it)if(*it&&(*it)->isVisible()){ShortcutRoot=it->data();break;}
        const auto &Io = ImGui::GetIO();
        const auto Pressed=[&](const QString &Shortcut){
            const QKeySequence Sequence(Shortcut);if(Sequence.count()!=1)return false;
            const auto Combination=Sequence[0];const auto Mods=Combination.keyboardModifiers();
            if(Io.KeyCtrl!=bool(Mods&Qt::ControlModifier)||Io.KeyAlt!=bool(Mods&Qt::AltModifier)||Io.KeyShift!=bool(Mods&Qt::ShiftModifier)||Io.KeySuper!=bool(Mods&Qt::MetaModifier))return false;
            const auto Key=Combination.key();const auto ImKey=Key>=Qt::Key_F1&&Key<=Qt::Key_F24?ImGuiKey(ImGuiKey_F1+Key-Qt::Key_F1):Key>=Qt::Key_A&&Key<=Qt::Key_Z?ImGuiKey(ImGuiKey_A+Key-Qt::Key_A):Key>=Qt::Key_0&&Key<=Qt::Key_9?ImGuiKey(ImGuiKey_0+Key-Qt::Key_0):ImGuiKey_None;
            if(Io.WantTextInput&&Key<Qt::Key_F1&&!(Mods&(Qt::ControlModifier|Qt::AltModifier)))return false;
            return ImKey!=ImGuiKey_None&&ImGui::IsKeyPressed(ImKey,false);
        };
        for(auto *Action:ShortcutRoot->actions())if(Action->isEnabled()&&Action->property("WorkbenchHotkey").toBool()&&Pressed(Action->shortcut().toString())){Dispatch(ShortcutRoot,[Action]{Action->trigger();});break;}
        for (auto *Button : ShortcutRoot->findChildren<QAbstractButton *>()) {
            if(Button->window()!=ShortcutRoot->window())continue;
            const auto Shortcut = Button->property("DebugerShortcut").toString();
            if (Shortcut.isEmpty() || !Button->isEnabled()) continue;
            const QKeySequence Sequence(Shortcut);
            if (Sequence.count() != 1) continue;
            const auto Combination = Sequence[0];
            const auto Mods = Combination.keyboardModifiers();
            if (Io.KeyCtrl != bool(Mods & Qt::ControlModifier) ||
                Io.KeyAlt != bool(Mods & Qt::AltModifier) ||
                Io.KeyShift != bool(Mods & Qt::ShiftModifier) ||
                Io.KeySuper != bool(Mods & Qt::MetaModifier)) continue;
            const auto Key = Combination.key();
            const auto ImKey = Key >= Qt::Key_F1 && Key <= Qt::Key_F24
                ? ImGuiKey(ImGuiKey_F1 + Key - Qt::Key_F1)
                : Key == Qt::Key_G ? ImGuiKey_G : ImGuiKey_None;
            if (ImKey != ImGuiKey_None && Pressed(Shortcut)) {
                Dispatch(Button, [Button] { Button->click(); });
                break;
            }
        }
    }
    ImGui::PushID(Current);
    RenderWidget(Page, ImGui::GetContentRegionAvail().x, ImGui::GetContentRegionAvail().y);
    ImGui::PopID();
}

void NlQtBridge::RenderLayout(QLayout *Layout, float Width, float Height) {
    if (!Layout) return;
    if (auto *Stack = qobject_cast<QStackedLayout *>(Layout)) {
        RenderWidget(Stack->currentWidget(), Width, Height); return;
    }
    auto *Box = qobject_cast<QBoxLayout *>(Layout);
    const bool Horizontal = Box && (Box->direction() == QBoxLayout::LeftToRight || Box->direction() == QBoxLayout::RightToLeft);
    auto *Grid = qobject_cast<QGridLayout *>(Layout);
    auto *Form = qobject_cast<QFormLayout *>(Layout);
    const int Cols = Grid ? Grid->columnCount() : Form ? 2 : 1;
    QList<QLayoutItem *> Items;
    for (int I = 0; I < Layout->count(); ++I) {
        auto *Item = Layout->itemAt(I);
        if (Item && (Item->layout() || Visible(Item->widget()))) Items.append(Item);
    }
    const float X = ImGui::GetCursorPosX();
    const float Y = ImGui::GetCursorPosY();
    const float AvailableHeight = Height > 0 ? Height : ImGui::GetContentRegionAvail().y;
    if (Horizontal) {
        const bool HasEditor = std::any_of(Items.cbegin(), Items.cend(), [](QLayoutItem *Item) {
            auto *W = Item->widget();
            return qobject_cast<QLineEdit *>(W) || qobject_cast<QComboBox *>(W) || qobject_cast<ComboBox *>(W);
        });
        const bool HasAction = std::any_of(Items.cbegin(), Items.cend(), [](QLayoutItem *Item) {
            auto *Button = qobject_cast<QAbstractButton *>(Item->widget());
            return Button && !Button->isCheckable();
        });
        const bool HasData = std::any_of(Items.cbegin(), Items.cend(), [](QLayoutItem *Item) { return IsDataArea(Item->widget()); });
        const auto ParentRole = Layout->parentWidget() ? Layout->parentWidget()->property("NlCardRole").toString() : QString();
        const bool InsideCard = !ParentRole.isEmpty();
        const bool Toolbar = !InsideCard && Width >= 360 && HasEditor && HasAction && !HasData;
        const float OuterWidth = Width, Inset = Toolbar ? 12.f : 0.f;
        const float OriginX = X + Inset, OriginY = Y + (Toolbar ? 10.f : 0.f);
        auto *Draw = ImGui::GetWindowDrawList();
        ImDrawListSplitter Layers;
        if (Toolbar) { Layers.Split(Draw, 2); Layers.SetCurrentChannel(Draw, 1); Width -= Inset * 2; }
        QList<float> Widths, Weights;
        float Total = 0, TotalWeight = 0;
        for (auto *Item : Items) {
            auto *W = Item->widget();
            float Desired = std::clamp(float(Item->sizeHint().width()), 80.f, 260.f);
            if (W && W->property("DbgDivider").toBool()) Desired = 7.f;
            else if (auto *B = qobject_cast<QAbstractButton *>(W)) {
                const bool Compact = B->property("DbgCompact").toBool();
                Desired = std::max(Compact ? 44.f : 76.f, ImGui::CalcTextSize(Plain(B->text().isEmpty() ? B->toolTip() : B->text()).toUtf8()).x + (B->isCheckable() ? 54 : Compact ? 20 : 28));
            }
            if (auto *S = qobject_cast<SwitchButton *>(W)) Desired = ImGui::CalcTextSize(Plain(S->text()).toUtf8()).x + 54;
            if (auto *C = qobject_cast<ComboBox *>(W)) {
                Desired = std::max(Desired, 120.f);
                for (int I = 0; I < C->count(); ++I) Desired = std::max(Desired, std::min(320.f, ImGui::CalcTextSize(C->itemText(I).toUtf8()).x + 44));
            }
            if (auto *C = qobject_cast<QComboBox *>(W)) {
                const bool Compact = C->property("DbgCompact").toBool();
                Desired = std::max(Desired, Compact ? 110.f : 120.f);
                for (int I = 0; I < C->count(); ++I) Desired = std::max(Desired, std::min(320.f, ImGui::CalcTextSize(C->itemText(I).toUtf8()).x + 44));
            }
            if (auto *L = qobject_cast<QLabel *>(W)) {
                const bool Badge = !L->property("NlStatusBadge").toString().isEmpty();
                Desired = Badge ? ImGui::CalcTextSize(Plain(L->text()).toUtf8()).x + 22.f
                    : std::clamp(ImGui::CalcTextSize(Plain(L->text()).toUtf8()).x + 6, 40.f, 260.f);
            }
            if (IsDataArea(W)) Desired = 180;
            if (W && !qobject_cast<QAbstractButton *>(W)) Desired = std::min(Desired, float(W->maximumWidth()));
            const int Index = [&] { for (int I = 0; I < Box->count(); ++I) if (Box->itemAt(I) == Item) return I; return 0; }();
            float Weight = float(Box->stretch(Index));
            if (W && W->property("DbgDivider").toBool()) Weight = 0.f;
            if (qobject_cast<QLineEdit *>(W) || qobject_cast<QSlider *>(W)) Weight = std::max(Weight, 1.f);
            if (IsDataArea(W) && W->maximumWidth() > 1000) Weight = std::max(Weight, 1.f);
            if (W && W->layout() && W->maximumWidth() >= Width &&
                (Items.size() == 1 || W->sizePolicy().horizontalPolicy() == QSizePolicy::Expanding))
                Weight = std::max(Weight, 1.f);
            Widths.append(std::min(Desired, Width)); Weights.append(Weight);
            Total += Widths.last(); TotalWeight += Weight;
        }
        Total += std::max(0, int(Items.size()) - 1) * 8;
        // 输入在工具栏换行之前吸收额外的空间和压力。
        // Qt sizeHint 是首选尺寸，绝不是第二个独立布局。
        if (Total > Width && TotalWeight > 0) {
            float Shrinkable = 0;
            for (int I = 0; I < Items.size(); ++I)
                if (Weights[I] > 0) Shrinkable += std::max(0.f, Widths[I] - 112.f);
            const float Needed = std::min(Total - Width, Shrinkable);
            if (Shrinkable > 0)
                for (int I = 0; I < Items.size(); ++I)
                    if (Weights[I] > 0) Widths[I] -= Needed * std::max(0.f, Widths[I] - 112.f) / Shrinkable;
            Total -= Needed;
        }
        if (Total < Width && TotalWeight > 0)
            for (int I = 0; I < Items.size(); ++I) Widths[I] += (Width - Total) * Weights[I] / TotalWeight;
        float ColumnX = OriginX, RowY = OriginY, Bottom = OriginY;
        for (int I = 0; I < Items.size(); ++I) {
            if (ColumnX > OriginX && ColumnX + Widths[I] > OriginX + Width + 1) { ColumnX = OriginX; RowY = Bottom + 8; }
            // 本机标签、开关和输入共享一个 30 像素基线。
            auto *ItemWidget = Items[I]->widget();
            const bool IsBadge = ItemWidget && !ItemWidget->property("NlStatusBadge").toString().isEmpty();
            if (IsBadge && I + 1 == Items.size() && ColumnX + Widths[I] < OriginX + Width)
                ColumnX = OriginX + Width - Widths[I];
            const float Offset = (qobject_cast<QLabel *>(ItemWidget) && !IsBadge) ? std::max(0.f, (ImGui::GetFrameHeight() - ImGui::GetFontSize()) * .5f) : 0.f;
            ImGui::SetCursorPos({ColumnX, RowY + Offset});
            ImGui::BeginGroup();
            if (ItemWidget) RenderWidget(ItemWidget, Widths[I], IsDataArea(ItemWidget) ? AvailableHeight : 0);
            else RenderLayout(Items[I]->layout(), Widths[I], Height > 0 ? AvailableHeight : 0);
            ImGui::EndGroup();
            Bottom = std::max(Bottom, RowY + Offset + ImGui::GetItemRectSize().y);
            ColumnX += Widths[I] + (InsideCard ? 5.f : 8.f);
        }
        if (Toolbar) {
            Bottom += 10;
            Layers.SetCurrentChannel(Draw, 0);
            const auto Window = ImGui::GetWindowPos();
            const auto Scroll = ImVec2{ImGui::GetScrollX(), ImGui::GetScrollY()};
            NlDrawing::Canvas C{{0,0},1};
            const ImVec2 Start{Window.x + X - Scroll.x, Window.y + Y - Scroll.y};
            C.FillRect(Start.x, Start.y, OuterWidth, Bottom - Y, P::Panel, 8);
            C.DrawBorder(Start.x, Start.y, OuterWidth, Bottom - Y, P::Line, 8);
            Layers.Merge(Draw);
        }
        ImGui::SetCursorPos({X, Bottom}); ImGui::Dummy({OuterWidth, Toolbar ? 8.f : 0.f});
        return;
    }
    if ((Grid || Form) && Cols > 1) {
        struct Cell { QLayoutItem *Item; int Row, Column, Span; };
        QList<Cell> Cells;
        for (int I = 0; I < Layout->count(); ++I) {
            auto *Item = Layout->itemAt(I);
            if (!Items.contains(Item)) continue;
            int Row = 0, Column = 0, RowSpan = 1, Span = 1;
            if (Grid) Grid->getItemPosition(I, &Row, &Column, &RowSpan, &Span);
            else { QFormLayout::ItemRole Role; Form->getItemPosition(I, &Row, &Role); Column = Role == QFormLayout::FieldRole ? 1 : 0; Span = Role == QFormLayout::SpanningRole ? 2 : 1; }
            Cells.append({Item, Row, Column, Span});
        }
        std::stable_sort(Cells.begin(), Cells.end(), [](const Cell &A, const Cell &B) { return A.Row == B.Row ? A.Column < B.Column : A.Row < B.Row; });
        const bool HasDashboard = std::any_of(Cells.cbegin(), Cells.cend(), [](const Cell &Cell) {
            return Cell.Item->widget() && Cell.Item->widget()->objectName() == "NlPerformanceCard";
        });
        const bool Stack = Width < (HasDashboard ? 760 : 500);
        const float CellWidth = (Width - 12 * (Cols - 1)) / Cols;
        int LastRow = -1; float RowY = Y, Bottom = Y;
        for (const auto &Cell : Cells) {
            if (LastRow >= 0 && (Stack || Cell.Row != LastRow)) RowY = Bottom + 6;
            const float ItemWidth = Stack ? Width : CellWidth * Cell.Span + 12 * (Cell.Span - 1);
            ImGui::SetCursorPos({X + (Stack ? 0 : Cell.Column * (CellWidth + 12)), RowY});
            ImGui::BeginGroup();
            if (auto *W = Cell.Item->widget()) RenderWidget(W, ItemWidth);
            else RenderLayout(Cell.Item->layout(), ItemWidth);
            ImGui::EndGroup();
            Bottom = std::max(Bottom, RowY + ImGui::GetItemRectSize().y); LastRow = Cell.Row;
        }
        ImGui::SetCursorPos({X, Bottom}); ImGui::Dummy({Width, 0});
        return;
    }
    int Position = 0;
    for (auto *Item : Items) {
        auto *W = Item->widget();
        float ItemWidth = Width;
        const float Remaining = std::max(120.f, AvailableHeight - (ImGui::GetCursorPosY() - Y) - (Items.size() - Position - 1) * 44.f);
        if (W) RenderWidget(W, ItemWidth, IsDataArea(W) ? Remaining : 0);
        else if (Item->layout()) { ImGui::BeginGroup(); RenderLayout(Item->layout(), ItemWidth, Remaining); ImGui::EndGroup(); }
        ++Position;
    }
}

void NlQtBridge::RenderSettings(QLayout *Layout, float Width) {
    struct Section { QString Title; QList<QWidget *> Rows; };
    QList<Section> Sections;
    for (int I = 0; I < Layout->count(); ++I) {
        auto *W = Layout->itemAt(I)->widget();
        if (!Visible(W)) continue;
        if (auto *Title = qobject_cast<QLabel *>(W)) Sections.append({Plain(Title->text()), {}});
        else if (!Sections.isEmpty()) Sections.last().Rows.append(W);
    }
    const bool Columns = Width >= NlDrawing::FormColumnBreakpoint;
    const float CardWidth = Columns ? (Width - NlDrawing::SectionGap) / 2 : Width;
    const ImVec2 Origin = ImGui::GetCursorScreenPos();
    float Bottom[2]{Origin.y, Origin.y};
    auto *State = ImGui::GetStateStorage();
    for (int I = 0; I < Sections.size(); ++I) {
        const int Column = Columns && Bottom[1] < Bottom[0] ? 1 : 0;
        const ImVec2 Start{Origin.x + Column * (CardWidth + NlDrawing::SectionGap), Bottom[Column]};
        ImGui::SetCursorScreenPos(Start);
        ImGui::PushID(I);
        const auto Key = ImGui::GetID("##section-height");
        auto *Draw = ImGui::GetWindowDrawList();
        ImDrawListSplitter Layers;
        Layers.Split(Draw, 2); Layers.SetCurrentChannel(Draw, 1);
        ImGui::SetCursorScreenPos({Start.x + 1, Start.y + 1});
        const float HeaderHeight = NlDrawing::SectionHeaderHeight();
        const bool Open = SectionHeader(Sections[I].Title, "##section-title-v2", CardWidth - 2, false, int(Sections[I].Rows.size()));
        const bool Hovered = ImGui::IsItemHovered();
        const float Fraction = NlDrawing::Animate(Key ^ 0x321u, Open ? 1.f : 0.f);
        float FullHeight = State->GetFloat(Key, 0.f);
        const float ClipHeight = FullHeight > 0 ? FullHeight * Fraction : 10000.f;
        if (Open) {
            ImGui::SetCursorScreenPos({Start.x + 14, Start.y + HeaderHeight + 10});
            ImGui::PushClipRect({Start.x + 1, Start.y + HeaderHeight},
                               {Start.x + CardWidth - 1, Start.y + HeaderHeight + 10 + ClipHeight}, true);
            ImGui::BeginGroup();
            for (auto *Row : Sections[I].Rows) RenderWidget(Row, CardWidth - 28);
            ImGui::EndGroup();
            FullHeight = ImGui::GetItemRectSize().y + 10;
            State->SetFloat(Key, FullHeight);
            ImGui::PopClipRect();
        }
        const float ShownHeight = HeaderHeight + (FullHeight + 10) * Fraction;
        Layers.SetCurrentChannel(Draw, 0);
        NlDrawing::SectionSurface(Start, CardWidth, ShownHeight, Fraction, Hovered);
        Layers.Merge(Draw);
        Bottom[Column] = Start.y + ShownHeight + NlDrawing::SectionGap;
        ImGui::PopID();
    }
    ImGui::SetCursorScreenPos({Origin.x, std::max(Bottom[0], Bottom[1])});
    ImGui::Dummy({Width, 1});
}

void NlQtBridge::RenderDashboard(QWidget *Widget, float Width) {
    auto *Gauge = Widget->findChild<QWidget *>("NlCircularGauge");
    auto *Toggle = Widget->findChild<QAbstractButton *>("NlDashboardToggle");
    if (!Gauge || !Toggle) { RenderLayout(Widget->layout(), Width); return; }
    const auto Start = ImGui::GetCursorScreenPos();
    const bool Expanded = Widget->property("NlDashboardExpanded").toBool();
    const bool Rate = Gauge->property("NlGaugeMode").toString() == "rate";
    const float CardHeight = Expanded ? 252.f : 64.f;
    const auto Title = DashboardText(Widget, "NlDashboardTitle");
    NlDrawing::Canvas C{{0, 0}, 1};
    C.FillRect(Start.x, Start.y, Width, CardHeight, P::Panel, NlDrawing::Preferences.CardRadius);
    C.DrawBorder(Start.x, Start.y, Width, CardHeight, NlDrawing::WithAlpha(P::Line, .75f), NlDrawing::Preferences.CardRadius);
    C.FillRect(Start.x + 14, Start.y + 15, 30, 30, P::Active, 7);
    if (!DrawWidgetIcon(Widget, Start.x + 20, Start.y + 21, 18, 18))
        C.DrawIconGlyph(Rate ? NlDrawing::Icon::World : NlDrawing::Icon::Info,
                        Start.x + 20, Start.y + 21, 18, P::Blue);
    NlDrawing::FittedText(C.DrawList, {Start.x + 56, Start.y + 13}, Width - 112, P::Text, Title);
    if (NlDrawing::Preferences.ShowDescriptions)
        NlDrawing::FittedText(C.DrawList, {Start.x + 56, Start.y + 34}, Width - 112,
                             P::Muted, DashboardText(Widget, "NlDashboardDescription"));
    ImGui::SetCursorScreenPos({Start.x + Width - 42, Start.y + 16});
    if (ImGui::InvisibleButton((QByteArray("##dashboard-toggle-") + Title).constData(), {28, 28}, ImGuiButtonFlags_EnableNav))
        Dispatch(Toggle, [Toggle] { Toggle->click(); });
    if (ImGui::IsItemHovered()) {
        C.FillRect(Start.x + Width - 42, Start.y + 16, 28, 28, P::FieldHover, 6);
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        ImGui::SetTooltip("%s", Plain(Toggle->text()).toUtf8().constData());
    }
    C.DrawChevron(Start.x + Width - 35, Start.y + 23, 14, P::Muted,
                   NlDrawing::Animate(ImGui::GetID("##dashboard-open"), Expanded ? 0.f : -.5f));
    if (Expanded) {
        C.DrawLine(Start.x + 14, Start.y + 62, Start.x + Width - 14, Start.y + 62,
                    NlDrawing::WithAlpha(P::Line, .7f));
        if (Rate) {
            const auto DrawRate = [&](float X, const char *Caption, const char *ValueProperty, ImU32 Color) {
                NlDrawing::FittedText(C.DrawList, {X, Start.y + 73}, (Width - 48) * .5f, P::Muted,
                                     TranslateText(Caption).toUtf8());
                const auto Value = Gauge->property(ValueProperty).toString().toUtf8();
                const float MaxWidth = (Width - 48) * .5f;
                float Size = 21;
                const auto Extent = ImGui::GetFont()->CalcTextSizeA(Size, FLT_MAX, 0, Value);
                if (Extent.x > MaxWidth) Size *= MaxWidth / Extent.x;
                C.DrawList->AddText(ImGui::GetFont(), Size, {X, Start.y + 93}, NlDrawing::Modulate(Color), Value);
            };
            DrawRate(Start.x + 20, "Download", "NlGaugeValue", P::Blue);
            DrawRate(Start.x + Width * .5f + 4, "Upload", "NlGaugeSecondaryValue", P::Text);
        } else {
            DrawPercentGauge(Gauge, {Start.x + 16, Start.y + 76}, 98);
        }
        const float DetailsX = Start.x + (Rate ? 20 : 130);
        const float DetailsY = Start.y + (Rate ? 126 : 88);
        const char *Details[]{"NlDashboardPrimary", "NlDashboardSecondary", "NlDashboardTertiary"};
        for (int I = 0; I < 3; ++I)
            NlDrawing::FittedText(C.DrawList, {DetailsX, DetailsY + I * (Rate ? 18.f : 23.f)},
                                 Start.x + Width - 20 - DetailsX, I == 0 ? P::Text : P::Muted,
                                 DashboardText(Widget, Details[I]));
        DrawGaugeHistory(Gauge, {Start.x + 20, Start.y + 188}, Width - 40, 32);
    } else {
        // 当详细主体折叠时，当前值仍然可用。
        const auto Summary = DashboardText(Widget, "NlDashboardSummary");
        NlDrawing::FittedText(C.DrawList, {Start.x + Width * .43f, Start.y + 13}, Width * .57f - 55,
                             P::LightBlue, Summary);
    }
    ImGui::SetCursorScreenPos(Start);
    ImGui::Dummy({Width, CardHeight});
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) {
        const auto Description = DashboardText(Widget, "NlDashboardDescription");
        const auto Primary = DashboardText(Widget, "NlDashboardPrimary");
        const auto Secondary = DashboardText(Widget, "NlDashboardSecondary");
        const auto Tertiary = DashboardText(Widget, "NlDashboardTertiary");
        ImGui::SetTooltip("%s\n%s\n%s\n%s", Description.constData(), Primary.constData(), Secondary.constData(), Tertiary.constData());
    }
}

void NlQtBridge::RenderWidget(QWidget *Widget, float Width, float Height) {
    if (!Visible(Widget)) return;
    // 桥接对话框已具有自定义 ImGui 标头。
    if (Widget->objectName() == "TitleBar" && qobject_cast<QDialog *>(Widget->window())) return;
    Width = std::max(40.f, Width);
    if (!Observed.contains(Widget)) {
        Observed.insert(Widget);
        connect(Widget, &QObject::destroyed, this, [this](QObject *Object) {
            TextBuffers.remove(Object); Observed.remove(Object); SelectionAnchors.remove(Object);
        });
    }
    ImGui::PushID(Widget);
    ImGui::BeginGroup();
    ImGui::BeginDisabled(!Widget->isEnabled());
    ImGui::PushItemWidth(Width);
    const auto Id = Widget->objectName().isEmpty() ? QByteArray("##value") : QByteArray("##") + Widget->objectName().toUtf8();
    if (Widget->property("DebugerGraph").toBool()) {
        const auto Nodes = Widget->property("DebugerGraphNodes").toJsonArray();
        const auto Edges = Widget->property("DebugerGraphEdges").toJsonArray();
        const float ViewHeight = std::max(140.f, Height > 0.f ? Height : 320.f);
        ImGui::BeginChild(Id.constData(), {Width, ViewHeight}, 0, ImGuiWindowFlags_HorizontalScrollbar);
        const auto Origin = ImGui::GetCursorScreenPos();
        auto *Draw = ImGui::GetWindowDrawList();
        const auto TextId = [](const QJsonValue &Value) {
            return Value.isString() ? Value.toString() : QString::number(Value.toInteger());
        };
        const auto FindNode = [&](const QJsonValue &Value) {
            const auto IdValue = TextId(Value);
            for (const auto &Entry : Nodes) {
                const auto Node = Entry.toObject();
                if (TextId(Node["id"]) == IdValue) return Node;
            }
            return QJsonObject{};
        };
        if (Nodes.isEmpty()) ImGui::TextWrapped("%s", "Select an instruction and choose Flow graph. Missing or unresolved edges remain explicit.");
        for (int EdgeIndex = 0; EdgeIndex < std::min(Edges.size(), qsizetype(1024)); ++EdgeIndex) {
            const auto Edge = Edges[EdgeIndex].toObject();
            const auto From = FindNode(Edge["from"]), To = FindNode(Edge["to"]);
            if (From.isEmpty() || To.isEmpty()) continue;
            const ImVec2 Start{Origin.x + From["x"].toInt() + 208.f, Origin.y + From["y"].toInt() + 154.f};
            const ImVec2 End{Origin.x + To["x"].toInt() + 208.f, Origin.y + To["y"].toInt()};
            const float Lane = std::max(Start.y + 12.f, (Start.y + End.y) * .5f);
            const ImVec2 Points[] = {Start, {Start.x, Lane}, {End.x, Lane}, End};
            Draw->AddPolyline(Points, 4, IM_COL32(112, 148, 195, 255), 0, 1.5f);
            Draw->AddLine(End, {End.x - 4, End.y - 7}, IM_COL32(112, 148, 195, 255), 1.5f);
            Draw->AddLine(End, {End.x + 4, End.y - 7}, IM_COL32(112, 148, 195, 255), 1.5f);
        }
        for (int NodeIndex = 0; NodeIndex < std::min(Nodes.size(), qsizetype(256)); ++NodeIndex) {
            const auto Node = Nodes[NodeIndex].toObject();
            const ImVec2 Start{Origin.x + Node["x"].toInt(), Origin.y + Node["y"].toInt()};
            const ImVec2 End{Start.x + 416, Start.y + 154};
            Draw->AddRectFilled(Start, End, IM_COL32(34, 41, 54, 255), 5);
            Draw->AddRect(Start, End, IM_COL32(107, 197, 255, 255), 5);
            const auto Address = Node["address"].toString().toUtf8();
            Draw->AddText({Start.x + 10, Start.y + 7}, IM_COL32(107, 197, 255, 255), Address.constData());
            const auto Text = Node["text"].toString().left(600).toUtf8();
            const ImVec4 Clip{Start.x + 10, Start.y + 28, End.x - 10, End.y - 7};
            Draw->AddText(ImGui::GetFont(), ImGui::GetFontSize(), {Start.x + 10, Start.y + 28},
                IM_COL32(230, 235, 244, 255), Text.constData(), nullptr, 396.f, &Clip);
            ImGui::SetCursorScreenPos(Start); ImGui::PushID(NodeIndex);
            ImGui::InvisibleButton("##block", {416, 154});
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s", Address.constData());
                if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                    const QPointF Position(Node["x"].toInt() + 100, Node["y"].toInt() + 50);
                    Dispatch(Widget, [Widget, Position] {
                        QMouseEvent Event(QEvent::MouseButtonDblClick, Position, Position,
                            Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
                        QApplication::sendEvent(Widget, &Event);
                    });
                }
            }
            ImGui::PopID();
        }
        if (!Nodes.isEmpty()) {
            ImGui::SetCursorScreenPos(Origin);
            ImGui::Dummy({880, float(36 + ((Nodes.size() + 1) / 2) * 190)});
        }
        ImGui::EndChild();
    } else if (Widget->objectName() == "NlInformationHero") {
        const auto Start = ImGui::GetCursorScreenPos();
        const bool Wide = Width >= 640;
        NlDrawing::Canvas C{{0,0},1};
        C.FillRect(Start.x, Start.y, Width, Wide ? 142.f : 266.f, P::CardHeader, 7);
        C.DrawBorder(Start.x, Start.y, Width, Wide ? 142.f : 266.f, P::Line, 7);
        C.FillRect(Start.x + 20, Start.y + 24, 44, 44, P::Active, 12);
        const auto AvatarText = Widget->property("NlAvatarText").toString().toUtf8();
        const auto AvatarSize = ImGui::GetFont()->CalcTextSizeA(20, FLT_MAX, 0, AvatarText);
        C.DrawList->AddText(ImGui::GetFont(), 20, {Start.x + 42 - AvatarSize.x * .5f, Start.y + 46 - AvatarSize.y * .5f},
                            NlDrawing::Modulate(P::LightBlue), AvatarText);
        const float TextWidth = Wide ? Width - 324 : Width - 100;
        auto *Layout = Widget->layout();
        auto *TextLayout = Layout->itemAt(1)->layout();
        for (int I = 0; I < TextLayout->count(); ++I) {
            if (auto *Text = qobject_cast<QLabel *>(TextLayout->itemAt(I)->widget()))
                NlDrawing::FittedText(C.DrawList, {Start.x + 80, Start.y + 25 + I * 26.f},
                    TextWidth, I == 0 ? P::Text : P::Muted, Plain(Text->text()).toUtf8());
        }
        ImGui::SetCursorScreenPos(Wide ? ImVec2{Start.x + Width - 212, Start.y + 10} : ImVec2{Start.x + 20, Start.y + 124});
        ImGui::BeginGroup();
        RenderLayout(Layout->itemAt(2)->layout(), Wide ? 192 : Width - 40);
        ImGui::EndGroup();
        ImGui::SetCursorScreenPos(Start); ImGui::Dummy({Width, Wide ? 142.f : 266.f});
    } else if (Widget->objectName() == "NlOverviewArtwork") {
        const auto Start = ImGui::GetCursorScreenPos();
        NlDrawing::Canvas C{{0,0},1};
        const float Size = std::min(144.f, Width);
        bool Painted = DrawWidgetIcon(Widget, Start.x + (Width - Size) * .5f, Start.y, Size, Size);
        if (!Painted) for (auto *Child : Widget->findChildren<QWidget *>())
            if (DrawWidgetIcon(Child, Start.x + (Width - Size) * .5f, Start.y, Size, Size)) { Painted = true; break; }
        if (!Painted) C.DrawIconGlyph(NlDrawing::Icon::Shield, Start.x + (Width - 42) * .5f, Start.y + 27, 42, P::Blue);
        ImGui::Dummy({Width, Size});
    } else if (Widget->objectName() == "NlPerformanceCard") {
        RenderDashboard(Widget, Width);
    } else if (Widget->objectName() == "NlCircularGauge") {
        const float Size = std::min(118.f, Width);
        const auto Start = ImGui::GetCursorScreenPos();
        if (Widget->property("NlGaugeMode").toString() == "rate") {
            NlDrawing::FittedText(ImGui::GetWindowDrawList(), Start, Width, P::Blue,
                                 (QString::fromUtf8("↓ ") + Widget->property("NlGaugeValue").toString()).toUtf8());
            NlDrawing::FittedText(ImGui::GetWindowDrawList(), {Start.x, Start.y + 22}, Width, P::Text,
                                 (QString::fromUtf8("↑ ") + Widget->property("NlGaugeSecondaryValue").toString()).toUtf8());
            DrawGaugeHistory(Widget, {Start.x, Start.y + 52}, Width, 34);
        } else {
            DrawPercentGauge(Widget, Start, Size);
        }
        ImGui::Dummy({Width, Size + 10});
    } else if (Widget->objectName() == "NlInformationItem") {
        const auto Start = ImGui::GetCursorScreenPos();
        const auto Texts = Widget->findChildren<QLabel *>();
        NlDrawing::Canvas C{{0,0},1};
        C.FillRect(Start.x, Start.y, Width, 82, P::Panel, NlDrawing::Preferences.CardRadius);
        C.DrawBorder(Start.x, Start.y, Width, 82, P::Line, NlDrawing::Preferences.CardRadius);
        C.FillRect(Start.x + 12, Start.y + 16, 30, 30, P::Active, 5);
        if (!DrawWidgetIcon(Widget, Start.x + 18, Start.y + 22, 18, 18))
            C.DrawIconGlyph(NlDrawing::Icon::Info, Start.x + 19, Start.y + 23, 16, P::Blue);
        const auto Text = [&](const char *Name) {
            for (auto *Label : Texts) if (Label->objectName() == Name) return Plain(Label->text()).toUtf8();
            return QByteArray();
        };
        NlDrawing::FittedText(C.DrawList, {Start.x + 54, Start.y + 13}, Width * .48f - 54, P::Text, Text("NlTitle"));
        NlDrawing::FittedText(C.DrawList, {Start.x + Width * .49f, Start.y + 13}, Width * .51f - 12, P::LightBlue, Text("NlValue"));
        NlDrawing::FittedText(C.DrawList, {Start.x + 54, Start.y + 45}, Width - 66, P::Muted, Text("NlDescription"));
        ImGui::Dummy({Width, 82});
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("%s\n%s", Text("NlValue").constData(), Text("NlDescription").constData());
    } else if (auto *Tabs = qobject_cast<TabBar *>(Widget)) {
        const auto Start = ImGui::GetCursorScreenPos();
        auto *State = ImGui::GetStateStorage();
        const auto IndicatorKey = ImGui::GetID("##bridge-tab-indicator");
        ImVec2 SelectedPos{}; float SelectedWidth = 0;
        float TabX = 0, TabY = 0;
        NlDrawing::Canvas C{{0,0},1};
        for (int I = 0; I < Tabs->count(); ++I) {
            auto *Tab = Tabs->tabItem(I);
            if (!Tab || Tab->isHidden()) continue;
            const auto Text = (Plain(Tabs->tabText(I)) + "###" + QString::number(I)).toUtf8();
            const float TabWidth = std::min(Width, std::max(76.f, ImGui::CalcTextSize(Text, nullptr, true).x + 28));
            if (TabX > 0 && TabX + TabWidth > Width) { TabX = 0; TabY += 38; }
            ImGui::SetCursorScreenPos({Start.x + TabX, Start.y + TabY});
            ImGui::BeginDisabled(!Tab->isEnabled());
            if (ImGui::InvisibleButton(Text, {TabWidth, 34}, ImGuiButtonFlags_EnableNav))
                Dispatch(Tab, [Tab] { Tab->click(); });
            const bool Active = Tabs->currentIndex() == I;
            const bool Hovered = ImGui::IsItemHovered();
            const float Highlight = NlDrawing::Animate(ImGui::GetItemID() ^ 0x3432u, Active ? 1.f : Hovered ? .55f : 0.f);
            C.FillRect(Start.x + TabX, Start.y + TabY, TabWidth, 34, NlDrawing::WithAlpha(P::Active, Highlight), 5);
            if (Hovered) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            NlDrawing::FittedText(C.DrawList, {Start.x + TabX + 14, Start.y + TabY + (34 - ImGui::GetFontSize()) * .5f},
                                 TabWidth - 28, Active ? P::LightBlue : Hovered ? P::Text : P::Muted, Text);
            if (Active) {
                SelectedPos = ImGui::GetItemRectMin(); SelectedWidth = TabWidth;
            }
            ImGui::EndDisabled();
            TabX += TabWidth + 4;
        }
        if (SelectedWidth > 0) {
            const auto WindowPos = ImGui::GetWindowPos();
            const float X = NlDrawing::AnimateIn(State, IndicatorKey, SelectedPos.x - WindowPos.x) + WindowPos.x;
            const float W = NlDrawing::AnimateIn(State, IndicatorKey ^ 0x44u, SelectedWidth);
            const float Y = NlDrawing::AnimateIn(State, IndicatorKey ^ 0x45u, SelectedPos.y - WindowPos.y) + WindowPos.y;
            ImGui::GetWindowDrawList()->AddRectFilled({X + 10, Y + 32}, {X + W - 10, Y + 34}, NlDrawing::Modulate(P::Blue), 1);
        }
        ImGui::SetCursorScreenPos(Start);
        ImGui::Dummy({Width, TabY + 38});
    } else if (auto *Tabs = qobject_cast<QTabWidget *>(Widget)) {
        if (Tabs->property("NlCompactTabs").toBool()) {
            const auto Start = ImGui::GetCursorScreenPos();
            const float TotalHeight = Height > 0 ? std::max(110.f, Height) : std::max(140.f, ImGui::GetContentRegionAvail().y);
            constexpr float TabBarH = 30.f;
            NlDrawing::Canvas C{{0, 0}, 1};
            C.FillRect(Start.x, Start.y, Width, TotalHeight, P::TableBody, 7);
            C.FillRect(Start.x + 1, Start.y + 1, Width - 2, TabBarH, P::CardHeader, 6);
            C.DrawLine(Start.x + 1, Start.y + TabBarH, Start.x + Width - 1, Start.y + TabBarH, P::Line);
            float X = 6.f;
            for (int I = 0; I < Tabs->count(); ++I) {
                if (!Tabs->isTabVisible(I)) continue;
                const auto Text = Plain(Tabs->tabText(I)).toUtf8();
                const float TabWidth = std::min(Width - 12.f, std::max(56.f, ImGui::CalcTextSize(Text).x + 20.f));
                if (X + TabWidth > Width - 4.f) break;
                ImGui::SetCursorScreenPos({Start.x + X, Start.y + 2.f});
                ImGui::PushID(I);
                ImGui::BeginDisabled(!Tabs->isTabEnabled(I));
                const bool Active = Tabs->currentIndex() == I;
                if (ImGui::InvisibleButton("##dbg-tab", {TabWidth, TabBarH - 3.f}, ImGuiButtonFlags_EnableNav))
                    Dispatch(Tabs, [Tabs, I] { Tabs->setCurrentIndex(I); });
                const bool Hovered = ImGui::IsItemHovered();
                if (Hovered) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                if (Active || Hovered)
                    C.FillRect(Start.x + X, Start.y + 3.f, TabWidth, TabBarH - 6.f,
                               Active ? P::Active : NlDrawing::WithAlpha(P::FieldHover, .6f), 4);
                NlDrawing::FittedText(C.DrawList, {Start.x + X + 10.f, Start.y + (TabBarH - ImGui::GetFontSize()) * .5f},
                                      TabWidth - 20.f, Active ? P::LightBlue : Hovered ? P::Text : P::Muted, Text);
                if (Active)
                    C.DrawList->AddRectFilled({Start.x + X + 6.f, Start.y + TabBarH - 2.f},
                                              {Start.x + X + TabWidth - 6.f, Start.y + TabBarH},
                                              NlDrawing::Modulate(P::Blue), 1);
                ImGui::EndDisabled();
                ImGui::PopID();
                X += TabWidth + 3.f;
            }
            ImGui::SetCursorScreenPos({Start.x + 1.f, Start.y + TabBarH + 1.f});
            if (ImGui::BeginChild("##dbg-tab-body", {std::max(1.f, Width - 2.f), std::max(1.f, TotalHeight - TabBarH - 2.f)},
                                  ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground)) {
                RenderWidget(Tabs->currentWidget(), Width - 2.f, std::max(40.f, TotalHeight - TabBarH - 2.f));
            }
            ImGui::EndChild();
            C.DrawBorder(Start.x, Start.y, Width, TotalHeight, P::Line, 7);
            ImGui::SetCursorScreenPos(Start);
            ImGui::Dummy({Width, TotalHeight});
        } else {
        const auto Start = ImGui::GetCursorScreenPos();
        float X = 0, Y = 0;
        for (int I = 0; I < Tabs->count(); ++I) {
            if (!Tabs->isTabVisible(I)) continue;
            const auto Text = Plain(Tabs->tabText(I)).toUtf8();
            const float TabWidth = std::min(Width, std::max(80.f, ImGui::CalcTextSize(Text).x + 28));
            if (X > 0 && X + TabWidth > Width) { X = 0; Y += 40; }
            ImGui::SetCursorScreenPos({Start.x + X, Start.y + Y});
            ImGui::PushID(I);
            ImGui::BeginDisabled(!Tabs->isTabEnabled(I));
            if (NlDrawing::TabButton("##tab", Text, Tabs->currentIndex() == I, {TabWidth, 34}))
                Dispatch(Tabs, [Tabs, I] { Tabs->setCurrentIndex(I); });
            ImGui::EndDisabled();
            ImGui::PopID();
            X += TabWidth + 4;
        }
        ImGui::SetCursorScreenPos(Start);
        ImGui::Dummy({Width, Y + 44});
        RenderWidget(Tabs->currentWidget(), Width, Height > 0 ? std::max(100.f, Height - Y - 44) : 0);
        }
    } else if (auto *Box = qobject_cast<ComboBox *>(Widget)) {
        if (BeginCombo(Id, Box->currentText().toUtf8())) {
            for (int I = 0; I < Box->count(); ++I) {
                const bool Enabled = !Box->model() || Box->model()->flags(Box->model()->index(I, 0)).testFlag(Qt::ItemIsEnabled);
                ImGui::BeginDisabled(!Enabled);
                if (NlDrawing::ComboItem(Box->itemText(I).toUtf8(), I == Box->currentIndex()))
                    Dispatch(Box, [Box, I] { Box->setCurrentIndex(I); });
                ImGui::EndDisabled();
            }
            NlDrawing::EndCombo();
        }
    } else if (auto *Box = qobject_cast<MultiViewComboBox *>(Widget)) {
        if (BeginCombo(Id, Box->selectedTexts().join(", ").toUtf8())) {
            for (int I = 0; I < Box->count(); ++I) {
                bool Selected = Box->isItemSelected(I);
                if (NlDrawing::Checkbox(Box->itemText(I).toUtf8(), &Selected)) Dispatch(Box, [Box, I, Selected] { Box->setItemSelected(I, Selected); });
            }
            NlDrawing::EndCombo();
        }
    } else if (auto *Box = qobject_cast<QComboBox *>(Widget)) {
        if (Box->isEditable()) RenderWidget(Box->lineEdit(), Width);
        if (BeginCombo(Id, Box->currentText().toUtf8())) {
            for (int I = 0; I < Box->count(); ++I) {
                ImGui::BeginDisabled(!Box->model()->flags(Box->model()->index(I, Box->modelColumn())).testFlag(Qt::ItemIsEnabled));
                if (NlDrawing::ComboItem(Box->itemText(I).toUtf8(), I == Box->currentIndex())) Dispatch(Box, [Box, I] {
                    Box->setCurrentIndex(I); Box->activated(I); Box->textActivated(Box->itemText(I));
                });
                ImGui::EndDisabled();
            }
            NlDrawing::EndCombo();
        }
    } else if (auto *Date = qobject_cast<DatePickerBase *>(Widget)) {
        auto &Buffer = TextBuffers[Widget];
        const auto Source = Date->date().toString(Qt::ISODate).toUtf8();
        // 跨焦点/输入转换保持该字段的草稿。全球
        // IsAnyItemActive() 可能会变为 false
        // 并且绝不能用于将拾取器草稿替换为其旧值。
        if (Buffer.isEmpty() ||
            (!Date->property("NlPickerEditing").toBool() &&
             Source != Date->property("NlPickerSource").toByteArray())) {
            Buffer = Source; Buffer.resize(32, '\0');
            Date->setProperty("NlPickerSource", Source);
        }
        const bool Enter = ImGui::InputTextWithHint(Id, "yyyy-mm-dd", Buffer.data(), Buffer.size(), ImGuiInputTextFlags_EnterReturnsTrue);
        Date->setProperty("NlPickerEditing", ImGui::IsItemActive());
        const bool Commit = Enter || ImGui::IsItemDeactivatedAfterEdit();
        NlDrawing::DecorateInput();
        if (Commit) {
            const auto Value = QDate::fromString(QString::fromUtf8(Buffer.constData()).trimmed(), Qt::ISODate);
            if (Value.isValid()) Dispatch(Date, [Date, Value] {
                if (Date->date() != Value) { Date->setDate(Value); Date->dateChanged(Value); }
            });
        }
    } else if (auto *Time = qobject_cast<TimePickerBase *>(Widget)) {
        auto &Buffer = TextBuffers[Widget];
        const auto Format = Time->isSecondVisible() ? "HH:mm:ss" : "HH:mm";
        const auto Source = Time->time().toString(Format).toUtf8();
        if (Buffer.isEmpty() ||
            (!Time->property("NlPickerEditing").toBool() &&
             Source != Time->property("NlPickerSource").toByteArray())) {
            Buffer = Source; Buffer.resize(32, '\0');
            Time->setProperty("NlPickerSource", Source);
        }
        const bool Enter = ImGui::InputTextWithHint(Id, Format, Buffer.data(), Buffer.size(), ImGuiInputTextFlags_EnterReturnsTrue);
        Time->setProperty("NlPickerEditing", ImGui::IsItemActive());
        const bool Commit = Enter || ImGui::IsItemDeactivatedAfterEdit();
        NlDrawing::DecorateInput();
        if (Commit) {
            const auto Value = QTime::fromString(QString::fromUtf8(Buffer.constData()).trimmed(), Format);
            if (Value.isValid()) Dispatch(Time, [Time, Value] {
                if (Time->time() != Value) { Time->setTime(Value); Time->timeChanged(Value); }
            });
        }
    } else if (auto *Switch = qobject_cast<SwitchButton *>(Widget)) {
        bool On = Switch->isChecked();
        if (Toggle(Id, Label(Widget, Switch->text()), On, Width)) Dispatch(Switch, [Switch, On] { Switch->setChecked(On); });
    } else if (auto *Button = qobject_cast<QAbstractButton *>(Widget)) {
        bool Hit = false;
        if (Button->isCheckable() && !qobject_cast<QRadioButton *>(Button)) {
            bool On = Button->isChecked();
            Hit = Toggle(Id, Label(Widget, Button->text()), On, Width);
        } else if (qobject_cast<QRadioButton *>(Button)) Hit = ImGui::RadioButton(Label(Widget, Button->text()).toUtf8(), Button->isChecked());
        else {
            const QString Caption = Label(Widget, Button->text().isEmpty() ? Button->toolTip() : Button->text());
            const QColor Swatch(Caption);
            const bool HasSwatch = Caption.startsWith('#') && Swatch.isValid();
            const bool Compact = Button->property("DbgCompact").toBool();
            const auto Variant = Button->property("DbgVariant").toString();
            const float BtnW = std::min(Width, std::max(Compact ? 44.f : 76.f,
                ImGui::CalcTextSize(Caption.toUtf8()).x + (HasSwatch ? 52 : Compact ? 20 : 28)));
            const float BtnH = Compact ? 26.f : 30.f;
            if (Compact && !HasSwatch && (Variant == "danger" || Variant == "accent")) {
                const auto Pos = ImGui::GetCursorScreenPos();
                Hit = ImGui::InvisibleButton((Caption + "###action").toUtf8(), {BtnW, BtnH}, ImGuiButtonFlags_EnableNav);
                const bool Hovered = ImGui::IsItemHovered();
                const bool Active = ImGui::IsItemActive();
                if (Hovered) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                const bool IsDanger = Variant == "danger";
                const ImU32 BaseFill = IsDanger ? NlDrawing::Mix(P::Elevated, P::Danger, .20f) : P::BlueSoft;
                const ImU32 HoverFill = IsDanger ? NlDrawing::Mix(P::Elevated, P::Danger, .34f) : NlDrawing::WithAlpha(P::Blue, .28f);
                const ImU32 BorderCol = IsDanger ? NlDrawing::WithAlpha(P::Danger, .62f) : NlDrawing::WithAlpha(P::Blue, .55f);
                const ImU32 TextCol = IsDanger ? IM_COL32(255, 148, 148, 255) : P::LightBlue;
                NlDrawing::Canvas C{{0, 0}, 1};
                C.FillRect(Pos.x, Pos.y, BtnW, BtnH, Active ? HoverFill : Hovered ? HoverFill : BaseFill, 5);
                C.DrawBorder(Pos.x, Pos.y, BtnW, BtnH, BorderCol, 5);
                const auto Bytes = Caption.toUtf8();
                const float TextW = std::min(BtnW - 10.f, ImGui::CalcTextSize(Bytes).x);
                NlDrawing::FittedText(C.DrawList, {Pos.x + (BtnW - TextW) * .5f, Pos.y + (BtnH - ImGui::GetFontSize()) * .5f},
                                      BtnW - 10.f, TextCol, Bytes);
            } else {
                Hit = NlDrawing::Button((Caption + "###action").toUtf8(), {BtnW, BtnH},
                    Button->inherits("PrimaryPushButton") || Variant == "primary",
                    HasSwatch ? IM_COL32(Swatch.red(), Swatch.green(), Swatch.blue(), 255) : 0);
            }
        }
        if (Hit) Dispatch(Button, [ButtonGuard = QPointer<QAbstractButton>(Button)] {
            if (!ButtonGuard) return;
            // 应用可以在此框架中编辑的字段之前。冲洗其
            // 渲染后的最新草稿，在控制器读取之前。
            QList<QPointer<QKeySequenceEdit>> Editors;
            if (auto *Parent = ButtonGuard->parentWidget())
                for (auto *Editor : Parent->findChildren<QKeySequenceEdit *>(QString(), Qt::FindDirectChildrenOnly))
                    if (Editor->property(KeySequenceDraftProperty).isValid()) Editors.append(Editor);
            const bool DiscardDraft = ButtonGuard->property("NlKeySequenceClear").toBool();
            for (const auto &Editor : Editors) {
                if (!Editor) continue;
                if (DiscardDraft) Editor->setProperty(KeySequenceDraftProperty, QVariant());
                else if (!CommitKeySequenceDraft(Editor)) return;
            }
            if (ButtonGuard) ButtonGuard->click();
        });
    } else if (auto *Edit = qobject_cast<QLineEdit *>(Widget)) {
        auto &Buffer = TextBuffers[Widget];
        const auto Value = Edit->text().toUtf8();
        if (QByteArray(Buffer.constData()) != Value) { Buffer = Value; Buffer.resize(std::max(4096, int(Value.size() + 1024)), '\0'); }
        if (Buffer.size() < 4096) Buffer.resize(4096, '\0');
        ImGuiInputTextFlags Flags = ImGuiInputTextFlags_EnterReturnsTrue;
        if (Edit->isReadOnly()) Flags |= ImGuiInputTextFlags_ReadOnly;
        if (Edit->echoMode() != QLineEdit::Normal) Flags |= ImGuiInputTextFlags_Password;
        const bool Enter = ImGui::InputTextWithHint(Id, Edit->placeholderText().toUtf8(), Buffer.data(), Buffer.size(), Flags);
        NlDrawing::DecorateInput();
        if (ImGui::IsItemEdited()) {
            QString Text = QString::fromUtf8(Buffer.constData()).left(Edit->maxLength());
            int Pos = Text.size();
            if (!Edit->validator() || Edit->validator()->validate(Text, Pos) != QValidator::Invalid)
                Dispatch(Edit, [Edit, Text] { Edit->setText(Text); Edit->textEdited(Text); });
        }
        if (Enter || ImGui::IsItemDeactivatedAfterEdit()) Dispatch(Edit, [Edit, Enter] {
            if (Edit->hasAcceptableInput()) { if (Enter) Edit->returnPressed(); Edit->editingFinished(); }
        });
    } else if (auto *Spin = qobject_cast<QSpinBox *>(Widget)) {
        int Value = Spin->value();
        if (ImGui::InputInt(Id, &Value, Spin->singleStep())) Dispatch(Spin, [Spin, Value] { Spin->setValue(std::clamp(Value, Spin->minimum(), Spin->maximum())); });
        NlDrawing::DecorateInput();
    } else if (auto *Spin = qobject_cast<QDoubleSpinBox *>(Widget)) {
        double Value = Spin->value();
        if (ImGui::InputDouble(Id, &Value, Spin->singleStep(), 0, "%.3f")) Dispatch(Spin, [Spin, Value] { Spin->setValue(std::clamp(Value, Spin->minimum(), Spin->maximum())); });
        NlDrawing::DecorateInput();
    } else if (auto *Slider = qobject_cast<QSlider *>(Widget)) {
        int Value = Slider->value();
        if (NlDrawing::SliderInt(Id, &Value, Slider->minimum(), Slider->maximum(), Width, "%d")) Dispatch(Slider, [Slider, Value] { Slider->setValue(Value); Slider->sliderMoved(Value); });
    } else if (auto *Keys = qobject_cast<QKeySequenceEdit *>(Widget)) {
        auto &Buffer = TextBuffers[Widget];
        const auto Text = Keys->keySequence().toString(QKeySequence::PortableText).toUtf8();
        if (Buffer.isEmpty() || (!Keys->property(KeySequenceDraftProperty).isValid() &&
                                QByteArray(Buffer.constData()) != Text)) {
            Buffer = Text;
            Buffer.resize(std::max(512, int(Text.size() + 1)), '\0');
        }
        const bool Enter = ImGui::InputTextWithHint(Id, "Ctrl+Shift+F12", Buffer.data(), Buffer.size(), ImGuiInputTextFlags_EnterReturnsTrue);
        NlDrawing::DecorateInput();
        const bool Commit = Enter || ImGui::IsItemDeactivatedAfterEdit();
        if (ImGui::IsItemEdited() || Commit)
            Keys->setProperty(KeySequenceDraftProperty, QString::fromUtf8(Buffer.constData()));
        if (Commit) Dispatch(Keys, [Editor = QPointer<QKeySequenceEdit>(Keys)] { CommitKeySequenceDraft(Editor); });
    } else if (auto *Area = qobject_cast<QAbstractItemView *>(Widget)) {
        RenderView(Area, Width, Height);
    } else if (qobject_cast<QPlainTextEdit *>(Widget) || qobject_cast<QTextEdit *>(Widget)) {
        auto *PlainEdit = qobject_cast<QPlainTextEdit *>(Widget);
        auto *RichEdit = qobject_cast<QTextEdit *>(Widget);
        const auto Text = (PlainEdit ? PlainEdit->toPlainText() : RichEdit->toPlainText()).toUtf8();
        const bool ReadOnly = PlainEdit ? PlainEdit->isReadOnly() : RichEdit->isReadOnly();
        auto &Buffer = TextBuffers[Widget];
        if (QByteArray(Buffer.constData()) != Text) { Buffer = Text; Buffer.resize(Text.size() + 65536, '\0'); }
        if (Buffer.isEmpty()) Buffer.resize(65536, '\0');
        const float EditHeight = std::min(float(Widget->maximumHeight()), std::max(80.f, Height > 0 ? Height : 160.f));
        if (ImGui::InputTextMultiline(Id, Buffer.data(), Buffer.size(), {Width, EditHeight}, ReadOnly ? ImGuiInputTextFlags_ReadOnly : 0)) {
            const auto Value = QString::fromUtf8(Buffer.constData());
            Dispatch(Widget, [PlainEdit, RichEdit, Value] { if (PlainEdit) PlainEdit->setPlainText(Value); else RichEdit->setPlainText(Value); });
        }
        NlDrawing::DecorateInput();
    } else if (qobject_cast<IconWidget *>(Widget) || (!Widget->layout() && !Widget->property("NlIcon").value<QIcon>().isNull())) {
        const float IconSize = std::min(Width, float(std::clamp(std::min(Widget->width(), Widget->height()), 16, 40)));
        const auto Start = ImGui::GetCursorScreenPos();
        DrawWidgetIcon(Widget, Start.x, Start.y, IconSize, IconSize);
        ImGui::Dummy({IconSize, IconSize});
    } else if (auto *Text = qobject_cast<QLabel *>(Widget)) {
        const auto Badge = Text->property("NlStatusBadge").toString();
        if (!Badge.isEmpty()) {
            const auto Value = Plain(Text->text()).toUtf8();
            const float PillW = std::min(Width, ImGui::CalcTextSize(Value).x + 22.f);
            constexpr float PillH = 22.f;
            const auto Pos = ImGui::GetCursorScreenPos();
            ImU32 Fill = P::Elevated, Border = P::LineBright, Ink = P::Muted, Dot = P::Dim;
            if (Badge == "dump") { Fill = P::BlueSoft; Border = NlDrawing::WithAlpha(P::Blue, .55f); Ink = P::LightBlue; Dot = P::Blue; }
            else if (Badge == "stopped") { Fill = IM_COL32(34, 197, 94, 34); Border = IM_COL32(34, 197, 94, 110); Ink = IM_COL32(110, 231, 183, 255); Dot = IM_COL32(52, 211, 153, 255); }
            else if (Badge == "running") { Fill = IM_COL32(245, 158, 11, 38); Border = IM_COL32(245, 158, 11, 120); Ink = IM_COL32(252, 211, 77, 255); Dot = IM_COL32(251, 191, 36, 255); }
            else if (Badge == "error") { Fill = NlDrawing::WithAlpha(P::Danger, .22f); Border = NlDrawing::WithAlpha(P::Danger, .65f); Ink = IM_COL32(255, 148, 148, 255); Dot = P::Danger; }
            NlDrawing::Canvas C{{0, 0}, 1};
            C.FillRect(Pos.x, Pos.y + 2.f, PillW, PillH, Fill, 11);
            C.DrawBorder(Pos.x, Pos.y + 2.f, PillW, PillH, Border, 11);
            C.DrawList->AddCircleFilled({Pos.x + 9.f, Pos.y + 2.f + PillH * .5f}, 3.f, NlDrawing::Modulate(Dot));
            NlDrawing::FittedText(C.DrawList, {Pos.x + 16.f, Pos.y + 2.f + (PillH - ImGui::GetFontSize()) * .5f},
                                  PillW - 20.f, Ink, Value);
            ImGui::Dummy({PillW, 26.f});
        } else {
        const auto Pixmap = Text->pixmap();
        if (!Pixmap.isNull()) {
            const auto Size = Pixmap.deviceIndependentSize();
            const float ImageWidth = std::min(Width, float(Size.width()));
            const float ImageHeight = ImageWidth * float(Size.height() / std::max(1., Size.width()));
            const auto Start = ImGui::GetCursorScreenPos();
            DrawWidgetIcon(Widget, Start.x, Start.y, ImageWidth, ImageHeight);
            ImGui::Dummy({ImageWidth, ImageHeight});
        }
        const auto Value = Plain(Text->text()).toUtf8();
        if (!Value.isEmpty()) {
            const auto Role = Text->property("TextRole").toString();
            ImGui::PushStyleColor(ImGuiCol_Text, Role == "Muted" ? P::Muted : Role == "Accent" ? P::LightBlue : Role == "Title" ? P::LightBlue : P::Text);
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + Width);
            ImGui::TextUnformatted(Value); ImGui::PopTextWrapPos();
            ImGui::PopStyleColor();
        }
        }
    } else if (Widget->property("DbgDivider").toBool()) {
        const auto Pos = ImGui::GetCursorScreenPos();
        ImGui::GetWindowDrawList()->AddLine({Pos.x + 3.f, Pos.y + 3.f}, {Pos.x + 3.f, Pos.y + 23.f}, NlDrawing::Modulate(P::LineBright));
        ImGui::Dummy({7.f, 26.f});
    } else if (const auto CardRole = Widget->property("NlCardRole").toString(); !CardRole.isEmpty() && Widget->layout()) {
        const auto Start = ImGui::GetCursorScreenPos();
        auto *Draw = ImGui::GetWindowDrawList();
        if (CardRole == "pane") {
            const float PaneH = Height > 0 ? std::max(100.f, Height) : std::max(120.f, ImGui::GetContentRegionAvail().y);
            NlDrawing::Canvas C{{0, 0}, 1};
            C.FillRect(Start.x, Start.y, Width, PaneH, P::TableBody, 7);
            ImGui::SetCursorScreenPos({Start.x + 1.f, Start.y + 1.f});
            if (ImGui::BeginChild("##dbg-pane-inner", {std::max(1.f, Width - 2.f), std::max(1.f, PaneH - 2.f)},
                                  ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground)) {
                auto *Box = qobject_cast<QVBoxLayout *>(Widget->layout());
                if (Box) {
                    float CursorY = 0.f;
                    QList<QWidget *> Children;
                    for (int I = 0; I < Box->count(); ++I)
                        if (auto *Child = Box->itemAt(I)->widget(); Visible(Child)) Children.append(Child);
                    const bool HasFooter = Children.size() >= 3 && Children.last()->property("NlCardRole").toString() == "pane-footer";
                    const float FooterReserve = HasFooter ? 38.f : 0.f;
                    for (int I = 0; I < Children.size(); ++I) {
                        auto *Child = Children[I];
                        const auto ChildRole = Child->property("NlCardRole").toString();
                        const float Avail = std::max(40.f, (PaneH - 2.f) - CursorY - (I + 1 < Children.size() ? FooterReserve : 0.f));
                        RenderWidget(Child, Width - 2.f, ChildRole.isEmpty() ? Avail : 0.f);
                        CursorY = ImGui::GetCursorPosY();
                    }
                } else {
                    RenderLayout(Widget->layout(), Width - 2.f, PaneH - 2.f);
                }
            }
            ImGui::EndChild();
            C.DrawBorder(Start.x, Start.y, Width, PaneH, P::Line, 7);
            ImGui::SetCursorScreenPos(Start);
            ImGui::Dummy({Width, PaneH});
        } else if (CardRole == "pane-header" || CardRole == "pane-footer") {
            ImDrawListSplitter Layers;
            Layers.Split(Draw, 2); Layers.SetCurrentChannel(Draw, 1);
            ImGui::SetCursorScreenPos({Start.x + 8.f, Start.y + 4.f});
            ImGui::BeginGroup();
            RenderLayout(Widget->layout(), std::max(40.f, Width - 16.f));
            ImGui::EndGroup();
            const float BarH = std::max(30.f, ImGui::GetItemRectSize().y + 8.f);
            Layers.SetCurrentChannel(Draw, 0);
            NlDrawing::Canvas C{{0, 0}, 1};
            C.FillRect(Start.x, Start.y, Width, BarH, CardRole == "pane-header" ? P::CardHeader : P::Panel, 0);
            if (CardRole == "pane-header")
                C.DrawLine(Start.x, Start.y + BarH - 1.f, Start.x + Width, Start.y + BarH - 1.f, P::Line);
            else
                C.DrawLine(Start.x, Start.y, Start.x + Width, Start.y, P::Line);
            Layers.Merge(Draw);
            ImGui::SetCursorScreenPos(Start);
            ImGui::Dummy({Width, BarH});
        } else {
            ImDrawListSplitter Layers;
            Layers.Split(Draw, 2); Layers.SetCurrentChannel(Draw, 1);
            ImGui::SetCursorScreenPos({Start.x + 8.f, Start.y + 6.f});
            ImGui::BeginGroup();
            RenderLayout(Widget->layout(), std::max(40.f, Width - 16.f));
            ImGui::EndGroup();
            const float CardH = ImGui::GetItemRectSize().y + 12.f;
            Layers.SetCurrentChannel(Draw, 0);
            NlDrawing::Canvas C{{0, 0}, 1};
            C.FillRect(Start.x, Start.y, Width, CardH, P::Panel, 7);
            C.DrawBorder(Start.x, Start.y, Width, CardH, P::Line, 7);
            Layers.Merge(Draw);
            ImGui::SetCursorScreenPos(Start);
            ImGui::Dummy({Width, CardH + 2.f});
        }
    } else if (auto *Progress = qobject_cast<QProgressBar *>(Widget)) {
        const auto Range = Progress->maximum() - Progress->minimum();
        ImGui::ProgressBar(Range ? float(Progress->value() - Progress->minimum()) / Range : -float(ImGui::GetTime()), {Width, 18}, Progress->text().toUtf8());
    } else if (auto *Scroll = qobject_cast<QScrollArea *>(Widget)) {
        RenderWidget(Scroll->widget(), Width, Height);
    } else if (auto *Stack = qobject_cast<QStackedWidget *>(Widget)) {
        RenderWidget(Stack->currentWidget(), Width, Height);
    } else if (auto *Split = qobject_cast<QSplitter *>(Widget)) {
        if (!Split->property("NlInteractiveSplitter").toBool()) {
            const int Count = Split->count();
            const bool Side = Split->orientation() == Qt::Horizontal && Width > 560;
            const auto Sizes = Split->sizes();
            float Total = 0; for (int Size : Sizes) Total += Size;
            for (int I = 0; I < Count; ++I) {
                if (Side && I) ImGui::SameLine(0, 12);
                ImGui::BeginGroup();
                const float Fraction = Total > 0 ? Sizes.value(I) / Total : 1.f / std::max(1, Count);
                RenderWidget(Split->widget(I), Side ? (Width - (Count - 1) * 12) * Fraction : Width,
                             Side ? Height : std::max(160.f, Height / std::max(1, Count)));
                ImGui::EndGroup();
            }
        } else {
        QList<int> VisibleIndices;
        const auto Sizes = Split->sizes();
        float Total = 0;
        for (int I = 0; I < Split->count(); ++I) if (Visible(Split->widget(I))) {
            VisibleIndices.append(I); Total += std::max(0, Sizes.value(I));
        }
        const int Count = VisibleIndices.size();
        if (Count) {
            const bool Side = Split->orientation() == Qt::Horizontal && Width > 560;
            const float FullHeight = Height > 0 ? Height : std::max(160.f, ImGui::GetContentRegionAvail().y);
            constexpr float Handle = 6.f;
            const float Axis = std::max(1.f, (Side ? Width : FullHeight) - (Count - 1) * Handle);
            QList<float> Extents;
            for (int I : VisibleIndices)
                Extents.append(Axis * (Total > 0 ? std::max(0, Sizes.value(I)) / Total : 1.f / Count));
            const auto Start = ImGui::GetCursorScreenPos(); float Offset = 0;
            ImGui::PushID(Split);
            for (int N = 0; N < Count; ++N) {
                const int I = VisibleIndices[N];
                ImGui::PushID(I);
                ImGui::SetCursorScreenPos({Start.x + (Side ? Offset : 0), Start.y + (Side ? 0 : Offset)});
                const float PaneWidth = Side ? Extents[N] : Width;
                const float PaneHeight = Side ? FullHeight : Extents[N];
                if (ImGui::BeginChild("##pane", {std::max(1.f, PaneWidth), std::max(1.f, PaneHeight)},
                                      ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground))
                    RenderWidget(Split->widget(I), PaneWidth, PaneHeight);
                ImGui::EndChild();
                Offset += Extents[N];
                if (N + 1 < Count) {
                    const ImVec2 At{Start.x + (Side ? Offset : 0), Start.y + (Side ? 0 : Offset)};
                    ImGui::SetCursorScreenPos(At);
                    ImGui::InvisibleButton("##split-handle", {Side ? Handle : Width, Side ? FullHeight : Handle});
                    const bool Drag = ImGui::IsItemActive();
                    const bool Hovered = ImGui::IsItemHovered();
                    if (Drag || Hovered) {
                        ImGui::SetMouseCursor(Side ? ImGuiMouseCursor_ResizeEW : ImGuiMouseCursor_ResizeNS);
                        ImGui::GetWindowDrawList()->AddRectFilled(At,
                            {At.x + (Side ? Handle : Width), At.y + (Side ? FullHeight : Handle)},
                            NlDrawing::Modulate(NlDrawing::WithAlpha(P::Blue, Drag ? .65f : .35f)), 2);
                    } else {
                        const float Mid = Handle * .5f;
                        ImGui::GetWindowDrawList()->AddLine(
                            Side ? ImVec2{At.x + Mid, At.y + 6.f} : ImVec2{At.x + 6.f, At.y + Mid},
                            Side ? ImVec2{At.x + Mid, At.y + FullHeight - 6.f} : ImVec2{At.x + Width - 6.f, At.y + Mid},
                            NlDrawing::Modulate(NlDrawing::WithAlpha(P::Line, .75f)));
                    }
                    const float Delta = Side ? ImGui::GetIO().MouseDelta.x : ImGui::GetIO().MouseDelta.y;
                    if (Drag && Delta != 0) {
                        const float Pair = Extents[N] + Extents[N + 1];
                        const float Minimum = std::min(80.f, Pair * .25f);
                        const float First = std::clamp(Extents[N] + Delta, Minimum, Pair - Minimum);
                        QList<int> NewSizes(Split->count(), 0);
                        for (int J = 0; J < Count; ++J) NewSizes[VisibleIndices[J]] = std::max(1, int(Extents[J]));
                        NewSizes[I] = int(First);
                        NewSizes[VisibleIndices[N + 1]] = int(Pair - First);
                        Dispatch(Split, [Split, NewSizes] {
                            Split->setSizes(NewSizes);
                            // 与本机手柄拖动相同的持续信号。
                            Split->splitterMoved(NewSizes.value(0), 1);
                        });
                    }
                    Offset += Handle;
                }
                ImGui::PopID();
            }
            ImGui::PopID();
            ImGui::SetCursorScreenPos(Start); ImGui::Dummy({Width, FullHeight});
        }
        }
    } else if (auto *Group = qobject_cast<QGroupBox *>(Widget)) {
        const auto Start = ImGui::GetCursorScreenPos();
        auto *Draw = ImGui::GetWindowDrawList();
        ImDrawListSplitter Layers;
        Layers.Split(Draw, 2); Layers.SetCurrentChannel(Draw, 1);
        const float Header = NlDrawing::SectionHeaderHeight();
        const bool Open = SectionHeader(Group->title(), "##group-v2", Width, false);
        const bool Hovered = ImGui::IsItemHovered();
        float FullHeight = Header;
        if (Open) {
            ImGui::SetCursorScreenPos({Start.x + 14, Start.y + Header + 10});
            ImGui::BeginGroup();
            RenderLayout(Widget->layout(), Width - 28, Height > 0 ? std::max(100.f, Height - Header - 20) : 0);
            ImGui::EndGroup();
            FullHeight += ImGui::GetItemRectSize().y + 20;
        }
        Layers.SetCurrentChannel(Draw, 0);
        NlDrawing::SectionSurface(Start, Width, FullHeight, Open ? 1.f : 0.f, Hovered);
        Layers.Merge(Draw);
        ImGui::SetCursorScreenPos(Start); ImGui::Dummy({Width, FullHeight + 8});
    } else if (Widget->objectName() == "settingRow") {
        auto *Layout = Widget->layout();
        auto *Texts = Layout && Layout->count() ? Layout->itemAt(0)->layout() : nullptr;
        auto *Control = Layout && Layout->count() > 1 ? Layout->itemAt(1)->widget() : nullptr;
        if (Texts && Control) {
            auto *Title = qobject_cast<QLabel *>(Texts->itemAt(0)->widget());
            auto *Hint = Texts->count() > 1 ? qobject_cast<QLabel *>(Texts->itemAt(1)->widget()) : nullptr;
            const auto Caption = Title ? Plain(Title->text()).toUtf8() : QByteArray();
            ImGui::Dummy({1, 3});
            if (auto *Switch = qobject_cast<SwitchButton *>(Control)) {
                bool Value = Switch->isChecked();
                ImGui::BeginDisabled(!Switch->isEnabled());
                if (Toggle("##setting-toggle", QString::fromUtf8(Caption), Value, Width)) Dispatch(Switch, [Switch, Value] { Switch->setChecked(Value); });
                ImGui::EndDisabled();
            } else {
                const float ControlWidth = std::min(250.f, Width * .48f);
                const bool Inline = !Control->layout() && Width >= 330;
                const float X = ImGui::GetCursorPosX();
                const auto RowStart = ImGui::GetCursorScreenPos();
                ImGui::AlignTextToFramePadding();
                ImGui::PushTextWrapPos(X + (Inline ? Width - ControlWidth - 12 : Width));
                ImGui::TextUnformatted(Caption); ImGui::PopTextWrapPos();
                if (Hint && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", Plain(Hint->text()).toUtf8().constData());
                if (Inline) {
                    ImGui::SameLine();
                    ImGui::SetCursorScreenPos({RowStart.x + Width - ControlWidth, RowStart.y});
                }
                RenderWidget(Control, Inline ? ControlWidth : Width);
            }
            if (NlDrawing::Preferences.ShowDescriptions && Hint && !Hint->text().isEmpty()) {
                ImGui::PushStyleColor(ImGuiCol_Text, P::Muted);
                ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + Width);
                ImGui::TextUnformatted(Plain(Hint->text()).toUtf8());
                ImGui::PopTextWrapPos(); ImGui::PopStyleColor();
            }
            ImGui::Dummy({1, 3});
            const auto Line = ImGui::GetCursorScreenPos();
            ImGui::GetWindowDrawList()->AddLine(Line, {Line.x + Width, Line.y}, NlDrawing::Modulate(P::Line));
        } else RenderLayout(Layout, Width);
    } else if (Widget->objectName() == "SettingsContent") {
        RenderSettings(Widget->layout(), Width);
    } else if (Widget->objectName().startsWith("ThemePreviewStatus")) {
        const auto Name = Widget->objectName();
        const ImU32 Color = Name.endsWith("Good") ? IM_COL32(54,203,156,255) : Name.endsWith("Warn") ? IM_COL32(244,184,69,255) : P::Danger;
        const auto Start = ImGui::GetCursorScreenPos();
        NlDrawing::Canvas{{0,0},1}.FillRect(Start.x, Start.y, std::min(44.f, Width), 24, Color, 4);
        ImGui::Dummy({std::min(44.f, Width), 24});
    } else if (Widget->objectName() == "ThemePreviewNavItem" || Widget->objectName() == "ThemePreviewTableRow") {
        ImGui::PushStyleColor(ImGuiCol_ChildBg, Widget->objectName() == "ThemePreviewNavItem" ? P::Active : P::Field);
        ImGui::BeginChild("##preview-row", {Width, 48}, ImGuiChildFlags_AlwaysUseWindowPadding);
        RenderLayout(Widget->layout(), std::max(40.f, Width - 24));
        ImGui::EndChild(); ImGui::PopStyleColor();
    } else if (Widget->property("LiquidGlassSurface").toBool() && Widget->layout()) {
        ImGui::BeginChild("##surface", {Width, 0}, ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysUseWindowPadding);
        RenderLayout(Widget->layout(), ImGui::GetContentRegionAvail().x, Height > 0 ? std::max(80.f, Height - 24.f) : 0);
        ImGui::EndChild();
    } else if (Widget->layout()) {
        RenderLayout(Widget->layout(), Width, Height);
    } else {
        const auto Children = Widget->findChildren<QWidget *>(QString(), Qt::FindDirectChildrenOnly);
        for (auto *Child : Children) if (Visible(Child) && !Child->isWindow()) RenderWidget(Child, Width, Height);
    }
    ImGui::EndGroup();
    if (!Widget->toolTip().isEmpty() && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
        ImGui::SetTooltip("%s", Plain(Widget->toolTip()).toUtf8().constData());
    ImGui::EndDisabled();
    ImGui::PopItemWidth();
    ImGui::PopID();
}

void NlQtBridge::ContextMenu(QAbstractItemView *View, const QModelIndex &Index) {
    const QPersistentModelIndex Persistent(Index);
    Dispatch(View, [View, Persistent] {
        if (Persistent.isValid()) View->scrollTo(Persistent);
        if (View->layout()) View->layout()->activate();
        const auto Point = Persistent.isValid() ? View->visualRect(Persistent).center() : QPoint(8, 8);
        if (View->contextMenuPolicy() == Qt::CustomContextMenu) View->customContextMenuRequested(Point);
        else {
            QContextMenuEvent Event(QContextMenuEvent::Mouse, Point, View->viewport()->mapToGlobal(Point));
            QCoreApplication::sendEvent(View->viewport(), &Event);
        }
    });
}

void NlQtBridge::RenderView(QAbstractItemView *View, float Width, float Height) {
    const float StartY = ImGui::GetCursorPosY();
    auto *Model = View->model();
    if (!Model) return;
    auto *Tree = qobject_cast<QTreeView *>(View);
    auto *Table = qobject_cast<QTableView *>(View);
    auto *Files = qobject_cast<QFileSystemModel *>(Model);
    const bool DirectoryTree = Files && Tree && Tree->isHeaderHidden();
    const bool Sortable = (Tree && Tree->isSortingEnabled()) || (Table && Table->isSortingEnabled());
    const auto Cache = CacheForView(View);
    constexpr int WidthSampleLimit = 64;
    if (Cache->Language != ApplicationContext().ActiveLanguage || Cache->Font != ImGui::GetFont() ||
        Cache->FontSize != ImGui::GetFontSize()) {
        Cache->Language = ApplicationContext().ActiveLanguage;
        Cache->Font = ImGui::GetFont(); Cache->FontSize = ImGui::GetFontSize();
        Cache->InvalidateColumns();
    }
    if (Cache->ColumnsDirty) {
        Cache->Columns.clear();
        for (int C = 0; C < Model->columnCount(View->rootIndex()); ++C)
            if (!(Table && Table->isColumnHidden(C)) && !(Tree && Tree->isColumnHidden(C))) Cache->Columns.append(C);
        if (const auto *Header = Cache->Header.data()) {
        // 保留控制器的视觉顺序，同时保留逻辑模型
        // 用于数据、选择、排序和操作回调的索引。
        const int Count = Model->columnCount(View->rootIndex());
        std::stable_sort(Cache->Columns.begin(), Cache->Columns.end(), [Header, Count](int Left, int Right) {
            const int A = Header->visualIndex(Left), B = Header->visualIndex(Right);
            return (A < 0 ? Count + Left : A) < (B < 0 ? Count + Right : B);
        });
        }
        Cache->ColumnsDirty = false;
        Cache->WidthsDirty = true;
    }
    const auto &Columns = Cache->Columns;
    if (Columns.isEmpty()) {
        const auto Start = ImGui::GetCursorScreenPos();
        const float EmptyHeight = std::max(100.f, Height > 0 ? Height : 240.f);
        NlDrawing::Canvas C{{0,0},1};
        C.FillRect(Start.x, Start.y, Width, EmptyHeight, P::Panel, NlDrawing::Preferences.CardRadius);
        C.DrawBorder(Start.x, Start.y, Width, EmptyHeight, P::Line, NlDrawing::Preferences.CardRadius);
        const auto Text = TranslateText("No data").toUtf8();
        const float TextWidth = ImGui::CalcTextSize(Text).x;
        C.DrawIconGlyph(NlDrawing::Icon::Layers, Start.x + (Width - 24) * .5f, Start.y + EmptyHeight * .5f - 34, 24, P::Dim);
        NlDrawing::FittedText(C.DrawList, {Start.x + (Width - TextWidth) * .5f, Start.y + EmptyHeight * .5f + 4}, TextWidth + 1, P::Muted, Text);
        ImGui::Dummy({Width, EmptyHeight});
        return;
    }
    if (Cache->RowsDirty) {
        // 相邻兄弟共享一个跨度。非常分散的树木切换到
        // 有界检查点索引，而不是为每行保留一个索引。
        Cache->Rows.clear(); Cache->RowCount = 0;
        Cache->Checkpoints.clear(); Cache->CheckpointStep = 64; Cache->Sparse = false; Cache->CursorPosition = -1;
        const auto Gather = [&](auto &&Self, const QModelIndex &Parent, int Depth) -> void {
            const int Count = Model->rowCount(Parent);
            for (int R = 0; R < Count; ++R) {
                if ((Table && Table->isRowHidden(R)) || (Tree && Tree->isRowHidden(R, Parent))) continue;
                if (Cache->RowCount == std::numeric_limits<int>::max()) return;
                const auto Index = Model->index(R, 0, Parent);
                if (Cache->RowCount % Cache->CheckpointStep == 0) {
                    if (Cache->Checkpoints.size() == 4096) {
                        int Kept = 0;
                        for (int I = 0; I < Cache->Checkpoints.size(); I += 2)
                            Cache->Checkpoints[Kept++] = Cache->Checkpoints[I];
                        Cache->Checkpoints.resize(Kept);
                        Cache->CheckpointStep *= 2;
                    }
                    if (Cache->RowCount % Cache->CheckpointStep == 0)
                        Cache->Checkpoints.append({Index, Cache->RowCount, Depth});
                }
                ++Cache->RowCount;
                if (!Cache->Sparse && !Cache->Rows.isEmpty()) {
                    auto &Last = Cache->Rows.last();
                    if (Last.Depth == Depth && Last.Parent == Parent && Last.First + Last.Count == R) {
                        ++Last.Count; ++Last.End;
                    } else {
                        Cache->Rows.append({Parent, R, 1, Depth, Cache->RowCount});
                    }
                } else if (!Cache->Sparse) {
                    Cache->Rows.append({Parent, R, 1, Depth, Cache->RowCount});
                }
                if (Cache->Rows.size() == 16384) { Cache->Sparse = true; Cache->Rows.clear(); }
                if (Tree && Depth < 32) {
                    if (Tree->isExpanded(Index)) Self(Self, Index, Depth + 1);
                }
            }
        };
        Gather(Gather, View->rootIndex(), 0);
        Cache->RowsDirty = false;
    }
    const auto Heading = ImGui::GetCursorScreenPos();
    const auto Title = View->property("NlTitle").toString();
    const bool CompactTable = View->property("NlCompactTable").toBool();
    if (!CompactTable) {
        NlDrawing::Canvas HeadingCanvas{{0,0},1};
        HeadingCanvas.DrawIconGlyph(DirectoryTree ? NlDrawing::Icon::Folder : NlDrawing::Icon::Layers,
            Heading.x + 2, Heading.y + 6, 14, P::LightBlue);
        NlDrawing::FittedText(ImGui::GetWindowDrawList(), {Heading.x + 24, Heading.y + 6}, Width * .6f,
            P::Text, TranslateText(Title.isEmpty() ? (DirectoryTree ? "Folders" : "Results") : Title).toUtf8());
        if (!DirectoryTree) {
            const auto Count = TranslateText("%1 records").arg(Cache->RowCount).toUtf8();
            const float CountWidth = ImGui::CalcTextSize(Count).x;
            HeadingCanvas.FillRect(Heading.x + Width - CountWidth - 20, Heading.y + 2,
                                    CountWidth + 20, 24, P::BlueSoft, 5);
            NlDrawing::FittedText(ImGui::GetWindowDrawList(), {Heading.x + Width - CountWidth - 10, Heading.y + 6},
                                 CountWidth + 1, P::LightBlue, Count);
        }
        ImGui::Dummy({Width, 32});
    }
    const float TableHeight = std::max(CompactTable ? 64.f : 100.f,
        std::min(Height > 0 ? Height - (ImGui::GetCursorPosY() - StartY) : 360.f,
                 std::max(CompactTable ? 64.f : 100.f, ImGui::GetContentRegionAvail().y - (CompactTable ? 2.f : 8.f))));
    const float RowHeight = CompactTable ? NlDrawing::ScaleFontSize(23.f)
        : NlDrawing::ScaleFontSize(NlDrawing::Preferences.Density == 0 ? 28.f : NlDrawing::Preferences.Density == 2 ? 38.f : 32.f);
    const float HeaderHeight = CompactTable ? NlDrawing::ScaleFontSize(25.f) : NlDrawing::ScaleFontSize(34.f);
    const ImU32 BodyColor = DirectoryTree ? P::Panel : P::TableBody;
    const ImU32 StripeColor = DirectoryTree ? P::Elevated : P::TableStripe;
    const ImU32 SelectionColor = DirectoryTree ? P::Active : P::TableSelection;
    const auto NumericText = [](QString Text) {
        Text = Text.trimmed();
        if (Text.isEmpty() || Text == "-" || Text == "--") return 0;
        Text.remove(',');
        if (Text.startsWith("0x", Qt::CaseInsensitive)) {
            bool Valid = false;
            Text.mid(2).toULongLong(&Valid, 16);
            return Valid ? 1 : -1;
        }
        for (const auto &Suffix : {QStringLiteral(" GiB"), QStringLiteral(" MiB"), QStringLiteral(" KiB"),
                                  QStringLiteral(" GB"), QStringLiteral(" MB"), QStringLiteral(" KB"),
                                  QStringLiteral(" bytes"), QStringLiteral(" ms"), QStringLiteral(" B"),
                                  QStringLiteral(" s"), QStringLiteral("%")}) {
            if (Text.endsWith(Suffix, Qt::CaseInsensitive)) { Text.chop(Suffix.size()); break; }
        }
        bool Valid = false;
        Text.toDouble(&Valid);
        if (!Valid && Text.size() >= 8) Text.toULongLong(&Valid, 16);
        return Valid ? 1 : -1;
    };
    // 连续变化的计数器不得触发重复的大小扫描。
    // 结构/字体/语言更改立即失效；唯价值
    // 将合并更改为一秒钟，而不是在每一帧上重新扫描。
    if (Cache->WidthsDirty && (Cache->Widths.size() != Columns.size() || !Cache->Measured.isValid() ||
        Cache->Measured.elapsed() >= 1000)) {
      Cache->Alignments.clear(); Cache->Icons.clear(); Cache->Widths.clear(); Cache->Headers.clear();
      Cache->TotalWidth = 0;
      for (int C : Columns) {
        auto HeaderText = Model->headerData(C, Qt::Horizontal).toString();
        if (HeaderText.isEmpty()) HeaderText = QString::number(C + 1);
        const auto HeaderBytes = HeaderText.toUtf8();
        Cache->Headers.append(HeaderBytes);
        float Desired = ImGui::CalcTextSize(HeaderBytes).x + 32;
        int NumericValues = 0, TextValues = 0;
        bool HasIcon = Files && C == 0;
        const int WidthSamples = std::min(WidthSampleLimit, Cache->RowCount);
        // 与图标/对齐元数据共享有界宽度扫描。实际
        // 装饰和单元格内容仍然从每个可见索引中读取。
        const int MetadataSamples = WidthSamples;
        for (int R = 0; R < MetadataSamples; ++R) {
            const auto Base = Cache->RowAt(R).Index;
            const auto Index = Model->index(Base.row(), C, Base.parent());
            const auto Text = Index.data().toString();
            const int Kind = NumericText(Text);
            NumericValues += Kind > 0; TextValues += Kind < 0;
            if (!qvariant_cast<QIcon>(Index.data(Qt::DecorationRole)).isNull()) HasIcon = true;
            if (R < WidthSamples)
                Desired = std::max(Desired, ImGui::CalcTextSize(DisplayTableText(Index).toUtf8()).x + 20.f);
        }
        if (HasIcon) Desired += 24.f;
        Cache->Icons.append(HasIcon);
        Cache->Alignments.append(NumericValues > 0 && TextValues == 0 ? int(Qt::AlignRight) : int(Qt::AlignLeft));
        if (const auto *Header = Cache->Header.data()) {
            if (Header->sectionResizeMode(C) == QHeaderView::Stretch)
                Desired = std::max(220.f, Desired);
            else if (Header->sectionResizeMode(C) == QHeaderView::Interactive ||
                     Header->sectionResizeMode(C) == QHeaderView::Fixed)
                Desired = std::max(Desired, float(Header->sectionSize(C)));
        }
        Desired = std::clamp(Desired, 84.f, C == 0 ? 240.f : 320.f);
        Cache->Widths.append(Desired); Cache->TotalWidth += Desired;
      }
      Cache->WidthsDirty = false;
      Cache->Measured.restart();
    }
    const auto &Alignments = Cache->Alignments;
    const auto &ColumnIcons = Cache->Icons;
    const auto &Widths = Cache->Widths;
    // 使普通表格适合页面。宽模式保持真正的水平
    // 滚动条而不是将每一列压缩为不可读的片段。
    const float MinimumWidth = std::min(Cache->TotalWidth, 108.f * Columns.size());
    const bool HorizontalScroll = !DirectoryTree && MinimumWidth > Width - ImGui::GetStyle().ScrollbarSize - 4.f;
    const float InnerWidth = HorizontalScroll ? MinimumWidth : 0.f;
    const auto FramePosition = ImGui::GetCursorScreenPos();
#ifdef IMGUI_ENABLE_TEST_ENGINE
    const auto FrameId = ("##" + View->objectName() + "-table").toUtf8();
    const auto Probe = ImGui::GetID(FrameId.constData());
    ImGuiTestEngineHook_ItemAdd(ImGui::GetCurrentContext(), Probe,
        ImRect(FramePosition, ImVec2(FramePosition.x + Width, FramePosition.y + TableHeight)), nullptr);
    ImGuiTestEngineHook_ItemInfo(ImGui::GetCurrentContext(), Probe, FrameId, 0);
#endif
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, std::min(8.f, NlDrawing::Preferences.CardRadius));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
    ImGui::PushStyleColor(ImGuiCol_ChildBg, BodyColor);
    ImGui::PushStyleColor(ImGuiCol_Border, P::Line);
    ImGui::BeginChild("##data-frame", {Width, TableHeight}, ImGuiChildFlags_Borders,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, {10, 4});
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {6, 0});
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {4, 2});
    ImGui::PushStyleColor(ImGuiCol_TableHeaderBg, IM_COL32(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_TableRowBg, BodyColor);
    ImGui::PushStyleColor(ImGuiCol_TableRowBgAlt, NlDrawing::Preferences.Stripes ? StripeColor : BodyColor);
    ImGui::PushStyleColor(ImGuiCol_TableBorderLight, NlDrawing::WithAlpha(P::Text, .04f));
    const ImGuiTableFlags TableFlags = ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg | ImGuiTableFlags_PadOuterX |
        ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_NoBordersInBodyUntilResize |
        (DirectoryTree ? 0 : ImGuiTableFlags_Resizable) |
        (HorizontalScroll ? ImGuiTableFlags_ScrollX : 0) |
        (NlDrawing::Preferences.RowLines && !DirectoryTree ? ImGuiTableFlags_BordersInnerH : 0) |
        (Sortable ? ImGuiTableFlags_Sortable : 0);
    const auto FrameClipMin = ImGui::GetWindowDrawList()->GetClipRectMin();
    const auto FrameClipMax = ImGui::GetWindowDrawList()->GetClipRectMax();
    if (ImGui::BeginTable("##data", Columns.size(), TableFlags,
            {ImGui::GetContentRegionAvail().x, ImGui::GetContentRegionAvail().y}, DirectoryTree ? 0 : InnerWidth)) {
        const bool Headers = NlDrawing::Preferences.TableHeaders &&
            ((Tree && !Tree->isHeaderHidden()) || (Table && !Table->horizontalHeader()->isHidden()));
        ImGui::TableSetupScrollFreeze(0, Headers ? 1 : 0);
        for (int N = 0; N < Columns.size(); ++N) {
            const int C = Columns[N];
            ImGui::TableSetupColumn(Cache->Headers[N], ImGuiTableColumnFlags_WidthStretch, Widths[N], C);
        }
        float HeaderBottom = FramePosition.y + 1;
        if (Headers) {
            ImGui::TableNextRow(ImGuiTableRowFlags_Headers, HeaderHeight);
            for (int N = 0; N < Columns.size(); ++N) {
                if (!ImGui::TableSetColumnIndex(N)) continue;
                // 保留ImGui的真实头命中目标和排序状态；画出它的
                // 为我们自己添加标签，以便数字标题与其单元格对齐。
                ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(0, 0, 0, 0));
                ImGui::TableHeader(ImGui::TableGetColumnName(N));
                ImGui::PopStyleColor();
                auto *Draw = ImGui::GetWindowDrawList();
                const auto Min = ImGui::GetItemRectMin(), Max = ImGui::GetItemRectMax();
                HeaderBottom = std::max(HeaderBottom, Max.y);
                ImGuiSortDirection Direction = ImGuiSortDirection_None;
                if (const auto *Specs = Sortable ? ImGui::TableGetSortSpecs() : nullptr)
                    for (int I = 0; I < Specs->SpecsCount; ++I)
                        if (Specs->Specs[I].ColumnUserID == ImGuiID(Columns[N])) Direction = Specs->Specs[I].SortDirection;
                const ImU32 HeaderFill = ImGui::IsItemHovered() ? NlDrawing::Mix(P::TableHeader, P::TableSelection, .5f) :
                    Direction != ImGuiSortDirection_None ? NlDrawing::Mix(P::TableHeader, P::TableSelection, .34f) : P::TableHeader;
                Draw->PushClipRect({std::max(FrameClipMin.x, FramePosition.x + 1), std::max(FrameClipMin.y, Min.y)},
                                  {std::min(FrameClipMax.x, FramePosition.x + Width - 1), std::min(FrameClipMax.y, Max.y)}, false);
                Draw->AddRectFilled(Min, Max, NlDrawing::Modulate(HeaderFill));
                if (N + 1 < Columns.size())
                    Draw->AddLine({Max.x - .5f, Min.y + 1}, {Max.x - .5f, Max.y - 1},
                                  NlDrawing::Modulate(NlDrawing::Mix(P::TableStripe, P::Text, .07f)));
                const auto Text = QByteArray(ImGui::TableGetColumnName(N));
                const int Explicit = Model->headerData(Columns[N], Qt::Horizontal, Qt::TextAlignmentRole).toInt() & Qt::AlignHorizontal_Mask;
                const int Alignment = Explicit ? Explicit : Alignments[N];
                const float TextLeft = Min.x + 10, TextRight = Max.x - (Direction != ImGuiSortDirection_None ? 23.f : 10.f);
                const float TextWidth = std::min(std::max(0.f, TextRight - TextLeft), ImGui::CalcTextSize(Text).x);
                const float TextX = Alignment & Qt::AlignRight ? TextRight - TextWidth :
                    Alignment & Qt::AlignHCenter ? TextLeft + (TextRight - TextLeft - TextWidth) * .5f : TextLeft;
                NlDrawing::FittedText(Draw, {TextX, Min.y + (Max.y - Min.y - ImGui::GetFontSize()) * .5f},
                                     std::max(0.f, TextRight - TextX), NlDrawing::Mix(P::Muted, P::Text, .42f), Text);
                if (Direction != ImGuiSortDirection_None)
                    NlDrawing::Canvas{{0,0},1}.DrawChevron(Max.x - 18, Min.y + (Max.y - Min.y - 9) * .5f, 9,
                                                         P::TableSelectionEdge, Direction == ImGuiSortDirection_Ascending ? 1.f : 0.f);
                Draw->PopClipRect();
                if (ImGui::CalcTextSize(Text).x > TextRight - TextLeft && ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip))
                    ImGui::SetTooltip("%s", Text.constData());
            }
        }
        if (auto *Sort = Sortable ? ImGui::TableGetSortSpecs() : nullptr; Sort && Sort->SpecsDirty) {
            if (Sort->SpecsCount) {
                const int Column = Sort->Specs[0].ColumnUserID;
                const auto Order = Sort->Specs[0].SortDirection == ImGuiSortDirection_Ascending ? Qt::AscendingOrder : Qt::DescendingOrder;
                Dispatch(View, [View, Tree, Table, Column, Order] {
                    if (Table) Table->sortByColumn(Column, Order); else if (Tree) Tree->sortByColumn(Column, Order); else View->model()->sort(Column, Order);
                });
            }
            Sort->SpecsDirty = false;
        }
        ImGuiListClipper Clipper; Clipper.Begin(Cache->RowCount);
        while (Clipper.Step()) for (int R = Clipper.DisplayStart; R < Clipper.DisplayEnd; ++R) {
            const auto Row = Cache->RowAt(R);
            if (!Row.Index.isValid()) continue;
            ImGui::TableNextRow(0, RowHeight); ImGui::PushID(R);
            const bool RowSelected = View->selectionModel() && View->selectionModel()->isRowSelected(Row.Index.row(), Row.Index.parent());
            const auto RowTag = Row.Index.data(Qt::UserRole + 21).toString();
            if (RowSelected) ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1, SelectionColor);
            else if (RowTag == "ip") ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1, IM_COL32(76, 124, 255, 42));
            else if (RowTag == "bp") ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1, IM_COL32(235, 77, 75, 34));
            else if (RowTag == "changed") ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1, IM_COL32(245, 158, 11, 34));
            else if (RowTag == "current") ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1, IM_COL32(34, 197, 94, 30));
            float RowTop = 0;
            bool HasVisibleCell = false;
            for (int C = 0; C < Columns.size(); ++C) {
                if (!ImGui::TableSetColumnIndex(C)) continue;
                if (!HasVisibleCell) {
                    RowTop = ImGui::GetCursorScreenPos().y - ImGui::GetStyle().CellPadding.y;
                    HasVisibleCell = true;
                }
                const auto Index = Model->index(Row.Index.row(), Columns[C], Row.Index.parent());
                const QPersistentModelIndex Persistent(Index);
                ImGui::PushID(C);
                if (Tree && C == 0) {
                    ImGui::Indent(Row.Depth * 18.f);
                    if (Tree->itemsExpandable() && Tree->rootIsDecorated() && Model->hasChildren(Index)) {
                        const auto Arrow = ImGui::GetCursorScreenPos();
                        const auto ArrowId = QString("##%1-expand-%2").arg(View->objectName()).arg(R).toUtf8();
                        if (ImGui::InvisibleButton(ArrowId, {16, RowHeight - 8}))
                            Dispatch(Tree, [Tree, Persistent] { Tree->setExpanded(Persistent, !Tree->isExpanded(Persistent)); });
                        const float Amount = NlDrawing::Animate(ImGuiID(qHash(QPersistentModelIndex(Index)) ^ quintptr(View)), Tree->isExpanded(Index) ? 0.f : -.5f);
                        NlDrawing::Canvas{{0,0},1}.DrawChevron(Arrow.x + 1, Arrow.y + (RowHeight - 20) * .5f, 12, ImGui::IsItemHovered() ? P::LightBlue : P::Muted, Amount);
                        ImGui::SameLine(0, 2);
                    } else if (DirectoryTree) {
                        ImGui::Dummy({16, RowHeight - 8}); ImGui::SameLine(0, 2);
                    }
                }
                if (auto *Cell = View->indexWidget(Index)) RenderWidget(Cell, ImGui::GetContentRegionAvail().x);
                else {
                    const auto Text = DisplayTableText(Index).toUtf8();
                    const auto ItemFlags = Model->flags(Index);
                    ImGui::BeginDisabled(!ItemFlags.testFlag(Qt::ItemIsEnabled));
                    if (ItemFlags.testFlag(Qt::ItemIsUserCheckable) && Model->data(Index, Qt::CheckStateRole).isValid()) {
                        bool Checked = Model->data(Index, Qt::CheckStateRole).toInt() != Qt::Unchecked;
                        const auto CheckId = QString("##%1check-%2-%3").arg(View->objectName().isEmpty() ? QString() : View->objectName() + "-").arg(R).arg(Columns[C]).toUtf8();
                        const auto CheckPosition = ImGui::GetCursorScreenPos();
                        const bool Changed = ImGui::InvisibleButton(CheckId, {20, RowHeight - 8}, ImGuiButtonFlags_EnableNav);
                        if (Changed) Checked = !Checked;
                        NlDrawing::Canvas CheckPainter{{0, 0}, 1};
                        const float CheckY = CheckPosition.y + (RowHeight - 8 - 14) * .5f;
                        CheckPainter.FillRect(CheckPosition.x, CheckY, 14, 14, Checked ? P::Blue : P::Field, 3);
                        CheckPainter.DrawBorder(CheckPosition.x, CheckY, 14, 14, ImGui::IsItemHovered() || ImGui::IsItemFocused() ? P::LightBlue : P::Dim, 3);
                        if (Checked) CheckPainter.DrawIconGlyph(NlDrawing::Icon::Check, CheckPosition.x + 1, CheckY + 1, 12, P::Text);
                        if (Changed) Dispatch(View, [View, Persistent, Checked] {
                            if (Persistent.isValid()) View->model()->setData(Persistent, Checked ? Qt::Checked : Qt::Unchecked, Qt::CheckStateRole);
                        });
                        ImGui::SameLine();
                    }
                    const bool Selected = View->selectionModel() && View->selectionModel()->isSelected(Index);
                    const auto Start = ImGui::GetCursorScreenPos();
                    const float ContentRight = Start.x + ImGui::GetContentRegionAvail().x;
                    const auto CellId = QString("##%1cell-%2-%3").arg(View->objectName().isEmpty() ? QString() : View->objectName() + "-").arg(R).arg(Columns[C]).toUtf8();
                    const bool SelectRow = View->selectionBehavior() == QAbstractItemView::SelectRows;
                    if (Selected && !SelectRow) ImGui::TableSetBgColor(ImGuiTableBgTarget_CellBg, SelectionColor);
                    {
                        // 表格绘制一连续行亮点。细胞
                        // 可选项不得添加断开的彩色块。
                        ImGui::PushStyleColor(ImGuiCol_Header, IM_COL32(0,0,0,0));
                        ImGui::PushStyleColor(ImGuiCol_HeaderHovered, IM_COL32(0,0,0,0));
                        ImGui::PushStyleColor(ImGuiCol_HeaderActive, IM_COL32(0,0,0,0));
                    }
                    const bool Clicked = ImGui::Selectable(CellId, Selected, ImGuiSelectableFlags_AllowDoubleClick, {0, RowHeight - 8});
                    ImGui::PopStyleColor(3);
                    auto *Draw = ImGui::GetWindowDrawList();
                    if (DirectoryTree && Selected && C == 0)
                        Draw->AddRectFilled({Start.x - 4, Start.y + 3}, {Start.x - 2, Start.y + RowHeight - 11},
                                            NlDrawing::Modulate(P::Blue), 1);
                    const float TextY = Start.y + (RowHeight - 8 - ImGui::GetFontSize()) * .5f;
                    float TextX = Start.x;
                    {
                        const auto Decoration = qvariant_cast<QIcon>(Index.data(Qt::DecorationRole));
                        const quint64 Texture = Decoration.isNull() ? 0 : IconTexture(Decoration);
                        const float IconY = Start.y + (RowHeight - 8 - 16) * .5f;
                        if (Texture) {
                            Draw->AddImage(ImTextureID(Texture), {TextX, IconY}, {TextX + 16, IconY + 16},
                                           {0, 0}, {1, 1}, NlDrawing::Modulate(IM_COL32_WHITE));
                        } else if (Files && Columns[C] == 0) {
                            const auto Info = Files->fileInfo(Index);
                            const auto Glyph = Info.isRoot() ? NlDrawing::Icon::Drive : Info.isDir() ? NlDrawing::Icon::Folder : NlDrawing::Icon::Document;
                            NlDrawing::Canvas{{0,0},1}.DrawIconGlyph(Glyph, TextX, IconY + 1, 14, Info.isDir() ? P::LightBlue : P::Muted);
                        }
                        if (ColumnIcons[C] || !Decoration.isNull()) TextX += 24;
                    }
                    // 固定高度行显示一行；工具提示保留了
                    // 完整值（包括多行诊断和堆栈）。
                    auto DisplayText = Text;
                    DisplayText.replace('\r', ' '); DisplayText.replace('\n', ' '); DisplayText.replace('\t', ' ');
                    const int Explicit = Index.data(Qt::TextAlignmentRole).toInt() & Qt::AlignHorizontal_Mask;
                    const int Alignment = Explicit ? Explicit : Alignments[C];
                    const float TextRight = ContentRight;
                    const float TextWidth = std::min(std::max(0.f, TextRight - TextX), ImGui::CalcTextSize(DisplayText).x);
                    if (Alignment & Qt::AlignRight) TextX = TextRight - TextWidth;
                    else if (Alignment & Qt::AlignHCenter) TextX += (TextRight - TextX - TextWidth) * .5f;
                    ImU32 CellColor = ItemFlags.testFlag(Qt::ItemIsEnabled) ? P::Text : P::Dim;
                    if (ItemFlags.testFlag(Qt::ItemIsEnabled)) {
                        const auto Sem = Index.data(Qt::UserRole + 20).toString();
                        if (Sem == "ip" || Sem == "ip_bp") CellColor = P::LightBlue;
                        else if (Sem == "bp" || Sem == "err") CellColor = IM_COL32(255, 123, 137, 255);
                        else if (Sem == "addr") CellColor = IM_COL32(107, 197, 255, 255);
                        else if (Sem == "bytes" || Sem == "muted") CellColor = P::Muted;
                        else if (Sem == "branch") CellColor = IM_COL32(245, 185, 113, 255);
                        else if (Sem == "sym" || Sem == "ok") CellColor = IM_COL32(94, 234, 212, 255);
                        else if (Sem == "comment") CellColor = IM_COL32(163, 177, 138, 255);
                        else if (Sem == "changed") CellColor = IM_COL32(251, 191, 36, 255);
                        else if (Sem == "reg") CellColor = IM_COL32(165, 180, 252, 255);
                        else if (Sem == "ascii") CellColor = IM_COL32(125, 211, 252, 255);
                    }
                    NlDrawing::FittedText(Draw, {TextX, TextY}, std::max(0.f, TextRight - TextX),
                        CellColor, DisplayText);
                    if (ImGui::IsItemHovered() && NlDrawing::Preferences.RowHover)
                        ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1, RowSelected ? SelectionColor :
                            DirectoryTree ? P::FieldHover : NlDrawing::Mix(BodyColor, P::Text, .06f));
                    if (DirectoryTree && Row.Depth > 0) {
                        const float BranchX = Start.x - 12;
                        Draw->AddLine({BranchX, Start.y - 4}, {BranchX, Start.y + RowHeight - 4}, NlDrawing::Modulate(P::LineBright));
                        Draw->AddLine({BranchX, Start.y + (RowHeight - 8) * .5f},
                                      {Start.x - 2, Start.y + (RowHeight - 8) * .5f}, NlDrawing::Modulate(P::LineBright));
                    }
                    const bool Right = ImGui::IsItemClicked(ImGuiMouseButton_Right);
                    if (Clicked || Right) {
                        const bool Multi = View->selectionMode() == QAbstractItemView::ExtendedSelection || View->selectionMode() == QAbstractItemView::MultiSelection || View->selectionMode() == QAbstractItemView::ContiguousSelection;
                        // 电流在 Qt 中保持瞬态选择范围。结合起来
                        // 将取代之前的 Ctrl 键单击范围。
                        QItemSelectionModel::SelectionFlags Flags = ImGui::GetIO().KeyCtrl && Multi ? QItemSelectionModel::Toggle : QItemSelectionModel::ClearAndSelect;
                        if (View->selectionBehavior() == QAbstractItemView::SelectRows) Flags |= QItemSelectionModel::Rows;
                        // 选择在上下文回调之前更新，保留
                        //多目标操作和原始模型标识。
                        if (View->selectionModel() && ItemFlags.testFlag(Qt::ItemIsSelectable) && View->selectionMode() != QAbstractItemView::NoSelection && !(Right && Selected)) {
                            const auto Anchor = SelectionAnchors.value(View);
                            if (Multi && ImGui::GetIO().KeyShift && Anchor.isValid() && Anchor.parent() == Index.parent()) {
                                QItemSelection Range(Model->index(std::min(Anchor.row(), Index.row()), std::min(Anchor.column(), Index.column()), Index.parent()),
                                                     Model->index(std::max(Anchor.row(), Index.row()), std::max(Anchor.column(), Index.column()), Index.parent()));
                                View->selectionModel()->select(Range, Flags);
                                View->selectionModel()->setCurrentIndex(Index, QItemSelectionModel::NoUpdate);
                            } else {
                                View->selectionModel()->setCurrentIndex(Index, Flags);
                                SelectionAnchors.insert(View, Persistent);
                            }
                        }
                        if (Clicked) Dispatch(View, [View, Persistent] { if (Persistent.isValid()) View->clicked(Persistent); });
                    }
                    if (Right) ContextMenu(View, Index);
                    if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) {
                        Dispatch(View, [View, Persistent] {
                            if (Persistent.isValid()) { View->doubleClicked(Persistent); View->activated(Persistent); }
                        });
                        if (Model->flags(Index).testFlag(Qt::ItemIsEditable) && View->editTriggers() != QAbstractItemView::NoEditTriggers) {
                            Dispatch(View, [View, Persistent] {
                                if (!Persistent.isValid()) return;
                                auto *Delegate = View->itemDelegateForIndex(Persistent);
                                if (!Delegate) return;
                                auto *Dialog = new QDialog(View->window());
                                Dialog->setAttribute(Qt::WA_DeleteOnClose);
                                Dialog->setWindowTitle(TranslateText("Edit value"));
                                auto *Layout = new QVBoxLayout(Dialog);
                                QStyleOptionViewItem Option;
                                auto *Editor = Delegate->createEditor(Dialog, Option, Persistent);
                                if (!Editor) { delete Dialog; return; }
                                Editor->setObjectName("NlCellEditor");
                                Delegate->setEditorData(Editor, Persistent);
                                Layout->addWidget(Editor);
                                auto *Buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, Dialog);
                                Layout->addWidget(Buttons);
                                connect(Buttons, &QDialogButtonBox::rejected, Dialog, &QDialog::reject);
                                connect(Buttons, &QDialogButtonBox::accepted, Dialog, [Dialog, Editor, Guard = QPointer<QAbstractItemView>(View), Persistent] {
                                    if (!Guard || !Persistent.isValid()) { Dialog->reject(); return; }
                                    if (auto *Line = qobject_cast<QLineEdit *>(Editor); Line && !Line->hasAcceptableInput()) return;
                                    Guard->itemDelegateForIndex(Persistent)->setModelData(Editor, Guard->model(), Persistent);
                                    Dialog->accept();
                                });
                                Dialog->open();
                            });
                        }
                    }
                    if (NlDrawing::Preferences.CellTooltips && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal) && Text.size())
                        ImGui::SetTooltip("%s", Text.constData());
                    ImGui::EndDisabled();
                }
                if (Tree && C == 0) ImGui::Unindent(Row.Depth * 18.f);
                ImGui::PopID();
            }
            if (RowSelected && !DirectoryTree && HasVisibleCell) {
                auto *Draw = ImGui::GetWindowDrawList();
                const float Right = std::min(FrameClipMax.x, ImGui::GetWindowPos().x + ImGui::GetWindowSize().x -
                    (ImGui::GetScrollMaxY() > 0 ? ImGui::GetStyle().ScrollbarSize : 0.f));
                Draw->PushClipRect({std::max(FrameClipMin.x, FramePosition.x + 1), std::max(FrameClipMin.y, HeaderBottom)},
                                  {Right - 1, std::min(FrameClipMax.y, FramePosition.y + TableHeight - 1)}, false);
                Draw->AddRect({FramePosition.x + 1.5f, RowTop + 1.5f}, {Right - 1.5f, RowTop + RowHeight - 1.5f},
                              NlDrawing::Modulate(P::TableSelectionEdge), 4.f, 0, 1.f);
                Draw->PopClipRect();
            }
            ImGui::PopID();
        }
        if (ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows) && !ImGui::GetIO().WantTextInput && View->selectionModel()) {
            if (ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_A) && View->selectionMode() != QAbstractItemView::SingleSelection)
                Dispatch(View, [View] { View->selectAll(); });
            if (ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_C)) {
                auto Selected = View->selectionModel()->selectedIndexes();
                std::sort(Selected.begin(), Selected.end(), [&Columns](const auto &A, const auto &B) {
                    return A.row() == B.row() ? Columns.indexOf(A.column()) < Columns.indexOf(B.column()) : A.row() < B.row();
                });
                QString Text; int Last = -1;
                for (const auto &Index : Selected) {
                    if (!Columns.contains(Index.column())) continue;
                    if (!Text.isEmpty()) Text += Last == Index.row() ? '\t' : '\n';
                    Text += Index.data().toString(); Last = Index.row();
                }
                QGuiApplication::clipboard()->setText(Text);
            }
        }
        if (Cache->RowCount == 0) {
            // 在表格的滚动子项内绘制；它的背景是
            // 在父级之上合成，即使父级文本稍后发布。
            ImGui::TableNextRow(); ImGui::TableSetColumnIndex(0);
            const float CenterY = FramePosition.y + (Headers ? HeaderHeight : 0.f) +
                (TableHeight - (Headers ? HeaderHeight : 0.f)) * .45f;
            NlDrawing::Canvas C{{0,0},1};
            C.DrawList->PushClipRect({std::max(FrameClipMin.x, FramePosition.x + 1),
                                     std::max(FrameClipMin.y, FramePosition.y + (Headers ? HeaderHeight + 1 : 1.f))},
                                    {std::min(FrameClipMax.x, FramePosition.x + Width - 1),
                                     std::min(FrameClipMax.y, FramePosition.y + TableHeight - 1)}, false);
            if (TableHeight >= 160)
                C.DrawIconGlyph(DirectoryTree ? NlDrawing::Icon::Folder : NlDrawing::Icon::Layers,
                               FramePosition.x + (Width - 24) * .5f, CenterY - 30, 24, P::Dim);
            const auto Empty = TranslateText("No data").toUtf8();
            const float TextWidth = ImGui::CalcTextSize(Empty).x;
            NlDrawing::FittedText(C.DrawList, {FramePosition.x + (Width - TextWidth) * .5f, CenterY + 8}, TextWidth + 1, P::Muted, Empty);
            const auto Hint = TranslateText(View->property("NlEmptyText").toString()).toUtf8();
            if (!Hint.isEmpty() && TableHeight >= 180) {
                const float HintWidth = std::min(Width - 40, ImGui::CalcTextSize(Hint).x);
                NlDrawing::FittedText(C.DrawList, {FramePosition.x + (Width - HintWidth) * .5f, CenterY + 34}, HintWidth, P::Dim, Hint);
            }
            C.DrawList->PopClipRect();
        }
        ImGui::EndTable();
    }
    ImGui::PopStyleColor(4);
    ImGui::PopStyleVar(3);
    ImGui::EndChild();
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(2);
}

void NlQtBridge::RenderMenu(QMenu *Popup) {
    const auto *Round = qobject_cast<RoundMenu *>(Popup);
    float DesiredWidth = 170.f;
    const auto DrawAction = [&](QAction *Action) {
        auto Glyph = MenuGlyph(Action, Action->text());
        const auto Texture = Glyph == NlDrawing::Icon::None ? IconTexture(Action->icon()) : 0;
        if (Glyph == NlDrawing::Icon::None && !Texture) Glyph = NlDrawing::Icon::Document;
        return NlDrawing::MenuItem(Plain(Action->text()).toUtf8(), Action->shortcut().toString().toUtf8(),
                                  Action->isChecked(), Action->isEnabled(), Glyph, ImTextureID(Texture));
    };
    const auto DrawSubmenu = [&](QMenu *Sub, const QString &Title, bool Enabled) {
        auto Glyph = MenuGlyph(Sub, Title, true);
        const auto Texture = Glyph == NlDrawing::Icon::None ? IconTexture(Sub->icon()) : 0;
        if (Glyph == NlDrawing::Icon::None && !Texture) Glyph = NlDrawing::Icon::Layers;
        return NlDrawing::BeginMenu(Plain(Title).toUtf8(), Enabled, Glyph, ImTextureID(Texture));
    };
    const auto MeasureAction = [&](QAction *Action) {
        if (Action && Action->isVisible())
            DesiredWidth = std::max(DesiredWidth,
                ImGui::CalcTextSize(Plain(Action->text()).toUtf8()).x +
                ImGui::CalcTextSize(Action->shortcut().toString().toUtf8()).x + 76.f);
    };
    if (Round && Round->view()) {
        for (int I = 0; I < Round->view()->count(); ++I) {
            auto *Item = Round->view()->item(I);
            if (Item->isHidden()) continue;
            const auto Data = Item->data(Qt::UserRole);
            if (auto *Sub = Data.value<RoundMenu *>())
                DesiredWidth = std::max(DesiredWidth, ImGui::CalcTextSize(Plain(Sub->title()).toUtf8()).x + 72.f);
            else MeasureAction(Data.value<QAction *>());
        }
    } else for (auto *Action : Popup->actions()) MeasureAction(Action);
    const float StartY = ImGui::GetCursorPosY();
    ImGui::Dummy({std::min(DesiredWidth, std::min(440.f, ImGui::GetIO().DisplaySize.x - 48.f)), 0});
    ImGui::SetCursorPosY(StartY);
    if (Round && Round->view()) {
        auto *View = Round->view();
        for (int I = 0; I < View->count(); ++I) {
            auto *Item = View->item(I);
            if (Item->isHidden()) continue;
            const auto Data = Item->data(Qt::UserRole);
            ImGui::PushID(I);
            if (auto *Sub = Data.value<RoundMenu *>()) {
                if (DrawSubmenu(Sub, Sub->title(), Sub->isEnabled())) { RenderMenu(Sub); ImGui::EndMenu(); }
            } else if (auto *Action = Data.value<QAction *>()) {
                if (Action->isVisible() && DrawAction(Action)) {
                    Dispatch(Action, [Action] { Action->trigger(); });
                    ImGui::CloseCurrentPopup();
                }
            } else if (auto *Widget = View->itemWidget(Item)) RenderWidget(Widget, 260);
            else NlDrawing::MenuSeparator();
            ImGui::PopID();
        }
        return;
    }
    const auto Actions = Round ? Round->menuActions() : Popup->actions();
    for (auto *Action : Actions) {
        if (!Action->isVisible()) continue;
        if (Action->isSeparator()) { NlDrawing::MenuSeparator(); continue; }
        if (auto *Sub = Action->menu()) {
            if (DrawSubmenu(Sub, Action->text(), Action->isEnabled())) { RenderMenu(Sub); ImGui::EndMenu(); }
        } else if (DrawAction(Action)) {
            Dispatch(Action, [Action] { Action->trigger(); });
            ImGui::CloseCurrentPopup();
        }
    }
}
void NlQtBridge::RenderDialog(int Index) {
    if (Index >= Dialogs.size()) return;
    auto *Dialog = Dialogs[Index].data();
    if (!Dialog || !Dialog->isVisible()) { RenderDialog(Index + 1); return; }
    const QByteArray Id = (Plain(Dialog->windowTitle().isEmpty() ? TranslateText("Details") : Dialog->windowTitle()) +
        "###dialog-" + QString::number(quintptr(Dialog), 16)).toUtf8();
    if (!ImGui::IsPopupOpen(Id)) ImGui::OpenPopup(Id);
    auto *Box = qobject_cast<MessageBoxBase *>(Dialog);
    const QSize Hint = Dialog->sizeHint().expandedTo(Dialog->minimumSizeHint());
    const float DesiredWidth = Box ? 560.f : std::clamp(float(Hint.width()) + 32.f, 480.f, 920.f);
    const float DesiredHeight = Box ? 440.f : std::clamp(float(Hint.height()) + 64.f, 280.f, 660.f);
    ImGui::SetNextWindowSize({std::min(DesiredWidth, ImGui::GetIO().DisplaySize.x - 50),
                            std::min(DesiredHeight, ImGui::GetIO().DisplaySize.y - 60)}, ImGuiCond_Appearing);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, {.5f, .5f});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {20.f, 18.f});
    ImGui::PushStyleColor(ImGuiCol_PopupBg, P::Panel);
    bool Open = true;
    if (ImGui::BeginPopupModal(Id, nullptr, ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoTitleBar)) {
        const auto Position = ImGui::GetCursorScreenPos();
        const float Available = ImGui::GetContentRegionAvail().x;
        NlDrawing::Canvas C{{0,0},1};
        C.DrawIconGlyph(NlDrawing::Icon::Layers, Position.x, Position.y + 7, 16, P::LightBlue);
        NlDrawing::FittedText(C.DrawList, {Position.x + 28, Position.y + 7}, Available - 66,
                              P::Text, Plain(Dialog->windowTitle()).toUtf8());
        ImGui::SetCursorScreenPos({Position.x + Available - 30, Position.y});
        if (NlDrawing::Button("x###close-dialog", {30, 30})) Open = false;
        ImGui::SetCursorScreenPos({Position.x, Position.y + 42});
        ImGui::Separator(); ImGui::Spacing();
        ImGui::BeginDisabled(Index + 1 < Dialogs.size() || ClosingDialogs.contains(Dialog));
        if (Box) {
            ImGui::BeginChild("##fields", {0, -48});
            RenderLayout(Box->viewLayout(), ImGui::GetContentRegionAvail().x);
            ImGui::EndChild(); ImGui::Separator();
            if (Visible(Box->yesButton())) { RenderWidget(Box->yesButton(), 180); ImGui::SameLine(); }
            if (Visible(Box->cancelButton())) RenderWidget(Box->cancelButton(), 180);
        } else RenderLayout(Dialog->layout(), ImGui::GetContentRegionAvail().x, ImGui::GetContentRegionAvail().y);
        ImGui::EndDisabled();
        RenderDialog(Index + 1);
        if (Index + 1 == Dialogs.size()) RenderMenuOverlay();
        if ((!Open || (Index + 1 == Dialogs.size() && ImGui::IsKeyPressed(ImGuiKey_Escape))) &&
            !ClosingDialogs.contains(Dialog)) {
            ClosingDialogs.append(Dialog);
            Dispatch(Dialog, [Dialog] { Dialog->reject(); }); ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
}
void NlQtBridge::RenderOverlays() {
    ClosingDialogs.removeIf([](const QPointer<QDialog> &Dialog) {
        return !Dialog || !Dialog->isVisible();
    });
    ClosingMenus.removeIf([](const QPointer<QMenu> &Popup) {
        return !Popup || !Popup->isVisible();
    });
    for (int I = Dialogs.size() - 1; I >= 0; --I) if (!Dialogs[I] || !Dialogs[I]->isVisible()) Dialogs.removeAt(I);
    RenderDialog(0);
    if (Dialogs.isEmpty()) RenderMenuOverlay();
}
void NlQtBridge::RenderMenuOverlay() {
    const bool Dismiss = MenuDismissRequested || ImGui::IsKeyPressed(ImGuiKey_Escape, false);
    MenuDismissRequested = false;
    if (MenuRequested && !Dismiss) { ImGui::OpenPopup("##controller-menu"); MenuClock.start(); }
    MenuRequested = false;
    const auto CloseNativeMenu = [this] {
        if (!Menu) return;
        const QPointer<QMenu> Popup = Menu;
        Menu.clear();
        if (!Popup->isVisible() || ClosingMenus.contains(Popup)) return;
        ClosingMenus.append(Popup);
        Dispatch(Popup, [Popup] { if (Popup && Popup->isVisible()) Popup->close(); });
    };
    const float Fade = NlDrawing::Preferences.Motion && MenuClock.isValid()
        ? std::clamp(float(MenuClock.elapsed()) / (NlDrawing::Preferences.Duration * 1000.f), 0.f, 1.f) : 1.f;
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImGui::GetStyle().Alpha * (.5f + .5f * Fade));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {5, 5});
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {8, 4});
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 3.f);
    ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 1.f);
    ImGui::PushStyleColor(ImGuiCol_PopupBg, P::MenuBackground);
    ImGui::PushStyleColor(ImGuiCol_Border, P::MenuBorder);
    ImGui::SetNextWindowSizeConstraints({180, 0}, {480, std::max(160.f, ImGui::GetIO().DisplaySize.y - 32)});
    if (ImGui::BeginPopup("##controller-menu")) {
        // 仅关闭悬停的子菜单可让 BeginMenu 在
        //下框。一起关闭根及其 Qt 控制器。
        if (Dismiss) {
            ImGui::CloseCurrentPopup();
            CloseNativeMenu();
        } else if (Menu) {
            if (!Menu->title().isEmpty()) {
                ImGui::TextDisabled("%s", Plain(Menu->title()).toUtf8().constData());
                NlDrawing::MenuSeparator();
            }
            RenderMenu(Menu);
        }
        ImGui::EndPopup();
    } else CloseNativeMenu();
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(5);
}
} // namespace AegisNT
