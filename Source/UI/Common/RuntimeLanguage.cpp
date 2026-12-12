#include "RuntimeLanguage.h"
#include "../../AppContext.h"
#include <QFluent/ComboBox.h>
#include <QAbstractButton>
#include <QAction>
#include <QApplication>
#include <QCache>
#include <QComboBox>
#include <QFileDialog>
#include <QEvent>
#include <QHash>
#include <QLabel>
#include <QJsonObject>
#include <QLineEdit>
#include <QMetaProperty>
#include <QPlainTextEdit>
#include <QPointer>
#include <QRegularExpression>
#include <QSignalBlocker>
#include <QTabBar>
#include <QTableWidget>
#include <QStyleOptionViewItem>
#include <QWindow>
#include <QSet>
#include <QIdentityProxyModel>
#include <QItemSelectionModel>
#include <QStyledItemDelegate>
#include <QTextEdit>
#include <QTimer>
#include <QTranslator>
#include <QLibraryInfo>
#include <QScopedValueRollback>
#include <algorithm>
#include <utility>

namespace AegisNT {
namespace {
constexpr int OriginalItemRole = Qt::UserRole + 310;
constexpr int TranslatedItemRole = Qt::UserRole + 311;
bool LanguageTranslationActive = false;
QPointer<QWidget> RevealingPage;

enum class LanguageRefreshScope { Object, LayoutTree, VisibleTree, Tree };
struct LanguageRefreshRequest {
    QPointer<QObject> Object;
    LanguageRefreshScope Scope = LanguageRefreshScope::Object;
};
QHash<QObject *, LanguageRefreshRequest> PendingLanguageRefreshes;
bool LanguageRefreshQueued = false;

struct TranslationPattern {
    QRegularExpression Expression;
    QString Replacement;
    QString Prefix;
    QString Suffix;
    QHash<QString, int> Groups;
    int Specificity = 0;
    bool Multiline = false;
    bool Delimited = false;
};

const QRegularExpression &PlaceholderPattern() {
    static const QRegularExpression Pattern("%L?([1-9][0-9]?)");
    return Pattern;
}

struct TranslationCatalog {
    QJsonObject Source;
    QHash<QString, QString> Reverse;
    QList<TranslationPattern> Patterns;
    // 内核结果包含许多不同的路径和地址。驱逐
    // 最近最少使用的条目，而不是刷新每个可见单元格
    // 旧的 4096 条目限制已被突破。
    QCache<QString, QString> Cache{2 * 1024 * 1024};
    QCache<QString, QString> FragmentCache{128 * 1024};

    void Load(const QJsonObject &Dictionary) {
        if (Source == Dictionary) return;
        Source = Dictionary;
        Reverse.clear(); Patterns.clear(); Cache.clear(); FragmentCache.clear();
        for (auto Entry = Source.begin(); Entry != Source.end(); ++Entry) {
            if (!Entry.value().isString()) continue;
            const QString English = Entry.key(), Translated = Entry.value().toString();
            if (English == Translated) continue;
            if (!Reverse.contains(Translated)) Reverse.insert(Translated, English);
            auto Matches = PlaceholderPattern().globalMatch(English);
            TranslationPattern Pattern;
            Pattern.Replacement = Translated;
            Pattern.Multiline = English.contains('\n');
            Pattern.Delimited = English.contains(" | ");
            QString Expression = "\\A";
            qsizetype Position = 0;
            int GroupCount = 0;
            while (Matches.hasNext()) {
                const auto Match = Matches.next();
                const QString Literal = English.mid(Position, Match.capturedStart() - Position);
                if (Position == 0) Pattern.Prefix = Literal;
                Pattern.Specificity += Literal.size();
                Expression += QRegularExpression::escape(Literal);
                const QString Number = Match.captured(1);
                if (Pattern.Groups.contains(Number)) {
                    Expression += "\\g{" + QString::number(Pattern.Groups.value(Number)) + "}";
                } else {
                    Pattern.Groups.insert(Number, ++GroupCount);
                    Expression += "(.*?)";
                }
                Position = Match.capturedEnd();
            }
            if (Pattern.Groups.isEmpty()) continue;
            Pattern.Suffix = English.mid(Position);
            Pattern.Specificity += Pattern.Suffix.size();
            // 仅含格式占位符的字符串属于数据，而非翻译模板。
            QString LiteralText = English;
            LiteralText.remove(PlaceholderPattern());
            if (!LiteralText.contains(QRegularExpression("[A-Za-z]{2}"))) continue;
            Expression += QRegularExpression::escape(Pattern.Suffix) + "\\z";
            Pattern.Expression = QRegularExpression(Expression, QRegularExpression::DotMatchesEverythingOption);
            Patterns.append(std::move(Pattern));
        }
        std::stable_sort(Patterns.begin(), Patterns.end(), [](const auto &Left, const auto &Right) {
            return Left.Specificity > Right.Specificity;
        });
    }

