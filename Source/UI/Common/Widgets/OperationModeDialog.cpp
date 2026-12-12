#include "OperationModeDialog.h"
#include "../RuntimeLanguage.h"
#include "../../../AppContext.h"
#include <QFluent/ComboBox.h>
#include <QFluent/CheckBox.h>
#include <QFluent/Label.h>
#include <QFluent/LineEdit.h>
#include <QFluent/PushButton.h>
#include <QFluent/ScrollArea.h>
#include <QStandardItemModel>
#include <QVBoxLayout>
#include <QTimer>
#include <QPointer>
#include <QApplication>

namespace AegisNT {
namespace {
FluentLabelBase *ChoiceLabel(const QString &Text, int Size, bool Muted,
                            QFont::Weight Weight, QWidget *Parent) {
    auto *Label = new FluentLabelBase(Text, Size, Weight, Parent);
    Label->setTextFormat(Qt::PlainText);
    Label->setProperty("TextRole", Muted ? "Muted" : "Primary");
    Label->setProperty("ThemeBasePixelSize", Size);
    const QColor Color = QApplication::palette().color(Muted ? QPalette::PlaceholderText : QPalette::WindowText);
    Label->setTextColor(Color, Color);
    return Label;
}
}
OperationModeDialog::OperationModeDialog(QWidget *Parent, OperationSpec Spec, Submit OnSubmit)
    : MessageBoxBase(Parent ? Parent->window() : nullptr) {
    setAttribute(Qt::WA_DeleteOnClose);
    setModal(true);
    setWindowTitle(Spec.Title);
    setObjectName("OperationModeDialog");
    setIsClosableOnMaskClicked(false);
    // 采用与 Task / Terminate 相同的紧凑内容层次和排版。
    viewLayout()->setContentsMargins(28, 26, 28, 32);
    const int ContentWidth = Parent ? qMin(360, qMax(240, Parent->window()->width() - 104)) : 360;
    auto *Title = ChoiceLabel(Spec.Title, 18, false, QFont::DemiBold, this);
    Title->setWordWrap(true);
    Title->setFixedWidth(ContentWidth);
    auto *Description = ChoiceLabel({}, 11, true, QFont::Normal, this);
    Description->setObjectName("OperationDescription");
    Description->setWordWrap(true);
    Description->setFixedWidth(ContentWidth);
    QString Summary = QString::fromUtf8("Select an operation.");
    if (!Spec.Targets.isEmpty()) {
        Summary = QString::fromUtf8("%1 selected item(s).").arg(Spec.Targets.size());
        Summary += "\n" + Description->fontMetrics().elidedText(Spec.Targets.first(), Qt::ElideMiddle, ContentWidth);
        Description->setToolTip(Spec.Targets.join('\n'));
    }
    Description->setText(Summary);
    auto *OperationLabel = ChoiceLabel(QString::fromUtf8("Operation"), 11, false, QFont::DemiBold, this);
    auto *Choice = new ComboBox(this);
    Choice->setObjectName("OperationMode");
    Choice->setFixedWidth(ContentWidth);
    Choice->setPlaceholderText(QString::fromUtf8("Select a mode"));
    auto *Model = new QStandardItemModel(Choice);
    for (const auto &Mode : Spec.Modes) {
        auto *Item = new QStandardItem(Mode.Name);
        Item->setData(Mode.Id, Qt::UserRole);
        Item->setToolTip(Mode.Available ? Mode.Description : Mode.UnavailableReason);
        Item->setEnabled(Mode.Available);
        Model->appendRow(Item);
    }
    Choice->setModel(Model);
    Choice->setCurrentIndex(-1);
    auto *Parameters = new QWidget(this);
    auto *ParameterLayout = new QVBoxLayout(Parameters);
    ParameterLayout->setContentsMargins(0, 0, 0, 0);
    auto *ErrorLabel = ChoiceLabel({}, 11, true, QFont::Normal, this);
    ErrorLabel->setObjectName("OperationValidation");
    ErrorLabel->setWordWrap(true);
    ErrorLabel->setFixedWidth(ContentWidth);
    ErrorLabel->hide();
    viewLayout()->addWidget(Title);
    viewLayout()->addWidget(Description);
    viewLayout()->addSpacing(8);
    viewLayout()->addWidget(OperationLabel);
    viewLayout()->addWidget(Choice);
    auto *ParameterScroll = new ScrollArea(this);
    ParameterScroll->setWidgetResizable(true); ParameterScroll->setFrameShape(QFrame::NoFrame);
    ParameterScroll->setWidget(Parameters);
    ParameterScroll->setObjectName("OperationParameters");
    ParameterScroll->setFixedWidth(ContentWidth);
    const int ParameterHeightLimit = Parent ? qBound(80, Parent->window()->height() - 360, 300) : 300;
    ParameterScroll->enableTransparentBackground();
    ParameterScroll->hide();
    viewLayout()->addWidget(ParameterScroll);
    viewLayout()->addWidget(ErrorLabel);
    yesButton()->setText(Spec.Action);
    // 库可能安装默认的确认行为。此处由验证逻辑决定是否接受。
    QObject::disconnect(yesButton(), &QPushButton::clicked, nullptr, nullptr);
    QObject::disconnect(cancelButton(), &QPushButton::clicked, nullptr, nullptr);
    yesButton()->setEnabled(false);
    yesButton()->setAutoDefault(false);
    cancelButton()->setText(QString::fromUtf8("Cancel"));
    auto Selection = std::make_shared<OperationSelection>();
    auto Submitted = std::make_shared<bool>(false);
    const auto Validate = [this, Spec, Selection, ErrorLabel] {
        const QString Error = ValidateOperationSelection(Spec, *Selection);
        yesButton()->setEnabled(Error.isEmpty());
        ErrorLabel->setText(Selection->ModeId.isEmpty() ? QString() : Error);
        ErrorLabel->setVisible(!ErrorLabel->text().isEmpty());
    };
    connect(Choice, &ComboBox::currentIndexChanged, this,
        [this, Spec, Choice, Selection, ParameterLayout, ParameterScroll, ParameterHeightLimit, Description, Summary, Validate](int) {
            while (auto *Item = ParameterLayout->takeAt(0)) { delete Item->widget(); delete Item; }
            Selection->ModeId = Choice->currentData().toString();
            Selection->Parameters.clear();
            Description->setText(Summary);
            ParameterScroll->hide();
            for (const auto &Mode : Spec.Modes) {
                if (Mode.Id != Selection->ModeId) continue;
                Description->setText(Summary + (Mode.Description.isEmpty() ? QString() : "\n" + Mode.Description));
                for (const auto &Field : Mode.Parameters) {
                    Selection->Parameters.insert(Field.Id, Field.DefaultValue);
                    if (!Field.Choices.isEmpty()) {
                        ParameterLayout->addWidget(ChoiceLabel(Field.Label, 11, false, QFont::Normal, this));
                        auto *Input = new ComboBox(this); Input->setObjectName(Field.Id); Input->addItems(Field.Choices);
                        Input->setCurrentIndex(Field.Choices.indexOf(Field.DefaultValue.toString())); ParameterLayout->addWidget(Input);
                        connect(Input, &ComboBox::currentIndexChanged, this, [Selection, Field, Validate](int Index) {
                            Selection->Parameters.insert(Field.Id, Index >= 0 && Index < Field.Choices.size() ? Field.Choices[Index] : QString()); Validate(); });
                    } else if (Field.IsBoolean) {
                        auto *Input = new CheckBox(Field.Label, this);
                        Input->setObjectName(Field.Id); Input->setToolTip(Field.Hint);
                        Input->setChecked(Field.DefaultValue.toBool()); ParameterLayout->addWidget(Input);
                        connect(Input, &QCheckBox::toggled, this, [Selection, Field, Validate](bool Value) {
                            Selection->Parameters.insert(Field.Id, Value); Validate(); });
                    } else {
                        ParameterLayout->addWidget(ChoiceLabel(Field.Label, 11, false, QFont::Normal, this));
                        auto *Input = new LineEdit(this); Input->setObjectName(Field.Id);
                        Input->setText(Field.DefaultValue.toString()); Input->setPlaceholderText(Field.Hint);
                        ParameterLayout->addWidget(Input);
                        connect(Input, &QLineEdit::textChanged, this, [Selection, Field, Validate](const QString &Value) {
                            Selection->Parameters.insert(Field.Id, Value); Validate(); });
                    }
                }
                if (!Mode.Parameters.isEmpty()) {
                    ParameterLayout->activate();
                    ParameterScroll->setFixedHeight(qMin(ParameterHeightLimit, ParameterLayout->sizeHint().height() + 2));
                    ParameterScroll->show();
                }
                break;
            }
            Validate();
            // 从参数表单切换到简单模式时，再次缩小窗口。
            QTimer::singleShot(0, this, [this] { centerWidget()->adjustSize(); });
        });
    // 选择对话框仅在确认时发出经过验证的不可变请求。
    const QPointer<QWidget> Owner(Parent);
    connect(yesButton(), &QPushButton::clicked, this, [this, Spec, Selection, Submitted, OnSubmit, ErrorLabel, Owner, HasOwner = Parent != nullptr] {
        if (*Submitted) return;
        const QString Error = ValidateOperationSelection(Spec, *Selection);
        if (!Error.isEmpty()) { ErrorLabel->setText(Error); return; }
        *Submitted = true;
        yesButton()->setEnabled(false);
        const OperationSelection Request = *Selection;
        accept();
        // 仅在选择对话框淡出完成后打开结果对话框。
        QTimer::singleShot(250, qApp, [OnSubmit, Request, Owner, HasOwner] {
            if ((!HasOwner || Owner) && OnSubmit) OnSubmit(Request);
        });
    });
    connect(cancelButton(), &QPushButton::clicked, this, &QDialog::reject);
}
}
