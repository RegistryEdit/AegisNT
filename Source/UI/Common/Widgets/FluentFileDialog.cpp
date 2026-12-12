#include "FluentCompatibility.h"

#include <QFileSystemModel>
#include <QHeaderView>
#include <QKeyEvent>
#include <QShortcut>
#include <QStandardPaths>
#include <QToolTip>
#include <QFluent/ComboBox.h>
#include <QFluent/ListView.h>
#include <QFluent/ToolButton.h>

namespace AegisNT {
namespace {

QString FileText(const char *Source) {
  return QApplication::translate("QFileDialog", Source);
}

// 输入框处理 Enter 后就地结束事件，避免它再触发对话框默认按钮。
class PathEdit final : public LineEdit {
public:
  using LineEdit::LineEdit;
protected:
  void keyPressEvent(QKeyEvent *Event) override {
    LineEdit::keyPressEvent(Event);
    if (Event->key() == Qt::Key_Return || Event->key() == Qt::Key_Enter)
      Event->accept();
  }
};

QStringList Patterns(const QString &Filter) {
  const auto Start = Filter.lastIndexOf('(');
  const QString Wildcards = Start >= 0 && Filter.endsWith(')')
      ? Filter.mid(Start + 1, Filter.size() - Start - 2) : Filter;
  return Wildcards.simplified().split(' ', Qt::SkipEmptyParts);
}

} // 命名空间

FluentFileDialog::FluentFileDialog(QWidget *Parent, const QString &Caption,
                                   const QString &Initial, const QString &Filter)
    : QDialog(Parent) {
  setWindowTitle(TranslateText(Caption));
  setProperty("FluentSurface", true);
  RegisterFluentSurface(this);
  resize(800, 520);
  auto *Layout = new QVBoxLayout(this);
  Layout->setContentsMargins(18, 16, 18, 16);
  Layout->setSpacing(12);

  auto *Bar = new QHBoxLayout;
  Bar->setSpacing(4);
  Layout->addLayout(Bar);
  auto AddTool = [&](Fluent::IconType Icon, const QString &Tip) {
    auto *Button = new TransparentToolButton(Icon, this);
    Button->setToolTip(Tip);
    Button->setAccessibleName(Tip);
    Button->setFixedSize(34, 34);
    Button->setIconSize(QSize(16, 16));
    Bar->addWidget(Button);
    return Button;
  };
  Back = AddTool(Fluent::IconType::LEFT_ARROW, TranslateText("Back"));
  Forward = AddTool(Fluent::IconType::RIGHT_ARROW, TranslateText("Forward"));
  Up = AddTool(Fluent::IconType::UP, FileText("Parent Directory"));
  Location = new PathEdit(this);
  Location->setAccessibleName(TranslateText("Location"));
  Location->setProperty("LanguagePreserveData", true);
  Bar->addWidget(Location, 1);
  NewFolder = AddTool(Fluent::IconType::FOLDER_ADD, TranslateText("New folder"));
  auto *Details = AddTool(Fluent::IconType::ALIGNMENT, FileText("Detail View"));
  Details->setCheckable(true);
  Details->setChecked(true);

  auto *Body = new QHBoxLayout;
  Layout->addLayout(Body, 1);
  auto *Places = new ListWidget(this);
  Places->setProperty("LanguagePreserveData", true);
  Places->setFixedWidth(150);
  auto AddPlace = [Places](const QString &Title, const QString &Path, Fluent::IconType Icon) {
    if (Path.isEmpty())
      return;
    auto *Item = new QListWidgetItem(FluentQIcon(Icon), Title, Places);
    Item->setData(Qt::UserRole, Path);
    Item->setToolTip(QDir::toNativeSeparators(Path));
  };
  AddPlace(QStandardPaths::displayName(QStandardPaths::HomeLocation), QDir::homePath(), Fluent::IconType::HOME);
  AddPlace(QStandardPaths::displayName(QStandardPaths::DesktopLocation),
           QStandardPaths::writableLocation(QStandardPaths::DesktopLocation), Fluent::IconType::FOLDER);
  for (const QFileInfo &Drive : QDir::drives())
    AddPlace(QDir::toNativeSeparators(Drive.absoluteFilePath()), Drive.absoluteFilePath(), Fluent::IconType::FOLDER);
  Body->addWidget(Places);
  Model = new QFileSystemModel(this);
  Model->setNameFilterDisables(false);
  Files = new FluentTreeView(this);
  Files->setModel(Model);
  Files->setSortingEnabled(true);
  Files->sortByColumn(0, Qt::AscendingOrder);
  Files->setRootIsDecorated(false);
  Files->setItemsExpandable(false);
  Files->setSelectionBehavior(QAbstractItemView::SelectRows);
  Files->setEditTriggers(QAbstractItemView::NoEditTriggers);
  Files->header()->setStretchLastSection(false);
  Files->header()->setSectionResizeMode(0, QHeaderView::Stretch);
  for (int Column = 1; Column < Model->columnCount(); ++Column)
    Files->header()->setSectionResizeMode(Column, QHeaderView::ResizeToContents);
  Body->addWidget(Files, 1);

  auto *Form = new QHBoxLayout;
  Layout->addLayout(Form);
  NameLabel = new BodyLabel(this);
  Name = new PathEdit(this);
  Name->setProperty("LanguagePreserveData", true);
  NameLabel->setBuddy(Name);
  FilterBox = new ComboBox(this);
  FilterBox->setProperty("LanguagePreserveData", true);
  FilterLabel = new BodyLabel(FileText("Files of type:"), this);
  FilterLabel->setBuddy(FilterBox);
  SourceFilters = Filter.split(";;", Qt::SkipEmptyParts);
  if (SourceFilters.isEmpty())
    SourceFilters.append("All files (*)");
  const QStringList Translated = TranslateText(Filter).split(";;", Qt::SkipEmptyParts);
  for (int I = 0; I < SourceFilters.size(); ++I)
    FilterBox->addItem(Translated.value(I, TranslateText(SourceFilters[I])), SourceFilters[I]);
  FilterBox->setCurrentIndex(0);
  Confirm = new PrimaryPushButton(this);
  Confirm->setDefault(true);
  auto *Cancel = new PushButton(QApplication::translate("QDialogButtonBox", "Cancel"), this);
  Cancel->setAutoDefault(false);
  Form->addWidget(NameLabel);
  Form->addWidget(Name, 1);
  Form->addWidget(FilterLabel);
  Form->addWidget(FilterBox);
  auto *Buttons = new QHBoxLayout;
  Layout->addLayout(Buttons);
  Buttons->addStretch();
  Buttons->addWidget(Cancel);
  Buttons->addWidget(Confirm);

  connect(Back, &ToolButton::clicked, this, [this] { MoveInHistory(-1); });
  connect(Forward, &ToolButton::clicked, this, [this] { MoveInHistory(1); });
  connect(Up, &ToolButton::clicked, this, [this] { Navigate(QFileInfo(Directory).dir().absolutePath()); });
  connect(NewFolder, &ToolButton::clicked, this, &FluentFileDialog::CreateFolder);
  connect(Details, &ToolButton::toggled, this, [this](bool Detailed) {
    for (int I = 1; I < Model->columnCount(); ++I)
      Files->setColumnHidden(I, !Detailed);
    Files->header()->setVisible(Detailed);
  });
  connect(Location, &QLineEdit::returnPressed, this, [this] {
    const QString Path = QDir(Directory).absoluteFilePath(QDir::fromNativeSeparators(Location->text()));
    if (QFileInfo(Path).isDir())
      Navigate(Path);
    else if (QFileInfo(Path).isFile() && FileMode != QFileDialog::Directory)
      selectFile(Path);
    else {
      QToolTip::showText(Location->mapToGlobal(Location->rect().bottomLeft()),
          FileText("%1\nDirectory not found.\nPlease verify the correct directory name was given.").arg(Path), Location);
      Location->selectAll();
    }
  });
  connect(Places, &QListWidget::itemClicked, this,
          [this](QListWidgetItem *Item) { Navigate(Item->data(Qt::UserRole).toString()); });
  connect(Places, &QListWidget::itemActivated, this,
          [this](QListWidgetItem *Item) { Navigate(Item->data(Qt::UserRole).toString()); });
  connect(Files->selectionModel(), &QItemSelectionModel::currentRowChanged, this,
          [this](const QModelIndex &Index) {
    if (Index.isValid())
      Name->setText(Model->fileName(Index));
  });
  connect(Files, &QTreeView::activated, this, [this](const QModelIndex &Index) {
    if (Model->isDir(Index))
      Navigate(Model->filePath(Index));
    else {
      Name->setText(Model->fileName(Index));
      accept();
    }
  });
  connect(Name, &QLineEdit::returnPressed, this, &FluentFileDialog::accept);
  connect(FilterBox, &ComboBox::currentIndexChanged, this, &FluentFileDialog::ApplyFilter);
  connect(Confirm, &QPushButton::clicked, this, &FluentFileDialog::accept);
  connect(Cancel, &QPushButton::clicked, this, &QDialog::reject);
  connect(new QShortcut(QKeySequence("Alt+Left"), this), &QShortcut::activated, Back, &ToolButton::click);
  connect(new QShortcut(QKeySequence("Alt+Right"), this), &QShortcut::activated, Forward, &ToolButton::click);
  connect(new QShortcut(QKeySequence("Alt+Up"), this), &QShortcut::activated, Up, &ToolButton::click);
  connect(new QShortcut(QKeySequence("Ctrl+L"), this), &QShortcut::activated, this, [this] {
    Location->setFocus();
    Location->selectAll();
  });
  RefreshMode();
  const QFileInfo Start(Initial.isEmpty() ? QDir::currentPath() : Initial);
  Navigate(Start.isDir() ? Start.absoluteFilePath() :
           Start.dir().exists() ? Start.absolutePath() : QDir::currentPath());
  if (!Initial.isEmpty() && !Start.isDir())
    Name->setText(Start.fileName());
  Name->setFocus();
}

bool FluentFileDialog::Navigate(const QString &Path, bool Record) {
  const QFileInfo Target(Path);
  if (!Target.isDir())
    return false;
  Directory = QDir::cleanPath(Target.absoluteFilePath());
  if (Record && History.value(HistoryIndex) != Directory) {
    History.resize(HistoryIndex + 1);
    History.append(Directory);
    ++HistoryIndex;
  }
  Back->setEnabled(HistoryIndex > 0);
  Forward->setEnabled(HistoryIndex + 1 < History.size());
  Up->setEnabled(!QDir(Directory).isRoot());
  Location->setText(QDir::toNativeSeparators(Directory));
  Files->setRootIndex(Model->setRootPath(Directory));
  Files->setCurrentIndex({});
  Name->clear();
  return true;
}

void FluentFileDialog::MoveInHistory(int Offset) {
  for (int I = HistoryIndex + Offset; I >= 0 && I < History.size(); I += Offset) {
    if (Navigate(History[I], false)) {
      HistoryIndex = I;
      Back->setEnabled(I > 0);
      Forward->setEnabled(I + 1 < History.size());
      return;
    }
  }
  (Offset < 0 ? Back : Forward)->setEnabled(false);
}

void FluentFileDialog::setFileMode(QFileDialog::FileMode Mode) {
  FileMode = Mode;
  RefreshMode();
}

void FluentFileDialog::setAcceptMode(QFileDialog::AcceptMode Mode) {
  AcceptMode = Mode;
  RefreshMode();
}

void FluentFileDialog::RefreshMode() {
  const bool PickDirectory = FileMode == QFileDialog::Directory;
  NameLabel->setText(FileText(PickDirectory ? "Directory:" : "File &name:"));
  Confirm->setText(FileText(PickDirectory ? "&Choose" : AcceptMode == QFileDialog::AcceptSave ? "&Save" : "&Open"));
  FilterBox->setVisible(!PickDirectory);
  FilterLabel->setVisible(!PickDirectory);
  Model->setFilter(QDir::AllDirs | QDir::NoDotAndDotDot |
                   ((PickDirectory && Options.testFlag(QFileDialog::ShowDirsOnly)) ? QDir::Filters{} : QDir::Files));
  Model->setOption(QFileSystemModel::DontResolveSymlinks, Options.testFlag(QFileDialog::DontResolveSymlinks));
  Model->setOption(QFileSystemModel::DontUseCustomDirectoryIcons, Options.testFlag(QFileDialog::DontUseCustomDirectoryIcons));
  NewFolder->setVisible(!Options.testFlag(QFileDialog::ReadOnly));
  ApplyFilter();
}

void FluentFileDialog::ApplyFilter() {
  QStringList Globs = Patterns(FilterBox->currentData().toString());
  if (Globs.contains("*.*"))
    Globs = {"*"};
  Model->setNameFilters(Globs);
}

QStringList FluentFileDialog::nameFilters() const {
  QStringList Labels;
  for (int I = 0; I < FilterBox->count(); ++I)
    Labels.append(FilterBox->itemText(I));
  return Labels;
}

void FluentFileDialog::selectFile(const QString &Path) {
  const QFileInfo Target(QDir(Directory), QDir::fromNativeSeparators(Path));
  Navigate(Target.absolutePath());
  Files->setCurrentIndex(Model->index(Target.absoluteFilePath()));
  Name->setText(Target.fileName());
}

QString FluentFileDialog::Candidate() const {
  if (Name->text().isEmpty())
    return FileMode == QFileDialog::Directory ? Directory : QString();
  return QDir::cleanPath(QDir(Directory).absoluteFilePath(QDir::fromNativeSeparators(Name->text())));
}

QStringList FluentFileDialog::selectedFiles() const {
  const QString Path = Candidate();
  return Path.isEmpty() ? QStringList{} : QStringList{Path};
}

void FluentFileDialog::CreateFolder() {
  bool Accepted = false;
  const QString Folder = FluentInputDialog::getText(this, TranslateText("New folder"),
      TranslateText("Folder name:"), QLineEdit::Normal, {}, &Accepted);
  if (!Accepted || Folder.isEmpty())
    return;
  if (Folder != "." && Folder != ".." && !Folder.contains('/') && !Folder.contains('\\') && !Folder.contains(':') &&
      QDir(Directory).mkdir(Folder)) {
    Navigate(QDir(Directory).filePath(Folder));
  } else {
    ShowFluentMessage(this, TranslateText("New folder"), TranslateText("Could not create folder: %1").arg(Folder));
  }
}

void FluentFileDialog::accept() {
  const QString Path = Candidate();
  if (Path.isEmpty())
    return;
  const QFileInfo Target(Path);
  if (Target.isDir() && FileMode != QFileDialog::Directory) {
    Navigate(Path);
    return;
  }
  const bool Valid = FileMode == QFileDialog::Directory ? Target.isDir()
      : AcceptMode == QFileDialog::AcceptSave ? Target.dir().exists() : Target.isFile();
  if (!Valid) {
    ShowFluentMessage(this, windowTitle(), FileText(FileMode == QFileDialog::Directory
        ? "%1\nDirectory not found.\nPlease verify the correct directory name was given."
        : "%1\nFile not found.\nPlease verify the correct file name was given.").arg(Path));
    return;
  }
  if (AcceptMode == QFileDialog::AcceptSave && Target.exists() && !Options.testFlag(QFileDialog::DontConfirmOverwrite)) {
    QDialog Prompt(this);
    Prompt.setProperty("FluentSurface", true);
    RegisterFluentSurface(&Prompt);
    Prompt.setWindowTitle(windowTitle());
    auto *Layout = new QVBoxLayout(&Prompt);
    Layout->setContentsMargins(20, 18, 20, 18);
    auto *Question = new BodyLabel(FileText("%1 already exists.\nDo you want to replace it?").arg(Target.fileName()), &Prompt);
    Question->setTextFormat(Qt::PlainText);
    Layout->addWidget(Question);
    auto *Buttons = new QHBoxLayout;
    auto *Cancel = new PushButton(QApplication::translate("QDialogButtonBox", "Cancel"), &Prompt);
    auto *Replace = new PrimaryPushButton(TranslateText("Replace"), &Prompt);
    Cancel->setDefault(true);
    Buttons->addStretch();
    Buttons->addWidget(Cancel);
    Buttons->addWidget(Replace);
    Layout->addLayout(Buttons);
    connect(Cancel, &QPushButton::clicked, &Prompt, &QDialog::reject);
    connect(Replace, &QPushButton::clicked, &Prompt, &QDialog::accept);
    if (Prompt.exec() != QDialog::Accepted)
      return;
  }
  QDialog::accept();
}

QString FluentFileDialog::Choose(QWidget *Parent, const QString &Caption, const QString &Initial,
                                 const QString &Filter, QString *SelectedFilter, QFileDialog::Options Options,
                                 QFileDialog::FileMode Mode, QFileDialog::AcceptMode AcceptMode) {
  FluentFileDialog Dialog(Parent, Caption, Initial, Filter);
  Dialog.Options = Options;
  Dialog.FileMode = Mode;
  Dialog.setAcceptMode(AcceptMode);
  if (SelectedFilter) {
    int Index = Dialog.SourceFilters.indexOf(*SelectedFilter);
    if (Index < 0)
      Index = Dialog.nameFilters().indexOf(*SelectedFilter);
    if (Index >= 0)
      Dialog.FilterBox->setCurrentIndex(Index);
  }
  if (Dialog.exec() != QDialog::Accepted)
    return {};
  if (SelectedFilter)
    *SelectedFilter = Dialog.FilterBox->currentData().toString();
  return Dialog.Candidate();
}

QString FluentFileDialog::getOpenFileName(QWidget *Parent, const QString &Caption, const QString &Initial,
                                          const QString &Filter, QString *SelectedFilter, QFileDialog::Options Options) {
  return Choose(Parent, Caption, Initial, Filter, SelectedFilter, Options, QFileDialog::ExistingFile, QFileDialog::AcceptOpen);
}

QString FluentFileDialog::getSaveFileName(QWidget *Parent, const QString &Caption, const QString &Initial,
                                          const QString &Filter, QString *SelectedFilter, QFileDialog::Options Options) {
  return Choose(Parent, Caption, Initial, Filter, SelectedFilter, Options, QFileDialog::AnyFile, QFileDialog::AcceptSave);
}

QString FluentFileDialog::getExistingDirectory(QWidget *Parent, const QString &Caption, const QString &Initial,
                                              QFileDialog::Options Options) {
  return Choose(Parent, Caption, Initial, {}, nullptr, Options, QFileDialog::Directory, QFileDialog::AcceptOpen);
}

} // 命名空间 AegisNT