    QString Translate(const QString &Text, bool Split = true) {
        const auto Exact = Source.value(Text);
        if (Exact.isString()) return Exact.toString();
        if (Text.isEmpty() || Text.size() > 32768) return Text;
        auto &Results = Split ? Cache : FragmentCache;
        if (const auto *Cached = Results.object(Text)) return *Cached;
        QString Result = Text;
        for (const auto &Pattern : Patterns) {
            if ((Text.contains('\n') && !Pattern.Multiline) ||
                (Text.contains(" | ") && !Pattern.Delimited && !Pattern.Multiline)) continue;
            if (!Text.startsWith(Pattern.Prefix) || !Text.endsWith(Pattern.Suffix)) continue;
            const auto Match = Pattern.Expression.match(Text);
            if (!Match.hasMatch()) continue;
            Result.clear();
            qsizetype Position = 0;
            auto Fields = PlaceholderPattern().globalMatch(Pattern.Replacement);
            while (Fields.hasNext()) {
                const auto Field = Fields.next();
                Result += Pattern.Replacement.mid(Position, Field.capturedStart() - Position);
                // 仅插入一次，确保路径/参数中的百分号保持字面含义。
                const QString Value = Match.captured(Pattern.Groups.value(Field.captured(1)));
                Result += Source.value(Value).toString(Value);
                Position = Field.capturedEnd();
            }
            Result += Pattern.Replacement.mid(Position);
            break;
        }
        if (Result == Text && Split) {
            // 翻译结构化状态行，但不修改其载荷。
            const QString Separator = Text.contains('\n') ? "\n" : " | ";
            if (Text.contains(Separator)) {
                QStringList Lines = Text.split(Separator);
                for (QString &Line : Lines) Line = Translate(Line, Separator == "\n");
                Result = Lines.join(Separator);
            }
            if (Result == Text && Text.trimmed() != Text) {
                const QString Trimmed = Text.trimmed();
                const QString Translated = Translate(Trimmed, false);
                if (Translated != Trimmed) {
                    const qsizetype Start = Text.indexOf(Trimmed);
                    Result = Text.left(Start) + Translated + Text.mid(Start + Trimmed.size());
                }
            }
        }
        const int Cost = int((Text.size() + Result.size()) * sizeof(QChar) + 96);
        Results.insert(Text, new QString(Result), Cost);
        return Result;
    }
};

TranslationCatalog &ChineseCatalog() {
    static thread_local TranslationCatalog Catalog;
    Catalog.Load(ApplicationContext().LanguageResources.value("zh_CN"));
    return Catalog;
}

QString SourceText(const QString &Current) {
    return ChineseCatalog().Reverse.value(Current, Current);
}

QString OriginalText(QObject *Object, const char *Property, const QString &Current) {
    const QByteArray OriginalKey = QByteArray("LanguageOriginal_") + Property;
    const QByteArray RenderedKey = QByteArray("LanguageRendered_") + Property;
    const QVariant Stored = Object->property(OriginalKey.constData());
    const QVariant Rendered = Object->property(RenderedKey.constData());
    const QString Original = Stored.isValid() && (Current == Stored.toString() ||
        (Rendered.isValid() && Current == Rendered.toString())) ? Stored.toString() : SourceText(Current);
    if (Stored != Original) Object->setProperty(OriginalKey.constData(), Original);
    const QString Translated = TranslateText(Original);
    if (Rendered != Translated) Object->setProperty(RenderedKey.constData(), Translated);
    return Original;
}

template<class ComboType>
QString ComboSource(const ComboType *Combo, int Index) {
    if (Index < 0 || Index >= Combo->count()) return {};
    const QString Current = Combo->itemText(Index);
    const QVariant Original = Combo->itemData(Index, OriginalItemRole);
    const QVariant Rendered = Combo->itemData(Index, TranslatedItemRole);
    if (Original.isValid() && (Current == Original.toString() ||
        (Rendered.isValid() && Current == Rendered.toString()))) return Original.toString();
    return SourceText(Current);
}

template<class ComboType>
void TranslateCombo(ComboType *Combo) {
    if (Combo->property("LanguagePreserveData").toBool()) return;
    // QFileDialog 拥有路径和筛选模型，其标签使用 Qt 翻译器。
    for (QObject *Owner = Combo->parent(); Owner; Owner = Owner->parent())
        if (qobject_cast<QFileDialog *>(Owner)) return;
    const QSignalBlocker Blocker(Combo);
    const int CurrentIndex = Combo->currentIndex();
    bool Changed = false;
    for (int Index = 0; Index < Combo->count(); ++Index) {
        const QString Original = ComboSource(Combo, Index);
        const QString Translated = TranslateText(Original);
        if (Combo->itemData(Index, OriginalItemRole) != Original) Combo->setItemData(Index, Original, OriginalItemRole);
        if (Combo->itemData(Index, TranslatedItemRole) != Translated) Combo->setItemData(Index, Translated, TranslatedItemRole);
        if (Combo->itemText(Index) != Translated) { Combo->setItemText(Index, Translated); Changed = true; }
        const QString Tooltip = Combo->itemData(Index, Qt::ToolTipRole).toString();
        const QString TranslatedTip = TranslateText(SourceText(Tooltip));
        if (Tooltip != TranslatedTip) Combo->setItemData(Index, TranslatedTip, Qt::ToolTipRole);
    }
    const int Target = Combo->property("ApplicationLanguageSelector").toBool()
        ? Combo->findData(ApplicationContext().ActiveLanguage) : CurrentIndex;
    if (Target >= 0 && Target < Combo->count() && (Changed || Target != CurrentIndex)) {
        Combo->setCurrentIndex(-1);
        Combo->setCurrentIndex(Target);
    }
}

void TranslateObject(QObject *Object, bool RefreshManagedText = false) {
    // 字幕元数据与内存值、地址和脚本文本分开。
    if (auto *View = qobject_cast<QAbstractItemView *>(Object)) {
        const auto Headers = View->property("LanguageHeaderSources").toStringList();
        if (auto *Model = View->model(); Model && !Headers.isEmpty())
            for (int Column = 0; Column < Headers.size(); ++Column) {
                const auto Text = TranslateText(Headers[Column]);
                if (Model->headerData(Column, Qt::Horizontal).toString() != Text)
                    Model->setHeaderData(Column, Qt::Horizontal, Text);
            }
    }
    if (Object->property("LanguagePreserveData").toBool()) return;
    bool TextHandled = false;
    if (auto *Combo = qobject_cast<ComboBox *>(Object)) {
        TranslateCombo(Combo);
        const QString Placeholder = TranslateText(OriginalText(Combo, "placeholder", Combo->placeholderText()));
        if (Combo->placeholderText() != Placeholder) Combo->setPlaceholderText(Placeholder);
        TextHandled = true;
    }
    if (auto *Combo = qobject_cast<QComboBox *>(Object)) {
        TranslateCombo(Combo);
        TextHandled = true;
    }
    const bool IsEditable = qobject_cast<QLineEdit *>(Object) || qobject_cast<QTextEdit *>(Object) || qobject_cast<QPlainTextEdit *>(Object);
    if (!TextHandled && !IsEditable) {
        const int Index = Object->metaObject()->indexOfProperty("text");
        if (Index >= 0 && Object->metaObject()->property(Index).isWritable()) {
            const QString Current = Object->property("text").toString();
            if (Object->property("LanguageManagedText").toBool()) {
                const QString Last = Object->property("LanguageLast_text").toString();
                // 既有页面可能仍直接调用 setText。只有发生变化的值才需要
                // 回退翻译；由 API 管理的更新视为最终文本。
                if (RefreshManagedText || Current != Last) {
                    const QString Source = Current != Last
                        ? OriginalText(Object, "text", Current)
                        : Object->property("LanguageOriginal_text").toString();
                    SetLocalizedText(Object, Source);
                }
            } else {
                const QString Translated = TranslateText(OriginalText(Object, "text", Current));
                if (Current != Translated) Object->setProperty("text", Translated);
            }
        }
    }
    for (const char *Property : {"windowTitle", "toolTip", "statusTip", "whatsThis", "placeholderText", "accessibleName", "accessibleDescription"}) {
        const int Index = Object->metaObject()->indexOfProperty(Property);
        if (Index < 0 || !Object->metaObject()->property(Index).isWritable()) continue;
        const QString Current = Object->property(Property).toString();
        if (Current.isEmpty()) continue;
        const QString Translated = TranslateText(OriginalText(Object, Property, Current));
        if (Current != Translated) Object->setProperty(Property, Translated);
    }
    if (auto *Table = qobject_cast<QTableWidget *>(Object)) {
        for (int Column = 0; Column < Table->columnCount(); ++Column) {
            auto *Item = Table->horizontalHeaderItem(Column);
            if (!Item) continue;
            const QString Current = Item->text();
            const QVariant Stored = Item->data(OriginalItemRole), Rendered = Item->data(TranslatedItemRole);
            const QString Original = Stored.isValid() && (Current == Stored.toString() || Current == Rendered.toString())
                ? Stored.toString() : SourceText(Current);
            const QString Translated = TranslateText(Original);
            if (Stored != Original) Item->setData(OriginalItemRole, Original);
            if (Rendered != Translated) Item->setData(TranslatedItemRole, Translated);
            if (Current != Translated) Item->setText(Translated);
        }
    }
    if (auto *Tabs = qobject_cast<QTabBar *>(Object)) {
        for (int Index = 0; Index < Tabs->count(); ++Index) {
            const QByteArray Key = "Tab" + QByteArray::number(Index);
            const QString Translated = TranslateText(OriginalText(Tabs, Key.constData(), Tabs->tabText(Index)));
            if (Tabs->tabText(Index) != Translated) Tabs->setTabText(Index, Translated);
        }
    }
}

void TranslateSubtree(QObject *Root, bool VisibleOnly, bool RefreshManagedText = false,
                      bool LayoutOnly = false, bool DeferHiddenPages = false) {
    // 视图翻译标题并显示单元格本身。他们的内部
    // 模型、委托和选择对象不是标题子树。
    if (qobject_cast<QAbstractItemModel *>(Root) ||
        qobject_cast<QAbstractItemDelegate *>(Root) ||
        qobject_cast<QItemSelectionModel *>(Root)) return;
    if (LayoutOnly && Root->property("LanguageManagedLayout").toBool()) return;
    if (DeferHiddenPages && Root->property("LanguageWorkspacePage").toBool()) {
        if (const auto *Widget = qobject_cast<QWidget *>(Root); Widget && !Widget->isVisible()) return;
    }
    if (VisibleOnly) {
        if (const auto *Widget = qobject_cast<QWidget *>(Root); Widget && Widget->isHidden()) return;
    }
    TranslateObject(Root, RefreshManagedText || (VisibleOnly && !LayoutOnly));
    if (RefreshManagedText) {
        if (auto *Table = qobject_cast<QTableWidget *>(Root)) Table->viewport()->update();
    }
    // 使用当前子对象列表：翻译控件时可能创建辅助控件。
    const auto Children = Root->children();
    for (QObject *Child : Children)
        TranslateSubtree(Child, VisibleOnly, RefreshManagedText, LayoutOnly, DeferHiddenPages);
}

void QueueLanguageRefresh(QObject *Object, LanguageRefreshScope Scope) {
    if (LanguageTranslationActive || !Object || !qApp) return;
    auto &Request = PendingLanguageRefreshes[Object];
    if (!Request.Object || Scope > Request.Scope) Request.Scope = Scope;
    Request.Object = Object;
    if (LanguageRefreshQueued) return;
    LanguageRefreshQueued = true;
    QTimer::singleShot(0, qApp, [] {
        auto Pending = std::exchange(PendingLanguageRefreshes, {});
        LanguageRefreshQueued = false;
        const QScopedValueRollback<bool> Translating(LanguageTranslationActive, true);
        for (const auto &Request : Pending) {
            QObject *Object = Request.Object.data();
            if (!Object) continue;
            bool Covered = false;
            bool VisiblePath = true;
            bool ManagedLayoutPath = false;
            // 已排队的祖先请求会覆盖该子树。合并构造与 Show/LayoutRequest
            // 的突发请求，避免重复遍历同一批控件。
            for (QObject *Ancestor = Object; Ancestor; Ancestor = Ancestor->parent()) {
                if (const auto *Widget = qobject_cast<QWidget *>(Ancestor); Widget && Widget->isHidden()) VisiblePath = false;
                ManagedLayoutPath |= Ancestor->property("LanguageManagedLayout").toBool();
                if (Ancestor == Object) continue;
                const auto ParentRequest = Pending.constFind(Ancestor);
                if (ParentRequest != Pending.cend() && ParentRequest->Object &&
                    (ParentRequest->Scope == LanguageRefreshScope::Tree ||
                     (ParentRequest->Scope == LanguageRefreshScope::VisibleTree && VisiblePath) ||
                     (ParentRequest->Scope == LanguageRefreshScope::LayoutTree && VisiblePath &&
                      !ManagedLayoutPath && Request.Scope <= LanguageRefreshScope::LayoutTree))) {
                    Covered = true;
                    break;
                }
            }
            if (Covered) continue;
            if (Request.Scope == LanguageRefreshScope::Object) TranslateObject(Object);
            else TranslateSubtree(Object, Request.Scope != LanguageRefreshScope::Tree, false,
                                  Request.Scope == LanguageRefreshScope::LayoutTree);
        }
    });
}
}

QString TranslateText(const QString &Text) {
    const auto &Context = ApplicationContext();
    const auto Language = Context.LanguageResources.constFind(Context.ActiveLanguage);
    if (Language != Context.LanguageResources.cend()) {
        const auto Exact = Language->value(Text);
        if (Exact.isString()) return Exact.toString();
    }
    if (Context.ActiveLanguage == "zh_CN") return ChineseCatalog().Translate(Text);
    return SourceText(Text);
}

void SetLocalizedText(QObject *Object, const QString &Source) {
    // 此 API 只负责界面标题文本。输入/文档内容与模型数据
    // 仍保持调用方提供的原始字节。
    if (!Object || Object->property("LanguagePreserveData").toBool() ||
        (!qobject_cast<QLabel *>(Object) && !qobject_cast<QAbstractButton *>(Object))) return;
    const QString Language = ApplicationContext().ActiveLanguage;
    const QString Current = Object->property("text").toString();
    if (Object->property("LanguageManagedText").toBool() &&
        Object->property("LanguageOriginal_text").toString() == Source &&
        Object->property("LanguageManagedTextLanguage").toString() == Language &&
        Object->property("LanguageLast_text").toString() == Current) return;
    const QString Translated = TranslateText(Source);
    const QScopedValueRollback<bool> Translating(LanguageTranslationActive, true);
    if (Object->property("LanguageOriginal_text") != Source) Object->setProperty("LanguageOriginal_text", Source);
    if (Object->property("LanguageRendered_text") != Translated) Object->setProperty("LanguageRendered_text", Translated);
    if (Object->property("LanguageLast_text") != Translated) Object->setProperty("LanguageLast_text", Translated);
    if (!Object->property("LanguageManagedText").toBool()) Object->setProperty("LanguageManagedText", true);
    if (Object->property("LanguageManagedTextLanguage") != Language) Object->setProperty("LanguageManagedTextLanguage", Language);
    if (Current != Translated) Object->setProperty("text", Translated);
}
QString CanonicalComboText(const ComboBox *Combo) { return ComboSource(Combo, Combo->currentIndex()); }
QString CanonicalComboText(const QComboBox *Combo) { return ComboSource(Combo, Combo->currentIndex()); }

namespace {
class TableLanguageColumns final : public QObject {
public:
    explicit TableLanguageColumns(QAbstractItemModel *Model) : QObject(Model), Model(Model) {
        Model->installEventFilter(this);
        connect(Model, &QAbstractItemModel::headerDataChanged, this,
                [this](Qt::Orientation Orientation, int, int) {
                    if (Orientation == Qt::Horizontal) Dirty = true;
                });
        connect(Model, &QAbstractItemModel::modelReset, this, [this] { Dirty = true; });
        connect(Model, &QAbstractItemModel::columnsInserted, this,
                [this](const QModelIndex &, int, int) { Dirty = true; });
        connect(Model, &QAbstractItemModel::columnsRemoved, this,
                [this](const QModelIndex &, int, int) { Dirty = true; });
        connect(Model, &QAbstractItemModel::columnsMoved, this,
                [this](const QModelIndex &, int, int, const QModelIndex &, int) { Dirty = true; });
    }

