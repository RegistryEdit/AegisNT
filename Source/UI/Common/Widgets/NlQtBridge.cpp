#include "NlQtBridge.h"
#include "NlDrawing.h"
#include "../RuntimeLanguage.h"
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
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QFileSystemModel>
#include <QGridLayout>
#include <QGroupBox>
#include <QHeaderView>
#include <QIcon>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QListWidget>
#include <QMenu>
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
    // Clear before emitting signals so another queued commit cannot apply twice.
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
bool SectionHeader(const QString &Text, const char *Id, float Width) {
    const auto Key = ImGui::GetID(Id);
    auto *State = ImGui::GetStateStorage();
    bool Open = State->GetBool(Key, true);
    const auto Start = ImGui::GetCursorScreenPos();
    if (ImGui::InvisibleButton(Id, {Width, 38})) { Open = !Open; State->SetBool(Key, Open); }
    NlDrawing::Canvas C{{0,0},1};
    C.DrawIconGlyph(NlDrawing::Icon::Layers, Start.x + 12, Start.y + 12, 14, P::Blue);
    NlDrawing::FittedText(C.DrawList, {Start.x + 34, Start.y + 12}, Width - 60,
                         P::Text, Text.toUtf8());
    C.DrawChevron(Start.x + Width - 24, Start.y + 13, 12, P::Muted,
                  NlDrawing::Animate(Key ^ 0x9831u, Open ? 0.f : -.5f));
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
                // Constructing a fresh QIcon each frame defeats the GPU cache.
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
    PageSize = Size.expandedTo(QSize(360, 280));
    if (Host) Host->resize(PageSize);
}
void NlQtBridge::Activate(int Index) {
    if (Requested != Index) {
        MenuDismissRequested = true;
        MenuRequested = false;
    }
    Requested = Index;
    // Factory calls may display a modal error or start async work. Never create
    // a controller inside an ImGui frame (nested event loops render frames).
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
        // The compact settings view can change configuration while this full
        // controller is inactive. Recreate it on re-entry to avoid stale inputs.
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
    auto *Widget = qobject_cast<QWidget *>(Object);
    if (!Widget || Owner(Widget) != this) return false;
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
void NlQtBridge::Render() {
    auto *Page = Pages.value(Current).data();
    if (!Page || Requested != Current) { ImGui::TextDisabled("%s", TranslateText("Loading...").toUtf8().constData()); return; }
    Page->setGeometry(QRect(QPoint(), PageSize));
    if (Page->layout()) Page->layout()->activate();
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
        QList<float> Widths, Weights;
        float Total = 0, TotalWeight = 0;
        for (auto *Item : Items) {
            auto *W = Item->widget();
            float Desired = std::clamp(float(Item->sizeHint().width()), 80.f, 260.f);
            if (auto *B = qobject_cast<QAbstractButton *>(W)) Desired = std::max(76.f, ImGui::CalcTextSize(Plain(B->text().isEmpty() ? B->toolTip() : B->text()).toUtf8()).x + (B->isCheckable() ? 54 : 28));
            if (auto *S = qobject_cast<SwitchButton *>(W)) Desired = ImGui::CalcTextSize(Plain(S->text()).toUtf8()).x + 54;
            if (auto *C = qobject_cast<ComboBox *>(W)) {
                Desired = std::max(Desired, 120.f);
                for (int I = 0; I < C->count(); ++I) Desired = std::max(Desired, std::min(320.f, ImGui::CalcTextSize(C->itemText(I).toUtf8()).x + 44));
            }
            if (auto *C = qobject_cast<QComboBox *>(W)) {
                Desired = std::max(Desired, 120.f);
                for (int I = 0; I < C->count(); ++I) Desired = std::max(Desired, std::min(320.f, ImGui::CalcTextSize(C->itemText(I).toUtf8()).x + 44));
            }
            if (auto *L = qobject_cast<QLabel *>(W)) Desired = std::clamp(ImGui::CalcTextSize(Plain(L->text()).toUtf8()).x + 4, 40.f, 260.f);
            if (IsDataArea(W)) Desired = 180;
            if (W && !qobject_cast<QAbstractButton *>(W)) Desired = std::min(Desired, float(W->maximumWidth()));
            const int Index = [&] { for (int I = 0; I < Box->count(); ++I) if (Box->itemAt(I) == Item) return I; return 0; }();
            float Weight = float(Box->stretch(Index));
            if (qobject_cast<QLineEdit *>(W) || qobject_cast<QSlider *>(W)) Weight = std::max(Weight, 1.f);
            if (IsDataArea(W) && W->maximumWidth() > 1000) Weight = std::max(Weight, 1.f);
            if (W && W->layout() && W->maximumWidth() >= Width &&
                (Items.size() == 1 || W->sizePolicy().horizontalPolicy() == QSizePolicy::Expanding))
                Weight = std::max(Weight, 1.f);
            Widths.append(std::min(Desired, Width)); Weights.append(Weight);
            Total += Widths.last(); TotalWeight += Weight;
        }
        Total += std::max(0, int(Items.size()) - 1) * 8;
        // Inputs absorb both extra space and pressure before a toolbar wraps.
        // Qt sizeHint is a preferred size, never a second independent layout.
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
        float ColumnX = X, RowY = Y, Bottom = Y;
        for (int I = 0; I < Items.size(); ++I) {
            if (ColumnX > X && ColumnX + Widths[I] > X + Width + 1) { ColumnX = X; RowY = Bottom + 6; }
            // Native labels, switches and inputs share one 30 px baseline.
            const float Offset = qobject_cast<QLabel *>(Items[I]->widget()) ? std::max(0.f, (30.f - ImGui::GetFontSize()) * .5f) : 0.f;
            ImGui::SetCursorPos({ColumnX, RowY + Offset});
            ImGui::BeginGroup();
            if (auto *W = Items[I]->widget()) RenderWidget(W, Widths[I], IsDataArea(W) ? AvailableHeight : 0);
            else RenderLayout(Items[I]->layout(), Widths[I], Height > 0 ? AvailableHeight : 0);
            ImGui::EndGroup();
            Bottom = std::max(Bottom, RowY + Offset + ImGui::GetItemRectSize().y);
            ColumnX += Widths[I] + 8;
        }
        ImGui::SetCursorPos({X, Bottom}); ImGui::Dummy({Width, 0});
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
    const bool Columns = Width >= 820;
    const float CardWidth = Columns ? (Width - 16) / 2 : Width;
    const ImVec2 Origin = ImGui::GetCursorScreenPos();
    float Bottom[2]{Origin.y, Origin.y};
    auto *State = ImGui::GetStateStorage();
    for (int I = 0; I < Sections.size(); ++I) {
        const int Column = Columns ? I % 2 : 0;
        const ImVec2 Start{Origin.x + Column * (CardWidth + 16), Bottom[Column]};
        ImGui::SetCursorScreenPos(Start);
        ImGui::PushID(I);
        const auto Key = ImGui::GetID("##section-height");
        auto *Draw = ImGui::GetWindowDrawList();
        ImDrawListSplitter Layers;
        Layers.Split(Draw, 2); Layers.SetCurrentChannel(Draw, 1);
        ImGui::SetCursorScreenPos({Start.x + 1, Start.y + 1});
        const bool Open = SectionHeader(Sections[I].Title, "##section-title", CardWidth - 2);
        const float Fraction = NlDrawing::Animate(Key ^ 0x321u, Open ? 1.f : 0.f);
        float FullHeight = State->GetFloat(Key, 0.f);
        const float ClipHeight = FullHeight > 0 ? FullHeight * Fraction : 10000.f;
        if (Open) {
            ImGui::SetCursorScreenPos({Start.x + 12, Start.y + 42});
            ImGui::PushClipRect({Start.x, Start.y + 38},
                               {Start.x + CardWidth, Start.y + 42 + ClipHeight}, true);
            ImGui::BeginGroup();
            for (auto *Row : Sections[I].Rows) RenderWidget(Row, CardWidth - 24);
            ImGui::EndGroup();
            FullHeight = ImGui::GetItemRectSize().y + 10;
            State->SetFloat(Key, FullHeight);
            ImGui::PopClipRect();
        }
        const float ShownHeight = 42 + FullHeight * Fraction;
        Layers.SetCurrentChannel(Draw, 0);
        Draw->AddRectFilled(Start, {Start.x + CardWidth, Start.y + ShownHeight}, NlDrawing::Modulate(P::Panel), NlDrawing::Preferences.CardRadius);
        Draw->AddRect(Start, {Start.x + CardWidth, Start.y + ShownHeight}, NlDrawing::Modulate(P::Line), NlDrawing::Preferences.CardRadius);
        Layers.Merge(Draw);
        Bottom[Column] = Start.y + ShownHeight + 16;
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
        // The current value remains available when the detailed body is folded.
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
    if (Widget->objectName() == "NlInformationHero") {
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
        if (ImGui::BeginTabBar("##tabs")) {
            for (int I = 0; I < Tabs->count(); ++I) {
                if (!Tabs->isTabVisible(I)) continue;
                bool Open = ImGui::BeginTabItem(Tabs->tabText(I).toUtf8(), nullptr, Tabs->currentIndex() == I ? ImGuiTabItemFlags_SetSelected : 0);
                if (ImGui::IsItemClicked()) Dispatch(Tabs, [Tabs, I] { Tabs->setCurrentIndex(I); });
                if (Open) ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }
        RenderWidget(Tabs->currentWidget(), Width, Height);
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
        // Keep this field's draft across focus/Enter transitions. Global
        // IsAnyItemActive() can become false before the queued Qt commit runs
        // and must never be used to replace a picker draft with its old value.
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
            Hit = NlDrawing::Button((Caption + "###action").toUtf8(),
                {std::min(Width, std::max(76.f, ImGui::CalcTextSize(Caption.toUtf8()).x + (HasSwatch ? 52 : 28))), 30},
                Button->inherits("PrimaryPushButton"),
                HasSwatch ? IM_COL32(Swatch.red(), Swatch.green(), Swatch.blue(), 255) : 0);
        }
        if (Hit) Dispatch(Button, [ButtonGuard = QPointer<QAbstractButton>(Button)] {
            if (!ButtonGuard) return;
            // Apply may precede the edited field in this frame. Flush its
            // latest draft after rendering, before the controller reads it.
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
    } else if (auto *Spin = qobject_cast<QDoubleSpinBox *>(Widget)) {
        double Value = Spin->value();
        if (ImGui::InputDouble(Id, &Value, Spin->singleStep(), 0, "%.3f")) Dispatch(Spin, [Spin, Value] { Spin->setValue(std::clamp(Value, Spin->minimum(), Spin->maximum())); });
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
    } else if (qobject_cast<IconWidget *>(Widget) || (!Widget->layout() && !Widget->property("NlIcon").value<QIcon>().isNull())) {
        const float IconSize = std::min(Width, float(std::clamp(std::min(Widget->width(), Widget->height()), 16, 40)));
        const auto Start = ImGui::GetCursorScreenPos();
        DrawWidgetIcon(Widget, Start.x, Start.y, IconSize, IconSize);
        ImGui::Dummy({IconSize, IconSize});
    } else if (auto *Text = qobject_cast<QLabel *>(Widget)) {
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
            ImGui::PushStyleColor(ImGuiCol_Text, Role == "Muted" ? P::Muted : Role == "Accent" ? P::LightBlue : P::Text);
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + Width);
            ImGui::TextUnformatted(Value); ImGui::PopTextWrapPos();
            ImGui::PopStyleColor();
        }
    } else if (auto *Progress = qobject_cast<QProgressBar *>(Widget)) {
        const auto Range = Progress->maximum() - Progress->minimum();
        ImGui::ProgressBar(Range ? float(Progress->value() - Progress->minimum()) / Range : -float(ImGui::GetTime()), {Width, 18}, Progress->text().toUtf8());
    } else if (auto *Scroll = qobject_cast<QScrollArea *>(Widget)) {
        RenderWidget(Scroll->widget(), Width, Height);
    } else if (auto *Stack = qobject_cast<QStackedWidget *>(Widget)) {
        RenderWidget(Stack->currentWidget(), Width, Height);
    } else if (auto *Split = qobject_cast<QSplitter *>(Widget)) {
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
    } else if (auto *Group = qobject_cast<QGroupBox *>(Widget)) {
        if (SectionHeader(Group->title(), "##group", Width)) RenderLayout(Widget->layout(), Width, Height);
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
    QList<int> Columns;
    for (int C = 0; C < Model->columnCount(View->rootIndex()); ++C)
        if (!(Table && Table->isColumnHidden(C)) && !(Tree && Tree->isColumnHidden(C))) Columns.append(C);
    if (const auto *Header = Table ? Table->horizontalHeader() : Tree ? Tree->header() : nullptr) {
        // Preserve the controller's visual order while retaining logical model
        // indices for data, selection, sorting and operation callbacks.
        const int Count = Model->columnCount(View->rootIndex());
        std::stable_sort(Columns.begin(), Columns.end(), [Header, Count](int Left, int Right) {
            const int A = Header->visualIndex(Left), B = Header->visualIndex(Right);
            return (A < 0 ? Count + Left : A) < (B < 0 ? Count + Right : B);
        });
    }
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
    struct Row { QPersistentModelIndex Index; int Depth; };
    QList<Row> Rows;
    const auto Gather = [&](auto &&Self, const QModelIndex &Parent, int Depth) -> void {
        for (int R = 0; R < Model->rowCount(Parent); ++R) {
            if ((Table && Table->isRowHidden(R)) || (Tree && Tree->isRowHidden(R, Parent))) continue;
            auto Index = Model->index(R, 0, Parent);
            Rows.append({Index, Depth});
            if (Tree && Tree->isExpanded(Index) && Depth < 32) Self(Self, Index, Depth + 1);
        }
    };
    Gather(Gather, View->rootIndex(), 0);
    const auto Heading = ImGui::GetCursorScreenPos();
    const auto Title = View->property("NlTitle").toString();
    NlDrawing::FittedText(ImGui::GetWindowDrawList(), {Heading.x + 2, Heading.y + 3}, Width * .65f,
        P::Muted, TranslateText(Title.isEmpty() ? (DirectoryTree ? "Folders" : "Results") : Title).toUtf8());
    if (!DirectoryTree) {
        const auto Count = TranslateText("%1 records").arg(Rows.size()).toUtf8();
        const float CountWidth = ImGui::CalcTextSize(Count).x;
        NlDrawing::FittedText(ImGui::GetWindowDrawList(), {Heading.x + Width - CountWidth - 4, Heading.y + 3},
                             CountWidth + 1, P::Dim, Count);
    }
    ImGui::Dummy({Width, 24});
    const float TableHeight = std::max(100.f, std::min(Height > 0 ? Height - (ImGui::GetCursorPosY() - StartY) : 360.f, std::max(100.f, ImGui::GetContentRegionAvail().y - 8)));
    const float RowHeight = NlDrawing::Preferences.Density == 0 ? 28.f : NlDrawing::Preferences.Density == 2 ? 42.f : 34.f;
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
    QList<int> Alignments;
    QList<bool> ColumnIcons;
    QList<float> Widths;
    float TotalWidth = 0;
    for (int C : Columns) {
        float Desired = ImGui::CalcTextSize(Model->headerData(C, Qt::Horizontal).toString().toUtf8()).x + 36;
        int NumericValues = 0, TextValues = 0;
        bool HasIcon = Files && C == 0;
        for (int R = 0; R < std::min(24, int(Rows.size())); ++R) {
            const auto Index = Model->index(Rows[R].Index.row(), C, Rows[R].Index.parent());
            const int Kind = NumericText(Index.data().toString());
            NumericValues += Kind > 0; TextValues += Kind < 0;
            if (!qvariant_cast<QIcon>(Index.data(Qt::DecorationRole)).isNull()) HasIcon = true;
            Desired = std::max(Desired, ImGui::CalcTextSize(Index.data().toString().toUtf8()).x + 24.f);
        }
        if (HasIcon) Desired += 24.f;
        ColumnIcons.append(HasIcon);
        Alignments.append(NumericValues > 0 && TextValues == 0 ? int(Qt::AlignRight) : int(Qt::AlignLeft));
        if (const auto *Header = Table ? Table->horizontalHeader() : Tree ? Tree->header() : nullptr;
            Header && Header->sectionResizeMode(C) == QHeaderView::Stretch)
            Desired = std::max(220.f, Desired);
        Desired = std::clamp(Desired, 84.f, C == 0 ? 240.f : 320.f);
        Widths.append(Desired); TotalWidth += Desired;
    }
    // Fit ordinary tables to the page. Wide schemas keep a genuine horizontal
    // scrollbar instead of compressing every column to unreadable fragments.
    const float MinimumWidth = std::min(TotalWidth, 108.f * Columns.size());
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
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, NlDrawing::Preferences.CardRadius);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
    ImGui::PushStyleColor(ImGuiCol_ChildBg, BodyColor);
    ImGui::PushStyleColor(ImGuiCol_Border, DirectoryTree ? P::Line : NlDrawing::Mix(P::TableStripe, P::Text, .08f));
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
            auto Text = Model->headerData(C, Qt::Horizontal).toString();
            if (Text.isEmpty()) Text = QString::number(C + 1);
            ImGui::TableSetupColumn(Text.toUtf8(), ImGuiTableColumnFlags_WidthStretch, Widths[N], C);
        }
        float HeaderBottom = FramePosition.y + 1;
        if (Headers) {
            ImGui::TableNextRow(ImGuiTableRowFlags_Headers, 34);
            for (int N = 0; N < Columns.size(); ++N) {
                if (!ImGui::TableSetColumnIndex(N)) continue;
                // Keep ImGui's real header hit target and sort state; draw its
                // label ourselves so numerical headers align with their cells.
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
                const auto CornerFlags = Columns.size() == 1 ? ImDrawFlags_RoundCornersAll :
                    N == 0 ? ImDrawFlags_RoundCornersLeft :
                    N == Columns.size() - 1 ? ImDrawFlags_RoundCornersRight : ImDrawFlags_RoundCornersNone;
                const ImU32 HeaderFill = ImGui::IsItemHovered() ? NlDrawing::Mix(P::TableHeader, P::TableSelection, .5f) :
                    Direction != ImGuiSortDirection_None ? NlDrawing::Mix(P::TableHeader, P::TableSelection, .34f) : P::TableHeader;
                Draw->PushClipRect({std::max(FrameClipMin.x, FramePosition.x + 1), std::max(FrameClipMin.y, Min.y)},
                                  {std::min(FrameClipMax.x, FramePosition.x + Width - 1), std::min(FrameClipMax.y, Max.y)}, false);
                Draw->AddRectFilled(Min, Max, NlDrawing::Modulate(HeaderFill),
                                    std::min(8.f, NlDrawing::Preferences.CardRadius), CornerFlags);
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
        ImGuiListClipper Clipper; Clipper.Begin(Rows.size());
        while (Clipper.Step()) for (int R = Clipper.DisplayStart; R < Clipper.DisplayEnd; ++R) {
            const auto &Row = Rows[R];
            if (!Row.Index.isValid()) continue;
            ImGui::TableNextRow(0, RowHeight); ImGui::PushID(R);
            const bool RowSelected = View->selectionModel() && View->selectionModel()->isRowSelected(Row.Index.row(), Row.Index.parent());
            if (RowSelected) ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1, SelectionColor);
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
                    const auto Text = Model->data(Index).toString().toUtf8();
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
                        // The table paints one continuous row highlight. Cell
                        // selectables must not add disconnected colored blocks.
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
                    // Fixed-height rows show one line; the tooltip retains the
                    // full value (including multiline diagnostics and stacks).
                    auto DisplayText = Text;
                    DisplayText.replace('\r', ' '); DisplayText.replace('\n', ' '); DisplayText.replace('\t', ' ');
                    const int Explicit = Index.data(Qt::TextAlignmentRole).toInt() & Qt::AlignHorizontal_Mask;
                    const int Alignment = Explicit ? Explicit : Alignments[C];
                    const float TextRight = ContentRight;
                    const float TextWidth = std::min(std::max(0.f, TextRight - TextX), ImGui::CalcTextSize(DisplayText).x);
                    if (Alignment & Qt::AlignRight) TextX = TextRight - TextWidth;
                    else if (Alignment & Qt::AlignHCenter) TextX += (TextRight - TextX - TextWidth) * .5f;
                    NlDrawing::FittedText(Draw, {TextX, TextY}, std::max(0.f, TextRight - TextX),
                        ItemFlags.testFlag(Qt::ItemIsEnabled) ? P::Text : P::Dim, DisplayText);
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
                        // Current keeps a transient selection range in Qt. Combining it
                        // with Toggle would replace the previous Ctrl-click range.
                        QItemSelectionModel::SelectionFlags Flags = ImGui::GetIO().KeyCtrl && Multi ? QItemSelectionModel::Toggle : QItemSelectionModel::ClearAndSelect;
                        if (View->selectionBehavior() == QAbstractItemView::SelectRows) Flags |= QItemSelectionModel::Rows;
                        // Selection is updated before context callbacks, preserving
                        // multi-target operations and the original model identity.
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
        if (Rows.isEmpty()) {
            // Draw inside the table's scrolling child; its background is
            // composited above the parent even if parent text is issued later.
            ImGui::TableNextRow(); ImGui::TableSetColumnIndex(0);
            const float CenterY = FramePosition.y + (Headers ? 32.f : 0.f) +
                (TableHeight - (Headers ? 32.f : 0.f)) * .45f;
            NlDrawing::Canvas C{{0,0},1};
            C.DrawList->PushClipRect({std::max(FrameClipMin.x, FramePosition.x + 1),
                                     std::max(FrameClipMin.y, FramePosition.y + (Headers ? 35.f : 1.f))},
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
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 8.f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {16.f, 12.f});
    bool Open = true;
    if (ImGui::BeginPopupModal(Id, &Open, ImGuiWindowFlags_NoSavedSettings)) {
        ImGui::BeginDisabled(Index + 1 < Dialogs.size());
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
        if (!Open || (Index + 1 == Dialogs.size() && ImGui::IsKeyPressed(ImGuiKey_Escape))) {
            Dispatch(Dialog, [Dialog] { Dialog->reject(); }); ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(2);
}
void NlQtBridge::RenderOverlays() {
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
        auto *Popup = Menu.data(); Menu.clear();
        Dispatch(Popup, [Popup] { Popup->close(); });
    };
    const float Fade = NlDrawing::Preferences.Motion && MenuClock.isValid()
        ? std::clamp(float(MenuClock.elapsed()) / (NlDrawing::Preferences.Duration * 1000.f), 0.f, 1.f) : 1.f;
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImGui::GetStyle().Alpha * (.5f + .5f * Fade));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {5, 5});
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {10, 14});
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 8.f);
    ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 1.f);
    ImGui::PushStyleColor(ImGuiCol_PopupBg, P::MenuBackground);
    ImGui::PushStyleColor(ImGuiCol_Border, P::MenuBorder);
    ImGui::SetNextWindowSizeConstraints({180, 0}, {480, std::max(160.f, ImGui::GetIO().DisplaySize.y - 32)});
    if (ImGui::BeginPopup("##controller-menu")) {
        // Closing only the hovered submenu lets BeginMenu reopen it on the
        // next frame. Dismiss the root and its Qt controller together.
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
