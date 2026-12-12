#pragma once

#include <QFileDialog>

class BodyLabel;
class ComboBox;
class LineEdit;
class PrimaryPushButton;
class QFileSystemModel;
class QTreeView;
class ToolButton;

namespace AegisNT {

// 文件选择逻辑和 Fluent 控件共享同一个文件系统模型。
class FluentFileDialog final : public QDialog {
public:
  explicit FluentFileDialog(QWidget *Parent = nullptr, const QString &Caption = {},
                            const QString &Initial = {}, const QString &Filter = {});

  void setFileMode(QFileDialog::FileMode Mode);
  void setAcceptMode(QFileDialog::AcceptMode Mode);
  void selectFile(const QString &Path);
  QStringList selectedFiles() const;
  QStringList nameFilters() const;
  void accept() override;

  static QString getOpenFileName(QWidget *Parent = nullptr, const QString &Caption = {},
                                 const QString &Initial = {}, const QString &Filter = {},
                                 QString *SelectedFilter = nullptr, QFileDialog::Options Options = {});
  static QString getSaveFileName(QWidget *Parent = nullptr, const QString &Caption = {},
                                 const QString &Initial = {}, const QString &Filter = {},
                                 QString *SelectedFilter = nullptr, QFileDialog::Options Options = {});
  static QString getExistingDirectory(QWidget *Parent = nullptr, const QString &Caption = {},
                                     const QString &Initial = {},
                                     QFileDialog::Options Options = QFileDialog::ShowDirsOnly);

private:
  static QString Choose(QWidget *Parent, const QString &Caption, const QString &Initial,
                        const QString &Filter, QString *SelectedFilter, QFileDialog::Options Options,
                        QFileDialog::FileMode Mode, QFileDialog::AcceptMode AcceptMode);
  bool Navigate(const QString &Directory, bool Record = true);
  void MoveInHistory(int Offset);
  void RefreshMode();
  void ApplyFilter();
  void CreateFolder();
  QString Candidate() const;

  QFileSystemModel *Model;
  QTreeView *Files;
  LineEdit *Location;
  LineEdit *Name;
  BodyLabel *NameLabel;
  BodyLabel *FilterLabel;
  ComboBox *FilterBox;
  PrimaryPushButton *Confirm;
  ToolButton *Back;
  ToolButton *Forward;
  ToolButton *Up;
  ToolButton *NewFolder;
  QString Directory;
  QStringList History;
  int HistoryIndex = -1;
  QStringList SourceFilters;
  QFileDialog::FileMode FileMode = QFileDialog::ExistingFile;
  QFileDialog::AcceptMode AcceptMode = QFileDialog::AcceptOpen;
  QFileDialog::Options Options;
};

} // 命名空间 AegisNT