    bool Translates(int Column) {
        if (Dirty || Language != ApplicationContext().ActiveLanguage) Rebuild();
        return Column >= 0 && Column < Columns.size() && Columns[Column];
    }

protected:
    bool eventFilter(QObject *Object, QEvent *Event) override {
        if (Event->type() == QEvent::DynamicPropertyChange &&
            static_cast<QDynamicPropertyChangeEvent *>(Event)->propertyName() == "LanguageMessageColumns")
            Dirty = true;
        return QObject::eventFilter(Object, Event);
    }

private:
    void Rebuild() {
        static const QSet<QString> MessageColumns = {"Status", "State", "Type", "Category", "Detail", "Details",
            "Description", "Operation", "Action", "Source", "Flags", "Notes", "Behavior", "Field",
            "Confidence", "Evidence", "Reason", "Severity", "Method", "Stage", "Result", "Start Type", "Protection"};
        const auto Extra = Model->property("LanguageMessageColumns").toStringList();
        Columns.fill(false, Model->columnCount());
        for (int Column = 0; Column < Columns.size(); ++Column) {
            const QVariant Original = Model->headerData(Column, Qt::Horizontal, OriginalItemRole);
            const QString Current = Model->headerData(Column, Qt::Horizontal).toString();
            const QVariant Rendered = Model->headerData(Column, Qt::Horizontal, TranslatedItemRole);
            const QString Header = Original.isValid() &&
                (Current == Original.toString() || Current == Rendered.toString())
                ? Original.toString() : SourceText(Current);
            Columns[Column] = MessageColumns.contains(Header) || Extra.contains(Header);
        }
        Language = ApplicationContext().ActiveLanguage;
        Dirty = false;
    }

    QAbstractItemModel *Model;
    QList<bool> Columns;
    QString Language;
    bool Dirty = true;
};

TableLanguageColumns *LanguageColumns(const QAbstractItemModel *Model) {
    constexpr auto Key = "AegisTableLanguageColumns";
    auto *Columns = static_cast<TableLanguageColumns *>(Model->property(Key).value<QObject *>());
    if (!Columns) {
        auto *Mutable = const_cast<QAbstractItemModel *>(Model);
        Columns = new TableLanguageColumns(Mutable);
        Mutable->setProperty(Key, QVariant::fromValue<QObject *>(Columns));
    }
    return Columns;
}
}

QString DisplayTableText(const QModelIndex &Index) {
    const QString Text = Index.data(Qt::DisplayRole).toString();
    if (!Index.isValid()) return Text;
    if (Index.model()->property("LanguagePreserveData").toBool()) return Text;
    // 翻译仅限语义列。名称、路径、地址、ID、
    // 可编辑值以及模型中存储的所有数据均保留原始字节。
    if (!LanguageColumns(Index.model())->Translates(Index.column())) return Text;
    return TranslateText(Text);
}

class TranslatedDisplayModel final : public QIdentityProxyModel {
public:
    using QIdentityProxyModel::QIdentityProxyModel;
    QVariant data(const QModelIndex &Index, int Role) const override {
        if (Role == Qt::DisplayRole) return DisplayTableText(mapToSource(Index));
        return QIdentityProxyModel::data(Index, Role);
    }
};

class TranslatedTableDelegate final : public QStyledItemDelegate {
public:
    explicit TranslatedTableDelegate(QTableWidget *Table)
        : QStyledItemDelegate(Table), Original(Table->itemDelegate()), DisplayModel(new TranslatedDisplayModel(this)) {
        DisplayModel->setSourceModel(Table->model());
    }
    void paint(QPainter *Painter, const QStyleOptionViewItem &Option, const QModelIndex &Index) const override {
        // 保留已安装 Fluent 委托的选中、悬停和主题绘制行为。
        Original->paint(Painter, Option, DisplayModel->mapFromSource(Index));
    }
    QSize sizeHint(const QStyleOptionViewItem &Option, const QModelIndex &Index) const override {
        return Original->sizeHint(Option, DisplayModel->mapFromSource(Index));
    }
private:
    QAbstractItemDelegate *Original;
    TranslatedDisplayModel *DisplayModel;
};

void InstallTableTranslation(QTableWidget *Table) {
    Table->setItemDelegate(new TranslatedTableDelegate(Table));
}

void TranslateObjectTree(QObject *Root) {
    if (!Root || LanguageTranslationActive) return;
    const QScopedValueRollback<bool> Translating(LanguageTranslationActive, true);
    TranslateSubtree(Root, false, true);
}

void ScheduleLanguageRefresh(QObject *Object) {
    QueueLanguageRefresh(Object, LanguageRefreshScope::Tree);
}

void RevealWorkspacePage(QWidget *Page, const std::function<void()> &Reveal) {
    const QScopedValueRollback<QPointer<QWidget>> Revealing(RevealingPage, Page);
    Reveal();
    if (RevealingPage && RevealingPage->isVisible())
        QueueLanguageRefresh(RevealingPage, LanguageRefreshScope::VisibleTree);
}

bool RuntimeLanguageFilter::eventFilter(QObject *Watched, QEvent *Event) {
    switch (Event->type()) {
    case QEvent::ChildAdded:
        // ChildAdded 在构造过程中触发；需推迟到子对象构造完成后再处理。
        ScheduleLanguageRefresh(static_cast<QChildEvent *>(Event)->child()); break;
    case QEvent::Show:
        if (RevealingPage && Watched->isWidgetType() &&
            (Watched == RevealingPage.data() || RevealingPage->isAncestorOf(static_cast<QWidget *>(Watched)))) break;
        QueueLanguageRefresh(Watched, LanguageRefreshScope::VisibleTree); break;
    case QEvent::LayoutRequest:
        if (const auto *Widget = qobject_cast<QWidget *>(Watched); Widget && Widget->isVisible()) {
            // 这些页面使用 SetLocalizedText 更新动态标题。
            // 数据刷新/调整大小不得重新遍历其上的每个控件。
            for (auto *Owner = Watched; Owner; Owner = Owner->parent())
                if (Owner->property("LanguageManagedLayout").toBool()) return false;
            QueueLanguageRefresh(Watched, LanguageRefreshScope::LayoutTree);
        }
        break;
    case QEvent::ToolTipChange: case QEvent::WindowTitleChange: case QEvent::ActionChanged:
        QueueLanguageRefresh(Watched, LanguageRefreshScope::Object); break;
    default: break;
    }
    return QObject::eventFilter(Watched, Event);
}

static void ApplyLanguage(const QString &Language, bool DeferHiddenPages) {
    auto &Context = ApplicationContext();
    Context.ActiveLanguage = Context.LanguageResources.contains(Language) ? Language : "en_US";
    static QPointer<QTranslator> QtTranslator;
    static bool QtTranslationInstalled = false;
    if (!QtTranslator) {
        QtTranslator = new QTranslator(qApp);
        if (!QtTranslator->load(":/translations/qtbase_zh_CN.qm")) {
            const bool Loaded = QtTranslator->load("qtbase_zh_CN", QLibraryInfo::path(QLibraryInfo::TranslationsPath));
            Q_UNUSED(Loaded);
        }
    }
    const bool Chinese = Context.ActiveLanguage == "zh_CN";
    if (Chinese && !QtTranslationInstalled) QtTranslationInstalled = qApp->installTranslator(QtTranslator);
    else if (!Chinese && QtTranslationInstalled) { qApp->removeTranslator(QtTranslator); QtTranslationInstalled = false; }
    if (!LanguageTranslationActive) {
        const QScopedValueRollback<bool> Translating(LanguageTranslationActive, true);
        for (QWidget *Window : QApplication::topLevelWidgets()) {
            if (Window->parentWidget() && (!DeferHiddenPages || !Window->isVisible())) continue;
            TranslateSubtree(Window, false, true, false, DeferHiddenPages);
        }
    }
    // 桌面覆盖是 QWindows，因此上面的仅小部件树刷新
    // 无法提供动态标签更新。
    for (QWindow *Window : QGuiApplication::allWindows()) {
        if (!Window ||
            (Window->objectName() != QLatin1String("DynamicIslandOverlay") &&
             Window->objectName() != QLatin1String("VisualModuleListOverlay")))
            continue;
        QEvent Change(QEvent::LanguageChange);
        QCoreApplication::sendEvent(Window, &Change);
    }
}

void ApplyApplicationLanguage(const QString &Language) {
    ApplyLanguage(Language, false);
}

void ApplyWorkspaceLanguage(const QString &Language) {
    ApplyLanguage(Language, true);
}
}
